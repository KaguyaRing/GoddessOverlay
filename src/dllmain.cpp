#include <windows.h>

#include <cstring>

#include "hooks.h"

// UE4SS C++ mod entry points.
extern "C" __declspec(dllexport) void start_mod() {}
extern "C" __declspec(dllexport) void uninstall_mod() {}

namespace {
void BootMarker(const char* text) {
    HANDLE handle = CreateFileA("C:\\Users\\kaguyaring\\goddess_boot.txt",
                                FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(handle, text, static_cast<DWORD>(strlen(text)), &written, nullptr);
        WriteFile(handle, "\n", 1, &written, nullptr);
        CloseHandle(handle);
    }
}
}  // namespace

extern "C" BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    switch (reason) {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(module);
            BootMarker("attach");
            // Hooking and logging are deferred to a worker thread so that no
            // loader-lock-sensitive work happens inside DllMain.
            CreateThread(nullptr, 0, hooks::ThreadMain, nullptr, 0, nullptr);
            break;
        case DLL_PROCESS_DETACH:
            break;
        default:
            break;
    }
    return TRUE;
}
