#pragma once

#include <d3d12.h>
#include <dxgi.h>

namespace renderer {
    void SetCommandQueue(ID3D12CommandQueue* queue);
    bool Ready();
    void EnsureInitialized(IDXGISwapChain* swapChain);
    void Render(IDXGISwapChain* swapChain);
    void OnResize();
}
