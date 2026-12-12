#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

namespace {

DWORD FindProcessId(const wchar_t* processName) {
    DWORD pids[4096]{};
    DWORD bytesNeeded = 0;
    if (!EnumProcesses(pids, sizeof(pids), &bytesNeeded)) {
        wprintf(L"[injector] EnumProcesses failed: %lu\n", GetLastError());
        return 0;
    }

    const DWORD count = bytesNeeded / sizeof(DWORD);
    for (DWORD i = 0; i < count; ++i) {
        const DWORD pid = pids[i];
        if (pid == 0) {
            continue;
        }
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) {
            continue;
        }
        wchar_t path[MAX_PATH]{};
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(process, 0, path, &size)) {
            const wchar_t* base = wcsrchr(path, L'\\');
            base = base ? base + 1 : path;
            if (_wcsicmp(base, processName) == 0) {
                CloseHandle(process);
                return pid;
            }
        }
        CloseHandle(process);
    }
    return 0;
}

std::wstring GetDllPath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring full(path);
    const size_t slash = full.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        full = full.substr(0, slash + 1);
    }
    return full + L"GoddessOverlay.dll";
}

}  // namespace

int main(int argc, char** argv) {
    const wchar_t* target = L"PUKEY_GODDESS_SHOT_TRICK-Win64-Shipping.exe";

    DWORD pid = 0;
    if (argc > 1) {
        pid = static_cast<DWORD>(strtoul(argv[1], nullptr, 10));
    }
    if (pid == 0) {
        pid = FindProcessId(target);
    }

    const std::wstring dllPath = GetDllPath();
    if (GetFileAttributesW(dllPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        wprintf(L"[injector] DLL not found: %s\n", dllPath.c_str());
        return 1;
    }

    if (pid == 0) {
        wprintf(L"[injector] process not running: %s\n", target);
        return 1;
    }

    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION
                                     | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                                 FALSE, pid);
    if (!process) {
        wprintf(L"[injector] OpenProcess(pid %lu) failed: %lu\n", pid, GetLastError());
        return 1;
    }

    const SIZE_T size = (dllPath.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) {
        wprintf(L"[injector] VirtualAllocEx failed: %lu\n", GetLastError());
        CloseHandle(process);
        return 1;
    }

    if (!WriteProcessMemory(process, remote, dllPath.c_str(), size, nullptr)) {
        wprintf(L"[injector] WriteProcessMemory failed: %lu\n", GetLastError());
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
        CloseHandle(process);
        return 1;
    }

    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    auto loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(
        GetProcAddress(kernel32, "LoadLibraryW"));
    if (!loadLibrary) {
        wprintf(L"[injector] LoadLibraryW not found\n");
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
        CloseHandle(process);
        return 1;
    }

    HANDLE thread = CreateRemoteThread(process, nullptr, 0, loadLibrary, remote, 0, nullptr);
    if (!thread) {
        wprintf(L"[injector] CreateRemoteThread failed: %lu\n", GetLastError());
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
        CloseHandle(process);
        return 1;
    }

    WaitForSingleObject(thread, 10000);
    DWORD moduleBase = 0;
    GetExitCodeThread(thread, &moduleBase);

    CloseHandle(thread);
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);

    if (moduleBase == 0) {
        wprintf(L"[injector] LoadLibraryW returned null (injection failed)\n");
        return 1;
    }

    wprintf(L"[injector] injected into pid %lu, module base 0x%llX\n",
            pid, static_cast<unsigned long long>(moduleBase));
    return 0;
}
