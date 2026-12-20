#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <wrl/client.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wincodec.h>
#include <windows.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace crystune::paint {

enum class Repaint : std::uint32_t {
    None = 0,
    Progress = 1u << 0,
    Scene = 1u << 1,
    Shell = 1u << 2,
};

enum class BitmapCropAlign {
    Center,
    RightCenter,
};

constexpr Repaint operator|(Repaint a, Repaint b) noexcept {
    return static_cast<Repaint>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}
constexpr Repaint operator&(Repaint a, Repaint b) noexcept {
    return static_cast<Repaint>(static_cast<std::uint32_t>(a) & static_cast<std::uint32_t>(b));
}
constexpr Repaint& operator|=(Repaint& a, Repaint b) noexcept {
    a = a | b;
    return a;
}
constexpr bool any(Repaint flags) noexcept {
    return static_cast<std::uint32_t>(flags) != 0;
}
constexpr bool has(Repaint flags, Repaint bit) noexcept {
    return (flags & bit) == bit;
}

struct Color {
    BYTE a = 255;
    BYTE r = 0;
    BYTE g = 0;
    BYTE b = 0;

    Color() = default;
    Color(BYTE aa, BYTE rr, BYTE gg, BYTE bb) : a(aa), r(rr), g(gg), b(bb) {}

    BYTE GetA() const { return a; }
    BYTE GetR() const { return r; }
    BYTE GetG() const { return g; }
    BYTE GetB() const { return b; }

    D2D1_COLOR_F d2d() const {
        return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
    }
};

struct PointF {
    float X = 0;
    float Y = 0;
    PointF() = default;
    PointF(float x, float y) : X(x), Y(y) {}
};

struct RectF {
    float X = 0;
    float Y = 0;
    float Width = 0;
    float Height = 0;

    RectF() = default;
    RectF(float x, float y, float w, float h) : X(x), Y(y), Width(w), Height(h) {}

    float GetLeft() const { return X; }
    float GetTop() const { return Y; }
    float GetRight() const { return X + Width; }
    float GetBottom() const { return Y + Height; }

    D2D1_RECT_F d2d() const { return D2D1::RectF(X, Y, X + Width, Y + Height); }
    D2D1_ROUNDED_RECT rounded(float radius) const {
        return D2D1::RoundedRect(d2d(), radius, radius);
    }
};

inline RECT scaleLogicalPixelRect(const RectF& logical, float uiScale, int clientWidth,
                                  int clientHeight) {
    if (logical.Width <= 0.0f || logical.Height <= 0.0f || clientWidth <= 0 ||
        clientHeight <= 0) {
        return RECT{0, 0, 0, 0};
    }
    RECT pixel{
        static_cast<LONG>(logical.X * uiScale) - 2,
        static_cast<LONG>(logical.Y * uiScale) - 2,
        static_cast<LONG>((logical.X + logical.Width) * uiScale) + 2,
        static_cast<LONG>((logical.Y + logical.Height) * uiScale) + 2,
    };
    if (pixel.left < 0) pixel.left = 0;
    if (pixel.top < 0) pixel.top = 0;
    if (pixel.right > clientWidth) pixel.right = clientWidth;
    if (pixel.bottom > clientHeight) pixel.bottom = clientHeight;
    return pixel;
}

struct BackdropAnalysis {
    bool isLight = false;
    float scrimExtra = 0.0f;
    float avgLuma = 0.0f;
    float topLuma = 0.0f;
    float bottomLuma = 0.0f;
    float lumaStd = 0.0f;
};

struct CoverDecodedAssets {
    Microsoft::WRL::ComPtr<ID2D1Bitmap> cover;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> backdrop;
    BackdropAnalysis analysis;
};

struct DecodedCoverBuffers {
    std::vector<std::uint8_t> coverPixels;
    std::uint32_t coverW = 0;
    std::uint32_t coverH = 0;
    std::vector<std::uint8_t> backdropPixels;
    std::uint32_t bgW = 0;
    std::uint32_t bgH = 0;
    BackdropAnalysis analysis{};

    bool valid() const noexcept { return !coverPixels.empty() && coverW > 0 && coverH > 0; }
};

/// Composites transparent pixels over dark base, computes Rec.709 regional luma stats,
/// and applies a separable multi-pass box blur with edge clamping in-place.
BackdropAnalysis computeBackdropLumaAndBlur(std::uint8_t* pbgraPixels, int width, int height,
                                            int blurPasses = 3, int blurRadius = 5);

/// Decodes and resizes cover artwork off-thread into CPU BGRA buffers and blurred backdrop data.
DecodedCoverBuffers decodeCoverBuffersFromMemory(const std::uint8_t* data, std::size_t size,
                                                 std::uint32_t maxDisplayPx);

// Cache only the small, fixed vocabulary of controls. Layouts use logical
// coordinates and are released with their font set on language/DPI changes.
struct ControlTextCache {
    struct Run {
        IDWriteTextFormat* format;
        std::wstring text;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        float width;
        float offsetX;
        float offsetY;
    };
    std::vector<Run> runs;
    const Run* measure(IDWriteFactory* factory, IDWriteTextFormat* format, const wchar_t* text);
    // Reserve space for an optional leading icon. Return the left edge of the
    // centered icon + label group for the caller drawing the icon.
    float draw(ID2D1RenderTarget* rt, IDWriteFactory* factory, IDWriteTextFormat* format,
               const wchar_t* text, const RectF& rect, const Color& color, float prefix = 0);
};

struct TextFormats {
    ControlTextCache transport;
    float dpiScale = 0.0f;
    bool chineseUi = false;
    bool ready = false;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> brand;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> brandCompact;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> bodyStrong;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> bodyFont;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> captionFont;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> command;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> queueTitle;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> symbol12;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> symbol14;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> symbol16;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> symbol20;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> symbol24;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> symbol32;

    void reset();
    bool ensure(IDWriteFactory* factory, float scale, const wchar_t* symbolFont, bool chinese,
                const wchar_t* uiFont, const wchar_t* displayFont);
};

struct SettingsTextFormats {
    ControlTextCache controls;
    float dpiScale = 0.0f;
    bool chineseUi = false;
    bool ready = false;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> group;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> section;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> body;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> option;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> symbol;

    void reset();
    bool ensure(IDWriteFactory* factory, float scale, const wchar_t* symbolFont, bool chinese,
                const wchar_t* uiFont, const wchar_t* displayFont);
};

struct Device {
    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> hwndRt;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> shellRt;
    Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> sceneRt;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> settingsRt;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> aboutRt;
    HWND hwnd = nullptr;
    HWND settingsHwnd = nullptr;
    HWND aboutHwnd = nullptr;
    int width = 0;
    int height = 0;
    int settingsWidth = 0;
    int settingsHeight = 0;
    int aboutWidth = 0;
    int aboutHeight = 0;
    bool shellValid = false;
    bool sceneValid = false;

    bool initialize();
    void releaseTargets();
    void releaseSettingsTarget();
    void releaseAboutTarget();
    void releaseAll();
    bool ensureMain(HWND window, int nextWidth, int nextHeight);
    bool ensureSettings(HWND window, int nextWidth, int nextHeight);
    bool ensureAbout(HWND window, int nextWidth, int nextHeight);
    bool ensureLayerTargets();
    CoverDecodedAssets createCoverBitmaps(ID2D1RenderTarget* target,
                                            const DecodedCoverBuffers& buffers);
    CoverDecodedAssets decodeCoverFromMemory(ID2D1RenderTarget* target, const std::uint8_t* data,
                                             std::size_t size, std::uint32_t maxDisplayPx);
    bool fontFamilyExists(const wchar_t* name) const;
};

struct CrystalPalette {
    Color base;
    Color fTopLeft;
    Color fTopRight;
    Color fMidLeft;
    Color fMidRight;
    Color fBotLeft;
    Color fBotRight;
    Color rim;
    Color shadow;
};

void fillRounded(ID2D1RenderTarget* rt, const RectF& rect, float radius, const Color& color);
void fillRoundedGradient(ID2D1RenderTarget* rt, const RectF& rect, float radius,
                         const Color& top, const Color& bottom, bool vertical);
void drawRoundedStroke(ID2D1RenderTarget* rt, const RectF& rect, float radius,
                       const Color& color, float stroke = 1.0f);
void drawRoundedShadow(ID2D1RenderTarget* rt, const RectF& rect, float radius, const Color& shadow,
                       int layers = 4, float offsetY = 2.0f);
void fillEllipse(ID2D1RenderTarget* rt, const RectF& rect, const Color& color);
void fillEllipseGradient(ID2D1RenderTarget* rt, const RectF& rect, const Color& top,
                         const Color& bottom);
void fillTriangle(ID2D1RenderTarget* rt, float x1, float y1, float x2, float y2, float x3, float y3,
                  const Color& color);
void drawEllipseStroke(ID2D1RenderTarget* rt, const RectF& rect, const Color& color,
                       float stroke = 1.0f);
void fillRectGradient(ID2D1RenderTarget* rt, const RectF& rect, const Color& a, const Color& b,
                      bool vertical);
void radialGlow(ID2D1RenderTarget* rt, const RectF& rect, BYTE alpha, BYTE red, BYTE green,
                BYTE blue);
void drawCrystalLogo(ID2D1RenderTarget* rt, const RectF& rect, const CrystalPalette& colors,
                     bool darkBg);
void drawDiagonalSplitSwatch(ID2D1RenderTarget* rt, const RectF& rect, float radius,
                             const Color& topLeftLight, const Color& bottomRightDark,
                             const Color& innerBorder, bool hover, float hoverT = -1.0f);
void drawText(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, IDWriteTextFormat* format,
              const wchar_t* text, const RectF& rect, const Color& color,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
              DWRITE_PARAGRAPH_ALIGNMENT paragraph = DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
              bool ellipsis = false, bool wrap = false);
void drawTextPoint(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, IDWriteTextFormat* format,
                   const wchar_t* text, float x, float y, const Color& color);
void blitBitmap(ID2D1RenderTarget* rt, ID2D1Bitmap* bitmap, float opacity = 1.0f);
void blitBitmapRect(ID2D1RenderTarget* dst, ID2D1Bitmap* bitmap, const D2D1_RECT_F& dest,
                    const D2D1_RECT_F& src);
void fillRoundedBitmap(ID2D1RenderTarget* rt, ID2D1Bitmap* bitmap, const RectF& rect, float radius,
                       BitmapCropAlign align = BitmapCropAlign::Center, float opacity = 1.0f);
void drawDragHandleDots(ID2D1RenderTarget* rt, const RectF& slot, const Color& color);
void drawSpectrumBars(ID2D1RenderTarget* rt, const RectF& slot, const Color& color, bool playing);

}  // namespace crystune::paint
