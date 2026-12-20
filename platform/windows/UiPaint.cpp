#include "UiPaint.h"

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace crystune::paint {
namespace {

ComPtr<ID2D1SolidColorBrush> solidBrush(ID2D1RenderTarget* rt, const Color& color) {
    ComPtr<ID2D1SolidColorBrush> brush;
    if (!rt) return brush;
    rt->CreateSolidColorBrush(color.d2d(), &brush);
    return brush;
}

ComPtr<IWICFormatConverter> decodeWicPbgraFrame(IWICImagingFactory* wic, const std::uint8_t* data,
                                                std::size_t size) {
    ComPtr<IWICFormatConverter> converter;
    if (!wic || !data || size == 0) return converter;
    ComPtr<IWICStream> stream;
    if (FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(size)))) {
        return {};
    }
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad,
                                            &decoder))) {
        return {};
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return {};
    UINT frameW = 0;
    UINT frameH = 0;
    if (FAILED(frame->GetSize(&frameW, &frameH)) || frameW == 0 || frameH == 0 ||
        frameW > 8192 || frameH > 8192 ||
        static_cast<std::uint64_t>(frameW) * frameH > 33'554'432ull) {
        return {};
    }
    if (FAILED(wic->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom))) {
        return {};
    }
    return converter;
}

ComPtr<IWICFormatConverter> scaleWicPbgra(IWICImagingFactory* wic, IWICBitmapSource* source,
                                          UINT dstW, UINT dstH,
                                          WICBitmapInterpolationMode primaryMode,
                                          WICBitmapInterpolationMode fallbackMode) {
    if (!wic || !source || dstW == 0 || dstH == 0) return {};
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(wic->CreateBitmapScaler(&scaler)) || !scaler) return {};
    HRESULT hr = scaler->Initialize(source, dstW, dstH, primaryMode);
    if (FAILED(hr)) {
        scaler.Reset();
        if (SUCCEEDED(wic->CreateBitmapScaler(&scaler)) && scaler) {
            hr = scaler->Initialize(source, dstW, dstH, fallbackMode);
        }
    }
    if (FAILED(hr) || !scaler) return {};
    ComPtr<IWICFormatConverter> out;
    if (FAILED(wic->CreateFormatConverter(&out)) ||
        FAILED(out->Initialize(scaler.Get(), GUID_WICPixelFormat32bppPBGRA,
                               WICBitmapDitherTypeNone, nullptr, 0.0,
                               WICBitmapPaletteTypeCustom))) {
        return {};
    }
    return out;
}

}  // namespace

const ControlTextCache::Run* ControlTextCache::measure(IDWriteFactory* factory,
                                                       IDWriteTextFormat* format,
                                                       const wchar_t* text) {
    if (!factory || !format || !text || !*text) return nullptr;
    for (const Run& run : runs) {
        if (run.format == format && run.text == text) return &run;
    }
    // Overhangs are signed distances from the layout edges. Center the ink,
    // including font fallback, rather than the line box and its descender gap.
    constexpr float w = 240.0f, h = 64.0f;
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_OVERHANG_METRICS o{};
    if (FAILED(factory->CreateTextLayout(text, static_cast<UINT32>(wcslen(text)), format, w, h,
                                         &layout)) ||
        FAILED(layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) ||
        FAILED(layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR)) ||
        FAILED(layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING)) ||
        FAILED(layout->GetOverhangMetrics(&o))) {
        return nullptr;
    }
    if (runs.size() >= 64) runs.clear();
    runs.push_back({format, text, std::move(layout), w + o.left + o.right, o.left,
                    (o.top - h - o.bottom) * 0.5f});
    return &runs.back();
}

float ControlTextCache::draw(ID2D1RenderTarget* rt, IDWriteFactory* factory,
                             IDWriteTextFormat* format, const wchar_t* text, const RectF& rect,
                             const Color& color, float prefix) {
    const Run* run = measure(factory, format, text);
    if (!run || run->width + prefix > rect.Width) {
        drawText(rt, factory, format, text,
                 RectF(rect.X + prefix, rect.Y, rect.Width - prefix, rect.Height), color,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        return rect.X;
    }
    const float left = rect.X + (rect.Width - prefix - run->width) * 0.5f;
    if (auto brush = solidBrush(rt, color)) {
        const auto origin = D2D1::Point2F(left + prefix + run->offsetX,
                                         rect.Y + rect.Height * 0.5f + run->offsetY);
        rt->DrawTextLayout(origin, run->layout.Get(), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
    }
    return left;
}

void TextFormats::reset() {
    transport.runs.clear();
    brand.Reset();
    brandCompact.Reset();
    title.Reset();
    bodyStrong.Reset();
    bodyFont.Reset();
    captionFont.Reset();
    command.Reset();
    queueTitle.Reset();
    symbol12.Reset();
    symbol14.Reset();
    symbol16.Reset();
    symbol20.Reset();
    symbol24.Reset();
    symbol32.Reset();
    dpiScale = 0.0f;
    chineseUi = false;
    ready = false;
}

bool TextFormats::ensure(IDWriteFactory* factory, float scale, const wchar_t* symbolFont,
                         bool chinese, const wchar_t* uiFont, const wchar_t* displayFont) {
    if (!factory || !symbolFont || !uiFont || !displayFont) return false;
    if (ready && dpiScale == scale && chineseUi == chinese && brand && brandCompact && title &&
        bodyStrong && bodyFont && captionFont && command && queueTitle && symbol12 && symbol14 &&
        symbol16 && symbol20 && symbol24 && symbol32) {
        return true;
    }
    reset();
    dpiScale = scale;
    chineseUi = chinese;
    const wchar_t* locale = chinese ? L"zh-cn" : L"en-us";

    const auto make = [&](const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight,
                          ComPtr<IDWriteTextFormat>& out) -> bool {
        return SUCCEEDED(factory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                   DWRITE_FONT_STRETCH_NORMAL, size, locale,
                                                   &out)) &&
               out;
    };

    ready = make(displayFont, 15.0f, DWRITE_FONT_WEIGHT_BOLD, brand) &&
            make(displayFont, 13.0f, DWRITE_FONT_WEIGHT_BOLD, brandCompact) &&
            make(displayFont, 22.0f, DWRITE_FONT_WEIGHT_BOLD, title) &&
            make(uiFont, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, bodyStrong) &&
            make(uiFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, bodyFont) &&
            make(uiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL, captionFont) &&
            make(uiFont, 11.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, command) &&
            make(uiFont, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, queueTitle) &&
            make(symbolFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, symbol12) &&
            make(symbolFont, 14.0f, DWRITE_FONT_WEIGHT_NORMAL, symbol14) &&
            make(symbolFont, 16.0f, DWRITE_FONT_WEIGHT_NORMAL, symbol16) &&
            make(symbolFont, 20.0f, DWRITE_FONT_WEIGHT_NORMAL, symbol20) &&
            make(symbolFont, 24.0f, DWRITE_FONT_WEIGHT_NORMAL, symbol24) &&
            make(symbolFont, 32.0f, DWRITE_FONT_WEIGHT_NORMAL, symbol32);
    if (!ready) reset();
    return ready;
}

void SettingsTextFormats::reset() {
    controls.runs.clear();
    title.Reset();
    group.Reset();
    section.Reset();
    body.Reset();
    option.Reset();
    symbol.Reset();
    dpiScale = 0.0f;
    chineseUi = false;
    ready = false;
}

bool SettingsTextFormats::ensure(IDWriteFactory* factory, float scale, const wchar_t* symbolFont,
                                 bool chinese, const wchar_t* uiFont, const wchar_t* displayFont) {
    if (!factory || !symbolFont || !uiFont || !displayFont) return false;
    if (ready && dpiScale == scale && chineseUi == chinese && title && group && section && body &&
        option && symbol) {
        return true;
    }
    reset();
    dpiScale = scale;
    chineseUi = chinese;
    const wchar_t* locale = chinese ? L"zh-cn" : L"en-us";
    const auto make = [&](const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight,
                          ComPtr<IDWriteTextFormat>& out) -> bool {
        return SUCCEEDED(factory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                   DWRITE_FONT_STRETCH_NORMAL, size, locale,
                                                   &out)) &&
               out;
    };
    ready = make(displayFont, 16.0f, DWRITE_FONT_WEIGHT_BOLD, title) &&
            make(uiFont, 11.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, group) &&
            make(uiFont, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, section) &&
            make(uiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL, body) &&
            make(uiFont, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, option) &&
            make(symbolFont, 14.0f, DWRITE_FONT_WEIGHT_NORMAL, symbol);
    if (!ready) reset();
    return ready;
}

bool Device::initialize() {
    if (factory && dwrite && wic) return true;
    releaseAll();
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.ReleaseAndGetAddressOf()))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite.ReleaseAndGetAddressOf())))) {
        return false;
    }
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic)))) {
        return false;
    }
    return true;
}

void Device::releaseSettingsTarget() {
    settingsRt.Reset();
    settingsWidth = settingsHeight = 0;
    settingsHwnd = nullptr;
}

void Device::releaseAboutTarget() {
    aboutRt.Reset();
    aboutWidth = aboutHeight = 0;
    aboutHwnd = nullptr;
}

void Device::releaseTargets() {
    shellRt.Reset();
    sceneRt.Reset();
    hwndRt.Reset();
    releaseSettingsTarget();
    releaseAboutTarget();
    shellValid = false;
    sceneValid = false;
    width = height = 0;
    hwnd = nullptr;
}

void Device::releaseAll() {
    releaseTargets();
    wic.Reset();
    dwrite.Reset();
    factory.Reset();
}

namespace {

bool ensureSecondaryHwndTarget(ID2D1Factory* factory, HWND window, int nextWidth, int nextHeight,
                               ComPtr<ID2D1HwndRenderTarget>& rt, HWND& boundHwnd, int& cachedW,
                               int& cachedH) {
    if (!factory || !window || nextWidth <= 0 || nextHeight <= 0) return false;
    if (rt && boundHwnd == window && cachedW == nextWidth && cachedH == nextHeight) {
        return true;
    }
    if (rt && boundHwnd == window) {
        if (SUCCEEDED(rt->Resize(
                D2D1::SizeU(static_cast<UINT32>(nextWidth), static_cast<UINT32>(nextHeight))))) {
            cachedW = nextWidth;
            cachedH = nextHeight;
            return true;
        }
    }
    rt.Reset();
    boundHwnd = window;
    cachedW = nextWidth;
    cachedH = nextHeight;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    const D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        window, D2D1::SizeU(static_cast<UINT32>(nextWidth), static_cast<UINT32>(nextHeight)),
        D2D1_PRESENT_OPTIONS_IMMEDIATELY | D2D1_PRESENT_OPTIONS_RETAIN_CONTENTS);
    if (FAILED(factory->CreateHwndRenderTarget(props, hwndProps, &rt)) || !rt) {
        return false;
    }
    rt->SetDpi(96.0f, 96.0f);
    return true;
}

}  // namespace

bool Device::ensureMain(HWND window, int nextWidth, int nextHeight) {
    if (!initialize() || !window || nextWidth <= 0 || nextHeight <= 0) return false;
    if (hwndRt && hwnd == window && width == nextWidth && height == nextHeight) {
        return ensureLayerTargets();
    }
    shellRt.Reset();
    sceneRt.Reset();
    shellValid = false;
    sceneValid = false;
    // Force 96 DPI so 1 D2D unit == 1 client pixel. App layout already applies
    // ScaleTransform(dpi/96); using the monitor DPI here would double-scale.
    if (hwndRt && hwnd == window) {
        const HRESULT resizeHr =
            hwndRt->Resize(D2D1::SizeU(static_cast<UINT32>(nextWidth),
                                       static_cast<UINT32>(nextHeight)));
        if (SUCCEEDED(resizeHr)) {
            width = nextWidth;
            height = nextHeight;
            return ensureLayerTargets();
        }
    }
    hwndRt.Reset();
    hwnd = window;
    width = nextWidth;
    height = nextHeight;
    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);
    const D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps =
        D2D1::HwndRenderTargetProperties(
            window,
            D2D1::SizeU(static_cast<UINT32>(nextWidth), static_cast<UINT32>(nextHeight)),
            D2D1_PRESENT_OPTIONS_IMMEDIATELY | D2D1_PRESENT_OPTIONS_RETAIN_CONTENTS);
    if (FAILED(factory->CreateHwndRenderTarget(props, hwndProps, &hwndRt)) || !hwndRt) {
        releaseTargets();
        return false;
    }
    hwndRt->SetDpi(96.0f, 96.0f);
    hwndRt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    hwndRt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    return ensureLayerTargets();
}

bool Device::ensureSettings(HWND window, int nextWidth, int nextHeight) {
    if (!initialize()) return false;
    return ensureSecondaryHwndTarget(factory.Get(), window, nextWidth, nextHeight, settingsRt,
                                     settingsHwnd, settingsWidth, settingsHeight);
}

bool Device::ensureAbout(HWND window, int nextWidth, int nextHeight) {
    if (!initialize()) return false;
    return ensureSecondaryHwndTarget(factory.Get(), window, nextWidth, nextHeight, aboutRt,
                                     aboutHwnd, aboutWidth, aboutHeight);
}

bool Device::ensureLayerTargets() {
    if (!hwndRt || width <= 0 || height <= 0) return false;
    if (shellRt && sceneRt) {
        const D2D1_SIZE_U pixels = shellRt->GetPixelSize();
        if (static_cast<int>(pixels.width) == width && static_cast<int>(pixels.height) == height) {
            return true;
        }
    }
    shellRt.Reset();
    sceneRt.Reset();
    shellValid = false;
    sceneValid = false;
    const D2D1_SIZE_F dipSize = D2D1::SizeF(static_cast<float>(width), static_cast<float>(height));
    const D2D1_SIZE_U pixelSize =
        D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height));
    const D2D1_PIXEL_FORMAT format =
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    if (FAILED(hwndRt->CreateCompatibleRenderTarget(
            dipSize, pixelSize, format, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &shellRt)) ||
        !shellRt) {
        return false;
    }
    if (FAILED(hwndRt->CreateCompatibleRenderTarget(
            dipSize, pixelSize, format, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &sceneRt)) ||
        !sceneRt) {
        shellRt.Reset();
        return false;
    }
    shellRt->SetDpi(96.0f, 96.0f);
    sceneRt->SetDpi(96.0f, 96.0f);
    return true;
}

BackdropAnalysis computeBackdropLumaAndBlur(std::uint8_t* pbgraPixels, int width, int height,
                                            int blurPasses, int blurRadius) {
    BackdropAnalysis analysis;
    if (!pbgraPixels || width <= 0 || height <= 0) return analysis;

    const int totalPixels = width * height;
    const int halfY = height / 2;
    double sumL = 0.0;
    double sumSq = 0.0;
    double sumTopL = 0.0;
    double sumBotL = 0.0;
    int topCount = 0;
    int botCount = 0;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            std::uint8_t* px = pbgraPixels + (static_cast<std::size_t>(y) * width + x) * 4;
            int b = px[0];
            int g = px[1];
            int r = px[2];
            const int a = px[3];
            if (a < 255) {
                const int invA = 255 - a;
                b = std::min(255, b + (28 * invA + 127) / 255);
                g = std::min(255, g + (26 * invA + 127) / 255);
                r = std::min(255, r + (31 * invA + 127) / 255);
                px[0] = static_cast<std::uint8_t>(b);
                px[1] = static_cast<std::uint8_t>(g);
                px[2] = static_cast<std::uint8_t>(r);
                px[3] = 255;
            }
            const double luma = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
            sumL += luma;
            sumSq += luma * luma;
            if (y < halfY) {
                sumTopL += luma;
                ++topCount;
            } else {
                sumBotL += luma;
                ++botCount;
            }
        }
    }

    analysis.avgLuma = static_cast<float>(sumL / totalPixels);
    analysis.topLuma = topCount > 0 ? static_cast<float>(sumTopL / topCount) : analysis.avgLuma;
    analysis.bottomLuma = botCount > 0 ? static_cast<float>(sumBotL / botCount) : analysis.avgLuma;
    const double variance =
        std::max(0.0, sumSq / totalPixels - static_cast<double>(analysis.avgLuma) * analysis.avgLuma);
    analysis.lumaStd = static_cast<float>(std::sqrt(variance));
    analysis.isLight =
        analysis.avgLuma > 0.62f && std::min(analysis.topLuma, analysis.bottomLuma) > 0.45f;
    analysis.scrimExtra = std::clamp(analysis.lumaStd * 0.35f, 0.0f, 0.14f);

    if (blurPasses <= 0 || blurRadius <= 0) return analysis;

    std::vector<std::uint8_t> tmp(static_cast<std::size_t>(totalPixels) * 4);
    const int kernelWidth = blurRadius * 2 + 1;
    const int halfKernel = kernelWidth / 2;

    for (int pass = 0; pass < blurPasses; ++pass) {
        for (int y = 0; y < height; ++y) {
            const std::size_t rowOff = static_cast<std::size_t>(y) * width * 4;
            for (int x = 0; x < width; ++x) {
                int sumB = 0;
                int sumG = 0;
                int sumR = 0;
                for (int k = -blurRadius; k <= blurRadius; ++k) {
                    const int sx = std::clamp(x + k, 0, width - 1);
                    const std::uint8_t* sp = pbgraPixels + rowOff + static_cast<std::size_t>(sx) * 4;
                    sumB += sp[0];
                    sumG += sp[1];
                    sumR += sp[2];
                }
                std::uint8_t* dp = tmp.data() + rowOff + static_cast<std::size_t>(x) * 4;
                dp[0] = static_cast<std::uint8_t>((sumB + halfKernel) / kernelWidth);
                dp[1] = static_cast<std::uint8_t>((sumG + halfKernel) / kernelWidth);
                dp[2] = static_cast<std::uint8_t>((sumR + halfKernel) / kernelWidth);
                dp[3] = 255;
            }
        }
        for (int x = 0; x < width; ++x) {
            for (int y = 0; y < height; ++y) {
                int sumB = 0;
                int sumG = 0;
                int sumR = 0;
                for (int k = -blurRadius; k <= blurRadius; ++k) {
                    const int sy = std::clamp(y + k, 0, height - 1);
                    const std::uint8_t* sp =
                        tmp.data() + (static_cast<std::size_t>(sy) * width + x) * 4;
                    sumB += sp[0];
                    sumG += sp[1];
                    sumR += sp[2];
                }
                std::uint8_t* dp = pbgraPixels + (static_cast<std::size_t>(y) * width + x) * 4;
                dp[0] = static_cast<std::uint8_t>((sumB + halfKernel) / kernelWidth);
                dp[1] = static_cast<std::uint8_t>((sumG + halfKernel) / kernelWidth);
                dp[2] = static_cast<std::uint8_t>((sumR + halfKernel) / kernelWidth);
                dp[3] = 255;
            }
        }
    }
    return analysis;
}

DecodedCoverBuffers decodeCoverBuffersFromMemory(const std::uint8_t* data, std::size_t size,
                                                 std::uint32_t maxDisplayPx) {
    DecodedCoverBuffers buffers;
    if (!data || size == 0 || size > std::size_t{0xFFFFFFFFu}) return buffers;

    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wic))) ||
        !wic) {
        return buffers;
    }

    ComPtr<IWICFormatConverter> converter = decodeWicPbgraFrame(wic.Get(), data, size);
    if (!converter) return buffers;

    UINT origW = 0;
    UINT origH = 0;
    if (FAILED(converter->GetSize(&origW, &origH)) || origW == 0 || origH == 0 ||
        origW > 8192 || origH > 8192 ||
        static_cast<std::uint64_t>(origW) * origH > 33'554'432ull) {
        return buffers;
    }

    const UINT minSide = std::min(origW, origH);
    const UINT maxSide = std::max(origW, origH);
    UINT dstW = origW;
    UINT dstH = origH;
    IWICBitmapSource* coverSource = converter.Get();
    ComPtr<IWICFormatConverter> scaledCover;
    if (maxDisplayPx > 0 && (minSide > maxDisplayPx || maxSide > maxDisplayPx * 2)) {
        double scale = static_cast<double>(maxDisplayPx) / static_cast<double>(minSide);
        if (static_cast<double>(maxSide) * scale > static_cast<double>(maxDisplayPx) * 2.0) {
            scale = (static_cast<double>(maxDisplayPx) * 2.0) / static_cast<double>(maxSide);
        }
        dstW = std::clamp<UINT>(static_cast<UINT>(std::lround(origW * scale)), 1u, 8192u);
        dstH = std::clamp<UINT>(static_cast<UINT>(std::lround(origH * scale)), 1u, 8192u);
        if (dstW < origW || dstH < origH) {
            scaledCover = scaleWicPbgra(wic.Get(), converter.Get(), dstW, dstH,
                                        WICBitmapInterpolationModeFant,
                                        WICBitmapInterpolationModeHighQualityCubic);
            if (scaledCover) {
                coverSource = scaledCover.Get();
            } else {
                dstW = origW;
                dstH = origH;
            }
        } else {
            dstW = origW;
            dstH = origH;
        }
    }

    buffers.coverPixels.resize(static_cast<std::size_t>(dstW) * dstH * 4);
    if (FAILED(coverSource->CopyPixels(nullptr, dstW * 4,
                                       static_cast<UINT>(buffers.coverPixels.size()),
                                       buffers.coverPixels.data()))) {
        buffers.coverPixels.clear();
        return buffers;
    }
    buffers.coverW = dstW;
    buffers.coverH = dstH;

    // 保留封面原始宽高比生成模糊背景，避免非正方形专辑图在 cover 铺满时发生拉伸变形。
    double bgScale = 64.0 / static_cast<double>(minSide);
    if (static_cast<double>(maxSide) * bgScale > 192.0) {
        bgScale = 192.0 / static_cast<double>(maxSide);
    }
    const UINT bgW = std::max<UINT>(16, static_cast<UINT>(std::lround(origW * bgScale)));
    const UINT bgH = std::max<UINT>(16, static_cast<UINT>(std::lround(origH * bgScale)));
    if (ComPtr<IWICFormatConverter> bgConv = scaleWicPbgra(
            wic.Get(), converter.Get(), bgW, bgH,
            WICBitmapInterpolationModeFant, WICBitmapInterpolationModeLinear)) {
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(bgW) * bgH * 4);
        if (SUCCEEDED(bgConv->CopyPixels(nullptr, bgW * 4,
                                         static_cast<UINT>(pixels.size()), pixels.data()))) {
            buffers.analysis =
                computeBackdropLumaAndBlur(pixels.data(), static_cast<int>(bgW),
                                           static_cast<int>(bgH), 3, 5);
            buffers.backdropPixels = std::move(pixels);
            buffers.bgW = bgW;
            buffers.bgH = bgH;
        }
    }
    return buffers;
}

CoverDecodedAssets Device::createCoverBitmaps(ID2D1RenderTarget* target,
                                              const DecodedCoverBuffers& buffers) {
    CoverDecodedAssets assets;
    if (!target || !buffers.valid()) return assets;
    const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(target->CreateBitmap(D2D1::SizeU(buffers.coverW, buffers.coverH),
                                    buffers.coverPixels.data(), buffers.coverW * 4, props,
                                    &assets.cover)) ||
        !assets.cover) {
        return {};
    }
    if (!buffers.backdropPixels.empty() && buffers.bgW > 0 && buffers.bgH > 0) {
        target->CreateBitmap(D2D1::SizeU(buffers.bgW, buffers.bgH),
                             buffers.backdropPixels.data(), buffers.bgW * 4, props,
                             &assets.backdrop);
    }
    assets.analysis = buffers.analysis;
    return assets;
}

CoverDecodedAssets Device::decodeCoverFromMemory(ID2D1RenderTarget* target,
                                                 const std::uint8_t* data, std::size_t size,
                                                 std::uint32_t maxDisplayPx) {
    if (!target) return {};
    return createCoverBitmaps(target, decodeCoverBuffersFromMemory(data, size, maxDisplayPx));
}

bool Device::fontFamilyExists(const wchar_t* name) const {
    if (!dwrite || !name) return false;
    ComPtr<IDWriteFontCollection> collection;
    if (FAILED(dwrite->GetSystemFontCollection(&collection)) || !collection) return false;
    UINT32 index = 0;
    BOOL exists = FALSE;
    collection->FindFamilyName(name, &index, &exists);
    return exists == TRUE;
}

void fillRounded(ID2D1RenderTarget* rt, const RectF& rect, float radius, const Color& color) {
    if (!rt) return;
    auto brush = solidBrush(rt, color);
    if (!brush) return;
    rt->FillRoundedRectangle(rect.rounded(radius), brush.Get());
}

void fillRoundedGradient(ID2D1RenderTarget* rt, const RectF& rect, float radius, const Color& top,
                         const Color& bottom, bool vertical) {
    if (!rt) return;
    ComPtr<ID2D1LinearGradientBrush> brush;
    ComPtr<ID2D1GradientStopCollection> stops;
    D2D1_GRADIENT_STOP gs[2] = {{0.0f, top.d2d()}, {1.0f, bottom.d2d()}};
    if (FAILED(rt->CreateGradientStopCollection(gs, 2, &stops))) return;
    const D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES props =
        vertical ? D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.X, rect.Y),
                                                       D2D1::Point2F(rect.X, rect.GetBottom()))
                 : D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.X, rect.Y),
                                                       D2D1::Point2F(rect.GetRight(), rect.Y));
    if (FAILED(rt->CreateLinearGradientBrush(props, stops.Get(), &brush))) return;
    rt->FillRoundedRectangle(rect.rounded(radius), brush.Get());
}

void drawRoundedStroke(ID2D1RenderTarget* rt, const RectF& rect, float radius, const Color& color,
                       float stroke) {
    if (!rt) return;
    auto brush = solidBrush(rt, color);
    if (!brush) return;
    rt->DrawRoundedRectangle(rect.rounded(radius), brush.Get(), stroke);
}

void drawRoundedShadow(ID2D1RenderTarget* rt, const RectF& rect, float radius, const Color& shadow,
                       int layers, float offsetY) {
    if (!rt || layers <= 0 || shadow.GetA() == 0 || rect.Width <= 0.0f || rect.Height <= 0.0f) {
        return;
    }
    const float blur = std::max(4.0f, static_cast<float>(layers) * 3.0f);
    const float peakA = std::clamp(shadow.GetA() * 0.56f, 14.0f, 105.0f) / 255.0f;
    const float rC = shadow.GetR() / 255.0f;
    const float gC = shadow.GetG() / 255.0f;
    const float bC = shadow.GetB() / 255.0f;
    const float sx = rect.X;
    const float sy = rect.Y + offsetY;
    const float sw = rect.Width;
    const float sh = rect.Height;

    // 圆形目标走单次径向高斯衰减，消除多层实体叠环。
    if (radius >= std::min(sw, sh) * 0.49f && std::fabs(sw - sh) < 0.5f) {
        const float cx = sx + sw * 0.5f;
        const float cy = sy + sh * 0.5f;
        const float R = sw * 0.5f;
        const float cr = R + blur;
        const float innerStop = std::clamp((R * 0.85f) / cr, 0.0f, 0.92f);
        D2D1_GRADIENT_STOP gs[5] = {
            {0.0f, D2D1::ColorF(rC, gC, bC, peakA)},
            {innerStop, D2D1::ColorF(rC, gC, bC, peakA * 0.86f)},
            {innerStop + (1.0f - innerStop) * 0.30f, D2D1::ColorF(rC, gC, bC, peakA * 0.42f)},
            {innerStop + (1.0f - innerStop) * 0.64f, D2D1::ColorF(rC, gC, bC, peakA * 0.12f)},
            {1.0f, D2D1::ColorF(rC, gC, bC, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1RadialGradientBrush> brush;
        if (FAILED(rt->CreateGradientStopCollection(gs, 5, &stops)) || !stops) return;
        if (FAILED(rt->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0),
                                                    cr, cr),
                stops.Get(), &brush)) ||
            !brush) {
            return;
        }
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), cr, cr), brush.Get());
        return;
    }

    // 圆角矩形走 9 宫格解析渐变阴影：四条线性渐变压边 + 四个径向渐变圆角。
    const float r = std::clamp(radius, 0.0f, std::min(sw, sh) * 0.5f);
    const float cr = r + blur;
    const float inL = sx + r;
    const float inR = sx + sw - r;
    const float inT = sy + r;
    const float inB = sy + sh - r;
    const float outL = sx - blur;
    const float outR = sx + sw + blur;
    const float outT = sy - blur;
    const float outB = sy + sh + blur;
    const float edge = std::clamp(r / cr, 0.0f, 0.92f);

    D2D1_GRADIENT_STOP gs[6] = {
        {0.0f, D2D1::ColorF(rC, gC, bC, peakA)},
        {edge * 0.85f, D2D1::ColorF(rC, gC, bC, peakA * 0.90f)},
        {edge, D2D1::ColorF(rC, gC, bC, peakA * 0.64f)},
        {edge + (1.0f - edge) * 0.32f, D2D1::ColorF(rC, gC, bC, peakA * 0.26f)},
        {edge + (1.0f - edge) * 0.66f, D2D1::ColorF(rC, gC, bC, peakA * 0.07f)},
        {1.0f, D2D1::ColorF(rC, gC, bC, 0.0f)},
    };
    ComPtr<ID2D1GradientStopCollection> stops;
    if (FAILED(rt->CreateGradientStopCollection(gs, 6, &stops)) || !stops) return;

    const D2D1_ANTIALIAS_MODE prevAa = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    if (inR > inL && inB > inT) {
        ComPtr<ID2D1SolidColorBrush> coreBrush;
        if (SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(rC, gC, bC, peakA), &coreBrush)) &&
            coreBrush) {
            rt->FillRectangle(D2D1::RectF(inL, inT, inR, inB), coreBrush.Get());
        }
    }

    auto fillLinearSlice = [&](float l, float t, float rSlice, float bSlice, float x0, float y0,
                               float x1, float y1) {
        if (rSlice <= l || bSlice <= t) return;
        ComPtr<ID2D1LinearGradientBrush> lb;
        if (SUCCEEDED(rt->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(x0, y0),
                                                    D2D1::Point2F(x1, y1)),
                stops.Get(), &lb)) &&
            lb) {
            rt->FillRectangle(D2D1::RectF(l, t, rSlice, bSlice), lb.Get());
        }
    };

    if (inR > inL) {
        fillLinearSlice(inL, outT, inR, inT, inL, inT, inL, outT);  // Top
        fillLinearSlice(inL, inB, inR, outB, inL, inB, inL, outB);  // Bottom
    }
    if (inB > inT) {
        fillLinearSlice(outL, inT, inL, inB, inL, inT, outL, inT);  // Left
        fillLinearSlice(inR, inT, outR, inB, inR, inT, outR, inT);  // Right
    }

    auto fillCornerSlice = [&](float l, float t, float rSlice, float bSlice, float cx, float cy) {
        if (rSlice <= l || bSlice <= t) return;
        ComPtr<ID2D1RadialGradientBrush> rb;
        if (SUCCEEDED(rt->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0),
                                                    cr, cr),
                stops.Get(), &rb)) &&
            rb) {
            rt->FillRectangle(D2D1::RectF(l, t, rSlice, bSlice), rb.Get());
        }
    };

    fillCornerSlice(outL, outT, inL, inT, inL, inT);  // TL
    fillCornerSlice(inR, outT, outR, inT, inR, inT);  // TR
    fillCornerSlice(outL, inB, inL, outB, inL, inB);  // BL
    fillCornerSlice(inR, inB, outR, outB, inR, inB);  // BR

    rt->SetAntialiasMode(prevAa);
}

void fillEllipse(ID2D1RenderTarget* rt, const RectF& rect, const Color& color) {
    if (!rt) return;
    auto brush = solidBrush(rt, color);
    if (!brush) return;
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rect.X + rect.Width * 0.5f,
                                                rect.Y + rect.Height * 0.5f),
                                  rect.Width * 0.5f, rect.Height * 0.5f),
                    brush.Get());
}

void fillTriangle(ID2D1RenderTarget* rt, float x1, float y1, float x2, float y2, float x3, float y3,
                  const Color& color) {
    if (!rt) return;
    ComPtr<ID2D1Factory> factory;
    rt->GetFactory(&factory);
    if (!factory) return;
    ComPtr<ID2D1PathGeometry> geometry;
    if (FAILED(factory->CreatePathGeometry(&geometry)) || !geometry) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(geometry->Open(&sink)) || !sink) return;
    sink->BeginFigure(D2D1::Point2F(x1, y1), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(x2, y2));
    sink->AddLine(D2D1::Point2F(x3, y3));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close())) return;
    auto brush = solidBrush(rt, color);
    if (!brush) return;
    rt->FillGeometry(geometry.Get(), brush.Get());
}

void fillEllipseGradient(ID2D1RenderTarget* rt, const RectF& rect, const Color& top,
                         const Color& bottom) {
    if (!rt) return;
    ComPtr<ID2D1LinearGradientBrush> brush;
    ComPtr<ID2D1GradientStopCollection> stops;
    D2D1_GRADIENT_STOP gs[2] = {{0.0f, top.d2d()}, {1.0f, bottom.d2d()}};
    if (FAILED(rt->CreateGradientStopCollection(gs, 2, &stops))) return;
    if (FAILED(rt->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.X, rect.Y),
                                                D2D1::Point2F(rect.X, rect.GetBottom())),
            stops.Get(), &brush))) {
        return;
    }
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(rect.X + rect.Width * 0.5f,
                                                rect.Y + rect.Height * 0.5f),
                                  rect.Width * 0.5f, rect.Height * 0.5f),
                    brush.Get());
}

void drawEllipseStroke(ID2D1RenderTarget* rt, const RectF& rect, const Color& color,
                       float stroke) {
    if (!rt) return;
    auto brush = solidBrush(rt, color);
    if (!brush) return;
    rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(rect.X + rect.Width * 0.5f,
                                                rect.Y + rect.Height * 0.5f),
                                  rect.Width * 0.5f, rect.Height * 0.5f),
                    brush.Get(), stroke);
}

void fillRectGradient(ID2D1RenderTarget* rt, const RectF& rect, const Color& a, const Color& b,
                      bool vertical) {
    if (!rt) return;
    ComPtr<ID2D1LinearGradientBrush> brush;
    ComPtr<ID2D1GradientStopCollection> stops;
    D2D1_GRADIENT_STOP gs[2] = {{0.0f, a.d2d()}, {1.0f, b.d2d()}};
    if (FAILED(rt->CreateGradientStopCollection(gs, 2, &stops))) return;
    const D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES props =
        vertical ? D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.X, rect.Y),
                                                       D2D1::Point2F(rect.X, rect.GetBottom()))
                 : D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.X, rect.Y),
                                                       D2D1::Point2F(rect.GetRight(), rect.Y));
    if (FAILED(rt->CreateLinearGradientBrush(props, stops.Get(), &brush))) return;
    rt->FillRectangle(rect.d2d(), brush.Get());
}

void radialGlow(ID2D1RenderTarget* rt, const RectF& rect, BYTE alpha, BYTE red, BYTE green,
                BYTE blue) {
    if (!rt) return;
    ComPtr<ID2D1GradientStopCollection> stops;
    D2D1_GRADIENT_STOP gs[2] = {
        {0.0f, D2D1::ColorF(red / 255.0f, green / 255.0f, blue / 255.0f, alpha / 255.0f)},
        {1.0f, D2D1::ColorF(red / 255.0f, green / 255.0f, blue / 255.0f, 0.0f)},
    };
    if (FAILED(rt->CreateGradientStopCollection(gs, 2, &stops))) return;
    ComPtr<ID2D1RadialGradientBrush> brush;
    const float cx = rect.X + rect.Width * 0.5f;
    const float cy = rect.Y + rect.Height * 0.5f;
    if (FAILED(rt->CreateRadialGradientBrush(
            D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0),
                                                rect.Width * 0.5f, rect.Height * 0.5f),
            stops.Get(), &brush))) {
        return;
    }
    rt->FillEllipse(
        D2D1::Ellipse(D2D1::Point2F(cx, cy), rect.Width * 0.5f, rect.Height * 0.5f),
        brush.Get());
}

void drawCrystalLogo(ID2D1RenderTarget* rt, const RectF& rect, const CrystalPalette& colors,
                     bool darkBg) {
    if (!rt || rect.Width <= 0.0f || rect.Height <= 0.0f) return;
    ComPtr<ID2D1Factory> factory;
    rt->GetFactory(&factory);
    if (!factory) return;

    const D2D1_ANTIALIAS_MODE prevAa = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    const float cx = rect.X + rect.Width * 0.5f;
    const float cy = rect.Y + rect.Height * 0.5f;
    const float hexR = std::min(rect.Width, rect.Height) * 0.47f;
    const float dx = hexR * 0.8660254f;
    const float dy = hexR * 0.5f;

    // 柔光/浅影托底，防止深浅背景融合
    if (colors.shadow.GetA() > 0) {
        const float auraScale = darkBg ? 1.35f : 1.18f;
        const float auraDy = darkBg ? 0.0f : std::max(0.8f, hexR * 0.06f);
        radialGlow(rt,
                   RectF(cx - hexR * auraScale, cy - hexR * auraScale + auraDy,
                         hexR * auraScale * 2.0f, hexR * auraScale * 2.0f),
                   colors.shadow.GetA(), colors.shadow.GetR(), colors.shadow.GetG(),
                   colors.shadow.GetB());
    }

    const D2D1_POINT_2F ptT = D2D1::Point2F(cx, cy - hexR);
    const D2D1_POINT_2F ptUR = D2D1::Point2F(cx + dx, cy - dy);
    const D2D1_POINT_2F ptLR = D2D1::Point2F(cx + dx, cy + dy);
    const D2D1_POINT_2F ptB = D2D1::Point2F(cx, cy + hexR);
    const D2D1_POINT_2F ptLL = D2D1::Point2F(cx - dx, cy + dy);
    const D2D1_POINT_2F ptUL = D2D1::Point2F(cx - dx, cy - dy);

    ComPtr<ID2D1PathGeometry> hexGeo;
    if (SUCCEEDED(factory->CreatePathGeometry(&hexGeo)) && hexGeo) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(hexGeo->Open(&sink)) && sink) {
            sink->BeginFigure(ptT, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(ptUR);
            sink->AddLine(ptLR);
            sink->AddLine(ptB);
            sink->AddLine(ptLL);
            sink->AddLine(ptUL);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) {
                if (auto baseBrush = solidBrush(rt, colors.base)) {
                    rt->FillGeometry(hexGeo.Get(), baseBrush.Get());
                }
            }
        }
    }

    // 6 个清晰分明的三棱晶面
    fillTriangle(rt, ptT.x, ptT.y, ptUL.x, ptUL.y, cx, cy, colors.fTopLeft);
    fillTriangle(rt, ptT.x, ptT.y, ptUR.x, ptUR.y, cx, cy, colors.fTopRight);
    fillTriangle(rt, ptUL.x, ptUL.y, ptLL.x, ptLL.y, cx, cy, colors.fMidLeft);
    fillTriangle(rt, ptUR.x, ptUR.y, ptLR.x, ptLR.y, cx, cy, colors.fMidRight);
    fillTriangle(rt, ptLL.x, ptLL.y, ptB.x, ptB.y, cx, cy, colors.fBotLeft);
    fillTriangle(rt, ptLR.x, ptLR.y, ptB.x, ptB.y, cx, cy, colors.fBotRight);

    if (hexGeo && colors.rim.GetA() > 0) {
        if (auto rimBrush = solidBrush(rt, colors.rim)) {
            rt->DrawGeometry(hexGeo.Get(), rimBrush.Get(), rect.Height >= 36.0f ? 1.2f : 0.9f);
        }
    }

    // Figma Vector_5 双八分音符矢量路径
    const float s = hexR / 80.0f;
    const float noteCy = cy + hexR * 0.015f;
    auto pt = [&](float fx, float fy) -> D2D1_POINT_2F {
        return D2D1::Point2F(cx + (fx - 100.0f) * s, noteCy + (fy - 100.0f) * s);
    };
    ComPtr<ID2D1PathGeometry> noteGeo;
    if (SUCCEEDED(factory->CreatePathGeometry(&noteGeo)) && noteGeo) {
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(noteGeo->Open(&sink)) && sink) {
            sink->BeginFigure(pt(140.8f, 57.6f), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddBezier(D2D1::BezierSegment(pt(140.8f, 56.4621f), pt(140.262f, 55.3911f),
                                                pt(139.349f, 54.7118f)));
            sink->AddBezier(D2D1::BezierSegment(pt(138.436f, 54.0325f), pt(137.256f, 53.8248f),
                                                pt(136.166f, 54.1519f)));
            sink->AddLine(pt(88.1655f, 68.5519f));
            sink->AddBezier(D2D1::BezierSegment(pt(86.6428f, 69.0087f), pt(85.6f, 70.4102f),
                                                pt(85.6f, 72.0f)));
            sink->AddLine(pt(85.6f, 119.411f));
            sink->AddBezier(D2D1::BezierSegment(pt(82.8788f, 117.513f), pt(79.5694f, 116.4f),
                                                pt(76.0f, 116.4f)));
            sink->AddBezier(D2D1::BezierSegment(pt(66.7216f, 116.4f), pt(59.2f, 123.922f),
                                                pt(59.2f, 133.2f)));
            sink->AddBezier(D2D1::BezierSegment(pt(59.2f, 142.478f), pt(66.7216f, 150.0f),
                                                pt(76.0f, 150.0f)));
            sink->AddBezier(D2D1::BezierSegment(pt(85.2784f, 150.0f), pt(92.8f, 142.478f),
                                                pt(92.8f, 133.2f)));
            sink->AddBezier(D2D1::BezierSegment(pt(92.8f, 132.924f), pt(92.7934f, 132.651f),
                                                pt(92.7803f, 132.379f)));
            sink->AddBezier(D2D1::BezierSegment(pt(92.7933f, 132.254f), pt(92.8f, 132.128f),
                                                pt(92.8f, 132.0f)));
            sink->AddLine(pt(92.8f, 93.8784f));
            sink->AddLine(pt(133.6f, 81.6385f));
            sink->AddLine(pt(133.6f, 109.811f));
            sink->AddBezier(D2D1::BezierSegment(pt(130.879f, 107.913f), pt(127.569f, 106.8f),
                                                pt(124.0f, 106.8f)));
            sink->AddBezier(D2D1::BezierSegment(pt(114.722f, 106.8f), pt(107.2f, 114.322f),
                                                pt(107.2f, 123.6f)));
            sink->AddBezier(D2D1::BezierSegment(pt(107.2f, 132.878f), pt(114.722f, 140.4f),
                                                pt(124.0f, 140.4f)));
            sink->AddBezier(D2D1::BezierSegment(pt(133.278f, 140.4f), pt(140.8f, 132.878f),
                                                pt(140.8f, 123.6f)));
            sink->AddBezier(D2D1::BezierSegment(pt(140.8f, 123.325f), pt(140.793f, 123.051f),
                                                pt(140.78f, 122.779f)));
            sink->AddBezier(D2D1::BezierSegment(pt(140.793f, 122.654f), pt(140.8f, 122.528f),
                                                pt(140.8f, 122.4f)));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) {
                if (rect.Height >= 28.0f) {
                    ComPtr<ID2D1TransformedGeometry> noteShadowGeo;
                    if (SUCCEEDED(factory->CreateTransformedGeometry(
                            noteGeo.Get(), D2D1::Matrix3x2F::Translation(0.0f, hexR * 0.045f),
                            &noteShadowGeo)) &&
                        noteShadowGeo) {
                        if (auto sb = solidBrush(rt, Color(42, 0, 0, 0))) {
                            rt->FillGeometry(noteShadowGeo.Get(), sb.Get());
                        }
                    }
                }
                if (auto whiteBrush = solidBrush(rt, Color(255, 255, 255, 255))) {
                    rt->FillGeometry(noteGeo.Get(), whiteBrush.Get());
                }
            }
        }
    }

    rt->SetAntialiasMode(prevAa);
}

void drawDiagonalSplitSwatch(ID2D1RenderTarget* rt, const RectF& rect, float radius,
                             const Color& topLeftLight, const Color& bottomRightDark,
                             const Color& innerBorder, bool hover, float hoverT) {
    if (!rt || rect.Width <= 0.0f || rect.Height <= 0.0f) return;
    ComPtr<ID2D1Factory> factory;
    rt->GetFactory(&factory);
    if (!factory) return;

    const float effectiveHover =
        hoverT >= 0.0f ? std::clamp(hoverT, 0.0f, 1.0f) : (hover ? 1.0f : 0.0f);

    const D2D1_ANTIALIAS_MODE prevAa = rt->GetAntialiasMode();
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    ComPtr<ID2D1RoundedRectangleGeometry> clipGeo;
    ComPtr<ID2D1Layer> layer;
    if (SUCCEEDED(factory->CreateRoundedRectangleGeometry(rect.rounded(radius), &clipGeo)) &&
        clipGeo && SUCCEEDED(rt->CreateLayer(nullptr, &layer)) && layer) {
        rt->PushLayer(D2D1::LayerParameters(rect.d2d(), clipGeo.Get()), layer.Get());
        if (auto darkBrush = solidBrush(rt, bottomRightDark)) {
            rt->FillRectangle(rect.d2d(), darkBrush.Get());
        }
        fillTriangle(rt, rect.X, rect.Y, rect.GetRight(), rect.Y, rect.X, rect.GetBottom(),
                     topLeftLight);
        if (effectiveHover > 0.01f) {
            const BYTE veilAlpha = static_cast<BYTE>(std::lround(32.0f * effectiveHover));
            if (auto veilBrush = solidBrush(rt, Color(veilAlpha, 255, 255, 255))) {
                rt->FillRectangle(rect.d2d(), veilBrush.Get());
            }
        }
        rt->PopLayer();
    } else {
        fillRounded(rt, rect, radius, bottomRightDark);
    }

    if (innerBorder.GetA() > 0) {
        drawRoundedStroke(rt, rect, radius, innerBorder, 1.0f);
    }
    rt->SetAntialiasMode(prevAa);
}

void drawText(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, IDWriteTextFormat* format,
              const wchar_t* text, const RectF& rect, const Color& color,
              DWRITE_TEXT_ALIGNMENT align, DWRITE_PARAGRAPH_ALIGNMENT paragraph, bool ellipsis,
              bool wrap) {
    if (!rt || !dwrite || !format || !text) return;
    DWRITE_TRIMMING noTrim{DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0};
    format->SetTrimming(&noTrim, nullptr);
    format->SetTextAlignment(align);
    format->SetParagraphAlignment(paragraph);
    format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    ComPtr<IDWriteInlineObject> trimmingSign;
    if (ellipsis && SUCCEEDED(dwrite->CreateEllipsisTrimmingSign(format, &trimmingSign)) &&
        trimmingSign) {
        DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        format->SetTrimming(&trimming, trimmingSign.Get());
    }
    if (auto brush = solidBrush(rt, color)) {
        rt->DrawText(text, static_cast<UINT32>(wcslen(text)), format, rect.d2d(), brush.Get(),
                     D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
    }
    if (ellipsis) {
        format->SetTrimming(&noTrim, nullptr);
    }
}

void drawTextPoint(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, IDWriteTextFormat* format,
                   const wchar_t* text, float x, float y, const Color& color) {
    if (!text) return;
    drawText(rt, dwrite, format, text, RectF(x, y, 4000.0f, 64.0f), color);
}

void blitBitmap(ID2D1RenderTarget* rt, ID2D1Bitmap* bitmap, float opacity) {
    if (!rt || !bitmap) return;
    const D2D1_SIZE_F size = rt->GetSize();
    rt->DrawBitmap(bitmap, D2D1::RectF(0, 0, size.width, size.height), opacity,
                   D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
}

void blitBitmapRect(ID2D1RenderTarget* dst, ID2D1Bitmap* bitmap, const D2D1_RECT_F& dest,
                    const D2D1_RECT_F& src) {
    if (!dst || !bitmap) return;
    dst->DrawBitmap(bitmap, dest, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, src);
}

void fillRoundedBitmap(ID2D1RenderTarget* rt, ID2D1Bitmap* bitmap, const RectF& rect,
                       float radius, BitmapCropAlign align, float opacity) {
    const float clampedOpacity = std::clamp(opacity, 0.0f, 1.0f);
    if (!rt || !bitmap || rect.Width <= 0.0f || rect.Height <= 0.0f || clampedOpacity <= 0.001f) {
        return;
    }
    const D2D1_SIZE_F size = bitmap->GetSize();
    if (size.width <= 0.0f || size.height <= 0.0f) return;
    const float scale = std::max(rect.Width / size.width, rect.Height / size.height);
    const float scaledW = size.width * scale;
    const float scaledH = size.height * scale;
    const float drawX = align == BitmapCropAlign::RightCenter
                            ? (rect.GetRight() - scaledW)
                            : (rect.X + (rect.Width - scaledW) * 0.5f);
    const float drawY = rect.Y + (rect.Height - scaledH) * 0.5f;
    ComPtr<ID2D1BitmapBrush> brush;
    const D2D1_BITMAP_BRUSH_PROPERTIES props = D2D1::BitmapBrushProperties(
        D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
        D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    if (FAILED(rt->CreateBitmapBrush(bitmap, props, &brush)) || !brush) return;
    brush->SetOpacity(clampedOpacity);
    brush->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                        D2D1::Matrix3x2F::Translation(drawX, drawY));
    if (radius <= 0.0f) {
        rt->FillRectangle(rect.d2d(), brush.Get());
    } else {
        rt->FillRoundedRectangle(rect.rounded(radius), brush.Get());
    }
}

void drawDragHandleDots(ID2D1RenderTarget* rt, const RectF& slot, const Color& color) {
    if (!rt) return;
    auto brush = solidBrush(rt, color);
    if (!brush) return;
    const float cx = slot.X + slot.Width * 0.5f;
    const float cy = slot.Y + slot.Height * 0.5f;
    constexpr float dx = 2.5f;
    constexpr float dy = 3.5f;
    constexpr float r = 1.15f;
    for (int row = -1; row <= 1; ++row) {
        for (int col = -1; col <= 1; col += 2) {
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + col * dx * 0.7f, cy + row * dy), r, r),
                            brush.Get());
        }
    }
}

void drawSpectrumBars(ID2D1RenderTarget* rt, const RectF& slot, const Color& color, bool playing) {
    if (!rt) return;
    auto brush = solidBrush(rt, color);
    if (!brush) return;
    const float cx = slot.X + slot.Width * 0.5f;
    const float bottom = slot.Y + slot.Height * 0.5f + 5.5f;
    constexpr float barW = 2.4f;
    constexpr float gap = 2.0f;
    const float heights[3] = {
        playing ? 6.5f : 3.2f,
        playing ? 11.0f : 4.2f,
        playing ? 8.0f : 3.2f,
    };
    const float startX = cx - (barW * 3.0f + gap * 2.0f) * 0.5f;
    for (int i = 0; i < 3; ++i) {
        const float x = startX + i * (barW + gap);
        const float h = heights[i];
        const RectF bar(x, bottom - h, barW, h);
        rt->FillRoundedRectangle(bar.rounded(1.0f), brush.Get());
    }
}

}  // namespace crystune::paint
