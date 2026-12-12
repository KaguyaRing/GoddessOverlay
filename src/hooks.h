#pragma once

#include <windows.h>

namespace hooks {
    DWORD WINAPI ThreadMain(LPVOID parameter);
    void Shutdown();
}
