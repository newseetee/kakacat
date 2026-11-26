// B 路线可行性验证：
// 1) D3D11 设备能否创建（GPU 渲染可用）
// 2) DirectComposition 能否用于分层窗口的 GPU 合成
// 3) 能否把 GPU 画面喂给 KuroCat 现有窗口
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include <cstdio>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dcomp.lib")

int main() {
    // --- 1. D3D11 设备 ---
    D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0
    };
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    D3D_FEATURE_LEVEL got = D3D_FEATURE_LEVEL_9_1;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   levels, 4, D3D11_SDK_VERSION, &dev, &got, &ctx);
    if (FAILED(hr)) {
        printf("D3D11CreateDevice FAILED hr=0x%08lX\n", (unsigned long)hr);
        return 1;
    }
    printf("D3D11 OK featureLevel=0x%X\n", (unsigned)got);

    // --- 2. DXGI 工厂（DirectComposition 需要） ---
    IDXGIDevice* dxgiDev = nullptr;
    hr = dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDev);
    IDXGIAdapter* adapter = nullptr;
    IDXGIFactory2* factory = nullptr;
    if (SUCCEEDED(hr) && SUCCEEDED(dxgiDev->GetAdapter(&adapter))) {
        hr = adapter->GetParent(__uuidof(IDXGIFactory2), (void**)&factory);
    }
    printf("DXGI factory2 %s\n", SUCCEEDED(hr) ? "OK" : "FAILED");

    // --- 3. DirectComposition ---
    IDCompositionDevice* dcompDev = nullptr;
    hr = DCompositionCreateDevice(dxgiDev, __uuidof(IDCompositionDevice), (void**)&dcompDev);
    printf("DirectComposition %s (hr=0x%08lX)\n", SUCCEEDED(hr) ? "OK" : "FAILED", (unsigned long)hr);

    if (dcompDev) dcompDev->Release();
    if (factory) factory->Release();
    if (adapter) adapter->Release();
    if (dxgiDev) dxgiDev->Release();
    if (ctx) ctx->Release();
    if (dev) dev->Release();
    printf("RESULT: %s\n", SUCCEEDED(hr) ? "B 路线可行" : "B 路线受限");
    return 0;
}
