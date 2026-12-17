#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace dnf { namespace nx {
// Original libnxencryption.so SHA-256:
// cd1d9db9700d581e40547ff609a26bcf04415198fe9f3e4ecfc910eefc437f76
// Offsets: Adler32 0x9d0; narrow encode/decode 0xaf8/0xc6e;
// wide encode/decode 0xe2e/0x113e. The final duplicate V is not copied.
static const char alphabet[] = "VEBLUSHJIYONG104PM78W6XZQATF5CR3V";

inline std::uint32_t adler32(const char* input, unsigned length) {
    std::uint32_t a = 1, b = 0;
    while (length) {
        unsigned block = length > 5550 ? 5550 : length;
        length -= block;
        unsigned pair = 0;
        do {
            // The vendor sums signed bytes, skips the high two bytes of each
            // UTF-32 unit, and restarts the pair counter at each 5550-byte block.
            a += static_cast<std::int8_t>(*input++);
            b += a;
            if (++pair > 1) { input += 2; pair = 0; }
        } while (--block);
        a = (a & 0xffffu) + 15u * (a >> 16);
        b = (b & 0xffffu) + 15u * (b >> 16);
    }
    if (a > 65520u) a -= 65521u;
    b = (b & 0xffffu) + 15u * (b >> 16);
    if (b > 65520u) b -= 65521u;
    return a | (b << 16);
}

inline unsigned nibble(std::uint32_t character, std::uint32_t key) {
    for (unsigned n = 0; n != 16; ++n)
        if (character == static_cast<unsigned char>(alphabet[n]) ||
            character == static_cast<unsigned char>(alphabet[n + 16]))
            return (n + 16u - (key & 15u)) % 16u;
    return 0; // Vendor behavior for an unrecognized character.
}

inline const char* encode(const char* input, char* output, std::uint32_t key) {
    std::size_t i = 0;
    for (; input[i]; ++i) {
        unsigned value = static_cast<unsigned char>(input[i]) ^ ((key >> (8 * (i % 4))) & 255u);
        output[2*i] = alphabet[16 * (std::rand() % 2) + (((value >> 4) + (key & 15u)) % 16u)];
        output[2*i+1] = alphabet[16 * (std::rand() % 2) + (((value & 15u) + (key & 15u)) % 16u)];
    }
    output[2*i] = 0;
    return output;
}

inline const char* decode(const char* input, char* output, std::uint32_t key) {
    std::size_t i = 0;
    for (; input[i]; i += 2) {
        unsigned value = 16u * nibble(static_cast<unsigned char>(input[i]), key) +
                         nibble(static_cast<unsigned char>(input[i+1]), key);
        output[i/2] = static_cast<char>(value ^ ((key >> (8 * ((i/2) % 4))) & 255u));
    }
    output[i/2] = 0;
    return output;
}

template<class Input,class Output>
const Output* encode_wide(const Input* input, Output* output, std::uint32_t key) {
    std::size_t i = 0;
    for (; input[i]; ++i) {
        unsigned value = (static_cast<std::uint32_t>(input[i]) & 65535u) ^ ((key >> (16 * (i % 2))) & 65535u);
        for (unsigned n = 0; n != 4; ++n)
            output[4*i+n] = static_cast<Output>(alphabet[16 * (std::rand() % 2) +
                (((value >> (12 - 4*n)) + (key & 15u)) % 16u)]);
    }
    output[4*i] = 0;
    return output;
}

template<class Character>
const Character* decode_wide(const Character* input, Character* output,
                             std::uint32_t key, std::uint32_t caller_word) {
    std::size_t i = 0;
    for (; input[i]; i += 4) {
        unsigned value = 0;
        for (unsigned n = 0; n != 4; ++n)
            value += nibble(static_cast<std::uint32_t>(input[i+n]), key) << (12 - 4*n);
        // The ELF's instruction at 0x1464 indexes DWORDs, not WORDs. For odd
        // characters it reads the caller's fourth stack argument. Capture that
        // word explicitly at the public i386 entry; never guess a key half.
        output[i/4] = static_cast<Character>(value ^ (((i/4) % 2) ? caller_word : key));
    }
    output[i/4] = 0;
    return output;
}
} }
