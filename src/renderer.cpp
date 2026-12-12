#include "renderer.h"

#include "ipc.h"
#include "overlay.h"

#include <d3d11.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>

#include <atomic>
#include <chrono>
#include <vector>

using Microsoft::WRL::ComPtr;

// Declared in imgui_impl_win32.h but intentionally commented out there to
// avoid pulling <windows.h> into the header. Forward-declare it here.
extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

enum class Backend { None, D3D11, D3D12 };

Backend g_backend = Backend::None;
bool g_imguiReady = false;
bool g_needReinit = false;

HWND g_hwnd = nullptr;
WNDPROC g_originalWndProc = nullptr;
bool g_win32Ready = false;

LRESULT CALLBACK HookWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (g_imguiReady) {
        const bool isMouse = message >= WM_MOUSEFIRST && message <= WM_MOUSELAST;
        const bool isKey = message == WM_KEYDOWN || message == WM_KEYUP
            || message == WM_CHAR || message == WM_SYSKEYDOWN
            || message == WM_SYSKEYUP || message == WM_SYSCHAR
            || message == WM_UNICHAR;
        if (isMouse || isKey) {
            ImGui_ImplWin32_WndProcHandler(hwnd, message, wParam, lParam);
            if (overlay::Visible() && ImGui::GetCurrentContext()) {
                ImGuiIO& io = ImGui::GetIO();
                if ((isMouse && io.WantCaptureMouse) || (isKey && io.WantCaptureKeyboard)) {
                    return 0;
                }
            }
        }
    }
    if (g_originalWndProc) {
        return CallWindowProcW(g_originalWndProc, hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void InstallWindowHook() {
    if (g_win32Ready || !g_hwnd || !IsWindow(g_hwnd)) {
        return;
    }
    ImGui_ImplWin32_Init(g_hwnd);
    g_originalWndProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&HookWndProc)));
    g_win32Ready = true;
    ipc::Log("[render] Win32 input backend ready (hwnd %p)", g_hwnd);
}

ComPtr<ID3D11Device> g_dev11;
ComPtr<ID3D11DeviceContext> g_ctx11;
ComPtr<IDXGISwapChain3> g_sc11;
std::vector<ComPtr<ID3D11RenderTargetView>> g_rtv11;
UINT g_bufferCount11 = 0;

std::atomic<ID3D12CommandQueue*> g_queue{nullptr};
ComPtr<ID3D12Device> g_dev12;
ComPtr<IDXGISwapChain3> g_sc3;
ComPtr<ID3D12DescriptorHeap> g_rtvHeap;
ComPtr<ID3D12DescriptorHeap> g_srvHeap;
UINT g_rtvInc = 0;
UINT g_bufferCount12 = 0;
DXGI_FORMAT g_format12 = DXGI_FORMAT_UNKNOWN;

struct Frame12 {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12Resource> backBuffer;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
    UINT64 fenceValue = 0;
};
std::vector<Frame12> g_frames12;
ComPtr<ID3D12GraphicsCommandList> g_cmd12;
ComPtr<ID3D12Fence> g_fence12;
HANDLE g_fenceEvent = nullptr;
UINT64 g_fenceValue12 = 0;

std::chrono::steady_clock::time_point g_lastFrame;
bool g_insertDown = false;

void ReleaseD3D12Resources() {
    for (auto& frame : g_frames12) {
        frame.allocator.Reset();
        frame.backBuffer.Reset();
    }
    g_frames12.clear();
    g_cmd12.Reset();
    g_fence12.Reset();
    if (g_fenceEvent) {
        CloseHandle(g_fenceEvent);
        g_fenceEvent = nullptr;
    }
    g_rtvHeap.Reset();
    g_srvHeap.Reset();
    g_sc3.Reset();
}

void ShutdownBackend() {
    if (g_backend == Backend::D3D11) {
        ImGui_ImplDX11_Shutdown();
        g_rtv11.clear();
        g_sc11.Reset();
        g_ctx11.Reset();
        g_dev11.Reset();
    } else if (g_backend == Backend::D3D12) {
        ImGui_ImplDX12_Shutdown();
        ReleaseD3D12Resources();
        g_dev12.Reset();
    }
    g_backend = Backend::None;
}

bool InitD3D11(IDXGISwapChain* swapChain) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swapChain->GetDesc(&desc))) {
        return false;
    }
    const HRESULT deviceResult = swapChain->GetDevice(__uuidof(ID3D11Device),
                                                      reinterpret_cast<void**>(g_dev11.GetAddressOf()));
    ipc::Log("[render] D3D11 GetDevice hr=0x%08X buffers=%u format=%d effect=%d",
             deviceResult, desc.BufferCount, static_cast<int>(desc.BufferDesc.Format),
             static_cast<int>(desc.SwapEffect));
    if (FAILED(deviceResult)) {
        ipc::Log("[render] D3D11 GetDevice failed");
        return false;
    }
    g_dev11->GetImmediateContext(g_ctx11.GetAddressOf());
    g_hwnd = desc.OutputWindow;
    g_bufferCount11 = desc.BufferCount;
    if (g_bufferCount11 == 0 || g_bufferCount11 > 8) {
        g_bufferCount11 = 1;
    }
    swapChain->QueryInterface(IID_PPV_ARGS(g_sc11.GetAddressOf()));
    InstallWindowHook();

    g_rtv11.assign(g_bufferCount11, nullptr);

    if (!ImGui_ImplDX11_Init(g_dev11.Get(), g_ctx11.Get())) {
        ipc::Log("[render] ImGui DX11 init failed");
        return false;
    }
    g_backend = Backend::D3D11;
    ipc::Log("[render] D3D11 backend ready (%u buffers)", g_bufferCount11);
    return true;
}

bool InitD3D12(IDXGISwapChain* swapChain) {
    ID3D12CommandQueue* queue = g_queue.load();
    if (!queue) {
        return false;
    }
    if (FAILED(swapChain->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(g_dev12.GetAddressOf())))) {
        return false;
    }
    if (FAILED(swapChain->QueryInterface(IID_PPV_ARGS(g_sc3.GetAddressOf())))) {
        ipc::Log("[render] D3D12 QueryInterface IDXGISwapChain3 failed");
        return false;
    }

    DXGI_SWAP_CHAIN_DESC desc{};
    swapChain->GetDesc(&desc);
    g_hwnd = desc.OutputWindow;
    g_bufferCount12 = desc.BufferCount > 0 ? desc.BufferCount : 3;
    g_format12 = desc.BufferDesc.Format;
    InstallWindowHook();

    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = g_bufferCount12;
    if (FAILED(g_dev12->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(g_rtvHeap.GetAddressOf())))) {
        ipc::Log("[render] D3D12 RTV heap failed");
        return false;
    }
    g_rtvInc = g_dev12->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
    srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = 1;
    srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(g_dev12->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(g_srvHeap.GetAddressOf())))) {
        ipc::Log("[render] D3D12 SRV heap failed");
        return false;
    }

    g_frames12.resize(g_bufferCount12);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = g_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < g_bufferCount12; ++i) {
        if (FAILED(g_dev12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                   IID_PPV_ARGS(g_frames12[i].allocator.GetAddressOf())))) {
            ipc::Log("[render] D3D12 allocator failed");
            return false;
        }
        if (FAILED(g_sc3->GetBuffer(i, IID_PPV_ARGS(g_frames12[i].backBuffer.GetAddressOf())))) {
            ipc::Log("[render] D3D12 GetBuffer(%u) failed", i);
            return false;
        }
        g_frames12[i].rtv = rtv;
        g_dev12->CreateRenderTargetView(g_frames12[i].backBuffer.Get(), nullptr, rtv);
        rtv.ptr += g_rtvInc;
    }

    if (FAILED(g_dev12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                          g_frames12[0].allocator.Get(), nullptr,
                                          IID_PPV_ARGS(g_cmd12.GetAddressOf())))) {
        ipc::Log("[render] D3D12 command list failed");
        return false;
    }
    g_cmd12->Close();

    if (FAILED(g_dev12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(g_fence12.GetAddressOf())))) {
        ipc::Log("[render] D3D12 fence failed");
        return false;
    }
    g_fenceEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);

    D3D12_CPU_DESCRIPTOR_HANDLE srvCpu = g_srvHeap->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE srvGpu = g_srvHeap->GetGPUDescriptorHandleForHeapStart();
    if (!ImGui_ImplDX12_Init(g_dev12.Get(), static_cast<int>(g_bufferCount12), g_format12,
                             g_srvHeap.Get(), srvCpu, srvGpu)) {
        ipc::Log("[render] ImGui DX12 init failed");
        return false;
    }

    g_backend = Backend::D3D12;
    ipc::Log("[render] D3D12 backend ready (%u buffers, format %d)", g_bufferCount12, static_cast<int>(g_format12));
    return true;
}

void UpdateInput() {
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = "goddess_overlay";

    if (!g_hwnd) {
        return;
    }

    RECT client{};
    GetClientRect(g_hwnd, &client);
    const float clientWidth = static_cast<float>(client.right - client.left);
    const float clientHeight = static_cast<float>(client.bottom - client.top);
    if (clientWidth <= 0.0f || clientHeight <= 0.0f) {
        return;
    }

    POINT cursor{};
    GetCursorPos(&cursor);
    ScreenToClient(g_hwnd, &cursor);

    const float scaleX = io.DisplaySize.x / clientWidth;
    const float scaleY = io.DisplaySize.y / clientHeight;
    io.AddMousePosEvent(cursor.x * scaleX, cursor.y * scaleY);

    const bool leftDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    io.AddMouseButtonEvent(0, leftDown);
    io.AddFocusEvent(GetForegroundWindow() == g_hwnd);
}

void RenderD3D11(IDXGISwapChain* swapChain) {
    if (g_rtv11.empty() || !g_ctx11) {
        return;
    }

    UINT index = 0;
    if (g_sc11) {
        index = g_sc11->GetCurrentBackBufferIndex();
    }
    if (index >= g_rtv11.size()) {
        index = 0;
    }

    if (!g_rtv11[index]) {
        ComPtr<ID3D11Texture2D> buffer;
        const HRESULT bufferResult = swapChain->GetBuffer(index, IID_PPV_ARGS(&buffer));
        if (FAILED(bufferResult)) {
            ipc::Log("[render] D3D11 lazy GetBuffer(%u) hr=0x%08X", index, bufferResult);
            return;
        }
        if (FAILED(g_dev11->CreateRenderTargetView(buffer.Get(), nullptr,
                                                   g_rtv11[index].GetAddressOf()))) {
            ipc::Log("[render] D3D11 lazy CreateRenderTargetView failed");
            return;
        }
    }

    ComPtr<ID3D11RenderTargetView> currentRtv;
    g_ctx11->OMGetRenderTargets(1, currentRtv.GetAddressOf(), nullptr);
    D3D11_VIEWPORT oldViewport{};
    UINT viewportCount = 1;
    g_ctx11->RSGetViewports(&viewportCount, &oldViewport);

    ID3D11RenderTargetView* rtv = g_rtv11[index].Get();
    g_ctx11->OMSetRenderTargets(1, &rtv, nullptr);

    ImGuiIO& io = ImGui::GetIO();
    D3D11_VIEWPORT viewport{};
    viewport.Width = io.DisplaySize.x;
    viewport.Height = io.DisplaySize.y;
    viewport.MaxDepth = 1.0f;
    g_ctx11->RSSetViewports(1, &viewport);

    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    g_ctx11->OMSetRenderTargets(1, currentRtv.GetAddressOf(), nullptr);
    if (viewportCount > 0) {
        g_ctx11->RSSetViewports(1, &oldViewport);
    }
}

void RenderD3D12() {
    ID3D12CommandQueue* queue = g_queue.load();
    if (!queue || !g_sc3 || g_frames12.empty()) {
        return;
    }

    const UINT index = g_sc3->GetCurrentBackBufferIndex();
    if (index >= g_frames12.size()) {
        return;
    }
    Frame12& frame = g_frames12[index];

    if (frame.fenceValue != 0 && g_fence12->GetCompletedValue() < frame.fenceValue) {
        g_fence12->SetEventOnCompletion(frame.fenceValue, g_fenceEvent);
        WaitForSingleObject(g_fenceEvent, 1000);
    }

    frame.allocator->Reset();
    g_cmd12->Reset(frame.allocator.Get(), nullptr);

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = frame.backBuffer.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g_cmd12->ResourceBarrier(1, &barrier);

    g_cmd12->OMSetRenderTargets(1, &frame.rtv, FALSE, nullptr);

    ImGuiIO& io = ImGui::GetIO();
    D3D12_VIEWPORT viewport{};
    viewport.Width = io.DisplaySize.x;
    viewport.Height = io.DisplaySize.y;
    viewport.MaxDepth = 1.0f;
    D3D12_RECT scissor{0, 0, static_cast<LONG>(io.DisplaySize.x), static_cast<LONG>(io.DisplaySize.y)};
    g_cmd12->RSSetViewports(1, &viewport);
    g_cmd12->RSSetScissorRects(1, &scissor);

    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), g_cmd12.Get());

    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g_cmd12->ResourceBarrier(1, &barrier);
    g_cmd12->Close();

    ID3D12CommandList* lists[] = {g_cmd12.Get()};
    queue->ExecuteCommandLists(1, lists);

    const UINT64 value = ++g_fenceValue12;
    queue->Signal(g_fence12.Get(), value);
    frame.fenceValue = value;
}

}  // namespace

namespace renderer {

void SetCommandQueue(ID3D12CommandQueue* queue) {
    ID3D12CommandQueue* expected = nullptr;
    if (queue && g_queue.compare_exchange_strong(expected, queue)) {
        queue->AddRef();
        ipc::Log("[render] captured D3D12 command queue %p", queue);
    }
}

bool Ready() {
    return g_backend != Backend::None;
}

void EnsureInitialized(IDXGISwapChain* swapChain) {
    if (!swapChain) {
        return;
    }
    if (g_backend != Backend::None) {
        return;
    }
    if (g_needReinit) {
        ShutdownBackend();
        g_needReinit = false;
    }

    static ULONGLONG lastAttempt = 0;
    const ULONGLONG now = GetTickCount64();
    if (now - lastAttempt < 2000) {
        return;
    }
    lastAttempt = now;

    if (!g_imguiReady) {
        overlay::Initialize();
        g_imguiReady = true;
    }

    ComPtr<ID3D12Device> probe;
    const HRESULT probeResult = swapChain->GetDevice(__uuidof(ID3D12Device),
                                                     reinterpret_cast<void**>(probe.GetAddressOf()));
    ipc::Log("[render] probe D3D12 hr=0x%08X", probeResult);
    if (SUCCEEDED(probeResult)) {
        if (InitD3D12(swapChain)) {
            return;
        }
        ipc::Log("[render] D3D12 init pending (queue/device not ready)");
        return;
    }

    if (InitD3D11(swapChain)) {
        return;
    }
    ipc::Log("[render] no supported backend");
}

void Render(IDXGISwapChain* swapChain) {
    EnsureInitialized(swapChain);
    if (g_backend == Backend::None) {
        return;
    }

    DXGI_SWAP_CHAIN_DESC desc{};
    swapChain->GetDesc(&desc);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(desc.BufferDesc.Width),
                            static_cast<float>(desc.BufferDesc.Height));
    if (io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) {
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    float delta = std::chrono::duration<float>(now - g_lastFrame).count();
    g_lastFrame = now;
    if (delta <= 0.0f || delta > 0.5f) {
        delta = 1.0f / 60.0f;
    }
    io.DeltaTime = delta;

    const bool insertDown = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
    if (insertDown && !g_insertDown) {
        overlay::Toggle();
    }
    g_insertDown = insertDown;

    if (!overlay::Visible()) {
        return;
    }

    ClipCursor(nullptr);
    if (g_win32Ready) {
        ImGui_ImplWin32_NewFrame();
    } else {
        UpdateInput();
    }

    if (g_backend == Backend::D3D11) {
        ImGui_ImplDX11_NewFrame();
    } else {
        ImGui_ImplDX12_NewFrame();
    }

    ImGui::NewFrame();
    overlay::Render();
    ImGui::Render();

    if (g_backend == Backend::D3D11) {
        RenderD3D11(swapChain);
    } else {
        RenderD3D12();
    }
}

void OnResize() {
    if (g_backend == Backend::None) {
        return;
    }
    ShutdownBackend();
    g_needReinit = true;
}

}  // namespace renderer
