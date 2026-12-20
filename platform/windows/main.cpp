#include <windows.h>
#include <windowsx.h>
#include <audioclient.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <knownfolders.h>
#include <objidl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <SystemMediaTransportControlsInterop.h>
#include <wrl/client.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <climits>
#include <cmath>
#include <deque>
#include <fstream>
#include <filesystem>
#include <future>
#include <iomanip>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "AppSettings.h"
#include "AtomicFile.h"
#include "CrystuneVersion.h"
#include "DefaultPlayer.h"
#include "PlaybackOrder.h"
#include "UiAsync.h"
#include "UiMetrics.h"
#include "UiPaint.h"
#include "Updater.h"
#include "WasapiPlayer.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "runtimeobject.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")

using Microsoft::WRL::ComPtr;
using crystune::paint::Color;
using crystune::paint::PointF;
using crystune::paint::RectF;

namespace {
constexpr UINT_PTR kUiTimer = 1;
constexpr int kUiTimerMs = 33;
constexpr UINT_PTR kAnimTimer = 2;
constexpr int kAnimTimerMs = 16;
constexpr UINT_PTR kSettingsAnimTimer = 3;
constexpr UINT_PTR kUpdateTimer = 4;
constexpr int kSettingsAnimTimerMs = 16;
constexpr float kAnimDurationMs = 300.0f;
constexpr UINT kSmtcButtonMessage = WM_APP + 1;
constexpr UINT kPlayFlushMessage = WM_APP + 3;
constexpr UINT kMediaChromeMessage = WM_APP + 4;
constexpr UINT kTrayMessage = WM_APP + 5;
constexpr UINT kTrayIconId = 1;
constexpr int kHotkeyPlayPause = 1;
constexpr int kHotkeyNext = 2;
constexpr int kHotkeyPrevious = 3;
constexpr int kHotkeyStop = 4;
constexpr UINT kRecentMenuClear = 39001;
constexpr UINT kRecentMenuBase = 39100;
constexpr UINT kQueueMenuPlay = 39200;
constexpr UINT kQueueMenuReveal = 39201;
constexpr UINT kQueueMenuRemove = 39202;
constexpr UINT kQueueMenuMoveUp = 39203;
constexpr UINT kQueueMenuMoveDown = 39204;
constexpr UINT kQueueHeaderRecent = 39220;
constexpr UINT kQueueHeaderImport = 39221;
constexpr UINT kQueueHeaderExport = 39222;
constexpr UINT kQueueHeaderModeReplace = 39223;
constexpr UINT kQueueHeaderModeAppend = 39224;
constexpr UINT kTrayMenuShow = 39300;
constexpr UINT kTrayMenuExit = 39301;
constexpr UINT kTrayMenuMiniMode = 39302;
constexpr DWORD kCopyDataOpenFiles = 0x43524E31;  // CRN1
constexpr wchar_t kSingleInstanceMutexName[] = L"Local\\Crystune.SingleInstance";
constexpr wchar_t kMainWindowClass[] = L"CrystuneWindow";
constexpr wchar_t kSettingsWindowClass[] = L"CrystuneSettingsWindow";
constexpr wchar_t kAboutWindowClass[] = L"CrystuneAboutWindow";
constexpr float kBasePlayerWidth = 520.0f;
constexpr float kBasePlayerHeight = 320.0f;
constexpr float kLargeCoverSize = 320.0f;
constexpr float kLargePlayerWidth = 700.0f;
constexpr float kSideQueueWidth = 300.0f;
constexpr float kBottomQueueHeight = 544.0f;
constexpr float kMiniWidth = 520.0f;
constexpr float kMiniHeight = 112.0f;
constexpr float kShellRadius = 6.0f;
constexpr float kChapterDot = 3.0f;
constexpr float kChapterSegGap = 1.5f;
// DWMWCP_ROUND / DWMWA_COLOR_DEFAULT — numeric to stay compatible across SDKs.
constexpr int kDwmCornerRound = 2;
constexpr COLORREF kDwmColorDefault = 0xFFFFFFFF;
constexpr float kSettingsLogicalWidth = 656.0f;
constexpr float kSettingsLogicalHeight = 480.0f;
constexpr float kSettingsSidebarW = 152.0f;
constexpr float kSettingsHeaderH = 52.0f;
constexpr float kSettingsContentTop = 52.0f;
constexpr float kSettingsContentBottomPad = 18.0f;
constexpr float kAboutLogicalWidth = 480.0f;
constexpr float kAboutLogicalHeight = 520.0f;
constexpr float kAboutContentTop = 92.0f;
constexpr float kAboutContentBottomPad = 44.0f;
constexpr float kQueueDragThreshold = 5.0f;
constexpr int kEdgeSnapLogicalPx = 10;
constexpr uint64_t kQueueAutoScrollMs = 45;
constexpr size_t kRecentMenuLimit = 10;
constexpr size_t kMaxAnimQueueRows = 16;

constexpr wchar_t kGlyphVolume[] = L"\uE767";
constexpr wchar_t kGlyphMute[] = L"\uE74F";
constexpr wchar_t kGlyphPlay[] = L"\uE768";
constexpr wchar_t kGlyphPause[] = L"\uE769";
constexpr wchar_t kGlyphPrevious[] = L"\uE892";
constexpr wchar_t kGlyphNext[] = L"\uE893";
constexpr wchar_t kGlyphShuffle[] = L"\uE8B1";
constexpr wchar_t kGlyphClose[] = L"\uE8BB";
constexpr wchar_t kGlyphRepeatOne[] = L"\uE8ED";
constexpr wchar_t kGlyphRepeatAll[] = L"\uE8EE";
constexpr wchar_t kGlyphMinimize[] = L"\uE921";
constexpr wchar_t kGlyphMusic[] = L"\uEC4F";
constexpr wchar_t kGlyphSettings[] = L"\uE713";
constexpr wchar_t kGlyphQueue[] = L"\uE8FD";
constexpr wchar_t kGlyphOpen[] = L"\uE8B7";
constexpr wchar_t kGlyphAdd[] = L"\uE710";
constexpr wchar_t kGlyphMore[] = L"\uE712";
constexpr wchar_t kGlyphPin[] = L"\uE718";
constexpr wchar_t kGlyphPinned[] = L"\uE840";
constexpr wchar_t kGlyphMiniContract[] = L"\uE73F";
constexpr wchar_t kGlyphMiniExpand[] = L"\uE740";
constexpr wchar_t kGlyphPalette[] = L"\uE790";
constexpr wchar_t kGlyphGeneral[] = L"\uE71D";
constexpr wchar_t kGlyphKeyboard[] = L"\uE765";
constexpr wchar_t kGlyphReset[] = L"\uE7A7";
constexpr wchar_t kGlyphOpenInNewWindow[] = L"\uE8A7";
constexpr wchar_t kGlyphExpand[] = L"\uE70D";
constexpr wchar_t kGlyphCollapse[] = L"\uE70E";

enum class RepeatMode : uint32_t { Off, All, One };
enum class UiLanguage : uint32_t { Chinese, English };
enum class ThemeMode : uint32_t { Cream = 0, Dark = 1, System = 2 };
enum class CoverPresentation : uint32_t { Card = 0, FullBleed = 1 };
enum class QueuePosition : uint32_t { Side = 0, Bottom = 1 };
enum class QueueRightInfo : uint32_t { Artist = 0, Format = 1, Folder = 2, None = 3 };
enum class QueueRowAction : uint8_t { None = 0, More = 1, Remove = 2 };

float easeOutCubic(float t) {
    const float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}

// 统一 300ms 缓动通道：支持中途反向平滑衔接与零空转精准收敛。
struct AnimChannel {
    float value = 0.0f;
    float startValue = 0.0f;
    float target = 0.0f;
    float elapsedMs = kAnimDurationMs;
    float durationMs = kAnimDurationMs;
    bool active = false;

    void snap(float v) {
        value = v;
        startValue = v;
        target = v;
        elapsedMs = durationMs;
        active = false;
    }

    void setTarget(float nextTarget) {
        if (std::fabs(nextTarget - target) <= 0.0005f) {
            if (!active && std::fabs(value - nextTarget) > 0.0005f) {
                startValue = value;
                elapsedMs = 0.0f;
                active = true;
            }
            return;
        }
        startValue = value;
        target = nextTarget;
        if (std::fabs(startValue - target) <= 0.0005f) {
            snap(target);
            return;
        }
        elapsedMs = 0.0f;
        active = true;
    }

    bool advance(float dtMs) {
        if (!active) return false;
        elapsedMs = std::min(durationMs, elapsedMs + std::max(0.0f, dtMs));
        const float linear =
            durationMs > 0.0f ? std::clamp(elapsedMs / durationMs, 0.0f, 1.0f) : 1.0f;
        const float next = (linear >= 1.0f)
            ? target
            : (startValue + (target - startValue) * easeOutCubic(linear));
        const bool changed = std::fabs(next - value) > 0.0002f || linear >= 1.0f;
        value = next;
        if (linear >= 1.0f) {
            value = target;
            active = false;
        }
        return changed;
    }
};

bool systemUsesDarkTheme() {
    DWORD light = 1;
    DWORD size = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) ==
        ERROR_SUCCESS) {
        return light == 0;
    }
    return false;
}

bool resolveThemeIsDark(ThemeMode theme, bool systemDark) {
    if (theme == ThemeMode::Dark) return true;
    if (theme == ThemeMode::Cream) return false;
    return systemDark;
}

// 主题风格 / 应用图标变体：索引即设置值，与资源 ID 一一对应（见 crystune.rc）。
// 资源 ID 1 = 青蓝水晶（桌面 exe 图标与加载兜底）；C（落日橙，ID 3）为默认界面主题搭配（奶油浅色 / 暖夜深色）。
constexpr uint32_t kAppIconVariantCount = 6;
constexpr uint32_t kDefaultAppIconVariant = 2;  // C 落日橙（默认：奶油浅色 / 暖夜深色）

struct ThemeSwatchPair {
    Color lightHalf;
    Color darkHalf;
};

ThemeSwatchPair themeSwatchPairFor(uint32_t variant) {
    switch (variant) {
    case 0: return {Color(255, 128, 224, 255), Color(255, 22, 104, 184)};  // 青蓝
    case 1: return {Color(255, 198, 190, 255), Color(255, 78, 56, 184)};   // 紫韵
    case 2: return {Color(255, 249, 194, 138), Color(255, 184, 82, 52)};   // 落日橙
    case 3: return {Color(255, 168, 190, 232), Color(255, 28, 41, 74)};    // 深空
    case 4: return {Color(255, 124, 230, 194), Color(255, 11, 124, 92)};   // 翡翠
    case 5: return {Color(255, 255, 188, 208), Color(255, 200, 56, 108)};  // 莓粉
    default: return {Color(255, 249, 194, 138), Color(255, 184, 82, 52)};
    }
}

crystune::paint::CrystalPalette crystalPaletteFor(uint32_t variant, bool darkBg) {
    const uint32_t v = variant < kAppIconVariantCount ? variant : kDefaultAppIconVariant;
    switch (v) {
    case 0:  // 青蓝 / Blue-Teal
        if (darkBg) {
            return {
                Color(255, 38, 160, 224),  Color(255, 128, 232, 255), Color(255, 82, 196, 252),
                Color(255, 56, 214, 204),  Color(255, 48, 148, 238),  Color(255, 26, 144, 158),
                Color(255, 34, 116, 200),  Color(125, 180, 240, 255), Color(58, 56, 184, 242),
            };
        }
        return {
            Color(255, 24, 132, 196), Color(255, 84, 198, 248), Color(255, 44, 162, 232),
            Color(255, 30, 184, 174), Color(255, 26, 118, 208), Color(255, 14, 104, 118),
            Color(255, 18, 82, 162),  Color(92, 18, 74, 118),   Color(68, 26, 82, 126),
        };
    case 1:  // 紫韵 / Violet（冷调靛紫，不含粉色）
        if (darkBg) {
            return {
                Color(255, 128, 112, 240), Color(255, 192, 182, 255), Color(255, 154, 140, 255),
                Color(255, 136, 154, 252), Color(255, 112, 96, 232),  Color(255, 82, 64, 194),
                Color(255, 98, 78, 214),   Color(135, 212, 204, 255), Color(60, 132, 114, 252),
            };
        }
        return {
            Color(255, 102, 84, 214), Color(255, 154, 142, 246), Color(255, 124, 106, 232),
            Color(255, 112, 122, 234), Color(255, 88, 70, 200),  Color(255, 60, 42, 158),
            Color(255, 72, 54, 178),  Color(92, 52, 38, 136),    Color(68, 60, 42, 146),
        };
    case 3:  // 深空 / Midnight（深色提亮星耀蓝宝，确保不融背景）
        if (darkBg) {
            return {
                Color(255, 92, 120, 196), Color(255, 176, 202, 255), Color(255, 136, 166, 238),
                Color(255, 124, 152, 224), Color(255, 92, 120, 196), Color(255, 64, 88, 156),
                Color(255, 78, 104, 176), Color(140, 196, 218, 255), Color(56, 122, 158, 232),
            };
        }
        return {
            Color(255, 58, 82, 148), Color(255, 122, 148, 216), Color(255, 92, 118, 186),
            Color(255, 78, 104, 174), Color(255, 54, 78, 142),  Color(255, 32, 50, 102),
            Color(255, 44, 64, 122), Color(95, 24, 34, 66),     Color(68, 24, 34, 66),
        };
    case 4:  // 翡翠 / Emerald
        if (darkBg) {
            return {
                Color(255, 42, 190, 146), Color(255, 114, 240, 196), Color(255, 64, 218, 168),
                Color(255, 72, 224, 196), Color(255, 34, 178, 134),  Color(255, 18, 136, 104),
                Color(255, 26, 156, 116), Color(125, 172, 248, 220), Color(56, 42, 196, 150),
            };
        }
        return {
            Color(255, 22, 160, 118), Color(255, 78, 210, 164), Color(255, 38, 186, 136),
            Color(255, 44, 194, 162), Color(255, 18, 148, 108), Color(255, 8, 106, 78),
            Color(255, 14, 126, 90),  Color(92, 10, 82, 58),    Color(68, 12, 86, 62),
        };
    case 5:  // 莓粉 / Rose（暖调樱粉玫瑰红，与紫韵明确区分）
        if (darkBg) {
            return {
                Color(255, 232, 102, 148), Color(255, 255, 188, 210), Color(255, 250, 144, 180),
                Color(255, 252, 162, 174), Color(255, 226, 88, 136),  Color(255, 180, 54, 100),
                Color(255, 202, 70, 118),  Color(130, 255, 212, 228), Color(58, 238, 110, 156),
            };
        }
        return {
            Color(255, 214, 76, 124), Color(255, 252, 158, 186), Color(255, 238, 112, 152),
            Color(255, 240, 132, 146), Color(255, 204, 64, 112), Color(255, 158, 36, 78),
            Color(255, 180, 50, 94),  Color(92, 126, 32, 64),    Color(68, 144, 44, 76),
        };
    case 2:  // 落日橙 / Sunset（奶油浅色 / 暖夜深色）
    default:
        if (darkBg) {
            return {
                Color(255, 226, 124, 84), Color(255, 255, 196, 134), Color(255, 246, 158, 104),
                Color(255, 238, 136, 102), Color(255, 214, 112, 76), Color(255, 174, 78, 52),
                Color(255, 194, 96, 62),  Color(125, 255, 220, 186), Color(56, 226, 124, 84),
            };
        }
        return {
            Color(255, 200, 98, 60), Color(255, 242, 164, 98), Color(255, 226, 128, 74),
            Color(255, 218, 110, 78), Color(255, 192, 88, 54), Color(255, 148, 56, 36),
            Color(255, 168, 72, 44), Color(92, 120, 48, 28),   Color(68, 124, 58, 36),
        };
    }
}

const wchar_t* appIconVariantName(uint32_t variant, bool chinese) {
    switch (variant) {
    case 0: return chinese ? L"青蓝" : L"Blue-Teal";
    case 1: return chinese ? L"紫韵" : L"Violet";
    case 2: return chinese ? L"落日橙（默认）" : L"Sunset (default)";
    case 3: return chinese ? L"深空" : L"Midnight";
    case 4: return chinese ? L"翡翠" : L"Emerald";
    case 5: return chinese ? L"莓粉" : L"Rose";
    default: return chinese ? L"落日橙（默认）" : L"Sunset (default)";
    }
}
enum class DragTarget { None, Progress, Volume, QueueScroll, QueueRow };
enum class Hit {
    None, Brand, Settings, Open, Queue, MiniMode, Pin, QueueAdd, QueueMore,
    Minimize, Close, Previous, Play, Next, Shuffle, Repeat, Progress, TimeToggle,
    Volume, Mute, Chapter, ChapterPrev, ChapterNext, QueueScroll, Count
};
constexpr size_t kHitCount = static_cast<size_t>(Hit::Count);

enum class SettingsTab : uint32_t {
    Appearance = 0,
    Playback = 1,
    General = 2,
    Hotkeys = 3
};
constexpr uint32_t kSettingsTabCount = 4;

enum class AboutFocus { None, Update, Releases };

enum class SettingsHitKind {
    None,
    Close,
    Tab,
    ResetHotkeys,
    DefaultPlayer,
    AssociationSummary,
    DismissAssociations,
    SolidBackgroundToggle,
    CoverBackdropToggle,
    Cream,
    Dark,
    SystemTheme,
    CoverCard,
    CoverFullBleed,
    QueueSide,
    QueueBottom,
    QueueRightArtist,
    QueueRightFormat,
    QueueRightFolder,
    QueueRightNone,
    SeekMinus,
    SeekPlus,
    WheelVolume,
    WheelSeek,
    NumberKeySeekToggle,
    PrefetchNextToggle,
    CueAsPlaylistToggle,
    Chinese,
    English,
    StartupCentered,
    StartupRemembered,
    CloseToTrayOn,
    CloseToTrayOff,
    SingleInstanceToggle,
    EdgeSnapToggle,
    AutoCheckToggle,
    UpdateOnExitToggle,
    AppIcon,
    Hotkey
};

struct SettingsHit {
    SettingsHitKind kind = SettingsHitKind::None;
    uint32_t action = 0;
    uint32_t slot = 0;
};

struct UiLayout {
    float windowW = kBasePlayerWidth;
    float windowH = kBasePlayerHeight;
    bool isMini = false;
    bool hasQueue = false;
    bool sideQueue = false;
    bool bottomQueue = false;
    bool fullBleed = false;

    RectF mainArea{};
    RectF backdropArea{};
    RectF dragBand{};
    RectF appIcon{};
    RectF brand{};
    float brandTextX = 0.0f;
    float brandTextY = 0.0f;
    bool compactBrand = false;
    RectF open{};
    RectF queue{};
    RectF settings{};
    RectF miniMode{};
    RectF pin{};
    RectF topDivider{};
    RectF minimize{};
    RectF close{};
    float topIconSize = 16.0f;

    RectF cover{};
    float coverRadius = 12.0f;
    bool coverShadow = true;
    bool coverStroke = false;
    RectF fullBleedDivider{};
    RectF title{};
    RectF artist{};
    RectF album{};
    RectF statusPill{};
    bool hasStatusPill = false;

    RectF progressTrack{};
    RectF progressHit{};
    float progressRadius = 2.0f;
    bool progressHasThumb = true;
    RectF timeLeft{};
    RectF timeRight{};
    RectF timeMini{};
    bool hasChapters = false;
    RectF chapterStrip{};
    RectF chapterHoverZone{};
    RectF chapterPrev{};
    RectF chapterNext{};
    float chapterQuietY = 0.0f;
    float chapterQuietH = 4.0f;
    float chapterExpandedBottomY = 0.0f;
    float chapterExpandedH = 10.0f;
    float chapterTooltipY = 0.0f;
    float chapterTooltipH = 18.0f;

    bool hasTransportModes = true;
    bool hasVolume = true;
    RectF shuffle{};
    RectF repeat{};
    float modeDotY = 0.0f;
    RectF previous{};
    RectF play{};
    RectF next{};
    RectF mute{};
    RectF volumeTrack{};
    RectF volumeHit{};

    RectF queuePanel{};
    RectF queueDivider{};
    RectF queueTitle{};
    RectF queueCount{};
    RectF queueAdd{};
    RectF queueMore{};
    RectF queueRowsArea{};
    float queueRowHeight = 32.0f;
    size_t visibleQueueRows = 8;
    float queueRightColMaxW = 78.0f;
    RectF queueScrollbar{};
    RectF queueScrollHit{};

    RectF progressDirtyRect{};
    RectF timeDirtyRect{};
    RectF volumeDirtyRect{};
};

UiLayout computeUiLayout(bool miniMode, bool queueVisible, QueuePosition queuePos,
                         CoverPresentation coverStyle) {
    UiLayout l;
    if (miniMode) {
        l.windowW = kMiniWidth;
        l.windowH = kMiniHeight;
        l.isMini = true;
        l.mainArea = RectF(0.0f, 0.0f, kMiniWidth, kMiniHeight);
        l.backdropArea = l.mainArea;
        l.dragBand = RectF(0.0f, 0.0f, kMiniWidth, 96.0f);
        l.cover = RectF(16.0f, 20.0f, 64.0f, 64.0f);
        l.coverRadius = 8.0f;
        l.coverShadow = true;
        l.coverStroke = false;
        l.title = RectF(94.0f, 18.0f, 204.0f, 22.0f);
        l.artist = RectF(94.0f, 43.0f, 204.0f, 16.0f);
        l.timeMini = RectF(94.0f, 63.0f, 204.0f, 16.0f);
        l.hasStatusPill = false;

        l.previous = RectF(306.0f, 34.0f, 36.0f, 36.0f);
        l.play = RectF(346.0f, 28.0f, 48.0f, 48.0f);
        l.next = RectF(398.0f, 34.0f, 36.0f, 36.0f);

        l.miniMode = RectF(452.0f, 12.0f, 26.0f, 26.0f);
        l.pin = RectF(482.0f, 12.0f, 26.0f, 26.0f);
        l.queue = RectF(452.0f, 40.0f, 26.0f, 26.0f);
        l.mute = RectF(482.0f, 40.0f, 26.0f, 26.0f);
        l.minimize = RectF(452.0f, 68.0f, 26.0f, 26.0f);
        l.close = RectF(482.0f, 68.0f, 26.0f, 26.0f);
        l.topIconSize = 14.0f;

        l.hasTransportModes = false;
        l.hasVolume = false;
        l.hasChapters = false;
        l.progressTrack = RectF(0.0f, 109.0f, kMiniWidth, 3.0f);
        l.progressHit = RectF(0.0f, 96.0f, kMiniWidth, 16.0f);
        l.progressRadius = 0.0f;
        l.progressHasThumb = false;
        l.progressDirtyRect = RectF(0.0f, 94.0f, kMiniWidth, 18.0f);
        l.timeDirtyRect = RectF(92.0f, 61.0f, 208.0f, 20.0f);
        return l;
    }

    l.hasQueue = queueVisible;
    l.sideQueue = queueVisible && queuePos == QueuePosition::Side;
    l.bottomQueue = queueVisible && queuePos == QueuePosition::Bottom;
    l.fullBleed = coverStyle == CoverPresentation::FullBleed;
    const float mainW = l.fullBleed ? kLargePlayerWidth : kBasePlayerWidth;
    l.windowW = l.sideQueue ? (mainW + kSideQueueWidth) : mainW;
    l.windowH = l.bottomQueue ? kBottomQueueHeight : kBasePlayerHeight;
    l.mainArea = RectF(0.0f, 0.0f, mainW, kBasePlayerHeight);
    l.dragBand = RectF(0.0f, 0.0f, l.windowW, 54.0f);

    if (l.fullBleed) {
        l.cover = RectF(0.0f, 0.0f, kLargeCoverSize, kBasePlayerHeight);
        l.coverRadius = 0.0f;
        l.coverShadow = false;
        l.coverStroke = false;
        l.fullBleedDivider = RectF(kLargeCoverSize, 0.0f, 1.0f, kBasePlayerHeight);
        l.backdropArea =
            RectF(kLargeCoverSize, 0.0f, mainW - kLargeCoverSize, kBasePlayerHeight);

        l.appIcon = RectF(338.0f, 14.0f, 20.0f, 20.0f);
        l.brand = RectF(334.0f, 10.0f, 110.0f, 28.0f);
        l.brandTextX = 364.0f;
        l.brandTextY = 14.0f;
        l.compactBrand = true;
        l.topIconSize = 14.0f;

        l.queue = RectF(516.0f, 11.0f, 26.0f, 26.0f);
        l.open = RectF(544.0f, 11.0f, 26.0f, 26.0f);
        l.settings = RectF(572.0f, 11.0f, 26.0f, 26.0f);
        l.miniMode = RectF(600.0f, 11.0f, 26.0f, 26.0f);
        l.topDivider = RectF(629.0f, 17.0f, 1.0f, 14.0f);
        l.minimize = RectF(634.0f, 11.0f, 26.0f, 26.0f);
        l.close = RectF(662.0f, 11.0f, 26.0f, 26.0f);

        l.title = RectF(338.0f, 54.0f, 344.0f, 28.0f);
        l.artist = RectF(338.0f, 84.0f, 344.0f, 19.0f);
        l.album = RectF(338.0f, 105.0f, 344.0f, 18.0f);
        l.statusPill = RectF(338.0f, 130.0f, 344.0f, 22.0f);
        l.hasStatusPill = true;

        l.progressTrack = RectF(338.0f, 204.0f, 344.0f, 4.0f);
        l.progressHit = RectF(338.0f, 198.0f, 344.0f, 16.0f);
        l.progressRadius = 2.0f;
        l.progressHasThumb = true;
        l.timeLeft = RectF(338.0f, 214.0f, 68.0f, 16.0f);
        l.timeRight = RectF(614.0f, 214.0f, 68.0f, 16.0f);

        l.hasChapters = true;
        l.chapterQuietY = 193.0f;
        l.chapterQuietH = 4.0f;
        l.chapterExpandedBottomY = 197.0f;
        l.chapterExpandedH = 10.0f;
        l.chapterStrip = RectF(338.0f, 180.0f, 344.0f, 18.0f);
        l.chapterHoverZone = RectF(321.0f, 180.0f, 378.0f, 50.0f);
        l.chapterPrev = RectF(321.0f, 180.0f, 15.0f, 18.0f);
        l.chapterNext = RectF(684.0f, 180.0f, 15.0f, 18.0f);
        l.chapterTooltipY = 160.0f;
        l.chapterTooltipH = 18.0f;
        l.progressDirtyRect = RectF(320.0f, 156.0f, 380.0f, 78.0f);

        l.hasTransportModes = true;
        l.hasVolume = true;
        l.repeat = RectF(338.0f, 258.0f, 28.0f, 28.0f);
        l.shuffle = RectF(368.0f, 258.0f, 28.0f, 28.0f);
        l.modeDotY = 289.0f;
        l.previous = RectF(448.0f, 255.0f, 34.0f, 34.0f);
        l.play = RectF(486.0f, 248.0f, 48.0f, 48.0f);
        l.next = RectF(538.0f, 255.0f, 34.0f, 34.0f);
        l.mute = RectF(586.0f, 259.0f, 26.0f, 26.0f);
        l.volumeTrack = RectF(614.0f, 270.0f, 68.0f, 4.0f);
        l.volumeHit = RectF(610.0f, 258.0f, 76.0f, 28.0f);
        l.volumeDirtyRect = RectF(602.0f, 254.0f, 94.0f, 36.0f);
    } else {
        l.backdropArea = l.mainArea;
        l.cover = RectF(32.0f, 58.0f, 112.0f, 112.0f);
        l.coverRadius = 12.0f;
        l.coverShadow = true;
        l.coverStroke = false;

        l.appIcon = RectF(28.0f, 15.0f, 24.0f, 24.0f);
        l.brand = RectF(24.0f, 11.0f, 130.0f, 32.0f);
        l.brandTextX = 60.0f;
        l.brandTextY = 16.0f;
        l.compactBrand = false;
        l.topIconSize = 16.0f;

        l.queue = RectF(312.0f, 12.0f, 30.0f, 30.0f);
        l.open = RectF(344.0f, 12.0f, 30.0f, 30.0f);
        l.settings = RectF(376.0f, 12.0f, 30.0f, 30.0f);
        l.miniMode = RectF(408.0f, 12.0f, 30.0f, 30.0f);
        l.topDivider = RectF(443.0f, 19.0f, 1.0f, 16.0f);
        l.minimize = RectF(448.0f, 12.0f, 30.0f, 30.0f);
        l.close = RectF(480.0f, 12.0f, 30.0f, 30.0f);

        l.title = RectF(162.0f, 56.0f, 326.0f, 28.0f);
        l.artist = RectF(162.0f, 86.0f, 326.0f, 19.0f);
        l.album = RectF(162.0f, 107.0f, 326.0f, 18.0f);
        l.statusPill = RectF(162.0f, 131.0f, 326.0f, 22.0f);
        l.hasStatusPill = true;

        l.progressTrack = RectF(32.0f, 204.0f, 456.0f, 4.0f);
        l.progressHit = RectF(32.0f, 198.0f, 456.0f, 16.0f);
        l.progressRadius = 2.0f;
        l.progressHasThumb = true;
        l.timeLeft = RectF(32.0f, 214.0f, 72.0f, 16.0f);
        l.timeRight = RectF(416.0f, 214.0f, 72.0f, 16.0f);

        l.hasChapters = true;
        l.chapterQuietY = 193.0f;
        l.chapterQuietH = 4.0f;
        l.chapterExpandedBottomY = 197.0f;
        l.chapterExpandedH = 10.0f;
        l.chapterStrip = RectF(32.0f, 180.0f, 456.0f, 18.0f);
        l.chapterHoverZone = RectF(12.0f, 180.0f, 496.0f, 50.0f);
        l.chapterPrev = RectF(12.0f, 180.0f, 18.0f, 18.0f);
        l.chapterNext = RectF(490.0f, 180.0f, 18.0f, 18.0f);
        l.chapterTooltipY = 160.0f;
        l.chapterTooltipH = 18.0f;
        l.progressDirtyRect = RectF(8.0f, 156.0f, 504.0f, 78.0f);

        l.hasTransportModes = true;
        l.hasVolume = true;
        l.repeat = RectF(32.0f, 256.0f, 32.0f, 32.0f);
        l.shuffle = RectF(68.0f, 256.0f, 32.0f, 32.0f);
        l.modeDotY = 290.0f;
        l.previous = RectF(186.0f, 252.0f, 40.0f, 40.0f);
        l.play = RectF(232.0f, 244.0f, 56.0f, 56.0f);
        l.next = RectF(294.0f, 252.0f, 40.0f, 40.0f);
        l.mute = RectF(374.0f, 257.0f, 30.0f, 30.0f);
        l.volumeTrack = RectF(408.0f, 270.0f, 80.0f, 4.0f);
        l.volumeHit = RectF(404.0f, 258.0f, 88.0f, 28.0f);
        l.volumeDirtyRect = RectF(396.0f, 254.0f, 106.0f, 36.0f);
    }

    if (l.sideQueue) {
        l.queuePanel = RectF(mainW, 0.0f, kSideQueueWidth, kBasePlayerHeight);
        l.queueDivider = RectF(mainW, 0.0f, 1.0f, kBasePlayerHeight);
        l.queueTitle = RectF(mainW + 16.0f, 15.0f, 58.0f, 22.0f);
        l.queueCount = RectF(mainW + 78.0f, 15.0f, 120.0f, 22.0f);
        l.queueAdd = RectF(mainW + kSideQueueWidth - 72.0f, 12.0f, 28.0f, 28.0f);
        l.queueMore = RectF(mainW + kSideQueueWidth - 42.0f, 12.0f, 28.0f, 28.0f);
        l.queueRowsArea = RectF(mainW + 12.0f, 52.0f, 268.0f, 256.0f);
        l.queueRowHeight = 32.0f;
        l.visibleQueueRows = 8;
        l.queueRightColMaxW = 96.0f;
        l.queueScrollbar = RectF(mainW + 286.0f, 52.0f, 3.0f, 256.0f);
        l.queueScrollHit = RectF(mainW + 281.0f, 52.0f, 14.0f, 256.0f);
    } else if (l.bottomQueue) {
        l.queuePanel = RectF(0.0f, kBasePlayerHeight, mainW,
                             kBottomQueueHeight - kBasePlayerHeight);
        l.queueDivider = RectF(0.0f, kBasePlayerHeight, mainW, 1.0f);
        l.queueTitle = RectF(16.0f, 335.0f, 58.0f, 22.0f);
        l.queueCount = RectF(78.0f, 335.0f, 120.0f, 22.0f);
        l.queueAdd = RectF(mainW - 72.0f, 332.0f, 28.0f, 28.0f);
        l.queueMore = RectF(mainW - 42.0f, 332.0f, 28.0f, 28.0f);
        l.queueRowsArea = RectF(12.0f, 372.0f, mainW - 32.0f, 160.0f);
        l.queueRowHeight = 32.0f;
        l.visibleQueueRows = 5;
        l.queueRightColMaxW = 140.0f;
        l.queueScrollbar = RectF(mainW - 14.0f, 372.0f, 3.0f, 160.0f);
        l.queueScrollHit = RectF(mainW - 19.0f, 372.0f, 14.0f, 160.0f);
    }
    return l;
}

struct SettingsLayout {
    RectF navTab[kSettingsTabCount]{};
    RectF close{};
    RectF resetHotkeys{};
    RectF defaultPlayer{};
    RectF associationSummary{};

    RectF groupBox[3]{};
    float groupLabelY[3]{};
    uint32_t groupCount = 0;

    RectF solidBackgroundToggle{};
    RectF coverBackdropToggle{};
    RectF themeTrough{};
    RectF cream{};
    RectF dark{};
    RectF systemTheme{};
    RectF coverStyleTrough{};
    RectF coverCard{};
    RectF coverFullBleed{};
    RectF queuePosTrough{};
    RectF queueSide{};
    RectF queueBottom{};
    RectF queueRightTrough{};
    RectF queueRightArtist{};
    RectF queueRightFormat{};
    RectF queueRightFolder{};
    RectF queueRightNone{};
    RectF appIcon[6]{};

    RectF seekTrough{};
    RectF seekMinus{};
    RectF seekValue{};
    RectF seekPlus{};
    RectF wheelTrough{};
    RectF wheelVolume{};
    RectF wheelSeek{};
    RectF numberKeySeekToggle{};
    RectF prefetchNextToggle{};
    RectF cueAsPlaylistToggle{};

    RectF languageTrough{};
    RectF chinese{};
    RectF english{};
    RectF startupTrough{};
    RectF startupCentered{};
    RectF startupRemembered{};
    RectF closeBehaviorTrough{};
    RectF closeToTrayOn{};
    RectF closeToTrayOff{};
    RectF singleInstanceToggle{};
    RectF edgeSnapToggle{};
    RectF autoCheckToggle{};
    RectF updateOnExitToggle{};

    float hotkeyHintY = 0.0f;
    RectF hotkeyPrimary[static_cast<size_t>(crystune::settings::HotkeyAction::Count)]{};
    RectF hotkeySecondary[static_cast<size_t>(crystune::settings::HotkeyAction::Count)]{};

    float contentHeight = 0.0f;
    float contentWidth = 0.0f;
};

const wchar_t* symbolFontName(const crystune::paint::Device& device) {
    static const IDWriteFactory* cachedFactory = nullptr;
    static const wchar_t* cached = nullptr;
    if (device.dwrite && (!cached || cachedFactory != device.dwrite.Get())) {
        cachedFactory = device.dwrite.Get();
        cached = device.fontFamilyExists(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons"
                                                                : L"Segoe MDL2 Assets";
    }
    return cached ? cached : L"Segoe MDL2 Assets";
}

const wchar_t* uiTextFontName(const crystune::paint::Device& device, bool chinese) {
    static const IDWriteFactory* cachedFactory[2] = {};
    static const wchar_t* cached[2] = {};
    const size_t slot = chinese ? 1u : 0u;
    if (device.dwrite && (!cached[slot] || cachedFactory[slot] != device.dwrite.Get())) {
        cachedFactory[slot] = device.dwrite.Get();
        const wchar_t* resolved = chinese ? L"Microsoft YaHei" : L"Segoe UI";
        if (chinese) {
            if (device.fontFamilyExists(L"Microsoft YaHei")) resolved = L"Microsoft YaHei";
            else if (device.fontFamilyExists(L"Microsoft YaHei UI")) resolved = L"Microsoft YaHei UI";
            else if (device.fontFamilyExists(L"Segoe UI")) resolved = L"Segoe UI";
        } else {
            if (device.fontFamilyExists(L"Segoe UI Variable Text")) resolved = L"Segoe UI Variable Text";
            else if (device.fontFamilyExists(L"Segoe UI")) resolved = L"Segoe UI";
        }
        cached[slot] = resolved;
    }
    return cached[slot] ? cached[slot] : (chinese ? L"Microsoft YaHei" : L"Segoe UI");
}

const wchar_t* uiDisplayFontName(const crystune::paint::Device& device, bool chinese) {
    static const IDWriteFactory* cachedFactory[2] = {};
    static const wchar_t* cached[2] = {};
    const size_t slot = chinese ? 1u : 0u;
    if (device.dwrite && (!cached[slot] || cachedFactory[slot] != device.dwrite.Get())) {
        cachedFactory[slot] = device.dwrite.Get();
        const wchar_t* resolved = chinese ? L"Microsoft YaHei" : L"Segoe UI";
        if (chinese) {
            if (device.fontFamilyExists(L"Microsoft YaHei")) resolved = L"Microsoft YaHei";
            else if (device.fontFamilyExists(L"Microsoft YaHei UI")) resolved = L"Microsoft YaHei UI";
            else if (device.fontFamilyExists(L"Segoe UI")) resolved = L"Segoe UI";
        } else {
            if (device.fontFamilyExists(L"Segoe UI Variable Display")) {
                resolved = L"Segoe UI Variable Display";
            } else if (device.fontFamilyExists(L"Segoe UI Variable Text")) {
                resolved = L"Segoe UI Variable Text";
            } else if (device.fontFamilyExists(L"Segoe UI")) {
                resolved = L"Segoe UI";
            }
        }
        cached[slot] = resolved;
    }
    return cached[slot] ? cached[slot] : (chinese ? L"Microsoft YaHei" : L"Segoe UI");
}

struct ChapterSegment {
    uint64_t startMs = 0;
    uint64_t endMs = 0;
    std::wstring title;
    bool named = false;
};

struct PlaylistItem {
    std::wstring path;
    std::wstring title;
    std::wstring artist;
    uint64_t startMs = 0;
    uint64_t endMs = 0;
    bool cue = false;
    std::vector<ChapterSegment> externalChapters;
};

struct CoverTarget {
    std::wstring path;
    WasapiPlayer::Artwork embedded;
    uint32_t maxDisplayPx = 0;
    bool operator==(const CoverTarget&) const = default;
};

struct CoverLoadResult {
    crystune::paint::DecodedCoverBuffers buffers;
    bool rightAlign = false;
};

struct PrefetchTarget {
    size_t fromIndex = SIZE_MAX;
    std::wstring fromPath;
    uint64_t fromStartMs = 0;
    size_t index = SIZE_MAX;
    std::wstring path;
    uint64_t startMs = 0;
    uint64_t endMs = 0;
    bool operator==(const PrefetchTarget&) const = default;
};

struct PrefetchResult {
    std::wstring path;
    uint64_t startMs = 0;
    size_t index = SIZE_MAX;
    uint64_t handoff = 0;
    WasapiPlayer::WarmOpen warm;
};

enum class PlaylistSource { Import, SavedQueue, StartupAppend };

struct PlaylistLoad {
    std::vector<std::wstring> files;
    UiLanguage language;
    bool cueAsPlaylist;
    bool replace;
    bool autoplay;
    PlaylistSource source = PlaylistSource::Import;
};

struct PlaylistLoadResult {
    std::vector<PlaylistItem> items;
    bool replace = true;
    bool autoplay = true;
    PlaylistSource source = PlaylistSource::Import;
    uint64_t revision = 0;
    bool restoreFailed = false;
};

enum class RecentPlaylistAction { Menu, OpenLatest };

struct RecentPlaylistResult {
    std::vector<std::wstring> paths;
    RecentPlaylistAction action = RecentPlaylistAction::Menu;
    POINT point{};
    bool replace = true;
};

using PrefetchCache = crystune::ui::AsyncResult<PrefetchTarget, PrefetchResult>;
using CoverMailbox = crystune::ui::AsyncResult<CoverTarget, CoverLoadResult>;
using PlaylistMailbox = crystune::ui::AsyncResult<uint64_t, PlaylistLoadResult>;
using RecentPlaylistMailbox = crystune::ui::AsyncResult<uint64_t, RecentPlaylistResult>;
using crystune::defaults::AssociationState;
using crystune::defaults::AssociationStatus;

struct WorkerComApartment {
    HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~WorkerComApartment() {
        if (SUCCEEDED(status)) CoUninitialize();
    }
};

struct UiPalette {
    Color canvasTop;
    Color canvasBottom;
    Color shellTop;
    Color shellBottom;
    Color panelTop;
    Color panelBottom;
    Color panelBorder;
    Color control;
    Color controlHover;
    Color selected;
    Color selectedSoft;
    Color textPrimary;
    Color textSecondary;
    Color textOnAccent;
    Color accent;
    Color accentStrong;
    Color accentSecondary;
    Color track;
    Color error;
    Color shadow;
    Color ambientGlow1;
    Color ambientGlow2;
    Color trough;
    Color segmentActive;
    Color segmentBorder;
    Color coverFallbackTop;
    Color coverFallbackBottom;
    bool dark = false;
    float darkT = 0.0f;
};

Color scaleColorRgb(const Color& c, float factor, BYTE alpha) {
    auto ch = [factor](BYTE v) {
        return static_cast<BYTE>(std::clamp<int>(static_cast<int>(std::lround(v * factor)), 0, 255));
    };
    return Color(alpha, ch(c.GetR()), ch(c.GetG()), ch(c.GetB()));
}

Color withAlpha(const Color& c, BYTE alpha) {
    return Color(alpha, c.GetR(), c.GetG(), c.GetB());
}

Color scaleAlpha(const Color& c, float alphaScale) {
    const BYTE a = static_cast<BYTE>(std::clamp<int>(
        static_cast<int>(std::lround(c.GetA() * std::clamp(alphaScale, 0.0f, 1.0f))), 0, 255));
    return Color(a, c.GetR(), c.GetG(), c.GetB());
}

Color lerpColor(const Color& a, const Color& b, float t) {
    const float u = std::clamp(t, 0.0f, 1.0f);
    auto ch = [u](BYTE ca, BYTE cb) {
        return static_cast<BYTE>(
            std::clamp<int>(static_cast<int>(std::lround(ca + (cb - ca) * u)), 0, 255));
    };
    return Color(ch(a.GetA(), b.GetA()), ch(a.GetR(), b.GetR()), ch(a.GetG(), b.GetG()),
                 ch(a.GetB(), b.GetB()));
}

bool colorsEqual(const Color& a, const Color& b) {
    return a.GetA() == b.GetA() && a.GetR() == b.GetR() && a.GetG() == b.GetG() &&
           a.GetB() == b.GetB();
}

UiPalette lerpPalette(const UiPalette& a, const UiPalette& b, float t) {
    const float u = std::clamp(t, 0.0f, 1.0f);
    if (u <= 0.0f) return a;
    if (u >= 1.0f) return b;
    UiPalette p{};
    p.canvasTop = lerpColor(a.canvasTop, b.canvasTop, u);
    p.canvasBottom = lerpColor(a.canvasBottom, b.canvasBottom, u);
    p.shellTop = lerpColor(a.shellTop, b.shellTop, u);
    p.shellBottom = lerpColor(a.shellBottom, b.shellBottom, u);
    p.panelTop = lerpColor(a.panelTop, b.panelTop, u);
    p.panelBottom = lerpColor(a.panelBottom, b.panelBottom, u);
    p.panelBorder = lerpColor(a.panelBorder, b.panelBorder, u);
    p.control = lerpColor(a.control, b.control, u);
    p.controlHover = lerpColor(a.controlHover, b.controlHover, u);
    p.selected = lerpColor(a.selected, b.selected, u);
    p.selectedSoft = lerpColor(a.selectedSoft, b.selectedSoft, u);
    p.textPrimary = lerpColor(a.textPrimary, b.textPrimary, u);
    p.textSecondary = lerpColor(a.textSecondary, b.textSecondary, u);
    p.textOnAccent = lerpColor(a.textOnAccent, b.textOnAccent, u);
    p.accent = lerpColor(a.accent, b.accent, u);
    p.accentStrong = lerpColor(a.accentStrong, b.accentStrong, u);
    p.accentSecondary = lerpColor(a.accentSecondary, b.accentSecondary, u);
    p.track = lerpColor(a.track, b.track, u);
    p.error = lerpColor(a.error, b.error, u);
    p.shadow = lerpColor(a.shadow, b.shadow, u);
    p.ambientGlow1 = lerpColor(a.ambientGlow1, b.ambientGlow1, u);
    p.ambientGlow2 = lerpColor(a.ambientGlow2, b.ambientGlow2, u);
    p.trough = lerpColor(a.trough, b.trough, u);
    p.segmentActive = lerpColor(a.segmentActive, b.segmentActive, u);
    p.segmentBorder = lerpColor(a.segmentBorder, b.segmentBorder, u);
    p.coverFallbackTop = lerpColor(a.coverFallbackTop, b.coverFallbackTop, u);
    p.coverFallbackBottom = lerpColor(a.coverFallbackBottom, b.coverFallbackBottom, u);
    p.darkT = a.darkT + (b.darkT - a.darkT) * u;
    p.dark = p.darkT >= 0.5f;
    return p;
}

bool palettesEqual(const UiPalette& a, const UiPalette& b) {
    return a.dark == b.dark && colorsEqual(a.canvasTop, b.canvasTop) &&
           colorsEqual(a.canvasBottom, b.canvasBottom) && colorsEqual(a.shellTop, b.shellTop) &&
           colorsEqual(a.shellBottom, b.shellBottom) && colorsEqual(a.panelTop, b.panelTop) &&
           colorsEqual(a.panelBottom, b.panelBottom) && colorsEqual(a.panelBorder, b.panelBorder) &&
           colorsEqual(a.control, b.control) && colorsEqual(a.controlHover, b.controlHover) &&
           colorsEqual(a.selected, b.selected) && colorsEqual(a.selectedSoft, b.selectedSoft) &&
           colorsEqual(a.textPrimary, b.textPrimary) &&
           colorsEqual(a.textSecondary, b.textSecondary) &&
           colorsEqual(a.textOnAccent, b.textOnAccent) && colorsEqual(a.accent, b.accent) &&
           colorsEqual(a.accentStrong, b.accentStrong) &&
           colorsEqual(a.accentSecondary, b.accentSecondary) && colorsEqual(a.track, b.track) &&
           colorsEqual(a.error, b.error) && colorsEqual(a.shadow, b.shadow) &&
           colorsEqual(a.ambientGlow1, b.ambientGlow1) &&
           colorsEqual(a.ambientGlow2, b.ambientGlow2) && colorsEqual(a.trough, b.trough) &&
           colorsEqual(a.segmentActive, b.segmentActive) &&
           colorsEqual(a.segmentBorder, b.segmentBorder) &&
           colorsEqual(a.coverFallbackTop, b.coverFallbackTop) &&
           colorsEqual(a.coverFallbackBottom, b.coverFallbackBottom);
}

crystune::paint::CrystalPalette lerpCrystalPalette(const crystune::paint::CrystalPalette& a,
                                                    const crystune::paint::CrystalPalette& b,
                                                    float t) {
    const float u = std::clamp(t, 0.0f, 1.0f);
    if (u <= 0.0f) return a;
    if (u >= 1.0f) return b;
    return {
        lerpColor(a.base, b.base, u),       lerpColor(a.fTopLeft, b.fTopLeft, u),
        lerpColor(a.fTopRight, b.fTopRight, u), lerpColor(a.fMidLeft, b.fMidLeft, u),
        lerpColor(a.fMidRight, b.fMidRight, u), lerpColor(a.fBotLeft, b.fBotLeft, u),
        lerpColor(a.fBotRight, b.fBotRight, u), lerpColor(a.rim, b.rim, u),
        lerpColor(a.shadow, b.shadow, u),
    };
}

bool crystalPalettesEqual(const crystune::paint::CrystalPalette& a,
                          const crystune::paint::CrystalPalette& b) {
    return colorsEqual(a.base, b.base) && colorsEqual(a.fTopLeft, b.fTopLeft) &&
           colorsEqual(a.fTopRight, b.fTopRight) && colorsEqual(a.fMidLeft, b.fMidLeft) &&
           colorsEqual(a.fMidRight, b.fMidRight) && colorsEqual(a.fBotLeft, b.fBotLeft) &&
           colorsEqual(a.fBotRight, b.fBotRight) && colorsEqual(a.rim, b.rim) &&
           colorsEqual(a.shadow, b.shadow);
}

UiPalette paletteForResolved(bool isDark, uint32_t variant = kDefaultAppIconVariant) {
    const uint32_t v = variant < kAppIconVariantCount ? variant : kDefaultAppIconVariant;
    UiPalette p = [&]() -> UiPalette {
        switch (v) {
        case 0:  // A 青蓝 / Blue-Teal
            if (isDark) {
                return {
                    Color(255, 20, 29, 38), Color(255, 14, 20, 28),
                    Color(255, 23, 33, 44), Color(255, 16, 23, 32),
                    Color(255, 29, 41, 54), Color(255, 22, 32, 43),
                    Color(48, 216, 240, 255), Color(24, 232, 246, 255),
                    Color(42, 232, 246, 255), Color(242, 238, 250, 255),
                    Color(46, 98, 200, 224), Color(255, 238, 247, 255),
                    Color(184, 214, 234, 248), Color(255, 16, 24, 34),
                    Color(255, 234, 248, 255), Color(255, 162, 224, 236),
                    Color(255, 78, 206, 198), Color(48, 220, 242, 255),
                    Color(255, 242, 112, 122), Color(140, 6, 12, 18),
                    Color(255, 43, 123, 245), Color(255, 36, 199, 182),
                    Color(92, 10, 16, 24), Color(255, 48, 66, 84),
                    Color(76, 196, 234, 255), Color(255, 72, 152, 232),
                    Color(255, 28, 124, 132), true,
                };
            }
            return {
                Color(255, 241, 247, 251), Color(255, 225, 237, 244),
                Color(255, 242, 248, 252), Color(255, 228, 239, 246),
                Color(255, 250, 253, 255), Color(255, 237, 245, 250),
                Color(255, 194, 214, 226), Color(255, 227, 239, 246),
                Color(255, 244, 250, 254), Color(255, 38, 118, 196),
                Color(255, 209, 232, 246), Color(255, 27, 41, 54),
                Color(255, 82, 103, 120), Color(255, 248, 252, 255),
                Color(255, 38, 118, 196), Color(255, 26, 91, 158),
                Color(255, 36, 166, 158), Color(255, 192, 213, 225),
                Color(255, 190, 60, 68), Color(72, 28, 52, 74),
                Color(255, 43, 123, 245), Color(255, 36, 199, 182),
                Color(190, 206, 224, 236), Color(255, 252, 254, 255),
                Color(170, 178, 204, 220), Color(255, 43, 123, 245),
                Color(255, 36, 199, 182), false,
            };
        case 1:  // 紫韵 / Violet（纯冷靛紫，与莓粉完全区分）
            if (isDark) {
                return {
                    Color(255, 25, 22, 40), Color(255, 17, 15, 29),
                    Color(255, 28, 25, 46), Color(255, 19, 17, 33),
                    Color(255, 35, 31, 56), Color(255, 27, 24, 44),
                    Color(48, 228, 224, 255), Color(24, 236, 234, 255),
                    Color(42, 236, 234, 255), Color(242, 242, 240, 255),
                    Color(50, 128, 114, 242), Color(255, 242, 241, 255),
                    Color(186, 212, 212, 248), Color(255, 20, 18, 34),
                    Color(255, 242, 238, 255), Color(255, 196, 184, 252),
                    Color(255, 158, 134, 252), Color(48, 228, 224, 255),
                    Color(255, 240, 112, 134), Color(140, 8, 6, 18),
                    Color(255, 102, 82, 238), Color(255, 82, 96, 196),
                    Color(92, 12, 10, 24), Color(255, 54, 48, 88),
                    Color(78, 208, 200, 255), Color(255, 130, 114, 242),
                    Color(255, 68, 54, 158), true,
                };
            }
            return {
                Color(255, 245, 243, 252), Color(255, 232, 228, 247),
                Color(255, 246, 244, 253), Color(255, 234, 230, 248),
                Color(255, 252, 251, 255), Color(255, 241, 238, 252),
                Color(255, 206, 198, 232), Color(255, 234, 230, 249),
                Color(255, 248, 246, 255), Color(255, 98, 74, 212),
                Color(255, 222, 215, 248), Color(255, 36, 33, 56),
                Color(255, 92, 88, 122), Color(255, 252, 251, 255),
                Color(255, 98, 74, 212), Color(255, 74, 52, 180),
                Color(255, 132, 108, 224), Color(255, 202, 196, 228),
                Color(255, 190, 56, 84), Color(74, 34, 30, 76),
                Color(255, 102, 82, 238), Color(255, 128, 106, 224),
                Color(190, 214, 208, 240), Color(255, 253, 252, 255),
                Color(170, 190, 184, 224), Color(255, 106, 86, 236),
                Color(255, 76, 66, 184), false,
            };
        case 3:  // D 深空 / Midnight
            if (isDark) {
                return {
                    Color(255, 17, 21, 33), Color(255, 11, 14, 24),
                    Color(255, 20, 25, 39), Color(255, 13, 17, 28),
                    Color(255, 26, 32, 49), Color(255, 20, 25, 39),
                    Color(48, 206, 220, 250), Color(24, 224, 234, 255),
                    Color(42, 224, 234, 255), Color(242, 236, 243, 255),
                    Color(48, 118, 148, 214), Color(255, 238, 243, 252),
                    Color(184, 204, 216, 240), Color(255, 14, 18, 30),
                    Color(255, 236, 242, 255), Color(255, 186, 204, 242),
                    Color(255, 122, 158, 232), Color(48, 210, 224, 255),
                    Color(255, 240, 112, 122), Color(150, 4, 6, 14),
                    Color(255, 64, 88, 152), Color(255, 42, 62, 108),
                    Color(92, 8, 11, 20), Color(255, 46, 56, 82),
                    Color(78, 186, 204, 245), Color(255, 78, 96, 146),
                    Color(255, 24, 32, 58), true,
                };
            }
            return {
                Color(255, 243, 245, 249), Color(255, 228, 232, 240),
                Color(255, 244, 246, 250), Color(255, 230, 234, 242),
                Color(255, 251, 252, 255), Color(255, 240, 243, 248),
                Color(255, 200, 207, 220), Color(255, 231, 235, 243),
                Color(255, 246, 248, 252), Color(255, 58, 76, 122),
                Color(255, 214, 221, 236), Color(255, 28, 34, 48),
                Color(255, 90, 99, 118), Color(255, 248, 250, 255),
                Color(255, 58, 76, 122), Color(255, 38, 52, 92),
                Color(255, 102, 122, 168), Color(255, 198, 205, 219),
                Color(255, 186, 58, 66), Color(74, 24, 32, 52),
                Color(255, 72, 92, 146), Color(255, 116, 134, 176),
                Color(190, 212, 218, 230), Color(255, 253, 254, 255),
                Color(170, 186, 195, 214), Color(255, 68, 82, 122),
                Color(255, 32, 42, 70), false,
            };
        case 4:  // E 翡翠 / Emerald
            if (isDark) {
                return {
                    Color(255, 18, 30, 27), Color(255, 12, 21, 19),
                    Color(255, 21, 35, 31), Color(255, 14, 24, 21),
                    Color(255, 27, 44, 39), Color(255, 20, 34, 30),
                    Color(48, 212, 248, 234), Color(24, 228, 252, 242),
                    Color(42, 228, 252, 242), Color(242, 236, 254, 246),
                    Color(46, 68, 198, 158), Color(255, 236, 250, 244),
                    Color(184, 204, 234, 222), Color(255, 14, 25, 22),
                    Color(255, 234, 252, 245), Color(255, 166, 232, 208),
                    Color(255, 62, 204, 162), Color(48, 214, 248, 234),
                    Color(255, 242, 112, 118), Color(140, 5, 14, 11),
                    Color(255, 16, 172, 132), Color(255, 28, 108, 92),
                    Color(92, 9, 17, 14), Color(255, 43, 68, 60),
                    Color(76, 186, 238, 218), Color(255, 52, 184, 146),
                    Color(255, 16, 96, 74), true,
                };
            }
            return {
                Color(255, 241, 248, 245), Color(255, 224, 238, 232),
                Color(255, 242, 249, 246), Color(255, 227, 240, 234),
                Color(255, 250, 254, 252), Color(255, 237, 246, 242),
                Color(255, 194, 219, 209), Color(255, 227, 241, 235),
                Color(255, 244, 251, 248), Color(255, 18, 134, 102),
                Color(255, 206, 236, 224), Color(255, 24, 44, 38),
                Color(255, 78, 108, 98), Color(255, 248, 254, 251),
                Color(255, 18, 134, 102), Color(255, 10, 102, 76),
                Color(255, 68, 174, 138), Color(255, 191, 216, 206),
                Color(255, 186, 58, 62), Color(72, 20, 54, 42),
                Color(255, 16, 172, 132), Color(255, 48, 164, 126),
                Color(190, 206, 228, 219), Color(255, 252, 255, 253),
                Color(170, 176, 209, 196), Color(255, 16, 172, 132),
                Color(255, 4, 120, 87), false,
            };
        case 5:  // 莓粉 / Rose（暖调樱粉玫瑰红，与紫韵明确区分）
            if (isDark) {
                return {
                    Color(255, 36, 23, 28), Color(255, 25, 15, 19),
                    Color(255, 40, 26, 32), Color(255, 27, 17, 21),
                    Color(255, 49, 32, 39), Color(255, 38, 25, 31),
                    Color(48, 255, 224, 234), Color(24, 255, 236, 244),
                    Color(42, 255, 236, 244), Color(242, 255, 241, 246),
                    Color(50, 242, 126, 164), Color(255, 255, 241, 246),
                    Color(186, 244, 212, 222), Color(255, 34, 20, 25),
                    Color(255, 255, 241, 246), Color(255, 252, 198, 216),
                    Color(255, 248, 130, 168), Color(48, 255, 224, 234),
                    Color(255, 248, 110, 122), Color(140, 16, 5, 9),
                    Color(255, 234, 86, 134), Color(255, 182, 76, 104),
                    Color(92, 19, 10, 13), Color(255, 80, 52, 64),
                    Color(78, 250, 202, 218), Color(255, 242, 116, 158),
                    Color(255, 142, 46, 82), true,
                };
            }
            return {
                Color(255, 253, 243, 246), Color(255, 245, 227, 234),
                Color(255, 253, 244, 247), Color(255, 245, 229, 235),
                Color(255, 255, 250, 252), Color(255, 250, 238, 243),
                Color(255, 232, 202, 213), Color(255, 248, 231, 237),
                Color(255, 255, 246, 250), Color(255, 214, 72, 120),
                Color(255, 248, 214, 226), Color(255, 56, 33, 41),
                Color(255, 124, 92, 104), Color(255, 255, 250, 252),
                Color(255, 214, 72, 120), Color(255, 176, 48, 92),
                Color(255, 242, 128, 162), Color(255, 228, 198, 208),
                Color(255, 196, 50, 68), Color(74, 72, 32, 48),
                Color(255, 244, 102, 146), Color(255, 248, 152, 174),
                Color(190, 238, 212, 220), Color(255, 255, 251, 252),
                Color(170, 222, 186, 198), Color(255, 242, 102, 148),
                Color(255, 186, 52, 96), false,
            };
        case 2:  // C 落日橙 / Sunset（奶油浅色 / 暖夜深色）
        default:
            if (isDark) {
                return {
                    Color(255, 31, 26, 28), Color(255, 22, 18, 20),
                    Color(255, 36, 29, 31), Color(255, 25, 20, 22),
                    Color(255, 42, 34, 36), Color(255, 34, 27, 29),
                    Color(46, 255, 247, 240), Color(24, 255, 255, 255),
                    Color(42, 255, 255, 255), Color(242, 255, 250, 245),
                    Color(46, 244, 217, 196), Color(255, 255, 247, 240),
                    Color(184, 255, 247, 240), Color(255, 31, 26, 28),
                    Color(255, 255, 247, 240), Color(255, 244, 217, 196),
                    Color(255, 227, 146, 124), Color(48, 255, 255, 255),
                    Color(255, 240, 113, 120), Color(135, 10, 6, 8),
                    Color(255, 181, 99, 73), Color(255, 46, 74, 92),
                    Color(88, 16, 12, 14), Color(255, 72, 60, 64),
                    Color(76, 255, 242, 232), Color(255, 214, 152, 124),
                    Color(255, 110, 58, 46), true,
                };
            }
            return {
                Color(255, 250, 246, 238), Color(255, 238, 228, 215),
                Color(255, 251, 247, 239), Color(255, 241, 232, 219),
                Color(255, 255, 252, 246), Color(255, 247, 239, 228),
                Color(255, 222, 209, 191), Color(255, 244, 235, 222),
                Color(255, 255, 250, 242), Color(255, 181, 99, 73),
                Color(255, 239, 215, 202), Color(255, 48, 42, 36),
                Color(255, 112, 101, 90), Color(255, 255, 252, 246),
                Color(255, 181, 99, 73), Color(255, 145, 73, 54),
                Color(255, 207, 151, 101), Color(255, 214, 200, 182),
                Color(255, 177, 55, 58), Color(80, 64, 45, 34),
                Color(255, 181, 99, 73), Color(255, 207, 151, 101),
                Color(190, 228, 217, 202), Color(255, 255, 253, 249),
                Color(165, 212, 198, 180), Color(255, 181, 99, 73),
                Color(255, 207, 151, 101), false,
            };
        }
    }();
    p.darkT = p.dark ? 1.0f : 0.0f;
    return p;
}

UiPalette paletteFor(ThemeMode theme, uint32_t variant = kDefaultAppIconVariant) {
    return paletteForResolved(resolveThemeIsDark(theme, systemUsesDarkTheme()), variant);
}

struct SettingsToggleAnim {
    AnimChannel onT;
    AnimChannel hoverT;
};

struct SettingsSegmentGroupAnim {
    AnimChannel pillX;
    AnimChannel pillW;
    AnimChannel segSelected[4];
    AnimChannel segHover[4];
    bool initialized = false;
};

struct SettingsAnimState {
    AnimChannel tabActive[kSettingsTabCount];
    AnimChannel tabHover[kSettingsTabCount];
    AnimChannel closeHover;
    AnimChannel resetHover;
    AnimChannel defaultPlayerHover;
    AnimChannel associationHover;
    AnimChannel seekMinusHover;
    AnimChannel seekPlusHover;
    AnimChannel swatchSelected[kAppIconVariantCount];
    AnimChannel swatchHover[kAppIconVariantCount];
    AnimChannel themeDisabled;
    SettingsToggleAnim solidBackground;
    SettingsToggleAnim coverBackdrop;
    SettingsToggleAnim numberKeySeek;
    SettingsToggleAnim prefetchNext;
    SettingsToggleAnim cueAsPlaylist;
    SettingsToggleAnim singleInstance;
    SettingsToggleAnim edgeSnap;
    SettingsToggleAnim autoCheck;
    SettingsToggleAnim updateOnExit;
    SettingsSegmentGroupAnim theme;
    SettingsSegmentGroupAnim coverStyle;
    SettingsSegmentGroupAnim queuePos;
    SettingsSegmentGroupAnim queueRight;
    SettingsSegmentGroupAnim wheelMode;
    SettingsSegmentGroupAnim language;
    SettingsSegmentGroupAnim startup;
    SettingsSegmentGroupAnim closeBehavior;
    AnimChannel hotkeyHover[static_cast<size_t>(crystune::settings::HotkeyAction::Count)][2];
    AnimChannel hotkeyCapture[static_cast<size_t>(crystune::settings::HotkeyAction::Count)][2];
    uint64_t lastTick = 0;
    bool timerActive = false;
};

struct SnapMonitorRect {
    RECT work{};
    int snapPx = kEdgeSnapLogicalPx;
};

struct WindowDragSnapState {
    bool active = false;
    bool usingCursorAnchor = false;
    POINT grabOffset{};
    RECT rawRect{};
    RECT lastReturned{};
    bool hasLastReturned = false;
    std::vector<SnapMonitorRect> monitors;
};

struct App {
    HWND hwnd = nullptr;
    HWND settingsHwnd = nullptr;
    HWND aboutHwnd = nullptr;
    HWND tooltipHwnd = nullptr;
    std::wstring lastTooltipText;
    WasapiPlayer player;
    std::vector<PlaylistItem> playlist;
    PlaybackOrder order;
    Hit hover = Hit::None;
    SettingsHit settingsHover{};
    int hoverQueueIndex = -1;
    QueueRowAction hoverQueueAction = QueueRowAction::None;
    int hoverChapterIndex = -1;
    bool hoverInChapterZone = false;
    int selectedQueueIndex = -1;
    RepeatMode repeat = RepeatMode::Off;
    bool queueVisible = false;
    size_t queueScroll = 0;
    int dragQueueIndex = -1;
    int pressQueueIndex = -1;
    float pressQueueX = 0.0f;
    float pressQueueY = 0.0f;
    bool playlistDirty = false;
    std::filesystem::path savedQueuePath;
    uint64_t playlistRevision = 0;
    uint64_t savingRevision = 0;
    uint64_t nextPlaylistSaveTick = 0;
    std::future<bool> playlistSave;
    bool playlistSaveFailed = false;
    std::future<bool> playlistExport;
    std::future<bool> defaultPlayerRequest;
    bool showDefaultPlayerSettings = false;
    std::future<AssociationStatus> associationQuery;
    std::optional<AssociationStatus> associations;
    bool refreshAssociationsAgain = false;
    bool showAssociationDetails = false;
    bool settingsDirty = false;
    uint64_t lastQueueAutoScrollTick = 0;
    bool startupCentered = true;
    UiLanguage language = UiLanguage::Chinese;
    ThemeMode theme = ThemeMode::System;
    bool systemDarkTheme = false;
    bool solidBackground = false;
    bool coverBackdrop = false;
    CoverPresentation coverStyle = CoverPresentation::Card;
    QueuePosition queuePosition = QueuePosition::Bottom;
    QueueRightInfo queueRightInfo = QueueRightInfo::Artist;
    bool miniMode = false;
    bool miniPinned = false;
    bool showRemainingTime = true;
    uint32_t appIconVariant = kDefaultAppIconVariant;
    HICON appIconBig = nullptr;
    HICON appIconSmall = nullptr;
    HICON appIconTray = nullptr;
    float seekStepSeconds = 5.0f;
    crystune::settings::WheelMode wheelMode = crystune::settings::WheelMode::Volume;
    bool closeToTray = true;
    bool singleInstance = true;
    bool edgeSnap = true;
    crystune::update::Updater updater;
    bool confirmedExit = false;
    bool updateHover = false;
    AboutFocus aboutFocus = AboutFocus::None;
    bool numberKeySeek = true;
    bool prefetchNextTrack = true;
    bool cueAsPlaylist = false;
    bool playlistReplaceMode = true;
    bool muted = false;
    float volumeBeforeMute = 1.0f;
    size_t rememberedPlaylistIndex = 0;
    uint64_t chapterUiRevision = UINT64_MAX;
    size_t chapterUiPlaylistIndex = SIZE_MAX;
    UiLanguage chapterUiLanguage = UiLanguage::Chinese;
    std::vector<ChapterSegment> chapterUiCache;
    bool forceQuit = false;
    bool shuttingDown = false;
    bool firstFramePresented = false;
    bool trayIconAdded = false;
    HANDLE singleInstanceMutex = nullptr;
    crystune::settings::HotkeySlots hotkeys[static_cast<size_t>(
        crystune::settings::HotkeyAction::Count)]{};
    SettingsTab settingsTab = SettingsTab::Appearance;
    float settingsScroll = 0.0f;
    float aboutScroll = 0.0f;
    float aboutContentHeight = 0.0f;
    int capturingHotkeyAction = -1;
    int capturingHotkeySlot = -1;
    int rememberedX = CW_USEDEFAULT;
    int rememberedY = CW_USEDEFAULT;
    WindowDragSnapState mainDragSnap;
    WindowDragSnapState settingsDragSnap;
    DragTarget drag = DragTarget::None;
    uint64_t dragProgressMs = UINT64_MAX;
    uint64_t nextDeviceRetryTick = 0;
    bool handledEnd = false;
    bool handledOpenError = false;
    size_t failedTracks = 0;
    bool cueDisplayDirty = false;
    std::wstring openPlaybackPath;
    bool playlistLoading = false;
    bool restoringQueue = false;
    bool queueRestoreFailed = false;
    std::deque<PlaylistLoad> pendingAppends;
    bool recentPlaylistsLoading = false;
    uint64_t playlistLoadGeneration = 0;
    uint64_t recentPlaylistGeneration = 0;
    std::shared_ptr<PlaylistMailbox> playlistLoads = std::make_shared<PlaylistMailbox>();
    std::shared_ptr<RecentPlaylistMailbox> recentPlaylistLoads =
        std::make_shared<RecentPlaylistMailbox>();
    crystune::ui::SerialTaskQueue recentPlaylistIo;
    uint64_t playFlushGeneration = 0;
    bool playFlushPosted = false;
    float dpiScale = 1.0f;
    float settingsDpiScale = 1.0f;
    WasapiPlayer::State lastState = WasapiPlayer::State::Stopped;
    uint64_t lastPosition = UINT64_MAX;
    uint64_t lastProgressChromeTick = 0;
    uint64_t lastProgressPaintTick = 0;
    uint64_t lastMetadataRevision = UINT64_MAX;
    WasapiPlayer::Metadata metadata;
    ComPtr<ITaskbarList3> taskbar;
    bool taskbarReady = false;
    winrt::Windows::Media::SystemMediaTransportControls smtc{nullptr};
    winrt::event_token smtcButtonToken{};
    bool smtcReady = false;
    crystune::paint::Device device;
    crystune::paint::TextFormats paintResources;
    crystune::paint::SettingsTextFormats settingsPaintResources;
    ComPtr<ID2D1Bitmap> coverBitmap;
    ComPtr<ID2D1Bitmap> coverBackdropBitmap;
    bool coverBackdropLight = false;
    float coverBackdropScrimExtra = 0.0f;
    float coverDecodedScale = 0.0f;
    bool coverStale = false;
    bool folderCoverReady = false;
    CoverLoadResult folderCover;
    std::optional<CoverTarget> coverTarget;
    std::shared_ptr<CoverMailbox> coverLoads = std::make_shared<CoverMailbox>();
    std::shared_ptr<CoverMailbox> nextCover = std::make_shared<CoverMailbox>();
    crystune::paint::BitmapCropAlign coverCropAlign =
        crystune::paint::BitmapCropAlign::Center;
    std::shared_ptr<PrefetchCache> prefetch = std::make_shared<PrefetchCache>();
    std::unique_ptr<PrefetchResult> prepared;
    crystune::paint::Repaint pendingRepaint =
        crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
        crystune::paint::Repaint::Progress;

    AnimChannel animProgressGlow;
    AnimChannel animVolumeGlow;
    AnimChannel animChapterExpand;
    AnimChannel animChapterPrevHover;
    AnimChannel animChapterNextHover;
    AnimChannel animTimeHover;
    AnimChannel animHitHover[kHitCount];
    AnimChannel animQueueActive;
    AnimChannel animPinActive;
    AnimChannel animShuffleActive;
    AnimChannel animRepeatActive;
    AnimChannel animMuteActive;
    AnimChannel animQueueRowHover[kMaxAnimQueueRows];
    AnimChannel animQueueRowMoreHover[kMaxAnimQueueRows];
    AnimChannel animQueueRowRemoveHover[kMaxAnimQueueRows];
    AnimChannel animCoverBackdrop;
    AnimChannel animPalette;
    UiPalette paletteFrom{};
    UiPalette paletteTo{};
    crystune::paint::CrystalPalette crystalFrom{};
    crystune::paint::CrystalPalette crystalTo{};
    bool paletteAnimInitialized = false;
    uint64_t lastAnimTick = 0;
    bool animTimerActive = false;
    SettingsAnimState settingsAnim;

    void closeBackgroundLoads() {
        shuttingDown = true;
        crystune::ui::discardInBackground(std::move(prepared));
        crystune::ui::discardInBackground(prefetch->close());
        nextCover->close();
        coverLoads->close();
        playlistLoads->close();
        pendingAppends.clear();
        recentPlaylistLoads->close();
        recentPlaylistIo.close();
    }

    ~App() { closeBackgroundLoads(); }
};

UiLayout currentLayout(const App& app) {
    return computeUiLayout(app.miniMode, app.queueVisible, app.queuePosition, app.coverStyle);
}

void invalidateUi(App& app, crystune::paint::Repaint layers, bool immediate = false);
void requestMediaChromeSync(App& app);
void ensureCurrentVisible(App& app);
void syncHandoff(App& app);

bool ensureUiFonts(App& app, crystune::paint::TextFormats& formats, float scale) {
    const bool chinese = app.language == UiLanguage::Chinese;
    if (formats.ready && formats.dpiScale == scale && formats.chineseUi == chinese) {
        return true;
    }
    return formats.ensure(app.device.dwrite.Get(), scale, symbolFontName(app.device), chinese,
                          uiTextFontName(app.device, chinese),
                          uiDisplayFontName(app.device, chinese));
}

bool ensureSettingsFonts(App& app, crystune::paint::SettingsTextFormats& formats, float scale) {
    const bool chinese = app.language == UiLanguage::Chinese;
    if (formats.ready && formats.dpiScale == scale && formats.chineseUi == chinese) {
        return true;
    }
    return formats.ensure(app.device.dwrite.Get(), scale, symbolFontName(app.device), chinese,
                          uiTextFontName(app.device, chinese),
                          uiDisplayFontName(app.device, chinese));
}

const wchar_t* tr(const App& app, const wchar_t* chinese, const wchar_t* english) {
    return app.language == UiLanguage::Chinese ? chinese : english;
}

UiPalette effectivePalette(const App& app) {
    if (!app.coverBackdrop) {
        UiPalette p = paletteForResolved(resolveThemeIsDark(app.theme, app.systemDarkTheme),
                                         app.appIconVariant);
        // Neutral surfaces keep the selected theme's buttons, text and icon.
        if (app.solidBackground) {
            p.shellTop = p.shellBottom = p.canvasTop = p.canvasBottom =
                p.dark ? Color(255, 28, 28, 28) : Color(255, 255, 255, 255);
        }
        return p;
    }
    const bool useLight = app.coverBackdropBitmap && app.coverBackdropLight;
    if (useLight) {
        UiPalette p = paletteForResolved(false, app.appIconVariant);
        const Color baseTop = p.panelTop;
        const Color baseInk = p.textPrimary;
        const Color baseAccent = p.accent;
        p.panelTop = Color(224, baseTop.GetR(), baseTop.GetG(), baseTop.GetB());
        p.panelBottom = Color(214, p.panelBottom.GetR(), p.panelBottom.GetG(), p.panelBottom.GetB());
        p.panelBorder = Color(72, baseInk.GetR(), baseInk.GetG(), baseInk.GetB());
        p.control = Color(76, baseTop.GetR(), baseTop.GetG(), baseTop.GetB());
        p.controlHover = Color(128, baseTop.GetR(), baseTop.GetG(), baseTop.GetB());
        p.selected = Color(235, baseInk.GetR(), baseInk.GetG(), baseInk.GetB());
        p.selectedSoft = Color(96, baseAccent.GetR(), baseAccent.GetG(), baseAccent.GetB());
        p.textPrimary = scaleColorRgb(baseInk, 0.65f, 255);
        p.textSecondary = scaleColorRgb(baseInk, 1.35f, 215);
        p.textOnAccent = Color(255, baseTop.GetR(), baseTop.GetG(), baseTop.GetB());
        p.accent = scaleColorRgb(baseAccent, 0.90f, 255);
        p.accentStrong = scaleColorRgb(p.accentStrong, 0.90f, 255);
        p.accentSecondary = baseAccent;
        p.track = Color(64, baseInk.GetR(), baseInk.GetG(), baseInk.GetB());
        p.dark = false;
        p.darkT = 0.0f;
        return p;
    }
    UiPalette p = paletteForResolved(true, app.appIconVariant);
    p.panelTop = Color(212, p.panelTop.GetR(), p.panelTop.GetG(), p.panelTop.GetB());
    p.panelBottom = Color(206, p.panelBottom.GetR(), p.panelBottom.GetG(), p.panelBottom.GetB());
    p.panelBorder = Color(56, p.panelBorder.GetR(), p.panelBorder.GetG(), p.panelBorder.GetB());
    p.control = Color(30, p.control.GetR(), p.control.GetG(), p.control.GetB());
    p.controlHover = Color(52, p.controlHover.GetR(), p.controlHover.GetG(), p.controlHover.GetB());
    p.track = Color(54, p.track.GetR(), p.track.GetG(), p.track.GetB());
    p.dark = true;
    p.darkT = 1.0f;
    return p;
}

UiPalette animatedPalette(const App& app) {
    if (!app.paletteAnimInitialized) return effectivePalette(app);
    return lerpPalette(app.paletteFrom, app.paletteTo, app.animPalette.value);
}

crystune::paint::CrystalPalette animatedCrystalPalette(const App& app) {
    if (!app.paletteAnimInitialized) {
        const UiPalette p = effectivePalette(app);
        return crystalPaletteFor(app.appIconVariant, p.dark);
    }
    return lerpCrystalPalette(app.crystalFrom, app.crystalTo, app.animPalette.value);
}

constexpr wchar_t kSettingsKey[] = L"Software\\Crystune";

DWORD readDword(const wchar_t* name, DWORD fallback) {
    DWORD value = fallback;
    DWORD size = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, name, RRF_RT_REG_DWORD,
                 nullptr, &value, &size);
    return value;
}

void syncAnimationsImmediate(App& app);

void loadSettings(App& app) {
    using namespace crystune::settings;
    app.systemDarkTheme = systemUsesDarkTheme();
    applyDefaults(app.hotkeys);
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"Volume", RRF_RT_REG_DWORD,
                     nullptr, &value, &size) == ERROR_SUCCESS) {
        app.player.setVolume(std::clamp(value, 0ul, 1000ul) / 1000.0f);
        app.volumeBeforeMute = std::max(0.05f, app.player.volume());
        app.muted = app.player.volume() <= 0.0001f;
        if (app.muted) app.volumeBeforeMute = 1.0f;
    }
    size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"RepeatMode", RRF_RT_REG_DWORD,
                     nullptr, &value, &size) == ERROR_SUCCESS &&
        value <= static_cast<DWORD>(RepeatMode::One)) {
        app.repeat = static_cast<RepeatMode>(value);
    }
    size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"Shuffle", RRF_RT_REG_DWORD,
                     nullptr, &value, &size) == ERROR_SUCCESS) {
        app.order.setShuffled(value != 0);
    }
    app.startupCentered = readDword(L"StartupCentered", 1) != 0;
    const DWORD language = readDword(L"Language", static_cast<DWORD>(UiLanguage::Chinese));
    app.language = language <= static_cast<DWORD>(UiLanguage::English)
        ? static_cast<UiLanguage>(language)
        : UiLanguage::Chinese;
    const DWORD theme = readDword(L"Theme", static_cast<DWORD>(ThemeMode::System));
    app.theme = theme <= static_cast<DWORD>(ThemeMode::System)
        ? static_cast<ThemeMode>(theme)
        : ThemeMode::System;
    app.solidBackground = readDword(L"SolidBackground", 0) != 0;
    app.coverBackdrop = !app.solidBackground && readDword(L"CoverBackdrop", 0) != 0;
    const DWORD coverStyle =
        readDword(L"CoverStyle", static_cast<DWORD>(CoverPresentation::Card));
    app.coverStyle = coverStyle <= static_cast<DWORD>(CoverPresentation::FullBleed)
        ? static_cast<CoverPresentation>(coverStyle)
        : CoverPresentation::Card;
    const DWORD queuePos =
        readDword(L"QueuePosition", static_cast<DWORD>(QueuePosition::Bottom));
    app.queuePosition = queuePos <= static_cast<DWORD>(QueuePosition::Bottom)
        ? static_cast<QueuePosition>(queuePos)
        : QueuePosition::Bottom;
    const DWORD queueRight =
        readDword(L"QueueRightInfo", static_cast<DWORD>(QueueRightInfo::Artist));
    app.queueRightInfo = queueRight <= static_cast<DWORD>(QueueRightInfo::None)
        ? static_cast<QueueRightInfo>(queueRight)
        : QueueRightInfo::Artist;
    app.miniMode = readDword(L"MiniMode", 0) != 0;
    app.miniPinned = readDword(L"MiniPinned", 0) != 0;
    app.showRemainingTime = readDword(L"ShowRemainingTime", 1) != 0;
    const DWORD iconVariant = readDword(L"AppIcon", kDefaultAppIconVariant);
    app.appIconVariant =
        iconVariant < kAppIconVariantCount ? iconVariant : kDefaultAppIconVariant;
    app.seekStepSeconds = seekStepFromTenths(readDword(L"SeekStepTenths", 50));
    const DWORD wheel = readDword(L"WheelMode", static_cast<DWORD>(WheelMode::Volume));
    app.wheelMode = wheel <= static_cast<DWORD>(WheelMode::Seek)
        ? static_cast<WheelMode>(wheel)
        : WheelMode::Volume;
    app.closeToTray = readDword(L"CloseToTray", 1) != 0;
    app.singleInstance = readDword(L"SingleInstance", 1) != 0;
    app.edgeSnap = readDword(L"EdgeSnap", 1) != 0;
    app.updater.autoCheck = readDword(L"AutoCheckUpdates", 1) != 0;
    app.updater.onExit = app.updater.autoCheck && readDword(L"UpdateOnExit", 0) != 0;
    app.numberKeySeek = readDword(L"NumberKeySeek", 1) != 0;
    app.prefetchNextTrack = readDword(L"PrefetchNextTrack", 1) != 0;
    app.cueAsPlaylist = readDword(L"CueAsPlaylist", 0) != 0;
    app.playlistReplaceMode = readDword(L"PlaylistReplaceMode", 1) != 0;
    app.rememberedPlaylistIndex = readDword(L"PlaylistIndex", 0);
    for (uint32_t i = 0; i < static_cast<uint32_t>(HotkeyAction::Count); ++i) {
        wchar_t namePrimary[32];
        wchar_t nameSecondary[32];
        swprintf_s(namePrimary, L"Hotkey%uA", i);
        swprintf_s(nameSecondary, L"Hotkey%uB", i);
        DWORD sizeA = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, namePrimary, RRF_RT_REG_DWORD,
                         nullptr, &value, &sizeA) == ERROR_SUCCESS) {
            app.hotkeys[i].primary = unpackChord(value);
        }
        DWORD sizeB = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, nameSecondary, RRF_RT_REG_DWORD,
                         nullptr, &value, &sizeB) == ERROR_SUCCESS) {
            app.hotkeys[i].secondary = unpackChord(value);
        }
    }
    {
        auto& open = app.hotkeys[static_cast<size_t>(HotkeyAction::Open)].primary;
        if (open.vk == 'O' && open.modifiers == kModCtrl) open = chord('O');
        auto& queue = app.hotkeys[static_cast<size_t>(HotkeyAction::ToggleQueue)].primary;
        if (queue.vk == 'Q' && queue.modifiers == 0) queue = chord('L');
        auto& shuffle = app.hotkeys[static_cast<size_t>(HotkeyAction::Shuffle)].primary;
        if (shuffle.vk == 'S' && shuffle.modifiers == 0) shuffle = chord('F');
        auto& quit = app.hotkeys[static_cast<size_t>(HotkeyAction::Quit)];
        if (quit.primary.empty()) quit.primary = chord('Q', kModCtrl);
        auto& tray = app.hotkeys[static_cast<size_t>(HotkeyAction::MinimizeToTray)];
        if (tray.primary.empty()) tray.primary = chord('M', kModCtrl);
        auto& playPause = app.hotkeys[static_cast<size_t>(HotkeyAction::PlayPause)];
        if (playPause.secondary.empty()) playPause.secondary = chord('P');
        auto& seekBack = app.hotkeys[static_cast<size_t>(HotkeyAction::SeekBack)];
        if (seekBack.secondary.empty()) seekBack.secondary = chord('A');
        auto& seekForward = app.hotkeys[static_cast<size_t>(HotkeyAction::SeekForward)];
        if (seekForward.secondary.empty()) seekForward.secondary = chord('D');
        auto& volumeUp = app.hotkeys[static_cast<size_t>(HotkeyAction::VolumeUp)];
        if (volumeUp.secondary.empty()) volumeUp.secondary = chord('W');
        auto& volumeDown = app.hotkeys[static_cast<size_t>(HotkeyAction::VolumeDown)];
        if (volumeDown.secondary.empty()) volumeDown.secondary = chord('S');
        auto& prevChapter = app.hotkeys[static_cast<size_t>(HotkeyAction::PrevChapter)];
        if (prevChapter.primary.empty()) prevChapter.primary = chord('Q');
        if (prevChapter.secondary.empty()) prevChapter.secondary = chord(VK_OEM_1);
        auto& nextChapter = app.hotkeys[static_cast<size_t>(HotkeyAction::NextChapter)];
        if (nextChapter.primary.empty()) nextChapter.primary = chord('E');
        if (nextChapter.secondary.empty()) nextChapter.secondary = chord(VK_OEM_7);
        auto& mute = app.hotkeys[static_cast<size_t>(HotkeyAction::Mute)];
        if (mute.primary.empty()) mute.primary = chord('M');
    }
    app.rememberedX = static_cast<int>(readDword(L"WindowX", CW_USEDEFAULT));
    app.rememberedY = static_cast<int>(readDword(L"WindowY", CW_USEDEFAULT));
    syncAnimationsImmediate(app);
}

void saveSettings(const App& app) {
    using namespace crystune::settings;
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return;
    }
    const DWORD volume = static_cast<DWORD>(
        std::lround(std::clamp(app.player.volume(), 0.0f, 1.0f) * 1000.0f));
    const DWORD repeat = static_cast<DWORD>(app.repeat);
    const DWORD shuffle = app.order.shuffled() ? 1 : 0;
    const DWORD startupCentered = app.startupCentered ? 1 : 0;
    const DWORD language = static_cast<DWORD>(app.language);
    const DWORD theme = static_cast<DWORD>(app.theme);
    const DWORD solidBackground = app.solidBackground ? 1 : 0;
    const DWORD coverBackdrop = app.coverBackdrop ? 1 : 0;
    const DWORD coverStyle = static_cast<DWORD>(app.coverStyle);
    const DWORD queuePosition = static_cast<DWORD>(app.queuePosition);
    const DWORD queueRightInfo = static_cast<DWORD>(app.queueRightInfo);
    const DWORD miniMode = app.miniMode ? 1 : 0;
    const DWORD miniPinned = app.miniPinned ? 1 : 0;
    const DWORD showRemainingTime = app.showRemainingTime ? 1 : 0;
    const DWORD seekTenths = seekStepToTenths(app.seekStepSeconds);
    const DWORD wheelMode = static_cast<DWORD>(app.wheelMode);
    const DWORD closeToTray = app.closeToTray ? 1 : 0;
    const DWORD singleInstance = app.singleInstance ? 1 : 0;
    const DWORD edgeSnap = app.edgeSnap ? 1 : 0;
    const DWORD autoCheck = app.updater.autoCheck ? 1 : 0;
    const DWORD updateOnExit = app.updater.onExit ? 1 : 0;
    const DWORD numberKeySeek = app.numberKeySeek ? 1 : 0;
    const DWORD prefetchNextTrack = app.prefetchNextTrack ? 1 : 0;
    const DWORD cueAsPlaylist = app.cueAsPlaylist ? 1 : 0;
    const DWORD playlistReplaceMode = app.playlistReplaceMode ? 1 : 0;
    const DWORD playlistIndex =
        app.playlist.empty() ? 0 : static_cast<DWORD>(app.order.current());
    RegSetValueExW(key, L"Volume", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&volume), sizeof(volume));
    RegSetValueExW(key, L"RepeatMode", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&repeat), sizeof(repeat));
    RegSetValueExW(key, L"Shuffle", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&shuffle), sizeof(shuffle));
    RegSetValueExW(key, L"StartupCentered", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&startupCentered), sizeof(startupCentered));
    RegSetValueExW(key, L"Language", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&language), sizeof(language));
    RegSetValueExW(key, L"Theme", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&theme), sizeof(theme));
    RegSetValueExW(key, L"SolidBackground", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&solidBackground), sizeof(solidBackground));
    RegSetValueExW(key, L"CoverBackdrop", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&coverBackdrop), sizeof(coverBackdrop));
    RegSetValueExW(key, L"CoverStyle", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&coverStyle), sizeof(coverStyle));
    RegSetValueExW(key, L"QueuePosition", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&queuePosition), sizeof(queuePosition));
    RegSetValueExW(key, L"QueueRightInfo", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&queueRightInfo), sizeof(queueRightInfo));
    RegSetValueExW(key, L"MiniMode", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&miniMode), sizeof(miniMode));
    RegSetValueExW(key, L"MiniPinned", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&miniPinned), sizeof(miniPinned));
    RegSetValueExW(key, L"ShowRemainingTime", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&showRemainingTime), sizeof(showRemainingTime));
    const DWORD iconVariant = static_cast<DWORD>(app.appIconVariant);
    RegSetValueExW(key, L"AppIcon", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&iconVariant), sizeof(iconVariant));
    RegSetValueExW(key, L"SeekStepTenths", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&seekTenths), sizeof(seekTenths));
    RegSetValueExW(key, L"WheelMode", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&wheelMode), sizeof(wheelMode));
    RegSetValueExW(key, L"CloseToTray", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&closeToTray), sizeof(closeToTray));
    RegSetValueExW(key, L"SingleInstance", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&singleInstance), sizeof(singleInstance));
    RegSetValueExW(key, L"EdgeSnap", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&edgeSnap), sizeof(edgeSnap));
    RegSetValueExW(key, L"AutoCheckUpdates", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&autoCheck), sizeof(autoCheck));
    RegSetValueExW(key, L"UpdateOnExit", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&updateOnExit), sizeof(updateOnExit));
    RegSetValueExW(key, L"NumberKeySeek", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&numberKeySeek), sizeof(numberKeySeek));
    RegSetValueExW(key, L"PrefetchNextTrack", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&prefetchNextTrack),
                   sizeof(prefetchNextTrack));
    RegSetValueExW(key, L"CueAsPlaylist", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&cueAsPlaylist), sizeof(cueAsPlaylist));
    RegSetValueExW(key, L"PlaylistReplaceMode", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&playlistReplaceMode), sizeof(playlistReplaceMode));
    if (!app.restoringQueue && !app.queueRestoreFailed && !app.playlistDirty) {
        RegSetValueExW(key, L"PlaylistIndex", 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&playlistIndex), sizeof(playlistIndex));
    }
    for (uint32_t i = 0; i < static_cast<uint32_t>(HotkeyAction::Count); ++i) {
        wchar_t namePrimary[32];
        wchar_t nameSecondary[32];
        swprintf_s(namePrimary, L"Hotkey%uA", i);
        swprintf_s(nameSecondary, L"Hotkey%uB", i);
        const DWORD primary = packChord(app.hotkeys[i].primary);
        const DWORD secondary = packChord(app.hotkeys[i].secondary);
        RegSetValueExW(key, namePrimary, 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&primary), sizeof(primary));
        RegSetValueExW(key, nameSecondary, 0, REG_DWORD,
                       reinterpret_cast<const BYTE*>(&secondary), sizeof(secondary));
    }
    if (app.hwnd && !IsIconic(app.hwnd)) {
        RECT rect{};
        if (GetWindowRect(app.hwnd, &rect)) {
            const DWORD x = static_cast<DWORD>(rect.left);
            const DWORD y = static_cast<DWORD>(rect.top);
            RegSetValueExW(key, L"WindowX", 0, REG_DWORD,
                           reinterpret_cast<const BYTE*>(&x), sizeof(x));
            RegSetValueExW(key, L"WindowY", 0, REG_DWORD,
                           reinterpret_cast<const BYTE*>(&y), sizeof(y));
        }
    }
    RegCloseKey(key);
}

void markSettingsDirty(App& app) {
    app.settingsDirty = true;
}

void flushSettingsIfDirty(App& app) {
    if (!app.settingsDirty) return;
    saveSettings(app);
    app.settingsDirty = false;
}

std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0,
                                           nullptr, nullptr);
    if (length <= 0) return {};
    std::string value(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.c_str(),
                        static_cast<int>(text.size()), value.data(), length, nullptr, nullptr);
    return value;
}

std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring value(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(),
                        static_cast<int>(text.size()), value.data(), length);
    return value;
}

std::wstring wideAnsi(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_ACP, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring value(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()),
                        value.data(), length);
    return value;
}

std::filesystem::path appDataDir() {
    PWSTR raw = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw)) && raw) {
        path = std::filesystem::path(raw) / L"Crystune";
        CoTaskMemFree(raw);
    } else {
        path = std::filesystem::temp_directory_path() / L"Crystune";
    }
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}

std::filesystem::path lastPlaylistPath() {
    return appDataDir() / L"last-playlist.m3u8";
}

std::filesystem::path recentPlaylistsPath() {
    return appDataDir() / L"recent-playlists.m3u8";
}

std::vector<std::wstring> playlistPaths(const std::vector<PlaylistItem>& items) {
    std::vector<std::wstring> files;
    files.reserve(items.size());
    for (const auto& item : items) files.push_back(item.path);
    return files;
}

constexpr size_t kMaxCopyDataBytes = 4 * 1024 * 1024;
constexpr size_t kMaxCopyDataPaths = 10'000;
constexpr uintmax_t kMaxPlaylistFileBytes = 8 * 1024 * 1024;
constexpr size_t kMaxExpandedPlaylistItems = 50'000;

bool isDisallowedUriOrShellPath(const std::wstring& value) noexcept {
    if (value.empty()) return false;
    if (value.starts_with(L"::{")) return true;
    if (value.size() >= 2 && value[0] == L'\\' && value[1] == L'\\') return false;
    const size_t colon = value.find(L':');
    if (colon == std::wstring::npos || colon < 2) return false;
    const wchar_t first = value[0];
    if (!((first >= L'A' && first <= L'Z') || (first >= L'a' && first <= L'z'))) return false;
    for (size_t i = 1; i < colon; ++i) {
        const wchar_t c = value[i];
        const bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                        (c >= L'0' && c <= L'9') || c == L'+' || c == L'-' || c == L'.';
        if (!ok) return false;
    }
    return true;
}

bool isLocalDrivePath(const std::wstring& path) noexcept {
    if (path.size() < 3) return false;
    const wchar_t d = path[0];
    const bool alpha = (d >= L'A' && d <= L'Z') || (d >= L'a' && d <= L'z');
    return alpha && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/');
}

std::wstring trim(std::wstring text);

std::vector<PlaylistItem> makePlaylistItems(std::vector<std::wstring> files) {
    std::vector<PlaylistItem> items;
    items.reserve(files.size());
    for (auto& file : files) items.push_back(PlaylistItem{std::move(file)});
    return items;
}

std::optional<std::vector<PlaylistItem>> tryReadPlaylistFile(
    const std::filesystem::path& path, PlaylistSource source) {
    // Only the application's own snapshot can contain multiple full imports.
    // An imported file never selects this mode via its filename or contents.
    const bool restoring = source == PlaylistSource::SavedQueue;
    std::error_code ec;
    const auto fileSize = std::filesystem::file_size(path, ec);
    // First launch is an empty session. A present but unreadable or incomplete
    // file must be protected even if a startup append is already queued.
    if (restoring && ec == std::errc::no_such_file_or_directory) {
        return std::vector<PlaylistItem>{};
    }
    if (ec || (!restoring && fileSize > kMaxPlaylistFileBytes)) return {};
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    std::vector<PlaylistItem> items;
    PlaylistItem pending;
    bool hasPending = false;
    std::vector<ChapterSegment> pendingChapters;
    std::optional<size_t> expectedItems;
    std::string line;
    while (std::getline(input, line)) {
        // New snapshots always terminate every row. Without the final newline
        // an interrupted write inside the last path still has the right count.
        if (expectedItems && input.eof()) return {};
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        if (line.empty()) continue;
        constexpr std::string_view countPrefix = "#CRYSTUNE-COUNT ";
        if (restoring && line.starts_with(countPrefix)) {
            size_t count = 0;
            const auto end = line.data() + line.size();
            const auto parsed = std::from_chars(line.data() + countPrefix.size(), end, count);
            if (expectedItems || input.eof() || !items.empty() || hasPending ||
                parsed.ec != std::errc{} || parsed.ptr != end) return {};
            expectedItems = count;
            continue;
        }
        if (line.starts_with("#CRYSTUNE-ITEM ")) {
            std::istringstream metadata(line.substr(15));
            std::string title;
            std::string artist;
            PlaylistItem next;
            metadata >> next.startMs >> next.endMs >> std::quoted(title) >> std::quoted(artist);
            if (metadata) {
                next.title = wide(title);
                next.artist = wide(artist);
                // Older lists have no explicit flag for a single CUE track at 0.
                if (!(metadata >> next.cue)) next.cue = next.startMs > 0 || next.endMs > 0;
                pending = std::move(next);
                hasPending = true;
                pendingChapters.clear();
            } else if (restoring) return {};
            continue;
        }
        if (line.starts_with("#CRYSTUNE-CHAPTER ")) {
            std::istringstream metadata(line.substr(18));
            ChapterSegment chapter;
            std::string title;
            metadata >> chapter.startMs >> chapter.endMs >> std::quoted(title);
            if (metadata) {
                chapter.title = wide(title);
                chapter.named = !chapter.title.empty();
                pendingChapters.push_back(std::move(chapter));
                hasPending = true;
            } else if (restoring) return {};
            continue;
        }
        if (line.front() == '#') continue;
        std::wstring entryText = wide(line);
        if (entryText.empty()) entryText = wideAnsi(line);
        if (!entryText.empty() && entryText.front() == L'\uFEFF') entryText.erase(0, 1);
        entryText = trim(entryText);
        if (entryText.empty() || isDisallowedUriOrShellPath(entryText)) {
            if (restoring) return {};
            pending = PlaylistItem{};
            hasPending = false;
            pendingChapters.clear();
            continue;
        }
        std::filesystem::path entry = entryText;
        if (entry.is_relative()) entry = path.parent_path() / entry;
        PlaylistItem item = hasPending ? pending : PlaylistItem{};
        item.path = entry.wstring();
        item.externalChapters = std::move(pendingChapters);
        pendingChapters.clear();
        items.push_back(std::move(item));
        pending = PlaylistItem{};
        hasPending = false;
        if (!restoring && items.size() >= kMaxExpandedPlaylistItems) break;
    }
    // A short read, a partial metadata record or a truncated snapshot must
    // never replace the in-memory queue with a valid-looking prefix.
    if (restoring && (!input.eof() || input.bad() || hasPending ||
                      (expectedItems && *expectedItems != items.size()))) return {};
    return items;
}

std::vector<PlaylistItem> readPlaylistFile(const std::filesystem::path& path,
                                          PlaylistSource source = PlaylistSource::Import) {
    auto items = tryReadPlaylistFile(path, source);
    return items ? std::move(*items) : std::vector<PlaylistItem>{};
}

bool writePlaylistFile(const std::filesystem::path& path,
                       const std::vector<PlaylistItem>& items,
                       PlaylistSource source = PlaylistSource::Import) {
    crystune::AtomicFile file(path);
    std::ostringstream output;
    output << "#EXTM3U\n";
    if (source == PlaylistSource::SavedQueue) output << "#CRYSTUNE-COUNT " << items.size() << '\n';
    const auto tag = [](const std::wstring& value) {
        auto text = utf8(value);
        // M3U is line oriented, including the quoted metadata extensions.
        std::replace_if(text.begin(), text.end(), [](char ch) {
            return ch == '\r' || ch == '\n';
        }, ' ');
        return text;
    };
    for (const auto& item : items) {
        if (item.cue || item.startMs || item.endMs || !item.title.empty() || !item.artist.empty() ||
            !item.externalChapters.empty()) {
            output << "#CRYSTUNE-ITEM " << item.startMs << ' ' << item.endMs << ' '
                   << std::quoted(tag(item.title)) << ' ' << std::quoted(tag(item.artist))
                   << ' ' << item.cue << '\n';
        }
        for (const auto& chapter : item.externalChapters) {
            output << "#CRYSTUNE-CHAPTER " << chapter.startMs << ' ' << chapter.endMs << ' '
                   << std::quoted(tag(chapter.title)) << '\n';
        }
        const auto entry = utf8(item.path);
        if (entry.empty() || entry.find_first_of("\r\n") != std::string::npos) return false;
        output << entry << '\n';
        if (!output) return false;
        if (output.view().size() >= 64 * 1024) {
            if (!file.write(output.view())) return false;
            output.str({});
        }
    }
    return output && file.write(output.view()) && file.commit();
}

void markPlaylistDirty(App& app) {
    ++app.playlistRevision;
    app.playlistDirty = true;
    app.nextPlaylistSaveTick = GetTickCount64() + 250;
}

void flushPlaylistIfDirty(App& app, bool final = false) {
    if (app.queueRestoreFailed) return;
    const auto finish = [&](bool success) {
        if (success && app.savingRevision == app.playlistRevision) {
            app.playlistDirty = false;
            // Persist the selected index only once its queue actually exists.
            markSettingsDirty(app);
        }
        if (!success) app.nextPlaylistSaveTick = GetTickCount64() + 5000;
        if (app.playlistSaveFailed != !success) {
            app.playlistSaveFailed = !success;
            invalidateUi(app, crystune::paint::Repaint::Scene);
        }
    };
    // Serialize writes and coalesce edits while the worker owns its snapshot.
    // Only shutdown waits for the last local write, never a drag or timer tick.
    if (app.playlistSave.valid()) {
        if (!final && app.playlistSave.wait_for(std::chrono::milliseconds(0)) !=
                          std::future_status::ready) return;
        try {
            finish(app.playlistSave.get());
        } catch (...) {
            finish(false);
        }
    }
    if (!app.playlistDirty || (!final && GetTickCount64() < app.nextPlaylistSaveTick)) return;
    app.savingRevision = app.playlistRevision;
    const auto save = [path = app.savedQueuePath](const auto& items) {
        return writePlaylistFile(path, items, PlaylistSource::SavedQueue);
    };
    try {
        if (final) finish(save(app.playlist));
        else app.playlistSave = std::async(std::launch::async, save, app.playlist);
    } catch (...) {
        finish(false);
    }
}

std::wstring menuSafe(std::wstring text) {
    size_t offset = 0;
    while ((offset = text.find(L'&', offset)) != std::wstring::npos) {
        text.insert(offset, 1, L'&');
        offset += 2;
    }
    return text;
}

std::wstring recentLabel(const std::wstring& file, size_t index) {
    std::filesystem::path path(file);
    std::wstring name = path.filename().wstring();
    if (name.empty()) name = file;
    if (name.size() > 44) name = name.substr(0, 41) + L"...";
    std::wstring folder = path.parent_path().filename().wstring();
    if (!folder.empty()) {
        if (folder.size() > 20) folder = folder.substr(0, 17) + L"...";
        name += L"  —  " + folder;
    }
    return menuSafe(std::to_wstring(index + 1) + L". " + name);
}

std::wstring timeText(uint64_t millis) {
    const uint64_t seconds = millis / 1000;
    std::wostringstream out;
    if (seconds >= 3600) out << seconds / 3600 << L':' << std::setw(2) << std::setfill(L'0');
    out << (seconds / 60) % 60 << L':' << std::setw(2) << std::setfill(L'0') << seconds % 60;
    return out.str();
}

const PlaylistItem& currentItem(const App& app) {
    return app.playlist[app.order.current()];
}

std::wstring trackTitle(const App& app) {
    if (app.playlist.empty()) return tr(app, L"拖入音乐文件即可开始", L"Drop music here");
    const auto& item = currentItem(app);
    if (!item.title.empty()) return item.title;
    if (!app.metadata.title.empty()) return wide(app.metadata.title);
    return std::filesystem::path(item.path).stem().wstring();
}

std::wstring trackArtist(const App& app) {
    if (!app.playlist.empty() && !currentItem(app).artist.empty()) return currentItem(app).artist;
    return wide(app.metadata.artist);
}

std::wstring trackDetail(const App& app) {
    if (app.playlist.empty()) {
        return tr(app, L"打开文件，或把播放列表拖到窗口里",
                  L"Open a file or drag a playlist into the window");
    }
    const auto& item = currentItem(app);
    std::wstring detail = trackArtist(app);
    if (!app.metadata.album.empty()) {
        if (!detail.empty()) detail += L"  ·  ";
        detail += wide(app.metadata.album);
    }
    if (item.cue) {
        if (!detail.empty()) detail += L"  ·  ";
        detail += L"CUE";
    }
    if (app.metadata.year) {
        if (!detail.empty()) detail += L"  ·  ";
        detail += std::to_wstring(app.metadata.year);
    }
    if (!detail.empty()) return detail;
    std::wstring extension = std::filesystem::path(item.path).extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(), ::towupper);
    if (!extension.empty() && extension.front() == L'.') extension.erase(extension.begin());
    return extension;
}

std::wstring uppercaseExtension(const std::wstring& path) {
    std::wstring extension = std::filesystem::path(path).extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(), ::towupper);
    if (!extension.empty() && extension.front() == L'.') extension.erase(extension.begin());
    return extension;
}

std::wstring trackArtistLine(const App& app) {
    if (app.playlist.empty()) {
        return tr(app, L"打开文件，或把播放列表拖到窗口里",
                  L"Open a file or drag a playlist into the window");
    }
    const auto& item = currentItem(app);
    if (!item.artist.empty()) return item.artist;
    if (!app.metadata.artist.empty()) return wide(app.metadata.artist);
    if (!app.metadata.album.empty()) return wide(app.metadata.album);
    if (item.cue) return L"CUE";
    return uppercaseExtension(item.path);
}

std::wstring trackAlbumLine(const App& app) {
    if (app.playlist.empty()) return {};
    const auto& item = currentItem(app);
    const bool hasArtist = !item.artist.empty() || !app.metadata.artist.empty();
    std::wstring out;
    if (hasArtist && !app.metadata.album.empty()) {
        out = wide(app.metadata.album);
    }
    if (app.metadata.year) {
        if (!out.empty()) out += L"  ·  ";
        out += std::to_wstring(app.metadata.year);
    }
    if (item.cue && (hasArtist || !app.metadata.album.empty())) {
        if (!out.empty()) out += L"  ·  ";
        out += L"CUE";
    }
    return out;
}

std::wstring queueRightText(const PlaylistItem& item, QueueRightInfo mode) {
    switch (mode) {
    case QueueRightInfo::Artist: return item.artist;
    case QueueRightInfo::Format:
        return item.cue ? std::wstring(L"CUE") : uppercaseExtension(item.path);
    case QueueRightInfo::Folder:
        return std::filesystem::path(item.path).parent_path().filename().wstring();
    case QueueRightInfo::None:
    default: return {};
    }
}

std::wstring stateText(const App& app) {
    if (app.recentPlaylistsLoading) {
        return tr(app, L"正在读取最近播放列表…", L"Loading recent playlists");
    }
    if (app.playlistLoading) {
        return tr(app, L"正在加载播放列表…", L"Loading playlist");
    }
    if (app.queueRestoreFailed) {
        return tr(app, L"上次队列读取失败，自动保存已暂停",
                  L"Queue restore failed. Autosave paused");
    }
    if (app.playlistSaveFailed && app.player.state() != WasapiPlayer::State::Error) {
        return tr(app, L"队列保存失败，稍后重试", L"Queue save failed, retrying");
    }
    if (app.player.wantPaused() &&
        (app.player.state() == WasapiPlayer::State::Playing ||
         app.player.state() == WasapiPlayer::State::Paused ||
         app.player.state() == WasapiPlayer::State::Starting)) {
        return tr(app, L"已暂停", L"Paused");
    }
    switch (app.player.state()) {
    case WasapiPlayer::State::Starting: return tr(app, L"正在打开…", L"Opening");
    case WasapiPlayer::State::Playing: return tr(app, L"正在播放", L"Playing");
    case WasapiPlayer::State::Paused: return tr(app, L"已暂停", L"Paused");
    case WasapiPlayer::State::Ended: return tr(app, L"播放结束", L"Finished");
    case WasapiPlayer::State::Error: {
        const HRESULT error = app.player.lastError();
        if (!app.playlist.empty() && app.failedTracks >= app.playlist.size()) {
            return tr(app, L"队列中没有可播放的曲目", L"No playable tracks in the queue");
        }
        if (app.player.sourceFailed() && error != E_INVALIDARG) {
            return tr(app, L"无法播放：格式不支持、文件损坏或无法访问",
                      L"Unsupported, damaged, or inaccessible audio file");
        }
        if (error == E_INVALIDARG) {
            return tr(app, L"不支持当前采样率或声道布局",
                      L"Unsupported sample rate or channel layout");
        }
        if (error == AUDCLNT_E_DEVICE_INVALIDATED) {
            return tr(app, L"音频设备已断开", L"Audio device was disconnected");
        }
        std::wostringstream message;
        message << tr(app, L"音频输出错误 0x", L"Audio output error 0x")
                << std::hex << std::uppercase
                << std::setw(8) << std::setfill(L'0')
                << static_cast<uint32_t>(error);
        return message.str();
    }
    default:
        return app.playlist.empty() ? tr(app, L"就绪", L"Ready")
                                    : tr(app, L"已停止", L"Stopped");
    }
}

std::wstring statusDetail(const App& app) {
    std::wostringstream out;
    out << stateText(app);
    if (!app.playlist.empty()) {
        const auto& item = currentItem(app);
        const std::wstring extension = uppercaseExtension(item.path);
        if (!extension.empty()) out << L"  ·  " << extension;
        if (item.cue && item.endMs > item.startMs) {
            out << L"  ·  CUE " << timeText(item.startMs) << L"-" << timeText(item.endMs);
        }
    }
    if (app.player.sampleRate()) {
        out << L"  ·  " << std::fixed << std::setprecision(
            app.player.sampleRate() % 1000 == 0 ? 0 : 1)
            << app.player.sampleRate() / 1000.0 << L" kHz";
    }
    if (app.player.channels()) {
        out << L"  ·  " << app.player.channels()
            << tr(app, L" 声道", L" ch");
    }
    if (app.playlist.size() > 1) {
        out << L"  ·  " << app.order.current() + 1 << L" / " << app.playlist.size();
    }
    return out.str();
}

std::wstring statusPillText(const App& app, bool activePlaying) {
    if (!activePlaying || app.recentPlaylistsLoading || app.playlistLoading ||
        app.queueRestoreFailed || app.playlistSaveFailed ||
        app.playlist.empty() || app.player.state() == WasapiPlayer::State::Error) {
        return statusDetail(app);
    }
    std::wostringstream out;
    bool first = true;
    auto push = [&](const std::wstring& part) {
        if (part.empty()) return;
        if (!first) out << L"  ·  ";
        out << part;
        first = false;
    };
    const auto& item = currentItem(app);
    push(uppercaseExtension(item.path));
    if (item.cue && item.endMs > item.startMs) {
        push(L"CUE " + timeText(item.startMs) + L"-" + timeText(item.endMs));
    }
    if (app.player.sampleRate()) {
        std::wostringstream sr;
        sr << std::fixed << std::setprecision(app.player.sampleRate() % 1000 == 0 ? 0 : 1)
           << app.player.sampleRate() / 1000.0 << L" kHz";
        push(sr.str());
    }
    if (app.player.channels()) {
        push(std::to_wstring(app.player.channels()) + tr(app, L" 声道", L" ch"));
    }
    if (app.playlist.size() > 1) {
        push(std::to_wstring(app.order.current() + 1) + L" / " +
             std::to_wstring(app.playlist.size()));
    }
    const std::wstring joined = out.str();
    return joined.empty() ? stateText(app) : joined;
}

void setWindowTextIfChanged(HWND hwnd, const std::wstring& next) {
    if (!hwnd) return;
    const int len = GetWindowTextLengthW(hwnd);
    if (len >= 0 && static_cast<size_t>(len) == next.size()) {
        std::wstring current(static_cast<size_t>(len) + 1, L'\0');
        const int copied = GetWindowTextW(hwnd, current.data(), len + 1);
        if (copied >= 0) {
            current.resize(static_cast<size_t>(copied));
            if (current == next) return;
        }
    }
    SetWindowTextW(hwnd, next.c_str());
}

void updateWindowTitle(App& app) {
    if (!app.hwnd) return;
    std::wstring title = L"Crystune";
    if (!app.playlist.empty()) title = trackTitle(app) + L" - Crystune";
    setWindowTextIfChanged(app.hwnd, title);
}

uint64_t trackDurationMs(const App& app);
uint64_t trackPositionMs(const App& app);

void updateTaskbar(App& app) {
    if (!app.taskbarReady || !app.taskbar) return;
    const auto state = app.player.state();
    const bool paused = app.player.wantPaused() || state == WasapiPlayer::State::Paused;
    TBPFLAG flag = TBPF_NOPROGRESS;
    if (!paused && (state == WasapiPlayer::State::Playing ||
                    state == WasapiPlayer::State::Starting)) {
        flag = TBPF_NORMAL;
    } else if (paused) {
        flag = TBPF_PAUSED;
    } else if (state == WasapiPlayer::State::Error) {
        flag = TBPF_ERROR;
    }
    app.taskbar->SetProgressState(app.hwnd, flag);
    const uint64_t duration = trackDurationMs(app);
    const uint64_t position = std::min(trackPositionMs(app), duration);
    if (duration > 0 && (flag == TBPF_NORMAL || flag == TBPF_PAUSED || flag == TBPF_ERROR)) {
        app.taskbar->SetProgressValue(app.hwnd, position, duration);
    }
}

void initializeSmtc(App& app) {
    try {
        auto interop = winrt::get_activation_factory<
            winrt::Windows::Media::SystemMediaTransportControls,
            ISystemMediaTransportControlsInterop>();
        winrt::Windows::Media::SystemMediaTransportControls controls{nullptr};
        winrt::check_hresult(interop->GetForWindow(
            app.hwnd,
            winrt::guid_of<winrt::Windows::Media::ISystemMediaTransportControls>(),
            winrt::put_abi(controls)));
        controls.IsEnabled(true);
        controls.IsPlayEnabled(true);
        controls.IsPauseEnabled(true);
        controls.IsStopEnabled(true);
        controls.IsNextEnabled(true);
        controls.IsPreviousEnabled(true);
        controls.IsFastForwardEnabled(false);
        controls.IsRewindEnabled(false);
        app.smtc = controls;
        app.smtcButtonToken = app.smtc.ButtonPressed([hwnd = app.hwnd](
            winrt::Windows::Media::SystemMediaTransportControls const&,
            winrt::Windows::Media::SystemMediaTransportControlsButtonPressedEventArgs const& args) {
            PostMessageW(hwnd, kSmtcButtonMessage, static_cast<WPARAM>(args.Button()), 0);
        });
        app.smtcReady = true;
    } catch (...) {
        app.smtc = nullptr;
        app.smtcReady = false;
    }
}

void updateSmtcStatus(App& app) {
    if (!app.smtcReady || !app.smtc) return;
    try {
        using namespace winrt::Windows::Media;
        const auto state = app.player.state();
        const bool paused = app.player.wantPaused() || state == WasapiPlayer::State::Paused;
        const bool playing =
            !paused && (state == WasapiPlayer::State::Playing ||
                        state == WasapiPlayer::State::Starting);
        app.smtc.PlaybackStatus(
            playing ? MediaPlaybackStatus::Playing :
            paused ? MediaPlaybackStatus::Paused :
            state == WasapiPlayer::State::Error ? MediaPlaybackStatus::Closed :
            MediaPlaybackStatus::Stopped);
        app.smtc.IsNextEnabled(app.playlist.size() > 1);
        app.smtc.IsPreviousEnabled(app.playlist.size() > 1);
    } catch (...) {
        app.smtcReady = false;
    }
}

void updateSmtcDisplay(App& app) {
    if (!app.smtcReady || !app.smtc) return;
    try {
        using namespace winrt::Windows::Media;
        auto updater = app.smtc.DisplayUpdater();
        updater.Type(MediaPlaybackType::Music);
        auto music = updater.MusicProperties();
        music.Title(trackTitle(app));
        music.Artist(trackArtist(app));
        music.AlbumTitle(app.metadata.album.empty() ? L"" : wide(app.metadata.album));
        updater.Update();
    } catch (...) {
        app.smtcReady = false;
    }
}

void updateSmtcTimeline(App& app) {
    if (!app.smtcReady || !app.smtc) return;
    try {
        using namespace winrt::Windows::Media;
        SystemMediaTransportControlsTimelineProperties timeline;
        const auto duration = std::chrono::milliseconds(trackDurationMs(app));
        const auto position = std::chrono::milliseconds(
            std::min(trackPositionMs(app), trackDurationMs(app)));
        timeline.StartTime(std::chrono::milliseconds(0));
        timeline.MinSeekTime(std::chrono::milliseconds(0));
        timeline.Position(position);
        timeline.MaxSeekTime(duration);
        timeline.EndTime(duration);
        app.smtc.UpdateTimelineProperties(timeline);
    } catch (...) {
        app.smtcReady = false;
    }
}

void updateSmtc(App& app) {
    updateSmtcStatus(app);
    updateSmtcDisplay(app);
    updateSmtcTimeline(app);
}

uint64_t trackStartMs(const App& app) {
    if (app.playlist.empty()) return 0;
    return currentItem(app).startMs;
}

uint64_t trackEndMs(const App& app) {
    if (app.playlist.empty()) return app.player.durationMs();
    const auto& item = currentItem(app);
    const uint64_t full = app.player.durationMs();
    if (item.endMs > item.startMs) return full ? std::min(item.endMs, full) : item.endMs;
    return full;
}

uint64_t trackDurationMs(const App& app) {
    const uint64_t start = trackStartMs(app);
    const uint64_t end = trackEndMs(app);
    return end > start ? end - start : 0;
}

uint64_t trackPositionMs(const App& app) {
    const uint64_t position = app.player.positionMs();
    const uint64_t start = trackStartMs(app);
    const uint64_t end = trackEndMs(app);
    if (position <= start) return 0;
    if (end > start && position >= end) return end - start;
    return position - start;
}

void seekWithinTrack(App& app, uint64_t relativeMs) {
    const uint64_t start = trackStartMs(app);
    const uint64_t duration = trackDurationMs(app);
    uint64_t clamped = relativeMs;
    if (duration > 0) {
        clamped = std::min(relativeMs, duration);
        // Seeking exactly to / past EOF often fails in demuxers; land on the last ms instead.
        if (clamped >= duration) clamped = duration > 1 ? duration - 1 : 0;
    }
    app.player.seek(start + clamped);
}

uint64_t seekStepMs(const App& app) {
    return static_cast<uint64_t>(
        std::lround(crystune::settings::clampSeekStepSeconds(app.seekStepSeconds) * 1000.0f));
}

void seekByStep(App& app, int direction) {
    const uint64_t step = seekStepMs(app);
    const uint64_t position = trackPositionMs(app);
    const uint64_t duration = trackDurationMs(app);
    if (direction < 0) {
        seekWithinTrack(app, position > step ? position - step : 0);
    } else if (duration == 0) {
        seekWithinTrack(app, position + step);
    } else {
        seekWithinTrack(app, position >= duration ? duration : std::min(duration, position + step));
    }
    invalidateUi(app, crystune::paint::Repaint::Progress, true);
}

void seekByPercent(App& app, int percent) {
    const uint64_t duration = trackDurationMs(app);
    if (!duration || percent < 10 || percent > 90) return;
    seekWithinTrack(app, duration * static_cast<uint64_t>(percent) / 100);
    invalidateUi(app, crystune::paint::Repaint::Progress, true);
}

std::vector<uint64_t> chapterStartTimesMs(const App& app) {
    std::vector<uint64_t> starts;
    const uint64_t trackStart = trackStartMs(app);
    const uint64_t trackEnd = trackEndMs(app);
    const auto chapters = app.player.chapters();
    for (const auto& chapter : chapters) {
        if (trackEnd > trackStart) {
            if (chapter.startMs < trackStart || chapter.startMs >= trackEnd) continue;
        }
        starts.push_back(chapter.startMs);
    }
    if (starts.size() >= 2) {
        std::sort(starts.begin(), starts.end());
        starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
        return starts;
    }

    if (app.playlist.empty()) return {};
    const auto& current = currentItem(app);
    if (current.externalChapters.size() < 2) return {};
    starts.clear();
    for (const auto& chapter : current.externalChapters) {
        starts.push_back(chapter.startMs);
    }
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    if (starts.size() < 2) starts.clear();
    return starts;
}

std::vector<ChapterSegment> buildChapterSegments(const App& app) {
    std::vector<ChapterSegment> segments;
    const uint64_t trackStart = trackStartMs(app);
    const uint64_t trackEnd = trackEndMs(app);
    if (trackEnd <= trackStart) return segments;

    const auto chapters = app.player.chapters();
    std::vector<const WasapiPlayer::Chapter*> inRange;
    for (const auto& chapter : chapters) {
        if (chapter.startMs < trackStart || chapter.startMs >= trackEnd) continue;
        inRange.push_back(&chapter);
    }
    if (inRange.size() >= 2) {
        std::sort(inRange.begin(), inRange.end(),
                  [](const WasapiPlayer::Chapter* a, const WasapiPlayer::Chapter* b) {
                      return a->startMs < b->startMs;
                  });
        for (size_t i = 0; i < inRange.size(); ++i) {
            ChapterSegment segment;
            segment.startMs = inRange[i]->startMs;
            segment.endMs = (i + 1 < inRange.size()) ? inRange[i + 1]->startMs : trackEnd;
            if (inRange[i]->endMs > inRange[i]->startMs && inRange[i]->endMs < segment.endMs) {
                segment.endMs = std::min(inRange[i]->endMs, trackEnd);
            }
            segment.title = wide(inRange[i]->title);
            segment.named = !segment.title.empty();
            if (segment.title.empty()) {
                segment.title = (app.language == UiLanguage::Chinese ? L"章节 " : L"Ch ") +
                                std::to_wstring(i + 1);
            }
            if (segment.endMs > segment.startMs) segments.push_back(std::move(segment));
        }
        return segments;
    }

    if (app.playlist.empty()) return segments;
    const auto& current = currentItem(app);
    if (current.externalChapters.size() < 2) return segments;
    for (size_t i = 0; i < current.externalChapters.size(); ++i) {
        ChapterSegment segment = current.externalChapters[i];
        if (segment.endMs <= segment.startMs) {
            segment.endMs = (i + 1 < current.externalChapters.size())
                                ? current.externalChapters[i + 1].startMs
                                : trackEnd;
        }
        if (segment.endMs > trackEnd) segment.endMs = trackEnd;
        if (segment.startMs < trackStart) continue;
        if (segment.title.empty()) {
            segment.title = (app.language == UiLanguage::Chinese ? L"章节 " : L"Ch ") +
                            std::to_wstring(i + 1);
            segment.named = false;
        }
        if (segment.endMs > segment.startMs) segments.push_back(std::move(segment));
    }
    return segments;
}

const std::vector<ChapterSegment>& chapterSegments(App& app) {
    const uint64_t revision = app.player.metadataRevision();
    const size_t playlistIndex = app.playlist.empty() ? SIZE_MAX : app.order.current();
    if (revision != app.chapterUiRevision || app.language != app.chapterUiLanguage ||
        playlistIndex != app.chapterUiPlaylistIndex) {
        app.chapterUiCache = buildChapterSegments(app);
        app.chapterUiRevision = revision;
        app.chapterUiLanguage = app.language;
        app.chapterUiPlaylistIndex = playlistIndex;
    }
    return app.chapterUiCache;
}

void seekToAbsoluteMs(App& app, uint64_t absoluteMs) {
    const uint64_t start = trackStartMs(app);
    const uint64_t end = trackEndMs(app);
    uint64_t clamped = absoluteMs;
    if (clamped < start) clamped = start;
    if (end > start && clamped > end) clamped = end;
    seekWithinTrack(app, clamped - start);
}

bool chapterCellHorizontal(const UiLayout& layout, const ChapterSegment& segment,
                           uint64_t trackStart, uint64_t duration, size_t index, size_t count,
                           float& outLeft, float& outRight) {
    if (!duration || segment.endMs <= segment.startMs || layout.progressTrack.Width <= 0.0f) {
        return false;
    }
    const float x0 = layout.progressTrack.X +
                     layout.progressTrack.Width *
                         (static_cast<float>(segment.startMs - trackStart) /
                          static_cast<float>(duration));
    const float x1 = layout.progressTrack.X +
                     layout.progressTrack.Width *
                         (static_cast<float>(segment.endMs - trackStart) /
                          static_cast<float>(duration));
    outLeft = x0 + (index == 0 ? 0.0f : kChapterSegGap * 0.5f);
    outRight = x1 - (index + 1 == count ? 0.0f : kChapterSegGap * 0.5f);
    if (outRight < outLeft + 2.0f) outRight = outLeft + 2.0f;
    return true;
}

bool contains(const RectF& rect, float x, float y);

int chapterIndexForX(App& app, const UiLayout& layout, float x) {
    if (!layout.hasChapters || layout.progressTrack.Width <= 0.0f) return -1;
    if (x < layout.progressTrack.X || x > layout.progressTrack.GetRight()) return -1;
    const auto& segments = chapterSegments(app);
    if (segments.size() < 2) return -1;
    const uint64_t trackStart = trackStartMs(app);
    const uint64_t duration = trackDurationMs(app);
    if (!duration) return -1;
    int lastValid = -1;
    for (size_t i = 0; i < segments.size(); ++i) {
        if (segments[i].endMs <= segments[i].startMs) continue;
        lastValid = static_cast<int>(i);
        const float x0 = layout.progressTrack.X +
                         layout.progressTrack.Width *
                             (static_cast<float>(segments[i].startMs - trackStart) /
                              static_cast<float>(duration));
        const float x1 = layout.progressTrack.X +
                         layout.progressTrack.Width *
                             (static_cast<float>(segments[i].endMs - trackStart) /
                              static_cast<float>(duration));
        if (x >= x0 && x < x1) return static_cast<int>(i);
    }
    return x >= layout.progressTrack.GetRight() - 0.5f ? lastValid : -1;
}

int chapterIndexAt(App& app, const UiLayout& layout, float x, float y) {
    if (!contains(layout.chapterStrip, x, y)) return -1;
    return chapterIndexForX(app, layout, x);
}

bool chapterNavAvailable(App& app) {
    return !app.miniMode && chapterSegments(app).size() >= 2 && trackDurationMs(app) > 0;
}

void seekChapter(App& app, int direction) {
    const auto starts = chapterStartTimesMs(app);
    if (starts.empty()) return;
    const uint64_t position = app.player.positionMs();
    if (direction > 0) {
        for (const uint64_t start : starts) {
            if (start > position + 400) {
                app.player.seek(start);
                invalidateUi(app, crystune::paint::Repaint::Progress, true);
                return;
            }
        }
        return;
    }

    size_t current = 0;
    for (size_t i = 0; i < starts.size(); ++i) {
        if (starts[i] <= position) current = i;
        else break;
    }
    const uint64_t target =
        (position > starts[current] + 2000 || current == 0) ? starts[current]
                                                           : starts[current - 1];
    app.player.seek(target);
    invalidateUi(app, crystune::paint::Repaint::Progress, true);
}

void ensureAnimTimer(App& app);
void startPaletteTransitionIfNeeded(App& app);

void nudgeVolume(App& app, float delta) {
    const bool wasMuted = app.muted || app.player.volume() <= 0.001f;
    if (app.muted && delta > 0.0f) {
        app.muted = false;
        app.player.setVolume(std::clamp(app.volumeBeforeMute + delta, 0.0f, 1.0f));
    } else if (app.muted && delta < 0.0f) {
        return;
    } else {
        app.player.setVolume(app.player.volume() + delta);
        if (app.player.volume() <= 0.0001f) {
            app.muted = true;
            app.volumeBeforeMute = std::max(app.volumeBeforeMute, 0.05f);
        } else {
            app.muted = false;
            app.volumeBeforeMute = app.player.volume();
        }
    }
    const bool nowMuted = app.muted || app.player.volume() <= 0.001f;
    markSettingsDirty(app);
    ensureAnimTimer(app);
    invalidateUi(app,
                 wasMuted != nowMuted
                     ? crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress
                     : crystune::paint::Repaint::Progress,
                 true);
}

void toggleMute(App& app) {
    if (app.muted) {
        app.muted = false;
        const float restore =
            app.volumeBeforeMute > 0.0001f ? app.volumeBeforeMute : 1.0f;
        app.player.setVolume(restore);
    } else {
        const float current = app.player.volume();
        if (current > 0.0001f) app.volumeBeforeMute = current;
        else if (app.volumeBeforeMute <= 0.0001f) app.volumeBeforeMute = 1.0f;
        app.muted = true;
        app.player.setVolume(0.0f);
    }
    markSettingsDirty(app);
    ensureAnimTimer(app);
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress, true);
}

void openAbout(App& app);
void openSettings(App& app);
void activate(App& app, Hit hit, float x, float y = 0.0f);
void openFiles(App& app, bool forceAppend = false);
void setQueueVisible(App& app, bool visible);
void setMiniMode(App& app, bool mini);
void setMiniPinned(App& app, bool pinned);
void applyAllWindowThemes(App& app);
void requestAppQuit(App& app);
void hideAppToTray(App& app);
void showAppFromTray(App& app);
void ensureTrayIcon(App& app);
void removeTrayIcon(App& app);

bool dispatchHotkeyAction(App& app, crystune::settings::HotkeyAction action) {
    using HA = crystune::settings::HotkeyAction;
    switch (action) {
    case HA::PlayPause: activate(app, Hit::Play, 0); return true;
    case HA::SeekBack: seekByStep(app, -1); return true;
    case HA::SeekForward: seekByStep(app, 1); return true;
    case HA::VolumeUp: nudgeVolume(app, 0.05f); return true;
    case HA::VolumeDown: nudgeVolume(app, -0.05f); return true;
    case HA::Mute: toggleMute(app); return true;
    case HA::Shuffle: activate(app, Hit::Shuffle, 0); return true;
    case HA::Repeat: activate(app, Hit::Repeat, 0); return true;
    case HA::Previous: activate(app, Hit::Previous, 0); return true;
    case HA::Next: activate(app, Hit::Next, 0); return true;
    case HA::Minimize: ShowWindow(app.hwnd, SW_MINIMIZE); return true;
    case HA::Open: openFiles(app); return true;
    case HA::Settings: openSettings(app); return true;
    case HA::ToggleQueue: activate(app, Hit::Queue, 0); return true;
    case HA::ToggleMiniMode: setMiniMode(app, !app.miniMode); return true;
    case HA::Quit: requestAppQuit(app); return true;
    case HA::MinimizeToTray: hideAppToTray(app); return true;
    case HA::PrevChapter: seekChapter(app, -1); return true;
    case HA::NextChapter: seekChapter(app, 1); return true;
    default: return false;
    }
}

bool handleAppHotkey(App& app, WPARAM vk) {
    using namespace crystune::settings;
    if (app.numberKeySeek && vk >= '1' && vk <= '9' &&
        (GetKeyState(VK_CONTROL) & 0x8000) == 0 &&
        (GetKeyState(VK_SHIFT) & 0x8000) == 0 &&
        (GetKeyState(VK_MENU) & 0x8000) == 0) {
        seekByPercent(app, static_cast<int>(vk - '0') * 10);
        return true;
    }
    for (uint32_t i = 0; i < static_cast<uint32_t>(HotkeyAction::Count); ++i) {
        const auto& slots = app.hotkeys[i];
        if (slots.primary.matches(vk) || slots.secondary.matches(vk)) {
            return dispatchHotkeyAction(app, static_cast<HotkeyAction>(i));
        }
    }
    return false;
}

std::wstring lower(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(), ::towlower);
    return text;
}

bool refreshMetadata(App& app) {
    const auto transition = app.player.transitionId();
    syncHandoff(app);
    const uint64_t revision = app.player.metadataRevision();
    if (revision == app.lastMetadataRevision) return false;
    auto tags = app.player.metadata();
    // The audio thread can switch tracks during this tick. Never attach
    // the previous artist to a new playlist item, or the reverse.
    if (app.player.transitionId() != transition) return false;
    app.lastMetadataRevision = revision;
    app.metadata = std::move(tags);
    if (!app.playlist.empty() && app.player.sampleRate() > 0 && !app.openPlaybackPath.empty()) {
        auto& item = app.playlist[app.order.current()];
        if (item.path == app.openPlaybackPath && item.artist.empty() &&
            !app.metadata.artist.empty()) {
            item.artist = wide(app.metadata.artist);
            markPlaylistDirty(app);
        }
    }
    // Keep the previous cover visible until the next track's art (embedded or folder)
    // is resolved, or until we know the new track has none.
    app.coverStale = true;
    return true;
}

struct FolderCoverCandidate {
    int stemPriority = 0;
    int extPriority = 0;
    std::filesystem::path path;
    bool rightAlign = false;
};

bool isFolderCoverStem(const std::wstring& stem) {
    return stem == L"cover" || stem == L"image0001";
}

int folderCoverExtPriority(const std::wstring& ext) {
    if (ext == L".jpg" || ext == L".jpeg") return 0;
    if (ext == L".png") return 1;
    if (ext == L".gif") return 2;
    if (ext == L".bmp") return 3;
    return -1;
}

std::optional<FolderCoverCandidate> findFolderCover(const std::filesystem::path& audioPath) {
    if (audioPath.empty()) return std::nullopt;
    const auto dir = audioPath.parent_path();
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) return std::nullopt;

    std::vector<FolderCoverCandidate> matches;
    for (const auto& entry : std::filesystem::directory_iterator(
             dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec) || ec) continue;
        const auto stem = lower(entry.path().stem().wstring());
        if (!isFolderCoverStem(stem)) continue;
        const int extPriority = folderCoverExtPriority(lower(entry.path().extension().wstring()));
        if (extPriority < 0) continue;
        matches.push_back(FolderCoverCandidate{
            stem == L"cover" ? 0 : 1,
            extPriority,
            entry.path(),
            stem == L"image0001",
        });
    }
    if (matches.empty()) return std::nullopt;
    std::sort(matches.begin(), matches.end(),
              [](const FolderCoverCandidate& a, const FolderCoverCandidate& b) {
                  if (a.stemPriority != b.stemPriority) return a.stemPriority < b.stemPriority;
                  if (a.extPriority != b.extPriority) return a.extPriority < b.extPriority;
                  return lower(a.path.filename().wstring()) < lower(b.path.filename().wstring());
              });
    return matches.front();
}

std::vector<uint8_t> readFileBytesLimited(const std::filesystem::path& path, size_t maxBytes) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    input.seekg(0, std::ios::end);
    const auto size = static_cast<std::streamoff>(input.tellg());
    if (size <= 0 || static_cast<size_t>(size) > maxBytes) return {};
    input.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) {
        return {};
    }
    return bytes;
}

void notifyCoverVisualChanged(App& app) {
    if (app.coverBackdrop) {
        startPaletteTransitionIfNeeded(app);
        ensureAnimTimer(app);
        applyAllWindowThemes(app);
        invalidateUi(app, crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
                              crystune::paint::Repaint::Progress);
        if (app.settingsHwnd) InvalidateRect(app.settingsHwnd, nullptr, FALSE);
        if (app.aboutHwnd) InvalidateRect(app.aboutHwnd, nullptr, FALSE);
    } else {
        invalidateUi(app, crystune::paint::Repaint::Scene);
    }
}

uint32_t coverDecodeMaxPx(const App& app) noexcept {
    const float scale = app.dpiScale > 0.1f ? app.dpiScale : 1.0f;
    return std::clamp<uint32_t>(
        static_cast<uint32_t>(std::ceil(kLargeCoverSize * scale)), 320u, 768u);
}

bool applyCoverBuffers(App& app, const crystune::paint::DecodedCoverBuffers& buffers,
                       crystune::paint::BitmapCropAlign align, float scale) {
    if (!buffers.valid() || !app.device.hwndRt) return false;
    auto assets = app.device.createCoverBitmaps(app.device.hwndRt.Get(), buffers);
    if (!assets.cover) return false;
    app.coverBitmap = std::move(assets.cover);
    app.coverBackdropBitmap = std::move(assets.backdrop);
    app.coverBackdropLight = assets.analysis.isLight;
    app.coverBackdropScrimExtra = assets.analysis.scrimExtra;
    app.coverCropAlign = align;
    app.coverDecodedScale = scale;
    app.coverStale = false;
    return true;
}

bool sameCover(const App& app, const std::wstring& path, uint32_t maxDisplayPx) {
    // CUE siblings share artwork. The compressed blob changes on a fresh open.
    return app.coverTarget && app.coverTarget->path == path &&
           app.coverTarget->embedded == app.metadata.artwork &&
           app.coverTarget->maxDisplayPx == maxDisplayPx;
}

void loadCover(const std::shared_ptr<CoverMailbox>& mailbox, const CoverTarget& target) {
    crystune::ui::startAsyncOnce(mailbox, target,
        [mailbox, path = target.path, embedded = target.embedded,
         maxDisplayPx = target.maxDisplayPx](uint64_t generation) {
            const WorkerComApartment apartment;
            CoverLoadResult result;
            if (embedded && mailbox->current(generation)) {
                result.buffers = crystune::paint::decodeCoverBuffersFromMemory(
                    embedded->data(), embedded->size(), maxDisplayPx);
            }
            if (!result.buffers.valid() && !path.empty() && mailbox->current(generation)) {
                const auto candidate = findFolderCover(path);
                if (candidate && mailbox->current(generation)) {
                    const auto bytes = readFileBytesLimited(candidate->path, 8 * 1024 * 1024);
                    if (!bytes.empty() && mailbox->current(generation)) {
                        result.buffers = crystune::paint::decodeCoverBuffersFromMemory(
                            bytes.data(), bytes.size(), maxDisplayPx);
                        result.rightAlign = candidate->rightAlign;
                    }
                }
            }
            return result;
        });
}

// A folder scan or image decode can still be running at the boundary.
// Transfer that job to the active track without holding up the decoder.
void adoptCover(App& app, const std::wstring& path, const WasapiPlayer::Artwork& artwork) {
    app.coverLoads->invalidate();
    app.coverTarget.reset();
    app.folderCoverReady = false;
    app.folderCover = {};
    app.coverStale = true;
    CoverTarget target{path, artwork, coverDecodeMaxPx(app)};
    if (!app.nextCover->matches(target)) {
        app.nextCover->invalidate();
        return;
    }
    app.coverLoads.swap(app.nextCover);
    app.coverTarget = std::move(target);
    if (auto result = app.coverLoads->take()) {
        app.coverLoads->invalidate();
        app.folderCoverReady = true;
        const auto align = result->rightAlign ? crystune::paint::BitmapCropAlign::RightCenter
                                              : crystune::paint::BitmapCropAlign::Center;
        const float scale = app.dpiScale > 0.1f ? app.dpiScale : 1.0f;
        if (app.device.hwndRt && applyCoverBuffers(app, result->buffers, align, scale)) {
            notifyCoverVisualChanged(app);
        } else {
            app.folderCover = std::move(*result);
            app.coverBitmap.Reset();
        }
    }
}

void ensureCoverBitmap(App& app) {
    if (!app.coverStale || !app.device.hwndRt) return;

    const float scale = app.dpiScale > 0.1f ? app.dpiScale : 1.0f;
    const uint32_t maxDisplayPx = coverDecodeMaxPx(app);
    // start() clears metadata before open finishes — keep showing the previous cover.
    const auto state = app.player.state();
    if (state == WasapiPlayer::State::Starting ||
        (!app.player.sampleRate() && state != WasapiPlayer::State::Stopped)) {
        return;
    }

    const std::wstring empty;
    const auto& path = app.playlist.empty() ? empty : currentItem(app).path;
    if (!sameCover(app, path, maxDisplayPx)) {
        app.coverLoads->invalidate();
        app.coverTarget = CoverTarget{path, app.metadata.artwork, maxDisplayPx};
        app.folderCoverReady = false;
        app.folderCover = {};
    } else if (app.folderCoverReady && app.coverBitmap) {
        // A warm start already uploaded the exact bitmap for this track and DPI.
        app.coverStale = false;
        return;
    }
    const auto& target = *app.coverTarget;
    if (auto result = app.coverLoads->take()) {
        app.folderCover = std::move(*result);
        app.folderCoverReady = true;
    }
    if ((!target.path.empty() || target.embedded) && !app.folderCoverReady) {
        if (!app.coverLoads->matches(target)) loadCover(app.coverLoads, target);
        return;
    }
    const auto align = app.folderCover.rightAlign
                           ? crystune::paint::BitmapCropAlign::RightCenter
                           : crystune::paint::BitmapCropAlign::Center;
    if (applyCoverBuffers(app, app.folderCover.buffers, align, scale)) {
        app.folderCover.buffers = {};
        notifyCoverVisualChanged(app);
        return;
    }

    // New track is loaded and has neither embedded nor folder art.
    app.folderCover.buffers = {};
    app.coverBitmap.Reset();
    app.coverBackdropBitmap.Reset();
    app.coverBackdropLight = false;
    app.coverBackdropScrimExtra = 0.0f;
    app.coverCropAlign = crystune::paint::BitmapCropAlign::Center;
    app.coverStale = false;
    notifyCoverVisualChanged(app);
}

// The output worker owns the playback boundary. The UI only adopts a
// committed successor once, without opening it or advancing the order twice.
void syncHandoff(App& app) {
    if (!app.prepared || !app.prepared->handoff ||
        app.player.transitionId() != app.prepared->handoff) return;
    auto result = std::move(app.prepared);
    crystune::ui::discardInBackground(app.prefetch->invalidate());
    if (result->index >= app.playlist.size() ||
        app.playlist[result->index].path != result->path || !app.order.select(result->index)) return;
    app.selectedQueueIndex = static_cast<int>(result->index);
    app.openPlaybackPath = result->path;
    app.handledEnd = false;
    app.handledOpenError = false;
    app.failedTracks = 0;
    app.nextDeviceRetryTick = 0;
    app.cueDisplayDirty = true;
    adoptCover(app, result->path, app.player.metadata().artwork);
    ensureCurrentVisible(app);
    markSettingsDirty(app);
}

// Serialize a queue edit with the worker's final handoff. If audio has
// already crossed the boundary, edit the queue relative to the new track.
void withdrawHandoff(App& app) {
    if (!app.prepared || !app.prepared->handoff) return;
    const auto id = app.player.withdrawNext(app.prepared->warm);
    if (id == app.prepared->handoff) syncHandoff(app);
    else app.prepared->handoff = 0;
}

void invalidatePrefetch(App& app) {
    withdrawHandoff(app);
    app.nextCover->invalidate();
    crystune::ui::discardInBackground(std::move(app.prepared));
    crystune::ui::discardInBackground(app.prefetch->invalidate());
}

void clearOpenPlayback(App& app) {
    app.openPlaybackPath.clear();
    app.coverLoads->invalidate();
    app.coverTarget.reset();
    app.coverStale = true;
}

void stopPlayback(App& app) {
    invalidatePrefetch(app);
    app.player.stop();
    clearOpenPlayback(app);
}

// The decoder is already playing the next contiguous CUE range when a UI
// tick observes its boundary. Re-seeking would replay the elapsed samples.
// Catch up over short ranges without touching the device or the cover.
void advanceContiguousCue(App& app) {
    if (app.playlist.empty() || app.repeat == RepeatMode::One || app.playFlushPosted ||
        app.handledEnd || app.player.seekPending()) return;
    const auto position = app.player.positionMs();
    size_t index = 0;
    bool changed = false;
    while (app.order.peekNext(index, app.repeat == RepeatMode::All)) {
        const auto& current = currentItem(app);
        const auto& next = app.playlist[index];
        if (!current.cue || !next.cue || current.path != app.openPlaybackPath ||
            current.path != next.path || current.endMs <= current.startMs ||
            current.endMs != next.startMs || position < current.endMs) break;
        app.order.move(1, true);
        changed = true;
    }
    if (changed) {
        app.selectedQueueIndex = static_cast<int>(app.order.current());
        app.cueDisplayDirty = true;
        app.failedTracks = 0;
        ensureCurrentVisible(app);
        markSettingsDirty(app);
    }
}

// Manual CUE switches and non-contiguous ranges still seek in the open file.
bool tryPlayBySeekInOpenFile(App& app, const PlaylistItem& item) {
    if (item.path.empty() || app.openPlaybackPath.empty()) return false;
    if (app.openPlaybackPath != item.path) return false;
    const auto state = app.player.state();
    if (state != WasapiPlayer::State::Playing && state != WasapiPlayer::State::Paused) {
        return false;
    }
    if (!app.player.seek(item.startMs)) return false;
    app.handledEnd = false;
    app.handledOpenError = false;
    app.nextDeviceRetryTick = 0;
    if (app.player.wantPaused()) app.player.setPaused(false);
    // A CUE switch changes the logical track without a decoder metadata revision.
    // Coalesce SMTC work into the next UI tick even on rapid queue clicks.
    updateWindowTitle(app);
    app.cueDisplayDirty = true;
    return true;
}

void beginColdOrWarmPlay(App& app, const PlaylistItem& item) {
    auto ready = app.prepared ? std::move(app.prepared) : app.prefetch->take();
    app.openPlaybackPath = item.path;
    if (ready && ready->path == item.path && ready->startMs == item.startMs &&
        ready->warm.usable()) {
        auto artwork = ready->warm.metadata.artwork;
        app.player.start(utf8(item.path), &ready->warm);
        adoptCover(app, item.path, artwork);
        app.prefetch->invalidate();
    } else {
        crystune::ui::discardInBackground(std::move(ready));
        invalidatePrefetch(app);
        app.coverLoads->invalidate();
        app.coverTarget.reset();
        app.folderCoverReady = false;
        app.coverStale = true;
        app.player.start(utf8(item.path));
        if (item.startMs) app.player.seek(item.startMs);
    }
}

void tickPrefetch(App& app) {
    if (!app.prefetchNextTrack || app.playlist.empty() || app.playFlushPosted || app.prepared ||
        !app.player.sampleRate()) return;
    if (app.repeat == RepeatMode::One) return;
    const auto state = app.player.state();
    if (state != WasapiPlayer::State::Playing && state != WasapiPlayer::State::Paused) return;

    const uint64_t duration = trackDurationMs(app);
    const uint64_t position = trackPositionMs(app);
    // Short songs need enough lead time for the audio already buffered
    // by the device. Keep the existing 90% threshold on longer tracks.
    if (duration == 0 || (position < duration - duration / 10 &&
                          duration - position > 1500)) return;

    size_t nextIndex = SIZE_MAX;
    if (!app.order.peekNext(nextIndex, app.repeat == RepeatMode::All)) return;
    if (nextIndex >= app.playlist.size()) return;

    const auto& current = currentItem(app);
    const auto& next = app.playlist[nextIndex];
    // Same-file CUE siblings already have the open decoder they need.
    if (next.path == current.path && (current.cue || next.cue)) return;

    PrefetchTarget target{app.order.current(), current.path, current.startMs,
                          nextIndex, next.path, next.startMs, next.endMs};
    const uint64_t trackLen =
        (next.endMs > next.startMs) ? (next.endMs - next.startMs) : UINT64_MAX;
    const uint64_t primeMs = trackLen == UINT64_MAX ? 10'000ull : std::min<uint64_t>(10'000ull, trackLen);
    const auto prefetch = app.prefetch;
    if (prefetch->matches(target)) {
        auto ready = prefetch->take();
        if (!ready) return;
        ready->index = nextIndex;
        CoverTarget cover{next.path, ready->warm.metadata.artwork, coverDecodeMaxPx(app)};
        // A CUE item is a range, not a full-file decoder EOF. Retain its
        // seek-based path and the normal warm start for incompatible formats.
        if (!current.cue && !next.cue && !current.startMs && !current.endMs &&
            !next.startMs && !next.endMs && ready->warm.usable()) {
            const uint64_t token = prefetch->generationToken().load();
            if (app.player.queueNext(token, utf8(next.path), ready->warm)) {
                ready->handoff = token;
            }
        }
        app.prepared = std::move(ready);
        loadCover(app.nextCover, cover);
        return;
    }
    crystune::ui::startAsyncOnce(prefetch, std::move(target),
        [prefetch, path = next.path, startMs = next.startMs, primeMs](uint64_t generation) {
            PrefetchResult result;
            result.path = path;
            result.startMs = startMs;
            WasapiPlayer::prepareWarmOpen(utf8(path), startMs, primeMs, result.warm,
                                          &prefetch->generationToken(), generation);
            return result;
        });
}

enum class PlayTrigger { Normal, QueueClick, SkipFailed };

void playCurrent(App& app, PlayTrigger trigger = PlayTrigger::Normal) {
    if (app.playlist.empty()) return;
    withdrawHandoff(app);
    if (trigger != PlayTrigger::SkipFailed) app.failedTracks = 0;
    app.handledEnd = false;
    app.handledOpenError = false;
    app.nextDeviceRetryTick = 0;
    // Selection / title chrome first. Skip sync UpdateWindow when more clicks are already
    // queued so a burst of playlist taps paints once for the latest row.
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress, true);
    const auto& item = currentItem(app);
    if (tryPlayBySeekInOpenFile(app, item)) {
        invalidatePrefetch(app);
        return;
    }
    if (trigger != PlayTrigger::QueueClick) {
        beginColdOrWarmPlay(app, item);
        return;
    }
    // Keep a matching opening across the posted flush. A later click can
    // still change the selection before any new audio session starts.
    if (app.prepared &&
        (app.prepared->path != item.path || app.prepared->startMs != item.startMs)) {
        invalidatePrefetch(app);
    }
    ++app.playFlushGeneration;
    if (!app.playFlushPosted && app.hwnd) {
        app.playFlushPosted = true;
        PostMessageW(app.hwnd, kPlayFlushMessage, 0, 0);
    }
}

void flushPendingPlay(App& app) {
    app.playFlushPosted = false;
    if (app.playlist.empty()) return;
    const uint64_t generation = app.playFlushGeneration;
    const auto& item = currentItem(app);
    if (!tryPlayBySeekInOpenFile(app, item)) {
        beginColdOrWarmPlay(app, item);
    }
    if (generation != app.playFlushGeneration && !app.playFlushPosted && app.hwnd) {
        app.playFlushPosted = true;
        PostMessageW(app.hwnd, kPlayFlushMessage, 0, 0);
    }
}

void clampQueueScroll(App& app) {
    const size_t visible = currentLayout(app).visibleQueueRows;
    if (app.playlist.size() <= visible) {
        app.queueScroll = 0;
        return;
    }
    const size_t maxScroll = app.playlist.size() - visible;
    if (app.queueScroll > maxScroll) app.queueScroll = maxScroll;
}

void ensureCurrentVisible(App& app) {
    if (app.playlist.empty()) {
        app.queueScroll = 0;
        return;
    }
    const size_t visible = currentLayout(app).visibleQueueRows;
    const size_t current = app.order.current();
    if (current < app.queueScroll) app.queueScroll = current;
    else if (current >= app.queueScroll + visible) {
        app.queueScroll = current - visible + 1;
    }
    clampQueueScroll(app);
}

float uiScaleFor(HWND hwnd, bool queueVisible);

SIZE windowSizeForLogicalClient(DWORD /*style*/, DWORD /*exStyle*/, int logicalWidth,
                                int logicalHeight, UINT dpi) {
    // 主窗 / 设置窗 / 关于窗在 WM_NCCALCSIZE 中清零非客户区以沿用原生 DWM 阴影与圆角，
    // 窗口总像素尺寸即精确等于逻辑客户区按 DPI 缩放后的像素尺寸。
    return {
        crystune::ui::scaleLogicalPixel(logicalWidth, dpi),
        crystune::ui::scaleLogicalPixel(logicalHeight, dpi),
    };
}

void resizeForDpi(HWND hwnd, int logicalWidth, int logicalHeight, UINT dpi,
                  const RECT* suggested = nullptr) {
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
    const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
    const SIZE size = windowSizeForLogicalClient(style, exStyle, logicalWidth,
                                                 logicalHeight, dpi);
    RECT current{};
    GetWindowRect(hwnd, &current);
    const int x = suggested ? suggested->left : current.left;
    const int y = suggested ? suggested->top : current.top;
    SetWindowPos(hwnd, nullptr, x, y, size.cx, size.cy,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

void syncWindowTopmost(App& app) {
    if (!app.hwnd) return;
    SetWindowPos(app.hwnd, (app.miniMode && app.miniPinned) ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void syncMainWindowSize(App& app, bool clampToWorkArea = true) {
    if (!app.hwnd) return;
    const UiLayout layout = currentLayout(app);
    const UINT dpi = GetDpiForWindow(app.hwnd);
    app.dpiScale = crystune::ui::scaleForDpi(dpi);
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(app.hwnd, GWL_STYLE));
    const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(app.hwnd, GWL_EXSTYLE));
    const SIZE size = windowSizeForLogicalClient(style, exStyle, static_cast<int>(layout.windowW),
                                                 static_cast<int>(layout.windowH), dpi);
    RECT current{};
    GetWindowRect(app.hwnd, &current);
    int x = current.left;
    int y = current.top;
    if (clampToWorkArea) {
        HMONITOR monitor = MonitorFromWindow(app.hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{sizeof(info)};
        if (monitor && GetMonitorInfoW(monitor, &info)) {
            const int workLeft = static_cast<int>(info.rcWork.left);
            const int workTop = static_cast<int>(info.rcWork.top);
            const int workRight = static_cast<int>(info.rcWork.right);
            const int workBottom = static_cast<int>(info.rcWork.bottom);
            x = std::clamp(x, workLeft, std::max(workLeft, workRight - static_cast<int>(size.cx)));
            y = std::clamp(y, workTop, std::max(workTop, workBottom - static_cast<int>(size.cy)));
        }
    }
    SetWindowPos(app.hwnd, nullptr, x, y, size.cx, size.cy,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

void moveTrack(App& app, int delta) {
    withdrawHandoff(app);
    if (!app.order.move(delta, true)) return;
    app.selectedQueueIndex = static_cast<int>(app.order.current());
    ensureCurrentVisible(app);
    markSettingsDirty(app);
    playCurrent(app);
}

void handleSourceFailure(App& app) {
    if (app.handledOpenError || app.playlist.empty() || app.playFlushPosted ||
        !app.player.sourceFailed()) return;
    withdrawHandoff(app);
    app.handledOpenError = true;
    if (app.repeat == RepeatMode::One || currentItem(app).path.starts_with(L"\\\\")) return;
    // Keep the existing permutation while looking for a working item. Reshuffling
    // on wrap could retry an already failed track and skip an untried one.
    if (++app.failedTracks >= app.playlist.size() ||
        !app.order.move(1, app.repeat == RepeatMode::All)) {
        invalidateUi(app, crystune::paint::Repaint::Scene);
        return;
    }
    app.selectedQueueIndex = static_cast<int>(app.order.current());
    ensureCurrentVisible(app);
    playCurrent(app, PlayTrigger::SkipFailed);
}

void filterPlayableItems(std::vector<PlaylistItem>& items) {
    items.erase(std::remove_if(items.begin(), items.end(), [](const PlaylistItem& item) {
        return item.path.empty();
    }), items.end());
}

void replacePlaylist(App& app, std::vector<PlaylistItem> items, bool autoplay = true,
                     PlaylistSource source = PlaylistSource::Import) {
    filterPlayableItems(items);
    if (items.empty()) return;
    invalidatePrefetch(app);
    clearOpenPlayback(app);
    app.playlist = std::move(items);
    app.failedTracks = 0;
    app.order.reset(app.playlist.size());
    app.queueScroll = 0;
    app.selectedQueueIndex = 0;
    if (source != PlaylistSource::SavedQueue) markPlaylistDirty(app);
    markSettingsDirty(app);
    if (autoplay) playCurrent(app);
    else invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
}

void restorePlaylistIndex(App& app, size_t index) {
    if (app.playlist.empty()) return;
    const size_t clamped = std::min(index, app.playlist.size() - 1);
    app.order.select(clamped);
    app.selectedQueueIndex = static_cast<int>(clamped);
    ensureCurrentVisible(app);
    markSettingsDirty(app);
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
}

void applyStartupQueueVisibility(App& app) {
    const bool wantQueue = app.playlist.size() > 1;
    if (app.miniMode) {
        app.queueVisible = wantQueue;
        return;
    }
    setQueueVisible(app, wantQueue);
}

void replacePlaylist(App& app, std::vector<std::wstring> files, bool autoplay = true) {
    replacePlaylist(app, makePlaylistItems(std::move(files)), autoplay);
}

void appendPlaylist(App& app, std::vector<PlaylistItem> items, bool autoplay = true) {
    filterPlayableItems(items);
    if (items.empty()) return;
    invalidatePrefetch(app);
    if (app.playlist.empty()) {
        replacePlaylist(app, std::move(items), autoplay);
        return;
    }
    const size_t current = app.order.current();
    app.playlist.insert(app.playlist.end(),
                        std::make_move_iterator(items.begin()),
                        std::make_move_iterator(items.end()));
    app.order.reset(app.playlist.size());
    app.order.select(current);
    app.selectedQueueIndex = static_cast<int>(current);
    ensureCurrentVisible(app);
    markPlaylistDirty(app);
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
}

void appendPlaylist(App& app, std::vector<std::wstring> files) {
    appendPlaylist(app, makePlaylistItems(std::move(files)));
}

void playQueueIndex(App& app, size_t index) {
    if (index >= app.playlist.size()) return;
    withdrawHandoff(app);
    if (!app.order.select(index)) return;
    app.selectedQueueIndex = static_cast<int>(index);
    ensureCurrentVisible(app);
    markSettingsDirty(app);
    playCurrent(app, PlayTrigger::QueueClick);
}

void revealQueueItemInExplorer(const App& app, size_t index) {
    if (index >= app.playlist.size()) return;
    std::wstring path = app.playlist[index].path;
    if (path.empty() || isDisallowedUriOrShellPath(path) || !isLocalDrivePath(path)) return;

    try {
        std::thread([path = std::move(path)] {
            const WorkerComApartment apartment;
            std::error_code ec;
            if (!std::filesystem::exists(path, ec) || ec) return;
            PIDLIST_ABSOLUTE pidl = nullptr;
            SFGAOF attrs = 0;
            if (SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, &attrs)) && pidl) {
                SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
                CoTaskMemFree(pidl);
            }
        }).detach();
    } catch (...) {
    }
}

void removeQueueIndex(App& app, size_t index) {
    if (index >= app.playlist.size()) return;
    invalidatePrefetch(app);
    const size_t current = app.order.current();
    const bool removingCurrent = index == current;
    app.playlist.erase(app.playlist.begin() + static_cast<std::ptrdiff_t>(index));
    if (app.playlist.empty()) {
        stopPlayback(app);
        app.order.reset(0);
        app.selectedQueueIndex = -1;
        app.queueScroll = 0;
        markPlaylistDirty(app);
        invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
        return;
    }

    size_t nextCurrent = current;
    if (removingCurrent) nextCurrent = std::min(index, app.playlist.size() - 1);
    else if (index < current) nextCurrent = current - 1;
    app.order.reset(app.playlist.size());
    app.order.select(nextCurrent);
    app.selectedQueueIndex = static_cast<int>(
        std::min<size_t>(index, app.playlist.size() - 1));
    ensureCurrentVisible(app);
    markPlaylistDirty(app);
    if (removingCurrent) playCurrent(app);
    else invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
}

void moveQueueIndex(App& app, size_t index, int delta) {
    if (index >= app.playlist.size() || delta == 0) return;
    invalidatePrefetch(app);
    const int64_t targetSigned = static_cast<int64_t>(index) + delta;
    if (targetSigned < 0 || targetSigned >= static_cast<int64_t>(app.playlist.size())) return;
    const size_t target = static_cast<size_t>(targetSigned);
    const size_t current = app.order.current();
    std::swap(app.playlist[index], app.playlist[target]);
    size_t nextCurrent = current;
    if (current == index) nextCurrent = target;
    else if (current == target) nextCurrent = index;
    app.order.reset(app.playlist.size());
    app.order.select(nextCurrent);
    app.selectedQueueIndex = static_cast<int>(target);
    const size_t visible = currentLayout(app).visibleQueueRows;
    if (target < app.queueScroll) app.queueScroll = target;
    if (target >= app.queueScroll + visible) {
        app.queueScroll = target - visible + 1;
    }
    markPlaylistDirty(app);
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
}

void moveQueueIndexTo(App& app, size_t index, size_t target) {
    if (index >= app.playlist.size() || target >= app.playlist.size() || index == target) return;
    invalidatePrefetch(app);
    const size_t current = app.order.current();
    auto item = std::move(app.playlist[index]);
    app.playlist.erase(app.playlist.begin() + static_cast<std::ptrdiff_t>(index));
    app.playlist.insert(app.playlist.begin() + static_cast<std::ptrdiff_t>(target),
                        std::move(item));

    size_t nextCurrent = current;
    if (current == index) nextCurrent = target;
    else if (index < current && current <= target) nextCurrent = current - 1;
    else if (target <= current && current < index) nextCurrent = current + 1;
    app.order.reset(app.playlist.size());
    app.order.select(nextCurrent);
    app.selectedQueueIndex = static_cast<int>(target);
    app.dragQueueIndex = static_cast<int>(target);
    const size_t visible = currentLayout(app).visibleQueueRows;
    if (target < app.queueScroll) app.queueScroll = target;
    if (target >= app.queueScroll + visible) {
        app.queueScroll = target - visible + 1;
    }
    markPlaylistDirty(app);
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
}

void snapQueueHoverAnimations(App& app);

void setQueueVisible(App& app, bool visible) {
    if (app.queueVisible == visible) return;
    app.queueVisible = visible;
    if (app.miniMode) return;
    if (visible) ensureCurrentVisible(app);
    snapQueueHoverAnimations(app);
    if (!app.hwnd) return;
    syncMainWindowSize(app);
    ensureAnimTimer(app);
    invalidateUi(app, crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
                          crystune::paint::Repaint::Progress,
                 true);
}

void setMiniMode(App& app, bool mini) {
    if (app.miniMode == mini) return;
    app.miniMode = mini;
    app.pressQueueIndex = -1;
    app.dragQueueIndex = -1;
    app.hoverQueueIndex = -1;
    app.hoverQueueAction = QueueRowAction::None;
    app.hoverChapterIndex = -1;
    app.hoverInChapterZone = false;
    app.hover = Hit::None;
    if (mini && (app.drag == DragTarget::QueueRow || app.drag == DragTarget::QueueScroll ||
                 app.drag == DragTarget::Volume)) {
        app.drag = DragTarget::None;
        ReleaseCapture();
    }
    if (mini) {
        app.animChapterExpand.snap(0.0f);
        app.animVolumeGlow.snap(0.0f);
        app.animChapterPrevHover.snap(0.0f);
        app.animChapterNextHover.snap(0.0f);
    } else if (app.queueVisible) {
        ensureCurrentVisible(app);
    } else {
        clampQueueScroll(app);
    }
    snapQueueHoverAnimations(app);
    for (size_t i = 0; i < kHitCount; ++i) app.animHitHover[i].snap(0.0f);
    markSettingsDirty(app);
    if (app.hwnd) {
        syncMainWindowSize(app);
        syncWindowTopmost(app);
        ensureAnimTimer(app);
        invalidateUi(app, crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
                              crystune::paint::Repaint::Progress,
                     true);
    }
}

void setMiniPinned(App& app, bool pinned) {
    if (app.miniPinned == pinned) return;
    app.miniPinned = pinned;
    markSettingsDirty(app);
    if (app.hwnd) {
        syncWindowTopmost(app);
        ensureAnimTimer(app);
        invalidateUi(app, crystune::paint::Repaint::Scene, true);
    }
}

// 变体索引 -> 图标资源 ID（A..F => 1..6；ID 1 是默认变体 A）
constexpr int kAppIconResourceIds[kAppIconVariantCount] = {1, 2, 3, 4, 5, 6};

int appIconResourceId(uint32_t variant) {
    return kAppIconResourceIds[variant < kAppIconVariantCount ? variant
                                                             : kDefaultAppIconVariant];
}

// 先卸掉窗口 / 托盘上仍持有的私有 HICON，再 DestroyIcon，避免多 HWND 共用
// 同一句柄时关设置/关于窗或切换变体导致双重释放、任务栏图标错乱。
void clearAppIconsFromWindows(App& app) {
    const HWND windows[] = {app.hwnd, app.settingsHwnd, app.aboutHwnd};
    for (HWND window : windows) {
        if (!window) continue;
        SendMessageW(window, WM_SETICON, ICON_BIG, 0);
        SendMessageW(window, WM_SETICON, ICON_SMALL, 0);
    }
    if (app.trayIconAdded && app.hwnd) {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = app.hwnd;
        data.uID = kTrayIconId;
        data.uFlags = NIF_ICON;
        data.hIcon = nullptr;
        Shell_NotifyIconW(NIM_MODIFY, &data);
    }
}

void releaseAppIcons(App& app) {
    clearAppIconsFromWindows(app);
    if (app.appIconBig) DestroyIcon(app.appIconBig);
    if (app.appIconSmall) DestroyIcon(app.appIconSmall);
    if (app.appIconTray) DestroyIcon(app.appIconTray);
    app.appIconBig = nullptr;
    app.appIconSmall = nullptr;
    app.appIconTray = nullptr;
}

// 按尺寸从嵌入资源加载当前变体图标；LoadImage 返回的是私有副本，统一由
// releaseAppIcons 销毁。加载失败时回退到默认图标（资源 1）。
void reloadAppIcons(App& app) {
    releaseAppIcons(app);
    HINSTANCE instance = GetModuleHandleW(nullptr);
    const wchar_t* id = MAKEINTRESOURCEW(appIconResourceId(app.appIconVariant));
    app.appIconBig = static_cast<HICON>(LoadImageW(instance, id, IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    app.appIconSmall = static_cast<HICON>(LoadImageW(instance, id, IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    app.appIconTray = static_cast<HICON>(LoadImageW(instance, id, IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (!app.appIconBig) {
        app.appIconBig = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1),
            IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
            LR_DEFAULTCOLOR));
    }
    if (!app.appIconSmall) {
        app.appIconSmall = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1),
            IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
            LR_DEFAULTCOLOR));
    }
    if (!app.appIconTray) {
        app.appIconTray = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1),
            IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
            LR_DEFAULTCOLOR));
    }
}

// 主窗口 / 设置 / 关于窗口与托盘立即切换到当前变体图标；任务栏跟随窗口图标。
void applyAppIconToWindows(App& app) {
    if (!app.appIconBig) return;
    const HICON smallIcon = app.appIconSmall ? app.appIconSmall : app.appIconBig;
    const HWND windows[] = {app.hwnd, app.settingsHwnd, app.aboutHwnd};
    for (HWND window : windows) {
        if (!window) continue;
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(app.appIconBig));
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
    }
    if (app.trayIconAdded && app.hwnd) {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = app.hwnd;
        data.uID = kTrayIconId;
        data.uFlags = NIF_ICON;
        data.hIcon = app.appIconTray ? app.appIconTray : smallIcon;
        Shell_NotifyIconW(NIM_MODIFY, &data);
    }
}

void ensureTrayIcon(App& app) {
    if (!app.hwnd || app.trayIconAdded) return;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = app.hwnd;
    data.uID = kTrayIconId;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    data.uCallbackMessage = kTrayMessage;
    data.hIcon = app.appIconTray ? app.appIconTray
                                 : LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    wcsncpy_s(data.szTip, L"Crystune", _TRUNCATE);
    if (Shell_NotifyIconW(NIM_ADD, &data)) {
        app.trayIconAdded = true;
    }
}

void removeTrayIcon(App& app) {
    if (!app.hwnd || !app.trayIconAdded) return;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = app.hwnd;
    data.uID = kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &data);
    app.trayIconAdded = false;
}

void showAppFromTray(App& app) {
    if (!app.hwnd) return;
    ShowWindow(app.hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(app.hwnd);
}

void hideAppToTray(App& app) {
    if (!app.hwnd) return;
    ensureTrayIcon(app);
    if (app.settingsHwnd) DestroyWindow(app.settingsHwnd);
    if (app.aboutHwnd) DestroyWindow(app.aboutHwnd);
    ShowWindow(app.hwnd, SW_HIDE);
}

void requestAppQuit(App& app) {
    app.forceQuit = true;
    if (app.hwnd) PostMessageW(app.hwnd, WM_CLOSE, 0, 0);
}

void releaseSingleInstanceMutex(App& app) {
    if (!app.singleInstanceMutex) return;
    ReleaseMutex(app.singleInstanceMutex);
    CloseHandle(app.singleInstanceMutex);
    app.singleInstanceMutex = nullptr;
}

bool acquireSingleInstanceMutex(App& app) {
    if (app.singleInstanceMutex) return true;
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kSingleInstanceMutexName);
    if (!mutex) return false;
    const DWORD wait = WaitForSingleObject(mutex, 0);
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) {
        app.singleInstanceMutex = mutex;
        return true;
    }
    CloseHandle(mutex);
    return false;
}

std::vector<std::wstring> unpackCopyDataPaths(const COPYDATASTRUCT& cds) {
    std::vector<std::wstring> files;
    if (!cds.lpData || cds.cbData < sizeof(wchar_t) || cds.cbData > kMaxCopyDataBytes) {
        return files;
    }
    const auto* data = static_cast<const wchar_t*>(cds.lpData);
    const size_t chars = cds.cbData / sizeof(wchar_t);
    size_t i = 0;
    while (i < chars && files.size() < kMaxCopyDataPaths) {
        if (data[i] == L'\0') break;
        const wchar_t* start = data + i;
        size_t len = 0;
        while (i + len < chars && start[len] != L'\0') ++len;
        if (len > 0) {
            std::wstring entry(start, len);
            if (!isDisallowedUriOrShellPath(entry)) files.push_back(std::move(entry));
        }
        i += len + 1;
    }
    return files;
}

bool forwardOpenFilesToExistingInstance(const std::vector<std::wstring>& files) {
    HWND existing = FindWindowW(kMainWindowClass, nullptr);
    if (!existing) return false;
    std::wstring packed;
    for (const auto& file : files) {
        packed.append(file);
        packed.push_back(L'\0');
    }
    wchar_t empty = L'\0';
    COPYDATASTRUCT cds{};
    cds.dwData = kCopyDataOpenFiles;
    if (packed.empty()) {
        cds.cbData = sizeof(wchar_t);
        cds.lpData = &empty;
    } else {
        cds.cbData = static_cast<DWORD>((packed.size() + 1) * sizeof(wchar_t));
        cds.lpData = packed.data();
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(existing, &pid);
    if (pid) AllowSetForegroundWindow(pid);
    DWORD_PTR result = 0;
    SendMessageTimeoutW(existing, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds),
                        SMTO_ABORTIFHUNG, 5000, &result);
    return true;
}

bool contains(const RectF& rect, float x, float y);

void queueRowActionRects(const UiLayout& layout, size_t visibleRow, RectF& moreBtn,
                         RectF& removeBtn) {
    const float rowX = layout.queueRowsArea.X;
    const float rowW = layout.queueRowsArea.Width;
    const float rowY = layout.queueRowsArea.Y + visibleRow * layout.queueRowHeight;
    removeBtn = RectF(rowX + rowW - 28.0f, rowY + 4.0f, 24.0f, 24.0f);
    moreBtn = RectF(rowX + rowW - 54.0f, rowY + 4.0f, 24.0f, 24.0f);
}

int queueIndexAt(const App& app, float x, float y) {
    const UiLayout layout = currentLayout(app);
    if (!layout.hasQueue || !contains(layout.queueRowsArea, x, y)) return -1;
    const size_t row = static_cast<size_t>((y - layout.queueRowsArea.Y) / layout.queueRowHeight);
    if (row >= layout.visibleQueueRows) return -1;
    const size_t index = app.queueScroll + row;
    return index < app.playlist.size() ? static_cast<int>(index) : -1;
}

QueueRowAction queueRowActionAt(const App& app, int index, float x, float y) {
    if (index < 0 || index != app.hoverQueueIndex || app.drag == DragTarget::QueueRow) {
        return QueueRowAction::None;
    }
    const UiLayout layout = currentLayout(app);
    if (!layout.hasQueue || static_cast<size_t>(index) < app.queueScroll) {
        return QueueRowAction::None;
    }
    const size_t visibleRow = static_cast<size_t>(index) - app.queueScroll;
    if (visibleRow >= layout.visibleQueueRows) return QueueRowAction::None;
    RectF moreBtn{};
    RectF removeBtn{};
    queueRowActionRects(layout, visibleRow, moreBtn, removeBtn);
    if (contains(removeBtn, x, y)) return QueueRowAction::Remove;
    if (contains(moreBtn, x, y)) return QueueRowAction::More;
    return QueueRowAction::None;
}

std::wstring trim(std::wstring text) {
    const auto first = text.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return {};
    const auto last = text.find_last_not_of(L" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::wstring upper(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(), ::towupper);
    return text;
}

std::wstring quotedCueValue(const std::wstring& text) {
    const auto start = text.find(L'"');
    if (start == std::wstring::npos) return {};
    std::wstring value;
    for (size_t i = start + 1; i < text.size(); ++i) {
        const wchar_t ch = text[i];
        // Preserve literal Windows path separators, including a leading UNC pair.
        if (ch == L'\\' && i + 1 < text.size() && text[i + 1] == L'"') {
            value.push_back(text[++i]);
        } else if (ch == L'"') {
            return value;
        } else {
            value.push_back(ch);
        }
    }
    return {};
}

bool parseCueTime(const std::wstring& text, uint64_t& milliseconds) {
    int minutes = 0;
    int seconds = 0;
    int frames = 0;
    if (swscanf_s(text.c_str(), L"%d:%d:%d", &minutes, &seconds, &frames) != 3) return false;
    if (minutes < 0 || seconds < 0 || seconds >= 60 || frames < 0 || frames >= 75) return false;
    milliseconds = static_cast<uint64_t>(minutes) * 60'000ull +
                   static_cast<uint64_t>(seconds) * 1000ull +
                   static_cast<uint64_t>(frames) * 1000ull / 75ull;
    return true;
}

std::vector<PlaylistItem> readCueFile(
    const std::filesystem::path& cuePath,
    UiLanguage language = UiLanguage::Chinese,
    bool asPlaylist = false) {
    std::error_code ec;
    const auto fileSize = std::filesystem::file_size(cuePath, ec);
    if (ec || fileSize > kMaxPlaylistFileBytes) return {};
    std::ifstream input(cuePath, std::ios::binary);
    if (!input) return {};
    std::vector<PlaylistItem> items;
    std::wstring albumArtist;
    std::wstring albumTitle;
    std::wstring currentFile;
    int currentTrack = -1;
    bool firstLine = true;
    std::string raw;
    while (std::getline(input, raw)) {
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        if (firstLine) {
            firstLine = false;
            if (raw.size() >= 3 &&
                static_cast<unsigned char>(raw[0]) == 0xEF &&
                static_cast<unsigned char>(raw[1]) == 0xBB &&
                static_cast<unsigned char>(raw[2]) == 0xBF) {
                raw.erase(0, 3);
            }
        }
        std::wstring line = wide(raw);
        if (line.empty() && !raw.empty()) line = wideAnsi(raw);
        line = trim(line);
        if (!line.empty() && line.front() == L'\uFEFF') line = trim(line.substr(1));
        if (line.empty()) continue;
        const std::wstring command = upper(line.substr(0, line.find_first_of(L" \t")));
        if (command == L"FILE") {
            currentTrack = -1;
            currentFile.clear();
            const std::wstring fileName = quotedCueValue(line);
            if (!fileName.empty() && !isDisallowedUriOrShellPath(fileName)) {
                std::filesystem::path audioPath = fileName;
                if (audioPath.is_relative()) audioPath = cuePath.parent_path() / audioPath;
                currentFile = audioPath.lexically_normal().wstring();
            }
        } else if (command == L"TRACK") {
            currentTrack = -1;
            if (currentFile.empty() || items.size() >= kMaxExpandedPlaylistItems) continue;
            PlaylistItem item;
            item.path = currentFile;
            item.artist = albumArtist;
            item.cue = true;
            items.push_back(std::move(item));
            currentTrack = static_cast<int>(items.size()) - 1;
        } else if (command == L"TITLE") {
            const std::wstring title = quotedCueValue(line);
            if (currentTrack >= 0) items[static_cast<size_t>(currentTrack)].title = title;
            else albumTitle = title;
        } else if (command == L"PERFORMER") {
            const std::wstring performer = quotedCueValue(line);
            if (currentTrack >= 0) items[static_cast<size_t>(currentTrack)].artist = performer;
            else albumArtist = performer;
        } else if (command == L"INDEX" && currentTrack >= 0) {
            std::wistringstream stream(line);
            std::wstring ignored;
            int index = 0;
            std::wstring time;
            stream >> ignored >> index >> time;
            uint64_t start = 0;
            if (index == 1 && parseCueTime(time, start)) {
                auto& item = items[static_cast<size_t>(currentTrack)];
                item.startMs = start;
                if (items.size() >= 2) {
                    auto& previous = items[items.size() - 2];
                    if (previous.path == item.path && previous.endMs == 0 &&
                        start > previous.startMs) {
                        previous.endMs = start;
                    }
                }
            }
        }
    }
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].title.empty()) {
            items[i].title = std::wstring(language == UiLanguage::Chinese
                                              ? L"音轨 "
                                              : L"Track ") +
                             std::to_wstring(i + 1);
        }
    }
    if (asPlaylist) {
        filterPlayableItems(items);
        return items;
    }

    std::vector<PlaylistItem> albums;
    for (size_t i = 0; i < items.size();) {
        size_t j = i + 1;
        while (j < items.size() && items[j].path == items[i].path) ++j;
        PlaylistItem album;
        album.path = items[i].path;
        album.artist = albumArtist.empty() ? items[i].artist : albumArtist;
        album.title = albumTitle.empty()
                          ? std::filesystem::path(album.path).stem().wstring()
                          : albumTitle;
        album.cue = false;
        for (size_t k = i; k < j; ++k) {
            ChapterSegment chapter;
            chapter.startMs = items[k].startMs;
            chapter.endMs = items[k].endMs;
            if (chapter.endMs <= chapter.startMs && k + 1 < j) {
                chapter.endMs = items[k + 1].startMs;
            }
            chapter.title = items[k].title;
            chapter.named = !chapter.title.empty();
            album.externalChapters.push_back(std::move(chapter));
        }
        albums.push_back(std::move(album));
        i = j;
    }
    filterPlayableItems(albums);
    return albums;
}

std::wstring resolveShortcutTarget(const std::wstring& linkPath) {
    ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&link)))) {
        return {};
    }
    ComPtr<IPersistFile> persist;
    if (FAILED(link.As(&persist))) return {};
    if (FAILED(persist->Load(linkPath.c_str(), STGM_READ))) return {};
    wchar_t target[32768]{};
    if (FAILED(link->GetPath(target, static_cast<int>(std::size(target)), nullptr,
                             SLGP_RAWPATH)) ||
        target[0] == L'\0') {
        if (FAILED(link->GetPath(target, static_cast<int>(std::size(target)), nullptr, 0)) ||
            target[0] == L'\0') {
            return {};
        }
    }
    if (isDisallowedUriOrShellPath(target)) return {};
    return target;
}

std::wstring resolveInputPath(std::wstring path) {
    if (path.empty() || isDisallowedUriOrShellPath(path)) return {};
    if (upper(std::filesystem::path(path).extension().wstring()) != L".LNK") return path;
    std::wstring target = resolveShortcutTarget(path);
    if (isDisallowedUriOrShellPath(target)) return {};
    return target.empty() ? path : target;
}

bool isM3uExtension(const std::wstring& extension) {
    return extension == L".M3U" || extension == L".M3U8";
}

bool isCueExtension(const std::wstring& extension) {
    return extension == L".CUE";
}

bool pathEqualIgnoreCase(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

bool isInternalPlaylistPath(const std::wstring& path) {
    if (path.empty()) return true;
    const std::wstring normalized = std::filesystem::path(path).lexically_normal().wstring();
    return pathEqualIgnoreCase(normalized, lastPlaylistPath().lexically_normal().wstring()) ||
           pathEqualIgnoreCase(normalized, recentPlaylistsPath().lexically_normal().wstring());
}

void rememberRecentPlaylists(const std::vector<std::wstring>& opened) {
    std::vector<std::wstring> playlists;
    playlists.reserve(opened.size());
    for (const auto& raw : opened) {
        std::wstring path = resolveInputPath(raw);
        if (path.empty() || isInternalPlaylistPath(path)) continue;
        const std::wstring extension = upper(std::filesystem::path(path).extension().wstring());
        if (!isM3uExtension(extension)) continue;
        playlists.push_back(std::move(path));
    }
    if (playlists.empty()) return;

    std::vector<std::wstring> recent = playlistPaths(readPlaylistFile(recentPlaylistsPath()));
    for (auto it = playlists.rbegin(); it != playlists.rend(); ++it) {
        recent.erase(std::remove_if(recent.begin(), recent.end(),
                                    [&](const std::wstring& existing) {
                                        return pathEqualIgnoreCase(existing, *it);
                                    }),
                     recent.end());
        recent.insert(recent.begin(), *it);
    }
    if (recent.size() > 30) recent.resize(30);
    writePlaylistFile(recentPlaylistsPath(), makePlaylistItems(std::move(recent)));
}

void filterRecentPlaylistPaths(std::vector<std::wstring>& paths) {
    paths.erase(std::remove_if(paths.begin(), paths.end(),
                               [](const std::wstring& path) {
                                   if (path.empty() || isInternalPlaylistPath(path)) return true;
                                   const std::wstring extension =
                                       upper(std::filesystem::path(path).extension().wstring());
                                   if (!isM3uExtension(extension)) return true;
                                   std::error_code ec;
                                   return !std::filesystem::is_regular_file(path, ec) || ec;
                               }),
                paths.end());
}

constexpr int kMaxPlaylistNestingDepth = 2;

std::vector<PlaylistItem> expandInputFiles(UiLanguage language, bool cueAsPlaylist,
                                           std::vector<std::wstring> files,
                                           int depth = 0) {
    std::vector<PlaylistItem> items;
    auto appendLimited = [&](std::vector<PlaylistItem>&& chunk) {
        for (auto& item : chunk) {
            if (items.size() >= kMaxExpandedPlaylistItems) break;
            if (item.path.empty() || isDisallowedUriOrShellPath(item.path)) continue;
            items.push_back(std::move(item));
        }
    };
    for (auto& file : files) {
        if (items.size() >= kMaxExpandedPlaylistItems) break;
        if (file.empty() || isDisallowedUriOrShellPath(file)) continue;
        file = resolveInputPath(std::move(file));
        if (file.empty() || isDisallowedUriOrShellPath(file)) continue;
        const std::wstring extension = upper(std::filesystem::path(file).extension().wstring());
        if (isCueExtension(extension) && depth < kMaxPlaylistNestingDepth) {
            appendLimited(readCueFile(file, language, cueAsPlaylist));
            continue;
        }
        if (isM3uExtension(extension) && depth < kMaxPlaylistNestingDepth) {
            std::vector<PlaylistItem> playlistItems = readPlaylistFile(file);
            for (auto& entry : playlistItems) {
                if (items.size() >= kMaxExpandedPlaylistItems) break;
                if (entry.path.empty() || isDisallowedUriOrShellPath(entry.path)) continue;
                const std::wstring nestedExt =
                    upper(std::filesystem::path(entry.path).extension().wstring());
                if ((isM3uExtension(nestedExt) || isCueExtension(nestedExt)) &&
                    depth + 1 < kMaxPlaylistNestingDepth) {
                    appendLimited(
                        expandInputFiles(language, cueAsPlaylist, {entry.path}, depth + 1));
                } else {
                    items.push_back(std::move(entry));
                }
            }
            continue;
        }
        items.push_back(PlaylistItem{std::move(file)});
    }
    return items;
}

std::vector<PlaylistItem> expandInputFiles(const App& app,
                                           std::vector<std::wstring> files) {
    return expandInputFiles(app.language, app.cueAsPlaylist, std::move(files));
}

void startPlaylistLoad(App& app, PlaylistLoad load) {
    const uint64_t generation = ++app.playlistLoadGeneration;
    app.playlistLoading = true;
    app.restoringQueue = load.source == PlaylistSource::SavedQueue;
    crystune::ui::startAsyncOnce(app.playlistLoads, generation,
        [load = std::move(load), path = app.savedQueuePath, revision = app.playlistRevision]
        (uint64_t) mutable {
            const WorkerComApartment apartment;
            PlaylistLoadResult result{{}, load.replace, load.autoplay, load.source, revision};
            if (load.source == PlaylistSource::SavedQueue) {
                try {
                    auto saved = tryReadPlaylistFile(path, load.source);
                    if (saved) result.items = std::move(*saved);
                    else result.restoreFailed = true;
                } catch (...) {
                    result.restoreFailed = true;
                }
            } else {
                result.items = expandInputFiles(load.language, load.cueAsPlaylist,
                                               std::move(load.files));
            }
            return result;
        });
}

void queuePlaylistLoad(App& app, PlaylistLoad load) {
    // Appends wait until the previous batch has actually been consumed by the
    // UI. A replacement supersedes both queued and in-flight work immediately.
    if (load.replace) app.pendingAppends.clear();
    else if (app.playlistLoading) {
        app.pendingAppends.push_back(std::move(load));
        return;
    }
    startPlaylistLoad(app, std::move(load));
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress, true);
    updateWindowTitle(app);
}

void restoreLastPlaylist(App& app, bool autoplay) {
    // Do not replace unsaved edits with an older on-disk snapshot on Ctrl+L.
    if (app.playlistDirty) return;
    queuePlaylistLoad(app, PlaylistLoad{{}, app.language, app.cueAsPlaylist, true, autoplay,
                                         PlaylistSource::SavedQueue});
}

void queuePlaylistInputs(App& app, std::vector<std::wstring> files, bool replace,
                         bool autoplay, PlaylistSource source = PlaylistSource::Import) {
    if (!app.hwnd || app.shuttingDown || files.empty()) return;
    app.recentPlaylistLoads->invalidate();
    app.recentPlaylistsLoading = false;
    app.recentPlaylistIo.submit([files] {
        const WorkerComApartment apartment;
        rememberRecentPlaylists(files);
    });
    queuePlaylistLoad(app, PlaylistLoad{std::move(files), app.language, app.cueAsPlaylist,
                                         replace, autoplay, source});
}

void loadStartupPlaylist(App& app, std::vector<std::wstring> files) {
    if (files.empty() || !app.playlistReplaceMode) restoreLastPlaylist(app, false);
    if (files.empty()) return;
    // In append mode restore first, then play the file the user double-clicked.
    // Normal appends while already running leave the current track alone.
    queuePlaylistInputs(app, std::move(files), app.playlistReplaceMode, true,
                        app.playlistReplaceMode ? PlaylistSource::Import
                                                : PlaylistSource::StartupAppend);
}

void consumePlaylistLoad(App& app) {
    auto result = app.playlistLoads->take();
    if (!result) return;
    app.restoringQueue = false;
    app.playlistLoading = !app.pendingAppends.empty();
    if (app.playlistLoading) {
        auto next = std::move(app.pendingAppends.front());
        app.pendingAppends.pop_front();
        startPlaylistLoad(app, std::move(next));
    }
    const bool restore = result->source == PlaylistSource::SavedQueue;
    const bool superseded = restore && result->revision != app.playlistRevision;
    if (restore && !superseded) app.queueRestoreFailed = result->restoreFailed;
    if (result->items.empty() || superseded) {
        updateWindowTitle(app);
        invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
        return;
    }
    if (result->replace) {
        // A successful reload or an explicit replacement resumes autosave.
        // Appends alone never authorize discarding the unreadable snapshot.
        app.queueRestoreFailed = false;
        replacePlaylist(app, std::move(result->items), result->autoplay, result->source);
        if (result->source == PlaylistSource::SavedQueue && !result->autoplay) {
            restorePlaylistIndex(app, app.rememberedPlaylistIndex);
        }
    } else {
        const size_t previousSize = app.playlist.size();
        appendPlaylist(app, std::move(result->items), result->autoplay);
        if (result->source == PlaylistSource::StartupAppend && previousSize > 0 &&
            app.player.state() == WasapiPlayer::State::Stopped && app.order.select(previousSize)) {
            app.selectedQueueIndex = static_cast<int>(previousSize);
            ensureCurrentVisible(app);
            playCurrent(app);
        }
    }
    applyStartupQueueVisibility(app);
}

constexpr wchar_t kAudioFileFilter[] =
    L"*.mp1;*.mp2;*.mp3;*.mp4;*.m4a;*.aac;*.flac;*.wav;*.wave;*.ogg;*.oga;*.opus;*.aiff;*.aif;*.caf;"
    L"*.mka;*.mkv;*.webm;*.wma;*.asf;*.tta;*.wv;*.ape;*.mpc;*.mp+;*.mpp;*.m3u;*.m3u8;*.cue;*.lnk";

void openFiles(App& app, bool forceAppend) {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog)))) return;
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_ALLOWMULTISELECT);
    const COMDLG_FILTERSPEC filters[] = {
        {tr(app, L"音频、播放列表和 CUE", L"Audio, playlists, and CUE"), kAudioFileFilter},
        {tr(app, L"所有文件", L"All files"), L"*.*"},
    };
    dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
    dialog->SetTitle(tr(app, forceAppend ? L"添加到队列" : L"打开音乐",
                        forceAppend ? L"Add to queue" : L"Open music"));
    if (dialog->Show(app.hwnd) != S_OK) return;
    ComPtr<IShellItemArray> items;
    if (FAILED(dialog->GetResults(&items))) return;
    DWORD count = 0;
    items->GetCount(&count);
    std::vector<std::wstring> files;
    for (DWORD i = 0; i < count; ++i) {
        ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (SUCCEEDED(items->GetItemAt(i, &item)) &&
            SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            files.emplace_back(path);
            CoTaskMemFree(path);
        }
    }
    queuePlaylistInputs(app, std::move(files), forceAppend ? false : app.playlistReplaceMode, true);
}

void togglePlayPause(App& app) {
    if (app.playlist.empty()) {
        openFiles(app);
        return;
    }
    const auto state = app.player.state();
    if (state == WasapiPlayer::State::Stopped || state == WasapiPlayer::State::Ended ||
        state == WasapiPlayer::State::Error) {
        playCurrent(app);
        return;
    }
    app.player.setPaused(!app.player.wantPaused());
    ensureAnimTimer(app);
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress, true);
    requestMediaChromeSync(app);
}

void importPlaylist(App& app) {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog)))) return;
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    const COMDLG_FILTERSPEC filters[] = {
        {tr(app, L"播放列表和 CUE 文件", L"Playlist and CUE files"), L"*.m3u;*.m3u8;*.cue;*.lnk"},
        {tr(app, L"所有文件", L"All files"), L"*.*"},
    };
    dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
    dialog->SetTitle(tr(app, L"导入播放列表", L"Import playlist"));
    if (dialog->Show(app.hwnd) != S_OK) return;
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (SUCCEEDED(dialog->GetResult(&item)) &&
        SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        queuePlaylistInputs(app, {path}, app.playlistReplaceMode, true);
        CoTaskMemFree(path);
    }
}

bool startPlaylistExport(App& app, std::filesystem::path path) {
    if (app.shuttingDown || app.playlist.empty() || app.playlistExport.valid()) return false;
    try {
        // An export may target a disconnected network drive. The task owns
        // its snapshot, and destroying the UI never joins a blocked writer.
        std::packaged_task<bool()> task([path = std::move(path), items = app.playlist] {
            return writePlaylistFile(path, items);
        });
        auto result = task.get_future();
        std::thread(std::move(task)).detach();
        app.playlistExport = std::move(result);
        return true;
    } catch (...) {
        return false;
    }
}

void notifyExportFailed(const App& app) {
    MessageBoxW(app.hwnd, tr(app, L"无法导出播放列表，请检查目标文件夹和写入权限。",
                              L"Could not export the playlist. Check the destination and permissions."),
                L"Crystune", MB_OK | MB_ICONWARNING);
}

void consumePlaylistExport(App& app) {
    if (!app.playlistExport.valid() || app.playlistExport.wait_for(std::chrono::milliseconds(0)) !=
                                             std::future_status::ready) return;
    bool success = false;
    try {
        success = app.playlistExport.get();
    } catch (...) {
    }
    if (!success) notifyExportFailed(app);
}

void exportPlaylist(App& app) {
    if (app.playlist.empty() || app.playlistExport.valid()) return;
    ComPtr<IFileSaveDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog)))) return;
    const COMDLG_FILTERSPEC filters[] = {
        {tr(app, L"M3U8 播放列表", L"M3U8 playlist"), L"*.m3u8"},
        {tr(app, L"M3U 播放列表", L"M3U playlist"), L"*.m3u"},
    };
    dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
    dialog->SetDefaultExtension(L"m3u8");
    dialog->SetFileName(tr(app, L"Crystune 播放列表.m3u8", L"Crystune playlist.m3u8"));
    dialog->SetTitle(tr(app, L"导出播放列表", L"Export playlist"));
    if (dialog->Show(app.hwnd) != S_OK) return;
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (SUCCEEDED(dialog->GetResult(&item)) &&
        SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        const bool started = startPlaylistExport(app, path);
        CoTaskMemFree(path);
        if (!started && !app.shuttingDown) notifyExportFailed(app);
    }
}

void showLoadedRecentPlaylistsMenu(App& app, const std::vector<std::wstring>& recent,
                                   POINT point) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    const size_t count = std::min(recent.size(), kRecentMenuLimit);
    for (size_t index = 0; index < count; ++index) {
        const std::wstring label = recentLabel(recent[index], index);
        AppendMenuW(menu, MF_STRING, kRecentMenuBase + static_cast<UINT>(index), label.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kRecentMenuClear,
                tr(app, L"清空最近播放列表", L"Clear recent playlists"));

    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                       point.x, point.y, 0, app.hwnd, nullptr);
    DestroyMenu(menu);

    if (command == kRecentMenuClear) {
        if (app.shuttingDown) return;
        app.recentPlaylistIo.submit([] {
            writePlaylistFile(recentPlaylistsPath(), std::vector<PlaylistItem>{});
        });
        invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
    } else if (command >= kRecentMenuBase && command < kRecentMenuBase + count) {
        if (app.shuttingDown) return;
        const size_t index = command - kRecentMenuBase;
        queuePlaylistInputs(app, {recent[index]}, app.playlistReplaceMode, true);
    }
}

void queueRecentPlaylists(App& app, RecentPlaylistAction action) {
    if (!app.hwnd || app.shuttingDown) return;
    const auto mailbox = app.recentPlaylistLoads;
    auto request = mailbox->begin(++app.recentPlaylistGeneration);
    if (!request) return;
    POINT point{};
    GetCursorPos(&point);
    app.recentPlaylistsLoading = true;
    invalidateUi(app, crystune::paint::Repaint::Scene, true);
    app.recentPlaylistIo.submit([mailbox, generation = request->generation, action, point,
                                replace = app.playlistReplaceMode] {
        if (!mailbox->current(generation)) return;
        RecentPlaylistResult result{{}, action, point, replace};
        try {
            result.paths = playlistPaths(readPlaylistFile(recentPlaylistsPath()));
            const size_t beforeFilter = result.paths.size();
            filterRecentPlaylistPaths(result.paths);
            if (action == RecentPlaylistAction::Menu && result.paths.size() != beforeFilter) {
                writePlaylistFile(recentPlaylistsPath(), makePlaylistItems(result.paths));
            }
        } catch (...) {
            result.paths.clear();
        }
        mailbox->publish(generation, std::move(result));
    });
}

void loadMostRecentPlaylist(App& app) {
    queueRecentPlaylists(app, RecentPlaylistAction::OpenLatest);
}

void showRecentPlaylistsMenu(App& app) {
    queueRecentPlaylists(app, RecentPlaylistAction::Menu);
}

void consumeRecentPlaylists(App& app) {
    auto result = app.recentPlaylistLoads->take();
    if (!result) return;
    app.recentPlaylistsLoading = false;
    invalidateUi(app, crystune::paint::Repaint::Scene);
    if (result->paths.empty()) {
        MessageBeep(MB_ICONINFORMATION);
    } else if (result->action == RecentPlaylistAction::OpenLatest) {
        queuePlaylistInputs(app, {result->paths.front()}, result->replace, true);
    } else if (IsWindowVisible(app.hwnd)) {
        showLoadedRecentPlaylistsMenu(app, result->paths, result->point);
    }
}

bool contains(const RectF& rect, float x, float y) {
    return rect.Width > 0.0f && rect.Height > 0.0f && x >= rect.X && y >= rect.Y &&
           x <= rect.GetRight() && y <= rect.GetBottom();
}

RectF queueScrollbarThumb(const App& app) {
    const UiLayout layout = currentLayout(app);
    const float trackHeight = layout.queueScrollbar.Height;
    if (app.playlist.size() <= layout.visibleQueueRows || trackHeight <= 0.0f) {
        return RectF(layout.queueScrollbar.X, layout.queueScrollbar.Y, layout.queueScrollbar.Width,
                     0.0f);
    }
    const float thumbHeight =
        std::max(18.0f, trackHeight * static_cast<float>(layout.visibleQueueRows) /
                            static_cast<float>(app.playlist.size()));
    const size_t maxScroll = app.playlist.size() - layout.visibleQueueRows;
    const size_t clampedScroll = std::min(app.queueScroll, maxScroll);
    const float scrollFraction =
        maxScroll ? static_cast<float>(clampedScroll) / static_cast<float>(maxScroll) : 0.0f;
    return RectF(layout.queueScrollbar.X,
                 layout.queueScrollbar.Y + (trackHeight - thumbHeight) * scrollFraction,
                 layout.queueScrollbar.Width, thumbHeight);
}

bool inQueueScrollbar(const App& app, float x, float y) {
    const UiLayout layout = currentLayout(app);
    return layout.hasQueue && app.playlist.size() > layout.visibleQueueRows &&
           contains(layout.queueScrollHit, x, y);
}

void updateProgressFromX(App& app, float x) {
    const uint64_t duration = trackDurationMs(app);
    if (!duration) return;
    const UiLayout layout = currentLayout(app);
    if (layout.progressTrack.Width <= 0.0f) return;
    const float fraction =
        std::clamp((x - layout.progressTrack.X) / layout.progressTrack.Width, 0.0f, 1.0f);
    const uint64_t target = static_cast<uint64_t>(fraction * duration);
    if (app.drag == DragTarget::Progress) app.dragProgressMs = target;
    else seekWithinTrack(app, target);
}

void updateVolumeFromX(App& app, float x) {
    const UiLayout layout = currentLayout(app);
    if (!layout.hasVolume || layout.volumeTrack.Width <= 0.0f) return;
    const float volume =
        std::clamp((x - layout.volumeTrack.X) / layout.volumeTrack.Width, 0.0f, 1.0f);
    app.muted = volume <= 0.0001f;
    if (!app.muted) app.volumeBeforeMute = volume;
    else if (app.volumeBeforeMute <= 0.0001f) app.volumeBeforeMute = 1.0f;
    app.player.setVolume(volume);
}

void updateQueueScrollFromY(App& app, float y) {
    const UiLayout layout = currentLayout(app);
    if (app.playlist.size() <= layout.visibleQueueRows || layout.queueScrollbar.Height <= 0.0f) {
        return;
    }
    const size_t maximum = app.playlist.size() - layout.visibleQueueRows;
    const float fraction =
        std::clamp((y - layout.queueRowsArea.Y) / layout.queueScrollbar.Height, 0.0f, 1.0f);
    app.queueScroll = static_cast<size_t>(std::lround(fraction * maximum));
}

void updateQueueDragFromY(App& app, float y) {
    if (app.dragQueueIndex < 0 || app.playlist.empty()) return;
    const UiLayout layout = currentLayout(app);
    if (!layout.hasQueue) return;
    const float top = layout.queueRowsArea.Y;
    const float bottom = layout.queueRowsArea.GetBottom();
    int target = queueIndexAt(app, layout.queueRowsArea.X + 10.0f, y);
    const uint64_t now = GetTickCount64();
    if (target < 0 && y < top && app.queueScroll > 0) {
        if (now - app.lastQueueAutoScrollTick < kQueueAutoScrollMs) return;
        app.lastQueueAutoScrollTick = now;
        --app.queueScroll;
        target = static_cast<int>(app.queueScroll);
    } else if (target < 0 && y >= bottom &&
               app.queueScroll + layout.visibleQueueRows < app.playlist.size()) {
        if (now - app.lastQueueAutoScrollTick < kQueueAutoScrollMs) return;
        app.lastQueueAutoScrollTick = now;
        ++app.queueScroll;
        target = static_cast<int>(
            std::min(app.queueScroll + layout.visibleQueueRows - 1, app.playlist.size() - 1));
    }
    if (target >= 0 && target != app.dragQueueIndex) {
        moveQueueIndexTo(app, static_cast<size_t>(app.dragQueueIndex),
                         static_cast<size_t>(target));
    }
}

float uiScaleFor(HWND hwnd, bool queueVisible) {
    (void)queueVisible;
    const UINT dpi = GetDpiForWindow(hwnd);
    return dpi ? crystune::ui::scaleForDpi(dpi) : 1.0f;
}

Hit hitTest(App& app, float x, float y) {
    const UiLayout l = currentLayout(app);
    if (contains(l.brand, x, y)) return Hit::Brand;
    if (contains(l.open, x, y)) return Hit::Open;
    if (contains(l.queue, x, y)) return Hit::Queue;
    if (contains(l.settings, x, y)) return Hit::Settings;
    if (contains(l.miniMode, x, y)) return Hit::MiniMode;
    if (contains(l.pin, x, y)) return Hit::Pin;
    if (contains(l.queueAdd, x, y)) return Hit::QueueAdd;
    if (contains(l.queueMore, x, y)) return Hit::QueueMore;
    if (contains(l.minimize, x, y)) return Hit::Minimize;
    if (contains(l.close, x, y)) return Hit::Close;
    if (contains(l.previous, x, y)) return Hit::Previous;
    if (contains(l.play, x, y)) return Hit::Play;
    if (contains(l.next, x, y)) return Hit::Next;
    if (contains(l.shuffle, x, y)) return Hit::Shuffle;
    if (contains(l.repeat, x, y)) return Hit::Repeat;
    if (contains(l.chapterPrev, x, y) && chapterNavAvailable(app)) return Hit::ChapterPrev;
    if (contains(l.chapterNext, x, y) && chapterNavAvailable(app)) return Hit::ChapterNext;
    if (contains(l.chapterStrip, x, y) && chapterIndexAt(app, l, x, y) >= 0) return Hit::Chapter;
    if (contains(l.progressHit, x, y)) return Hit::Progress;
    if (contains(l.timeRight, x, y) || contains(l.timeMini, x, y)) return Hit::TimeToggle;
    if (contains(l.mute, x, y)) return Hit::Mute;
    if (contains(l.volumeHit, x, y)) return Hit::Volume;
    return Hit::None;
}

namespace cp = crystune::paint;

void drawCenteredLabel(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, IDWriteTextFormat* format,
                       const wchar_t* text, const RectF& rect, const Color& color,
                       float opticalY = 0.75f) {
    if (!format || !text) return;
    cp::drawText(rt, dwrite, format, text, RectF(rect.X, rect.Y + opticalY, rect.Width, rect.Height),
                 color, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

void drawCenteredGlyph(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, IDWriteTextFormat* format,
                       const wchar_t* glyph, const RectF& rect, const Color& color,
                       float opticalY = 1.0f, float opticalX = 0.0f) {
    if (!format || !glyph) return;
    cp::drawText(rt, dwrite, format, glyph,
                 RectF(rect.X + opticalX, rect.Y + opticalY, rect.Width, rect.Height), color,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
}

void drawGhostButton(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, const RectF& rect,
                     float hoverT, float activeT, bool dangerHover, const wchar_t* glyph,
                     IDWriteTextFormat* symbolFont, const UiPalette& palette,
                     float opacityScale = 1.0f) {
    const float h = std::clamp(hoverT, 0.0f, 1.0f);
    const float a = std::clamp(activeT, 0.0f, 1.0f);
    const float op = std::clamp(opacityScale, 0.0f, 1.0f);
    if (op <= 0.005f) return;

    Color bg = lerpColor(withAlpha(palette.controlHover, 0), palette.controlHover, h);
    bg = lerpColor(bg, palette.selectedSoft, a);
    if (dangerHover) {
        bg = lerpColor(bg, palette.error, h);
    }
    bg = scaleAlpha(bg, op);
    if (bg.GetA() > 1) {
        cp::fillRounded(rt, rect, kShellRadius, bg);
    }

    const Color activeAccent = palette.dark ? palette.accentSecondary : palette.accentStrong;
    Color iconColor = lerpColor(palette.textSecondary, palette.textPrimary, h);
    iconColor = lerpColor(iconColor, activeAccent, a);
    if (dangerHover) {
        iconColor = lerpColor(iconColor, Color(255, 255, 252, 248), h);
    }
    iconColor = scaleAlpha(iconColor, op);
    drawCenteredGlyph(rt, dwrite, symbolFont, glyph, rect, iconColor);
}

void drawButton(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, const RectF& rect, float hoverT,
                bool primary, const wchar_t* glyph, IDWriteTextFormat* symbolFont,
                const UiPalette& palette, float glowT, cp::ControlTextCache& transport) {
    const float h = std::clamp(hoverT, 0.0f, 1.0f);
    const float g = std::clamp(glowT, 0.0f, 1.0f);
    if (primary) {
        cp::drawRoundedShadow(rt, rect, rect.Width * 0.5f,
                              scaleAlpha(palette.shadow, 1.0f + 0.16f * h), 3, 2.0f);
    } else {
        const float shadowScale = palette.dark ? (0.55f + 0.22f * h) : (0.65f + 0.22f * h);
        cp::drawRoundedShadow(rt, rect, rect.Width * 0.5f, scaleAlpha(palette.shadow, shadowScale),
                              2, 1.5f);
    }
    if (primary && g > 0.01f) {
        const BYTE glowA = static_cast<BYTE>(std::lround(36.0f * g));
        cp::radialGlow(rt,
                       RectF(rect.X - 5.0f, rect.Y - 4.0f, rect.Width + 10.0f, rect.Height + 10.0f),
                       glowA, palette.accentSecondary.GetR(), palette.accentSecondary.GetG(),
                       palette.accentSecondary.GetB());
    }
    Color top{};
    Color bottom{};
    if (primary) {
        const Color lift =
            palette.dark ? Color(255, 255, 255, 255) : palette.accentSecondary;
        top = lerpColor(palette.accent, lift, h * 0.24f);
        bottom = lerpColor(palette.accentStrong, palette.accent, h * 0.30f);
    } else {
        const Color restTop =
            palette.dark ? palette.panelTop : lerpColor(palette.panelTop, palette.control, 0.32f);
        const Color restBottom = palette.panelBottom;
        const Color hoverSurface =
            palette.dark ? scaleColorRgb(palette.panelTop, 1.48f, palette.panelTop.GetA())
                         : palette.controlHover;
        top = lerpColor(restTop, hoverSurface, h);
        bottom = lerpColor(restBottom, hoverSurface, h * 0.85f);
    }
    cp::fillEllipseGradient(rt, rect, palette.dark ? bottom : top, palette.dark ? top : bottom);
    transport.draw(rt, dwrite, symbolFont, glyph, rect,
                   primary ? palette.textOnAccent : palette.textPrimary);
}

void invalidateUi(App& app, crystune::paint::Repaint layers, bool immediate) {
    using crystune::paint::Repaint;
    if (!app.hwnd || !any(layers)) return;
    app.pendingRepaint |= layers;
    if (has(layers, Repaint::Shell)) {
        app.device.shellValid = false;
        app.device.sceneValid = false;
    } else if (has(layers, Repaint::Scene)) {
        app.device.sceneValid = false;
    }
    RECT client{};
    GetClientRect(app.hwnd, &client);
    const int cw = client.right - client.left;
    const int ch = client.bottom - client.top;
    const float uiScale = app.dpiScale > 0.1f ? app.dpiScale
                                              : uiScaleFor(app.hwnd, app.queueVisible);
    if (layers == Repaint::Progress ||
        (has(layers, Repaint::Progress) && !has(layers, Repaint::Scene) &&
         !has(layers, Repaint::Shell))) {
        const UiLayout l = currentLayout(app);
        auto invalidateLogical = [&](const RectF& rect) {
            const RECT r = crystune::paint::scaleLogicalPixelRect(rect, uiScale, cw, ch);
            if (r.right > r.left && r.bottom > r.top) InvalidateRect(app.hwnd, &r, FALSE);
        };
        invalidateLogical(l.progressDirtyRect);
        invalidateLogical(l.timeDirtyRect);
        invalidateLogical(l.volumeDirtyRect);
    } else {
        InvalidateRect(app.hwnd, nullptr, FALSE);
    }
    // User actions may sync-paint; hover paths should pass immediate=false.
    if (immediate) UpdateWindow(app.hwnd);
}

void requestMediaChromeSync(App& app) {
    if (app.hwnd) PostMessageW(app.hwnd, kMediaChromeMessage, 0, 0);
}

bool hoverNeedsScene(Hit hit, int queueIndex) {
    if (queueIndex >= 0) return true;
    switch (hit) {
    case Hit::None:
    case Hit::Progress:
    case Hit::TimeToggle:
    case Hit::Volume:
    case Hit::Chapter:
    case Hit::ChapterPrev:
    case Hit::ChapterNext:
        return false;
    default:
        return true;
    }
}

void paintShellLayer(App& app, ID2D1RenderTarget* rt, const UiPalette& palette) {
    if (app.solidBackground) {
        // This target holds only the background. Clear covers both panes at
        // every DPI without any glow, cover tint or translucent queue overlay.
        rt->Clear(palette.shellTop.d2d());
        return;
    }
    const UiLayout layout = currentLayout(app);
    const RectF& player = layout.mainArea;
    const float backdropAlpha =
        app.paletteAnimInitialized ? std::clamp(app.animCoverBackdrop.value, 0.0f, 1.0f)
                                   : (app.coverBackdrop ? 1.0f : 0.0f);
    const float shellGlowScale = 1.0f - backdropAlpha;

    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    // Anchor every brush to the same player coordinates, even at the shared
    // edge. Only the clip changes when the queue takes over the outer bleed.
    const RectF playerClip(-2, -2, player.Width + (layout.sideQueue ? 2 : 4),
                           player.Height + (layout.bottomQueue ? 2 : 4));
    rt->PushAxisAlignedClip(playerClip.d2d(), D2D1_ANTIALIAS_MODE_ALIASED);
    cp::fillRectGradient(rt, RectF(-2.0f, -2.0f, player.Width + 4.0f, player.Height + 4.0f),
                         palette.shellTop, palette.shellBottom, true);

    if (shellGlowScale > 0.01f) {
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const float glow1A = (18.0f + 10.0f * palette.darkT) * shellGlowScale;
        const float glow2A = (12.0f + 10.0f * palette.darkT) * shellGlowScale;
        cp::radialGlow(rt, RectF(-140.0f, -140.0f, 380.0f, 300.0f),
                       static_cast<BYTE>(std::lround(glow1A)), palette.ambientGlow1.GetR(),
                       palette.ambientGlow1.GetG(), palette.ambientGlow1.GetB());
        cp::radialGlow(rt, RectF(player.Width - 280.0f, player.Height - 240.0f, 380.0f, 320.0f),
                       static_cast<BYTE>(std::lround(glow2A)), palette.ambientGlow2.GetR(),
                       palette.ambientGlow2.GetG(), palette.ambientGlow2.GetB());
    }

    // 「封面色调背景」仅按 cover 比例铺在正文区域，不随队列展开改变范围、不产生拉伸形变。
    if (backdropAlpha > 0.005f && layout.backdropArea.Width > 0.0f &&
        layout.backdropArea.Height > 0.0f) {
        const RectF& area = layout.backdropArea;
        const float bleedL = layout.fullBleed ? 0.0f : 2.0f;
        const float bleedT = 2.0f;
        const RectF clipRect(area.X - bleedL, area.Y - bleedT, area.Width + bleedL + 2.0f,
                             area.Height + bleedT + 2.0f);

        rt->PushAxisAlignedClip(clipRect.d2d(), D2D1_ANTIALIAS_MODE_ALIASED);
        if (app.coverBackdropBitmap) {
            cp::fillRoundedBitmap(rt, app.coverBackdropBitmap.Get(), area, 0.0f,
                                  app.coverCropAlign, backdropAlpha);
            const float extra = app.coverBackdropScrimExtra;
            if (app.coverBackdropLight) {
                const BYTE topA = static_cast<BYTE>(std::lround(
                    std::clamp(0.40f + extra, 0.40f, 0.60f) * 255.0f * backdropAlpha));
                const BYTE botA = static_cast<BYTE>(std::lround(
                    std::clamp(0.72f + extra, 0.72f, 0.88f) * 255.0f * backdropAlpha));
                cp::fillRectGradient(rt, clipRect, withAlpha(palette.shellTop, topA),
                                     withAlpha(palette.shellBottom, botA), true);
            } else {
                const BYTE topA = static_cast<BYTE>(std::lround(
                    std::clamp(0.34f + extra, 0.34f, 0.54f) * 255.0f * backdropAlpha));
                const BYTE botA = static_cast<BYTE>(std::lround(
                    std::clamp(0.76f + extra, 0.76f, 0.90f) * 255.0f * backdropAlpha));
                cp::fillRectGradient(rt, clipRect, withAlpha(palette.canvasBottom, topA),
                                     withAlpha(palette.canvasBottom, botA), true);
            }
        } else {
            const BYTE fbA = static_cast<BYTE>(std::lround(255.0f * backdropAlpha));
            cp::fillRectGradient(rt, clipRect, withAlpha(palette.coverFallbackBottom, fbA),
                                 withAlpha(palette.ambientGlow2, fbA), false);
            rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            cp::radialGlow(rt, RectF(area.X - 40.0f, area.Y - 80.0f, 340.0f, 280.0f),
                           static_cast<BYTE>(std::lround(96.0f * backdropAlpha)),
                           palette.ambientGlow1.GetR(), palette.ambientGlow1.GetG(),
                           palette.ambientGlow1.GetB());
            cp::radialGlow(
                rt, RectF(area.GetRight() - 260.0f, area.Y - 140.0f, 420.0f, 340.0f),
                static_cast<BYTE>(std::lround(40.0f * backdropAlpha)), palette.accentStrong.GetR(),
                palette.accentStrong.GetG(), palette.accentStrong.GetB());
            rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
            const Color& sc = palette.canvasBottom;
            cp::fillRectGradient(rt, clipRect,
                                 withAlpha(sc, static_cast<BYTE>(std::lround(88.0f * backdropAlpha))),
                                 withAlpha(sc, static_cast<BYTE>(std::lround(184.0f * backdropAlpha))),
                                 true);
        }
        rt->PopAxisAlignedClip();
    }

    rt->PopAxisAlignedClip();

    // The translucent queue panel needs an opaque base of its own.
    if (layout.sideQueue || layout.bottomQueue) {
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        const RectF& q = layout.queuePanel;
        const RectF panel(q.X, q.Y, q.Width + 2, q.Height + 2);
        cp::fillRectGradient(rt, panel, palette.shellTop, palette.shellBottom, true);
        const BYTE qTopA =
            static_cast<BYTE>(std::lround(155.0f + (120.0f - 155.0f) * palette.darkT));
        const BYTE qBotA =
            static_cast<BYTE>(std::lround(175.0f + (140.0f - 175.0f) * palette.darkT));
        cp::fillRectGradient(rt, panel, withAlpha(palette.panelTop, qTopA),
                             withAlpha(palette.panelBottom, qBotA), true);
    }
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
}

void paintProgressLayer(App& app, ID2D1RenderTarget* rt, IDWriteFactory* dwrite,
                        crystune::paint::TextFormats& res, const UiLayout& layout,
                        const UiPalette& palette) {
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const uint64_t duration = trackDurationMs(app);
    const uint64_t trackStart = trackStartMs(app);
    const uint64_t livePosition = std::min(trackPositionMs(app), duration);
    const uint64_t position = app.drag == DragTarget::Progress &&
                              app.dragProgressMs != UINT64_MAX
        ? std::min(app.dragProgressMs, duration)
        : livePosition;
    const float fraction = duration ? static_cast<float>(position) / duration : 0.0f;
    const Color& fillStart = palette.accent;
    const Color fillEnd = palette.dark ? palette.accentStrong : palette.accentSecondary;
    const Color glowColor = palette.dark ? palette.accentStrong : palette.accentSecondary;
    const float progressT = app.animProgressGlow.value;
    const float chapterT = app.animChapterExpand.value;
    const float timeHoverT = app.animTimeHover.value;

    if (layout.isMini) {
        const float t = progressT;
        const float barH = 3.0f + 1.0f * t;
        const float barY = layout.windowH - barH - 2.5f * t;
        const float barR = 2.0f * t;
        cp::fillRounded(rt, RectF(0.0f, barY, layout.windowW, barH), barR, palette.track);
        if (fraction > 0.0f) {
            cp::fillRoundedGradient(
                rt, RectF(0.0f, barY, std::max(barH, layout.windowW * fraction), barH), barR,
                fillStart, fillEnd, false);
        }
        if (t > 0.01f) {
            const float cx = std::clamp(layout.windowW * fraction, 5.0f, layout.windowW - 5.0f);
            const float cy = barY + barH * 0.5f;
            const BYTE glowA = static_cast<BYTE>(std::lround(48.0f * t));
            cp::radialGlow(rt, RectF(cx - 12.0f, cy - 12.0f, 24.0f, 24.0f), glowA,
                           glowColor.GetR(), glowColor.GetG(), glowColor.GetB());
            const float r = 4.0f * t;
            const BYTE dotA = static_cast<BYTE>(std::lround(255.0f * t));
            cp::fillEllipse(rt, RectF(cx - r, cy - r, r * 2.0f, r * 2.0f),
                            Color(dotA, palette.accentStrong.GetR(), palette.accentStrong.GetG(),
                                  palette.accentStrong.GetB()));
        }
        return;
    }

    const auto& segments = chapterSegments(app);
    const uint64_t absolutePos = trackStart + position;

    if (layout.hasChapters && segments.size() >= 2 && duration > 0) {
        const float t = chapterT;
        auto drawChapterArrow = [&](const RectF& hit, bool left, float arrowHoverT) {
            const BYTE baseAlpha = static_cast<BYTE>(115 + std::lround(95.0f * t));
            const Color restCol(baseAlpha, palette.textSecondary.GetR(),
                                palette.textSecondary.GetG(), palette.textSecondary.GetB());
            const Color hoverCol =
                palette.dark ? palette.accentSecondary : palette.accentStrong;
            const Color fill = lerpColor(restCol, hoverCol, arrowHoverT);
            const float cx = hit.X + hit.Width * 0.5f;
            const float cy = layout.chapterExpandedBottomY - layout.chapterQuietH * 0.5f -
                             3.0f * t;
            const float halfH = 3.0f + 1.5f * t;
            const float halfW = 2.8f + 1.2f * t;
            if (left) {
                cp::fillTriangle(rt, cx - halfW, cy, cx + halfW, cy - halfH, cx + halfW,
                                 cy + halfH, fill);
            } else {
                cp::fillTriangle(rt, cx + halfW, cy, cx - halfW, cy - halfH, cx - halfW,
                                 cy + halfH, fill);
            }
        };
        drawChapterArrow(layout.chapterPrev, true, app.animChapterPrevHover.value);
        drawChapterArrow(layout.chapterNext, false, app.animChapterNextHover.value);

        int titleIndex = -1;
        const bool previewHoveredChapter =
            (app.hover == Hit::Chapter || app.hover == Hit::Progress ||
             app.drag == DragTarget::Progress);
        if (previewHoveredChapter && app.hoverChapterIndex >= 0 &&
            static_cast<size_t>(app.hoverChapterIndex) < segments.size()) {
            titleIndex = app.hoverChapterIndex;
        } else {
            for (size_t i = 0; i < segments.size(); ++i) {
                if (absolutePos >= segments[i].startMs && absolutePos < segments[i].endMs) {
                    titleIndex = static_cast<int>(i);
                    break;
                }
            }
        }

        const float baseH =
            layout.chapterQuietH + (layout.chapterExpandedH - layout.chapterQuietH) * t;
        const float segBottom = layout.chapterExpandedBottomY;
        const Color activeTint = palette.dark ? palette.accentSecondary : palette.accent;
        const Color strokeTint = palette.dark ? palette.accentSecondary : palette.accentStrong;

        for (size_t i = 0; i < segments.size(); ++i) {
            float left = 0.0f;
            float right = 0.0f;
            if (!chapterCellHorizontal(layout, segments[i], trackStart, duration, i,
                                       segments.size(), left, right)) {
                continue;
            }
            const bool current = absolutePos >= segments[i].startMs &&
                                 absolutePos < segments[i].endMs;
            const bool hovered = previewHoveredChapter &&
                                 app.hoverChapterIndex == static_cast<int>(i);
            const float h = baseH + (hovered ? 2.0f * t : 0.0f);
            const RectF cell(left, segBottom - h, right - left, h);
            const float radius = std::min(h * 0.5f, 1.8f + 1.7f * t);
            Color fill;
            if (current) {
                const BYTE a = static_cast<BYTE>(
                    std::lround((palette.dark ? 150.0f : 140.0f) + 35.0f * t));
                fill = Color(a, activeTint.GetR(), activeTint.GetG(), activeTint.GetB());
            } else if (hovered) {
                const BYTE a = static_cast<BYTE>(std::lround(75.0f + 55.0f * t));
                fill = Color(a, palette.accentSecondary.GetR(), palette.accentSecondary.GetG(),
                             palette.accentSecondary.GetB());
            } else {
                const BYTE a = static_cast<BYTE>(
                    std::lround((palette.dark ? 72.0f : 135.0f) + (palette.dark ? 38.0f : 60.0f) * t));
                fill = Color(a, palette.track.GetR(), palette.track.GetG(), palette.track.GetB());
            }
            cp::fillRounded(rt, cell, radius, fill);
            if (t > 0.05f && (current || hovered)) {
                cp::drawRoundedStroke(
                    rt, cell, radius,
                    Color(static_cast<BYTE>(std::lround(220.0f * t)), strokeTint.GetR(),
                          strokeTint.GetG(), strokeTint.GetB()),
                    1.0f);
            }
        }

        if (t > 0.02f && titleIndex >= 0 && res.captionFont) {
            const auto& titleSeg = segments[static_cast<size_t>(titleIndex)];
            float focusLeft = layout.progressTrack.X;
            float focusRight = layout.progressTrack.GetRight();
            chapterCellHorizontal(layout, titleSeg, trackStart, duration,
                                  static_cast<size_t>(titleIndex), segments.size(), focusLeft,
                                  focusRight);
            const std::wstring label = timeText(titleSeg.startMs > trackStart
                                                    ? titleSeg.startMs - trackStart
                                                    : 0) +
                                       L"  ·  " + titleSeg.title;
            ComPtr<IDWriteTextLayout> titleLayout;
            const UINT32 labelLen = static_cast<UINT32>(label.size());
            float textW = 120.0f;
            if (SUCCEEDED(dwrite->CreateTextLayout(label.c_str(), labelLen, res.captionFont.Get(),
                                                   layout.progressTrack.Width,
                                                   layout.chapterTooltipH, &titleLayout)) &&
                titleLayout) {
                titleLayout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                DWRITE_TEXT_METRICS metrics{};
                if (SUCCEEDED(titleLayout->GetMetrics(&metrics))) {
                    textW = std::ceil(metrics.width);
                }
            }
            const float chipW =
                std::clamp(textW + 28.0f, 72.0f, layout.progressTrack.Width);
            float chipX = (focusLeft + focusRight) * 0.5f - chipW * 0.5f;
            chipX = std::clamp(chipX, layout.progressTrack.X,
                               layout.progressTrack.GetRight() - chipW);
            const float chipY = layout.chapterTooltipY + (1.0f - t) * 3.0f;
            const RectF chip(chipX, chipY, chipW, layout.chapterTooltipH);
            const BYTE fillA = static_cast<BYTE>(
                std::lround((palette.dark ? 225.0f : 242.0f) * t));
            cp::fillRounded(rt, chip, 9.0f,
                            Color(fillA, palette.panelTop.GetR(), palette.panelTop.GetG(),
                                  palette.panelTop.GetB()));
            cp::drawRoundedStroke(
                rt, chip, 9.0f,
                Color(static_cast<BYTE>(std::lround(145.0f * t)), strokeTint.GetR(),
                      strokeTint.GetG(), strokeTint.GetB()),
                1.0f);
            cp::fillEllipse(
                rt, RectF(chip.X + 8.0f, chip.Y + chip.Height * 0.5f - 2.0f, 4.0f, 4.0f),
                Color(static_cast<BYTE>(std::lround(255.0f * t)), strokeTint.GetR(),
                      strokeTint.GetG(), strokeTint.GetB()));
            cp::drawText(
                rt, dwrite, res.captionFont.Get(), label.c_str(),
                RectF(chip.X + 16.0f, chip.Y, chip.Width - 22.0f, chip.Height),
                Color(static_cast<BYTE>(std::lround(palette.textPrimary.GetA() * t)),
                      palette.textPrimary.GetR(), palette.textPrimary.GetG(),
                      palette.textPrimary.GetB()),
                DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        }
    }

    const RectF& track = layout.progressTrack;
    cp::fillRounded(rt, track, layout.progressRadius, palette.track);
    if (fraction > 0.0f) {
        cp::fillRoundedGradient(
            rt, RectF(track.X, track.Y, std::max(track.Height, track.Width * fraction), track.Height),
            layout.progressRadius, fillStart, fillEnd, false);
    }
    if (layout.hasChapters && segments.size() >= 2 && duration > 0) {
        for (size_t i = 1; i < segments.size(); ++i) {
            if (segments[i].startMs <= trackStart) continue;
            const uint64_t rel = segments[i].startMs - trackStart;
            if (rel == 0 || rel >= duration) continue;
            const float markerX =
                track.X + track.Width * (static_cast<float>(rel) / duration) -
                kChapterDot * 0.5f;
            const float markerY = track.Y + track.Height * 0.5f - kChapterDot * 0.5f;
            cp::fillEllipse(rt, RectF(markerX, markerY, kChapterDot, kChapterDot),
                            Color(235, 255, 255, 255));
        }
    }
    const float cx = track.X + track.Width * fraction;
    const float cy = track.Y + track.Height * 0.5f;
    const float thumb = 10.0f + 2.0f * progressT;
    if (progressT > 0.01f) {
        const BYTE glowA = static_cast<BYTE>(std::lround(56.0f * progressT));
        cp::radialGlow(rt, RectF(cx - 14.0f, cy - 14.0f, 28.0f, 28.0f), glowA,
                       glowColor.GetR(), glowColor.GetG(), glowColor.GetB());
    }
    cp::fillEllipse(rt, RectF(cx - thumb * 0.5f, cy - thumb * 0.5f, thumb, thumb),
                    palette.accentStrong);

    if (res.captionFont) {
        const auto elapsed = timeText(position);
        const std::wstring rightTime =
            (duration > 0 && app.showRemainingTime)
                ? (L"\u2212" + timeText(duration - position))
                : timeText(duration);
        cp::drawText(rt, dwrite, res.captionFont.Get(), elapsed.c_str(), layout.timeLeft,
                     palette.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING,
                     DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        cp::drawText(rt, dwrite, res.captionFont.Get(), rightTime.c_str(), layout.timeRight,
                     lerpColor(palette.textSecondary, palette.textPrimary, timeHoverT),
                     DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

void paintMiniTimeOverlay(App& app, ID2D1RenderTarget* rt, IDWriteFactory* dwrite,
                          crystune::paint::TextFormats& res, const UiLayout& layout,
                          const UiPalette& palette) {
    if (!layout.isMini || !res.captionFont) return;
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const uint64_t duration = trackDurationMs(app);
    const uint64_t livePosition = std::min(trackPositionMs(app), duration);
    const uint64_t position = app.drag == DragTarget::Progress &&
                              app.dragProgressMs != UINT64_MAX
        ? std::min(app.dragProgressMs, duration)
        : livePosition;
    std::wstring label = timeText(position);
    if (duration > 0) {
        if (app.showRemainingTime) {
            label += L"  ·  \u2212" + timeText(duration - position);
        } else {
            label += L" / " + timeText(duration);
        }
    } else if (!app.playlist.empty()) {
        label += L" / 0:00";
    }
    cp::drawText(rt, dwrite, res.captionFont.Get(), label.c_str(), layout.timeMini,
                 lerpColor(palette.textSecondary, palette.textPrimary, app.animTimeHover.value),
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
}

void paintVolumeOverlay(App& app, ID2D1RenderTarget* rt, const UiLayout& layout,
                        const UiPalette& palette) {
    if (!layout.hasVolume) return;
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const float volume = app.player.volume();
    const float volumeT = app.animVolumeGlow.value;
    const RectF& vt = layout.volumeTrack;
    cp::fillRounded(rt, vt, vt.Height * 0.5f, palette.track);
    if (volume > 0.001f) {
        cp::fillRoundedGradient(
            rt, RectF(vt.X, vt.Y, std::max(vt.Height, vt.Width * volume), vt.Height),
            vt.Height * 0.5f, palette.accent, palette.accentStrong, false);
    }
    const float cx = vt.X + vt.Width * volume;
    const float cy = vt.Y + vt.Height * 0.5f;
    const float thumb = 10.0f + 2.0f * volumeT;
    if (volumeT > 0.01f) {
        const Color glowColor = palette.dark ? palette.accentStrong : palette.accentSecondary;
        const BYTE glowA = static_cast<BYTE>(std::lround(52.0f * volumeT));
        cp::radialGlow(rt, RectF(cx - 14.0f, cy - 14.0f, 28.0f, 28.0f), glowA,
                       glowColor.GetR(), glowColor.GetG(), glowColor.GetB());
    }
    cp::fillEllipse(rt, RectF(cx - thumb * 0.5f, cy - thumb * 0.5f, thumb, thumb),
                    palette.accentStrong);
}

void paintCoverSlot(App& app, ID2D1RenderTarget* rt, IDWriteFactory* dwrite,
                    crystune::paint::TextFormats& res, const UiLayout& layout,
                    const UiPalette& palette) {
    if (layout.coverShadow) {
        cp::drawRoundedShadow(rt, layout.cover, layout.coverRadius, palette.shadow, 4, 3.0f);
    }
    if (app.coverBitmap) {
        cp::fillRoundedBitmap(rt, app.coverBitmap.Get(), layout.cover, layout.coverRadius,
                              app.coverCropAlign);
    } else {
        const Color& top = palette.coverFallbackTop;
        const Color& bot = palette.coverFallbackBottom;
        if (layout.coverRadius <= 0.0f) {
            cp::fillRectGradient(rt, layout.cover, top, bot, true);
        } else {
            cp::fillRoundedGradient(rt, layout.cover, layout.coverRadius, top, bot, true);
        }
        IDWriteTextFormat* musicIcon =
            layout.isMini ? res.symbol24.Get() : res.symbol32.Get();
        drawCenteredGlyph(rt, dwrite, musicIcon, kGlyphMusic, layout.cover,
                          Color(242, 255, 255, 255), 1.5f);
    }
    if (layout.coverStroke && !layout.coverShadow) {
        cp::drawRoundedStroke(
            rt, layout.cover, layout.coverRadius,
            Color(palette.dark ? 56 : 44, palette.panelBorder.GetR(),
                  palette.panelBorder.GetG(), palette.panelBorder.GetB()),
            1.0f);
    }
    if (layout.fullBleed) {
        const BYTE divA =
            static_cast<BYTE>(std::lround(110.0f + (48.0f - 110.0f) * palette.darkT));
        const Color divCol = withAlpha(palette.panelBorder, divA);
        cp::fillRectGradient(rt, layout.fullBleedDivider, divCol, divCol, true);
    }
}

void paintStatusPill(App& app, ID2D1RenderTarget* rt, IDWriteFactory* dwrite,
                     crystune::paint::TextFormats& res, const UiLayout& layout,
                     const UiPalette& palette, bool activePlaying) {
    if (!layout.hasStatusPill || !res.captionFont) return;
    const bool errored = app.player.state() == WasapiPlayer::State::Error;
    const std::wstring text = statusPillText(app, activePlaying);
    float textW = 110.0f;
    ComPtr<IDWriteTextLayout> textLayout;
    if (SUCCEEDED(dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                           res.captionFont.Get(),
                                           std::max(40.0f, layout.statusPill.Width - 32.0f),
                                           layout.statusPill.Height, &textLayout)) &&
        textLayout) {
        textLayout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(textLayout->GetMetrics(&metrics))) {
            textW = std::ceil(metrics.width);
        }
    }
    const float pillW = std::clamp(textW + 32.0f, 56.0f, layout.statusPill.Width);
    const RectF pill(layout.statusPill.X, layout.statusPill.Y, pillW, layout.statusPill.Height);
    cp::fillRounded(rt, pill, pill.Height * 0.5f, palette.control);
    const Color dotColor = errored ? palette.error
                         : activePlaying ? (palette.dark ? palette.accentSecondary : palette.accent)
                                         : palette.textSecondary;
    cp::fillEllipse(rt, RectF(pill.X + 9.0f, pill.Y + pill.Height * 0.5f - 3.0f, 6.0f, 6.0f),
                    dotColor);
    cp::drawText(rt, dwrite, res.captionFont.Get(), text.c_str(),
                 RectF(pill.X + 21.0f, pill.Y, pill.Width - 29.0f, pill.Height),
                 errored ? palette.error : palette.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING,
                 DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
}

void paintQueueSection(App& app, ID2D1RenderTarget* rt, IDWriteFactory* dwrite,
                       crystune::paint::TextFormats& res, const UiLayout& layout,
                       const UiPalette& palette, bool isPlaying) {
    if (!layout.hasQueue) return;

    if (layout.sideQueue || layout.bottomQueue) {
        const BYTE divA =
            static_cast<BYTE>(std::lround(140.0f + (45.0f - 140.0f) * palette.darkT));
        cp::fillRounded(rt, layout.queueDivider, 0.0f, withAlpha(palette.panelBorder, divA));
    }

    if (res.queueTitle) {
        cp::drawText(rt, dwrite, res.queueTitle.Get(), tr(app, L"播放队列", L"Queue"),
                     layout.queueTitle, palette.textPrimary, DWRITE_TEXT_ALIGNMENT_LEADING,
                     DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    if (res.captionFont) {
        const std::wstring countText = app.language == UiLanguage::Chinese
            ? std::to_wstring(app.playlist.size()) + L" 首"
            : std::to_wstring(app.playlist.size()) +
                  (app.playlist.size() == 1 ? L" track" : L" tracks");
        RectF countRect = layout.queueCount;
        if (app.language == UiLanguage::English) {
            countRect.X = layout.queueTitle.X + 46.0f;
        }
        cp::drawText(rt, dwrite, res.captionFont.Get(), countText.c_str(), countRect,
                     palette.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING,
                     DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    drawGhostButton(rt, dwrite, layout.queueAdd,
                    app.animHitHover[static_cast<size_t>(Hit::QueueAdd)].value, 0.0f, false,
                    kGlyphAdd, res.symbol14.Get(), palette);
    drawGhostButton(rt, dwrite, layout.queueMore,
                    app.animHitHover[static_cast<size_t>(Hit::QueueMore)].value, 0.0f, false,
                    kGlyphMore, res.symbol14.Get(), palette);

    const Color activeAccent = palette.dark ? palette.accentSecondary : palette.accentStrong;
    for (size_t row = 0; row < layout.visibleQueueRows; ++row) {
        const size_t index = app.queueScroll + row;
        if (index >= app.playlist.size()) break;
        const float y = layout.queueRowsArea.Y + row * layout.queueRowHeight;
        const RectF rowRect(layout.queueRowsArea.X, y, layout.queueRowsArea.Width,
                            layout.queueRowHeight - 2.0f);
        const bool current = index == app.order.current();
        const bool selected = static_cast<int>(index) == app.selectedQueueIndex;
        const bool dragging = app.drag == DragTarget::QueueRow &&
                              static_cast<int>(index) == app.dragQueueIndex;
        const float rowHoverT = row < kMaxAnimQueueRows
            ? app.animQueueRowHover[row].value
            : ((static_cast<int>(index) == app.hoverQueueIndex) ? 1.0f : 0.0f);

        if (dragging) {
            cp::drawRoundedShadow(rt, rowRect, kShellRadius, palette.shadow, 3, 2.0f);
            cp::fillRounded(rt, rowRect, kShellRadius, palette.controlHover);
            cp::drawRoundedStroke(rt, rowRect, kShellRadius, activeAccent, 1.5f);
        } else {
            Color baseBg = withAlpha(palette.control, 0);
            if (current) baseBg = palette.selectedSoft;
            else if (selected) baseBg = palette.controlHover;
            Color bg = baseBg;
            if (!current && !selected) {
                bg = lerpColor(baseBg, palette.control, rowHoverT);
            }
            if (bg.GetA() > 1) {
                cp::fillRounded(rt, rowRect, kShellRadius, bg);
            }
        }

        const RectF leadSlot(rowRect.X + 6.0f, rowRect.Y + 5.0f, 20.0f, 20.0f);
        const float dragLeadT = dragging ? 1.0f : rowHoverT;
        const float baseLeadOpacity = 1.0f - dragLeadT;
        if (baseLeadOpacity > 0.01f) {
            if (current) {
                cp::drawSpectrumBars(rt, leadSlot, scaleAlpha(activeAccent, baseLeadOpacity),
                                     isPlaying);
            } else if (res.captionFont) {
                const std::wstring number = std::to_wstring(index + 1);
                cp::drawText(rt, dwrite, res.captionFont.Get(), number.c_str(), leadSlot,
                             scaleAlpha(palette.textSecondary, baseLeadOpacity),
                             DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (dragLeadT > 0.01f) {
            cp::drawDragHandleDots(rt, leadSlot, scaleAlpha(palette.textSecondary, dragLeadT));
        }

        const auto& item = app.playlist[index];
        const std::wstring name = !item.title.empty()
            ? item.title
            : std::filesystem::path(item.path).stem().wstring();
        const float titleX = rowRect.X + 32.0f;
        float titleRight = rowRect.GetRight() - 8.0f;

        RectF moreBtn{};
        RectF removeBtn{};
        queueRowActionRects(layout, row, moreBtn, removeBtn);
        const float actionVisT = dragging ? 0.0f : rowHoverT;
        const float infoOpacity = 1.0f - actionVisT;
        if (infoOpacity > 0.01f) {
            const std::wstring rightInfo = queueRightText(item, app.queueRightInfo);
            if (!rightInfo.empty() && res.captionFont) {
                const float infoW = layout.queueRightColMaxW;
                const RectF infoRect(rowRect.GetRight() - infoW - 8.0f, rowRect.Y + 5.0f, infoW,
                                     20.0f);
                cp::drawText(rt, dwrite, res.captionFont.Get(), rightInfo.c_str(), infoRect,
                             scaleAlpha(palette.textSecondary, infoOpacity),
                             DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                             true);
                titleRight = std::min(titleRight, infoRect.X - 8.0f);
            }
        }
        if (actionVisT > 0.01f) {
            const float moreH =
                row < kMaxAnimQueueRows ? app.animQueueRowMoreHover[row].value : 0.0f;
            const float removeH =
                row < kMaxAnimQueueRows ? app.animQueueRowRemoveHover[row].value : 0.0f;
            drawGhostButton(rt, dwrite, moreBtn, moreH, 0.0f, false, kGlyphMore,
                            res.symbol14.Get(), palette, actionVisT);
            drawGhostButton(rt, dwrite, removeBtn, removeH, 0.0f, true, kGlyphClose,
                            res.symbol12.Get(), palette, actionVisT);
            titleRight = std::min(titleRight, moreBtn.X - 6.0f);
        }

        if (res.bodyFont && titleRight > titleX + 20.0f) {
            const Color titleCol =
                lerpColor(palette.textSecondary, palette.textPrimary, current ? 1.0f : rowHoverT);
            cp::drawText(rt, dwrite, res.bodyFont.Get(), name.c_str(),
                         RectF(titleX, rowRect.Y + 4.0f, titleRight - titleX, 22.0f), titleCol,
                         DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        }
    }

    if (app.playlist.size() > layout.visibleQueueRows) {
        const RectF thumbRect = queueScrollbarThumb(app);
        cp::fillRounded(rt, layout.queueScrollbar, 1.5f, palette.control);
        cp::fillRounded(rt, thumbRect, 1.5f, palette.textSecondary);
    }
}

void paintSceneLayer(App& app, ID2D1RenderTarget* rt, IDWriteFactory* dwrite,
                     crystune::paint::TextFormats& res, const UiLayout& layout,
                     const UiPalette& palette) {
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const Color& primaryText = palette.textPrimary;
    const Color& secondaryText = palette.textSecondary;
    const Color activeAccent = palette.dark ? palette.accentSecondary : palette.accentStrong;
    const bool activePlaying = !app.player.wantPaused() &&
                               (app.player.state() == WasapiPlayer::State::Playing ||
                                app.player.state() == WasapiPlayer::State::Starting);
    auto hitT = [&](Hit h) -> float {
        return app.animHitHover[static_cast<size_t>(h)].value;
    };

    paintCoverSlot(app, rt, dwrite, res, layout, palette);

    if (layout.isMini) {
        if (res.brand) {
            cp::drawText(rt, dwrite, res.brand.Get(), trackTitle(app).c_str(), layout.title,
                         primaryText, DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        }
        if (res.captionFont) {
            cp::drawText(rt, dwrite, res.captionFont.Get(), trackDetail(app).c_str(), layout.artist,
                         secondaryText, DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        }
        drawButton(rt, dwrite, layout.previous, hitT(Hit::Previous), false, kGlyphPrevious,
                   res.symbol16.Get(), palette, 0.0f, res.transport);
        drawButton(rt, dwrite, layout.play, hitT(Hit::Play), true,
                   activePlaying ? kGlyphPause : kGlyphPlay, res.symbol20.Get(), palette,
                   hitT(Hit::Play), res.transport);
        drawButton(rt, dwrite, layout.next, hitT(Hit::Next), false, kGlyphNext,
                   res.symbol16.Get(), palette, 0.0f, res.transport);

        IDWriteTextFormat* miniGhostFont = res.symbol14.Get();
        drawGhostButton(rt, dwrite, layout.miniMode, hitT(Hit::MiniMode), 0.0f, false,
                        kGlyphMiniExpand, miniGhostFont, palette);
        drawGhostButton(rt, dwrite, layout.pin, hitT(Hit::Pin), app.animPinActive.value, false,
                        app.miniPinned ? kGlyphPinned : kGlyphPin, miniGhostFont, palette);
        drawGhostButton(rt, dwrite, layout.queue, hitT(Hit::Queue), 0.0f, false,
                        kGlyphQueue, miniGhostFont, palette);
        drawGhostButton(rt, dwrite, layout.mute, hitT(Hit::Mute), app.animMuteActive.value, false,
                        app.muted ? kGlyphMute : kGlyphVolume, miniGhostFont, palette);
        drawGhostButton(rt, dwrite, layout.minimize, hitT(Hit::Minimize), 0.0f, false,
                        kGlyphMinimize, miniGhostFont, palette);
        drawGhostButton(rt, dwrite, layout.close, hitT(Hit::Close), 0.0f, true,
                        kGlyphClose, miniGhostFont, palette);
        return;
    }

    const float brandHoverT = hitT(Hit::Brand);
    if (brandHoverT > 0.01f) {
        cp::fillRounded(rt, layout.brand, kShellRadius,
                        scaleAlpha(palette.controlHover, brandHoverT));
    }
    cp::drawCrystalLogo(rt, layout.appIcon, animatedCrystalPalette(app), palette.dark);
    if (IDWriteTextFormat* brandFmt =
            layout.compactBrand ? res.brandCompact.Get() : res.brand.Get()) {
        cp::drawTextPoint(rt, dwrite, brandFmt, L"Crystune", layout.brandTextX,
                          layout.brandTextY, primaryText);
    }

    IDWriteTextFormat* topSym = layout.topIconSize <= 14.5f ? res.symbol14.Get() : res.symbol16.Get();
    drawGhostButton(rt, dwrite, layout.open, hitT(Hit::Open), 0.0f, false, kGlyphOpen,
                    topSym, palette);
    drawGhostButton(rt, dwrite, layout.queue, hitT(Hit::Queue), app.animQueueActive.value, false,
                    kGlyphQueue, topSym, palette);
    drawGhostButton(rt, dwrite, layout.settings, hitT(Hit::Settings), 0.0f, false,
                    kGlyphSettings, topSym, palette);
    drawGhostButton(rt, dwrite, layout.miniMode, hitT(Hit::MiniMode), 0.0f, false,
                    kGlyphMiniContract, topSym, palette);

    if (layout.topDivider.Width > 0.0f) {
        const BYTE tdivA =
            static_cast<BYTE>(std::lround(140.0f + (45.0f - 140.0f) * palette.darkT));
        cp::fillRounded(rt, layout.topDivider, 0.0f, withAlpha(palette.panelBorder, tdivA));
    }
    drawGhostButton(rt, dwrite, layout.minimize, hitT(Hit::Minimize), 0.0f, false,
                    kGlyphMinimize, topSym, palette);
    drawGhostButton(rt, dwrite, layout.close, hitT(Hit::Close), 0.0f, true, kGlyphClose,
                    topSym, palette);

    if (res.title) {
        cp::drawText(rt, dwrite, res.title.Get(), trackTitle(app).c_str(), layout.title,
                     primaryText, DWRITE_TEXT_ALIGNMENT_LEADING,
                     DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
    }
    if (res.bodyStrong) {
        cp::drawText(rt, dwrite, res.bodyStrong.Get(), trackArtistLine(app).c_str(), layout.artist,
                     primaryText, DWRITE_TEXT_ALIGNMENT_LEADING,
                     DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
    }
    const std::wstring albumLine = trackAlbumLine(app);
    if (res.bodyFont && !albumLine.empty()) {
        cp::drawText(rt, dwrite, res.bodyFont.Get(), albumLine.c_str(), layout.album,
                     secondaryText, DWRITE_TEXT_ALIGNMENT_LEADING,
                     DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
    }
    paintStatusPill(app, rt, dwrite, res, layout, palette, activePlaying);

    IDWriteTextFormat* modeSym = layout.fullBleed ? res.symbol16.Get() : res.symbol20.Get();
    const float repeatActiveT = app.animRepeatActive.value;
    drawGhostButton(rt, dwrite, layout.repeat, hitT(Hit::Repeat), repeatActiveT, false,
                    app.repeat == RepeatMode::One ? kGlyphRepeatOne : kGlyphRepeatAll, modeSym,
                    palette);
    if (repeatActiveT > 0.01f) {
        cp::fillEllipse(rt, RectF(layout.repeat.X + layout.repeat.Width * 0.5f - 2.0f,
                                  layout.modeDotY, 4.0f, 4.0f),
                        scaleAlpha(activeAccent, repeatActiveT));
    }

    const float shuffleActiveT = app.animShuffleActive.value;
    drawGhostButton(rt, dwrite, layout.shuffle, hitT(Hit::Shuffle), shuffleActiveT, false,
                    kGlyphShuffle, modeSym, palette);
    if (shuffleActiveT > 0.01f) {
        cp::fillEllipse(rt, RectF(layout.shuffle.X + layout.shuffle.Width * 0.5f - 2.0f,
                                  layout.modeDotY, 4.0f, 4.0f),
                        scaleAlpha(activeAccent, shuffleActiveT));
    }

    IDWriteTextFormat* skipSym = layout.fullBleed ? res.symbol16.Get() : res.symbol20.Get();
    IDWriteTextFormat* playSym = layout.fullBleed ? res.symbol20.Get() : res.symbol24.Get();
    drawButton(rt, dwrite, layout.previous, hitT(Hit::Previous), false, kGlyphPrevious,
               skipSym, palette, 0.0f, res.transport);
    drawButton(rt, dwrite, layout.play, hitT(Hit::Play), true,
               activePlaying ? kGlyphPause : kGlyphPlay, playSym, palette,
               hitT(Hit::Play), res.transport);
    drawButton(rt, dwrite, layout.next, hitT(Hit::Next), false, kGlyphNext, skipSym,
               palette, 0.0f, res.transport);

    drawGhostButton(rt, dwrite, layout.mute, hitT(Hit::Mute), app.animMuteActive.value, false,
                    app.muted ? kGlyphMute : kGlyphVolume,
                    layout.fullBleed ? res.symbol14.Get() : res.symbol16.Get(), palette);

    paintQueueSection(app, rt, dwrite, res, layout, palette, activePlaying);
}

void paint(App& app, const RECT& client, const RECT& dirty) {
    using crystune::paint::Repaint;
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;

    ID2D1HwndRenderTarget* previousHwndRt = app.device.hwndRt.Get();
    if (!app.device.ensureMain(app.hwnd, width, height)) return;
    if (previousHwndRt && app.device.hwndRt.Get() != previousHwndRt) {
        app.coverBitmap.Reset();
        app.coverBackdropBitmap.Reset();
        app.coverTarget.reset();
        app.coverStale = true;
    }

    const float uiScale = app.dpiScale > 0.1f ? app.dpiScale
                                              : uiScaleFor(app.hwnd, app.queueVisible);
    const UiLayout layout = currentLayout(app);
    const UiPalette palette = animatedPalette(app);
    IDWriteFactory* dwrite = app.device.dwrite.Get();
    if (!ensureUiFonts(app, app.paintResources, uiScale)) return;
    auto& res = app.paintResources;

    const D2D1_MATRIX_3X2_F scaleTransform = D2D1::Matrix3x2F::Scale(uiScale, uiScale);
    const D2D1_MATRIX_3X2_F identity = D2D1::Matrix3x2F::Identity();

    const auto drawFailed = [&](HRESULT hr) -> bool {
        if (hr != D2DERR_RECREATE_TARGET) return FAILED(hr);
        app.coverBitmap.Reset();
        app.coverBackdropBitmap.Reset();
        app.coverTarget.reset();
        app.coverStale = true;
        app.device.releaseTargets();
        app.pendingRepaint |= Repaint::Shell | Repaint::Scene | Repaint::Progress;
        InvalidateRect(app.hwnd, nullptr, FALSE);
        return true;
    };

    if (!app.device.shellValid || has(app.pendingRepaint, Repaint::Shell)) {
        ID2D1RenderTarget* rt = app.device.shellRt.Get();
        rt->BeginDraw();
        rt->SetTransform(scaleTransform);
        paintShellLayer(app, rt, palette);
        rt->SetTransform(identity);
        if (drawFailed(rt->EndDraw())) return;
        app.device.shellValid = true;
        app.device.sceneValid = false;
        app.pendingRepaint |= Repaint::Scene;
    }

    if (!app.device.sceneValid || has(app.pendingRepaint, Repaint::Scene)) {
        ComPtr<ID2D1Bitmap> shellBitmap;
        if (FAILED(app.device.shellRt->GetBitmap(&shellBitmap))) return;
        ID2D1RenderTarget* rt = app.device.sceneRt.Get();
        rt->BeginDraw();
        rt->SetTransform(identity);
        cp::blitBitmap(rt, shellBitmap.Get());
        rt->SetTransform(scaleTransform);
        paintSceneLayer(app, rt, dwrite, res, layout, palette);
        rt->SetTransform(identity);
        if (drawFailed(rt->EndDraw())) return;
        app.device.sceneValid = true;
        app.pendingRepaint |= Repaint::Progress;
    }

    const bool wantsProgress = has(app.pendingRepaint, Repaint::Progress);
    const bool overlayOnly =
        !has(app.pendingRepaint, Repaint::Scene) && !has(app.pendingRepaint, Repaint::Shell) &&
        wantsProgress && app.device.sceneValid;

    ComPtr<ID2D1Bitmap> sceneBitmap;
    if (FAILED(app.device.sceneRt->GetBitmap(&sceneBitmap))) return;
    ID2D1RenderTarget* rt = app.device.hwndRt.Get();
    rt->BeginDraw();
    rt->SetTransform(identity);
    if (overlayOnly) {
        const RECT pRect =
            crystune::paint::scaleLogicalPixelRect(layout.progressDirtyRect, uiScale, width, height);
        const RECT tRect =
            crystune::paint::scaleLogicalPixelRect(layout.timeDirtyRect, uiScale, width, height);
        const RECT vRect =
            crystune::paint::scaleLogicalPixelRect(layout.volumeDirtyRect, uiScale, width, height);
        RECT overlayUnion{};
        const auto uniteIfValid = [&](const RECT& r) {
            if (r.right > r.left && r.bottom > r.top) UnionRect(&overlayUnion, &overlayUnion, &r);
        };
        uniteIfValid(pRect);
        uniteIfValid(tRect);
        uniteIfValid(vRect);
        RECT blitBox = overlayUnion;
        if (dirty.right > dirty.left && dirty.bottom > dirty.top) {
            const RECT bounds{0, 0, width, height};
            RECT clampedDirty{};
            if (IntersectRect(&clampedDirty, &dirty, &bounds)) {
                if (overlayUnion.right > overlayUnion.left &&
                    overlayUnion.bottom > overlayUnion.top) {
                    UnionRect(&blitBox, &overlayUnion, &clampedDirty);
                } else {
                    blitBox = clampedDirty;
                }
            }
        }
        if (blitBox.right > blitBox.left && blitBox.bottom > blitBox.top) {
            const D2D1_RECT_F d2dBox = D2D1::RectF(
                static_cast<float>(blitBox.left), static_cast<float>(blitBox.top),
                static_cast<float>(blitBox.right), static_cast<float>(blitBox.bottom));
            cp::blitBitmapRect(rt, sceneBitmap.Get(), d2dBox, d2dBox);
        }
        auto drawOverlayClipped = [&](const RECT& r, auto&& fn) {
            if (r.right <= r.left || r.bottom <= r.top) return;
            rt->PushAxisAlignedClip(
                D2D1::RectF(static_cast<float>(r.left), static_cast<float>(r.top),
                            static_cast<float>(r.right), static_cast<float>(r.bottom)),
                D2D1_ANTIALIAS_MODE_ALIASED);
            rt->SetTransform(scaleTransform);
            fn();
            rt->SetTransform(identity);
            rt->PopAxisAlignedClip();
        };
        drawOverlayClipped(pRect, [&] {
            paintProgressLayer(app, rt, dwrite, res, layout, palette);
        });
        drawOverlayClipped(tRect, [&] {
            paintMiniTimeOverlay(app, rt, dwrite, res, layout, palette);
        });
        drawOverlayClipped(vRect, [&] {
            paintVolumeOverlay(app, rt, layout, palette);
        });
    } else {
        cp::blitBitmap(rt, sceneBitmap.Get());
        rt->SetTransform(scaleTransform);
        paintProgressLayer(app, rt, dwrite, res, layout, palette);
        paintMiniTimeOverlay(app, rt, dwrite, res, layout, palette);
        paintVolumeOverlay(app, rt, layout, palette);
        rt->SetTransform(identity);
    }
    if (drawFailed(rt->EndDraw())) return;
    app.firstFramePresented = true;
    app.pendingRepaint = Repaint::None;
}

void paint(App& app, const RECT& client) {
    paint(app, client, client);
}

void applyWindowTheme(HWND hwnd, const UiPalette& palette) {
    if (!hwnd) return;
    const int ncPolicy = 2;  // DWMNCRP_ENABLED
    DwmSetWindowAttribute(hwnd, 2, &ncPolicy, sizeof(ncPolicy));
    const BOOL dark = palette.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    const int corner = kDwmCornerRound;
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));
    const COLORREF border = kDwmColorDefault;
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
    const MARGINS margins{0, 0, 0, 1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);
}

void applyAllWindowThemes(App& app) {
    const UiPalette palette = effectivePalette(app);
    applyWindowTheme(app.hwnd, palette);
    applyWindowTheme(app.settingsHwnd, palette);
    applyWindowTheme(app.aboutHwnd, palette);
}

struct HotkeyGroupSpec {
    const wchar_t* titleZh;
    const wchar_t* titleEn;
    const crystune::settings::HotkeyAction* actions;
    size_t count;
};

constexpr crystune::settings::HotkeyAction kHotkeyPlaybackGroup[] = {
    crystune::settings::HotkeyAction::PlayPause,
    crystune::settings::HotkeyAction::Previous,
    crystune::settings::HotkeyAction::Next,
    crystune::settings::HotkeyAction::VolumeUp,
    crystune::settings::HotkeyAction::VolumeDown,
    crystune::settings::HotkeyAction::Mute,
    crystune::settings::HotkeyAction::Shuffle,
    crystune::settings::HotkeyAction::Repeat,
};
constexpr crystune::settings::HotkeyAction kHotkeySeekGroup[] = {
    crystune::settings::HotkeyAction::SeekBack,
    crystune::settings::HotkeyAction::SeekForward,
    crystune::settings::HotkeyAction::PrevChapter,
    crystune::settings::HotkeyAction::NextChapter,
};
constexpr crystune::settings::HotkeyAction kHotkeyWindowGroup[] = {
    crystune::settings::HotkeyAction::Open,
    crystune::settings::HotkeyAction::ToggleQueue,
    crystune::settings::HotkeyAction::ToggleMiniMode,
    crystune::settings::HotkeyAction::Settings,
    crystune::settings::HotkeyAction::Minimize,
    crystune::settings::HotkeyAction::MinimizeToTray,
    crystune::settings::HotkeyAction::Quit,
};
constexpr HotkeyGroupSpec kHotkeyGroups[3] = {
    {L"播放控制", L"Playback", kHotkeyPlaybackGroup, std::size(kHotkeyPlaybackGroup)},
    {L"进度与章节", L"Seek & Chapters", kHotkeySeekGroup, std::size(kHotkeySeekGroup)},
    {L"窗口与视图", L"Window & Views", kHotkeyWindowGroup, std::size(kHotkeyWindowGroup)},
};

SettingsLayout buildSettingsLayout(SettingsTab tab, float scrollY, float logicalWidth) {
    SettingsLayout layout;
    constexpr float kSidebarNavX = 12.0f;
    constexpr float kSidebarNavW = kSettingsSidebarW - 24.0f;
    constexpr float kSidebarNavH = 34.0f;
    constexpr float kSidebarNavStride = 40.0f;
    for (uint32_t i = 0; i < kSettingsTabCount; ++i) {
        layout.navTab[i] =
            RectF(kSidebarNavX, 60.0f + i * kSidebarNavStride, kSidebarNavW, kSidebarNavH);
    }

    constexpr float kPanePad = 22.0f;
    const float cardX = kSettingsSidebarW + kPanePad;
    const float cardRight = std::max(cardX + 300.0f, logicalWidth - kPanePad);
    layout.contentWidth = cardRight - cardX;
    layout.close = RectF(cardRight - 28.0f, 12.0f, 28.0f, 28.0f);
    if (tab == SettingsTab::Hotkeys) {
        layout.resetHotkeys = RectF(layout.close.X - 102.0f, 12.0f, 92.0f, 28.0f);
    } else if (tab == SettingsTab::General) {
        // Keep the action in the fixed header so the seven rows still fit at every DPI.
        layout.defaultPlayer = RectF(layout.close.X - 200.0f, 12.0f, 190.0f, 28.0f);
        layout.associationSummary = RectF(layout.defaultPlayer.X - 140.0f, 12.0f, 132.0f, 28.0f);
    }

    const float controlRight = cardRight - 14.0f;
    const float scrollOffset = (tab == SettingsTab::Hotkeys) ? scrollY : 0.0f;
    float y = kSettingsContentTop + 2.0f - scrollOffset;

    auto placeToggle = [&](float rowY, float rowH) {
        return RectF(controlRight - 40.0f, rowY + (rowH - 22.0f) * 0.5f, 40.0f, 22.0f);
    };
    auto placeSeg2 = [&](float rowY, float rowH, float totalW, RectF& trough, RectF& a,
                         RectF& b) {
        const float tx = controlRight - totalW;
        const float ty = rowY + (rowH - 28.0f) * 0.5f;
        trough = RectF(tx, ty, totalW, 28.0f);
        const float segW = (totalW - 6.0f) * 0.5f;
        a = RectF(tx + 2.0f, ty + 2.0f, segW, 24.0f);
        b = RectF(tx + 4.0f + segW, ty + 2.0f, segW, 24.0f);
    };
    auto placeSeg3 = [&](float rowY, float rowH, float w0, float w1, float w2,
                         RectF& trough, RectF& a, RectF& b, RectF& c) {
        constexpr float kPad = 2.0f;
        constexpr float kGap = 2.0f;
        const float totalW = w0 + w1 + w2 + kPad * 2.0f + kGap * 2.0f;
        const float tx = controlRight - totalW;
        const float ty = rowY + (rowH - 28.0f) * 0.5f;
        trough = RectF(tx, ty, totalW, 28.0f);
        a = RectF(tx + kPad, ty + 2.0f, w0, 24.0f);
        b = RectF(a.GetRight() + kGap, ty + 2.0f, w1, 24.0f);
        c = RectF(b.GetRight() + kGap, ty + 2.0f, w2, 24.0f);
    };

    if (tab == SettingsTab::Appearance) {
        layout.groupCount = 2;

        layout.groupLabelY[0] = y;
        y += 20.0f;
        layout.groupBox[0] = RectF(cardX, y, layout.contentWidth, 204.0f);
        constexpr float swatchSize = 26.0f;
        constexpr float swatchGap = 8.0f;
        const float swatchBlock =
            swatchSize * kAppIconVariantCount + swatchGap * (kAppIconVariantCount - 1);
        const float sx = controlRight - swatchBlock;
        const float sy = y + (54.0f - swatchSize) * 0.5f;
        for (uint32_t i = 0; i < kAppIconVariantCount; ++i) {
            layout.appIcon[i] =
                RectF(sx + i * (swatchSize + swatchGap), sy, swatchSize, swatchSize);
        }
        placeSeg3(y + 54.0f, 50.0f, 54.0f, 54.0f, 68.0f, layout.themeTrough, layout.cream,
                  layout.dark, layout.systemTheme);
        layout.solidBackgroundToggle = placeToggle(y + 104.0f, 50.0f);
        layout.coverBackdropToggle = placeToggle(y + 154.0f, 50.0f);
        y += 204.0f + 14.0f;

        layout.groupLabelY[1] = y;
        y += 20.0f;
        layout.groupBox[1] = RectF(cardX, y, layout.contentWidth, 150.0f);
        placeSeg2(y, 50.0f, 148.0f, layout.coverStyleTrough, layout.coverCard,
                  layout.coverFullBleed);
        placeSeg2(y + 50.0f, 50.0f, 160.0f, layout.queuePosTrough, layout.queueBottom,
                  layout.queueSide);
        {
            const float qrY = y + 100.0f + (50.0f - 28.0f) * 0.5f;
            constexpr float segW = 54.0f;
            constexpr float totalW = segW * 4.0f + 2.0f * 3.0f + 4.0f;  // 226
            const float tx = controlRight - totalW;
            layout.queueRightTrough = RectF(tx, qrY, totalW, 28.0f);
            layout.queueRightArtist = RectF(tx + 2.0f, qrY + 2.0f, segW, 24.0f);
            layout.queueRightFormat = RectF(tx + 4.0f + segW, qrY + 2.0f, segW, 24.0f);
            layout.queueRightFolder = RectF(tx + 6.0f + segW * 2.0f, qrY + 2.0f, segW, 24.0f);
            layout.queueRightNone = RectF(tx + 8.0f + segW * 3.0f, qrY + 2.0f, segW, 24.0f);
        }
        y += 150.0f;
    } else if (tab == SettingsTab::Playback) {
        layout.groupCount = 2;

        layout.groupLabelY[0] = y;
        y += 20.0f;
        layout.groupBox[0] = RectF(cardX, y, layout.contentWidth, 150.0f);
        {
            const float stY = y + (50.0f - 28.0f) * 0.5f;
            constexpr float stW = 124.0f;
            const float tx = controlRight - stW;
            layout.seekTrough = RectF(tx, stY, stW, 28.0f);
            layout.seekMinus = RectF(tx + 2.0f, stY + 2.0f, 30.0f, 24.0f);
            layout.seekValue = RectF(tx + 32.0f, stY + 2.0f, 60.0f, 24.0f);
            layout.seekPlus = RectF(tx + 92.0f, stY + 2.0f, 30.0f, 24.0f);
        }
        placeSeg2(y + 50.0f, 50.0f, 156.0f, layout.wheelTrough, layout.wheelVolume,
                  layout.wheelSeek);
        layout.numberKeySeekToggle = placeToggle(y + 100.0f, 50.0f);
        y += 150.0f + 14.0f;

        layout.groupLabelY[1] = y;
        y += 20.0f;
        layout.groupBox[1] = RectF(cardX, y, layout.contentWidth, 106.0f);
        layout.prefetchNextToggle = placeToggle(y, 50.0f);
        layout.cueAsPlaylistToggle = placeToggle(y + 50.0f, 56.0f);
        y += 106.0f;
    } else if (tab == SettingsTab::General) {
        layout.groupCount = 2;

        layout.groupLabelY[0] = y;
        y += 20.0f;
        layout.groupBox[0] = RectF(cardX, y, layout.contentWidth, 100.0f);
        placeSeg2(y, 50.0f, 164.0f, layout.languageTrough, layout.chinese, layout.english);
        placeSeg2(y + 50.0f, 50.0f, 164.0f, layout.startupTrough, layout.startupCentered,
                  layout.startupRemembered);
        y += 100.0f + 14.0f;

        layout.groupLabelY[1] = y;
        y += 20.0f;
        layout.groupBox[1] = RectF(cardX, y, layout.contentWidth, 250.0f);
        placeSeg2(y, 50.0f, 178.0f, layout.closeBehaviorTrough, layout.closeToTrayOn,
                  layout.closeToTrayOff);
        layout.singleInstanceToggle = placeToggle(y + 50.0f, 50.0f);
        layout.edgeSnapToggle = placeToggle(y + 100.0f, 50.0f);
        layout.autoCheckToggle = placeToggle(y + 150.0f, 50.0f);
        layout.updateOnExitToggle = placeToggle(y + 200.0f, 50.0f);
        y += 250.0f;
    } else {
        layout.groupCount = 3;
        layout.hotkeyHintY = y;
        y += 22.0f;
        constexpr float kHotkeyRowH = 34.0f;
        constexpr float keyW = 92.0f;
        constexpr float keyH = 24.0f;
        constexpr float keyGap = 8.0f;
        for (size_t g = 0; g < std::size(kHotkeyGroups); ++g) {
            layout.groupLabelY[g] = y;
            y += 20.0f;
            const float boxH = static_cast<float>(kHotkeyGroups[g].count) * kHotkeyRowH;
            layout.groupBox[g] = RectF(cardX, y, layout.contentWidth, boxH);
            for (size_t r = 0; r < kHotkeyGroups[g].count; ++r) {
                const uint32_t i = static_cast<uint32_t>(kHotkeyGroups[g].actions[r]);
                const float ry = y + static_cast<float>(r) * kHotkeyRowH + (kHotkeyRowH - keyH) * 0.5f;
                layout.hotkeyPrimary[i] =
                    RectF(controlRight - keyW * 2.0f - keyGap, ry, keyW, keyH);
                layout.hotkeySecondary[i] = RectF(controlRight - keyW, ry, keyW, keyH);
            }
            y += boxH + (g + 1 < std::size(kHotkeyGroups) ? 12.0f : 0.0f);
        }
    }

    layout.contentHeight = y + scrollOffset + kSettingsContentBottomPad;
    return layout;
}

SettingsHit settingsHitTest(const SettingsLayout& layout, float x, float y,
                            bool showingAssociations = false) {
    auto hitChoice = [&](SettingsHitKind kind, const RectF& rect) -> SettingsHit {
        if (contains(rect, x, y)) return SettingsHit{kind, 0, 0};
        return {};
    };
    if (contains(layout.close, x, y)) return {SettingsHitKind::Close, 0, 0};
    if (contains(layout.resetHotkeys, x, y)) return {SettingsHitKind::ResetHotkeys, 0, 0};
    if (contains(layout.defaultPlayer, x, y)) return {SettingsHitKind::DefaultPlayer, 0, 0};
    if (contains(layout.associationSummary, x, y)) return {SettingsHitKind::AssociationSummary, 0, 0};
    for (uint32_t i = 0; i < kSettingsTabCount; ++i) {
        if (contains(layout.navTab[i], x, y)) return {SettingsHitKind::Tab, i, 0};
    }
    // Only the header and navigation remain live in the read-only list.
    if (showingAssociations) return {SettingsHitKind::DismissAssociations};

    if (auto h = hitChoice(SettingsHitKind::SolidBackgroundToggle, layout.solidBackgroundToggle); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::CoverBackdropToggle, layout.coverBackdropToggle); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::Cream, layout.cream); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::Dark, layout.dark); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::SystemTheme, layout.systemTheme); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::CoverCard, layout.coverCard); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::CoverFullBleed, layout.coverFullBleed); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::QueueSide, layout.queueSide); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::QueueBottom, layout.queueBottom); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::QueueRightArtist, layout.queueRightArtist); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::QueueRightFormat, layout.queueRightFormat); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::QueueRightFolder, layout.queueRightFolder); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::QueueRightNone, layout.queueRightNone); h.kind != SettingsHitKind::None) return h;
    for (uint32_t i = 0; i < kAppIconVariantCount; ++i) {
        if (contains(layout.appIcon[i], x, y)) return {SettingsHitKind::AppIcon, i, 0};
    }

    if (auto h = hitChoice(SettingsHitKind::SeekMinus, layout.seekMinus); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::SeekPlus, layout.seekPlus); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::WheelVolume, layout.wheelVolume); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::WheelSeek, layout.wheelSeek); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::NumberKeySeekToggle, layout.numberKeySeekToggle); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::PrefetchNextToggle, layout.prefetchNextToggle); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::CueAsPlaylistToggle, layout.cueAsPlaylistToggle); h.kind != SettingsHitKind::None) return h;

    if (auto h = hitChoice(SettingsHitKind::Chinese, layout.chinese); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::English, layout.english); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::StartupCentered, layout.startupCentered); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::StartupRemembered, layout.startupRemembered); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::CloseToTrayOn, layout.closeToTrayOn); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::CloseToTrayOff, layout.closeToTrayOff); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::SingleInstanceToggle, layout.singleInstanceToggle); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::EdgeSnapToggle, layout.edgeSnapToggle); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::AutoCheckToggle, layout.autoCheckToggle); h.kind != SettingsHitKind::None) return h;
    if (auto h = hitChoice(SettingsHitKind::UpdateOnExitToggle, layout.updateOnExitToggle); h.kind != SettingsHitKind::None) return h;

    for (uint32_t i = 0; i < static_cast<uint32_t>(crystune::settings::HotkeyAction::Count); ++i) {
        if (contains(layout.hotkeyPrimary[i], x, y)) {
            return {SettingsHitKind::Hotkey, i, 0};
        }
        if (contains(layout.hotkeySecondary[i], x, y)) {
            return {SettingsHitKind::Hotkey, i, 1};
        }
    }
    return {};
}

enum class MicroIconKind : uint8_t { None = 0, CoverCard, CoverFull, QueueSide, QueueBottom };

void drawMicroWireframe(ID2D1RenderTarget* rt, const RectF& box, MicroIconKind kind,
                        const Color& stroke, const Color& accent) {
    if (kind == MicroIconKind::None) return;
    cp::drawRoundedStroke(rt, box, 1.5f, stroke, 1.0f);
    if (kind == MicroIconKind::CoverCard) {
        cp::fillRounded(rt, RectF(box.X + 2.0f, box.Y + 2.0f, 3.8f, 3.8f), 0.8f, accent);
    } else if (kind == MicroIconKind::CoverFull) {
        const float side = box.Height - 2.0f;
        cp::fillRounded(rt, RectF(box.X + 1.0f, box.Y + 1.0f, side, side), 0.8f, accent);
    } else if (kind == MicroIconKind::QueueSide) {
        cp::fillRounded(rt,
                        RectF(box.GetRight() - 4.8f, box.Y + 1.0f, 3.8f, box.Height - 2.0f), 0.6f,
                        accent);
    } else if (kind == MicroIconKind::QueueBottom) {
        cp::fillRounded(rt,
                        RectF(box.X + 1.0f, box.GetBottom() - 4.0f, box.Width - 2.0f, 3.0f), 0.6f,
                        accent);
    }
}

void drawSettingsTrough(ID2D1RenderTarget* rt, const RectF& rect, const UiPalette& palette,
                        float disabledT = 0.0f) {
    const float d = std::clamp(disabledT, 0.0f, 1.0f);
    const BYTE fillAlpha = static_cast<BYTE>(
        std::lround(palette.trough.GetA() * (1.0f - 0.42f * d)));
    cp::fillRounded(rt, rect, 7.0f, withAlpha(palette.trough, fillAlpha));
}

void drawSettingsSegmentPill(ID2D1RenderTarget* rt, const RectF& pillRect, const UiPalette& palette,
                             float disabledT = 0.0f) {
    if (pillRect.Width <= 1.0f || pillRect.Height <= 1.0f) return;
    const float d = std::clamp(disabledT, 0.0f, 1.0f);
    const float shadowScale = (palette.dark ? 0.56f : 0.48f) * (1.0f - 0.85f * d);
    if (shadowScale > 0.03f) {
        cp::drawRoundedShadow(rt, pillRect, 5.5f, scaleAlpha(palette.shadow, shadowScale), 2,
                              1.0f);
    }
    const Color disabledFill = palette.dark
        ? Color(36, palette.textPrimary.GetR(), palette.textPrimary.GetG(),
                palette.textPrimary.GetB())
        : Color(120, palette.segmentActive.GetR(), palette.segmentActive.GetG(),
                palette.segmentActive.GetB());
    cp::fillRounded(rt, pillRect, 5.5f, lerpColor(palette.segmentActive, disabledFill, d));
}

void drawSettingsSegmentItem(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, const RectF& rect,
                             float selectedT, float hoverT, const wchar_t* label,
                             cp::SettingsTextFormats& fonts, const UiPalette& palette,
                             float disabledT = 0.0f, MicroIconKind icon = MicroIconKind::None) {
    const float sel = std::clamp(selectedT, 0.0f, 1.0f);
    const float hov = std::clamp(hoverT, 0.0f, 1.0f);
    const float d = std::clamp(disabledT, 0.0f, 1.0f);
    const float hoverBg = hov * (1.0f - sel) * (1.0f - d);
    if (hoverBg > 0.01f) {
        cp::fillRounded(rt, rect, 5.5f, scaleAlpha(palette.controlHover, hoverBg));
    }

    const float focus = std::max(sel, hov * (1.0f - d));
    const Color enabledCol = lerpColor(palette.textSecondary, palette.textPrimary, focus);
    const Color dimCol(110, palette.textSecondary.GetR(), palette.textSecondary.GetG(),
                       palette.textSecondary.GetB());
    const Color textCol = lerpColor(enabledCol, dimCol, d);
    const Color activeAccent = palette.dark ? palette.accentSecondary : palette.accentStrong;
    const Color iconAccent = lerpColor(textCol, activeAccent, sel * (1.0f - d));
    const float prefix = icon == MicroIconKind::None ? 0.0f : 17.0f;
    const float left = fonts.controls.draw(rt, dwrite, fonts.option.Get(), label, rect, textCol,
                                           prefix);
    if (icon != MicroIconKind::None) {
        const RectF iconBox(left, rect.Y + (rect.Height - 9.0f) * 0.5f, 12.0f, 9.0f);
        drawMicroWireframe(rt, iconBox, icon, textCol, iconAccent);
    }
}

void drawSettingsToggle(ID2D1RenderTarget* rt, const RectF& rect, float onT, float hoverT,
                        const UiPalette& palette) {
    const float o = std::clamp(onT, 0.0f, 1.0f);
    const float h = std::clamp(hoverT, 0.0f, 1.0f);
    const float radius = rect.Height * 0.5f;
    const Color onTrack = palette.dark ? palette.accentSecondary : palette.accent;
    Color track = lerpColor(palette.track, onTrack, o);
    if (h > 0.01f) {
        const float delta = (palette.dark ? 16.0f : -10.0f) * h;
        const float extraA = (1.0f - o) * 28.0f * h;
        track = Color(
            static_cast<BYTE>(std::clamp<int>(
                static_cast<int>(std::lround(track.GetA() + extraA)), 0, 255)),
            static_cast<BYTE>(std::clamp<int>(
                static_cast<int>(std::lround(track.GetR() + delta)), 0, 255)),
            static_cast<BYTE>(std::clamp<int>(
                static_cast<int>(std::lround(track.GetG() + delta)), 0, 255)),
            static_cast<BYTE>(std::clamp<int>(
                static_cast<int>(std::lround(track.GetB() + delta)), 0, 255)));
    }
    cp::fillRounded(rt, rect, radius, track);

    const float knobD = rect.Height - 6.0f;
    const float minX = rect.X + 3.0f;
    const float maxX = rect.GetRight() - knobD - 3.0f;
    const RectF knob(minX + (maxX - minX) * o, rect.Y + 3.0f, knobD, knobD);
    cp::drawRoundedShadow(rt, knob, knobD * 0.5f,
                          scaleAlpha(palette.shadow, palette.dark ? 0.45f : 0.52f), 2, 1.0f);
    const Color offKnob = palette.dark
        ? Color(225, palette.textPrimary.GetR(), palette.textPrimary.GetG(),
                palette.textPrimary.GetB())
        : palette.panelTop;
    cp::fillEllipse(rt, knob, lerpColor(offKnob, palette.textOnAccent, o));
}

void drawSettingsStepper(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, const RectF& trough,
                         const RectF& minusRect, const RectF& valueRect, const RectF& plusRect,
                         float hoverMinusT, float hoverPlusT, const wchar_t* valueText,
                         IDWriteTextFormat* font, const UiPalette& palette) {
    drawSettingsTrough(rt, trough, palette);
    auto drawStepBtn = [&](const RectF& r, float hovT, const wchar_t* glyph) {
        const float h = std::clamp(hovT, 0.0f, 1.0f);
        if (h > 0.01f) {
            cp::fillRounded(rt, r, 5.5f, scaleAlpha(palette.controlHover, h));
        }
        drawCenteredLabel(rt, dwrite, font, glyph, r,
                          lerpColor(palette.textSecondary, palette.textPrimary, h));
    };
    drawStepBtn(minusRect, hoverMinusT, L"−");
    drawStepBtn(plusRect, hoverPlusT, L"+");
    const Color div(palette.dark ? 36 : 120, palette.panelBorder.GetR(), palette.panelBorder.GetG(),
                    palette.panelBorder.GetB());
    cp::fillRectGradient(rt, RectF(minusRect.GetRight(), trough.Y + 6.0f, 1.0f, trough.Height - 12.0f),
                         div, div, true);
    cp::fillRectGradient(rt, RectF(plusRect.X, trough.Y + 6.0f, 1.0f, trough.Height - 12.0f),
                         div, div, true);
    drawCenteredLabel(rt, dwrite, font, valueText, valueRect, palette.textPrimary);
}

void drawSettingsKeycap(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, const RectF& rect,
                        float captureT, float hoverT, bool empty, const wchar_t* label,
                        IDWriteTextFormat* font, const UiPalette& palette) {
    const float cap = std::clamp(captureT, 0.0f, 1.0f);
    const float hov = std::clamp(hoverT, 0.0f, 1.0f);
    const Color baseFill = empty
        ? Color(palette.dark ? 22 : 115, palette.control.GetR(), palette.control.GetG(),
                palette.control.GetB())
        : (palette.dark ? palette.control : palette.segmentActive);
    Color fill = lerpColor(baseFill, palette.controlHover, hov);
    fill = lerpColor(fill, palette.selectedSoft, cap);
    if (!empty && cap < 0.5f) {
        cp::drawRoundedShadow(rt, rect, 6.0f,
                              scaleAlpha(palette.shadow, palette.dark ? 0.40f : 0.35f), 2, 1.0f);
    }
    cp::fillRounded(rt, rect, 6.0f, fill);
    if (cap > 0.01f) {
        const Color ring = palette.dark ? palette.accentSecondary : palette.accentStrong;
        cp::drawRoundedStroke(rt, rect, 6.0f, scaleAlpha(ring, cap), 1.5f);
    }
    const Color textCol = empty
        ? lerpColor(palette.textSecondary, palette.textPrimary, std::max(hov, cap))
        : palette.textPrimary;
    drawCenteredLabel(rt, dwrite, font, label, rect, textCol);
}

// 设置窗口里的主题色块候选项：统一圆角方形，沿左下→右上斜切（左上浅色 / 右下深色），无字母角标、无实心边框。
void drawAppIconSwatch(ID2D1RenderTarget* rt, const RectF& rect, uint32_t variant, float selectedT,
                       float hoverT, const UiPalette& palette) {
    const float sel = std::clamp(selectedT, 0.0f, 1.0f);
    const float hov = std::clamp(hoverT, 0.0f, 1.0f);
    const ThemeSwatchPair pair = themeSwatchPairFor(variant);
    const float radius = rect.Height * 0.25f;
    cp::drawRoundedShadow(
        rt, rect, radius,
        scaleAlpha(palette.shadow, palette.dark ? (0.48f + 0.16f * hov) : (0.42f + 0.16f * hov)),
        2, 1.0f);
    cp::drawDiagonalSplitSwatch(rt, rect, radius, pair.lightHalf, pair.darkHalf, Color(0, 0, 0, 0),
                                false, hov * (1.0f - sel));
    if (sel > 0.01f) {
        const Color ring = palette.dark ? palette.accentSecondary : palette.accentStrong;
        const RectF outer(rect.X - 2.5f, rect.Y - 2.5f, rect.Width + 5.0f, rect.Height + 5.0f);
        cp::drawRoundedStroke(rt, outer, radius + 2.5f, scaleAlpha(ring, sel), 1.8f);
    }
}

void drawSettingsGroupCard(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, const RectF& box,
                           float labelY, const wchar_t* groupTitle, const float* rowHeights,
                           size_t rowCount, IDWriteTextFormat* groupFont, const UiPalette& palette) {
    if (groupFont && groupTitle && *groupTitle) {
        cp::drawText(rt, dwrite, groupFont, groupTitle,
                     RectF(box.X + 4.0f, labelY, box.Width - 8.0f, 16.0f), palette.textSecondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
    }
    cp::fillRounded(rt, box, 10.0f, palette.panelTop);
    cp::drawRoundedStroke(rt, box, 10.0f, palette.panelBorder, 1.0f);
    const Color divider(palette.dark ? 28 : 95, palette.panelBorder.GetR(),
                        palette.panelBorder.GetG(), palette.panelBorder.GetB());
    float ry = box.Y;
    for (size_t i = 0; i + 1 < rowCount; ++i) {
        ry += rowHeights[i];
        cp::fillRectGradient(rt, RectF(box.X + 14.0f, ry, box.Width - 28.0f, 1.0f), divider,
                             divider, false);
    }
}

void drawSettingsRowLabel(ID2D1RenderTarget* rt, IDWriteFactory* dwrite, float rowX, float rowY,
                          float rowH, float labelW, const wchar_t* title, const wchar_t* subtitle,
                          IDWriteTextFormat* titleFont, IDWriteTextFormat* bodyFont,
                          const UiPalette& palette, float disabledT = 0.0f) {
    const float d = std::clamp(disabledT, 0.0f, 1.0f);
    const Color titleDisabled(130, palette.textSecondary.GetR(), palette.textSecondary.GetG(),
                              palette.textSecondary.GetB());
    const Color subDisabled(95, palette.textSecondary.GetR(), palette.textSecondary.GetG(),
                            palette.textSecondary.GetB());
    const Color titleCol = lerpColor(palette.textPrimary, titleDisabled, d);
    const Color subCol = lerpColor(palette.textSecondary, subDisabled, d);
    const bool hasSub = bodyFont && subtitle && *subtitle;
    const float blockH = hasSub ? 34.0f : 18.0f;
    const float top = rowY + std::max(0.0f, (rowH - blockH) * 0.5f);
    if (titleFont && title && *title) {
        cp::drawText(rt, dwrite, titleFont, title, RectF(rowX + 14.0f, top, labelW, 18.0f),
                     titleCol, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                     true);
    }
    if (hasSub) {
        cp::drawText(rt, dwrite, bodyFont, subtitle,
                     RectF(rowX + 14.0f, top + 18.0f, labelW, 16.0f), subCol,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
    }
}

bool settingsHitsEqual(const SettingsHit& a, const SettingsHit& b) {
    return a.kind == b.kind && a.action == b.action && a.slot == b.slot;
}

std::wstring formatSeekStep(float seconds) {
    wchar_t buffer[32];
    swprintf_s(buffer, L"%.1f s", crystune::settings::clampSeekStepSeconds(seconds));
    return buffer;
}

void updateSettingsAnimTargets(App& app, bool snapAll = false) {
    auto& sa = app.settingsAnim;
    const auto applyTarget = [snapAll](AnimChannel& ch, float target) {
        if (snapAll) ch.snap(target);
        else ch.setTarget(target);
    };

    for (uint32_t i = 0; i < kSettingsTabCount; ++i) {
        applyTarget(sa.tabActive[i], static_cast<uint32_t>(app.settingsTab) == i ? 1.0f : 0.0f);
        applyTarget(sa.tabHover[i],
                    (app.settingsHover.kind == SettingsHitKind::Tab &&
                     app.settingsHover.action == i)
                        ? 1.0f
                        : 0.0f);
    }
    applyTarget(sa.closeHover, app.settingsHover.kind == SettingsHitKind::Close ? 1.0f : 0.0f);
    applyTarget(sa.resetHover,
                app.settingsHover.kind == SettingsHitKind::ResetHotkeys ? 1.0f : 0.0f);
    applyTarget(sa.defaultPlayerHover,
                app.settingsHover.kind == SettingsHitKind::DefaultPlayer ? 1.0f : 0.0f);
    applyTarget(sa.associationHover,
                app.settingsHover.kind == SettingsHitKind::AssociationSummary ? 1.0f : 0.0f);
    applyTarget(sa.seekMinusHover,
                app.settingsHover.kind == SettingsHitKind::SeekMinus ? 1.0f : 0.0f);
    applyTarget(sa.seekPlusHover,
                app.settingsHover.kind == SettingsHitKind::SeekPlus ? 1.0f : 0.0f);
    applyTarget(sa.themeDisabled, app.coverBackdrop ? 1.0f : 0.0f);

    for (uint32_t i = 0; i < kAppIconVariantCount; ++i) {
        applyTarget(sa.swatchSelected[i], app.appIconVariant == i ? 1.0f : 0.0f);
        applyTarget(sa.swatchHover[i],
                    settingsHitsEqual(app.settingsHover, {SettingsHitKind::AppIcon, i, 0})
                        ? 1.0f
                        : 0.0f);
    }

    auto setToggle = [&](SettingsToggleAnim& t, bool on, SettingsHitKind kind) {
        applyTarget(t.onT, on ? 1.0f : 0.0f);
        applyTarget(t.hoverT, app.settingsHover.kind == kind ? 1.0f : 0.0f);
    };
    setToggle(sa.solidBackground, app.solidBackground, SettingsHitKind::SolidBackgroundToggle);
    setToggle(sa.coverBackdrop, app.coverBackdrop, SettingsHitKind::CoverBackdropToggle);
    setToggle(sa.numberKeySeek, app.numberKeySeek, SettingsHitKind::NumberKeySeekToggle);
    setToggle(sa.prefetchNext, app.prefetchNextTrack, SettingsHitKind::PrefetchNextToggle);
    setToggle(sa.cueAsPlaylist, app.cueAsPlaylist, SettingsHitKind::CueAsPlaylistToggle);
    setToggle(sa.singleInstance, app.singleInstance, SettingsHitKind::SingleInstanceToggle);
    setToggle(sa.edgeSnap, app.edgeSnap, SettingsHitKind::EdgeSnapToggle);
    setToggle(sa.autoCheck, app.updater.autoCheck, SettingsHitKind::AutoCheckToggle);
    setToggle(sa.updateOnExit, app.updater.onExit, SettingsHitKind::UpdateOnExitToggle);

    auto setSegGroup = [&](SettingsSegmentGroupAnim& grp, size_t count, int activeIdx,
                           const RectF* rects, int hoverIdx) {
        if (activeIdx >= 0 && static_cast<size_t>(activeIdx) < count) {
            const RectF& r = rects[activeIdx];
            if (snapAll || !grp.initialized) {
                grp.pillX.snap(r.X);
                grp.pillW.snap(r.Width);
                grp.initialized = true;
            } else {
                grp.pillX.setTarget(r.X);
                grp.pillW.setTarget(r.Width);
            }
        }
        for (size_t i = 0; i < 4; ++i) {
            applyTarget(grp.segSelected[i],
                        (i < count && static_cast<int>(i) == activeIdx) ? 1.0f : 0.0f);
            applyTarget(grp.segHover[i],
                        (i < count && static_cast<int>(i) == hoverIdx) ? 1.0f : 0.0f);
        }
    };

    const SettingsLayout appL =
        buildSettingsLayout(SettingsTab::Appearance, 0.0f, kSettingsLogicalWidth);
    {
        const RectF rects[4] = {appL.cream, appL.dark, appL.systemTheme, {}};
        const int activeIdx = static_cast<int>(app.theme);
        int hoverIdx = -1;
        if (!app.coverBackdrop) {
            if (app.settingsHover.kind == SettingsHitKind::Cream) hoverIdx = 0;
            else if (app.settingsHover.kind == SettingsHitKind::Dark) hoverIdx = 1;
            else if (app.settingsHover.kind == SettingsHitKind::SystemTheme) hoverIdx = 2;
        }
        setSegGroup(sa.theme, 3, activeIdx, rects, hoverIdx);
    }
    {
        const RectF rects[4] = {appL.coverCard, appL.coverFullBleed, {}, {}};
        const int activeIdx = app.coverStyle == CoverPresentation::Card ? 0 : 1;
        int hoverIdx = -1;
        if (app.settingsHover.kind == SettingsHitKind::CoverCard) hoverIdx = 0;
        else if (app.settingsHover.kind == SettingsHitKind::CoverFullBleed) hoverIdx = 1;
        setSegGroup(sa.coverStyle, 2, activeIdx, rects, hoverIdx);
    }
    {
        const RectF rects[4] = {appL.queueBottom, appL.queueSide, {}, {}};
        const int activeIdx = app.queuePosition == QueuePosition::Bottom ? 0 : 1;
        int hoverIdx = -1;
        if (app.settingsHover.kind == SettingsHitKind::QueueBottom) hoverIdx = 0;
        else if (app.settingsHover.kind == SettingsHitKind::QueueSide) hoverIdx = 1;
        setSegGroup(sa.queuePos, 2, activeIdx, rects, hoverIdx);
    }
    {
        const RectF rects[4] = {appL.queueRightArtist, appL.queueRightFormat,
                                appL.queueRightFolder, appL.queueRightNone};
        const int activeIdx = static_cast<int>(app.queueRightInfo);
        int hoverIdx = -1;
        if (app.settingsHover.kind == SettingsHitKind::QueueRightArtist) hoverIdx = 0;
        else if (app.settingsHover.kind == SettingsHitKind::QueueRightFormat) hoverIdx = 1;
        else if (app.settingsHover.kind == SettingsHitKind::QueueRightFolder) hoverIdx = 2;
        else if (app.settingsHover.kind == SettingsHitKind::QueueRightNone) hoverIdx = 3;
        setSegGroup(sa.queueRight, 4, activeIdx, rects, hoverIdx);
    }

    const SettingsLayout playL =
        buildSettingsLayout(SettingsTab::Playback, 0.0f, kSettingsLogicalWidth);
    {
        const RectF rects[4] = {playL.wheelVolume, playL.wheelSeek, {}, {}};
        const int activeIdx =
            app.wheelMode == crystune::settings::WheelMode::Volume ? 0 : 1;
        int hoverIdx = -1;
        if (app.settingsHover.kind == SettingsHitKind::WheelVolume) hoverIdx = 0;
        else if (app.settingsHover.kind == SettingsHitKind::WheelSeek) hoverIdx = 1;
        setSegGroup(sa.wheelMode, 2, activeIdx, rects, hoverIdx);
    }

    const SettingsLayout genL =
        buildSettingsLayout(SettingsTab::General, 0.0f, kSettingsLogicalWidth);
    {
        const RectF rects[4] = {genL.chinese, genL.english, {}, {}};
        const int activeIdx = app.language == UiLanguage::Chinese ? 0 : 1;
        int hoverIdx = -1;
        if (app.settingsHover.kind == SettingsHitKind::Chinese) hoverIdx = 0;
        else if (app.settingsHover.kind == SettingsHitKind::English) hoverIdx = 1;
        setSegGroup(sa.language, 2, activeIdx, rects, hoverIdx);
    }
    {
        const RectF rects[4] = {genL.startupCentered, genL.startupRemembered, {}, {}};
        const int activeIdx = app.startupCentered ? 0 : 1;
        int hoverIdx = -1;
        if (app.settingsHover.kind == SettingsHitKind::StartupCentered) hoverIdx = 0;
        else if (app.settingsHover.kind == SettingsHitKind::StartupRemembered) hoverIdx = 1;
        setSegGroup(sa.startup, 2, activeIdx, rects, hoverIdx);
    }
    {
        const RectF rects[4] = {genL.closeToTrayOn, genL.closeToTrayOff, {}, {}};
        const int activeIdx = app.closeToTray ? 0 : 1;
        int hoverIdx = -1;
        if (app.settingsHover.kind == SettingsHitKind::CloseToTrayOn) hoverIdx = 0;
        else if (app.settingsHover.kind == SettingsHitKind::CloseToTrayOff) hoverIdx = 1;
        setSegGroup(sa.closeBehavior, 2, activeIdx, rects, hoverIdx);
    }

    constexpr size_t kHotkeyCount = static_cast<size_t>(crystune::settings::HotkeyAction::Count);
    for (size_t i = 0; i < kHotkeyCount; ++i) {
        for (uint32_t s = 0; s < 2; ++s) {
            const bool cap =
                app.capturingHotkeyAction == static_cast<int>(i) &&
                app.capturingHotkeySlot == static_cast<int>(s);
            const bool hov =
                settingsHitsEqual(app.settingsHover,
                                  {SettingsHitKind::Hotkey, static_cast<uint32_t>(i), s});
            applyTarget(sa.hotkeyCapture[i][s], cap ? 1.0f : 0.0f);
            applyTarget(sa.hotkeyHover[i][s], hov ? 1.0f : 0.0f);
        }
    }
}

void syncSettingsAnimationsImmediate(App& app) {
    updateSettingsAnimTargets(app, true);
}

template <typename Fn>
bool visitSettingsAnimChannels(SettingsAnimState& sa, Fn&& fn) {
    bool result = false;
    for (auto& ch : sa.tabActive) result |= fn(ch);
    for (auto& ch : sa.tabHover) result |= fn(ch);
    result |= fn(sa.closeHover);
    result |= fn(sa.resetHover);
    result |= fn(sa.defaultPlayerHover);
    result |= fn(sa.associationHover);
    result |= fn(sa.seekMinusHover);
    result |= fn(sa.seekPlusHover);
    for (auto& ch : sa.swatchSelected) result |= fn(ch);
    for (auto& ch : sa.swatchHover) result |= fn(ch);
    result |= fn(sa.themeDisabled);
    auto visitToggle = [&](SettingsToggleAnim& t) {
        result |= fn(t.onT);
        result |= fn(t.hoverT);
    };
    visitToggle(sa.solidBackground);
    visitToggle(sa.coverBackdrop);
    visitToggle(sa.numberKeySeek);
    visitToggle(sa.prefetchNext);
    visitToggle(sa.cueAsPlaylist);
    visitToggle(sa.singleInstance);
    visitToggle(sa.edgeSnap);
    visitToggle(sa.autoCheck);
    visitToggle(sa.updateOnExit);
    auto visitSeg = [&](SettingsSegmentGroupAnim& g) {
        result |= fn(g.pillX);
        result |= fn(g.pillW);
        for (auto& ch : g.segSelected) result |= fn(ch);
        for (auto& ch : g.segHover) result |= fn(ch);
    };
    visitSeg(sa.theme);
    visitSeg(sa.coverStyle);
    visitSeg(sa.queuePos);
    visitSeg(sa.queueRight);
    visitSeg(sa.wheelMode);
    visitSeg(sa.language);
    visitSeg(sa.startup);
    visitSeg(sa.closeBehavior);
    for (auto& row : sa.hotkeyHover) {
        result |= fn(row[0]);
        result |= fn(row[1]);
    }
    for (auto& row : sa.hotkeyCapture) {
        result |= fn(row[0]);
        result |= fn(row[1]);
    }
    return result;
}

void ensureSettingsAnimTimer(App& app) {
    updateSettingsAnimTargets(app, false);
    if (!app.settingsHwnd) return;
    const bool anyActive = visitSettingsAnimChannels(
        app.settingsAnim, [](AnimChannel& ch) { return ch.active; });
    if (anyActive && !app.settingsAnim.timerActive) {
        app.settingsAnim.lastTick = GetTickCount64();
        if (SetTimer(app.settingsHwnd, kSettingsAnimTimer, kSettingsAnimTimerMs, nullptr)) {
            app.settingsAnim.timerActive = true;
        }
    } else if (!anyActive && app.settingsAnim.timerActive) {
        KillTimer(app.settingsHwnd, kSettingsAnimTimer);
        app.settingsAnim.timerActive = false;
    }
}

void tickSettingsAnimations(App& app) {
    auto& sa = app.settingsAnim;
    const uint64_t now = GetTickCount64();
    const float dtMs =
        std::clamp(static_cast<float>(now - sa.lastTick), 1.0f, 50.0f);
    sa.lastTick = now;

    bool changed = false;
    bool anyActive = false;
    visitSettingsAnimChannels(sa, [&](AnimChannel& ch) {
        if (ch.advance(dtMs)) changed = true;
        if (ch.active) anyActive = true;
        return false;
    });

    if (changed && app.settingsHwnd) {
        InvalidateRect(app.settingsHwnd, nullptr, FALSE);
    }
    if (!anyActive && sa.timerActive && app.settingsHwnd) {
        KillTimer(app.settingsHwnd, kSettingsAnimTimer);
        sa.timerActive = false;
    }
}

const wchar_t* defaultPlayerLabel(const App& app) {
    return app.defaultPlayerRequest.valid()
        ? tr(app, L"正在打开系统设置…", L"Opening Settings…")
        : tr(app, L"设置默认文件关联", L"Set default file associations");
}

std::wstring associationLabel(const App& app) {
    if (!app.associations) return tr(app, L"正在检查…", L"Checking…");
    const auto& status = *app.associations;
    const auto total = std::to_wstring(status.formats.size());
    const auto unknown = status.count(AssociationState::Unknown);
    if (unknown == status.formats.size()) return tr(app, L"无法确认", L"Unavailable");
    if (status.complete())
        return app.language == UiLanguage::Chinese ? L"已全部关联" : L"All " + total + L" linked";
    const auto linked = std::to_wstring(status.count());
    if (unknown) {
        const auto missing = std::to_wstring(unknown);
        return app.language == UiLanguage::Chinese ? L"关联 " + linked + L" · 未知 " + missing
                                                  : linked + L" linked, " + missing + L" N/A";
    }
    const auto ratio = linked + L" / " + total;
    return app.language == UiLanguage::Chinese ? L"已关联 " + ratio : ratio + L" linked";
}

constexpr AssociationState kAssociationGroups[] = {
    AssociationState::Current, AssociationState::Other, AssociationState::Unknown};
constexpr size_t kFormatColumns = 6;
constexpr float kFormatRow = 28.0f;
constexpr float kFormatHeading = 26.0f;

RectF associationDetailsRect(const SettingsLayout& layout, const AssociationStatus& status) {
    // Omit empty groups and reserve space for the heading and footnote.
    float height = 64.0f;
    for (auto state : kAssociationGroups) {
        const size_t count = status.count(state);
        if (count) height += kFormatHeading + kFormatRow * ((count + kFormatColumns - 1) / kFormatColumns);
    }
    return RectF(layout.groupBox[0].X, kSettingsContentTop + 2.0f, layout.contentWidth, height);
}

void drawAssociationDetails(App& app, ID2D1RenderTarget* rt, const SettingsLayout& layout,
                            const UiPalette& palette) {
    const auto& status = *app.associations;
    const auto box = associationDetailsRect(layout, status);
    auto* dw = app.device.dwrite.Get();
    auto& fonts = app.settingsPaintResources;
    const auto accent = palette.dark ? palette.accentSecondary : palette.accentStrong;
    const auto background = palette.panelTop;
    cp::fillRounded(rt, box, 10.0f, background);
    cp::drawRoundedStroke(rt, box, 10.0f, palette.panelBorder);
    const float x = box.X + 14.0f, width = box.Width - 28.0f;
    cp::drawText(rt, dw, fonts.section.Get(),
                 tr(app, L"当前这份 Crystune 的文件关联", L"File associations for this copy of Crystune"),
                 RectF(x, box.Y + 9.0f, width, 20.0f), palette.textPrimary,
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
    const float step = width / kFormatColumns;
    float y = box.Y + 30.0f;
    for (auto state : kAssociationGroups) {
        if (!status.count(state)) continue;
        const bool linked = state == AssociationState::Current;
        const auto* heading = linked ? tr(app, L"已关联", L"Linked")
            : state == AssociationState::Other ? tr(app, L"未关联", L"Not linked")
                                              : tr(app, L"无法确认", L"Unknown");
        cp::drawText(rt, dw, fonts.group.Get(), heading, RectF(x, y, width, kFormatHeading),
                     linked ? accent : palette.textSecondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        y += kFormatHeading;
        size_t column = 0;
        for (size_t i = 0; i < status.formats.size(); ++i) {
            if (status.formats[i] != state) continue;
            const RectF cell(x + column * step, y, step - 6.0f, kFormatRow - 5.0f);
            cp::fillRounded(rt, cell, 6.0f, lerpColor(background, linked ? accent : palette.textPrimary,
                                                       linked ? 0.12f : 0.06f));
            fonts.controls.draw(rt, dw, fonts.option.Get(), crystune::defaults::kExtensions[i],
                                cell, linked ? accent : palette.textPrimary);
            if (++column == kFormatColumns) {
                column = 0;
                y += kFormatRow;
            }
        }
        if (column) y += kFormatRow;
    }
    cp::drawText(rt, dw, fonts.body.Get(),
                 tr(app, L"在 Windows「默认应用」中逐项选择，返回后自动刷新。",
                    L"Choose file types in Windows Default apps. This list refreshes on return."),
                 RectF(x, y + 4.0f, width, 18.0f), palette.textSecondary,
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
}

HRESULT paintSettingsToTarget(App& app, ID2D1RenderTarget* rt, float scale, float logicalWidth,
                              float logicalHeight) {
    if (!rt) return E_POINTER;
    if (!app.settingsAnim.theme.initialized) {
        syncSettingsAnimationsImmediate(app);
    }
    IDWriteFactory* dwrite = app.device.dwrite.Get();
    const UiPalette palette = animatedPalette(app);
    if (!ensureSettingsFonts(app, app.settingsPaintResources, scale)) return E_FAIL;
    auto& fonts = app.settingsPaintResources;
    if (!fonts.ready) return E_FAIL;

    const auto& sa = app.settingsAnim;
    const Color& primary = palette.textPrimary;
    const Color& secondary = palette.textSecondary;
    const bool chinese = app.language == UiLanguage::Chinese;
    const SettingsTab tab = app.settingsTab;
    const SettingsLayout layout = buildSettingsLayout(tab, app.settingsScroll, logicalWidth);
    const float maxScroll =
        tab == SettingsTab::Hotkeys
            ? std::max(0.0f, layout.contentHeight - (logicalHeight - 4.0f))
            : 0.0f;
    app.settingsScroll = std::clamp(app.settingsScroll, 0.0f, maxScroll);

    const wchar_t* tabTitles[kSettingsTabCount] = {
        tr(app, L"外观与布局", L"Appearance"),
        tr(app, L"播放与队列", L"Playback"),
        tr(app, L"常规与窗口", L"General"),
        tr(app, L"快捷键", L"Hotkeys"),
    };
    const wchar_t* tabGlyphs[kSettingsTabCount] = {
        kGlyphPalette,
        kGlyphPlay,
        kGlyphGeneral,
        kGlyphKeyboard,
    };

    rt->BeginDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    if (app.solidBackground) {
        rt->Clear(palette.shellTop.d2d());
    } else {
        cp::fillRectGradient(rt, RectF(-2.0f, -2.0f, logicalWidth + 4.0f, logicalHeight + 4.0f),
                             palette.shellTop, palette.shellBottom, true);
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        cp::radialGlow(rt, RectF(-90.0f, -100.0f, 320.0f, 260.0f),
                       static_cast<BYTE>(std::lround(16.0f + 10.0f * palette.darkT)),
                       palette.ambientGlow1.GetR(), palette.ambientGlow1.GetG(),
                       palette.ambientGlow1.GetB());
        cp::radialGlow(rt, RectF(logicalWidth - 260.0f, logicalHeight - 220.0f, 340.0f, 280.0f),
                       static_cast<BYTE>(std::lround(12.0f + 8.0f * palette.darkT)),
                       palette.ambientGlow2.GetR(), palette.ambientGlow2.GetG(),
                       palette.ambientGlow2.GetB());

        // Left navigation rail (aligned cleanly with Side Queue visual cadence)
        const BYTE railTopA =
            static_cast<BYTE>(std::lround(115.0f + (78.0f - 115.0f) * palette.darkT));
        const BYTE railBotA =
            static_cast<BYTE>(std::lround(135.0f + (96.0f - 135.0f) * palette.darkT));
        cp::fillRectGradient(rt, RectF(-2.0f, -2.0f, kSettingsSidebarW + 2.0f, logicalHeight + 4.0f),
                             withAlpha(palette.panelBottom, railTopA),
                             withAlpha(palette.panelBottom, railBotA), true);
    }
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const BYTE railDivA =
        static_cast<BYTE>(std::lround(130.0f + (45.0f - 130.0f) * palette.darkT));
    const Color railDivCol = withAlpha(palette.panelBorder, railDivA);
    cp::fillRectGradient(rt, RectF(kSettingsSidebarW, 0.0f, 1.0f, logicalHeight), railDivCol,
                         railDivCol, true);

    const Color activeAccent = palette.dark ? palette.accentSecondary : palette.accentStrong;
    drawCenteredGlyph(rt, dwrite, fonts.symbol.Get(), kGlyphSettings, RectF(16.0f, 16.0f, 20.0f, 20.0f),
                      activeAccent);
    cp::drawText(rt, dwrite, fonts.title.Get(), tr(app, L"设置", L"Settings"),
                 RectF(42.0f, 13.0f, kSettingsSidebarW - 50.0f, 26.0f), primary,
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);

    for (uint32_t i = 0; i < kSettingsTabCount; ++i) {
        const RectF& r = layout.navTab[i];
        const float activeT = sa.tabActive[i].value;
        const float hoverT = sa.tabHover[i].value;
        Color bg = lerpColor(withAlpha(palette.controlHover, 0), palette.controlHover, hoverT);
        bg = lerpColor(bg, palette.selectedSoft, activeT);
        if (bg.GetA() > 1) {
            cp::fillRounded(rt, r, 7.0f, bg);
        }
        const Color baseIconCol = lerpColor(secondary, primary, hoverT);
        const Color iconCol = lerpColor(baseIconCol, activeAccent, activeT);
        const Color textCol = lerpColor(secondary, primary, std::max(activeT, hoverT));
        drawCenteredGlyph(rt, dwrite, fonts.symbol.Get(), tabGlyphs[i],
                          RectF(r.X + 8.0f, r.Y + 7.0f, 20.0f, 20.0f), iconCol);
        cp::drawText(rt, dwrite, activeT > 0.5f ? fonts.section.Get() : fonts.body.Get(),
                     tabTitles[i], RectF(r.X + 32.0f, r.Y, r.Width - 38.0f, r.Height), textCol,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
    }

    cp::drawText(rt, dwrite, fonts.body.Get(),
                 tr(app, L"更改自动保存", L"Changes auto-save"),
                 RectF(16.0f, logicalHeight - 32.0f, kSettingsSidebarW - 32.0f, 18.0f),
                 Color(150, secondary.GetR(), secondary.GetG(), secondary.GetB()),
                 DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);

    // Scrollable / Clipped content viewport
    rt->PushAxisAlignedClip(
        RectF(kSettingsSidebarW + 1.0f, kSettingsContentTop,
              logicalWidth - kSettingsSidebarW - 1.0f, logicalHeight - kSettingsContentTop)
            .d2d(),
        D2D1_ANTIALIAS_MODE_ALIASED);

    const float cardX = layout.groupBox[0].X;
    const float cardW = layout.groupBox[0].Width;
    auto labelWidthFor = [&](float controlLeftX) {
        return std::max(100.0f, controlLeftX - (cardX + 14.0f) - 12.0f);
    };

    if (tab == SettingsTab::Appearance) {
        // Group 0: Theme Pack, Appearance Mode & Backdrop
        {
            const float heights[] = {54.0f, 50.0f, 50.0f, 50.0f};
            const RectF& box = layout.groupBox[0];
            drawSettingsGroupCard(rt, dwrite, box, layout.groupLabelY[0],
                                  tr(app, L"主题与背景", L"Theme & Backdrop"), heights, std::size(heights),
                                  fonts.group.Get(), palette);
            std::wstring sub = app.coverBackdrop || app.solidBackground
                ? tr(app, L"同步图标与强调色 · ", L"Icon & accent · ")
                : tr(app, L"同步图标与配色 · ", L"Icon & palette · ");
            sub += appIconVariantName(app.appIconVariant, chinese);
            drawSettingsRowLabel(rt, dwrite, cardX, box.Y, 54.0f,
                                 labelWidthFor(layout.appIcon[0].X),
                                 tr(app, L"主题风格", L"Theme"), sub.c_str(),
                                 fonts.section.Get(), fonts.body.Get(), palette);
            for (uint32_t i = 0; i < kAppIconVariantCount; ++i) {
                drawAppIconSwatch(rt, layout.appIcon[i], i, sa.swatchSelected[i].value,
                                  sa.swatchHover[i].value, palette);
            }

            const float themeDisabledT = sa.themeDisabled.value;
            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 54.0f, 50.0f, labelWidthFor(layout.themeTrough.X),
                tr(app, L"明暗模式", L"Appearance"),
                app.coverBackdrop
                    ? tr(app, L"开启封面背景时随封面自动适配",
                         L"Auto-adapted while cover backdrop is on")
                    : tr(app, L"浅色、深色或跟随系统外观",
                         L"Light, dark, or match Windows"),
                fonts.section.Get(), fonts.body.Get(), palette, themeDisabledT);
            drawSettingsTrough(rt, layout.themeTrough, palette, themeDisabledT);
            drawSettingsSegmentPill(
                rt, RectF(sa.theme.pillX.value, layout.themeTrough.Y + 2.0f, sa.theme.pillW.value,
                          24.0f),
                palette, themeDisabledT);
            drawSettingsSegmentItem(rt, dwrite, layout.cream, sa.theme.segSelected[0].value,
                                    sa.theme.segHover[0].value, tr(app, L"浅色", L"Light"),
                                    fonts, palette, themeDisabledT);
            drawSettingsSegmentItem(rt, dwrite, layout.dark, sa.theme.segSelected[1].value,
                                    sa.theme.segHover[1].value, tr(app, L"深色", L"Dark"),
                                    fonts, palette, themeDisabledT);
            drawSettingsSegmentItem(rt, dwrite, layout.systemTheme, sa.theme.segSelected[2].value,
                                    sa.theme.segHover[2].value,
                                    tr(app, L"跟随系统", L"System"), fonts, palette,
                                    themeDisabledT);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 104.0f, 50.0f,
                labelWidthFor(layout.solidBackgroundToggle.X),
                tr(app, L"黑白纯色背景", L"Monochrome background"),
                tr(app, L"只随明暗模式切换，开启后关闭封面色调",
                   L"Use white or charcoal instead of a cover tint"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.solidBackgroundToggle, sa.solidBackground.onT.value,
                               sa.solidBackground.hoverT.value, palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 154.0f, 50.0f,
                labelWidthFor(layout.coverBackdropToggle.X),
                tr(app, L"封面色调背景", L"Cover backdrop"),
                tr(app, L"柔和取色铺满正文区域并自动适配对比色",
                   L"Tint player area with cover art & auto contrast"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.coverBackdropToggle, sa.coverBackdrop.onT.value,
                               sa.coverBackdrop.hoverT.value, palette);
        }

        // Group 1: Interface Layout
        {
            const float heights[3] = {50.0f, 50.0f, 50.0f};
            const RectF& box = layout.groupBox[1];
            drawSettingsGroupCard(rt, dwrite, box, layout.groupLabelY[1],
                                  tr(app, L"界面形态", L"Interface Layout"), heights, 3,
                                  fonts.group.Get(), palette);
            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y, 50.0f, labelWidthFor(layout.coverStyleTrough.X),
                tr(app, L"封面样式", L"Cover style"),
                tr(app, L"小卡片或左侧大方形封面", L"Small card or large square cover"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsTrough(rt, layout.coverStyleTrough, palette);
            drawSettingsSegmentPill(
                rt, RectF(sa.coverStyle.pillX.value, layout.coverStyleTrough.Y + 2.0f,
                          sa.coverStyle.pillW.value, 24.0f),
                palette);
            drawSettingsSegmentItem(rt, dwrite, layout.coverCard, sa.coverStyle.segSelected[0].value,
                                    sa.coverStyle.segHover[0].value, tr(app, L"小", L"Small"),
                                    fonts, palette, 0.0f, MicroIconKind::CoverCard);
            drawSettingsSegmentItem(
                rt, dwrite, layout.coverFullBleed, sa.coverStyle.segSelected[1].value,
                sa.coverStyle.segHover[1].value, tr(app, L"大", L"Large"), fonts,
                palette, 0.0f, MicroIconKind::CoverFull);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 50.0f, 50.0f, labelWidthFor(layout.queuePosTrough.X),
                tr(app, L"队列位置", L"Queue position"),
                tr(app, L"展开在窗口下方或右侧", L"Expand on bottom or side"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsTrough(rt, layout.queuePosTrough, palette);
            drawSettingsSegmentPill(
                rt, RectF(sa.queuePos.pillX.value, layout.queuePosTrough.Y + 2.0f,
                          sa.queuePos.pillW.value, 24.0f),
                palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.queueBottom, sa.queuePos.segSelected[0].value,
                sa.queuePos.segHover[0].value, tr(app, L"下方", L"Bottom"), fonts,
                palette, 0.0f, MicroIconKind::QueueBottom);
            drawSettingsSegmentItem(rt, dwrite, layout.queueSide, sa.queuePos.segSelected[1].value,
                                    sa.queuePos.segHover[1].value, tr(app, L"右侧", L"Side"),
                                    fonts, palette, 0.0f, MicroIconKind::QueueSide);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 100.0f, 50.0f, labelWidthFor(layout.queueRightTrough.X),
                tr(app, L"队列辅助列", L"Queue metadata"),
                tr(app, L"行右侧展示的曲目信息", L"Right-column info on rows"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsTrough(rt, layout.queueRightTrough, palette);
            drawSettingsSegmentPill(
                rt, RectF(sa.queueRight.pillX.value, layout.queueRightTrough.Y + 2.0f,
                          sa.queueRight.pillW.value, 24.0f),
                palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.queueRightArtist, sa.queueRight.segSelected[0].value,
                sa.queueRight.segHover[0].value, tr(app, L"艺术家", L"Artist"),
                fonts, palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.queueRightFormat, sa.queueRight.segSelected[1].value,
                sa.queueRight.segHover[1].value, tr(app, L"格式", L"Format"),
                fonts, palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.queueRightFolder, sa.queueRight.segSelected[2].value,
                sa.queueRight.segHover[2].value, tr(app, L"文件夹", L"Folder"),
                fonts, palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.queueRightNone, sa.queueRight.segSelected[3].value,
                sa.queueRight.segHover[3].value, tr(app, L"无", L"None"), fonts,
                palette);
        }
    } else if (tab == SettingsTab::Playback) {
        // Group 0: Playback & Controls
        {
            const float heights[3] = {50.0f, 50.0f, 50.0f};
            const RectF& box = layout.groupBox[0];
            drawSettingsGroupCard(rt, dwrite, box, layout.groupLabelY[0],
                                  tr(app, L"进度与操控", L"Playback & Controls"), heights, 3,
                                  fonts.group.Get(), palette);
            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y, 50.0f, labelWidthFor(layout.seekTrough.X),
                tr(app, L"快进快退步长", L"Seek step"),
                tr(app, L"键盘或滚轮每次跳转的秒数", L"Step per keyboard or wheel seek"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsStepper(rt, dwrite, layout.seekTrough, layout.seekMinus, layout.seekValue,
                                layout.seekPlus, sa.seekMinusHover.value, sa.seekPlusHover.value,
                                formatSeekStep(app.seekStepSeconds).c_str(), fonts.option.Get(),
                                palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 50.0f, 50.0f, labelWidthFor(layout.wheelTrough.X),
                tr(app, L"鼠标滚轮", L"Mouse wheel"),
                tr(app, L"在主窗口滚动时调节音量或进度", L"Wheel behavior over main window"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsTrough(rt, layout.wheelTrough, palette);
            drawSettingsSegmentPill(
                rt, RectF(sa.wheelMode.pillX.value, layout.wheelTrough.Y + 2.0f,
                          sa.wheelMode.pillW.value, 24.0f),
                palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.wheelVolume, sa.wheelMode.segSelected[0].value,
                sa.wheelMode.segHover[0].value, tr(app, L"调节音量", L"Volume"),
                fonts, palette);
            drawSettingsSegmentItem(rt, dwrite, layout.wheelSeek, sa.wheelMode.segSelected[1].value,
                                    sa.wheelMode.segHover[1].value, tr(app, L"调节进度", L"Seek"),
                                    fonts, palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 100.0f, 50.0f,
                labelWidthFor(layout.numberKeySeekToggle.X),
                tr(app, L"数字键 1–9 跳转", L"Number-key seek"),
                tr(app, L"按 1–9 快速跳至 10%–90% 进度", L"Jump to 10%–90% of track"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.numberKeySeekToggle, sa.numberKeySeek.onT.value,
                               sa.numberKeySeek.hoverT.value, palette);
        }

        // Group 1: Queue & Decoding
        {
            const float heights[2] = {50.0f, 56.0f};
            const RectF& box = layout.groupBox[1];
            drawSettingsGroupCard(rt, dwrite, box, layout.groupLabelY[1],
                                  tr(app, L"列表与解码", L"Queue & Decoding"), heights, 2,
                                  fonts.group.Get(), palette);
            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y, 50.0f, labelWidthFor(layout.prefetchNextToggle.X),
                tr(app, L"预载下一首", L"Prefetch next"),
                tr(app, L"提前加载封面和音频，兼容曲目无缝衔接", L"Gapless playback for compatible tracks"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.prefetchNextToggle, sa.prefetchNext.onT.value,
                               sa.prefetchNext.hoverT.value, palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 50.0f, 56.0f,
                labelWidthFor(layout.cueAsPlaylistToggle.X),
                tr(app, L"CUE 作播放列表", L"CUE as playlist"),
                tr(app, L"关闭整轨分章显示；开启拆成队列曲目",
                   L"Off: chapters · On: split into queue items"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.cueAsPlaylistToggle, sa.cueAsPlaylist.onT.value,
                               sa.cueAsPlaylist.hoverT.value, palette);
        }
    } else if (tab == SettingsTab::General && app.showAssociationDetails && app.associations) {
        drawAssociationDetails(app, rt, layout, palette);
    } else if (tab == SettingsTab::General) {
        // Group 0: Interface & Startup
        {
            const float heights[2] = {50.0f, 50.0f};
            const RectF& box = layout.groupBox[0];
            drawSettingsGroupCard(rt, dwrite, box, layout.groupLabelY[0],
                                  tr(app, L"界面与启动", L"Interface & Startup"), heights, 2,
                                  fonts.group.Get(), palette);
            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y, 50.0f, labelWidthFor(layout.languageTrough.X),
                tr(app, L"界面语言", L"Language"),
                tr(app, L"即时切换菜单、设置与提示文字", L"Language used across the UI"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsTrough(rt, layout.languageTrough, palette);
            drawSettingsSegmentPill(
                rt, RectF(sa.language.pillX.value, layout.languageTrough.Y + 2.0f,
                          sa.language.pillW.value, 24.0f),
                palette);
            drawSettingsSegmentItem(rt, dwrite, layout.chinese, sa.language.segSelected[0].value,
                                    sa.language.segHover[0].value, L"简体中文", fonts,
                                    palette);
            drawSettingsSegmentItem(rt, dwrite, layout.english, sa.language.segSelected[1].value,
                                    sa.language.segHover[1].value, L"English", fonts,
                                    palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 50.0f, 50.0f, labelWidthFor(layout.startupTrough.X),
                tr(app, L"启动位置", L"Startup position"),
                tr(app, L"启动时主窗口显示在哪里", L"Initial window placement on launch"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsTrough(rt, layout.startupTrough, palette);
            drawSettingsSegmentPill(
                rt, RectF(sa.startup.pillX.value, layout.startupTrough.Y + 2.0f,
                          sa.startup.pillW.value, 24.0f),
                palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.startupCentered, sa.startup.segSelected[0].value,
                sa.startup.segHover[0].value, tr(app, L"始终居中", L"Center"), fonts,
                palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.startupRemembered, sa.startup.segSelected[1].value,
                sa.startup.segHover[1].value, tr(app, L"记住位置", L"Remember"),
                fonts, palette);
        }

        // Group 1: Window behavior and updates
        {
            const float heights[5] = {50.0f, 50.0f, 50.0f, 50.0f, 50.0f};
            const RectF& box = layout.groupBox[1];
            drawSettingsGroupCard(rt, dwrite, box, layout.groupLabelY[1],
                                  tr(app, L"窗口与更新", L"Window & Updates"), heights, 5,
                                  fonts.group.Get(), palette);
            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y, 50.0f, labelWidthFor(layout.closeBehaviorTrough.X),
                tr(app, L"关闭主窗口时", L"Close button"),
                tr(app, L"点击关闭按钮后的默认行为", L"Action when clicking Close"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsTrough(rt, layout.closeBehaviorTrough, palette);
            drawSettingsSegmentPill(
                rt, RectF(sa.closeBehavior.pillX.value, layout.closeBehaviorTrough.Y + 2.0f,
                          sa.closeBehavior.pillW.value, 24.0f),
                palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.closeToTrayOn, sa.closeBehavior.segSelected[0].value,
                sa.closeBehavior.segHover[0].value, tr(app, L"收起到托盘", L"Hide to tray"),
                fonts, palette);
            drawSettingsSegmentItem(
                rt, dwrite, layout.closeToTrayOff, sa.closeBehavior.segSelected[1].value,
                sa.closeBehavior.segHover[1].value, tr(app, L"直接退出", L"Quit app"),
                fonts, palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 50.0f, 50.0f,
                labelWidthFor(layout.singleInstanceToggle.X),
                tr(app, L"单实例复用窗口", L"Single instance"),
                tr(app, L"再次打开音频文件时沿用当前窗口",
                   L"Reuse this window when opening files"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.singleInstanceToggle, sa.singleInstance.onT.value,
                               sa.singleInstance.hoverT.value, palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 100.0f, 50.0f,
                labelWidthFor(layout.edgeSnapToggle.X),
                tr(app, L"屏幕边缘吸附", L"Screen edge snap"),
                tr(app, L"拖动窗口靠近任意屏幕边缘 10px 内自动贴边",
                   L"Snap windows to any display edge within 10px"),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.edgeSnapToggle, sa.edgeSnap.onT.value,
                               sa.edgeSnap.hoverT.value, palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 150.0f, 50.0f, labelWidthFor(layout.autoCheckToggle.X),
                tr(app, L"自动检查更新", L"Check for updates automatically"),
                tr(app, L"启动时及之后每 24 小时连接 GitHub，可在「关于」里更新",
                   L"Check GitHub at startup and every 24 hours. Update in About."),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.autoCheckToggle, sa.autoCheck.onT.value,
                               sa.autoCheck.hoverT.value, palette);

            drawSettingsRowLabel(
                rt, dwrite, cardX, box.Y + 200.0f, 50.0f, labelWidthFor(layout.updateOnExitToggle.X),
                tr(app, L"关闭软件时自动更新", L"Update automatically on exit"),
                tr(app, L"后台下载正式版，退出时安装。收起到托盘时不安装",
                   L"Install stable releases on quit. Hiding to the tray skips updates."),
                fonts.section.Get(), fonts.body.Get(), palette);
            drawSettingsToggle(rt, layout.updateOnExitToggle, sa.updateOnExit.onT.value,
                               sa.updateOnExit.hoverT.value, palette);
        }
    } else {
        // Hotkeys Tab
        cp::drawText(rt, dwrite, fonts.body.Get(),
                     tr(app, L"仅在本窗口生效 · 捕获时按 Backspace / Delete 清除",
                        L"Window-local · Press Backspace / Delete while capturing to clear"),
                     RectF(cardX + 4.0f, layout.hotkeyHintY, cardW - 8.0f, 16.0f), secondary,
                     DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        constexpr float kHotkeyRowH = 34.0f;
        const float keyLabelW = labelWidthFor(layout.hotkeyPrimary[0].X);
        for (size_t g = 0; g < std::size(kHotkeyGroups); ++g) {
            float heights[8]{};
            for (size_t r = 0; r < kHotkeyGroups[g].count; ++r) heights[r] = kHotkeyRowH;
            const RectF& box = layout.groupBox[g];
            drawSettingsGroupCard(
                rt, dwrite, box, layout.groupLabelY[g],
                chinese ? kHotkeyGroups[g].titleZh : kHotkeyGroups[g].titleEn, heights,
                kHotkeyGroups[g].count, fonts.group.Get(), palette);
            for (size_t r = 0; r < kHotkeyGroups[g].count; ++r) {
                const auto action = kHotkeyGroups[g].actions[r];
                const uint32_t i = static_cast<uint32_t>(action);
                const float ry = box.Y + static_cast<float>(r) * kHotkeyRowH;
                cp::drawText(rt, dwrite, fonts.body.Get(),
                             crystune::settings::actionLabel(action, chinese),
                             RectF(cardX + 14.0f, ry, keyLabelW, kHotkeyRowH), primary,
                             DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
                const bool capPrimary =
                    app.capturingHotkeyAction == static_cast<int>(i) && app.capturingHotkeySlot == 0;
                const bool capSecondary =
                    app.capturingHotkeyAction == static_cast<int>(i) && app.capturingHotkeySlot == 1;
                const auto& slots = app.hotkeys[i];
                const std::wstring pLabel =
                    capPrimary ? (chinese ? L"按下按键…" : L"Press key…")
                    : slots.primary.empty()
                        ? L"—"
                        : crystune::settings::formatChord(slots.primary, chinese);
                const std::wstring sLabel =
                    capSecondary ? (chinese ? L"按下按键…" : L"Press key…")
                    : slots.secondary.empty()
                        ? L"—"
                        : crystune::settings::formatChord(slots.secondary, chinese);
                drawSettingsKeycap(
                    rt, dwrite, layout.hotkeyPrimary[i], sa.hotkeyCapture[i][0].value,
                    sa.hotkeyHover[i][0].value, slots.primary.empty() && !capPrimary,
                    pLabel.c_str(), fonts.option.Get(), palette);
                drawSettingsKeycap(
                    rt, dwrite, layout.hotkeySecondary[i], sa.hotkeyCapture[i][1].value,
                    sa.hotkeyHover[i][1].value, slots.secondary.empty() && !capSecondary,
                    sLabel.c_str(), fonts.option.Get(), palette);
            }
        }
    }
    rt->PopAxisAlignedClip();

    // Right pane fixed header (masks scrolled hotkey content cleanly once scrolled)
    if (tab == SettingsTab::Hotkeys && app.settingsScroll > 0.5f) {
        cp::fillRectGradient(
            rt,
            RectF(kSettingsSidebarW + 1.0f, 0.0f, logicalWidth - kSettingsSidebarW - 1.0f,
                  kSettingsHeaderH),
            palette.shellTop, palette.shellTop, true);
        const Color hdiv(palette.dark ? 45 : 120, palette.panelBorder.GetR(),
                         palette.panelBorder.GetG(), palette.panelBorder.GetB());
        cp::fillRectGradient(
            rt,
            RectF(kSettingsSidebarW + 1.0f, kSettingsHeaderH - 1.0f,
                  logicalWidth - kSettingsSidebarW - 1.0f, 1.0f),
            hdiv, hdiv, false);
    }
    const float titleWidth = tab == SettingsTab::General
        ? layout.associationSummary.X - cardX - 8.0f : 260.0f;
    cp::drawText(rt, dwrite, fonts.title.Get(), tabTitles[static_cast<size_t>(tab)],
                 RectF(cardX, 13.0f, titleWidth, 26.0f), primary, DWRITE_TEXT_ALIGNMENT_LEADING,
                 DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);

    if (tab == SettingsTab::General) {
        const auto& summary = layout.associationSummary;
        const auto accent = palette.dark ? palette.accentSecondary : palette.accentStrong;
        const float emphasis = app.showAssociationDetails ? 1.0f : sa.associationHover.value;
        const auto text = app.associations && app.associations->complete()
            ? accent : lerpColor(secondary, accent, emphasis);
        cp::fillRounded(rt, summary, kShellRadius, scaleAlpha(accent, 0.11f * emphasis));
        const float iconX = fonts.controls.draw(rt, dwrite, fonts.option.Get(),
            associationLabel(app).c_str(), summary, text, app.associations ? 20.0f : 0.0f);
        if (app.associations)
            fonts.controls.draw(rt, dwrite, fonts.symbol.Get(),
                app.showAssociationDetails ? kGlyphCollapse : kGlyphExpand,
                RectF(iconX, summary.Y, 14.0f, summary.Height), text);

        const auto& button = layout.defaultPlayer;
        const float hover = sa.defaultPlayerHover.value;
        const auto ink = app.defaultPlayerRequest.valid() ? secondary : accent;
        cp::fillRounded(rt, button, kShellRadius,
                        lerpColor(palette.panelTop, ink, 0.08f + 0.10f * hover));
        cp::drawRoundedStroke(rt, button, kShellRadius, lerpColor(palette.panelBorder, ink, hover));
        // Center the complete icon and text pair, including localized labels.
        const float left = fonts.controls.draw(rt, dwrite, fonts.option.Get(), defaultPlayerLabel(app),
                                               button, ink, 22.0f);
        fonts.controls.draw(rt, dwrite, fonts.symbol.Get(), kGlyphOpenInNewWindow,
                            RectF(left, button.Y, 15.0f, button.Height), ink);
    }

    if (tab == SettingsTab::Hotkeys && layout.resetHotkeys.Width > 0.0f) {
        const float hoverResetT = sa.resetHover.value;
        cp::drawRoundedShadow(
            rt, layout.resetHotkeys, kShellRadius,
            scaleAlpha(palette.shadow, palette.dark ? 0.35f : 0.30f), 2, 1.0f);
        cp::fillRounded(rt, layout.resetHotkeys, kShellRadius,
                        lerpColor(palette.dark ? palette.control : palette.segmentActive,
                                  palette.controlHover, hoverResetT));
        const Color resetCol = lerpColor(secondary, primary, hoverResetT);
        drawCenteredGlyph(rt, dwrite, fonts.symbol.Get(), kGlyphReset,
                          RectF(layout.resetHotkeys.X + 8.0f, layout.resetHotkeys.Y + 4.0f,
                                18.0f, 20.0f),
                          resetCol);
        cp::drawText(rt, dwrite, fonts.option.Get(), tr(app, L"恢复默认", L"Reset"),
                     RectF(layout.resetHotkeys.X + 26.0f, layout.resetHotkeys.Y,
                           layout.resetHotkeys.Width - 32.0f, layout.resetHotkeys.Height),
                     resetCol, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    drawGhostButton(rt, dwrite, layout.close, sa.closeHover.value, 0.0f, true, kGlyphClose,
                    fonts.symbol.Get(), palette);

    if (maxScroll > 0.1f) {
        const float trackH = logicalHeight - kSettingsContentTop - 18.0f;
        const float viewH = logicalHeight - kSettingsContentTop;
        const float thumbH =
            std::max(28.0f, trackH * (viewH / std::max(viewH, layout.contentHeight - kSettingsContentTop)));
        const float thumbY =
            kSettingsContentTop + 4.0f + (trackH - thumbH) * (app.settingsScroll / maxScroll);
        cp::fillRounded(rt, RectF(logicalWidth - 10.0f, thumbY, 4.0f, thumbH), 2.0f,
                        palette.panelBorder);
    }

    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    return rt->EndDraw();
}

void paintSettings(App& app, const RECT& client) {
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;
    if (!app.device.ensureSettings(app.settingsHwnd, width, height)) return;

    const float scale = app.settingsDpiScale > 0.1f
        ? app.settingsDpiScale
        : crystune::ui::scaleForDpi(GetDpiForWindow(app.settingsHwnd));
    const float logicalWidth = width / scale;
    const float logicalHeight = height / scale;
    if (paintSettingsToTarget(app, app.device.settingsRt.Get(), scale, logicalWidth,
                              logicalHeight) == D2DERR_RECREATE_TARGET) {
        app.device.settingsRt.Reset();
        InvalidateRect(app.settingsHwnd, nullptr, FALSE);
    }
}

RectF aboutUpdateButton(float width) {
    return RectF(width - 194.0f, 19.0f, 166.0f, 32.0f);
}

bool aboutUpdateHit(float x, float y) {
    return contains(aboutUpdateButton(kAboutLogicalWidth), x, y);
}

RectF aboutReleasesLink(float width, float height) {
    return RectF(width - 132.0f, height - 36.0f, 104.0f, 30.0f);
}

bool aboutReleasesHit(float x, float y) {
    return contains(aboutReleasesLink(kAboutLogicalWidth, kAboutLogicalHeight), x, y);
}

void openReleases(const App& app) {
    ShellExecuteW(app.aboutHwnd, L"open", L"https://github.com/MitsukiJoe/Crystune/releases",
                  nullptr, nullptr, SW_SHOWNORMAL);
}

struct UpdateLabel {
    const wchar_t* button;
    std::wstring detail;
    bool busy = false;
};

UpdateLabel aboutUpdateLabel(const App& app) {
    using crystune::update::Phase;
    const auto& updater = app.updater;
    const auto* check = tr(app, L"检查更新", L"Check for updates");
    if (updater.cancelling()) return {tr(app, L"正在取消…", L"Cancelling…"), L"", true};
    const auto version = tr(app, updater.preview() ? L"预览版 " : L"正式版 ",
                            updater.preview() ? L"Preview " : L"Release ") + updater.version();
    switch (updater.phase()) {
    case Phase::Checking:
        return {tr(app, L"正在检查…", L"Checking…"), L"", true};
    case Phase::Current:
        return {check, tr(app, L"暂无可用更新", L"No updates available")};
    case Phase::Available:
    case Phase::Ready:
        return {tr(app, L"立即更新并重启", L"Update and restart"),
                updater.shouldInstall() && !updater.restartRequested()
                    ? tr(app, L"退出时安装 ", L"Ready on exit · ") + updater.version() : version};
    case Phase::Downloading:
        return {tr(app, L"下载并校验中…", L"Downloading…"), version, true};
    case Phase::CheckFailed:
        return {tr(app, L"重新检查", L"Check again"),
                tr(app, L"检查失败，请稍后重试", L"Check failed. Try again later.")};
    case Phase::DownloadFailed:
        return {tr(app, L"重新下载并重启", L"Retry and restart"),
                tr(app, L"下载或校验失败", L"Download or verification failed")};
    case Phase::Manual:
        return {tr(app, L"打开发行页", L"Open releases"),
                tr(app, L"无法替换程序，请手动更新", L"Cannot replace app. Update manually.")};
    default:
        return {check, updater.autoCheck ? L"" : tr(app, L"已关闭自动检查", L"Automatic checks off")};
    }
}

void activateUpdate(App& app) {
    if (app.updater.phase() == crystune::update::Phase::Manual) {
        openReleases(app);
        return;
    }
    app.updater.activate(GetTickCount64());
    if (app.aboutHwnd) InvalidateRect(app.aboutHwnd, nullptr, FALSE);
    if (app.updater.restartRequested()) requestAppQuit(app);
}

HRESULT paintAboutToTarget(App& app, ID2D1RenderTarget* rt, float scale, float logicalWidth,
                           float logicalHeight) {
    if (!rt) return E_POINTER;
    IDWriteFactory* dwrite = app.device.dwrite.Get();
    const UiPalette palette = animatedPalette(app);
    if (!ensureSettingsFonts(app, app.settingsPaintResources, scale)) return E_FAIL;
    auto& fonts = app.settingsPaintResources;

    const float contentWidth = logicalWidth - 72.0f;
    const float bodyWidth = std::max(120.0f, contentWidth - 36.0f);
    struct AboutBlock {
        const wchar_t* title;
        const wchar_t* body;
        ComPtr<IDWriteTextLayout> layout;
        float bodyHeight = 0.0f;
    };
    AboutBlock blocks[] = {
        {tr(app, L"轻量的本地音乐播放器", L"A lightweight player for local music"),
         tr(app,
            L"拖入音乐或 M3U / M3U8 即可播放。支持 CUE 分轨、媒体键、迷你窗口置顶、"
            L"纯色和封面色调背景。在「常规与窗口」管理文件关联。\n"
            L"Rust 解码，WASAPI 输出。兼容曲目预载后可无缝衔接。安装更新前会验证发布签名。",
            L"Drop in music or M3U/M3U8 playlists. Use CUE tracks, media keys, "
            L"a pinned mini player and solid or cover-tinted backgrounds. "
            L"Manage file associations in General.\n"
            L"Rust decoding, WASAPI output, gapless playback for compatible preloaded tracks and signed updates.")},
        {tr(app, L"支持的音频格式", L"Supported audio"),
         tr(app,
            L"有损　MP1 / MP2 / MP3、AAC-LC、Opus、Vorbis、Musepack\n"
            L"无损　FLAC、ALAC、TTA1、APE、WavPack（单、双声道 PCM）\n"
            L"WAV、AIFF、CAF 支持 PCM，WAV 还支持 IMA / MS ADPCM。\n"
            L"ADTS、M4A、MP4、Ogg、WebM、MKA、MKV 需包含支持的音轨。\n"
            L"WMA 或 ASF 文件中的 WMA 音轨由 Windows 系统解码器播放。",
            L"Lossy · MP1 / MP2 / MP3, AAC-LC, Opus, Vorbis, Musepack\n"
            L"Lossless · FLAC, ALAC, TTA1, APE, WavPack (mono or stereo PCM)\n"
            L"PCM in WAV, AIFF and CAF, plus IMA and MS ADPCM in WAV.\n"
            L"ADTS, M4A, MP4, Ogg, WebM, MKA and MKV need a supported audio track.\n"
            L"WMA audio in WMA or ASF files requires a Windows decoder.")},
        {tr(app, L"开源与致谢", L"Open source and credits"),
         tr(app,
            L"Crystune 自有代码采用 MIT 许可证。感谢 Symphonia、libopus、Musepack 等开源项目。\n"
            L"第三方声明见随附的 THIRD_PARTY_NOTICES.md。",
            L"Crystune’s own code is licensed under MIT. Thanks to Symphonia, libopus, "
            L"Musepack and other open source projects.\n"
            L"See THIRD_PARTY_NOTICES.md for details.")},
    };

    // Measure and draw the same layouts. Settings shares the font object, so apply
    // wrapping and alignment to each layout without changing the cached format.
    constexpr float cardPadding = 50.0f;
    constexpr float gap = 12.0f;
    const DWRITE_TRIMMING noTrim{DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0};
    float contentHeight = gap * (std::size(blocks) - 1);
    for (auto& block : blocks) {
        HRESULT hr = dwrite->CreateTextLayout(block.body, static_cast<UINT32>(wcslen(block.body)),
                                              fonts.body.Get(), bodyWidth, 8192.0f, &block.layout);
        if (FAILED(hr)) return hr;
        block.layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        block.layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        block.layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        block.layout->SetTrimming(&noTrim, nullptr);
        DWRITE_TEXT_METRICS metrics{};
        hr = block.layout->GetMetrics(&metrics);
        if (FAILED(hr)) return hr;
        block.bodyHeight = std::ceil(metrics.height);
        contentHeight += cardPadding + block.bodyHeight;
    }
    app.aboutContentHeight = contentHeight;
    const float viewH = logicalHeight - kAboutContentTop - kAboutContentBottomPad;
    const float maxScroll = std::max(0.0f, contentHeight - viewH);
    app.aboutScroll = std::clamp(app.aboutScroll, 0.0f, maxScroll);

    ComPtr<ID2D1SolidColorBrush> bodyBrush;
    const HRESULT brushResult = rt->CreateSolidColorBrush(palette.textSecondary.d2d(), &bodyBrush);
    if (FAILED(brushResult)) return brushResult;

    rt->BeginDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    cp::fillRectGradient(rt, RectF(-2, -2, logicalWidth + 4, logicalHeight + 4), palette.shellTop,
                         palette.shellBottom, true);

    rt->PushAxisAlignedClip(
        D2D1::RectF(0, kAboutContentTop - 2.0f, logicalWidth, logicalHeight - 40.0f),
        D2D1_ANTIALIAS_MODE_ALIASED);

    float y = kAboutContentTop - app.aboutScroll;
    for (const auto& block : blocks) {
        const float cardH = cardPadding + block.bodyHeight;
        const RectF card(28, y, contentWidth, cardH);
        cp::fillRounded(rt, card, kShellRadius, palette.panelTop);
        cp::drawRoundedStroke(rt, card, kShellRadius, palette.panelBorder, 1.0f);
        if (fonts.section) {
            cp::drawTextPoint(rt, dwrite, fonts.section.Get(), block.title, card.X + 16.0f,
                              card.Y + 12.0f, palette.textPrimary);
        }
        rt->DrawTextLayout(D2D1::Point2F(card.X + 16.0f, card.Y + 36.0f),
                           block.layout.Get(), bodyBrush.Get());
        y += cardH + gap;
    }
    rt->PopAxisAlignedClip();

    cp::fillRectGradient(rt, RectF(0, 0, logicalWidth, kAboutContentTop), palette.shellTop,
                         palette.shellTop, true);
    cp::drawCrystalLogo(rt, RectF(28, 24, 48, 48), animatedCrystalPalette(app), palette.dark);
    if (fonts.title) {
        cp::drawTextPoint(rt, dwrite, fonts.title.Get(), L"Crystune", 92, 26, palette.textPrimary);
    }
    if (fonts.body) {
        cp::drawText(rt, dwrite, fonts.body.Get(), CRYSTUNE_VERSION_W L" · Windows x64",
                     RectF(93, 54, 180, 20), palette.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING,
                     DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);
    }
    const auto update = aboutUpdateLabel(app);
    const RectF button = aboutUpdateButton(logicalWidth);
    const bool hover = app.updateHover && !update.busy;
    const auto ink = palette.dark ? palette.accentSecondary : palette.accentStrong;
    cp::fillRounded(rt, button, 8.0f, lerpColor(palette.panelTop, ink, hover ? 0.18f : 0.08f));
    const bool focused = app.aboutFocus == AboutFocus::Update;
    cp::drawRoundedStroke(rt, button, 8.0f, (focused || hover) ? ink : palette.panelBorder,
                          focused ? 2.0f : 1.0f);
    fonts.controls.draw(rt, dwrite, fonts.option.Get(), update.button, button,
                        update.busy ? palette.textSecondary : ink);
    cp::drawText(rt, dwrite, fonts.body.Get(), update.detail.c_str(),
                 RectF(button.X - 22.0f, 54.0f, button.Width + 44.0f, 20.0f), palette.textSecondary,
                 DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);

    if (maxScroll > 0.5f) {
        const float thumbH = std::max(28.0f, viewH * (viewH / contentHeight));
        const float thumbY =
            kAboutContentTop + (viewH - thumbH) * (app.aboutScroll / maxScroll);
        cp::fillRounded(rt, RectF(logicalWidth - 14.0f, thumbY, 4.0f, thumbH), 2.0f,
                        palette.panelBorder);
    }

    cp::fillRectGradient(rt, RectF(0, logicalHeight - 40.0f, logicalWidth, 40.0f),
                         palette.shellBottom, palette.shellBottom, true);
    if (fonts.body) {
        const auto* hint = maxScroll > 0.5f
            ? tr(app, L"滚轮浏览 · 按 Esc 关闭", L"Scroll to read · Press Esc to close")
            : tr(app, L"手动检查包含预览版 · 按 Esc 关闭", L"Manual checks include previews · Esc to close");
        const auto link = aboutReleasesLink(logicalWidth, logicalHeight);
        if (app.aboutFocus == AboutFocus::Releases)
            cp::drawRoundedStroke(rt, RectF(link.X - 4, link.Y, link.Width + 8, link.Height),
                                  6.0f, ink, 2.0f);
        cp::drawText(rt, dwrite, fonts.body.Get(), hint, RectF(28, link.Y, link.X - 36, link.Height),
                     palette.textSecondary, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        cp::drawText(rt, dwrite, fonts.body.Get(), L"GitHub Releases", link, ink,
                     DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    return rt->EndDraw();
}

void paintAbout(App& app, const RECT& client) {
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;
    if (!app.device.ensureAbout(app.aboutHwnd, width, height)) return;
    const float scale = crystune::ui::scaleForDpi(GetDpiForWindow(app.aboutHwnd));
    if (paintAboutToTarget(app, app.device.aboutRt.Get(), scale, width / scale,
                           height / scale) == D2DERR_RECREATE_TARGET) {
        app.device.releaseAboutTarget();
        InvalidateRect(app.aboutHwnd, nullptr, FALSE);
    }
}

void updateLocalizedWindowText(App& app) {
    updateWindowTitle(app);
    if (app.settingsHwnd) {
        setWindowTextIfChanged(app.settingsHwnd,
                               tr(app, L"Crystune 设置", L"Crystune Settings"));
    }
    if (app.aboutHwnd) {
        setWindowTextIfChanged(app.aboutHwnd, tr(app, L"关于 Crystune", L"About Crystune"));
    }
}

void clearHotkeyCapture(App& app) {
    app.capturingHotkeyAction = -1;
    app.capturingHotkeySlot = -1;
}

void toggleBackground(App& app, SettingsHitKind kind) {
    if (kind == SettingsHitKind::SolidBackgroundToggle) {
        app.solidBackground = !app.solidBackground;
        if (app.solidBackground) app.coverBackdrop = false;
    } else if (kind == SettingsHitKind::CoverBackdropToggle) {
        app.coverBackdrop = !app.coverBackdrop;
        if (app.coverBackdrop) app.solidBackground = false;
    }
}

AssociationStatus readAssociations() {
    WorkerComApartment apartment;
    if (FAILED(apartment.status)) return {};
    return crystune::defaults::queryAssociations(crystune::update::applicationPath());
}

bool showingAssociations(const App& app) {
    return app.settingsHwnd && app.settingsTab == SettingsTab::General && !app.shuttingDown;
}

void requestAssociationQuery(App& app, AssociationStatus (*read)() = readAssociations) {
    if (!showingAssociations(app)) return;
    if (app.associations) {
        app.associations.reset();
        app.showAssociationDetails = false;
        InvalidateRect(app.settingsHwnd, nullptr, FALSE);
    }
    // At most one Shell lookup in flight, even during rapid tab/activation
    // changes. A lookup begun before returning from Windows may be stale.
    if (app.associationQuery.valid()) {
        app.refreshAssociationsAgain = true;
        return;
    }
    try {
        // No window references or blocking future destructor on UI shutdown.
        std::packaged_task<AssociationStatus()> task(read);
        auto result = task.get_future();
        std::thread(std::move(task)).detach();
        app.associationQuery = std::move(result);
    } catch (...) {
        app.associations.emplace();
        InvalidateRect(app.settingsHwnd, nullptr, FALSE);
    }
}

void consumeAssociationQuery(App& app, AssociationStatus (*read)() = readAssociations) {
    auto& pending = app.associationQuery;
    if (!pending.valid() || pending.wait_for(std::chrono::milliseconds(0)) !=
                                std::future_status::ready) return;
    AssociationStatus result;
    try {
        result = pending.get();
    } catch (...) {}  // Failed lookups stay Unknown, distinct from no association.
    const bool again = app.refreshAssociationsAgain;
    app.refreshAssociationsAgain = false;
    if (!showingAssociations(app)) return;
    if (again) {
        requestAssociationQuery(app, read);
        return;
    }
    app.associations = result;
    InvalidateRect(app.settingsHwnd, nullptr, FALSE);
}

bool registerDefaultPlayer(bool chinese) {
    WorkerComApartment apartment;
    const auto exe = crystune::update::applicationPath();
    if (!crystune::defaults::registerPlayer(HKEY_CURRENT_USER, exe, chinese)) return false;
    // The shell can be busy. Wait for the association cache refresh only on this worker.
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSH, nullptr, nullptr);
    return true;
}

void defaultPlayerError(const App& app, bool registered) {
    const auto* message = registered
        ? tr(app, L"无法打开系统设置。请在 Windows 设置的「应用 → 默认应用」中选择 Crystune。",
             L"Open Windows Settings → Apps → Default apps and choose Crystune.")
        : tr(app, L"无法登记 Crystune。请检查当前用户权限，并确保程序在路径不含 % 的本地文件夹中。",
             L"Could not register Crystune. Check your permissions and use a local path without %.");
    MessageBoxW(app.settingsHwnd, message, L"Crystune", MB_OK | MB_ICONWARNING);
}

void requestDefaultPlayer(App& app, bool (*prepare)(bool) = registerDefaultPlayer) {
    if (app.shuttingDown || !app.settingsHwnd || app.defaultPlayerRequest.valid()) return;
    try {
        // Capture no window handles or App references. A portable folder might
        // live on a disconnected drive, and the user can close Settings at any time.
        std::packaged_task<bool(bool)> task(prepare);
        auto result = task.get_future();
        std::thread(std::move(task), app.language == UiLanguage::Chinese).detach();
        app.defaultPlayerRequest = std::move(result);
        app.showDefaultPlayerSettings = true;
        InvalidateRect(app.settingsHwnd, nullptr, FALSE);
        UpdateWindow(app.settingsHwnd);
    } catch (...) {
        defaultPlayerError(app, false);
    }
}

void consumeDefaultPlayerRequest(App& app) {
    auto& pending = app.defaultPlayerRequest;
    if (!pending.valid() || pending.wait_for(std::chrono::milliseconds(0)) !=
                                std::future_status::ready) return;
    bool registered = false;
    try {
        registered = pending.get();
    } catch (...) {}
    const bool navigate = app.showDefaultPlayerSettings;
    app.showDefaultPlayerSettings = false;
    if (!app.settingsHwnd || app.shuttingDown) return;
    InvalidateRect(app.settingsHwnd, nullptr, FALSE);
    if (!navigate || app.settingsTab != SettingsTab::General) return;
    // Re-registering a moved copy may have repaired existing paths, even
    // if Windows Settings cannot launch. Activation will refresh again.
    if (registered) requestAssociationQuery(app);
    // Only Windows can apply the user's choice. A successful launch says
    // nothing about the formats they will select in Settings.
    if (!registered || !crystune::defaults::openSettings([&](const wchar_t* uri) {
            SHELLEXECUTEINFOW info{sizeof(info)};
            info.fMask = SEE_MASK_FLAG_NO_UI;
            info.hwnd = app.settingsHwnd;
            info.lpVerb = L"open";
            info.lpFile = uri;
            info.nShow = SW_SHOWNORMAL;
            return ShellExecuteExW(&info) != FALSE;
        })) {
        defaultPlayerError(app, registered);
    }
}

void setAssociationDetails(App& app, bool show) {
    if (app.showAssociationDetails == show) return;
    app.showAssociationDetails = show;
    if (app.settingsHwnd) {
        InvalidateRect(app.settingsHwnd, nullptr, FALSE);
        UpdateWindow(app.settingsHwnd);
    }
}

void applySettingsChoice(App& app, SettingsHit hit) {
    using namespace crystune::settings;
    switch (hit.kind) {
    case SettingsHitKind::Close:
        clearHotkeyCapture(app);
        if (app.settingsHwnd) DestroyWindow(app.settingsHwnd);
        return;
    case SettingsHitKind::Tab:
        if (hit.action < kSettingsTabCount) {
            app.showAssociationDetails = false;
            app.settingsTab = static_cast<SettingsTab>(hit.action);
            if (app.settingsTab == SettingsTab::General) {
                requestAssociationQuery(app);
            } else {
                app.showDefaultPlayerSettings = false;
                app.associations.reset();
            }
            app.settingsScroll = 0.0f;
            app.settingsHover = {};
            clearHotkeyCapture(app);
            ensureSettingsAnimTimer(app);
            if (app.settingsHwnd) InvalidateRect(app.settingsHwnd, nullptr, FALSE);
        }
        return;
    case SettingsHitKind::ResetHotkeys:
        applyDefaults(app.hotkeys);
        break;
    case SettingsHitKind::DefaultPlayer:
        app.showAssociationDetails = false;
        requestDefaultPlayer(app);
        return;
    case SettingsHitKind::AssociationSummary:
        if (app.associations) setAssociationDetails(app, !app.showAssociationDetails);
        return;
    case SettingsHitKind::DismissAssociations:
        setAssociationDetails(app, false);
        return;
    case SettingsHitKind::StartupCentered: app.startupCentered = true; break;
    case SettingsHitKind::StartupRemembered: app.startupCentered = false; break;
    case SettingsHitKind::Chinese:
    case SettingsHitKind::English:
        app.language = hit.kind == SettingsHitKind::Chinese ? UiLanguage::Chinese
                                                           : UiLanguage::English;
        app.paintResources.reset();
        app.settingsPaintResources.reset();
        break;
    case SettingsHitKind::Cream:
        if (app.coverBackdrop) return;
        app.theme = ThemeMode::Cream;
        break;
    case SettingsHitKind::Dark:
        if (app.coverBackdrop) return;
        app.theme = ThemeMode::Dark;
        break;
    case SettingsHitKind::SystemTheme:
        if (app.coverBackdrop) return;
        app.theme = ThemeMode::System;
        break;
    case SettingsHitKind::SolidBackgroundToggle:
    case SettingsHitKind::CoverBackdropToggle:
        toggleBackground(app, hit.kind);
        break;
    case SettingsHitKind::CoverCard:
        app.coverStyle = CoverPresentation::Card;
        if (!app.miniMode) syncMainWindowSize(app);
        break;
    case SettingsHitKind::CoverFullBleed:
        app.coverStyle = CoverPresentation::FullBleed;
        if (!app.miniMode) syncMainWindowSize(app);
        break;
    case SettingsHitKind::QueueSide:
        app.queuePosition = QueuePosition::Side;
        clampQueueScroll(app);
        if (!app.miniMode && app.queueVisible) {
            ensureCurrentVisible(app);
            syncMainWindowSize(app);
        }
        break;
    case SettingsHitKind::QueueBottom:
        app.queuePosition = QueuePosition::Bottom;
        clampQueueScroll(app);
        if (!app.miniMode && app.queueVisible) {
            ensureCurrentVisible(app);
            syncMainWindowSize(app);
        }
        break;
    case SettingsHitKind::QueueRightArtist: app.queueRightInfo = QueueRightInfo::Artist; break;
    case SettingsHitKind::QueueRightFormat: app.queueRightInfo = QueueRightInfo::Format; break;
    case SettingsHitKind::QueueRightFolder: app.queueRightInfo = QueueRightInfo::Folder; break;
    case SettingsHitKind::QueueRightNone: app.queueRightInfo = QueueRightInfo::None; break;
    case SettingsHitKind::WheelVolume: app.wheelMode = WheelMode::Volume; break;
    case SettingsHitKind::WheelSeek: app.wheelMode = WheelMode::Seek; break;
    case SettingsHitKind::CloseToTrayOn: app.closeToTray = true; break;
    case SettingsHitKind::CloseToTrayOff: app.closeToTray = false; break;
    case SettingsHitKind::SingleInstanceToggle:
        app.singleInstance = !app.singleInstance;
        if (app.singleInstance) acquireSingleInstanceMutex(app);
        else releaseSingleInstanceMutex(app);
        break;
    case SettingsHitKind::EdgeSnapToggle:
        app.edgeSnap = !app.edgeSnap;
        break;
    case SettingsHitKind::AutoCheckToggle:
        app.updater.setAutoCheck(!app.updater.autoCheck, GetTickCount64());
        break;
    case SettingsHitKind::UpdateOnExitToggle:
        app.updater.setOnExit(!app.updater.onExit, GetTickCount64());
        break;
    case SettingsHitKind::NumberKeySeekToggle: app.numberKeySeek = !app.numberKeySeek; break;
    case SettingsHitKind::PrefetchNextToggle:
        app.prefetchNextTrack = !app.prefetchNextTrack;
        if (!app.prefetchNextTrack) invalidatePrefetch(app);
        break;
    case SettingsHitKind::CueAsPlaylistToggle: app.cueAsPlaylist = !app.cueAsPlaylist; break;
    case SettingsHitKind::AppIcon:
        if (hit.action < kAppIconVariantCount) {
            app.appIconVariant = hit.action;
            reloadAppIcons(app);
            applyAppIconToWindows(app);
        }
        break;
    case SettingsHitKind::SeekMinus:
        app.seekStepSeconds = clampSeekStepSeconds(app.seekStepSeconds - 0.1f);
        break;
    case SettingsHitKind::SeekPlus:
        app.seekStepSeconds = clampSeekStepSeconds(app.seekStepSeconds + 0.1f);
        break;
    case SettingsHitKind::Hotkey:
        app.capturingHotkeyAction = static_cast<int>(hit.action);
        app.capturingHotkeySlot = static_cast<int>(hit.slot);
        ensureSettingsAnimTimer(app);
        if (app.settingsHwnd) InvalidateRect(app.settingsHwnd, nullptr, FALSE);
        return;
    default:
        clearHotkeyCapture(app);
        return;
    }

    clearHotkeyCapture(app);
    saveSettings(app);
    app.settingsDirty = false;
    if (hit.kind == SettingsHitKind::Chinese || hit.kind == SettingsHitKind::English) {
        updateLocalizedWindowText(app);
    }
    startPaletteTransitionIfNeeded(app);
    const bool themeAppearanceChanged =
        hit.kind == SettingsHitKind::AppIcon ||
        hit.kind == SettingsHitKind::Cream || hit.kind == SettingsHitKind::Dark ||
        hit.kind == SettingsHitKind::SystemTheme || hit.kind == SettingsHitKind::SolidBackgroundToggle ||
        hit.kind == SettingsHitKind::CoverBackdropToggle;
    if (themeAppearanceChanged) {
        applyAllWindowThemes(app);
    }
    ensureAnimTimer(app);
    ensureSettingsAnimTimer(app);
    const bool shellChanged =
        themeAppearanceChanged ||
        hit.kind == SettingsHitKind::CoverCard || hit.kind == SettingsHitKind::CoverFullBleed ||
        hit.kind == SettingsHitKind::QueueSide || hit.kind == SettingsHitKind::QueueBottom;
    invalidateUi(app,
                 shellChanged
                     ? crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
                           crystune::paint::Repaint::Progress
                     : crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress,
                 true);
    if (app.settingsHwnd) InvalidateRect(app.settingsHwnd, nullptr, FALSE);
    if (app.aboutHwnd) InvalidateRect(app.aboutHwnd, nullptr, FALSE);
}

UINT dpiForMonitor(HMONITOR monitor, UINT fallbackDpi) {
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static const GetDpiForMonitorFn fn = []() -> GetDpiForMonitorFn {
        // Resolve dynamically so shcore.dll stays out of PE static imports.
        HMODULE mod = GetModuleHandleW(L"shcore.dll");
        if (!mod) mod = LoadLibraryW(L"shcore.dll");
        return mod ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(mod, "GetDpiForMonitor"))
                   : nullptr;
    }();
    UINT dpiX = 0;
    UINT dpiY = 0;
    if (fn && monitor && SUCCEEDED(fn(monitor, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)) &&
        dpiX > 0) {
        return dpiX;
    }
    return fallbackDpi ? fallbackDpi : crystune::ui::kBaseDpi;
}

std::vector<SnapMonitorRect> collectSnapMonitors(HWND hwnd) {
    struct EnumCtx {
        std::vector<SnapMonitorRect> monitors;
        UINT fallbackDpi = crystune::ui::kBaseDpi;
    } ctx;
    const UINT hwndDpi = hwnd ? GetDpiForWindow(hwnd) : 0;
    const UINT sysDpi = GetDpiForSystem();
    ctx.fallbackDpi = hwndDpi ? hwndDpi : (sysDpi ? sysDpi : crystune::ui::kBaseDpi);

    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR hMon, HDC, LPRECT, LPARAM lParam) -> BOOL {
            auto* out = reinterpret_cast<EnumCtx*>(lParam);
            MONITORINFO info{sizeof(info)};
            if (GetMonitorInfoW(hMon, &info)) {
                const UINT dpi = dpiForMonitor(hMon, out->fallbackDpi);
                const int snapPx =
                    std::max(1, crystune::ui::scaleLogicalPixel(kEdgeSnapLogicalPx, dpi));
                out->monitors.push_back(SnapMonitorRect{info.rcWork, snapPx});
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    return ctx.monitors;
}

bool snapWindowRectToWorkAreas(RECT& rect, const std::vector<SnapMonitorRect>& monitors) {
    int bestDx = 0;
    int bestDy = 0;
    int bestDistX = INT_MAX;
    int bestDistY = INT_MAX;
    bool snappedX = false;
    bool snappedY = false;

    for (const auto& m : monitors) {
        const int snap = m.snapPx;
        if (snap <= 0) continue;

        // Require orthogonal overlap strictly > snap so non-overlapping stacked monitors'
        // shared seams and <= snap corner overshoots never trigger phantom X/Y snaps.
        const LONG overlapY =
            std::min<LONG>(rect.bottom, m.work.bottom) - std::max<LONG>(rect.top, m.work.top);
        if (overlapY > snap) {
            const int dxLeft = static_cast<int>(m.work.left - rect.left);
            const int distLeft = std::abs(dxLeft);
            if (distLeft <= snap && distLeft < bestDistX) {
                bestDistX = distLeft;
                bestDx = dxLeft;
                snappedX = true;
            }
            const int dxRight = static_cast<int>(m.work.right - rect.right);
            const int distRight = std::abs(dxRight);
            if (distRight <= snap && distRight < bestDistX) {
                bestDistX = distRight;
                bestDx = dxRight;
                snappedX = true;
            }
        }

        const LONG overlapX =
            std::min<LONG>(rect.right, m.work.right) - std::max<LONG>(rect.left, m.work.left);
        if (overlapX > snap) {
            const int dyTop = static_cast<int>(m.work.top - rect.top);
            const int distTop = std::abs(dyTop);
            if (distTop <= snap && distTop < bestDistY) {
                bestDistY = distTop;
                bestDy = dyTop;
                snappedY = true;
            }
            const int dyBottom = static_cast<int>(m.work.bottom - rect.bottom);
            const int distBottom = std::abs(dyBottom);
            if (distBottom <= snap && distBottom < bestDistY) {
                bestDistY = distBottom;
                bestDy = dyBottom;
                snappedY = true;
            }
        }
    }

    if (!snappedX && !snappedY) return false;
    OffsetRect(&rect, bestDx, bestDy);
    return true;
}

void beginWindowDragSnap(HWND hwnd, WindowDragSnapState& state, POINT cursorPos,
                         bool mouseDown) {
    RECT wr{};
    if (!hwnd || !GetWindowRect(hwnd, &wr)) {
        state = {};
        return;
    }
    state.active = true;
    state.usingCursorAnchor = mouseDown;
    state.grabOffset = {cursorPos.x - wr.left, cursorPos.y - wr.top};
    state.rawRect = wr;
    state.lastReturned = wr;
    state.hasLastReturned = true;
    state.monitors = collectSnapMonitors(hwnd);
}

void beginWindowDragSnap(HWND hwnd, WindowDragSnapState& state) {
    POINT pt{};
    const bool gotCursor = GetCursorPos(&pt) != FALSE;
    const bool mouseDown =
        gotCursor && (((GetKeyState(VK_LBUTTON) | GetKeyState(VK_RBUTTON)) & 0x8000) != 0);
    beginWindowDragSnap(hwnd, state, pt, mouseDown);
}

void resyncWindowDragSnap(HWND hwnd, WindowDragSnapState& state) {
    if (!state.active || !hwnd) return;
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) return;
    state.rawRect = wr;
    state.lastReturned = wr;
    state.hasLastReturned = true;
    state.monitors = collectSnapMonitors(hwnd);
    if (state.usingCursorAnchor) {
        POINT pt{};
        if (GetCursorPos(&pt)) {
            state.grabOffset = {pt.x - wr.left, pt.y - wr.top};
        }
    }
}

void endWindowDragSnap(WindowDragSnapState& state) {
    state = {};
}

bool applyWindowMovingSnap(RECT& proposed, WindowDragSnapState& state,
                           const std::vector<SnapMonitorRect>& monitors,
                           const POINT* cursorPos) {
    const LONG width = proposed.right - proposed.left;
    const LONG height = proposed.bottom - proposed.top;
    if (!state.active) {
        return snapWindowRectToWorkAreas(proposed, monitors);
    }

    // Track the unsnapped drag rect independently of Windows's incremental WM_MOVING
    // proposals so dragging >= snapPx past a snapped edge detaches cleanly instead of sticking.
    if (state.usingCursorAnchor && cursorPos) {
        const LONG rawLeft = cursorPos->x - state.grabOffset.x;
        const LONG rawTop = cursorPos->y - state.grabOffset.y;
        state.rawRect = RECT{rawLeft, rawTop, rawLeft + width, rawTop + height};
    } else {
        const LONG dx = state.hasLastReturned ? (proposed.left - state.lastReturned.left) : 0;
        const LONG dy = state.hasLastReturned ? (proposed.top - state.lastReturned.top) : 0;
        const LONG rawLeft = state.rawRect.left + dx;
        const LONG rawTop = state.rawRect.top + dy;
        state.rawRect = RECT{rawLeft, rawTop, rawLeft + width, rawTop + height};
    }

    RECT candidate = state.rawRect;
    snapWindowRectToWorkAreas(candidate, monitors);
    proposed = candidate;
    state.lastReturned = candidate;
    state.hasLastReturned = true;
    return true;
}

bool handleWindowMovingSnap(HWND hwnd, RECT& proposed, WindowDragSnapState& state) {
    POINT pt{};
    const POINT* cursorPtr =
        (state.active && state.usingCursorAnchor && GetCursorPos(&pt)) ? &pt : nullptr;
    if (state.monitors.empty()) state.monitors = collectSnapMonitors(hwnd);
    return applyWindowMovingSnap(proposed, state, state.monitors, cursorPtr);
}

LRESULT CALLBACK aboutWndProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto create = reinterpret_cast<CREATESTRUCTW*>(lp);
        app = static_cast<App*>(create->lpCreateParams);
        app->aboutHwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app) return DefWindowProcW(hwnd, message, wp, lp);

    switch (message) {
    case WM_CREATE:
        applyWindowTheme(hwnd, effectivePalette(*app));
        if (app->appIconBig) {
            SendMessageW(hwnd, WM_SETICON, ICON_BIG,
                         reinterpret_cast<LPARAM>(app->appIconBig));
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                         reinterpret_cast<LPARAM>(
                             app->appIconSmall ? app->appIconSmall : app->appIconBig));
        }
        return 0;
    case WM_NCCALCSIZE: return 0;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_NCLBUTTONDBLCLK: return 0;
    case WM_NCACTIVATE:
        return IsIconic(hwnd) ? DefWindowProcW(hwnd, message, wp, lp) : TRUE;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_SIZE || (wp & 0xFFF0) == SC_MAXIMIZE) return 0;
        return DefWindowProcW(hwnd, message, wp, lp);
    case WM_DPICHANGED: {
        const UINT dpi = HIWORD(wp);
        resizeForDpi(hwnd, static_cast<int>(kAboutLogicalWidth),
                     static_cast<int>(kAboutLogicalHeight), dpi,
                     reinterpret_cast<const RECT*>(lp));
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_NCPAINT: return 0;
    case WM_MOUSEWHEEL: {
        const float scale = crystune::ui::scaleForDpi(GetDpiForWindow(hwnd));
        const float viewH = kAboutLogicalHeight - kAboutContentTop - kAboutContentBottomPad;
        const float maxScroll = std::max(0.0f, app->aboutContentHeight - viewH);
        const int delta = GET_WHEEL_DELTA_WPARAM(wp);
        const float scroll =
            std::clamp(app->aboutScroll - static_cast<float>(delta) / scale * 0.35f, 0.0f,
                       maxScroll);
        if (scroll == app->aboutScroll) return 0;
        app->aboutScroll = scroll;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        RECT client{};
        GetClientRect(hwnd, &client);
        paintAbout(*app, client);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        const float scale = crystune::ui::scaleForDpi(GetDpiForWindow(hwnd));
        const float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
        const bool hover = aboutUpdateHit(x, y);
        if (app->updateHover != hover) {
            app->updateHover = hover;
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            if (hover) TrackMouseEvent(&track);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (aboutReleasesHit(x, y) || (hover && !app->updater.busy()))
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return 0;
    }
    case WM_MOUSELEAVE:
        app->updateHover = false;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        const float scale = crystune::ui::scaleForDpi(GetDpiForWindow(hwnd));
        const float x = GET_X_LPARAM(lp) / scale, y = GET_Y_LPARAM(lp) / scale;
        app->aboutFocus = AboutFocus::None;
        InvalidateRect(hwnd, nullptr, FALSE);
        if (aboutUpdateHit(x, y)) activateUpdate(*app);
        else if (aboutReleasesHit(x, y)) openReleases(*app);
        else DestroyWindow(hwnd);
        return 0;
    }
    case WM_KILLFOCUS:
        app->aboutFocus = AboutFocus::None;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (lp & (1LL << 30)) return 0;
        if (wp == VK_TAB) {
            const bool reverse = GetKeyState(VK_SHIFT) < 0;
            const bool toUpdate = app->aboutFocus == AboutFocus::Releases ||
                                  (app->aboutFocus == AboutFocus::None && !reverse);
            app->aboutFocus = toUpdate && !app->updater.busy()
                ? AboutFocus::Update : AboutFocus::Releases;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (wp == VK_RETURN || wp == VK_SPACE) {
            // Space is also Play/Pause. Require explicit keyboard focus and
            // consume it once so checking cannot arm a subsequent install.
            const auto focus = app->aboutFocus;
            app->aboutFocus = AboutFocus::None;
            InvalidateRect(hwnd, nullptr, FALSE);
            if (focus == AboutFocus::Update) activateUpdate(*app);
            else if (focus == AboutFocus::Releases) openReleases(*app);
        } else if (wp == VK_ESCAPE) DestroyWindow(hwnd);
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (app->aboutHwnd == hwnd) app->aboutHwnd = nullptr;
        app->aboutFocus = AboutFocus::None;
        app->updateHover = false;
        app->aboutScroll = 0.0f;
        app->device.releaseAboutTarget();
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wp, lp);
    }
}

LRESULT CALLBACK settingsWndProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto create = reinterpret_cast<CREATESTRUCTW*>(lp);
        app = static_cast<App*>(create->lpCreateParams);
        app->settingsHwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app) return DefWindowProcW(hwnd, message, wp, lp);

    switch (message) {
    case WM_CREATE:
        app->settingsDpiScale = crystune::ui::scaleForDpi(GetDpiForWindow(hwnd));
        syncSettingsAnimationsImmediate(*app);
        applyWindowTheme(hwnd, effectivePalette(*app));
        if (app->appIconBig) {
            SendMessageW(hwnd, WM_SETICON, ICON_BIG,
                         reinterpret_cast<LPARAM>(app->appIconBig));
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                         reinterpret_cast<LPARAM>(
                             app->appIconSmall ? app->appIconSmall : app->appIconBig));
        }
        return 0;
    case WM_NCCALCSIZE: return 0;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_NCLBUTTONDBLCLK: return 0;
    case WM_NCACTIVATE:
        return IsIconic(hwnd) ? DefWindowProcW(hwnd, message, wp, lp) : TRUE;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) setAssociationDetails(*app, false);
        else if (!HIWORD(wp)) requestAssociationQuery(*app);
        return DefWindowProcW(hwnd, message, wp, lp);
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_SIZE || (wp & 0xFFF0) == SC_MAXIMIZE) return 0;
        return DefWindowProcW(hwnd, message, wp, lp);
    case WM_ENTERSIZEMOVE:
        beginWindowDragSnap(hwnd, app->settingsDragSnap);
        return 0;
    case WM_EXITSIZEMOVE:
        endWindowDragSnap(app->settingsDragSnap);
        return 0;
    case WM_MOVING:
        if (app->edgeSnap && lp &&
            handleWindowMovingSnap(hwnd, *reinterpret_cast<RECT*>(lp), app->settingsDragSnap)) {
            return TRUE;
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    case WM_DPICHANGED: {
        const UINT dpi = HIWORD(wp);
        app->settingsDpiScale = crystune::ui::scaleForDpi(dpi);
        resizeForDpi(hwnd, static_cast<int>(kSettingsLogicalWidth),
                     static_cast<int>(kSettingsLogicalHeight), dpi,
                     reinterpret_cast<const RECT*>(lp));
        resyncWindowDragSnap(hwnd, app->settingsDragSnap);
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE: {
        app->settingsDpiScale = crystune::ui::scaleForDpi(GetDpiForWindow(hwnd));
        const bool nextDark = systemUsesDarkTheme();
        if (nextDark != app->systemDarkTheme) {
            app->systemDarkTheme = nextDark;
            startPaletteTransitionIfNeeded(*app);
            applyAllWindowThemes(*app);
            ensureAnimTimer(*app);
            ensureSettingsAnimTimer(*app);
            invalidateUi(*app, crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
                                   crystune::paint::Repaint::Progress);
            if (app->aboutHwnd) InvalidateRect(app->aboutHwnd, nullptr, FALSE);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_TIMER:
        if (wp == kSettingsAnimTimer) {
            tickSettingsAnimations(*app);
            return 0;
        }
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_NCPAINT: return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        RECT client{};
        GetClientRect(hwnd, &client);
        paintSettings(*app, client);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        const float scale = uiScaleFor(hwnd, false);
        RECT client{};
        GetClientRect(hwnd, &client);
        const float viewW = (client.right - client.left) / scale;
        const float viewH = (client.bottom - client.top) / scale;
        const SettingsLayout layout =
            buildSettingsLayout(app->settingsTab, app->settingsScroll, viewW);
        const float maxScroll = app->settingsTab == SettingsTab::Hotkeys
            ? std::max(0.0f, layout.contentHeight - (viewH - 4.0f))
            : 0.0f;
        const int delta = GET_WHEEL_DELTA_WPARAM(wp);
        app->settingsScroll =
            std::clamp(app->settingsScroll - static_cast<float>(delta) / scale * 0.35f, 0.0f,
                       maxScroll);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tracking);
        const float scale = uiScaleFor(hwnd, false);
        RECT client{};
        GetClientRect(hwnd, &client);
        const float viewW = (client.right - client.left) / scale;
        const SettingsLayout layout =
            buildSettingsLayout(app->settingsTab, app->settingsScroll, viewW);
        const SettingsHit hover =
            settingsHitTest(layout, GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale,
                            app->showAssociationDetails);
        if (!settingsHitsEqual(hover, app->settingsHover)) {
            app->settingsHover = hover;
            ensureSettingsAnimTimer(*app);
        }
        if (hover.kind == SettingsHitKind::DefaultPlayer)
            SetCursor(LoadCursorW(nullptr, app->defaultPlayerRequest.valid() ? IDC_APPSTARTING : IDC_HAND));
        if (hover.kind == SettingsHitKind::AssociationSummary)
            SetCursor(LoadCursorW(nullptr, app->associations ? IDC_HAND : IDC_APPSTARTING));
        return 0;
    }
    case WM_MOUSELEAVE:
        app->settingsHover = {};
        ensureSettingsAnimTimer(*app);
        return 0;
    case WM_LBUTTONDOWN: {
        SetFocus(hwnd);
        const float scale = uiScaleFor(hwnd, false);
        RECT client{};
        GetClientRect(hwnd, &client);
        const float viewW = (client.right - client.left) / scale;
        const float x = GET_X_LPARAM(lp) / scale;
        const float y = GET_Y_LPARAM(lp) / scale;
        const SettingsLayout layout =
            buildSettingsLayout(app->settingsTab, app->settingsScroll, viewW);
        const SettingsHit hit = settingsHitTest(layout, x, y, app->showAssociationDetails);
        if (hit.kind == SettingsHitKind::None &&
            (y < kSettingsHeaderH || x < kSettingsSidebarW)) {
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        } else if (hit.kind == SettingsHitKind::None) {
            clearHotkeyCapture(*app);
            ensureSettingsAnimTimer(*app);
        } else {
            applySettingsChoice(*app, hit);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (wp == VK_ESCAPE && app->showAssociationDetails) {
            setAssociationDetails(*app, false);
            return 0;
        }
        if (app->capturingHotkeyAction >= 0 &&
            app->capturingHotkeyAction <
                static_cast<int>(crystune::settings::HotkeyAction::Count) &&
            app->capturingHotkeySlot >= 0) {
            if (wp == VK_ESCAPE) {
                clearHotkeyCapture(*app);
                ensureSettingsAnimTimer(*app);
                return 0;
            }
            auto& slots = app->hotkeys[static_cast<size_t>(app->capturingHotkeyAction)];
            auto& target = app->capturingHotkeySlot == 0 ? slots.primary : slots.secondary;
            if (wp == VK_BACK || wp == VK_DELETE) {
                target = {};
                clearHotkeyCapture(*app);
                saveSettings(*app);
                app->settingsDirty = false;
                ensureSettingsAnimTimer(*app);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            auto chord = crystune::settings::captureFromMessage(wp);
            if (chord.empty()) return 0;
            target = chord;
            clearHotkeyCapture(*app);
            saveSettings(*app);
            app->settingsDirty = false;
            ensureSettingsAnimTimer(*app);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wp == VK_ESCAPE) DestroyWindow(hwnd);
        return 0;
    }
    case WM_CLOSE:
        clearHotkeyCapture(*app);
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        endWindowDragSnap(app->settingsDragSnap);
        app->showDefaultPlayerSettings = false;
        app->showAssociationDetails = false;
        app->associations.reset();
        app->device.releaseSettingsTarget();
        if (app->settingsAnim.timerActive) {
            KillTimer(hwnd, kSettingsAnimTimer);
            app->settingsAnim.timerActive = false;
        }
        clearHotkeyCapture(*app);
        app->settingsHover = {};
        if (app->settingsHwnd == hwnd) app->settingsHwnd = nullptr;
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wp, lp);
    }
}

void openOwnedPopup(App& app, HWND& target, const wchar_t* className, const wchar_t* title,
                    float logicalW, float logicalH) {
    if (target) {
        ShowWindow(target, SW_SHOWNORMAL);
        SetForegroundWindow(target);
        return;
    }

    const UINT dpi = GetDpiForWindow(app.hwnd);
    const DWORD style = WS_POPUP | WS_THICKFRAME | WS_SYSMENU;
    const DWORD exStyle = 0;
    const SIZE size = windowSizeForLogicalClient(style, exStyle, static_cast<int>(logicalW),
                                                 static_cast<int>(logicalH), dpi);
    RECT owner{};
    GetWindowRect(app.hwnd, &owner);
    int x = owner.left + ((owner.right - owner.left) - size.cx) / 2;
    int y = owner.top + ((owner.bottom - owner.top) - size.cy) / 2;
    HMONITOR monitor = MonitorFromWindow(app.hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    if (monitor && GetMonitorInfoW(monitor, &info)) {
        const int workLeft = static_cast<int>(info.rcWork.left);
        const int workTop = static_cast<int>(info.rcWork.top);
        const int workRight = static_cast<int>(info.rcWork.right);
        const int workBottom = static_cast<int>(info.rcWork.bottom);
        x = std::clamp(x, workLeft, std::max(workLeft, workRight - static_cast<int>(size.cx)));
        y = std::clamp(y, workTop, std::max(workTop, workBottom - static_cast<int>(size.cy)));
    }

    HWND created = CreateWindowExW(exStyle, className, title, style, x, y, size.cx, size.cy,
                                   app.hwnd, nullptr, GetModuleHandleW(nullptr), &app);
    if (!created) return;
    applyWindowTheme(created, effectivePalette(app));
    SetWindowPos(created, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    ShowWindow(created, SW_SHOWNORMAL);
    SetForegroundWindow(created);
}

void openSettings(App& app) {
    openOwnedPopup(app, app.settingsHwnd, kSettingsWindowClass,
                   tr(app, L"Crystune 设置", L"Crystune Settings"), kSettingsLogicalWidth,
                   kSettingsLogicalHeight);
}

void openAbout(App& app) {
    app.aboutScroll = 0.0f;
    openOwnedPopup(app, app.aboutHwnd, kAboutWindowClass,
                   tr(app, L"关于 Crystune", L"About Crystune"), kAboutLogicalWidth,
                   kAboutLogicalHeight);
}

void showQueueMoreMenu(App& app) {
    if (!app.hwnd) return;
    const UiLayout layout = currentLayout(app);
    const float uiScale =
        app.dpiScale > 0.1f ? app.dpiScale : uiScaleFor(app.hwnd, app.queueVisible);
    POINT pt{
        static_cast<LONG>(std::lround(layout.queueMore.X * uiScale)),
        static_cast<LONG>(std::lround(layout.queueMore.GetBottom() * uiScale)),
    };
    ClientToScreen(app.hwnd, &pt);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kQueueHeaderRecent,
                tr(app, L"最近播放列表", L"Recent playlists"));
    AppendMenuW(menu, MF_STRING, kQueueHeaderImport,
                tr(app, L"导入播放列表…", L"Import playlist…"));
    AppendMenuW(menu, MF_STRING | (app.playlistExport.valid() ? MF_GRAYED : 0), kQueueHeaderExport,
                tr(app, L"导出播放列表…", L"Export playlist…"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (app.playlistReplaceMode ? MF_CHECKED : 0),
                kQueueHeaderModeReplace,
                tr(app, L"打开文件时替换队列", L"Replace queue on open"));
    AppendMenuW(menu, MF_STRING | (!app.playlistReplaceMode ? MF_CHECKED : 0),
                kQueueHeaderModeAppend,
                tr(app, L"打开文件时追加到队列", L"Append to queue on open"));
    SetForegroundWindow(app.hwnd);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0,
                                        app.hwnd, nullptr);
    DestroyMenu(menu);
    PostMessageW(app.hwnd, WM_NULL, 0, 0);
    if (command == kQueueHeaderRecent) {
        showRecentPlaylistsMenu(app);
    } else if (command == kQueueHeaderImport) {
        importPlaylist(app);
    } else if (command == kQueueHeaderExport) {
        exportPlaylist(app);
    } else if (command == kQueueHeaderModeReplace || command == kQueueHeaderModeAppend) {
        app.playlistReplaceMode = (command == kQueueHeaderModeReplace);
        markSettingsDirty(app);
        invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress,
                     true);
    }
}

void syncTooltip(App& app);

void showQueueRowContextMenu(App& app, int queueIndex, POINT screenPt) {
    if (!app.hwnd || queueIndex < 0 || static_cast<size_t>(queueIndex) >= app.playlist.size()) {
        return;
    }
    app.selectedQueueIndex = queueIndex;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kQueueMenuPlay, tr(app, L"播放", L"Play"));
    AppendMenuW(menu, MF_STRING, kQueueMenuReveal,
                tr(app, L"打开文件所在位置", L"Show in folder"));
    AppendMenuW(menu, MF_STRING, kQueueMenuRemove,
                tr(app, L"从队列中移除", L"Remove from queue"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (queueIndex == 0 ? MF_GRAYED : 0), kQueueMenuMoveUp,
                tr(app, L"上移", L"Move up"));
    AppendMenuW(
        menu,
        MF_STRING | (static_cast<size_t>(queueIndex) + 1 >= app.playlist.size() ? MF_GRAYED : 0),
        kQueueMenuMoveDown, tr(app, L"下移", L"Move down"));
    SetForegroundWindow(app.hwnd);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x,
                                        screenPt.y, 0, app.hwnd, nullptr);
    DestroyMenu(menu);
    PostMessageW(app.hwnd, WM_NULL, 0, 0);
    if (command == kQueueMenuPlay) {
        playQueueIndex(app, static_cast<size_t>(queueIndex));
    } else if (command == kQueueMenuReveal) {
        revealQueueItemInExplorer(app, static_cast<size_t>(queueIndex));
    } else if (command == kQueueMenuRemove) {
        removeQueueIndex(app, static_cast<size_t>(queueIndex));
        app.hoverQueueIndex = -1;
        app.hoverQueueAction = QueueRowAction::None;
        syncTooltip(app);
    } else if (command == kQueueMenuMoveUp) {
        moveQueueIndex(app, static_cast<size_t>(queueIndex), -1);
    } else if (command == kQueueMenuMoveDown) {
        moveQueueIndex(app, static_cast<size_t>(queueIndex), 1);
    }
    invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
}

std::wstring withHotkeyHint(const App& app, const wchar_t* label,
                            crystune::settings::HotkeyAction action) {
    const auto& chord = app.hotkeys[static_cast<size_t>(action)].primary;
    if (chord.empty()) return label;
    return std::wstring(label) + L" (" +
           crystune::settings::formatChord(chord, app.language == UiLanguage::Chinese) + L")";
}

std::wstring tooltipTextForHover(const App& app) {
    using HA = crystune::settings::HotkeyAction;
    if (app.drag != DragTarget::None) return {};
    if (app.hoverQueueIndex >= 0) {
        if (app.hoverQueueAction == QueueRowAction::More) {
            return tr(app, L"更多操作", L"More actions");
        }
        if (app.hoverQueueAction == QueueRowAction::Remove) {
            return tr(app, L"从队列移除", L"Remove from queue");
        }
        return {};
    }
    switch (app.hover) {
    case Hit::Brand:
        return tr(app, L"关于 Crystune", L"About Crystune");
    case Hit::Open:
        return withHotkeyHint(app, tr(app, L"打开文件", L"Open files"), HA::Open);
    case Hit::Queue:
        return withHotkeyHint(
            app,
            app.miniMode ? tr(app, L"展开完整窗口并打开队列", L"Expand window and open queue")
                         : tr(app, L"播放队列", L"Playlist queue"),
            HA::ToggleQueue);
    case Hit::Settings:
        return withHotkeyHint(app, tr(app, L"设置", L"Settings"), HA::Settings);
    case Hit::MiniMode:
        return withHotkeyHint(
            app,
            app.miniMode ? tr(app, L"退出迷你模式", L"Exit mini mode")
                         : tr(app, L"迷你模式", L"Mini mode"),
            HA::ToggleMiniMode);
    case Hit::Pin:
        return app.miniPinned ? tr(app, L"取消置顶", L"Unpin from top")
                              : tr(app, L"窗口置顶", L"Always on top");
    case Hit::QueueAdd:
        return tr(app, L"追加文件到队列", L"Add files to queue");
    case Hit::QueueMore:
        return tr(app, L"队列菜单与打开方式", L"Queue menu and open mode");
    case Hit::Minimize:
        return withHotkeyHint(app, tr(app, L"最小化", L"Minimize"), HA::Minimize);
    case Hit::Close:
        return app.closeToTray ? tr(app, L"关闭到托盘", L"Close to tray")
                               : tr(app, L"退出", L"Quit");
    case Hit::Previous:
        return withHotkeyHint(app, tr(app, L"上一首", L"Previous"), HA::Previous);
    case Hit::Play: {
        const auto state = app.player.state();
        const bool activePlaying =
            !app.player.wantPaused() &&
            (state == WasapiPlayer::State::Playing || state == WasapiPlayer::State::Starting);
        return withHotkeyHint(app,
                              activePlaying ? tr(app, L"暂停", L"Pause")
                                            : tr(app, L"播放", L"Play"),
                              HA::PlayPause);
    }
    case Hit::Next:
        return withHotkeyHint(app, tr(app, L"下一首", L"Next"), HA::Next);
    case Hit::Shuffle:
        return withHotkeyHint(
            app,
            app.order.shuffled() ? tr(app, L"随机播放：开启", L"Shuffle: On")
                                 : tr(app, L"随机播放：关闭", L"Shuffle: Off"),
            HA::Shuffle);
    case Hit::Repeat: {
        const wchar_t* label = app.repeat == RepeatMode::One
            ? tr(app, L"循环：单曲循环", L"Repeat: One")
            : app.repeat == RepeatMode::All ? tr(app, L"循环：列表循环", L"Repeat: All")
                                            : tr(app, L"循环：关闭", L"Repeat: Off");
        return withHotkeyHint(app, label, HA::Repeat);
    }
    case Hit::Mute:
        return withHotkeyHint(
            app, app.muted ? tr(app, L"取消静音", L"Unmute") : tr(app, L"静音", L"Mute"),
            HA::Mute);
    case Hit::TimeToggle:
        return app.showRemainingTime ? tr(app, L"切换为总时长", L"Show total duration")
                                     : tr(app, L"切换为剩余时间", L"Show remaining time");
    case Hit::ChapterPrev:
        return withHotkeyHint(app, tr(app, L"上一章节", L"Previous chapter"), HA::PrevChapter);
    case Hit::ChapterNext:
        return withHotkeyHint(app, tr(app, L"下一章节", L"Next chapter"), HA::NextChapter);
    default:
        return {};
    }
}

void syncTooltip(App& app) {
    if (!app.tooltipHwnd || !app.hwnd) return;
    std::wstring next = tooltipTextForHover(app);
    if (next == app.lastTooltipText) return;
    const bool hadText = !app.lastTooltipText.empty();
    app.lastTooltipText = std::move(next);
    if (hadText) {
        SendMessageW(app.tooltipHwnd, TTM_POP, 0, 0);
    }
    TOOLINFOW ti{};
    ti.cbSize = TTTOOLINFOW_V1_SIZE;
    ti.hwnd = app.hwnd;
    ti.uId = reinterpret_cast<UINT_PTR>(app.hwnd);
    ti.lpszText =
        app.lastTooltipText.empty() ? const_cast<wchar_t*>(L"") : app.lastTooltipText.data();
    SendMessageW(app.tooltipHwnd, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
    SendMessageW(app.tooltipHwnd, TTM_ACTIVATE, app.lastTooltipText.empty() ? FALSE : TRUE, 0);
}

void startPaletteTransitionIfNeeded(App& app) {
    if (!app.paletteAnimInitialized) {
        syncAnimationsImmediate(app);
        return;
    }
    const UiPalette target = effectivePalette(app);
    const crystune::paint::CrystalPalette targetCrystal =
        crystalPaletteFor(app.appIconVariant, target.dark);
    if (!palettesEqual(app.paletteTo, target) ||
        !crystalPalettesEqual(app.crystalTo, targetCrystal)) {
        app.paletteFrom = animatedPalette(app);
        app.crystalFrom = animatedCrystalPalette(app);
        app.paletteTo = target;
        app.crystalTo = targetCrystal;
        app.animPalette.snap(0.0f);
        app.animPalette.setTarget(1.0f);
    }
    app.animCoverBackdrop.setTarget(app.coverBackdrop ? 1.0f : 0.0f);
}

void snapQueueHoverAnimations(App& app) {
    const UiLayout layout = currentLayout(app);
    for (size_t row = 0; row < kMaxAnimQueueRows; ++row) {
        const size_t idx = app.queueScroll + row;
        const bool activeRow = layout.hasQueue && !app.miniMode &&
                               app.drag != DragTarget::QueueRow &&
                               idx < app.playlist.size() &&
                               app.hoverQueueIndex >= 0 &&
                               static_cast<size_t>(app.hoverQueueIndex) == idx;
        app.animQueueRowHover[row].snap(activeRow ? 1.0f : 0.0f);
        app.animQueueRowMoreHover[row].snap(
            (activeRow && app.hoverQueueAction == QueueRowAction::More) ? 1.0f : 0.0f);
        app.animQueueRowRemoveHover[row].snap(
            (activeRow && app.hoverQueueAction == QueueRowAction::Remove) ? 1.0f : 0.0f);
    }
}

void applyMainAnimTargets(App& app, bool immediate) {
    auto set = [&](AnimChannel& ch, float target) {
        if (immediate) ch.snap(target);
        else ch.setTarget(target);
    };
    const UiLayout layout = currentLayout(app);
    set(app.animProgressGlow,
        (app.hover == Hit::Progress || app.drag == DragTarget::Progress) ? 1.0f : 0.0f);
    set(app.animVolumeGlow,
        (!app.miniMode && (app.hover == Hit::Volume || app.drag == DragTarget::Volume)) ? 1.0f
                                                                                        : 0.0f);
    set(app.animChapterExpand,
        (!app.miniMode && chapterNavAvailable(app) &&
         (app.hoverInChapterZone || app.hover == Hit::Chapter || app.hover == Hit::ChapterPrev ||
          app.hover == Hit::ChapterNext || app.drag == DragTarget::Progress))
            ? 1.0f
            : 0.0f);
    set(app.animChapterPrevHover,
        (!app.miniMode && app.hover == Hit::ChapterPrev) ? 1.0f : 0.0f);
    set(app.animChapterNextHover,
        (!app.miniMode && app.hover == Hit::ChapterNext) ? 1.0f : 0.0f);
    set(app.animTimeHover, (app.hover == Hit::TimeToggle) ? 1.0f : 0.0f);

    for (size_t i = 0; i < kHitCount; ++i) {
        const Hit h = static_cast<Hit>(i);
        const bool hovered =
            hoverNeedsScene(h, -1) && app.hover == h && app.drag == DragTarget::None;
        set(app.animHitHover[i], hovered ? 1.0f : 0.0f);
    }
    set(app.animQueueActive, (!app.miniMode && app.queueVisible) ? 1.0f : 0.0f);
    set(app.animPinActive, (app.miniMode && app.miniPinned) ? 1.0f : 0.0f);
    set(app.animShuffleActive, app.order.shuffled() ? 1.0f : 0.0f);
    set(app.animRepeatActive, app.repeat != RepeatMode::Off ? 1.0f : 0.0f);
    set(app.animMuteActive, (app.muted || app.player.volume() <= 0.001f) ? 1.0f : 0.0f);
    for (size_t row = 0; row < kMaxAnimQueueRows; ++row) {
        const size_t idx = app.queueScroll + row;
        const bool activeRow = layout.hasQueue && !app.miniMode &&
                               app.drag != DragTarget::QueueRow &&
                               idx < app.playlist.size() &&
                               app.hoverQueueIndex >= 0 &&
                               static_cast<size_t>(app.hoverQueueIndex) == idx;
        set(app.animQueueRowHover[row], activeRow ? 1.0f : 0.0f);
        set(app.animQueueRowMoreHover[row],
            (activeRow && app.hoverQueueAction == QueueRowAction::More) ? 1.0f : 0.0f);
        set(app.animQueueRowRemoveHover[row],
            (activeRow && app.hoverQueueAction == QueueRowAction::Remove) ? 1.0f : 0.0f);
    }
    set(app.animCoverBackdrop, app.coverBackdrop ? 1.0f : 0.0f);
}

template <typename Fn>
bool visitOverlayAnimChannels(App& app, Fn&& fn) {
    bool r = false;
    r |= fn(app.animProgressGlow);
    r |= fn(app.animVolumeGlow);
    r |= fn(app.animChapterExpand);
    r |= fn(app.animChapterPrevHover);
    r |= fn(app.animChapterNextHover);
    r |= fn(app.animTimeHover);
    return r;
}

template <typename Fn>
bool visitSceneAnimChannels(App& app, Fn&& fn) {
    bool r = false;
    for (size_t i = 0; i < kHitCount; ++i) r |= fn(app.animHitHover[i]);
    r |= fn(app.animQueueActive);
    r |= fn(app.animPinActive);
    r |= fn(app.animShuffleActive);
    r |= fn(app.animRepeatActive);
    r |= fn(app.animMuteActive);
    for (size_t row = 0; row < kMaxAnimQueueRows; ++row) {
        r |= fn(app.animQueueRowHover[row]);
        r |= fn(app.animQueueRowMoreHover[row]);
        r |= fn(app.animQueueRowRemoveHover[row]);
    }
    return r;
}

template <typename Fn>
bool visitShellAnimChannels(App& app, Fn&& fn) {
    bool r = false;
    r |= fn(app.animCoverBackdrop);
    r |= fn(app.animPalette);
    return r;
}

void syncAnimationsImmediate(App& app) {
    app.paletteFrom = app.paletteTo = effectivePalette(app);
    app.crystalFrom = app.crystalTo =
        crystalPaletteFor(app.appIconVariant, app.paletteTo.dark);
    app.animPalette.snap(1.0f);
    app.paletteAnimInitialized = true;
    applyMainAnimTargets(app, true);
    syncSettingsAnimationsImmediate(app);
}

void ensureAnimTimer(App& app) {
    applyMainAnimTargets(app, false);
    if (!app.hwnd) return;
    auto isActive = [](AnimChannel& ch) { return ch.active; };
    const bool needsAnim = visitOverlayAnimChannels(app, isActive) ||
                           visitSceneAnimChannels(app, isActive) ||
                           visitShellAnimChannels(app, isActive);
    if (needsAnim && !app.animTimerActive) {
        app.lastAnimTick = GetTickCount64();
        if (SetTimer(app.hwnd, kAnimTimer, kAnimTimerMs, nullptr)) {
            app.animTimerActive = true;
        }
    } else if (!needsAnim && app.animTimerActive) {
        KillTimer(app.hwnd, kAnimTimer);
        app.animTimerActive = false;
    }
}

void tickAnimations(App& app) {
    const uint64_t now = GetTickCount64();
    const float dtMs = std::clamp(static_cast<float>(now - app.lastAnimTick), 1.0f, 50.0f);
    app.lastAnimTick = now;
    applyMainAnimTargets(app, false);

    bool overlayChanged = false;
    bool sceneChanged = false;
    bool shellChanged = false;
    bool anyAnimating = false;
    auto stepChannel = [&](AnimChannel& ch, bool& groupChanged) {
        if (ch.advance(dtMs)) groupChanged = true;
        if (ch.active) anyAnimating = true;
        return false;
    };
    visitOverlayAnimChannels(app, [&](AnimChannel& ch) { return stepChannel(ch, overlayChanged); });
    visitSceneAnimChannels(app, [&](AnimChannel& ch) { return stepChannel(ch, sceneChanged); });
    visitShellAnimChannels(app, [&](AnimChannel& ch) { return stepChannel(ch, shellChanged); });

    if (shellChanged) {
        invalidateUi(app,
                     crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
                         crystune::paint::Repaint::Progress,
                     false);
        if (app.settingsHwnd) InvalidateRect(app.settingsHwnd, nullptr, FALSE);
        if (app.aboutHwnd) InvalidateRect(app.aboutHwnd, nullptr, FALSE);
    } else if (sceneChanged) {
        invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress,
                     false);
    } else if (overlayChanged) {
        invalidateUi(app, crystune::paint::Repaint::Progress, false);
    }

    if (!anyAnimating && app.animTimerActive) {
        KillTimer(app.hwnd, kAnimTimer);
        app.animTimerActive = false;
    }
}

void activate(App& app, Hit hit, float x, float y) {
    switch (hit) {
    case Hit::Brand: openAbout(app); return;
    case Hit::Settings: openSettings(app); return;
    case Hit::Open: openFiles(app); return;
    case Hit::Queue:
        if (app.miniMode) {
            app.queueVisible = true;
            setMiniMode(app, false);
            ensureCurrentVisible(app);
        } else {
            setQueueVisible(app, !app.queueVisible);
        }
        return;
    case Hit::MiniMode: setMiniMode(app, !app.miniMode); return;
    case Hit::Pin: setMiniPinned(app, !app.miniPinned); return;
    case Hit::TimeToggle:
        app.showRemainingTime = !app.showRemainingTime;
        markSettingsDirty(app);
        ensureAnimTimer(app);
        invalidateUi(app, crystune::paint::Repaint::Progress, true);
        return;
    case Hit::QueueAdd: openFiles(app, true); return;
    case Hit::QueueMore: showQueueMoreMenu(app); return;
    case Hit::Minimize: ShowWindow(app.hwnd, SW_MINIMIZE); return;
    case Hit::Close:
        if (app.closeToTray) hideAppToTray(app);
        else requestAppQuit(app);
        return;
    case Hit::Previous: moveTrack(app, -1); return;
    case Hit::Next: moveTrack(app, 1); return;
    case Hit::Play:
        togglePlayPause(app);
        return;
    case Hit::Shuffle: {
        invalidatePrefetch(app);
        app.order.setShuffled(!app.order.shuffled());
        ensureCurrentVisible(app);
        markSettingsDirty(app);
        ensureAnimTimer(app);
        invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress,
                     true);
        return;
    }
    case Hit::Repeat:
        invalidatePrefetch(app);
        app.repeat = app.repeat == RepeatMode::Off ? RepeatMode::All
                   : app.repeat == RepeatMode::All ? RepeatMode::One
                                                   : RepeatMode::Off;
        markSettingsDirty(app);
        ensureAnimTimer(app);
        invalidateUi(app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress,
                     true);
        return;
    case Hit::Progress:
        updateProgressFromX(app, x);
        invalidateUi(app, crystune::paint::Repaint::Progress, true);
        return;
    case Hit::Chapter: {
        const int index = chapterIndexAt(app, currentLayout(app), x, y);
        const auto& segments = chapterSegments(app);
        if (index >= 0 && static_cast<size_t>(index) < segments.size()) {
            seekToAbsoluteMs(app, segments[static_cast<size_t>(index)].startMs);
            invalidateUi(app, crystune::paint::Repaint::Progress, true);
        }
        return;
    }
    case Hit::ChapterPrev:
        seekChapter(app, -1);
        return;
    case Hit::ChapterNext:
        seekChapter(app, 1);
        return;
    case Hit::Volume: {
        const bool wasMuted = app.muted || app.player.volume() <= 0.001f;
        updateVolumeFromX(app, x);
        const bool nowMuted = app.muted || app.player.volume() <= 0.001f;
        markSettingsDirty(app);
        ensureAnimTimer(app);
        invalidateUi(app,
                     wasMuted != nowMuted
                         ? crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress
                         : crystune::paint::Repaint::Progress,
                     true);
        return;
    }
    case Hit::Mute:
        toggleMute(app);
        return;
    default: return;
    }
}

RECT primaryWorkArea() {
    POINT origin{0, 0};
    HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{sizeof(info)};
    if (monitor && GetMonitorInfoW(monitor, &info)) return info.rcWork;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    return work;
}

bool rememberedPositionVisible(int x, int y, int width, int height) {
    RECT rect{x, y, x + width, y + height};
    HMONITOR monitor = MonitorFromRect(&rect, MONITOR_DEFAULTTONULL);
    if (!monitor) return false;
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) return false;
    RECT intersection{};
    return IntersectRect(&intersection, &rect, &info.rcWork) &&
           intersection.right - intersection.left > 80 &&
           intersection.bottom - intersection.top > 80;
}

void placeStartupWindow(App& app, int width, int height) {
    int x = 0;
    int y = 0;
    if (!app.startupCentered &&
        rememberedPositionVisible(app.rememberedX, app.rememberedY, width, height)) {
        x = app.rememberedX;
        y = app.rememberedY;
    } else {
        RECT work = primaryWorkArea();
        x = work.left + ((work.right - work.left) - width) / 2;
        y = work.top + ((work.bottom - work.top) - height) / 2;
    }
    SetWindowPos(app.hwnd, nullptr, x, y, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    App* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto create = reinterpret_cast<CREATESTRUCTW*>(lp);
        app = static_cast<App*>(create->lpCreateParams);
        app->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app) return DefWindowProcW(hwnd, message, wp, lp);

    switch (message) {
    case WM_CREATE:
        app->dpiScale = crystune::ui::scaleForDpi(GetDpiForWindow(hwnd));
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&app->taskbar))) &&
            SUCCEEDED(app->taskbar->HrInit())) {
            app->taskbarReady = true;
        }
        initializeSmtc(*app);
        app->tooltipHwnd = CreateWindowExW(
            WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
            WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (app->tooltipHwnd) {
            SendMessageW(app->tooltipHwnd, TTM_SETMAXTIPWIDTH, 0, 320);
            SendMessageW(app->tooltipHwnd, TTM_SETDELAYTIME, TTDT_INITIAL, 450);
            SendMessageW(app->tooltipHwnd, TTM_SETDELAYTIME, TTDT_AUTOPOP, 5000);
            SendMessageW(app->tooltipHwnd, TTM_SETDELAYTIME, TTDT_RESHOW, 150);
            TOOLINFOW ti{};
            ti.cbSize = TTTOOLINFOW_V1_SIZE;
            ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
            ti.hwnd = hwnd;
            ti.uId = reinterpret_cast<UINT_PTR>(hwnd);
            ti.lpszText = const_cast<wchar_t*>(L"");
            SendMessageW(app->tooltipHwnd, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
            SendMessageW(app->tooltipHwnd, TTM_ACTIVATE, FALSE, 0);
        }
        RegisterHotKey(hwnd, kHotkeyPlayPause, MOD_NOREPEAT, VK_MEDIA_PLAY_PAUSE);
        RegisterHotKey(hwnd, kHotkeyNext, MOD_NOREPEAT, VK_MEDIA_NEXT_TRACK);
        RegisterHotKey(hwnd, kHotkeyPrevious, MOD_NOREPEAT, VK_MEDIA_PREV_TRACK);
        RegisterHotKey(hwnd, kHotkeyStop, MOD_NOREPEAT, VK_MEDIA_STOP);
        DragAcceptFiles(hwnd, TRUE);
        SetTimer(hwnd, kUiTimer, kUiTimerMs, nullptr);
        ensureTrayIcon(*app);
        applyWindowTheme(hwnd, effectivePalette(*app));
        return 0;
    case WM_NCCALCSIZE: return 0;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_NCLBUTTONDBLCLK: return 0;
    case WM_NCACTIVATE:
        return IsIconic(hwnd) ? DefWindowProcW(hwnd, message, wp, lp) : TRUE;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_SIZE || (wp & 0xFFF0) == SC_MAXIMIZE) return 0;
        return DefWindowProcW(hwnd, message, wp, lp);
    case WM_ENTERSIZEMOVE:
        beginWindowDragSnap(hwnd, app->mainDragSnap);
        return 0;
    case WM_EXITSIZEMOVE:
        endWindowDragSnap(app->mainDragSnap);
        return 0;
    case WM_MOVING:
        if (app->edgeSnap && lp &&
            handleWindowMovingSnap(hwnd, *reinterpret_cast<RECT*>(lp), app->mainDragSnap)) {
            return TRUE;
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    case WM_DPICHANGED: {
        const UINT dpi = HIWORD(wp);
        app->dpiScale = crystune::ui::scaleForDpi(dpi);
        const UiLayout layout = currentLayout(*app);
        resizeForDpi(hwnd, static_cast<int>(layout.windowW), static_cast<int>(layout.windowH),
                     dpi, reinterpret_cast<const RECT*>(lp));
        resyncWindowDragSnap(hwnd, app->mainDragSnap);
        if (std::fabs(app->dpiScale - app->coverDecodedScale) > 0.05f) {
            app->coverTarget.reset();
            app->coverStale = true;
        }
        invalidateUi(*app, crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
                               crystune::paint::Repaint::Progress);
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE: {
        app->dpiScale = crystune::ui::scaleForDpi(GetDpiForWindow(hwnd));
        const bool nextDark = systemUsesDarkTheme();
        if (nextDark != app->systemDarkTheme) {
            app->systemDarkTheme = nextDark;
            startPaletteTransitionIfNeeded(*app);
            applyAllWindowThemes(*app);
            ensureAnimTimer(*app);
            ensureSettingsAnimTimer(*app);
            if (app->settingsHwnd) InvalidateRect(app->settingsHwnd, nullptr, FALSE);
            if (app->aboutHwnd) InvalidateRect(app->aboutHwnd, nullptr, FALSE);
        }
        invalidateUi(*app, crystune::paint::Repaint::Shell | crystune::paint::Repaint::Scene |
                               crystune::paint::Repaint::Progress);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_NCPAINT: return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        RECT client{}; GetClientRect(hwnd, &client);
        paint(*app, client, ps.rcPaint);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tracking);
        const float uiScale = uiScaleFor(hwnd, app->queueVisible);
        const float x = GET_X_LPARAM(lp) / uiScale;
        const float y = GET_Y_LPARAM(lp) / uiScale;
        if (app->pressQueueIndex >= 0 && app->drag == DragTarget::None) {
            const float dx = x - app->pressQueueX;
            const float dy = y - app->pressQueueY;
            if (dx * dx + dy * dy >= kQueueDragThreshold * kQueueDragThreshold) {
                app->drag = DragTarget::QueueRow;
                app->dragQueueIndex = app->pressQueueIndex;
                app->hoverQueueAction = QueueRowAction::None;
                syncTooltip(*app);
            }
        }
        if (app->drag != DragTarget::None) {
            if (app->drag == DragTarget::Progress) {
                updateProgressFromX(*app, x);
                const UiLayout dragLayout = currentLayout(*app);
                if (chapterNavAvailable(*app) && dragLayout.progressTrack.Width > 0.0f) {
                    const float clampedX =
                        std::clamp(x, dragLayout.progressTrack.X,
                                   dragLayout.progressTrack.GetRight());
                    app->hoverChapterIndex = chapterIndexForX(*app, dragLayout, clampedX);
                }
            }
            else if (app->drag == DragTarget::Volume) {
                const bool wasMuted = app->muted || app->player.volume() <= 0.001f;
                updateVolumeFromX(*app, x);
                const bool nowMuted = app->muted || app->player.volume() <= 0.001f;
                ensureAnimTimer(*app);
                invalidateUi(*app,
                             wasMuted != nowMuted
                                 ? crystune::paint::Repaint::Scene |
                                       crystune::paint::Repaint::Progress
                                 : crystune::paint::Repaint::Progress);
                return 0;
            }
            else if (app->drag == DragTarget::QueueScroll) {
                updateQueueScrollFromY(*app, y);
                snapQueueHoverAnimations(*app);
            } else if (app->drag == DragTarget::QueueRow) {
                updateQueueDragFromY(*app, y);
                snapQueueHoverAnimations(*app);
            }
            if (app->drag == DragTarget::Progress) {
                invalidateUi(*app, crystune::paint::Repaint::Progress);
            } else {
                invalidateUi(*app, crystune::paint::Repaint::Scene |
                                       crystune::paint::Repaint::Progress);
            }
            return 0;
        }
        const UiLayout layout = currentLayout(*app);
        const int queueIndex = queueIndexAt(*app, x, y);
        const Hit previousHover = app->hover;
        const int previousQueue = app->hoverQueueIndex;
        const QueueRowAction previousRowAction = app->hoverQueueAction;
        const int previousChapter = app->hoverChapterIndex;
        const bool previousChapterZone = app->hoverInChapterZone;
        app->hoverQueueIndex = queueIndex;
        const QueueRowAction rowAction = queueRowActionAt(*app, queueIndex, x, y);
        const Hit hover = queueIndex >= 0 ? Hit::None
                         : inQueueScrollbar(*app, x, y) ? Hit::QueueScroll
                                                        : hitTest(*app, x, y);
        const bool inChapterZone = queueIndex < 0 && !app->miniMode && layout.hasChapters &&
                                   chapterNavAvailable(*app) &&
                                   contains(layout.chapterHoverZone, x, y);
        const int chapterIndex =
            (hover == Hit::Chapter || hover == Hit::Progress)
                ? chapterIndexForX(*app, layout, x)
                : -1;
        if (hover != previousHover || queueIndex != previousQueue ||
            rowAction != previousRowAction || chapterIndex != previousChapter ||
            inChapterZone != previousChapterZone) {
            app->hover = hover;
            app->hoverQueueIndex = queueIndex;
            app->hoverQueueAction = rowAction;
            app->hoverChapterIndex = chapterIndex;
            app->hoverInChapterZone = inChapterZone;
            if (!hoverNeedsScene(previousHover, previousQueue) &&
                !hoverNeedsScene(hover, queueIndex) && rowAction == previousRowAction) {
                invalidateUi(*app, crystune::paint::Repaint::Progress);
            } else {
                invalidateUi(*app, crystune::paint::Repaint::Scene |
                                       crystune::paint::Repaint::Progress);
            }
            syncTooltip(*app);
            ensureAnimTimer(*app);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (app->hover != Hit::None || app->hoverQueueIndex >= 0 ||
            app->hoverQueueAction != QueueRowAction::None ||
            app->hoverChapterIndex >= 0 || app->hoverInChapterZone) {
            const bool scene = hoverNeedsScene(app->hover, app->hoverQueueIndex);
            app->hover = Hit::None;
            app->hoverQueueIndex = -1;
            app->hoverQueueAction = QueueRowAction::None;
            app->hoverChapterIndex = -1;
            app->hoverInChapterZone = false;
            invalidateUi(*app, scene ? crystune::paint::Repaint::Scene |
                                             crystune::paint::Repaint::Progress
                                     : crystune::paint::Repaint::Progress);
            syncTooltip(*app);
            ensureAnimTimer(*app);
        }
        return 0;
    case WM_LBUTTONDOWN: {
        SetFocus(hwnd);
        const float uiScale = uiScaleFor(hwnd, app->queueVisible);
        const float x = GET_X_LPARAM(lp) / uiScale;
        const float y = GET_Y_LPARAM(lp) / uiScale;
        if (inQueueScrollbar(*app, x, y)) {
            app->drag = DragTarget::QueueScroll;
            SetCapture(hwnd);
            updateQueueScrollFromY(*app, y);
            invalidateUi(*app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
            syncTooltip(*app);
            return 0;
        }
        const UiLayout layout = currentLayout(*app);
        const int queueIndex = queueIndexAt(*app, x, y);
        if (queueIndex >= 0) {
            const QueueRowAction rowAction = queueRowActionAt(*app, queueIndex, x, y);
            if (rowAction == QueueRowAction::Remove) {
                removeQueueIndex(*app, static_cast<size_t>(queueIndex));
                app->hoverQueueIndex = -1;
                app->hoverQueueAction = QueueRowAction::None;
                snapQueueHoverAnimations(*app);
                ensureAnimTimer(*app);
                syncTooltip(*app);
                invalidateUi(*app,
                             crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress,
                             true);
                return 0;
            }
            if (rowAction == QueueRowAction::More &&
                static_cast<size_t>(queueIndex) >= app->queueScroll) {
                const size_t visibleRow = static_cast<size_t>(queueIndex) - app->queueScroll;
                RectF moreBtn{};
                RectF removeBtn{};
                queueRowActionRects(layout, visibleRow, moreBtn, removeBtn);
                POINT screenPt{
                    static_cast<LONG>(std::lround(moreBtn.X * uiScale)),
                    static_cast<LONG>(std::lround(moreBtn.GetBottom() * uiScale)),
                };
                ClientToScreen(hwnd, &screenPt);
                showQueueRowContextMenu(*app, queueIndex, screenPt);
                return 0;
            }
            app->selectedQueueIndex = queueIndex;
            app->pressQueueIndex = queueIndex;
            app->pressQueueX = x;
            app->pressQueueY = y;
            app->drag = DragTarget::None;
            app->dragQueueIndex = -1;
            SetCapture(hwnd);
            playQueueIndex(*app, static_cast<size_t>(queueIndex));
        } else {
            app->pressQueueIndex = -1;
            const Hit hit = hitTest(*app, x, y);
            const bool dragZone =
                hit == Hit::None &&
                (app->miniMode || contains(layout.dragBand, x, y) ||
                 (layout.fullBleed && contains(layout.cover, x, y)) ||
                 (layout.bottomQueue && y >= layout.queuePanel.Y && y < layout.queueRowsArea.Y));
            if (dragZone) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            } else {
                if (hit == Hit::Progress) {
                    app->drag = DragTarget::Progress;
                    app->dragProgressMs = UINT64_MAX;
                    SetCapture(hwnd);
                } else if (hit == Hit::Volume) {
                    app->drag = DragTarget::Volume;
                    SetCapture(hwnd);
                }
                syncTooltip(*app);
                ensureAnimTimer(*app);
                activate(*app, hit, x, y);
            }
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        const DragTarget ended = app->drag;
        if (app->pressQueueIndex >= 0 || ended != DragTarget::None) {
            if (ended == DragTarget::Progress && app->dragProgressMs != UINT64_MAX) {
                seekWithinTrack(*app, app->dragProgressMs);
                app->dragProgressMs = UINT64_MAX;
            }
            if (ended == DragTarget::QueueRow) flushPlaylistIfDirty(*app);
            app->pressQueueIndex = -1;
            app->dragQueueIndex = -1;
            app->drag = DragTarget::None;
            ReleaseCapture();
            if (ended == DragTarget::Volume || ended == DragTarget::Progress) {
                markSettingsDirty(*app);
            }
            ensureAnimTimer(*app);
            return 0;
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        SetFocus(hwnd);
        const float uiScale = uiScaleFor(hwnd, app->queueVisible);
        const float x = GET_X_LPARAM(lp) / uiScale;
        const float y = GET_Y_LPARAM(lp) / uiScale;
        const int queueIndex = queueIndexAt(*app, x, y);
        if (queueIndex < 0) return 0;
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(hwnd, &point);
        showQueueRowContextMenu(*app, queueIndex, point);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        const float uiScale = uiScaleFor(hwnd, app->queueVisible);
        POINT cursor{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &cursor);
        const float x = cursor.x / uiScale;
        const float y = cursor.y / uiScale;
        const UiLayout layout = currentLayout(*app);
        const bool overQueue = layout.hasQueue && contains(layout.queuePanel, x, y);
        if (overQueue && app->playlist.size() > layout.visibleQueueRows) {
            const int direction = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
            const size_t maximum = app->playlist.size() - layout.visibleQueueRows;
            const int64_t next = std::clamp<int64_t>(
                static_cast<int64_t>(app->queueScroll) + direction, 0,
                static_cast<int64_t>(maximum));
            app->queueScroll = static_cast<size_t>(next);
            app->hoverQueueIndex = queueIndexAt(*app, x, y);
            app->hoverQueueAction = queueRowActionAt(*app, app->hoverQueueIndex, x, y);
            snapQueueHoverAnimations(*app);
            ensureAnimTimer(*app);
            invalidateUi(*app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
            return 0;
        }
        const int steps = GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
        if (steps == 0) return 0;
        if (app->wheelMode == crystune::settings::WheelMode::Seek) {
            seekByStep(*app, steps > 0 ? 1 : -1);
            invalidateUi(*app, crystune::paint::Repaint::Progress, true);
        } else {
            nudgeVolume(*app, 0.05f * static_cast<float>(steps));
        }
        return 0;
    }
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wp);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        std::vector<std::wstring> files;
        for (UINT i = 0; i < count; ++i) {
            const UINT length = DragQueryFileW(drop, i, nullptr, 0);
            std::wstring path(length + 1, L'\0');
            DragQueryFileW(drop, i, path.data(), length + 1);
            path.resize(length);
            files.push_back(std::move(path));
        }
        DragFinish(drop);
        queuePlaylistInputs(*app, std::move(files), app->playlistReplaceMode, true);
        return 0;
    }
    case WM_COPYDATA: {
        const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(lp);
        if (!cds || cds->dwData != kCopyDataOpenFiles) return FALSE;
        showAppFromTray(*app);
        auto files = unpackCopyDataPaths(*cds);
        if (!files.empty()) {
            queuePlaylistInputs(*app, std::move(files), app->playlistReplaceMode, true);
        }
        return TRUE;
    }
    case kTrayMessage: {
        if (lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK) {
            showAppFromTray(*app);
            return 0;
        }
        if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
            POINT point{};
            GetCursorPos(&point);
            HMENU menu = CreatePopupMenu();
            if (!menu) return 0;
            AppendMenuW(menu, MF_STRING, kTrayMenuShow, tr(*app, L"显示窗口", L"Show window"));
            AppendMenuW(menu, MF_STRING | (app->miniMode ? MF_CHECKED : 0), kTrayMenuMiniMode,
                        tr(*app, L"迷你模式", L"Mini mode"));
            AppendMenuW(menu, MF_STRING, kTrayMenuExit, tr(*app, L"退出", L"Exit"));
            SetForegroundWindow(hwnd);
            const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                               point.x, point.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
            PostMessageW(hwnd, WM_NULL, 0, 0);
            if (command == kTrayMenuShow) showAppFromTray(*app);
            else if (command == kTrayMenuMiniMode) setMiniMode(*app, !app->miniMode);
            else if (command == kTrayMenuExit) requestAppQuit(*app);
            return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        if (!app->forceQuit && app->closeToTray) {
            hideAppToTray(*app);
            return 0;
        }
        consumePlaylistExport(*app);
        if (app->shuttingDown) return 0;
        if (app->playlistExport.valid() &&
            MessageBoxW(hwnd, tr(*app, L"播放列表仍在导出。现在退出可能中断导出，仍要退出吗？",
                                 L"The playlist is still being exported. Quit before it finishes?"),
                        L"Crystune", MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES) {
            app->forceQuit = false;
            app->updater.cancelRestart();
            return 0;
        }
        app->confirmedExit = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_KEYDOWN:
        if (handleAppHotkey(*app, wp)) {
            ensureAnimTimer(*app);
            return 0;
        }
        if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == 'I') importPlaylist(*app);
        else if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == 'E') exportPlaylist(*app);
        else if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == 'L') {
            restoreLastPlaylist(*app, true);
        }
        else if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == 'R') loadMostRecentPlaylist(*app);
        else if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == VK_UP) {
            const size_t index = app->selectedQueueIndex >= 0
                ? static_cast<size_t>(app->selectedQueueIndex)
                : app->order.current();
            moveQueueIndex(*app, index, -1);
        }
        else if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == VK_DOWN) {
            const size_t index = app->selectedQueueIndex >= 0
                ? static_cast<size_t>(app->selectedQueueIndex)
                : app->order.current();
            moveQueueIndex(*app, index, 1);
        }
        else if (wp == VK_DELETE) {
            const size_t index = app->selectedQueueIndex >= 0
                ? static_cast<size_t>(app->selectedQueueIndex)
                : app->order.current();
            removeQueueIndex(*app, index);
            snapQueueHoverAnimations(*app);
        } else {
            return DefWindowProcW(hwnd, message, wp, lp);
        }
        ensureAnimTimer(*app);
        invalidateUi(*app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress, true);
        return 0;
    case WM_APPCOMMAND:
        switch (GET_APPCOMMAND_LPARAM(lp)) {
        case APPCOMMAND_MEDIA_PLAY_PAUSE:
            togglePlayPause(*app);
            return TRUE;
        case APPCOMMAND_MEDIA_PLAY:
            if (app->player.wantPaused() ||
                app->player.state() == WasapiPlayer::State::Paused) {
                app->player.setPaused(false);
                ensureAnimTimer(*app);
                invalidateUi(*app, crystune::paint::Repaint::Scene |
                                       crystune::paint::Repaint::Progress,
                             true);
                requestMediaChromeSync(*app);
            } else if (app->player.state() != WasapiPlayer::State::Playing &&
                       app->player.state() != WasapiPlayer::State::Starting &&
                       !app->playlist.empty()) {
                playCurrent(*app);
            }
            return TRUE;
        case APPCOMMAND_MEDIA_PAUSE:
            if (!app->player.wantPaused() &&
                (app->player.state() == WasapiPlayer::State::Playing ||
                 app->player.state() == WasapiPlayer::State::Starting)) {
                app->player.setPaused(true);
                ensureAnimTimer(*app);
                invalidateUi(*app, crystune::paint::Repaint::Scene |
                                       crystune::paint::Repaint::Progress,
                             true);
                requestMediaChromeSync(*app);
            }
            return TRUE;
        case APPCOMMAND_MEDIA_STOP:
            stopPlayback(*app);
            ensureAnimTimer(*app);
            invalidateUi(*app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
            return TRUE;
        case APPCOMMAND_MEDIA_NEXTTRACK:
            moveTrack(*app, 1);
            return TRUE;
        case APPCOMMAND_MEDIA_PREVIOUSTRACK:
            moveTrack(*app, -1);
            return TRUE;
        default:
            break;
        }
        return DefWindowProcW(hwnd, message, wp, lp);
    case WM_HOTKEY:
        switch (wp) {
        case kHotkeyPlayPause:
            togglePlayPause(*app);
            return 0;
        case kHotkeyNext:
            moveTrack(*app, 1);
            return 0;
        case kHotkeyPrevious:
            moveTrack(*app, -1);
            return 0;
        case kHotkeyStop:
            stopPlayback(*app);
            ensureAnimTimer(*app);
            invalidateUi(*app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress);
            return 0;
        default:
            break;
        }
        return 0;
    case kSmtcButtonMessage: {
        using winrt::Windows::Media::SystemMediaTransportControlsButton;
        const auto button = static_cast<SystemMediaTransportControlsButton>(wp);
        if (button == SystemMediaTransportControlsButton::Play) {
            if (app->player.wantPaused() ||
                app->player.state() == WasapiPlayer::State::Paused) {
                app->player.setPaused(false);
            } else if (app->player.state() != WasapiPlayer::State::Playing &&
                       app->player.state() != WasapiPlayer::State::Starting &&
                       !app->playlist.empty()) {
                playCurrent(*app);
            }
        } else if (button == SystemMediaTransportControlsButton::Pause) {
            if (!app->player.wantPaused() &&
                (app->player.state() == WasapiPlayer::State::Playing ||
                 app->player.state() == WasapiPlayer::State::Starting)) {
                app->player.setPaused(true);
            }
        } else if (button == SystemMediaTransportControlsButton::Stop) {
            stopPlayback(*app);
        } else if (button == SystemMediaTransportControlsButton::Next) {
            moveTrack(*app, 1);
        } else if (button == SystemMediaTransportControlsButton::Previous) {
            moveTrack(*app, -1);
        }
        updateSmtc(*app);
        ensureAnimTimer(*app);
        invalidateUi(*app, crystune::paint::Repaint::Scene | crystune::paint::Repaint::Progress,
                     true);
        return 0;
    }
    case kPlayFlushMessage:
        flushPendingPlay(*app);
        return 0;
    case kMediaChromeMessage:
        updateSmtcStatus(*app);
        updateTaskbar(*app);
        return 0;
    case WM_TIMER:
        if (wp == kUpdateTimer) {
            if (!app->shuttingDown && app->updater.tick(GetTickCount64())) {
                if (app->aboutFocus == AboutFocus::Update) app->aboutFocus = AboutFocus::None;
                if (app->aboutHwnd) InvalidateRect(app->aboutHwnd, nullptr, FALSE);
                if (app->updater.restartRequested()) requestAppQuit(*app);
            }
            return 0;
        }
        if (wp == kAnimTimer) {
            tickAnimations(*app);
            return 0;
        }
        if (wp == kUiTimer) {
            if (app->associationQuery.valid()) consumeAssociationQuery(*app);
            if (app->defaultPlayerRequest.valid()) {
                consumeDefaultPlayerRequest(*app);
                if (app->shuttingDown) return 0;
            }
            consumePlaylistLoad(*app);
            consumeRecentPlaylists(*app);
            if (app->shuttingDown) return 0;
            consumePlaylistExport(*app);
            if (app->shuttingDown) return 0;
            if (app->drag != DragTarget::QueueRow) flushPlaylistIfDirty(*app);
            flushSettingsIfDirty(*app);
            const bool metadataChanged = refreshMetadata(*app);
            if (metadataChanged || app->coverStale) {
                ensureCoverBitmap(*app);
            }
            tickPrefetch(*app);
            const auto state = app->player.state();
            if (state == WasapiPlayer::State::Error &&
                app->player.lastError() == AUDCLNT_E_DEVICE_INVALIDATED &&
                !app->playlist.empty()) {
                const uint64_t now = GetTickCount64();
                if (now >= app->nextDeviceRetryTick) {
                    invalidatePrefetch(*app);
                    const uint64_t resumeAt = app->lastPosition == UINT64_MAX
                        ? app->player.positionMs()
                        : app->lastPosition;
                    app->nextDeviceRetryTick = now + 2000;
                    app->handledOpenError = false;
                    app->openPlaybackPath = currentItem(*app).path;
                    app->player.start(utf8(app->openPlaybackPath));
                    if (resumeAt) app->player.seek(resumeAt);
                }
            } else if (state == WasapiPlayer::State::Error) {
                handleSourceFailure(*app);
            }
            if (state == WasapiPlayer::State::Playing && !app->playlist.empty() &&
                currentItem(*app).cue) advanceContiguousCue(*app);
            if (state == WasapiPlayer::State::Ended) syncHandoff(*app);
            const PlaylistItem* item = app->playlist.empty() ? nullptr : &currentItem(*app);
            const bool cueSegmentEnded =
                item && state == WasapiPlayer::State::Playing && !app->player.seekPending() &&
                item->endMs > item->startMs && app->player.positionMs() >= item->endMs;
            if ((state == WasapiPlayer::State::Ended || cueSegmentEnded) &&
                !app->handledEnd && !app->playFlushPosted) {
                app->handledEnd = true;
                if (app->repeat == RepeatMode::One) {
                    playCurrent(*app);
                } else if (app->order.advance(app->repeat == RepeatMode::All)) {
                    app->selectedQueueIndex = static_cast<int>(app->order.current());
                    ensureCurrentVisible(*app);
                    playCurrent(*app);
                } else if (cueSegmentEnded) {
                    // Virtual CUE track ended with nothing next: do not keep playing the rest of the file.
                    stopPlayback(*app);
                    invalidateUi(*app, crystune::paint::Repaint::Scene |
                                           crystune::paint::Repaint::Progress);
                    requestMediaChromeSync(*app);
                }
            }
            const uint64_t position = app->player.positionMs();
            const bool stateChanged = state != app->lastState;
            if (metadataChanged || stateChanged || app->cueDisplayDirty) {
                app->cueDisplayDirty = false;
                app->lastState = state;
                app->lastPosition = position;
                app->lastProgressChromeTick = GetTickCount64();
                updateWindowTitle(*app);
                updateTaskbar(*app);
                updateSmtcStatus(*app);
                updateSmtcDisplay(*app);
                updateSmtcTimeline(*app);
                invalidateUi(*app, crystune::paint::Repaint::Scene |
                                       crystune::paint::Repaint::Progress);
            } else if (position != app->lastPosition) {
                app->lastPosition = position;
                const uint64_t now = GetTickCount64();
                if (now - app->lastProgressChromeTick >= 250) {
                    app->lastProgressChromeTick = now;
                    updateTaskbar(*app);
                    updateSmtcTimeline(*app);
                }
                if (now - app->lastProgressPaintTick >= 50) {
                    app->lastProgressPaintTick = now;
                    invalidateUi(*app, crystune::paint::Repaint::Progress);
                }
            }
        }
        return 0;
    case WM_DESTROY:
        endWindowDragSnap(app->mainDragSnap);
        KillTimer(hwnd, kUiTimer);
        KillTimer(hwnd, kUpdateTimer);
        if (app->animTimerActive) {
            KillTimer(hwnd, kAnimTimer);
            app->animTimerActive = false;
        }
        app->tooltipHwnd = nullptr;
        app->closeBackgroundLoads();
        UnregisterHotKey(hwnd, kHotkeyPlayPause);
        UnregisterHotKey(hwnd, kHotkeyNext);
        UnregisterHotKey(hwnd, kHotkeyPrevious);
        UnregisterHotKey(hwnd, kHotkeyStop);
        removeTrayIcon(*app);
        releaseAppIcons(*app);
        if (app->taskbarReady && app->taskbar) {
            app->taskbar->SetProgressState(hwnd, TBPF_NOPROGRESS);
        }
        if (app->smtcReady && app->smtc) {
            app->smtc.ButtonPressed(app->smtcButtonToken);
            app->smtc.PlaybackStatus(winrt::Windows::Media::MediaPlaybackStatus::Closed);
            app->smtc.IsEnabled(false);
        }
        flushPlaylistIfDirty(*app, true);
        saveSettings(*app);
        app->settingsDirty = false;
        stopPlayback(*app);
        app->taskbar.Reset();
        app->taskbarReady = false;
        app->smtc = nullptr;
        app->smtcReady = false;
        app->coverBitmap.Reset();
        app->coverBackdropBitmap.Reset();
        app->paintResources.reset();
        app->settingsPaintResources.reset();
        app->device.releaseAll();
        releaseSingleInstanceMutex(*app);
        PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(hwnd, message, wp, lp);
    }
}

struct WinRtApartmentGuard {
    bool initialized = false;
    WinRtApartmentGuard() {
        try {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            initialized = true;
        } catch (...) {
        }
    }
    ~WinRtApartmentGuard() {
        if (initialized) winrt::uninit_apartment();
    }
    WinRtApartmentGuard(const WinRtApartmentGuard&) = delete;
    WinRtApartmentGuard& operator=(const WinRtApartmentGuard&) = delete;
};
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_WIN95_CLASSES};
    InitCommonControlsEx(&icc);
    WinRtApartmentGuard apartment;
    if (!apartment.initialized) return 1;
    App app;
    if (!app.device.initialize()) return 1;

    WNDCLASSEXW wc{sizeof(wc)};
    wc.hInstance = instance;
    wc.lpfnWndProc = wndProc;
    wc.lpszClassName = kMainWindowClass;
    wc.style = 0;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    HICON fallbackClassIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    HICON defaultClassIcon =
        LoadIconW(instance, MAKEINTRESOURCEW(appIconResourceId(kDefaultAppIconVariant)));
    if (!defaultClassIcon) defaultClassIcon = fallbackClassIcon;
    wc.hIcon = defaultClassIcon;
    wc.hIconSm = defaultClassIcon;
    wc.hbrBackground = nullptr;
    if (!RegisterClassExW(&wc)) return 2;

    WNDCLASSEXW settingsClass{sizeof(settingsClass)};
    settingsClass.hInstance = instance;
    settingsClass.lpfnWndProc = settingsWndProc;
    settingsClass.lpszClassName = kSettingsWindowClass;
    settingsClass.style = 0;
    settingsClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    settingsClass.hIcon = wc.hIcon;
    settingsClass.hIconSm = wc.hIconSm;
    settingsClass.hbrBackground = nullptr;
    if (!RegisterClassExW(&settingsClass)) return 2;

    WNDCLASSEXW aboutClass{sizeof(aboutClass)};
    aboutClass.hInstance = instance;
    aboutClass.lpfnWndProc = aboutWndProc;
    aboutClass.lpszClassName = kAboutWindowClass;
    aboutClass.style = 0;
    aboutClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    aboutClass.hIcon = wc.hIcon;
    aboutClass.hIconSm = wc.hIconSm;
    aboutClass.hbrBackground = nullptr;
    if (!RegisterClassExW(&aboutClass)) return 2;

    loadSettings(app);
    reloadAppIcons(app);

    std::vector<std::wstring> startupFiles;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1) {
        for (int i = 1; i < argc; ++i) startupFiles.emplace_back(argv[i]);
    }
    if (argv) LocalFree(argv);

    if (app.singleInstance && !acquireSingleInstanceMutex(app)) {
        forwardOpenFilesToExistingInstance(startupFiles);
        releaseAppIcons(app);
        app.paintResources.reset();
        app.settingsPaintResources.reset();
        app.device.releaseAll();
        return 0;
    }

    const DWORD style = WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX;
    const DWORD exStyle = WS_EX_APPWINDOW;
    const UINT initialDpi = GetDpiForSystem();
    const UiLayout initialLayout = currentLayout(app);
    const SIZE initialSize = windowSizeForLogicalClient(
        style, exStyle, static_cast<int>(initialLayout.windowW),
        static_cast<int>(initialLayout.windowH), initialDpi);
    HWND hwnd = CreateWindowExW(exStyle, kMainWindowClass, L"Crystune", style,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                initialSize.cx, initialSize.cy,
                                nullptr, nullptr, instance, &app);
    if (!hwnd) {
        releaseAppIcons(app);
        releaseSingleInstanceMutex(app);
        app.paintResources.reset();
        app.settingsPaintResources.reset();
        app.device.releaseAll();
        return 3;
    }
    const UINT windowDpi = GetDpiForWindow(hwnd);
    app.dpiScale = crystune::ui::scaleForDpi(windowDpi);
    const UiLayout startupLayout = currentLayout(app);
    const SIZE windowSize = windowSizeForLogicalClient(
        style, exStyle, static_cast<int>(startupLayout.windowW),
        static_cast<int>(startupLayout.windowH), windowDpi);
    placeStartupWindow(app, windowSize.cx, windowSize.cy);
    applyAllWindowThemes(app);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    syncWindowTopmost(app);
    applyAppIconToWindows(app);
    ShowWindow(hwnd, show);

    app.savedQueuePath = lastPlaylistPath();
    loadStartupPlaylist(app, std::move(startupFiles));
    SetTimer(hwnd, kUpdateTimer, 400, nullptr);
    app.updater.tick(GetTickCount64());
    // A live message loop alone is insufficient. Do not retire the previous
    // version until Direct2D has successfully presented the player window.
    bool startupConfirmed = false;
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
        if (!startupConfirmed && app.firstFramePresented && !app.shuttingDown && IsWindow(hwnd)) {
            startupConfirmed = true;
            app.updater.confirmWindowReady();
        }
    }
    releaseAppIcons(app);
    app.taskbar.Reset();
    app.smtc = nullptr;
    app.coverBitmap.Reset();
    app.coverBackdropBitmap.Reset();
    app.paintResources.reset();
    app.settingsPaintResources.reset();
    app.device.releaseAll();
    if (app.confirmedExit) {
        using crystune::update::InstallStatus;
        const auto result = app.updater.finish();
        if (!result) {
            std::wstring warning;
            if (result.status == InstallStatus::RolledBack) {
                warning = tr(app, L"更新未完成，已恢复原版 Crystune。",
                                  L"Update failed. The previous version of Crystune was restored.");
            } else if (result.status == InstallStatus::RecoveryNeeded && !result.backup.empty()) {
                warning = tr(app, L"未能确认更新或恢复旧版。请退出所有 Crystune 进程，移走当前的 Crystune.exe，再将以下备份重命名为 Crystune.exe。也可从 GitHub 下载完整包并解压到新目录。\n\n",
                                  L"Could not confirm the update or restore the previous version. Quit all Crystune instances, move the current Crystune.exe aside and rename this backup to Crystune.exe. Alternatively, extract a fresh GitHub release into a new folder.\n\n");
                warning += result.backup.native();
            } else {
                warning = tr(app, L"无法完成更新。请检查目录权限，或从 GitHub 下载完整包。",
                                  L"Could not complete the update. Check folder permissions or download the full ZIP from GitHub.");
            }
            MessageBoxW(nullptr, warning.c_str(), L"Crystune", MB_OK | MB_ICONWARNING);
        }
    }
    return static_cast<int>(message.wParam);
}
