#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include "dnf/platform/filesystem.hpp"
#include <windows.h>
#include <fstream>
#include <string>
#include <vector>

namespace dnf { namespace platform { namespace windows {
inline std::wstring EventName(const wchar_t* action, DWORD pid) {
    return std::wstring(L"Local\\dnf-service-") + action + L"-" + std::to_wstring(pid);
}
inline HANDLE& StopEvent() { static HANDLE handle = nullptr; return handle; }
inline bool StopRequested() {
    return StopEvent() && WaitForSingleObject(StopEvent(), 0) == WAIT_OBJECT_0;
}
inline BOOL WINAPI ConsoleHandler(DWORD control) {
    if (control == CTRL_C_EVENT || control == CTRL_BREAK_EVENT ||
        control == CTRL_CLOSE_EVENT || control == CTRL_SHUTDOWN_EVENT) {
        if (StopEvent()) SetEvent(StopEvent());
        return TRUE;
    }
    return FALSE;
}
inline std::wstring ExecutablePath(HANDLE process = nullptr) {
    std::vector<wchar_t> buffer(32768);
    DWORD size = static_cast<DWORD>(buffer.size());
    if (process) {
        if (!QueryFullProcessImageNameW(process, 0, buffer.data(), &size)) return L"";
    } else {
        size = GetModuleFileNameW(nullptr, buffer.data(), size);
        if (!size || size >= buffer.size()) return L"";
    }
    return std::wstring(buffer.data(), size);
}

// The open file owns the instance lock and is deleted by the kernel on exit.
// A PID alone is never treated as authority to stop an arbitrary process.
class Instance {
public:
    Instance() : file_(INVALID_HANDLE_VALUE), event_(nullptr) {}
    ~Instance() {
        if (event_) {
            SetConsoleCtrlHandler(ConsoleHandler, FALSE);
            StopEvent() = nullptr;
            CloseHandle(event_);
        }
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
    }
    bool Acquire(const std::string& path, std::string* error) {
        if (!MakeDirectory("./pid")) {
            if (error) *error = "cannot create ./pid";
            return false;
        }
        file_ = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE | 0x00010000u,
                            FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) {
            if (error) *error = "cannot lock PID file (instance already running or access denied)";
            return false;
        }
        event_ = CreateEventW(nullptr, TRUE, FALSE,
                              EventName(L"stop", GetCurrentProcessId()).c_str());
        if (!event_) {
            if (error) *error = "cannot create service stop event";
            return false;
        }
        StopEvent() = event_;
        SetConsoleCtrlHandler(ConsoleHandler, TRUE);
        const std::string pid = std::to_string(GetCurrentProcessId()) + "\n";
        DWORD written = 0;
        if (!SetFilePointerEx(file_, LARGE_INTEGER{}, nullptr, FILE_BEGIN) ||
            !SetEndOfFile(file_) || !WriteFile(file_, pid.data(), static_cast<DWORD>(pid.size()), &written, nullptr) ||
            written != pid.size() || !FlushFileBuffers(file_)) {
            if (error) *error = "cannot write PID file";
            return false;
        }
        return true;
    }
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;
private:
    HANDLE file_;
    HANDLE event_;
};

inline void MarkReady() {
    HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE,
                              EventName(L"ready", GetCurrentProcessId()).c_str());
    if (ready) { SetEvent(ready); CloseHandle(ready); }
}
inline int Stop(const std::string& path) {
    // FILE_FLAG_DELETE_ON_CLOSE on the owner's lock requires readers to share
    // DELETE as well; the CRT ifstream sharing mode cannot express that.
    HANDLE input = CreateFileA(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (input == INVALID_HANDLE_VALUE) return 1;
    char text[64]{};
    DWORD read = 0;
    bool readable = ReadFile(input, text, sizeof(text) - 1, &read, nullptr) != 0;
    CloseHandle(input);
    if (!readable || !read) return 1;
    char* end = nullptr;
    unsigned long value = std::strtoul(text, &end, 10);
    while (end && (*end == '\r' || *end == '\n' || *end == ' ')) ++end;
    if (!value || !end || *end || end == text) return 1;
    DWORD pid = value;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!process) return 1;
    const std::wstring expected = ExecutablePath();
    const std::wstring actual = ExecutablePath(process);
    if (expected.empty() || actual.empty() || _wcsicmp(expected.c_str(), actual.c_str())) {
        CloseHandle(process);
        return 1;
    }
    HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, EventName(L"stop", pid).c_str());
    bool signalled = event && SetEvent(event);
    if (event) CloseHandle(event);
    bool stopped = signalled && WaitForSingleObject(process, 15000) == WAIT_OBJECT_0;
    CloseHandle(process);
    return stopped ? 0 : 1;
}

inline int Start(const std::string& instance) {
    // Callers validate instance as ASCII [A-Za-z0-9_-] before reaching here.
    const std::wstring executable = ExecutablePath();
    if (executable.empty()) return 1;
    std::wstring command = L"\"" + executable + L"\" " +
        std::wstring(instance.begin(), instance.end()) + L" run";
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(0);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(executable.c_str(), mutable_command.data(), nullptr, nullptr,
                         FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr,
                         &startup, &child)) return 1;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, EventName(L"ready", child.dwProcessId).c_str());
    if (!ready) {
        TerminateProcess(child.hProcess, 1);
        CloseHandle(child.hThread); CloseHandle(child.hProcess);
        return 1;
    }
    ResumeThread(child.hThread);
    CloseHandle(child.hThread);
    HANDLE waits[] = {child.hProcess, ready};
    DWORD result = WaitForMultipleObjects(2, waits, FALSE, 15000);
    bool success = result == WAIT_OBJECT_0 + 1 &&
        WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT;
    if (!success && WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT) {
        HANDLE stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, EventName(L"stop", child.dwProcessId).c_str());
        if (stop) { SetEvent(stop); CloseHandle(stop); }
        if (WaitForSingleObject(child.hProcess, 3000) == WAIT_TIMEOUT) TerminateProcess(child.hProcess, 1);
    }
    CloseHandle(ready); CloseHandle(child.hProcess);
    return success ? 0 : 1;
}
} } }
#endif
