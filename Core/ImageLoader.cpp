#include <Core/ImageLoader.h>
#include <Core/DXHelper.h>

#include <cstdio>

namespace ImageLoader
{
    namespace
    {
        // 保证当前线程至少初始化过一次 COM（WIC 依赖 COM 组件）
        void EnsureComInitialized()
        {
            static thread_local bool s_initialized = false;
            if (!s_initialized)
            {
                const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                // S_OK / S_FALSE 表示成功；RPC_E_CHANGED_MODE 表示线程已被其他模式初始化，同样可正常使用 WIC
                if (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE)
                {
                    s_initialized = true;
                }
            }
        }
    }

    bool LoadRGBA8FromFile(const std::wstring& relativePath, ImageData& outData)
    {
        EnsureComInitialized();

        const std::wstring fullPath = DXHelper::ResolveProjectPath(relativePath);

        ComPtr<IWICImagingFactory> factory;
        DX_CHECK_RET(CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory)
        ));

        ComPtr<IWICBitmapDecoder> decoder;
        DX_CHECK_RET(factory->CreateDecoderFromFilename(
            fullPath.c_str(),
            nullptr,
            GENERIC_READ,
            WICDecodeMetadataCacheOnDemand,
            &decoder
        ));

        ComPtr<IWICBitmapFrameDecode> frame;
        DX_CHECK_RET(decoder->GetFrame(0, &frame));

        // 统一转换成 32 位 RGBA，免去手写各种像素格式转换表
        ComPtr<IWICFormatConverter> converter;
        DX_CHECK_RET(factory->CreateFormatConverter(&converter));
        DX_CHECK_RET(converter->Initialize(
            frame.Get(),
            GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom
        ));

        UINT width = 0;
        UINT height = 0;
        DX_CHECK_RET(converter->GetSize(&width, &height));

        const uint32_t rowPitch = width * 4;
        const size_t totalBytes = static_cast<size_t>(rowPitch) * height;

        outData.width = width;
        outData.height = height;
        outData.format = DXGI_FORMAT_R8G8B8A8_UNORM;
        outData.pixels.resize(totalBytes);

        DX_CHECK_RET(converter->CopyPixels(
            nullptr,
            rowPitch,
            static_cast<UINT>(totalBytes),
            outData.pixels.data()
        ));

        return true;
    }

    void CreateCheckerboard(uint32_t width, uint32_t height, ImageData& outData)
    {
        outData.width = width;
        outData.height = height;
        outData.format = DXGI_FORMAT_R8G8B8A8_UNORM;
        outData.pixels.resize(static_cast<size_t>(width) * height * 4);

        const uint32_t tileSize = (width >= 16) ? (width / 8) : 1;
        for (uint32_t y = 0; y < height; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                const bool bright = (((x / tileSize) + (y / tileSize)) % 2) == 0;
                const size_t idx = (static_cast<size_t>(y) * width + x) * 4;
                outData.pixels[idx + 0] = bright ? 245 : 40;
                outData.pixels[idx + 1] = bright ? 220 : 140;
                outData.pixels[idx + 2] = bright ? 160 : 210;
                outData.pixels[idx + 3] = 255;
            }
        }
    }
}
