#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <string>
#include <windows.h>

namespace crystune::settings {

constexpr UINT kModCtrl = 1u;
constexpr UINT kModShift = 2u;
constexpr UINT kModAlt = 4u;

enum class WheelMode : uint32_t { Volume = 0, Seek = 1 };

enum class HotkeyAction : uint32_t {
    PlayPause = 0,
    SeekBack,
    SeekForward,
    VolumeUp,
    VolumeDown,
    Shuffle,
    Repeat,
    Previous,
    Next,
    Minimize,
    Open,
    Settings,
    ToggleQueue,
    Quit,
    MinimizeToTray,
    PrevChapter,
    NextChapter,
    Mute,
    ToggleMiniMode,
    Count
};

inline constexpr HotkeyAction kHotkeyDisplayOrder[static_cast<size_t>(HotkeyAction::Count)] = {
    HotkeyAction::PlayPause,     HotkeyAction::SeekBack,       HotkeyAction::SeekForward,
    HotkeyAction::VolumeUp,      HotkeyAction::VolumeDown,     HotkeyAction::Mute,
    HotkeyAction::Shuffle,       HotkeyAction::Repeat,         HotkeyAction::Previous,
    HotkeyAction::Next,          HotkeyAction::PrevChapter,    HotkeyAction::NextChapter,
    HotkeyAction::Minimize,      HotkeyAction::Open,           HotkeyAction::Settings,
    HotkeyAction::ToggleQueue,   HotkeyAction::ToggleMiniMode, HotkeyAction::Quit,
    HotkeyAction::MinimizeToTray,
};

struct KeyChord {
    UINT modifiers = 0;
    UINT vk = 0;

    bool empty() const noexcept { return vk == 0; }

    bool matches(WPARAM key) const noexcept {
        if (empty() || key != vk) return false;
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        return ((modifiers & kModCtrl) != 0) == ctrl &&
               ((modifiers & kModShift) != 0) == shift &&
               ((modifiers & kModAlt) != 0) == alt;
    }
};

struct HotkeySlots {
    KeyChord primary{};
    KeyChord secondary{};
};

inline KeyChord chord(UINT vk, UINT modifiers = 0) {
    return KeyChord{modifiers, vk};
}

inline void applyDefaults(HotkeySlots (&slots)[static_cast<size_t>(HotkeyAction::Count)]) {
    using HA = HotkeyAction;
    slots[static_cast<size_t>(HA::PlayPause)] = {chord(VK_SPACE), chord('P')};
    slots[static_cast<size_t>(HA::SeekBack)] = {chord(VK_LEFT), chord('A')};
    slots[static_cast<size_t>(HA::SeekForward)] = {chord(VK_RIGHT), chord('D')};
    slots[static_cast<size_t>(HA::VolumeUp)] = {chord(VK_UP), chord('W')};
    slots[static_cast<size_t>(HA::VolumeDown)] = {chord(VK_DOWN), chord('S')};
    slots[static_cast<size_t>(HA::Shuffle)] = {chord('F'), {}};
    slots[static_cast<size_t>(HA::Repeat)] = {chord('R'), {}};
    slots[static_cast<size_t>(HA::Previous)] = {chord(VK_PRIOR), chord(VK_OEM_4)};
    slots[static_cast<size_t>(HA::Next)] = {chord(VK_NEXT), chord(VK_OEM_6)};
    slots[static_cast<size_t>(HA::Minimize)] = {chord(VK_ESCAPE), {}};
    slots[static_cast<size_t>(HA::Open)] = {chord('O'), {}};
    slots[static_cast<size_t>(HA::Settings)] = {chord(VK_OEM_COMMA, kModCtrl), {}};
    slots[static_cast<size_t>(HA::ToggleQueue)] = {chord('L'), {}};
    slots[static_cast<size_t>(HA::Quit)] = {chord('Q', kModCtrl), {}};
    slots[static_cast<size_t>(HA::MinimizeToTray)] = {chord('M', kModCtrl), {}};
    slots[static_cast<size_t>(HA::PrevChapter)] = {chord('Q'), chord(VK_OEM_1)};
    slots[static_cast<size_t>(HA::NextChapter)] = {chord('E'), chord(VK_OEM_7)};
    slots[static_cast<size_t>(HA::Mute)] = {chord('M'), {}};
    slots[static_cast<size_t>(HA::ToggleMiniMode)] = {chord('M', kModShift), {}};
}

inline const wchar_t* actionLabel(HotkeyAction action, bool chinese) {
    switch (action) {
    case HotkeyAction::PlayPause: return chinese ? L"播放 / 暂停" : L"Play / Pause";
    case HotkeyAction::SeekBack: return chinese ? L"快退" : L"Seek back";
    case HotkeyAction::SeekForward: return chinese ? L"快进" : L"Seek forward";
    case HotkeyAction::VolumeUp: return chinese ? L"增大音量" : L"Volume up";
    case HotkeyAction::VolumeDown: return chinese ? L"减小音量" : L"Volume down";
    case HotkeyAction::Shuffle: return chinese ? L"随机播放" : L"Shuffle";
    case HotkeyAction::Repeat: return chinese ? L"循环播放" : L"Repeat";
    case HotkeyAction::Previous: return chinese ? L"上一首" : L"Previous";
    case HotkeyAction::Next: return chinese ? L"下一首" : L"Next";
    case HotkeyAction::Minimize: return chinese ? L"最小化" : L"Minimize";
    case HotkeyAction::Open: return chinese ? L"打开文件" : L"Open files";
    case HotkeyAction::Settings: return chinese ? L"打开设置" : L"Open settings";
    case HotkeyAction::ToggleQueue: return chinese ? L"显示或隐藏队列" : L"Toggle queue";
    case HotkeyAction::ToggleMiniMode: return chinese ? L"切换迷你模式" : L"Toggle mini mode";
    case HotkeyAction::Quit: return chinese ? L"退出" : L"Quit";
    case HotkeyAction::MinimizeToTray: return chinese ? L"最小化到托盘" : L"Minimize to tray";
    case HotkeyAction::PrevChapter: return chinese ? L"上一章节" : L"Previous chapter";
    case HotkeyAction::NextChapter: return chinese ? L"下一章节" : L"Next chapter";
    case HotkeyAction::Mute: return chinese ? L"静音" : L"Mute";
    default: return L"";
    }
}

inline std::wstring vkName(UINT vk) {
    switch (vk) {
    case VK_SPACE: return L"Space";
    case VK_LEFT: return L"←";
    case VK_RIGHT: return L"→";
    case VK_UP: return L"↑";
    case VK_DOWN: return L"↓";
    case VK_ESCAPE: return L"Esc";
    case VK_PRIOR: return L"Page Up";
    case VK_NEXT: return L"Page Down";
    case VK_OEM_1: return L";";
    case VK_OEM_4: return L"[";
    case VK_OEM_6: return L"]";
    case VK_OEM_7: return L"'";
    case VK_OEM_COMMA: return L",";
    case VK_DELETE: return L"Delete";
    default:
        if (vk >= 'A' && vk <= 'Z') return std::wstring(1, static_cast<wchar_t>(vk));
        if (vk >= '0' && vk <= '9') return std::wstring(1, static_cast<wchar_t>(vk));
        return L"Key";
    }
}

inline std::wstring formatChord(const KeyChord& c, bool chinese) {
    if (c.empty()) return chinese ? L"未绑定" : L"Empty";
    std::wstring out;
    if (c.modifiers & kModCtrl) out += L"Ctrl+";
    if (c.modifiers & kModShift) out += L"Shift+";
    if (c.modifiers & kModAlt) out += L"Alt+";
    out += vkName(c.vk);
    return out;
}

inline KeyChord captureFromMessage(WPARAM vk) {
    if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN ||
        vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL) {
        return {};
    }
    UINT mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= kModCtrl;
    if (GetKeyState(VK_SHIFT) & 0x8000) mods |= kModShift;
    if (GetKeyState(VK_MENU) & 0x8000) mods |= kModAlt;
    return chord(static_cast<UINT>(vk), mods);
}

inline float clampSeekStepSeconds(float seconds) {
    return std::clamp(seconds, 0.1f, 60.0f);
}

inline DWORD seekStepToTenths(float seconds) {
    return static_cast<DWORD>(std::lround(clampSeekStepSeconds(seconds) * 10.0f));
}

inline float seekStepFromTenths(DWORD tenths) {
    return clampSeekStepSeconds(static_cast<float>(tenths) / 10.0f);
}

inline DWORD packChord(const KeyChord& c) {
    return (static_cast<DWORD>(c.modifiers & 0xFFFFu) << 16) | (c.vk & 0xFFFFu);
}

inline KeyChord unpackChord(DWORD packed) {
    return KeyChord{static_cast<UINT>((packed >> 16) & 0xFFFFu),
                    static_cast<UINT>(packed & 0xFFFFu)};
}

}  // namespace crystune::settings
