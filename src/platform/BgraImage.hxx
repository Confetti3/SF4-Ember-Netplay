#pragma once
#include <windows.h>
#include <d3d9.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

// A picture as 32-bit BGRA rows: a WIC image fitted to a side and copied
// out, and those rows made a D3D9 texture. The selection art
// (ui/SelectionArt.cxx) and System media's covers (SystemMedia.cxx,
// sf4e__MusicPanelView.cxx) share them.
namespace sf4e { namespace platform {
// `image`, `width` by `height`, at most `side` on its longest side (0 keeps
// its own size), into `bgra`; `width` and `height` become its size. On a
// failure `step` names it ("scale", "convert" or "copy") and `bgra` is empty.
inline HRESULT FitBgra(IWICImagingFactory* factory, IWICBitmapSource* image, UINT side, UINT& width, UINT& height,
    std::vector<std::uint8_t>& bgra, const char*& step) {
    Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    HRESULT hr = S_OK;
    IWICBitmapSource* source = image;
    if (side) {
        const double ratio = (std::min)(1.0, double(side) / (std::max)(width, height));
        width = (std::max)(1u, static_cast<UINT>(width * ratio));
        height = (std::max)(1u, static_cast<UINT>(height * ratio));
        step = "scale";
        if (FAILED(hr = factory->CreateBitmapScaler(&scaler)) || FAILED(hr = scaler->Initialize(image, width, height, WICBitmapInterpolationModeFant))) return hr;
        source = scaler.Get();
    }
    step = "convert";
    if (FAILED(hr = factory->CreateFormatConverter(&converter)) ||
        FAILED(hr = converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        return hr;
    step = "copy";
    bgra.resize(static_cast<std::size_t>(width) * height * 4);
    if (FAILED(hr = converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(bgra.size()), bgra.data()))) bgra.clear();
    return hr;
}
// The rows as a managed texture, which a device Reset keeps. On a failure
// `step` names it ("CreateTexture" or "LockRect") and `texture` is none.
inline HRESULT BgraTexture(IDirect3DDevice9* device, UINT width, UINT height, const std::uint8_t* bgra, IDirect3DTexture9** texture, const char*& step) {
    step = "CreateTexture";
    HRESULT hr = device->CreateTexture(width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, texture, nullptr);
    if (FAILED(hr)) { *texture = nullptr; return hr; }
    step = "LockRect";
    D3DLOCKED_RECT locked{};
    if (FAILED(hr = (*texture)->LockRect(0, &locked, nullptr, 0))) { (*texture)->Release(); *texture = nullptr; return hr; }
    for (UINT row = 0; row < height; ++row)
        std::memcpy(static_cast<unsigned char*>(locked.pBits) + row * locked.Pitch, bgra + static_cast<std::size_t>(row) * width * 4, static_cast<std::size_t>(width) * 4);
    (*texture)->UnlockRect(0);
    return S_OK;
}
} }
