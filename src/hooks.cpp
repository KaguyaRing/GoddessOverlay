#include "hooks.h"

#include "ipc.h"
#include "renderer.h"

#include <d3d11.h>
#include <d3d12.h>
#include <dxgi.h>
#include <MinHook.h>

#include <cstdint>
#include <cstring>
#include <string>

namespace {

using FnPresent = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using FnResizeBuffers = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using FnExecuteCommandLists = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);

FnPresent g_origPresent = nullptr;
FnResizeBuffers g_origResizeBuffers = nullptr;
FnExecuteCommandLists g_origExecuteCommandLists = nullptr;

bool AddressInModule(const void* address, const wchar_t* moduleName) {
    HMODULE module = GetModuleHandleW(moduleName);
    if (!module) {
        return false;
    }
    const auto* base = reinterpret_cast<const uint8_t*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }
    const auto* pointer = reinterpret_cast<const uint8_t*>(address);
    return pointer >= base && pointer < base + nt->OptionalHeader.SizeOfImage;
}

HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    renderer::Render(swapChain);
    return g_origPresent(swapChain, syncInterval, flags);
}

HRESULT STDMETHODCALLTYPE HookResizeBuffers(IDXGISwapChain* swapChain, UINT bufferCount, UINT width,
                                            UINT height, DXGI_FORMAT format, UINT swapChainFlags) {
    renderer::OnResize();
    return g_origResizeBuffers(swapChain, bufferCount, width, height, format, swapChainFlags);
}

void STDMETHODCALLTYPE HookExecuteCommandLists(ID3D12CommandQueue* queue, UINT count,
                                               ID3D12CommandList* const* lists) {
    if (queue) {
        const D3D12_COMMAND_QUEUE_DESC desc = queue->GetDesc();
        if (desc.Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            renderer::SetCommandQueue(queue);
        }
    }
    g_origExecuteCommandLists(queue, count, lists);
}

struct DummyContext {
    HWND window = nullptr;
    IDXGISwapChain* swapChain = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D12Device* device12 = nullptr;
    ID3D12CommandQueue* queue12 = nullptr;
};

void ReleaseDummy(DummyContext& dummy) {
    if (dummy.swapChain) dummy.swapChain->Release();
    if (dummy.context) dummy.context->Release();
    if (dummy.device) dummy.device->Release();
    if (dummy.device12) dummy.device12->Release();
    if (dummy.queue12) dummy.queue12->Release();
    if (dummy.window) DestroyWindow(dummy.window);
}

bool CreateDummySwapChain(DummyContext& dummy) {
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "GoddessOverlayDummyWindow";
    RegisterClassExA(&wc);

    dummy.window = CreateWindowExA(0, wc.lpszClassName, "", WS_OVERLAPPEDWINDOW,
                                  0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
    if (!dummy.window) {
        return false;
    }

    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 1;
    desc.BufferDesc.Width = 64;
    desc.BufferDesc.Height = 64;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = dummy.window;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    D3D_FEATURE_LEVEL level{};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                               levels, 2, D3D11_SDK_VERSION, &desc,
                                               &dummy.swapChain, &dummy.device, &level,
                                               &dummy.context);
    return SUCCEEDED(hr) && dummy.swapChain;
}

bool CreateDummyD3D12Queue(DummyContext& dummy) {
    HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dummy.device12));
    if (FAILED(hr)) {
        return false;
    }
    D3D12_COMMAND_QUEUE_DESC desc{};
    desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    hr = dummy.device12->CreateCommandQueue(&desc, IID_PPV_ARGS(&dummy.queue12));
    return SUCCEEDED(hr) && dummy.queue12;
}

bool InstallHooks() {
    if (MH_Initialize() != MH_OK) {
        ipc::Log("[hooks] MH_Initialize failed");
        return false;
    }

    DummyContext dummy{};
    if (!CreateDummySwapChain(dummy)) {
        ipc::Log("[hooks] dummy swap chain creation failed");
        ReleaseDummy(dummy);
        return false;
    }

    void** swapVtable = *reinterpret_cast<void***>(dummy.swapChain);
    void* present = swapVtable[8];
    void* resize = swapVtable[13];
    if (!AddressInModule(present, L"dxgi.dll")) {
        ipc::Log("[hooks] Present address is not in dxgi.dll");
        ReleaseDummy(dummy);
        return false;
    }

    if (MH_CreateHook(present, reinterpret_cast<LPVOID>(&HookPresent),
                      reinterpret_cast<LPVOID*>(&g_origPresent)) != MH_OK) {
        ipc::Log("[hooks] MH_CreateHook(Present) failed");
        ReleaseDummy(dummy);
        return false;
    }
    if (MH_CreateHook(resize, reinterpret_cast<LPVOID>(&HookResizeBuffers),
                      reinterpret_cast<LPVOID*>(&g_origResizeBuffers)) != MH_OK) {
        ipc::Log("[hooks] MH_CreateHook(ResizeBuffers) failed");
    }

    if (CreateDummyD3D12Queue(dummy)) {
        void** queueVtable = *reinterpret_cast<void***>(dummy.queue12);
        void* execute = queueVtable[10];
        // Agility SDK builds place the queue implementation in D3D12Core.dll,
        // while older builds use d3d12.dll. The vtable slot is the same.
        if (!AddressInModule(execute, L"d3d12.dll") && !AddressInModule(execute, L"D3D12Core.dll")) {
            ipc::Log("[hooks] ExecuteCommandLists address is outside known modules, hooking anyway");
        }
        if (MH_CreateHook(execute, reinterpret_cast<LPVOID>(&HookExecuteCommandLists),
                          reinterpret_cast<LPVOID*>(&g_origExecuteCommandLists)) != MH_OK) {
            ipc::Log("[hooks] MH_CreateHook(ExecuteCommandLists) failed");
        } else {
            ipc::Log("[hooks] ExecuteCommandLists hook installed at %p", execute);
        }
    } else {
        ipc::Log("[hooks] dummy D3D12 device/queue creation failed");
    }

    ReleaseDummy(dummy);

    if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        ipc::Log("[hooks] MH_EnableHook failed");
        return false;
    }
    ipc::Log("[hooks] hooks installed");
    return true;
}

}  // namespace

namespace hooks {

namespace {
void ThreadMarker(const char* text) {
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

DWORD WINAPI ThreadMain(LPVOID) {
    ThreadMarker("thread-start");
    ThreadMarker(ipc::BaseDir().c_str());
    const std::string logPath = ipc::BaseDir() + "\\GoddessOverlay.log";
    HANDLE probe = CreateFileA(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                               OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    ThreadMarker(probe == INVALID_HANDLE_VALUE ? "log-open-failed" : "log-open-ok");
    if (probe != INVALID_HANDLE_VALUE) {
        CloseHandle(probe);
    }
    ipc::Log("[hooks] bootstrap thread started");
    ThreadMarker("thread-after-log");
    InstallHooks();
    ThreadMarker("thread-after-install");
    return 0;
}

void Shutdown() {
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
}

}  // namespace hooks
