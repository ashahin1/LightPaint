#include "image_io.hpp"

namespace {
    ComPtr<IWICImagingFactory> g_wicFactory;

    std::wstring FormatNameFromGuid(const GUID& guid) {
        if (IsEqualGUID(guid, GUID_ContainerFormatPng))  return L"PNG";
        if (IsEqualGUID(guid, GUID_ContainerFormatJpeg)) return L"JPEG";
        if (IsEqualGUID(guid, GUID_ContainerFormatBmp))  return L"BMP";
        if (IsEqualGUID(guid, GUID_ContainerFormatGif))  return L"GIF";
        if (IsEqualGUID(guid, GUID_ContainerFormatTiff)) return L"TIFF";
        if (IsEqualGUID(guid, GUID_ContainerFormatIco))  return L"ICO";
        if (IsEqualGUID(guid, GUID_ContainerFormatWmp))  return L"JPEG XR";
        if (IsEqualGUID(guid, GUID_ContainerFormatWebp)) return L"WebP";
        return L"Image";
    }

    UINT GetPngClipboardFormat() {
        static UINT s_fmt = RegisterClipboardFormatW(L"PNG");
        return s_fmt;
    }

    bool DecodeFromDecoder(IWICBitmapDecoder* decoder, LoadedImage& outImg) {
        if (!decoder) return false;
        IWICImagingFactory* factory = ImageIO::GetWicFactory();
        if (!factory) return false;

        GUID containerGuid = {};
        decoder->GetContainerFormat(&containerGuid);
        outImg.formatName = FormatNameFromGuid(containerGuid);
        outImg.canSaveDirectly = false;
        if (IsEqualGUID(containerGuid, GUID_ContainerFormatPng))       { outImg.canSaveDirectly = true; outImg.saveFormat = ExportFormat::Png; }
        else if (IsEqualGUID(containerGuid, GUID_ContainerFormatJpeg)) { outImg.canSaveDirectly = true; outImg.saveFormat = ExportFormat::Jpeg; }
        else if (IsEqualGUID(containerGuid, GUID_ContainerFormatBmp))  { outImg.canSaveDirectly = true; outImg.saveFormat = ExportFormat::Bmp; }
        else if (IsEqualGUID(containerGuid, GUID_ContainerFormatTiff)) { outImg.canSaveDirectly = true; outImg.saveFormat = ExportFormat::Tiff; }
        else if (IsEqualGUID(containerGuid, GUID_ContainerFormatGif))  { outImg.canSaveDirectly = true; outImg.saveFormat = ExportFormat::Gif; }
        else if (IsEqualGUID(containerGuid, GUID_ContainerFormatWmp))  { outImg.canSaveDirectly = true; outImg.saveFormat = ExportFormat::Jxr; }

        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, &frame))) return false;

        UINT w = 0, h = 0;
        if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0 || w > 16384 || h > 16384) return false;

        // Apply EXIF orientation if present (for JPEGs from phones/cameras)
        ComPtr<IWICBitmapSource> source = frame;
        ComPtr<IWICMetadataQueryReader> meta;
        if (SUCCEEDED(frame->GetMetadataQueryReader(&meta)) && meta) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(meta->GetMetadataByName(L"/app1/ifd/{ushort=274}", &pv))) {
                USHORT orient = (pv.vt == VT_UI2) ? pv.uiVal : 1;
                WICBitmapTransformOptions opt = WICBitmapTransformRotate0;
                switch (orient) {
                    case 2: opt = WICBitmapTransformFlipHorizontal; break;
                    case 3: opt = WICBitmapTransformRotate180; break;
                    case 4: opt = WICBitmapTransformFlipVertical; break;
                    case 5: opt = static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal); break;
                    case 6: opt = WICBitmapTransformRotate90; break;
                    case 7: opt = static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal); break;
                    case 8: opt = WICBitmapTransformRotate270; break;
                    default: break;
                }
                if (opt != WICBitmapTransformRotate0) {
                    ComPtr<IWICBitmapFlipRotator> rot;
                    if (SUCCEEDED(factory->CreateBitmapFlipRotator(&rot)) &&
                        SUCCEEDED(rot->Initialize(frame.Get(), opt))) {
                        source = rot;
                        UINT rw = 0, rh = 0;
                        if (SUCCEEDED(source->GetSize(&rw, &rh)) && rw > 0 && rh > 0) { w = rw; h = rh; }
                    }
                }
            }
            PropVariantClear(&pv);
        }

        ComPtr<IWICFormatConverter> conv;
        if (FAILED(factory->CreateFormatConverter(&conv))) return false;
        if (FAILED(conv->Initialize(source.Get(), GUID_WICPixelFormat32bppBGRA,
                                    WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
            return false;
        }

        outImg.width = w;
        outImg.height = h;
        outImg.straightBgra.resize(static_cast<size_t>(w) * h);
        UINT stride = w * 4u;
        UINT bufSize = stride * h;
        if (FAILED(conv->CopyPixels(nullptr, stride, bufSize, reinterpret_cast<BYTE*>(outImg.straightBgra.data())))) {
            return false;
        }
        return true;
    }

    D2D1_COLOR_F ToD2DColorPremult(uint32_t bgra) {
        return D2D1::ColorF(
            Pixel::R(bgra) / 255.0f,
            Pixel::G(bgra) / 255.0f,
            Pixel::B(bgra) / 255.0f,
            Pixel::A(bgra) / 255.0f);
    }
}

namespace ImageIO {

bool EnsureWicInitialized() {
    if (g_wicFactory) return true;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&g_wicFactory));
    return SUCCEEDED(hr) && g_wicFactory != nullptr;
}

void ShutdownWic() {
    g_wicFactory.Reset();
}

IWICImagingFactory* GetWicFactory() {
    if (!g_wicFactory) EnsureWicInitialized();
    return g_wicFactory.Get();
}

const std::vector<ExportFormatInfo>& GetExportFormats() {
    static const std::vector<ExportFormatInfo> kFormats = {
        { ExportFormat::Png,  L"PNG Image (.png)",     L"PNG",  L".png",  L"PNG Image (*.png)\0*.png\0",                 GUID_ContainerFormatPng,  false, true  },
        { ExportFormat::Jpeg, L"JPEG Image (.jpg)",    L"JPEG", L".jpg",  L"JPEG Image (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0",  GUID_ContainerFormatJpeg, true,  false },
        { ExportFormat::Bmp,  L"BMP Bitmap (.bmp)",    L"BMP",  L".bmp",  L"BMP Image (*.bmp)\0*.bmp\0",                 GUID_ContainerFormatBmp,  false, true  },
        { ExportFormat::Tiff, L"TIFF Image (.tiff)",   L"TIFF", L".tiff", L"TIFF Image (*.tif;*.tiff)\0*.tif;*.tiff\0",  GUID_ContainerFormatTiff, false, true  },
        { ExportFormat::Gif,  L"GIF Image (.gif)",     L"GIF",  L".gif",  L"GIF Image (*.gif)\0*.gif\0",                 GUID_ContainerFormatGif,  false, false },
        { ExportFormat::Jxr,  L"JPEG XR (.jxr)",       L"JXR",  L".jxr",  L"JPEG XR Image (*.jxr)\0*.jxr\0",             GUID_ContainerFormatWmp,  true,  true  },
    };
    return kFormats;
}

bool FormatFromExtension(const std::wstring& extLower, ExportFormat& outFmt) {
    if (extLower == L".png")                                   { outFmt = ExportFormat::Png;  return true; }
    if (extLower == L".jpg" || extLower == L".jpeg" ||
        extLower == L".jpe" || extLower == L".jfif")           { outFmt = ExportFormat::Jpeg; return true; }
    if (extLower == L".bmp" || extLower == L".dib")            { outFmt = ExportFormat::Bmp;  return true; }
    if (extLower == L".tif" || extLower == L".tiff")           { outFmt = ExportFormat::Tiff; return true; }
    if (extLower == L".gif")                                   { outFmt = ExportFormat::Gif;  return true; }
    if (extLower == L".jxr" || extLower == L".wdp")            { outFmt = ExportFormat::Jxr;  return true; }
    return false;
}

bool IsSupportedOpenExtension(const std::wstring& extLower) {
    static const wchar_t* const kExts[] = {
        L".png", L".jpg", L".jpeg", L".jpe", L".jfif",
        L".bmp", L".dib", L".gif", L".tif", L".tiff",
        L".ico", L".webp", L".jxr", L".wdp"
    };
    for (auto* e : kExts) {
        if (extLower == e) return true;
    }
    return false;
}

bool LoadFromFile(const std::wstring& path, LoadedImage& outImg) {
    if (!EnsureWicInitialized()) return false;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(g_wicFactory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                       WICDecodeMetadataCacheOnLoad, &decoder))) {
        return false;
    }
    return DecodeFromDecoder(decoder.Get(), outImg);
}

bool DecodeFromMemory(const uint8_t* data, size_t sizeBytes, LoadedImage& outImg) {
    if (!data || sizeBytes == 0 || !EnsureWicInitialized()) return false;
    ComPtr<IWICStream> stream;
    if (FAILED(g_wicFactory->CreateStream(&stream))) return false;
    if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(sizeBytes)))) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(g_wicFactory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder))) {
        return false;
    }
    return DecodeFromDecoder(decoder.Get(), outImg);
}

bool EncodeToMemory(const std::vector<uint32_t>& straightBgra, uint32_t width, uint32_t height,
                    ExportFormat format, int quality, ExportMatte matte,
                    std::vector<uint8_t>& outBytes) {
    if (width == 0 || height == 0 || straightBgra.size() != static_cast<size_t>(width) * height) return false;
    if (!EnsureWicInitialized()) return false;

    const auto& formats = GetExportFormats();
    const ExportFormatInfo* info = nullptr;
    for (const auto& f : formats) {
        if (f.format == format) { info = &f; break; }
    }
    if (!info) return false;

    // Flatten if needed (JPEG always flattens; GIF flattens; others if user explicitly picked matte)
    bool needsFlatten = (!info->supportsAlpha) || (matte != ExportMatte::KeepAlpha);
    uint32_t matteRgb = (matte == ExportMatte::Black) ? Pixel::MakeBgra(0, 0, 0, 255) : Pixel::MakeBgra(255, 255, 255, 255);

    std::vector<uint32_t> workBgra;
    const uint32_t* srcPtr = straightBgra.data();
    if (needsFlatten) {
        workBgra.resize(straightBgra.size());
        for (size_t i = 0; i < straightBgra.size(); ++i) {
            workBgra[i] = Pixel::FlattenOver(straightBgra[i], matteRgb);
        }
        srcPtr = workBgra.data();
    }

    ComPtr<IStream> memStream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &memStream))) return false;

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(g_wicFactory->CreateEncoder(info->containerGuid, nullptr, &encoder))) return false;
    if (FAILED(encoder->Initialize(memStream.Get(), WICBitmapEncoderNoCache))) return false;

    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> props;
    if (FAILED(encoder->CreateNewFrame(&frame, &props))) return false;

    if (info->supportsQuality && props) {
        PROPBAG2 option = {};
        option.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT varValue;
        VariantInit(&varValue);
        varValue.vt = VT_R4;
        varValue.fltVal = std::clamp(quality, 1, 100) / 100.0f;
        props->Write(1, &option, &varValue);
        VariantClear(&varValue);
    }

    if (format == ExportFormat::Tiff && props) {
        PROPBAG2 option = {};
        option.pstrName = const_cast<LPOLESTR>(L"TiffCompressionMethod");
        VARIANT varValue;
        VariantInit(&varValue);
        varValue.vt = VT_UI1;
        varValue.bVal = WICTiffCompressionLZW;
        props->Write(1, &option, &varValue);
        VariantClear(&varValue);
    }

    if (FAILED(frame->Initialize(props.Get()))) return false;
    if (FAILED(frame->SetSize(width, height))) return false;

    WICPixelFormatGUID targetFmt = (info->supportsAlpha && !needsFlatten)
        ? GUID_WICPixelFormat32bppBGRA
        : GUID_WICPixelFormat24bppBGR;
    if (format == ExportFormat::Gif) {
        targetFmt = GUID_WICPixelFormat8bppIndexed;
    }

    WICPixelFormatGUID negotiatedFmt = targetFmt;
    if (FAILED(frame->SetPixelFormat(&negotiatedFmt))) return false;

    UINT srcStride = width * 4u;
    ComPtr<IWICBitmap> wicSrc;
    if (FAILED(g_wicFactory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppBGRA,
                                                    srcStride, srcStride * height,
                                                    reinterpret_cast<BYTE*>(const_cast<uint32_t*>(srcPtr)),
                                                    &wicSrc))) {
        return false;
    }

    if (format == ExportFormat::Gif) {
        ComPtr<IWICPalette> palette;
        if (FAILED(g_wicFactory->CreatePalette(&palette))) return false;
        if (FAILED(palette->InitializeFromBitmap(wicSrc.Get(), 256, FALSE))) return false;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(g_wicFactory->CreateFormatConverter(&conv))) return false;
        if (FAILED(conv->Initialize(wicSrc.Get(), negotiatedFmt, WICBitmapDitherTypeErrorDiffusion,
                                    palette.Get(), 0.0, WICBitmapPaletteTypeCustom))) {
            return false;
        }
        frame->SetPalette(palette.Get());
        if (FAILED(frame->WriteSource(conv.Get(), nullptr))) return false;
    } else if (IsEqualGUID(negotiatedFmt, GUID_WICPixelFormat32bppBGRA)) {
        if (FAILED(frame->WriteSource(wicSrc.Get(), nullptr))) return false;
    } else {
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(g_wicFactory->CreateFormatConverter(&conv))) return false;
        if (FAILED(conv->Initialize(wicSrc.Get(), negotiatedFmt, WICBitmapDitherTypeNone,
                                    nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
            return false;
        }
        if (FAILED(frame->WriteSource(conv.Get(), nullptr))) return false;
    }

    if (FAILED(frame->Commit())) return false;
    if (FAILED(encoder->Commit())) return false;

    STATSTG stat = {};
    if (FAILED(memStream->Stat(&stat, STATFLAG_NONAME))) return false;
    size_t outSize = static_cast<size_t>(stat.cbSize.QuadPart);
    outBytes.resize(outSize);
    LARGE_INTEGER zero = {};
    memStream->Seek(zero, STREAM_SEEK_SET, nullptr);
    ULONG readBytes = 0;
    if (outSize > 0 && FAILED(memStream->Read(outBytes.data(), static_cast<ULONG>(outSize), &readBytes))) {
        return false;
    }
    return readBytes == outSize;
}

bool WriteBytesToFileAtomic(const std::wstring& destPath, const std::vector<uint8_t>& bytes) {
    if (destPath.empty() || bytes.empty()) return false;
    std::wstring tmpPath = destPath + L".lp_tmp";

    HANDLE hFile = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    DWORD totalWritten = 0;
    const BYTE* ptr = bytes.data();
    DWORD remaining = static_cast<DWORD>(bytes.size());
    bool ok = true;
    while (remaining > 0) {
        DWORD chunk = 0;
        if (!WriteFile(hFile, ptr + totalWritten, remaining, &chunk, nullptr) || chunk == 0) {
            ok = false;
            break;
        }
        totalWritten += chunk;
        remaining -= chunk;
    }

    if (ok) FlushFileBuffers(hFile);
    CloseHandle(hFile);

    if (!ok) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    if (!MoveFileExW(tmpPath.c_str(), destPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

bool CopyPixelsToClipboard(HWND hWnd, const std::vector<uint32_t>& straightBgra, uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || straightBgra.size() != static_cast<size_t>(width) * height) return false;
    if (!OpenClipboard(hWnd)) return false;
    EmptyClipboard();

    bool anyOk = false;

    // 1. Registered "PNG" format (preserves full 32-bit alpha in modern apps)
    std::vector<uint8_t> pngBytes;
    if (EncodeToMemory(straightBgra, width, height, ExportFormat::Png, 100, ExportMatte::KeepAlpha, pngBytes) && !pngBytes.empty()) {
        HGLOBAL hPng = GlobalAlloc(GMEM_MOVEABLE, pngBytes.size());
        if (hPng) {
            void* dst = GlobalLock(hPng);
            if (dst) {
                std::memcpy(dst, pngBytes.data(), pngBytes.size());
                GlobalUnlock(hPng);
                if (SetClipboardData(GetPngClipboardFormat(), hPng)) {
                    anyOk = true;
                } else {
                    GlobalFree(hPng);
                }
            } else {
                GlobalFree(hPng);
            }
        }
    }

    // 2. CF_DIBV5 (32-bit BGRA bottom-up) for universal Win32 compatibility
    size_t pixelBytes = static_cast<size_t>(width) * height * 4u;
    HGLOBAL hDib = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPV5HEADER) + pixelBytes);
    if (hDib) {
        BYTE* dst = static_cast<BYTE*>(GlobalLock(hDib));
        if (dst) {
            auto* hdr = reinterpret_cast<BITMAPV5HEADER*>(dst);
            std::memset(hdr, 0, sizeof(BITMAPV5HEADER));
            hdr->bV5Size = sizeof(BITMAPV5HEADER);
            hdr->bV5Width = static_cast<LONG>(width);
            hdr->bV5Height = static_cast<LONG>(height); // bottom-up
            hdr->bV5Planes = 1;
            hdr->bV5BitCount = 32;
            hdr->bV5Compression = BI_BITFIELDS;
            hdr->bV5SizeImage = static_cast<DWORD>(pixelBytes);
            hdr->bV5RedMask   = 0x00FF0000u;
            hdr->bV5GreenMask = 0x0000FF00u;
            hdr->bV5BlueMask  = 0x000000FFu;
            hdr->bV5AlphaMask = 0xFF000000u;
            hdr->bV5CSType    = LCS_sRGB;

            uint32_t* outPixels = reinterpret_cast<uint32_t*>(dst + sizeof(BITMAPV5HEADER));
            for (uint32_t y = 0; y < height; ++y) {
                const uint32_t* srcRow = straightBgra.data() + static_cast<size_t>(height - 1 - y) * width;
                std::memcpy(outPixels + static_cast<size_t>(y) * width, srcRow, static_cast<size_t>(width) * 4u);
            }
            GlobalUnlock(hDib);
            if (SetClipboardData(CF_DIBV5, hDib)) {
                anyOk = true;
            } else {
                GlobalFree(hDib);
            }
        } else {
            GlobalFree(hDib);
        }
    }

    CloseClipboard();
    return anyOk;
}

bool PastePixelsFromClipboard(HWND hWnd, uint32_t& outW, uint32_t& outH, std::vector<uint32_t>& outStraightBgra) {
    if (!OpenClipboard(hWnd)) return false;

    bool ok = false;
    UINT pngFmt = GetPngClipboardFormat();

    // Prefer "PNG" for lossless alpha
    if (IsClipboardFormatAvailable(pngFmt)) {
        HANDLE hData = GetClipboardData(pngFmt);
        if (hData) {
            SIZE_T sz = GlobalSize(hData);
            const uint8_t* ptr = static_cast<const uint8_t*>(GlobalLock(hData));
            if (ptr && sz > 0) {
                LoadedImage img;
                if (DecodeFromMemory(ptr, sz, img)) {
                    outW = img.width;
                    outH = img.height;
                    outStraightBgra = std::move(img.straightBgra);
                    ok = true;
                }
            }
            if (ptr) GlobalUnlock(hData);
        }
    }

    // Fallback: CF_DIBV5 / CF_DIB
    if (!ok && (IsClipboardFormatAvailable(CF_DIBV5) || IsClipboardFormatAvailable(CF_DIB))) {
        UINT dibFmt = IsClipboardFormatAvailable(CF_DIBV5) ? CF_DIBV5 : CF_DIB;
        HANDLE hData = GetClipboardData(dibFmt);
        if (hData) {
            const BYTE* ptr = static_cast<const BYTE*>(GlobalLock(hData));
            if (ptr) {
                const auto* bi = reinterpret_cast<const BITMAPINFOHEADER*>(ptr);
                int w = bi->biWidth;
                int h = std::abs(bi->biHeight);
                bool topDown = (bi->biHeight < 0);
                if (w > 0 && h > 0 && w <= 16384 && h <= 16384 && (bi->biBitCount == 32 || bi->biBitCount == 24)) {
                    size_t headerOffset = bi->biSize;
                    if (bi->biCompression == BI_BITFIELDS && bi->biSize == sizeof(BITMAPINFOHEADER)) {
                        headerOffset += 12;
                    }
                    const BYTE* bits = ptr + headerOffset;
                    outW = static_cast<uint32_t>(w);
                    outH = static_cast<uint32_t>(h);
                    outStraightBgra.assign(static_cast<size_t>(w) * h, 0u);

                    if (bi->biBitCount == 32) {
                        bool anyNonZeroAlpha = false;
                        for (int y = 0; y < h; ++y) {
                            int srcY = topDown ? y : (h - 1 - y);
                            const uint32_t* srcRow = reinterpret_cast<const uint32_t*>(bits + static_cast<size_t>(srcY) * w * 4);
                            uint32_t* dstRow = outStraightBgra.data() + static_cast<size_t>(y) * w;
                            for (int x = 0; x < w; ++x) {
                                dstRow[x] = srcRow[x];
                                if (Pixel::A(srcRow[x]) != 0) anyNonZeroAlpha = true;
                            }
                        }
                        if (!anyNonZeroAlpha) {
                            for (auto& px : outStraightBgra) px = Pixel::WithAlpha(px, 255);
                        }
                        ok = true;
                    } else if (bi->biBitCount == 24) {
                        size_t stride = ((static_cast<size_t>(w) * 3) + 3) & ~static_cast<size_t>(3);
                        for (int y = 0; y < h; ++y) {
                            int srcY = topDown ? y : (h - 1 - y);
                            const BYTE* srcRow = bits + static_cast<size_t>(srcY) * stride;
                            uint32_t* dstRow = outStraightBgra.data() + static_cast<size_t>(y) * w;
                            for (int x = 0; x < w; ++x) {
                                dstRow[x] = Pixel::MakeBgra(srcRow[x * 3 + 2], srcRow[x * 3 + 1], srcRow[x * 3], 255);
                            }
                        }
                        ok = true;
                    }
                }
                GlobalUnlock(hData);
            }
        }
    }

    CloseClipboard();
    return ok;
}

bool CopyTextToClipboard(HWND hWnd, const std::wstring& text) {
    if (!OpenClipboard(hWnd)) return false;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* dst = GlobalLock(hMem);
        if (dst) {
            std::memcpy(dst, text.c_str(), bytes);
            GlobalUnlock(hMem);
            if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
                GlobalFree(hMem);
                CloseClipboard();
                return false;
            }
        } else {
            GlobalFree(hMem);
            CloseClipboard();
            return false;
        }
    }
    CloseClipboard();
    return true;
}

bool PasteTextFromClipboard(HWND hWnd, std::wstring& outText) {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return false;
    if (!OpenClipboard(hWnd)) return false;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    bool ok = false;
    if (hData) {
        const wchar_t* s = static_cast<const wchar_t*>(GlobalLock(hData));
        if (s) {
            outText = s;
            GlobalUnlock(hData);
            ok = true;
        }
    }
    CloseClipboard();
    return ok;
}

bool RasterizeShape(ID2D1Factory* d2dFactory, Canvas& canvas, const ShapePreview& preview,
                    RECT& outDirtyRect, std::vector<uint32_t>& outBefore, std::vector<uint32_t>& outAfter) {
    if (!d2dFactory || canvas.IsEmpty() || !EnsureWicInitialized()) return false;

    D2D1_RECT_F bnd = preview.GetBounds();
    float pad = std::ceil(preview.strokeWidth) + 24.0f;
    float minX = bnd.left - pad;
    float minY = bnd.top - pad;
    float maxX = bnd.right + pad;
    float maxY = bnd.bottom + pad;

    int x0 = std::clamp(static_cast<int>(std::floor(minX)), 0, static_cast<int>(canvas.GetWidth()));
    int y0 = std::clamp(static_cast<int>(std::floor(minY)), 0, static_cast<int>(canvas.GetHeight()));
    int x1 = std::clamp(static_cast<int>(std::ceil(maxX)),  0, static_cast<int>(canvas.GetWidth()));
    int y1 = std::clamp(static_cast<int>(std::ceil(maxY)),  0, static_cast<int>(canvas.GetHeight()));
    int pw = x1 - x0;
    int ph = y1 - y0;
    if (pw <= 0 || ph <= 0) return false;

    ComPtr<IWICBitmap> wicBmp;
    if (FAILED(g_wicFactory->CreateBitmap(static_cast<UINT>(pw), static_cast<UINT>(ph),
                                          GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp))) {
        return false;
    }

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);

    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(d2dFactory->CreateWicBitmapRenderTarget(wicBmp.Get(), rtProps, &rt))) return false;

    rt->SetAntialiasMode(preview.antiAlias ? D2D1_ANTIALIAS_MODE_PER_PRIMITIVE : D2D1_ANTIALIAS_MODE_ALIASED);

    ComPtr<ID2D1SolidColorBrush> strokeBrush;
    ComPtr<ID2D1SolidColorBrush> fillBrush;
    rt->CreateSolidColorBrush(ToD2DColorPremult(preview.strokeColor), &strokeBrush);
    rt->CreateSolidColorBrush(ToD2DColorPremult(preview.fillColor), &fillBrush);

    D2D1_POINT_2F p0 = D2D1::Point2F(preview.x0 - x0, preview.y0 - y0);
    D2D1_POINT_2F p1 = D2D1::Point2F(preview.x1 - x0, preview.y1 - y0);
    D2D1_RECT_F rc = D2D1::RectF(std::min(p0.x, p1.x), std::min(p0.y, p1.y), std::max(p0.x, p1.x), std::max(p0.y, p1.y));
    float sw = std::max(1.0f, preview.strokeWidth);
    bool doFill = (preview.style == ShapeStyle::Fill || preview.style == ShapeStyle::OutlineAndFill);
    bool doStroke = (preview.style == ShapeStyle::Outline || preview.style == ShapeStyle::OutlineAndFill);

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));

    switch (preview.tool) {
        case ToolType::Line:
            if (strokeBrush) rt->DrawLine(p0, p1, strokeBrush.Get(), sw);
            break;
        case ToolType::Rect:
            if (doFill && fillBrush) rt->FillRectangle(rc, fillBrush.Get());
            if (doStroke && strokeBrush) rt->DrawRectangle(rc, strokeBrush.Get(), sw);
            break;
        case ToolType::RoundedRect: {
            float rad = std::min(std::min(rc.right - rc.left, rc.bottom - rc.top) * 0.22f, 24.0f);
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, rad, rad);
            if (doFill && fillBrush) rt->FillRoundedRectangle(rr, fillBrush.Get());
            if (doStroke && strokeBrush) rt->DrawRoundedRectangle(rr, strokeBrush.Get(), sw);
            break;
        }
        case ToolType::Ellipse: {
            D2D1_ELLIPSE el = D2D1::Ellipse(
                D2D1::Point2F((rc.left + rc.right) * 0.5f, (rc.top + rc.bottom) * 0.5f),
                (rc.right - rc.left) * 0.5f, (rc.bottom - rc.top) * 0.5f);
            if (doFill && fillBrush) rt->FillEllipse(el, fillBrush.Get());
            if (doStroke && strokeBrush) rt->DrawEllipse(el, strokeBrush.Get(), sw);
            break;
        }
        case ToolType::Triangle: {
            ComPtr<ID2D1PathGeometry> geo;
            if (SUCCEEDED(d2dFactory->CreatePathGeometry(&geo))) {
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(geo->Open(&sink))) {
                    sink->BeginFigure(D2D1::Point2F((rc.left + rc.right) * 0.5f, rc.top), D2D1_FIGURE_BEGIN_FILLED);
                    sink->AddLine(D2D1::Point2F(rc.right, rc.bottom));
                    sink->AddLine(D2D1::Point2F(rc.left, rc.bottom));
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                    if (doFill && fillBrush) rt->FillGeometry(geo.Get(), fillBrush.Get());
                    if (doStroke && strokeBrush) rt->DrawGeometry(geo.Get(), strokeBrush.Get(), sw);
                }
            }
            break;
        }
        case ToolType::Arrow: {
            if (strokeBrush) {
                float dx = p1.x - p0.x;
                float dy = p1.y - p0.y;
                float len = std::sqrt(dx * dx + dy * dy);
                if (len > 2.0f) {
                    float ux = dx / len, uy = dy / len;
                    float headLen = std::clamp(sw * 4.2f, 10.0f, 36.0f);
                    float headW = headLen * 0.58f;
                    D2D1_POINT_2F shaftEnd = (len > headLen * 0.75f)
                        ? D2D1::Point2F(p1.x - ux * (headLen * 0.72f), p1.y - uy * (headLen * 0.72f))
                        : p1;
                    rt->DrawLine(p0, shaftEnd, strokeBrush.Get(), sw);
                    D2D1_POINT_2F left  = D2D1::Point2F(p1.x - ux * headLen - uy * headW, p1.y - uy * headLen + ux * headW);
                    D2D1_POINT_2F right = D2D1::Point2F(p1.x - ux * headLen + uy * headW, p1.y - uy * headLen - ux * headW);
                    ComPtr<ID2D1PathGeometry> geo;
                    if (SUCCEEDED(d2dFactory->CreatePathGeometry(&geo))) {
                        ComPtr<ID2D1GeometrySink> sink;
                        if (SUCCEEDED(geo->Open(&sink))) {
                            sink->BeginFigure(p1, D2D1_FIGURE_BEGIN_FILLED);
                            sink->AddLine(left);
                            sink->AddLine(right);
                            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                            sink->Close();
                            rt->FillGeometry(geo.Get(), strokeBrush.Get());
                        }
                    }
                } else {
                    rt->DrawLine(p0, p1, strokeBrush.Get(), sw);
                }
            }
            break;
        }
        case ToolType::Curve: {
            if (strokeBrush) {
                D2D1_POINT_2F c1 = D2D1::Point2F(preview.cx1 - x0, preview.cy1 - y0);
                D2D1_POINT_2F c2 = D2D1::Point2F(preview.cx2 - x0, preview.cy2 - y0);
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(d2dFactory->CreatePathGeometry(&geo))) {
                    ComPtr<ID2D1GeometrySink> sink;
                    if (SUCCEEDED(geo->Open(&sink))) {
                        sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
                        sink->AddBezier(D2D1::BezierSegment(c1, c2, p1));
                        sink->EndFigure(D2D1_FIGURE_END_OPEN);
                        sink->Close();
                        rt->DrawGeometry(geo.Get(), strokeBrush.Get(), sw);
                    }
                }
            }
            break;
        }
        case ToolType::Polygon: {
            if (preview.polyPoints.size() >= 2) {
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(d2dFactory->CreatePathGeometry(&geo))) {
                    ComPtr<ID2D1GeometrySink> sink;
                    if (SUCCEEDED(geo->Open(&sink))) {
                        sink->BeginFigure(
                            D2D1::Point2F(preview.polyPoints[0].x - x0, preview.polyPoints[0].y - y0),
                            D2D1_FIGURE_BEGIN_FILLED);
                        for (size_t i = 1; i < preview.polyPoints.size(); ++i) {
                            sink->AddLine(D2D1::Point2F(preview.polyPoints[i].x - x0, preview.polyPoints[i].y - y0));
                        }
                        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                        sink->Close();
                        if (doFill && fillBrush && preview.polyPoints.size() >= 3) {
                            rt->FillGeometry(geo.Get(), fillBrush.Get());
                        }
                        if (doStroke && strokeBrush) {
                            rt->DrawGeometry(geo.Get(), strokeBrush.Get(), sw);
                        }
                    }
                }
            }
            break;
        }
        default:
            break;
    }

    if (FAILED(rt->EndDraw())) return false;

    outDirtyRect = RECT{ x0, y0, x1, y1 };
    canvas.CopyRegion(outDirtyRect, outBefore);

    ComPtr<IWICBitmapLock> lock;
    WICRect lockRc = { 0, 0, pw, ph };
    if (SUCCEEDED(wicBmp->Lock(&lockRc, WICBitmapLockRead, &lock))) {
        UINT stride = 0, bufSize = 0;
        BYTE* ptr = nullptr;
        if (SUCCEEDED(lock->GetStride(&stride)) && SUCCEEDED(lock->GetDataPointer(&bufSize, &ptr)) && ptr) {
            if (stride == static_cast<UINT>(pw * 4)) {
                canvas.CompositePremultipliedPatch(x0, y0, pw, ph, reinterpret_cast<const uint32_t*>(ptr));
            } else {
                std::vector<uint32_t> packed(static_cast<size_t>(pw) * ph);
                for (int y = 0; y < ph; ++y) {
                    std::memcpy(packed.data() + static_cast<size_t>(y) * pw, ptr + static_cast<size_t>(y) * stride, static_cast<size_t>(pw) * 4);
                }
                canvas.CompositePremultipliedPatch(x0, y0, pw, ph, packed.data());
            }
        }
    }

    canvas.CopyRegion(outDirtyRect, outAfter);
    return true;
}

bool RasterizeText(ID2D1Factory* d2dFactory, IDWriteFactory* dwriteFactory, Canvas& canvas,
                   const TextEditorState& editor,
                   RECT& outDirtyRect, std::vector<uint32_t>& outBefore, std::vector<uint32_t>& outAfter) {
    if (!d2dFactory || !dwriteFactory || canvas.IsEmpty() || editor.text.empty() || !EnsureWicInitialized()) {
        return false;
    }

    int x0 = std::clamp(editor.x, 0, static_cast<int>(canvas.GetWidth()));
    int y0 = std::clamp(editor.y, 0, static_cast<int>(canvas.GetHeight()));
    int maxW = std::max(1, editor.w);
    int maxH = std::max(1, editor.h);

    ComPtr<IDWriteTextFormat> fmt;
    DWRITE_FONT_WEIGHT weight = editor.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
    DWRITE_FONT_STYLE style = editor.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
    if (FAILED(dwriteFactory->CreateTextFormat(editor.fontFamily.c_str(), nullptr, weight, style,
                                               DWRITE_FONT_STRETCH_NORMAL, editor.fontSize, L"", &fmt))) {
        return false;
    }
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);

    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dwriteFactory->CreateTextLayout(editor.text.c_str(), static_cast<UINT32>(editor.text.size()),
                                               fmt.Get(), static_cast<float>(maxW), static_cast<float>(maxH), &layout))) {
        return false;
    }
    if (editor.underline) {
        DWRITE_TEXT_RANGE range = { 0, static_cast<UINT32>(editor.text.size()) };
        layout->SetUnderline(TRUE, range);
    }

    DWRITE_TEXT_METRICS metrics = {};
    layout->GetMetrics(&metrics);
    int pw = std::max(maxW, static_cast<int>(std::ceil(metrics.widthIncludingTrailingWhitespace)) + 8);
    int ph = std::max(maxH, static_cast<int>(std::ceil(metrics.height)) + 8);
    int x1 = std::min(static_cast<int>(canvas.GetWidth()), x0 + pw);
    int y1 = std::min(static_cast<int>(canvas.GetHeight()), y0 + ph);
    pw = x1 - x0;
    ph = y1 - y0;
    if (pw <= 0 || ph <= 0) return false;

    ComPtr<IWICBitmap> wicBmp;
    if (FAILED(g_wicFactory->CreateBitmap(static_cast<UINT>(pw), static_cast<UINT>(ph),
                                          GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp))) {
        return false;
    }

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);

    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(d2dFactory->CreateWicBitmapRenderTarget(wicBmp.Get(), rtProps, &rt))) return false;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(ToD2DColorPremult(editor.color), &brush))) return false;

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    rt->DrawTextLayout(D2D1::Point2F(4.0f, 2.0f), layout.Get(), brush.Get());
    if (FAILED(rt->EndDraw())) return false;

    outDirtyRect = RECT{ x0, y0, x1, y1 };
    canvas.CopyRegion(outDirtyRect, outBefore);

    ComPtr<IWICBitmapLock> lock;
    WICRect lockRc = { 0, 0, pw, ph };
    if (SUCCEEDED(wicBmp->Lock(&lockRc, WICBitmapLockRead, &lock))) {
        UINT stride = 0, bufSize = 0;
        BYTE* ptr = nullptr;
        if (SUCCEEDED(lock->GetStride(&stride)) && SUCCEEDED(lock->GetDataPointer(&bufSize, &ptr)) && ptr) {
            std::vector<uint32_t> packed(static_cast<size_t>(pw) * ph);
            for (int y = 0; y < ph; ++y) {
                std::memcpy(packed.data() + static_cast<size_t>(y) * pw, ptr + static_cast<size_t>(y) * stride, static_cast<size_t>(pw) * 4);
            }
            canvas.CompositePremultipliedPatch(x0, y0, pw, ph, packed.data());
        }
    }

    canvas.CopyRegion(outDirtyRect, outAfter);
    return true;
}

} // namespace ImageIO
