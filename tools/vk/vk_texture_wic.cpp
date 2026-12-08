// The decoder behind vk1::decode_image_rgba8: Windows Imaging Component, because
// the block textures are PNGs and V1 will not vendor an image library for 16x16
// pixel art.
//
// V1 is Windows-only already (`_WIN32` is the only gate the project keeps for that
// kind of code), so the platform's own decoder is the cheapest honest dependency:
// it adds no file to the tree, no third-party licence and no build system work. The
// two pragmas are there because `SConstruct` names the link libraries V1 needs and
// this file is not the place to widen that list: `windowscodecs` holds the WIC
// factory and its pixel-format GUIDs, `ole32` the COM entry points.
//
// Everything is released by hand rather than through a smart pointer: this is one
// function, in one translation unit, and the release order is the whole of its
// resource handling.

#include "tools/vk/vk_texture_sources.hpp"

#ifdef _WIN32

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
// Before wincodec.h: the SDK declares the WIC CLSIDs with DEFINE_GUID rather than
// an extern, so without INITGUID the factory's CLSID is only an unresolved symbol
// for uuid.lib -- and this file adds no library beyond the two it names. There is
// no `WICImagingFactory` coclass in the header to take `__uuidof` of.
#include <initguid.h>
#include <wincodec.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

namespace {

template <typename T>
void release_com(T*& pointer) {
    if (pointer != nullptr) {
        pointer->Release();
        pointer = nullptr;
    }
}

} // namespace

bool decode_image_rgba8(const std::string& path, int& width, int& height,
                        std::vector<uint8_t>& out) {
    width = 0;
    height = 0;
    out.clear();

    // Refcounted per thread. S_FALSE means someone else already initialised this
    // apartment and RPC_E_CHANGED_MODE that another apartment exists; both are
    // usable, and only the first is ours to balance with CoUninitialize.
    const HRESULT initialised = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool owned = SUCCEEDED(initialised);

    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    bool decoded = false;

    HRESULT result = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      __uuidof(IWICImagingFactory),
                                      reinterpret_cast<void**>(&factory));
    if (SUCCEEDED(result) && factory != nullptr) {
        // The width of the widened path, not a fixed buffer: a texture pack can sit
        // in a directory deeper than anything a fixed array would hold.
        const int wide_length =
            MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
        std::vector<wchar_t> wide_path(wide_length > 0 ? static_cast<std::size_t>(wide_length) : 0u);
        if (wide_length > 0) {
            MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide_path.data(), wide_length);
            result = factory->CreateDecoderFromFilename(wide_path.data(), nullptr, GENERIC_READ,
                                                        WICDecodeMetadataCacheOnLoad, &decoder);
        } else {
            result = E_INVALIDARG;
        }
    }

    if (SUCCEEDED(result) && decoder != nullptr) {
        result = decoder->GetFrame(0, &frame);
    }
    if (SUCCEEDED(result) && frame != nullptr) {
        result = factory->CreateFormatConverter(&converter);
    }
    if (SUCCEEDED(result) && converter != nullptr) {
        // Straight to the array's format: 4 bytes a pixel, no palette, no VRAM
        // compression to undo, and alpha kept because the fragment shader cuts out
        // on it (a plant's crossed planes, a glass frame's holes).
        result = converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA,
                                       WICBitmapDitherTypeNone, nullptr, 0.0,
                                       WICBitmapPaletteTypeCustom);
    }

    if (SUCCEEDED(result) && converter != nullptr) {
        UINT pixel_width = 0;
        UINT pixel_height = 0;
        result = converter->GetSize(&pixel_width, &pixel_height);
        if (SUCCEEDED(result) && pixel_width > 0 && pixel_height > 0) {
            const std::size_t stride = static_cast<std::size_t>(pixel_width) * 4u;
            const std::size_t bytes = stride * static_cast<std::size_t>(pixel_height);
            out.resize(bytes);
            result = converter->CopyPixels(nullptr, static_cast<UINT>(stride),
                                           static_cast<UINT>(bytes), out.data());
            if (SUCCEEDED(result)) {
                width = static_cast<int>(pixel_width);
                height = static_cast<int>(pixel_height);
                decoded = true;
            }
        }
    }

    release_com(converter);
    release_com(frame);
    release_com(decoder);
    release_com(factory);
    if (owned) {
        CoUninitialize();
    }

    if (!decoded) {
        out.clear();
    }
    return decoded;
}

} // namespace vk1

#else

namespace vk1 {

bool decode_image_rgba8(const std::string&, int& width, int& height,
                        std::vector<uint8_t>& out) {
    // No decoder on this platform yet: every layer keeps the checker, which is what
    // the caller already does for a missing file, so the window still comes up.
    width = 0;
    height = 0;
    out.clear();
    return false;
}

} // namespace vk1

#endif // _WIN32
