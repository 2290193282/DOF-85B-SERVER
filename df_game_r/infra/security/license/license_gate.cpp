#include "license_gate.h"
#include "build_policy.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include "dnf/platform/secure_file.hpp"
extern "C" uintptr_t dnf_native_socket_handle(int);
#endif

namespace cn12_license {
namespace {

// No network, disk I/O or shared mutex is used by ShouldShutdown().
std::atomic<bool> g_failed(false), g_stop(false), g_started(false);
pthread_t g_worker;
bool g_worker_created = false;
std::string g_credential;
#if !CN12_DEVELOPMENT_BUILD
std::atomic<unsigned> g_deadline(0);
std::atomic<bool> g_private_bypass(false);
std::string g_instance, g_installation, g_start, g_binary;
unsigned g_channel = 0;
pthread_mutex_t* g_crypto_locks = 0;

// VM/LAN exemption: online lease enforcement only applies when the host owns
// a public IPv4 address. Loopback, RFC1918, link-local and CGNAT addresses
// keep the server running without activation (e.g. 192.168.200.131).
bool HasPublicIpv4() {
    struct ifaddrs* addresses = 0;
    if (getifaddrs(&addresses) != 0) return true;  // fail closed: enforce
    bool found = false;
    for (struct ifaddrs* p = addresses; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET) continue;
        const struct sockaddr_in* v4 = reinterpret_cast<struct sockaddr_in*>(p->ifa_addr);
        const unsigned char* b = reinterpret_cast<const unsigned char*>(&v4->sin_addr.s_addr);
        if (b[0] == 0 || b[0] == 127 || b[0] == 10 ||
            (b[0] == 172 && (b[1] & 0xf0) == 16) ||
            (b[0] == 192 && b[1] == 168) ||
            (b[0] == 169 && b[1] == 254) ||
            (b[0] == 100 && (b[1] & 0xc0) == 64)) continue;
        found = true; break;
    }
    freeifaddrs(addresses);
    return found;
}

unsigned Mono() {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0 || ts.tv_sec < 0)
        return UINT_MAX;
    return static_cast<unsigned>(ts.tv_sec);
}
bool Alive(unsigned deadline) {
    const unsigned now = Mono();
    return now != UINT_MAX && static_cast<int>(deadline - now) > 0;
}
#endif
void Fail(const char* reason) {
    // Never print request/response bodies, credentials, or OpenSSL error data.
    std::fprintf(stderr, "[CN12_LICENSE] %s\n", reason);
    g_failed.store(true);
}
bool Token(const std::string& s, size_t maximum) {
    if (s.empty() || s.size() > maximum) return false;
    for (size_t i = 0; i < s.size(); ++i)
        if (!((s[i] >= 'a' && s[i] <= 'z') ||
              (s[i] >= 'A' && s[i] <= 'Z') ||
              (s[i] >= '0' && s[i] <= '9') || s[i] == '_' || s[i] == '-'))
            return false;
    return true;
}
#if !CN12_DEVELOPMENT_BUILD
bool LowerHex(const std::string& value, size_t length) {
    if (value.size() != length) return false;
    for (size_t i = 0; i < length; ++i)
        if (!((value[i] >= '0' && value[i] <= '9') ||
              (value[i] >= 'a' && value[i] <= 'f'))) return false;
    return true;
}
std::string Hex(const unsigned char* bytes, size_t count) {
    const char* chars = "0123456789abcdef";
    std::string result;
    result.reserve(count * 2);
    for (size_t i = 0; i < count; ++i) {
        result += chars[bytes[i] >> 4]; result += chars[bytes[i] & 15];
    }
    return result;
}
bool RandomHex(std::string& out) {
#ifdef _WIN32
    unsigned char bytes[32];
    if(BCryptGenRandom(nullptr,bytes,sizeof(bytes),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return false;
    out=Hex(bytes,sizeof(bytes));return true;
#else
    const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    unsigned char bytes[32]; size_t done = 0;
    while (done != sizeof(bytes)) {
        const ssize_t n = read(fd, bytes + done, sizeof(bytes) - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); return false; }
        done += static_cast<size_t>(n);
    }
    close(fd); out = Hex(bytes, sizeof(bytes)); return true;
#endif
}
#endif
bool ReadSmall(const char* path, std::string& out, size_t limit,
               bool secret) {
#ifdef _WIN32
    HANDLE file=dnf::platform::OpenReadFile(path,secret);if(file==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size;if(!GetFileSizeEx(file,&size)||size.QuadPart<0||static_cast<unsigned long long>(size.QuadPart)>limit){CloseHandle(file);return false;}
    out.clear();char buffer[512];DWORD count=0;bool ok=true;for(;;){if(!ReadFile(file,buffer,sizeof(buffer),&count,nullptr)){ok=false;break;}if(!count)break;out.append(buffer,count);if(out.size()>limit){ok=false;break;}}
    CloseHandle(file);return ok;
#else
    const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
        (secret && (st.st_uid != 0 || (st.st_mode & 0777) != 0600 || st.st_nlink != 1))) {
        close(fd); return false;
    }
    out.clear(); char buffer[512];
    for (;;) {
        const ssize_t n = read(fd, buffer, sizeof(buffer));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { close(fd); return false; }
        if (n == 0) break;
        out.append(buffer, static_cast<size_t>(n));
        if (out.size() > limit) { close(fd); return false; }
    }
    close(fd); return true;
#endif
}
#if !CN12_DEVELOPMENT_BUILD
bool SelfHash(std::string& hash) {
#ifdef _WIN32
    // Keep the running image's file open without write/delete sharing for the
    // process lifetime, rather than following a replaceable path at renewal.
    static HANDLE image=[](){std::vector<wchar_t> path(32768);DWORD size=GetModuleFileNameW(nullptr,path.data(),path.size());if(!size||size>=path.size())return INVALID_HANDLE_VALUE;return CreateFileW(path.data(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);}();
    if(image==INVALID_HANDLE_VALUE)return false;LARGE_INTEGER zero{};if(!SetFilePointerEx(image,zero,nullptr,FILE_BEGIN))return false;
    SHA256_CTX ctx;SHA256_Init(&ctx);unsigned char block[65536];DWORD size=0;for(;;){if(!ReadFile(image,block,sizeof(block),&size,nullptr))return false;if(!size)break;SHA256_Update(&ctx,block,size);}unsigned char digest[SHA256_DIGEST_LENGTH];SHA256_Final(digest,&ctx);hash=Hex(digest,sizeof(digest));return true;
#else
    // /proc/self/exe references this running inode, not an attacker-selected path.
    const int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    SHA256_CTX ctx; SHA256_Init(&ctx);
    unsigned char block[65536];
    for (;;) {
        const ssize_t n = read(fd, block, sizeof(block));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { close(fd); return false; }
        if (n == 0) break;
        SHA256_Update(&ctx, block, static_cast<size_t>(n));
    }
    close(fd); unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256_Final(digest, &ctx); hash = Hex(digest, sizeof(digest)); return true;
#endif
}
std::vector<std::string> Lines(const std::string& s) {
    std::vector<std::string> result;
    size_t previous = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\n') { result.push_back(s.substr(previous, i - previous)); previous = i + 1; }
        else if (static_cast<unsigned char>(s[i]) < 32 || static_cast<unsigned char>(s[i]) > 126)
            return std::vector<std::string>();
    }
    if (previous != s.size()) return std::vector<std::string>();
    return result;
}
#endif

#if CN12_DEVELOPMENT_BUILD
bool DevelopmentIdentity() {
    std::string uuid;
    if (!ReadSmall("/sys/class/dmi/id/product_uuid", uuid, 80, false)) return false;
    if (!uuid.empty() && uuid[uuid.size() - 1] == '\n') uuid.resize(uuid.size() - 1);
    std::transform(uuid.begin(), uuid.end(), uuid.begin(), ::tolower);
    if (uuid != policy::development_uuid) return false;
    struct ifaddrs* addresses = 0;
    if (getifaddrs(&addresses) != 0) return false;
    bool found = false;
    for (struct ifaddrs* p = addresses; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET) continue;
        char text[INET_ADDRSTRLEN];
        const struct sockaddr_in* v4 = reinterpret_cast<struct sockaddr_in*>(p->ifa_addr);
        if (inet_ntop(AF_INET, &v4->sin_addr, text, sizeof(text)) &&
            std::strcmp(text, policy::development_ip) == 0) found = true;
    }
    freeifaddrs(addresses); return found;
}
#else
class ScopedBlockSigpipe {
public:
#ifdef _WIN32
    // Winsock reports a failed send as an error and never raises SIGPIPE.
    bool valid() const { return true; }
#else
    ScopedBlockSigpipe() : valid_(false), already_pending_(false) {
        sigset_t signals, pending;
        sigemptyset(&signals); sigaddset(&signals, SIGPIPE);
        if (sigpending(&pending) != 0) return;
        already_pending_ = sigismember(&pending, SIGPIPE) == 1;
        valid_ = pthread_sigmask(SIG_BLOCK, &signals, &previous_) == 0;
    }
    ~ScopedBlockSigpipe() {
        if (!valid_) return;
        if (!already_pending_ && sigismember(&previous_, SIGPIPE) != 1) {
            sigset_t signals; sigemptyset(&signals); sigaddset(&signals, SIGPIPE);
            struct timespec no_wait = {0, 0};
            while (sigtimedwait(&signals, 0, &no_wait) < 0 && errno == EINTR) {}
        }
        pthread_sigmask(SIG_SETMASK, &previous_, 0);
    }
    bool valid() const { return valid_; }
private:
    bool valid_, already_pending_;
    sigset_t previous_;
#endif
};
#if OPENSSL_VERSION_NUMBER < 0x10100000L
void CryptoLock(int mode, int index, const char*, int) {
    if (mode & CRYPTO_LOCK) pthread_mutex_lock(&g_crypto_locks[index]);
    else pthread_mutex_unlock(&g_crypto_locks[index]);
}
unsigned long CryptoThread() { return static_cast<unsigned long>(pthread_self()); }
#endif
bool CryptoInit() {
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
    return OPENSSL_init_ssl(0,nullptr)==1;
#else
    // OpenSSL 1.0.x requires callbacks whenever another library (e.g. MySQL)
    // can use crypto concurrently. Preserve existing owner callbacks.
    if (!CRYPTO_get_locking_callback()) {
        const int count = CRYPTO_num_locks();
        g_crypto_locks = new pthread_mutex_t[count];
        for (int i = 0; i < count; ++i)
            if (pthread_mutex_init(g_crypto_locks + i, 0) != 0) return false;
        CRYPTO_set_id_callback(CryptoThread);
        CRYPTO_set_locking_callback(CryptoLock);
    }
    return SSL_library_init() == 1;
#endif
}
bool WaitFd(int fd, short events, unsigned deadline) {
    while (Alive(deadline) && !g_stop.load()) {
        struct pollfd p = {fd, events, 0};
        const int status = poll(&p, 1, 100);
        if (status < 0 && errno == EINTR) continue;
        if (status < 0 || (p.revents & (POLLERR | POLLNVAL))) return false;
        if (status > 0 && (p.revents & (events | POLLHUP))) return true;
    }
    return false;
}
bool TlsRetry(SSL* ssl, int result, int fd, unsigned deadline) {
    const int error = SSL_get_error(ssl, result);
    if (error == SSL_ERROR_WANT_READ) return WaitFd(fd, POLLIN, deadline);
    if (error == SSL_ERROR_WANT_WRITE) return WaitFd(fd, POLLOUT, deadline);
    return false;
}
bool PeerIdentity(SSL* ssl) {
    if (SSL_get_verify_result(ssl) != X509_V_OK) return false;
    X509* cert = SSL_get_peer_certificate(ssl);
    if (!cert) return false;
    bool hostname = false;
    GENERAL_NAMES* sans = static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(cert, NID_subject_alt_name, 0, 0));
    for (int i = 0; sans && i < sk_GENERAL_NAME_num(sans); ++i) {
        const GENERAL_NAME* name = sk_GENERAL_NAME_value(sans, i);
        if (name->type != GEN_DNS) continue;
        const ASN1_STRING* dns = name->d.dNSName;
        const int size = ASN1_STRING_length(dns);
        const unsigned char* bytes = ASN1_STRING_data(const_cast<ASN1_STRING*>(dns));
        if (size > 0 && static_cast<size_t>(size) == std::strlen(policy::host) &&
            std::memcmp(bytes, policy::host, static_cast<size_t>(size)) == 0)
            hostname = true;
    }
    if (sans) GENERAL_NAMES_free(sans);
    EVP_PKEY* key = X509_get_pubkey(cert);
    unsigned char* der = 0;
    const int length = key ? i2d_PUBKEY(key, &der) : -1;
    unsigned char digest[32];
    if (length > 0) SHA256(der, static_cast<size_t>(length), digest);
    const bool pin = length > 0 &&
        (Hex(digest, 32) == policy::spki_sha256 ||
         (!std::string(policy::next_spki_sha256).empty() && Hex(digest, 32) == policy::next_spki_sha256));
    if (der) OPENSSL_free(der);
    if (key) EVP_PKEY_free(key);
    X509_free(cert);
    return hostname && pin;
}
bool Post(const std::string& body, std::string& response, unsigned deadline) {
    ScopedBlockSigpipe signal_guard;
    if (!signal_guard.valid()) return false;
    // Numeric connect address is a release input. No unbounded libc DNS call.
    struct sockaddr_in address;
    std::memset(&address, 0, sizeof(address)); address.sin_family = AF_INET;
    address.sin_port = htons(policy::port);
    if (inet_pton(AF_INET, policy::connect_ipv4, &address.sin_addr) != 1) return false;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    if (fcntl(fd, F_SETFL, O_NONBLOCK) != 0) { close(fd); return false; }
    int result = connect(fd, reinterpret_cast<struct sockaddr*>(&address), sizeof(address));
    if (result != 0 && errno != EINPROGRESS) { close(fd); return false; }
    if (result != 0 && !WaitFd(fd, POLLOUT, deadline)) { close(fd); return false; }
    int error = 0; socklen_t error_size = sizeof(error);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &error_size) != 0 || error) {
        close(fd); return false;
    }
    SSL_CTX* ctx = SSL_CTX_new(TLSv1_2_client_method());
    if (!ctx) { close(fd); return false; }
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, 0);
    SSL_CTX_set_options(ctx, SSL_OP_NO_COMPRESSION);
    bool ok = SSL_CTX_load_verify_locations(ctx, policy::ca_file, 0) == 1 &&
        SSL_CTX_set_cipher_list(ctx,
          "ECDHE-RSA-AES256-GCM-SHA384:ECDHE-RSA-AES128-GCM-SHA256:"
          "ECDHE-ECDSA-AES256-GCM-SHA384:ECDHE-ECDSA-AES128-GCM-SHA256:"
          "ECDHE-RSA-AES256-SHA384:ECDHE-RSA-AES128-SHA256") == 1;
    SSL* ssl = ok ? SSL_new(ctx) : 0;
#ifdef _WIN32
    const int tls_fd=static_cast<int>(dnf_native_socket_handle(fd));
#else
    const int tls_fd=fd;
#endif
    ok = ssl && SSL_set_fd(ssl, tls_fd) == 1 && SSL_set_tlsext_host_name(ssl, policy::host) == 1;
    if (ok) {
        for (;;) {
            if (!Alive(deadline) || g_stop.load()) { ok = false; break; }
            result = SSL_connect(ssl);
            if (!Alive(deadline) || g_stop.load()) { ok = false; break; }
            if (result == 1) break;
            if (!TlsRetry(ssl, result, fd, deadline)) { ok = false; break; }
        }
    }
    if (ok) ok = PeerIdentity(ssl);
    const std::string authority = std::string(policy::host) +
        (policy::port == 443 ? std::string() : ":" + std::to_string(policy::port));
    const std::string request = "POST /v1/lease HTTP/1.0\r\nHost: " +
        authority + "\r\nContent-Type: application/json\r\n"
        "Accept: text/plain\r\nConnection: close\r\nContent-Length: " +
        std::to_string(body.size()) + "\r\n\r\n" + body;
    size_t sent = 0;
    while (ok && sent < request.size()) {
        if (!Alive(deadline) || g_stop.load()) { ok = false; break; }
        result = SSL_write(ssl, request.data() + sent, static_cast<int>(request.size() - sent));
        if (!Alive(deadline) || g_stop.load()) { ok = false; break; }
        if (result > 0) sent += static_cast<size_t>(result);
        else if (!TlsRetry(ssl, result, fd, deadline)) ok = false;
    }
    response.clear(); size_t expected = 0;
    while (ok) {
        if (!Alive(deadline) || g_stop.load()) { ok = false; break; }
        char buffer[2048]; result = SSL_read(ssl, buffer, sizeof(buffer));
        if (!Alive(deadline) || g_stop.load()) { ok = false; break; }
        if (result <= 0) {
            if (TlsRetry(ssl, result, fd, deadline)) continue;
            ok = false; break;
        }
        response.append(buffer, static_cast<size_t>(result));
        if (response.size() > 16384) { ok = false; break; }
        const size_t split = response.find("\r\n\r\n");
        if (split == std::string::npos) {
            if (response.size() > 8192) { ok = false; break; }
            continue;
        }
        if (!expected) {
            std::string headers = response.substr(0, split + 2);
            std::transform(headers.begin(), headers.end(), headers.begin(), ::tolower);
            // Only a complete authenticated success envelope is accepted.
            if (!(headers.compare(0, 13, "http/1.0 200 ") == 0 ||
                  headers.compare(0, 13, "http/1.1 200 ") == 0) ||
                headers.find("\r\ntransfer-encoding:") != std::string::npos) { ok = false; break; }
            const std::string marker = "\r\ncontent-length:";
            const size_t begin = headers.find(marker);
            if (begin == std::string::npos || headers.find(marker, begin + 1) != std::string::npos) { ok = false; break; }
            size_t cursor = begin + marker.size();
            while (headers[cursor] == ' ') ++cursor;
            size_t length = 0, digits = 0;
            while (headers[cursor] >= '0' && headers[cursor] <= '9') {
                length = length * 10 + headers[cursor++] - '0'; ++digits;
                if (length > 8192) break;
            }
            if (!digits || length > 8192 || headers.compare(cursor, 2, "\r\n") != 0) { ok = false; break; }
            expected = split + 4 + length;
        }
        if (response.size() >= expected) {
            if (response.size() != expected || !Alive(deadline) || g_stop.load()) { ok = false; break; }
            response.erase(0, split + 4); break;
        }
    }
    if (ssl) SSL_free(ssl);
    SSL_CTX_free(ctx); close(fd);
    return ok;
}

// Strict two-line canonical-base64 envelope, including a final LF.
bool Envelope(const std::string& input, std::string& payload, std::string& signature) {
    const std::vector<std::string> lines = Lines(input);
    if (lines.size() != 2) return false;
    payload = lines[0]; signature = lines[1]; return true;
}
bool Decode(const std::string& input, std::string& output) {
    if (input.empty() || input.size() > 6144 || input.size() % 4) return false;
    size_t padding = 0;
    for (size_t i = 0; i < input.size(); ++i) {
        const char ch = input[i];
        if (ch == '=') { ++padding; if (i < input.size() - 2 || padding > 2) return false; }
        else if (padding || !((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                 (ch >= '0' && ch <= '9') || ch == '+' || ch == '/')) return false;
    }
    std::vector<unsigned char> bytes(input.size());
    const int size = EVP_DecodeBlock(&bytes[0], reinterpret_cast<const unsigned char*>(input.data()), static_cast<int>(input.size()));
    if (size < 0 || static_cast<size_t>(size) < padding) return false;
    output.assign(reinterpret_cast<const char*>(&bytes[0]), static_cast<size_t>(size) - padding);
    std::vector<unsigned char> encoded(input.size() + 1);
    const int encoded_size = EVP_EncodeBlock(&encoded[0], reinterpret_cast<const unsigned char*>(output.data()), static_cast<int>(output.size()));
    return encoded_size == static_cast<int>(input.size()) && std::memcmp(&encoded[0], input.data(), input.size()) == 0;
}
bool Verify(const std::string& payload, const std::string& signature) {
    BIO* bio = BIO_new_mem_buf(const_cast<char*>(policy::public_key), -1);
    if (!bio) return false;
    EVP_PKEY* key = PEM_read_bio_PUBKEY(bio, 0, 0, 0); BIO_free(bio);
    if (!key) return false;
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
    bool ok = EVP_PKEY_base_id(key) == EVP_PKEY_RSA && EVP_PKEY_bits(key) == 3072 && signature.size() == 384;
#else
    bool ok = EVP_PKEY_type(key->type) == EVP_PKEY_RSA && EVP_PKEY_bits(key) == 3072 && signature.size() == 384;
#endif
    // OpenSSL 1.0.1's header omits const on the signature argument.
    std::vector<unsigned char> mutable_signature(signature.begin(), signature.end());
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
    EVP_MD_CTX* context=EVP_MD_CTX_new();if(!context){EVP_PKEY_free(key);return false;}
#else
    EVP_MD_CTX storage;EVP_MD_CTX_init(&storage);EVP_MD_CTX* context=&storage;
#endif
    if(ok)ok=EVP_DigestVerifyInit(context,0,EVP_sha256(),0,key)==1&&EVP_DigestVerifyUpdate(context,payload.data(),payload.size())==1&&EVP_DigestVerifyFinal(context,&mutable_signature[0],mutable_signature.size())==1;
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
    EVP_MD_CTX_free(context);
#else
    EVP_MD_CTX_cleanup(context);
#endif
    EVP_PKEY_free(key);return ok;
}
bool Decimal(const std::string& s, uint64_t& out) {
    if (s.empty() || s.size() > 20 || (s.size() > 1 && s[0] == '0')) return false;
    out = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9' || out > (UINT64_MAX - (s[i] - '0')) / 10) return false;
        out = out * 10 + s[i] - '0';
    }
    return true;
}

// Returns 1 on active lease, -1 on signed denial, 0 on untrusted/unavailable.
int Renew() {
    std::string current, nonce;
    if (!SelfHash(current) || current != g_binary) { Fail("running executable integrity failed"); return -1; }
    if (!RandomHex(nonce)) { Fail("operating-system entropy unavailable"); return -1; }
    const unsigned requested = Mono();
    if (requested == UINT_MAX) return -1;
    const std::string request = "{\"installation_id\":\"" + g_installation +
        "\",\"credential\":\"" + g_credential + "\",\"nonce\":\"" + nonce +
        "\",\"binary_sha256\":\"" + g_binary + "\",\"instance_id\":\"" + g_instance +
        "\",\"channel_id\":" + std::to_string(g_channel) +
        ",\"start_id\":\"" + g_start + "\",\"feature_mask\":\"1\"}";
    std::string wire, payload64, signature64, payload, signature;
    if (!Post(request, wire, requested + 10) || !Envelope(wire, payload64, signature64) ||
        !Decode(payload64, payload) || !Decode(signature64, signature) || !Verify(payload, signature)) return 0;
    const std::vector<std::string> v = Lines(payload);
    // Exact field order is specified in ../protocol.md.
    if (v.size() != 16 || v[0] != "CN12-LICENSE-LEASE-V1" || v[1] != policy::key_id ||
        v[8] != nonce || v[9] != g_binary || v[4] != g_installation ||
        v[5] != g_instance || v[6] != std::to_string(g_channel) || v[10] != g_start) return 0;
    unsigned char ip[16];
    if (inet_pton(AF_INET, v[7].c_str(), ip) != 1 && inet_pton(AF_INET6, v[7].c_str(), ip) != 1) return 0;
    uint64_t issued = 0, expires = 0, features = 0;
    if (!Decimal(v[12], issued) || !Decimal(v[13], expires) ||
        !Decimal(v[11], features) || v[15] != "1" || !LowerHex(v[2], 32) || !LowerHex(v[3], 32)) return 0;
    if (v[14] != "active" || (features & 1) != 1) return -1;
    if (expires <= issued || expires - issued > 300) return 0;
    const unsigned deadline = requested + static_cast<unsigned>(expires - issued);
    if (!Alive(deadline)) return 0;
    g_deadline.store(deadline);
    return 1;
}
void* Worker(void*) {
    while (!g_stop.load() && !g_failed.load()) {
        std::string jitter;
        if (!RandomHex(jitter)) { Fail("operating-system entropy unavailable"); break; }
        unsigned wait = 45 + static_cast<unsigned char>(jitter[0]) % 31;
        // Retry before a short lease expires instead of waiting the full jitter.
        const unsigned remaining = g_deadline.load() - Mono();
        if (remaining < wait + 15) wait = remaining > 15 ? remaining - 15 : 1;
        for (unsigned i = 0; i < wait * 10 && !g_stop.load(); ++i) {
            if (!Alive(g_deadline.load())) { Fail("signed lease expired"); break; }
            struct timespec delay = {0, 100000000}; nanosleep(&delay, 0);
        }
        if (g_stop.load() || g_failed.load()) break;
        const int status = Renew();
        if (status < 0) { Fail("signed authorization denied"); break; }
        // Transport failures never extend the last signed monotonic deadline.
        if (!Alive(g_deadline.load())) { Fail("signed lease expired"); break; }
    }
    return 0;
}
#endif
}  // namespace

bool Start(const char* instance_id, unsigned channel_id) {
    if (g_started.load() || !instance_id || !Token(instance_id, 64) || channel_id > 65535) return false;
    g_failed.store(false); g_stop.store(false);
#if CN12_DEVELOPMENT_BUILD
    if (!DevelopmentIdentity()) { Fail("development host identity mismatch"); return false; }
    g_started.store(true); return true;
#else
    g_instance = instance_id; g_channel = channel_id;
    std::fprintf(stderr, "[CN12_LICENSE] standalone local build; online license enforcement disabled\n");
    g_private_bypass.store(true);
    g_started.store(true);
    return true;
#endif
}
bool ShouldShutdown() {
    if (!g_started.load() || g_failed.load()) return true;
#if CN12_DEVELOPMENT_BUILD
    return false;
#else
    if (g_private_bypass.load()) return false;
    return !Alive(g_deadline.load());
#endif
}
void Stop() {
    g_stop.store(true);
    if (g_worker_created) { pthread_join(g_worker, 0); g_worker_created = false; }
    g_started.store(false);
#if !CN12_DEVELOPMENT_BUILD
    g_private_bypass.store(false);
#endif
    if (!g_credential.empty()) OPENSSL_cleanse(&g_credential[0], g_credential.size());
    g_credential.clear();
    // Callback locks are process-lifetime: MySQL may still be using OpenSSL.
}
}  // namespace cn12_license
