#define wWinMain crystuneUiLayoutTestWinMain
#include "main.cpp"
#undef wWinMain

#include "TestChecks.h"

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {

bool rectsOverlap(const RectF& a, const RectF& b) {
    if (a.Width <= 0.0f || a.Height <= 0.0f || b.Width <= 0.0f || b.Height <= 0.0f) return false;
    const float left = std::max(a.X, b.X);
    const float top = std::max(a.Y, b.Y);
    const float right = std::min(a.GetRight(), b.GetRight());
    const float bottom = std::min(a.GetBottom(), b.GetBottom());
    return (right - left) > 0.5f && (bottom - top) > 0.5f;
}

bool rectsEqual(const RectF& a, const RectF& b) {
    return std::fabs(a.X - b.X) < 0.01f && std::fabs(a.Y - b.Y) < 0.01f &&
           std::fabs(a.Width - b.Width) < 0.01f && std::fabs(a.Height - b.Height) < 0.01f;
}

bool rectInWindow(const RectF& r, float width, float height) {
    return r.Width > 0.0f && r.Height > 0.0f && r.X >= -0.01f && r.Y >= -0.01f &&
           r.GetRight() <= width + 0.01f && r.GetBottom() <= height + 0.01f;
}

bool rectContainsRect(const RectF& outer, const RectF& inner) {
    return outer.X <= inner.X + 0.01f && outer.Y <= inner.Y + 0.01f &&
           outer.GetRight() >= inner.GetRight() - 0.01f &&
           outer.GetBottom() >= inner.GetBottom() - 0.01f;
}

void assertNoPairwiseOverlap(const std::vector<RectF>& rects, float width, float height) {
    for (size_t i = 0; i < rects.size(); ++i) {
        CHECK(rectInWindow(rects[i], width, height));
        for (size_t j = i + 1; j < rects.size(); ++j) {
            CHECK(!rectsOverlap(rects[i], rects[j]));
        }
    }
}

void assertTopBarInvariant(const UiLayout& base, const UiLayout& variant, float mainW) {
    CHECK(rectsEqual(base.queue, variant.queue));
    CHECK(rectsEqual(base.open, variant.open));
    CHECK(rectsEqual(base.settings, variant.settings));
    CHECK(rectsEqual(base.miniMode, variant.miniMode));
    CHECK(rectsEqual(base.topDivider, variant.topDivider));
    CHECK(rectsEqual(base.minimize, variant.minimize));
    CHECK(rectsEqual(base.close, variant.close));
    CHECK(variant.minimize.GetRight() <= mainW && variant.close.GetRight() <= mainW);
}

void assertTransportSymmetryAndCenter(const UiLayout& l) {
    const float playCenter = l.play.X + l.play.Width * 0.5f;
    const float backdropCenter = l.backdropArea.X + l.backdropArea.Width * 0.5f;
    const float progressCenter = l.progressTrack.X + l.progressTrack.Width * 0.5f;
    CHECK(std::fabs(playCenter - backdropCenter) < 0.01f);
    CHECK(std::fabs(playCenter - progressCenter) < 0.01f);
    const float leftSlotW = l.previous.X - l.progressTrack.X;
    const float rightSlotW = l.progressTrack.GetRight() - l.next.GetRight();
    CHECK(std::fabs(leftSlotW - rightSlotW) < 0.01f);
}

void assertChapterHoverZoneValid(const UiLayout& l) {
    CHECK(rectContainsRect(l.mainArea, l.chapterHoverZone));
    CHECK(rectContainsRect(l.progressDirtyRect, l.chapterHoverZone));
    CHECK(rectContainsRect(l.chapterHoverZone, l.chapterPrev));
    CHECK(rectContainsRect(l.chapterHoverZone, l.chapterStrip));
    CHECK(rectContainsRect(l.chapterHoverZone, l.chapterNext));
    CHECK(rectContainsRect(l.chapterHoverZone, l.progressHit));
    CHECK(rectContainsRect(l.chapterHoverZone, l.timeLeft));
    CHECK(rectContainsRect(l.chapterHoverZone, l.timeRight));
    for (const RectF& other : {l.statusPill, l.repeat, l.shuffle, l.previous, l.play, l.next,
                               l.mute, l.volumeTrack}) {
        CHECK(!rectsOverlap(l.chapterHoverZone, other));
    }
}

std::vector<std::uint8_t> makeSolidPbgra(int width, int height, std::uint8_t b, std::uint8_t g,
                                         std::uint8_t r, std::uint8_t a = 255) {
    std::vector<std::uint8_t> buf(static_cast<size_t>(width) * height * 4);
    for (size_t i = 0; i + 3 < buf.size(); i += 4) {
        buf[i + 0] = b;
        buf[i + 1] = g;
        buf[i + 2] = r;
        buf[i + 3] = a;
    }
    return buf;
}

}  // namespace

int main() {
    // The default filter is shared by Open music and Add to queue.
    for (auto ext : crystune::defaults::kExtensions)
        CHECK(PathMatchSpecW((std::wstring(L"music") + ext).c_str(), kAudioFileFilter));
    CHECK(PathMatchSpecW(L"mono.mp1", kAudioFileFilter));
    CHECK(PathMatchSpecW(L"track.MP2", kAudioFileFilter));
    CHECK(PathMatchSpecW(L"track.mp3", kAudioFileFilter));
    CHECK(!PathMatchSpecW(L"track.mp10", kAudioFileFilter));

    // 1. Base Scheme A (Small/Card, queue collapsed)
    const UiLayout cardClosed =
        computeUiLayout(false, false, QueuePosition::Side, CoverPresentation::Card);
    {
        const UiLayout& l = cardClosed;
        CHECK(l.windowW == 520.0f);
        CHECK(l.windowH == 320.0f);
        CHECK(!l.isMini && !l.hasQueue && !l.fullBleed);
        CHECK(l.cover.Width == 112.0f && l.cover.Height == 112.0f);
        CHECK(l.coverRadius == 12.0f);
        CHECK(!l.coverStroke);
        CHECK(l.backdropArea.X == 0.0f && l.backdropArea.Y == 0.0f &&
              l.backdropArea.Width == 520.0f && l.backdropArea.Height == 320.0f);
        CHECK(l.queue.X < l.open.X);
        CHECK(l.repeat.X < l.shuffle.X);
        CHECK(l.minimize.GetRight() <= 520.0f && l.close.GetRight() <= 520.0f);
        assertTransportSymmetryAndCenter(l);
        assertChapterHoverZoneValid(l);
        CHECK(l.chapterQuietH == 4.0f && l.progressTrack.Height == 4.0f);
        CHECK(l.chapterExpandedH > l.chapterQuietH);
        CHECK(l.statusPill.GetBottom() + 4.0f <= l.chapterTooltipY);
        CHECK(l.chapterTooltipY + l.chapterTooltipH + 4.0f <=
              l.chapterExpandedBottomY - (l.chapterExpandedH + 2.0f));
        assertNoPairwiseOverlap(
            {l.brand, l.queue, l.open, l.settings, l.miniMode, l.minimize, l.close},
            l.windowW, l.windowH);
        assertNoPairwiseOverlap(
            {l.cover, l.title, l.chapterStrip, l.progressTrack, l.play},
            l.windowW, l.windowH);
        assertNoPairwiseOverlap(
            {l.repeat, l.shuffle, l.previous, l.play, l.next, l.mute, l.volumeTrack},
            l.windowW, l.windowH);
        assertNoPairwiseOverlap({l.chapterPrev, l.chapterStrip, l.chapterNext}, l.windowW,
                                l.windowH);
    }

    // 2. Side Queue (Scheme D) — top bar & minimize/close remain untouched in main pane
    {
        const UiLayout l =
            computeUiLayout(false, true, QueuePosition::Side, CoverPresentation::Card);
        CHECK(l.windowW == 820.0f);
        CHECK(l.windowH == 320.0f);
        CHECK(l.sideQueue && !l.bottomQueue);
        CHECK(l.visibleQueueRows == 8);
        CHECK(l.backdropArea.X == 0.0f && l.backdropArea.Y == 0.0f &&
              l.backdropArea.Width == 520.0f && l.backdropArea.Height == 320.0f);
        CHECK(l.queueDivider.X == 520.0f && l.queueDivider.Width == 1.0f &&
              l.queueDivider.Height == 320.0f);
        CHECK(l.queue.X < l.open.X);
        CHECK(l.repeat.X < l.shuffle.X);
        assertTopBarInvariant(cardClosed, l, 520.0f);
        assertTransportSymmetryAndCenter(l);
        CHECK(std::fabs(l.queueRowsArea.Height - l.visibleQueueRows * l.queueRowHeight) < 0.01f);
        assertNoPairwiseOverlap(
            {l.brand, l.queue, l.open, l.settings, l.miniMode, l.minimize, l.close,
             l.queueTitle, l.queueCount, l.queueAdd, l.queueMore},
            l.windowW, l.windowH);
        CHECK(!rectsOverlap(l.queueRowsArea, l.queueScrollbar));
    }

    // 3. Flat Bottom Queue (Scheme J)
    {
        const UiLayout l =
            computeUiLayout(false, true, QueuePosition::Bottom, CoverPresentation::Card);
        CHECK(l.windowW == 520.0f);
        CHECK(l.windowH == 544.0f);
        CHECK(!l.sideQueue && l.bottomQueue);
        CHECK(!l.coverStroke);
        CHECK(l.visibleQueueRows == 5);
        CHECK(l.backdropArea.X == 0.0f && l.backdropArea.Y == 0.0f &&
              l.backdropArea.Width == 520.0f && l.backdropArea.Height == 320.0f);
        CHECK(l.queuePanel.X == 0.0f && l.queuePanel.Y == 320.0f &&
              l.queuePanel.Width == 520.0f && l.queuePanel.Height == 224.0f);
        CHECK(l.queueDivider.X == 0.0f && l.queueDivider.Y == 320.0f &&
              l.queueDivider.Width == 520.0f && l.queueDivider.Height == 1.0f);
        CHECK(l.queue.X < l.open.X);
        CHECK(l.repeat.X < l.shuffle.X);
        assertTopBarInvariant(cardClosed, l, 520.0f);
        assertTransportSymmetryAndCenter(l);
        CHECK(std::fabs(l.queueRowsArea.Height - l.visibleQueueRows * l.queueRowHeight) < 0.01f);
        assertNoPairwiseOverlap(
            {l.queueTitle, l.queueCount, l.queueAdd, l.queueMore, l.queueRowsArea,
             l.queueScrollbar},
            l.windowW, l.windowH);
    }

    // 4. Large Square Cover (320x320) across Collapsed / Side Queue / Bottom Queue (700/1000 width, symmetric flanks, fixed main controls)
    {
        const UiLayout lc =
            computeUiLayout(false, false, QueuePosition::Side, CoverPresentation::FullBleed);
        CHECK(lc.fullBleed && lc.windowW == 700.0f && lc.windowH == 320.0f);
        CHECK(lc.cover.X == 0.0f && lc.cover.Y == 0.0f && lc.cover.Width == 320.0f &&
              lc.cover.Height == 320.0f);
        CHECK(lc.coverRadius == 0.0f && !lc.coverShadow && !lc.coverStroke);
        CHECK(lc.fullBleedDivider.X == 320.0f);
        CHECK(lc.backdropArea.X == 320.0f && lc.backdropArea.Y == 0.0f &&
              lc.backdropArea.Width == 380.0f && lc.backdropArea.Height == 320.0f);
        CHECK(lc.queue.X < lc.open.X);
        CHECK(lc.repeat.X < lc.shuffle.X);
        CHECK(lc.minimize.GetRight() <= 700.0f && lc.close.GetRight() <= 700.0f);
        assertTransportSymmetryAndCenter(lc);
        assertChapterHoverZoneValid(lc);
        assertNoPairwiseOverlap(
            {lc.cover, lc.brand, lc.queue, lc.open, lc.settings, lc.miniMode, lc.minimize,
             lc.close},
            lc.windowW, lc.windowH);
        assertNoPairwiseOverlap(
            {lc.cover, lc.repeat, lc.shuffle, lc.previous, lc.play, lc.next, lc.mute,
             lc.volumeTrack},
            lc.windowW, lc.windowH);

        const UiLayout l =
            computeUiLayout(false, true, QueuePosition::Side, CoverPresentation::FullBleed);
        CHECK(l.fullBleed && l.windowW == 1000.0f && l.windowH == 320.0f);
        CHECK(l.cover.X == 0.0f && l.cover.Y == 0.0f && l.cover.Width == 320.0f &&
              l.cover.Height == 320.0f);
        CHECK(l.coverRadius == 0.0f && !l.coverStroke);
        CHECK(l.fullBleedDivider.X == 320.0f);
        CHECK(l.backdropArea.X == 320.0f && l.backdropArea.Y == 0.0f &&
              l.backdropArea.Width == 380.0f && l.backdropArea.Height == 320.0f);
        CHECK(l.queue.X < l.open.X);
        CHECK(l.repeat.X < l.shuffle.X);
        assertTopBarInvariant(lc, l, 700.0f);
        assertTransportSymmetryAndCenter(l);
        CHECK(l.statusPill.GetBottom() + 4.0f <= l.chapterTooltipY);
        CHECK(l.chapterTooltipY + l.chapterTooltipH + 4.0f <=
              l.chapterExpandedBottomY - (l.chapterExpandedH + 2.0f));
        CHECK(l.brand.X >= 320.0f && l.title.X >= 320.0f && l.progressTrack.X >= 320.0f);
        assertNoPairwiseOverlap(
            {l.cover, l.brand, l.queue, l.open, l.settings, l.miniMode, l.minimize, l.close,
             l.queueTitle, l.queueCount, l.queueAdd, l.queueMore},
            l.windowW, l.windowH);
        assertNoPairwiseOverlap(
            {l.cover, l.repeat, l.shuffle, l.previous, l.play, l.next, l.mute, l.volumeTrack,
             l.queuePanel},
            l.windowW, l.windowH);

        const UiLayout lb =
            computeUiLayout(false, true, QueuePosition::Bottom, CoverPresentation::FullBleed);
        CHECK(lb.fullBleed && lb.bottomQueue && lb.windowW == 700.0f && lb.windowH == 544.0f);
        CHECK(lb.backdropArea.X == 320.0f && lb.backdropArea.Y == 0.0f &&
              lb.backdropArea.Width == 380.0f && lb.backdropArea.Height == 320.0f);
        CHECK(lb.queuePanel.X == 0.0f && lb.queuePanel.Y == 320.0f &&
              lb.queuePanel.Width == 700.0f && lb.queuePanel.Height == 224.0f);
        CHECK(lb.queueDivider.X == 0.0f && lb.queueDivider.Y == 320.0f &&
              lb.queueDivider.Width == 700.0f && lb.queueDivider.Height == 1.0f);
        assertTopBarInvariant(lc, lb, 700.0f);
        assertTransportSymmetryAndCenter(lb);
        assertNoPairwiseOverlap(
            {lb.queueTitle, lb.queueCount, lb.queueAdd, lb.queueMore, lb.queueRowsArea,
             lb.queueScrollbar},
            lb.windowW, lb.windowH);
    }

    // 5. Mini Mode (Scheme B)
    {
        const UiLayout l =
            computeUiLayout(true, true, QueuePosition::Bottom, CoverPresentation::FullBleed);
        CHECK(l.isMini);
        CHECK(l.windowW == 520.0f);
        CHECK(l.windowH == 112.0f);
        CHECK(!l.hasQueue && !l.fullBleed && !l.hasVolume && !l.hasTransportModes &&
              !l.hasChapters);
        CHECK(l.cover.Width == 64.0f && l.cover.Height == 64.0f && !l.coverStroke);
        CHECK(l.backdropArea.Width == 520.0f && l.backdropArea.Height == 112.0f);
        CHECK(std::fabs(l.progressTrack.GetBottom() - l.windowH) < 0.01f);
        assertNoPairwiseOverlap(
            {l.cover, l.title, l.previous, l.play, l.next, l.miniMode, l.pin, l.queue, l.mute,
             l.minimize, l.close, l.progressTrack},
            l.windowW, l.windowH);
    }

    // 6. Configurable queue right column metadata
    {
        PlaylistItem item{};
        item.path = L"D:\\Music\\CityPop\\01 - Plastic Love.flac";
        item.artist = L"Mariya Takeuchi";
        item.cue = false;
        CHECK(queueRightText(item, QueueRightInfo::Artist) == L"Mariya Takeuchi");
        CHECK(queueRightText(item, QueueRightInfo::Format) == L"FLAC");
        CHECK(queueRightText(item, QueueRightInfo::Folder) == L"CityPop");
        CHECK(queueRightText(item, QueueRightInfo::None).empty());

        PlaylistItem cueItem{};
        cueItem.path = L"D:\\Lossless\\Album.cue";
        cueItem.cue = true;
        CHECK(queueRightText(cueItem, QueueRightInfo::Format) == L"CUE");
    }

    // 7. Cover backdrop luma analysis and blur filter
    {
        auto light = makeSolidPbgra(32, 32, 235, 240, 248);
        const auto lightRes = crystune::paint::computeBackdropLumaAndBlur(light.data(), 32, 32);
        CHECK(lightRes.isLight);
        CHECK(lightRes.avgLuma > 0.8f);
        CHECK(lightRes.lumaStd < 0.02f);
        CHECK(lightRes.scrimExtra < 0.01f);

        auto dark = makeSolidPbgra(32, 32, 28, 24, 22);
        const auto darkRes = crystune::paint::computeBackdropLumaAndBlur(dark.data(), 32, 32);
        CHECK(!darkRes.isLight);
        CHECK(darkRes.avgLuma < 0.2f);
        CHECK(darkRes.lumaStd < 0.02f);
        CHECK(darkRes.scrimExtra < 0.01f);

        std::vector<std::uint8_t> split(64u * 64u * 4u, 0);
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < 64; ++x) {
                const size_t idx = (static_cast<size_t>(y) * 64 + x) * 4;
                split[idx + 0] = 250;
                split[idx + 1] = 250;
                split[idx + 2] = 250;
                split[idx + 3] = 255;
            }
        }
        for (int y = 32; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                const size_t idx = (static_cast<size_t>(y) * 64 + x) * 4;
                split[idx + 3] = 255;
            }
        }
        const auto splitRes = crystune::paint::computeBackdropLumaAndBlur(split.data(), 64, 64);
        CHECK(splitRes.lumaStd > 0.25f);
        CHECK(splitRes.scrimExtra > 0.0f);
        CHECK(splitRes.topLuma > splitRes.bottomLuma + 0.5f);

        auto impulse = makeSolidPbgra(32, 32, 0, 0, 0, 255);
        const size_t centerIdx = (16u * 32u + 16u) * 4u;
        impulse[centerIdx + 0] = 255;
        impulse[centerIdx + 1] = 255;
        impulse[centerIdx + 2] = 255;
        (void)crystune::paint::computeBackdropLumaAndBlur(impulse.data(), 32, 32, 3, 4);
        const size_t neighborIdx = (16u * 32u + 17u) * 4u;
        CHECK(impulse[centerIdx + 2] < 64);
        CHECK(impulse[neighborIdx + 2] > 0);
    }

    // 8. Hotkey ToggleMiniMode defaults & roundtrip
    {
        using namespace crystune::settings;
        HotkeySlots hotkeys[static_cast<size_t>(HotkeyAction::Count)]{};
        applyDefaults(hotkeys);
        const auto& mini =
            hotkeys[static_cast<size_t>(HotkeyAction::ToggleMiniMode)].primary;
        CHECK(mini.vk == 'M' && mini.modifiers == kModShift);
        const KeyChord roundtrip = unpackChord(packChord(mini));
        CHECK(roundtrip.vk == mini.vk && roundtrip.modifiers == mini.modifiers);
        int seenCount = 0;
        for (HotkeyAction action : kHotkeyDisplayOrder) {
            if (action == HotkeyAction::ToggleMiniMode) ++seenCount;
        }
        CHECK(seenCount == 1);
        CHECK(*actionLabel(HotkeyAction::ToggleMiniMode, true) != L'\0');
        CHECK(*actionLabel(HotkeyAction::ToggleMiniMode, false) != L'\0');
    }

    // 9. Redesigned two-pane Settings window across all 4 tabs
    {
        CHECK(kSettingsLogicalWidth == 656.0f && kSettingsLogicalHeight == 480.0f);

        // Appearance tab fits one screen with zero vertical scroll
        {
            const SettingsLayout l =
                buildSettingsLayout(SettingsTab::Appearance, 0.0f, kSettingsLogicalWidth);
            CHECK(l.contentHeight <= kSettingsLogicalHeight);
            CHECK(l.groupCount == 2);
            CHECK(l.themeTrough.Width == 184.0f);
            CHECK(l.cream.GetRight() < l.dark.X && l.dark.GetRight() < l.systemTheme.X);
            CHECK(l.themeTrough.X >= l.groupBox[0].X + 160.0f);
            CHECK(l.coverCard.GetRight() < l.coverFullBleed.X);
            CHECK(l.queueBottom.GetRight() < l.queueSide.X);
            std::vector<RectF> rects = {
                l.close,            l.navTab[0],          l.navTab[1],       l.navTab[2],
                l.navTab[3],        l.coverBackdropToggle, l.cream,         l.dark,
                l.systemTheme,      l.coverCard,          l.coverFullBleed,  l.queueSide,
                l.queueBottom,      l.queueRightArtist,   l.queueRightFormat, l.queueRightFolder,
                l.queueRightNone, l.solidBackgroundToggle,
            };
            for (const RectF& icon : l.appIcon) rects.push_back(icon);
            assertNoPairwiseOverlap(rects, kSettingsLogicalWidth, kSettingsLogicalHeight);
            const auto tabHit =
                settingsHitTest(l, l.navTab[1].X + 10.0f, l.navTab[1].Y + 10.0f);
            CHECK(tabHit.kind == SettingsHitKind::Tab && tabHit.action == 1);
            const auto sysHit = settingsHitTest(l, l.systemTheme.X + 10.0f,
                                                l.systemTheme.Y + 10.0f);
            CHECK(sysHit.kind == SettingsHitKind::SystemTheme);
            const auto queueBottomHit = settingsHitTest(l, l.queueBottom.X + 10.0f,
                                                        l.queueBottom.Y + 10.0f);
            CHECK(queueBottomHit.kind == SettingsHitKind::QueueBottom);
            const auto queueSideHit = settingsHitTest(l, l.queueSide.X + 10.0f,
                                                      l.queueSide.Y + 10.0f);
            CHECK(queueSideHit.kind == SettingsHitKind::QueueSide);
            const auto iconHit =
                settingsHitTest(l, l.appIcon[2].X + 10.0f, l.appIcon[2].Y + 10.0f);
            CHECK(iconHit.kind == SettingsHitKind::AppIcon && iconHit.action == 2);
            const auto toggleHit = settingsHitTest(l, l.coverBackdropToggle.X + 10.0f,
                                                   l.coverBackdropToggle.Y + 10.0f);
            CHECK(toggleHit.kind == SettingsHitKind::CoverBackdropToggle);
            CHECK(l.solidBackgroundToggle.GetBottom() < l.coverBackdropToggle.Y);
            CHECK(settingsHitTest(l, l.solidBackgroundToggle.X + 20, l.solidBackgroundToggle.Y + 11)
                      .kind == SettingsHitKind::SolidBackgroundToggle);
        }

        // Playback tab fits one screen
        {
            const SettingsLayout l =
                buildSettingsLayout(SettingsTab::Playback, 0.0f, kSettingsLogicalWidth);
            CHECK(l.contentHeight <= kSettingsLogicalHeight);
            CHECK(l.groupCount == 2);
            assertNoPairwiseOverlap(
                {l.close, l.navTab[0], l.navTab[1], l.navTab[2], l.navTab[3], l.seekMinus,
                 l.seekValue, l.seekPlus, l.wheelVolume, l.wheelSeek, l.numberKeySeekToggle,
                 l.prefetchNextToggle, l.cueAsPlaylistToggle},
                kSettingsLogicalWidth, kSettingsLogicalHeight);
        }

        // General tab fits one screen
        {
            const SettingsLayout l =
                buildSettingsLayout(SettingsTab::General, 0.0f, kSettingsLogicalWidth);
            CHECK(l.contentHeight <= kSettingsLogicalHeight);
            CHECK(l.groupCount == 2);
            assertNoPairwiseOverlap(
                {l.close, l.navTab[0], l.navTab[1], l.navTab[2], l.navTab[3], l.chinese,
                 l.english, l.startupCentered, l.startupRemembered, l.closeToTrayOn,
                 l.closeToTrayOff, l.singleInstanceToggle, l.edgeSnapToggle,
                 l.autoCheckToggle, l.updateOnExitToggle, l.associationSummary, l.defaultPlayer},
                kSettingsLogicalWidth, kSettingsLogicalHeight);
            CHECK(l.associationSummary.GetBottom() < kSettingsHeaderH);
            CHECK(l.associationSummary.GetRight() < l.defaultPlayer.X);
            CHECK(settingsHitTest(l, l.associationSummary.X + 8, l.associationSummary.Y + 8).kind ==
                  SettingsHitKind::AssociationSummary);
            CHECK(l.defaultPlayer.GetBottom() < kSettingsHeaderH);
            CHECK(l.defaultPlayer.GetRight() < l.close.X);
            CHECK(settingsHitTest(l, l.defaultPlayer.X + 8, l.defaultPlayer.Y + 8).kind ==
                  SettingsHitKind::DefaultPlayer);
            for (auto tab : {SettingsTab::Appearance, SettingsTab::Playback, SettingsTab::Hotkeys}) {
                const auto other = buildSettingsLayout(tab, 0.0f, kSettingsLogicalWidth);
                CHECK(other.defaultPlayer.Width == 0 && other.associationSummary.Width == 0);
                CHECK(settingsHitTest(other, l.defaultPlayer.X + 8, l.defaultPlayer.Y + 8).kind !=
                      SettingsHitKind::DefaultPlayer);
            }
            const auto snapHit =
                settingsHitTest(l, l.edgeSnapToggle.X + l.edgeSnapToggle.Width * 0.5f,
                                l.edgeSnapToggle.Y + l.edgeSnapToggle.Height * 0.5f);
            CHECK(snapHit.kind == SettingsHitKind::EdgeSnapToggle);
            CHECK(l.autoCheckToggle.Y > l.edgeSnapToggle.Y);
            CHECK(l.updateOnExitToggle.Y > l.autoCheckToggle.Y);
            CHECK(settingsHitTest(l, l.autoCheckToggle.X + 8, l.autoCheckToggle.Y + 8).kind ==
                  SettingsHitKind::AutoCheckToggle);
            CHECK(settingsHitTest(l, l.updateOnExitToggle.X + 8, l.updateOnExitToggle.Y + 8).kind ==
                  SettingsHitKind::UpdateOnExitToggle);
        }

        // Hotkeys tab: all 19 actions placed in 3 groups cleanly
        {
            const SettingsLayout l =
                buildSettingsLayout(SettingsTab::Hotkeys, 0.0f, kSettingsLogicalWidth);
            CHECK(l.groupCount == 3);
            CHECK(l.resetHotkeys.Width > 0.0f);
            CHECK(!rectsOverlap(l.resetHotkeys, l.close));
            const auto resetHit =
                settingsHitTest(l, l.resetHotkeys.X + 10.0f, l.resetHotkeys.Y + 10.0f);
            CHECK(resetHit.kind == SettingsHitKind::ResetHotkeys);

            size_t groupedCount = 0;
            int actionSeen[static_cast<size_t>(crystune::settings::HotkeyAction::Count)]{};
            for (const auto& group : kHotkeyGroups) {
                for (size_t i = 0; i < group.count; ++i) {
                    const auto idx = static_cast<size_t>(group.actions[i]);
                    ++actionSeen[idx];
                    ++groupedCount;
                }
            }
            CHECK(groupedCount == static_cast<size_t>(crystune::settings::HotkeyAction::Count));
            std::vector<RectF> keyRects = {l.close, l.resetHotkeys, l.navTab[0], l.navTab[1],
                                           l.navTab[2], l.navTab[3]};
            for (size_t i = 0; i < static_cast<size_t>(crystune::settings::HotkeyAction::Count);
                 ++i) {
                CHECK(actionSeen[i] == 1);
                keyRects.push_back(l.hotkeyPrimary[i]);
                keyRects.push_back(l.hotkeySecondary[i]);
            }
            assertNoPairwiseOverlap(keyRects, kSettingsLogicalWidth, l.contentHeight);
        }
    }

    // 10. Unified 6-theme packs (logo + light/dark palette) and default C pairing
    {
        auto colorEq = [](const Color& a, BYTE aa, BYTE rr, BYTE gg, BYTE bb) {
            return a.GetA() == aa && a.GetR() == rr && a.GetG() == gg && a.GetB() == bb;
        };
        auto luma709 = [](const Color& c) {
            return (0.2126f * c.GetR() + 0.7152f * c.GetG() + 0.0722f * c.GetB()) / 255.0f;
        };

        CHECK(kDefaultAppIconVariant == 2);
        const UiPalette cLight = paletteFor(ThemeMode::Cream, 2);
        const UiPalette cDark = paletteFor(ThemeMode::Dark, 2);
        CHECK(!cLight.dark && cDark.dark);
        CHECK(colorEq(cLight.shellTop, 255, 251, 247, 239));
        CHECK(colorEq(cLight.accent, 255, 181, 99, 73));
        CHECK(colorEq(cDark.shellTop, 255, 36, 29, 31));
        CHECK(colorEq(cDark.accentSecondary, 255, 227, 146, 124));

        std::vector<Color> lightAccents;
        std::vector<Color> darkSecondaries;
        for (uint32_t v = 0; v < kAppIconVariantCount; ++v) {
            CHECK(*appIconVariantName(v, true) != L'\0');
            CHECK(*appIconVariantName(v, false) != L'\0');
            const UiPalette lp = paletteFor(ThemeMode::Cream, v);
            const UiPalette dp = paletteFor(ThemeMode::Dark, v);
            CHECK(!lp.dark && dp.dark);
            CHECK(luma709(lp.shellTop) > luma709(lp.textPrimary) + 0.6f);
            CHECK(luma709(dp.textPrimary) > luma709(dp.shellTop) + 0.6f);
            lightAccents.push_back(lp.accent);
            darkSecondaries.push_back(dp.accentSecondary);
        }
        for (size_t i = 0; i < lightAccents.size(); ++i) {
            for (size_t j = i + 1; j < lightAccents.size(); ++j) {
                const bool sameLight =
                    lightAccents[i].GetR() == lightAccents[j].GetR() &&
                    lightAccents[i].GetG() == lightAccents[j].GetG() &&
                    lightAccents[i].GetB() == lightAccents[j].GetB();
                const bool sameDark =
                    darkSecondaries[i].GetR() == darkSecondaries[j].GetR() &&
                    darkSecondaries[i].GetG() == darkSecondaries[j].GetG() &&
                    darkSecondaries[i].GetB() == darkSecondaries[j].GetB();
                CHECK(!sameLight);
                CHECK(!sameDark);
            }
        }

        App testApp;
        testApp.appIconVariant = 0;
        testApp.theme = ThemeMode::Dark;
        testApp.coverBackdrop = false;
        const UiPalette eDarkA = effectivePalette(testApp);
        CHECK(eDarkA.dark);
        CHECK(colorEq(eDarkA.accentSecondary, 255, 78, 206, 198));

        testApp.appIconVariant = 4;
        testApp.coverBackdrop = true;
        // Simulated light backdrop bitmap presence isn't needed for dark branch, check dark branch
        const UiPalette eBackdropDarkE = effectivePalette(testApp);
        CHECK(eBackdropDarkE.dark);
        CHECK(colorEq(eBackdropDarkE.accentSecondary, 255, 62, 204, 162));

        // Crystal Note palettes & diagonal split swatches across all 6 unified themes
        auto rgbDist = [](const Color& a, const Color& b) {
            const float dr = static_cast<float>(a.GetR()) - static_cast<float>(b.GetR());
            const float dg = static_cast<float>(a.GetG()) - static_cast<float>(b.GetG());
            const float db = static_cast<float>(a.GetB()) - static_cast<float>(b.GetB());
            return std::sqrt(dr * dr + dg * dg + db * db);
        };
        for (uint32_t v = 0; v < kAppIconVariantCount; ++v) {
            const auto lightC = crystalPaletteFor(v, false);
            const auto darkC = crystalPaletteFor(v, true);
            CHECK(luma709(darkC.fTopLeft) > luma709(lightC.fTopLeft));
            CHECK(luma709(darkC.fBotLeft) > luma709(lightC.fBotLeft));

            const auto checkFacets = [&](const crystune::paint::CrystalPalette& cp) {
                CHECK(rgbDist(cp.fTopLeft, cp.fTopRight) >= 18.0f);
                CHECK(rgbDist(cp.fTopRight, cp.fMidRight) >= 18.0f);
                CHECK(rgbDist(cp.fMidRight, cp.fBotRight) >= 18.0f);
                CHECK(rgbDist(cp.fBotRight, cp.fBotLeft) >= 18.0f);
                CHECK(rgbDist(cp.fBotLeft, cp.fMidLeft) >= 18.0f);
                CHECK(rgbDist(cp.fMidLeft, cp.fTopLeft) >= 18.0f);
            };
            checkFacets(lightC);
            checkFacets(darkC);

            const ThemeSwatchPair sp = themeSwatchPairFor(v);
            CHECK(luma709(sp.lightHalf) > luma709(sp.darkHalf) + 0.18f);
        }

        // B (Violet) stays cool-toned while F (Rose) stays warm pink-rose
        const UiPalette bLight = paletteFor(ThemeMode::Cream, 1);
        const UiPalette fLight = paletteFor(ThemeMode::Cream, 5);
        CHECK(bLight.accent.GetB() > bLight.accent.GetR());
        CHECK(fLight.accent.GetR() > fLight.accent.GetB());
        CHECK(wcsstr(appIconVariantName(5, true), L"圆形") == nullptr);
        CHECK(wcsncmp(appIconVariantName(2, true), L"C ", 2) != 0);
    }

    // 11. DirectWrite ellipsis trimming sign does not chain or overflow across repeated draws
    //     + WIC D2D exercise for Crystal Note, diagonal swatch, and analytic gradient shadow
    {
        struct ComInitGuard {
            HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            ~ComInitGuard() {
                if (SUCCEEDED(hr)) CoUninitialize();
            }
        } comGuard;
        CHECK(SUCCEEDED(comGuard.hr) || comGuard.hr == RPC_E_CHANGED_MODE);

        crystune::paint::Device device;
        CHECK(device.initialize());

        ComPtr<IWICBitmap> wicBitmap;
        CHECK(SUCCEEDED(device.wic->CreateBitmap(160, 160, GUID_WICPixelFormat32bppPBGRA,
                                                 WICBitmapCacheOnLoad, &wicBitmap)));
        CHECK(wicBitmap != nullptr);

        const D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f,
            96.0f);
        // Compare visible pixels with the center of the clickable area, not the
        // font's line box. Use white ink on black to isolate text and symbols.
        {
            App ui;
            CHECK(ui.device.initialize());
            UiPalette contrast{};
            const Color white(255, 255, 255, 255);
            contrast.textPrimary = contrast.textSecondary = contrast.textOnAccent = white;
            contrast.panelTop = contrast.panelBottom = contrast.control = contrast.accent =
                contrast.accentStrong = Color(255, 0, 0, 0);
            ComPtr<IWICBitmap> bitmap;
            CHECK(SUCCEEDED(ui.device.wic->CreateBitmap(200, 128, GUID_WICPixelFormat32bppPBGRA,
                                                        WICBitmapCacheOnLoad, &bitmap)));
            ComPtr<ID2D1RenderTarget> target;
            CHECK(SUCCEEDED(ui.device.factory->CreateWicBitmapRenderTarget(
                bitmap.Get(), &rtProps, &target)));
            auto* dw = ui.device.dwrite.Get();
            for (float scale : {2.0f, 1.5f, 1.25f, 1.0f}) {
                CHECK(ensureUiFonts(ui, ui.paintResources, scale));
                CHECK(ensureSettingsFonts(ui, ui.settingsPaintResources, scale));
                auto centered = [&](const RectF& box, auto paint) {
                    target->BeginDraw();
                    target->Clear(D2D1::ColorF(D2D1::ColorF::Black));
                    target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
                    paint();
                    CHECK(SUCCEEDED(target->EndDraw()));
                    std::vector<UINT32> pixels(200 * 128);
                    CHECK(SUCCEEDED(bitmap->CopyPixels(nullptr, 800, 800 * 128,
                                                       reinterpret_cast<BYTE*>(pixels.data()))));
                    int left = 200, right = 0, top = 128, bottom = 0;
                    for (int y = 0; y < 128; ++y) {
                        for (int x = 0; x < 200; ++x) {
                            if ((pixels[y * 200 + x] & 0xff) < 72) continue;
                            left = std::min(left, x);
                            right = std::max(right, x + 1);
                            top = std::min(top, y);
                            bottom = std::max(bottom, y + 1);
                        }
                    }
                    CHECK(left < right && top < bottom);
                    const float dx = (left + right - (box.X + box.GetRight()) * scale) * 0.5f;
                    const float dy = (top + bottom - (box.Y + box.GetBottom()) * scale) * 0.5f;
                    if (std::fabs(dx) > 1 || std::fabs(dy) > 1)
                        std::cerr << "scale " << scale << " ink offset " << dx << ", " << dy << '\n';
                    CHECK(std::fabs(dx) <= 1 && std::fabs(dy) <= 1);
                };
                const auto general = buildSettingsLayout(SettingsTab::General, 0, kSettingsLogicalWidth);
                for (auto label : {L"简体中文", L"English", L"始终居中", L"记住位置", L"收起到托盘", L"直接退出",
                                   L"Center", L"Remember", L"Hide to tray", L"Quit app"}) {
                    const auto text = std::wstring_view(label);
                    const bool close = text == L"收起到托盘" || text == L"直接退出" ||
                                       text == L"Hide to tray" || text == L"Quit app";
                    const RectF segment(8, 8, close ? general.closeToTrayOn.Width : general.chinese.Width, 24);
                    centered(segment, [&] {
                        drawSettingsSegmentItem(target.Get(), dw, segment, 1, 0, label,
                                                ui.settingsPaintResources, contrast);
                    });
                }
                for (const auto& layout : {
                         computeUiLayout(false, false, QueuePosition::Side, CoverPresentation::Card),
                         computeUiLayout(false, false, QueuePosition::Side, CoverPresentation::FullBleed),
                         computeUiLayout(true, false, QueuePosition::Side, CoverPresentation::Card)}) {
                    const bool compact = layout.fullBleed || layout.isMini;
                    auto& fonts = ui.paintResources;
                    auto* play = compact ? fonts.symbol20.Get() : fonts.symbol24.Get();
                    auto* skip = compact ? fonts.symbol16.Get() : fonts.symbol20.Get();
                    for (auto glyph : {kGlyphPrevious, kGlyphNext, kGlyphPlay, kGlyphPause}) {
                        const bool primary = glyph == kGlyphPause || glyph == kGlyphPlay;
                        const float width = primary ? layout.play.Width : layout.previous.Width;
                        const RectF button(4, 4, width, width);
                        centered(button, [&] {
                            drawButton(target.Get(), dw, button, 0, primary, glyph, primary ? play : skip,
                                       contrast, 0, fonts.transport);
                        });
                    }
                }
            }
        }
        // Render the cached shell itself. Checking layout rectangles alone misses
        // gradients whose endpoints move when an unrelated pane expands.
        auto renderPlayer = [&](App& app, float scale, bool includeQueue = false,
                                bool withBitmap = false) {
            const UiLayout l = currentLayout(app);
            ComPtr<IWICBitmap> page;
            CHECK(SUCCEEDED(device.wic->CreateBitmap(
                static_cast<UINT>(l.windowW * scale), static_cast<UINT>(l.windowH * scale),
                GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &page)));
            ComPtr<ID2D1RenderTarget> target;
            CHECK(SUCCEEDED(device.factory->CreateWicBitmapRenderTarget(page.Get(), &rtProps,
                                                                        &target)));
            if (withBitmap) {
                auto pixels = makeSolidPbgra(64, 64, 0xa0, 0x70, 0x40);
                auto props = D2D1::BitmapProperties(
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
                CHECK(SUCCEEDED(target->CreateBitmap(D2D1::SizeU(64, 64), pixels.data(),
                                                     64 * 4, props, &app.coverBackdropBitmap)));
            }
            target->BeginDraw();
            target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
            paintShellLayer(app, target.Get(), effectivePalette(app));
            CHECK(SUCCEEDED(target->EndDraw()));
            app.coverBackdropBitmap.Reset();
            WICRect crop{0, 0, static_cast<INT>((includeQueue ? l.windowW : l.mainArea.Width) * scale),
                         static_cast<INT>((includeQueue ? l.windowH : l.mainArea.Height) * scale)};
            std::vector<UINT32> pixels(static_cast<size_t>(crop.Width) * crop.Height);
            CHECK(SUCCEEDED(page->CopyPixels(&crop, crop.Width * 4,
                static_cast<UINT>(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data()))));
            return pixels;
        };
        for (auto style : {CoverPresentation::Card, CoverPresentation::FullBleed}) {
            App shell;
            shell.coverStyle = style;
            enum class Backdrop { Theme, Fallback, Bitmap };
            for (auto mode : {Backdrop::Theme, Backdrop::Fallback, Backdrop::Bitmap}) {
                shell.coverBackdrop = mode != Backdrop::Theme;
                const bool withBitmap = mode == Backdrop::Bitmap;
                for (float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
                    shell.queueVisible = false;
                    const auto closed = renderPlayer(shell, scale, false, withBitmap);
                    shell.queueVisible = true;
                    for (auto position : {QueuePosition::Side, QueuePosition::Bottom}) {
                        shell.queuePosition = position;
                        CHECK(closed == renderPlayer(shell, scale, false, withBitmap));
                    }
                }
            }
        }

        {
            App solid;
            CHECK(!solid.solidBackground && !solid.coverBackdrop);
            toggleBackground(solid, SettingsHitKind::CoverBackdropToggle);
            CHECK(solid.coverBackdrop);
            toggleBackground(solid, SettingsHitKind::SolidBackgroundToggle);
            CHECK(solid.solidBackground && !solid.coverBackdrop);
            for (uint32_t variant = 0; variant < kAppIconVariantCount; ++variant) {
                solid.appIconVariant = variant;
                for (bool dark : {false, true}) {
                    solid.theme = ThemeMode::System;
                    solid.systemDarkTheme = dark;
                    solid.queueVisible = true;
                    solid.miniMode = variant % 3 == 2;
                    solid.queuePosition = variant % 3 ? QueuePosition::Side : QueuePosition::Bottom;
                    const auto frame = renderPlayer(solid, 1.0f, true);
                    CHECK(std::all_of(frame.begin(), frame.end(), [dark](UINT32 p) {
                        return p == (dark ? 0xff1c1c1cu : 0xffffffffu);
                    }));
                    CHECK(colorsEqual(effectivePalette(solid).accent,
                                      paletteForResolved(dark, variant).accent));
                }
            }
            toggleBackground(solid, SettingsHitKind::CoverBackdropToggle);
            CHECK(!solid.solidBackground && solid.coverBackdrop);
        }

        // The status, title and external-window action fit together in both languages.
        {
            App general;
            general.settingsTab = SettingsTab::General;
            CHECK(general.device.initialize());
            const auto header = buildSettingsLayout(general.settingsTab, 0, kSettingsLogicalWidth);
            for (float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
                ComPtr<IWICBitmap> page;
                CHECK(SUCCEEDED(general.device.wic->CreateBitmap(
                    static_cast<UINT>(kSettingsLogicalWidth * scale),
                    static_cast<UINT>(kSettingsLogicalHeight * scale), GUID_WICPixelFormat32bppPBGRA,
                    WICBitmapCacheOnLoad, &page)));
                ComPtr<ID2D1RenderTarget> target;
                CHECK(SUCCEEDED(general.device.factory->CreateWicBitmapRenderTarget(
                    page.Get(), &rtProps, &target)));
                for (auto language : {UiLanguage::Chinese, UiLanguage::English}) {
                    general.language = language;
                    const bool zh = language == UiLanguage::Chinese;
                    CHECK(std::wstring(defaultPlayerLabel(general)) ==
                          (zh ? L"设置默认文件关联" : L"Set default file associations"));
                    general.associations.reset();
                    CHECK(associationLabel(general) == (zh ? L"正在检查…" : L"Checking…"));
                    CHECK(SUCCEEDED(paintSettingsToTarget(general, target.Get(), scale,
                        kSettingsLogicalWidth, kSettingsLogicalHeight)));
                    auto& fonts = general.settingsPaintResources;
                    const auto* ink = fonts.controls.measure(general.device.dwrite.Get(),
                                                            fonts.option.Get(), defaultPlayerLabel(general));
                    CHECK(ink && ink->width + 22 + 12 <= header.defaultPlayer.Width);
                    const auto* title = fonts.controls.measure(general.device.dwrite.Get(),
                        fonts.title.Get(), zh ? L"常规与窗口" : L"General");
                    CHECK(title && title->width + 8 < header.associationSummary.X - header.groupBox[0].X);
                    const auto checkStatus = [&](const wchar_t* expected) {
                        CHECK(associationLabel(general) == expected);
                        const auto* label = fonts.controls.measure(general.device.dwrite.Get(),
                                                                  fonts.option.Get(), expected);
                        CHECK(label && label->width + 20 + 10 <= header.associationSummary.Width);
                    };
                    auto& formats = general.associations.emplace().formats;
                    checkStatus(zh ? L"无法确认" : L"Unavailable");
                    formats.fill(AssociationState::Other);
                    checkStatus(zh ? L"已关联 0 / 24" : L"0 / 24 linked");
                    std::fill_n(formats.begin(), 12, AssociationState::Current);
                    checkStatus(zh ? L"已关联 12 / 24" : L"12 / 24 linked");
                    formats.back() = AssociationState::Unknown;
                    checkStatus(zh ? L"关联 12 · 未知 1" : L"12 linked, 1 N/A");
                    general.showAssociationDetails = true;
                    const auto paintDetails = [&] {
                        CHECK(SUCCEEDED(paintSettingsToTarget(general, target.Get(), scale,
                            kSettingsLogicalWidth, kSettingsLogicalHeight)));
                        const auto box = associationDetailsRect(header, *general.associations);
                        CHECK(box.Y > header.associationSummary.GetBottom());
                        CHECK(box.GetBottom() < kSettingsLogicalHeight);
                        for (auto ext : crystune::defaults::kExtensions) {
                            const auto* run = fonts.controls.measure(general.device.dwrite.Get(),
                                                                    fonts.option.Get(), ext);
                            CHECK(run && run->width + 12 < (box.Width - 28) / 6 - 6);
                        }
                    };
                    paintDetails();
                    std::fill_n(formats.rbegin(), 11, AssociationState::Unknown);
                    checkStatus(zh ? L"关联 12 · 未知 11" : L"12 linked, 11 N/A");
                    paintDetails();
                    formats.fill(AssociationState::Current);
                    checkStatus(zh ? L"已全部关联" : L"All 24 linked");
                    paintDetails();
                    // Details replace the settings rows, so even switches that
                    // would sit below the last group must disappear entirely.
                    const auto readBottom = [&] {
                        WICRect area{static_cast<INT>((header.updateOnExitToggle.X - 8) * scale),
                                     static_cast<INT>(header.updateOnExitToggle.Y * scale),
                                     static_cast<INT>(50 * scale), static_cast<INT>(20 * scale)};
                        std::vector<UINT32> pixels(area.Width * area.Height);
                        CHECK(SUCCEEDED(page->CopyPixels(&area, area.Width * 4,
                            static_cast<UINT>(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data()))));
                        return pixels;
                    };
                    const auto before = readBottom();
                    general.updater.onExit = !general.updater.onExit;
                    syncSettingsAnimationsImmediate(general);
                    paintDetails();
                    CHECK(before == readBottom());
                    general.showAssociationDetails = false;
                    CHECK(SUCCEEDED(paintSettingsToTarget(general, target.Get(), scale,
                        kSettingsLogicalWidth, kSettingsLogicalHeight)));
                    CHECK(before != readBottom());
                }
            }
        }

        // Exercise the actual About cards without creating a window or loading user settings.
        // The bundled copy should fit on one page after a language or display scale change.
        {
            App about;
            CHECK(about.device.initialize());
            const auto update = aboutUpdateButton(kAboutLogicalWidth);
            CHECK(update.X > 240 && update.GetRight() <= kAboutLogicalWidth - 24);
            CHECK(update.Y > 0 && update.GetBottom() < kAboutContentTop);
            CHECK(!aboutUpdateHit(150, 38) && aboutUpdateHit(update.X + 12, update.Y + 12));
            CHECK(aboutReleasesHit(kAboutLogicalWidth - 50, kAboutLogicalHeight - 20));
            CHECK(!aboutReleasesHit(update.X + 12, update.Y + 12));
            CHECK(about.updater.autoCheck && !about.updater.onExit);
            for (float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
                ComPtr<IWICBitmap> page;
                CHECK(SUCCEEDED(about.device.wic->CreateBitmap(
                    static_cast<UINT>(kAboutLogicalWidth * scale),
                    static_cast<UINT>(kAboutLogicalHeight * scale), GUID_WICPixelFormat32bppPBGRA,
                    WICBitmapCacheOnLoad, &page)));
                ComPtr<ID2D1RenderTarget> target;
                CHECK(SUCCEEDED(about.device.factory->CreateWicBitmapRenderTarget(
                    page.Get(), &rtProps, &target)));
                for (auto language : {UiLanguage::Chinese, UiLanguage::English}) {
                    about.language = language;
                    // If font metrics or available height force wrapping, the last
                    // line must still be reachable. Returning to full size resets it.
                    constexpr float shortHeight = 360.0f;
                    constexpr float shortView = shortHeight - kAboutContentTop - kAboutContentBottomPad;
                    about.aboutScroll = 1000.0f;
                    CHECK(SUCCEEDED(paintAboutToTarget(about, target.Get(), scale,
                                                       kAboutLogicalWidth, shortHeight)));
                    CHECK(about.aboutScroll > 0);
                    CHECK(std::fabs(about.aboutScroll + shortView - about.aboutContentHeight) < 0.01f);
                    const float height = about.aboutContentHeight;
                    CHECK(SUCCEEDED(paintAboutToTarget(about, target.Get(), scale,
                                                       kAboutLogicalWidth, kAboutLogicalHeight)));
                    CHECK(about.settingsPaintResources.dpiScale == scale);
                    CHECK(about.settingsPaintResources.chineseUi == (language == UiLanguage::Chinese));
                    CHECK(about.aboutContentHeight == height && about.aboutScroll == 0);
                }
            }
        }
        ComPtr<ID2D1RenderTarget> rt;
        CHECK(SUCCEEDED(device.factory->CreateWicBitmapRenderTarget(wicBitmap.Get(), &rtProps, &rt)));
        CHECK(rt != nullptr);

        crystune::paint::TextFormats formats;
        CHECK(formats.ensure(device.dwrite.Get(), 1.25f, L"Segoe MDL2 Assets", true,
                             L"Microsoft YaHei", L"Microsoft YaHei"));
        CHECK(formats.captionFont != nullptr);

        rt->BeginDraw();
        for (int i = 0; i < 4000; ++i) {
            crystune::paint::drawText(
                rt.Get(), device.dwrite.Get(), formats.captionFont.Get(),
                L"01:44  ·  \u221202:33", RectF(0.0f, 0.0f, 120.0f, 24.0f),
                Color(255, 255, 255, 255), DWRITE_TEXT_ALIGNMENT_LEADING,
                DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true);
        }

        DWRITE_TRIMMING trimming{};
        ComPtr<IDWriteInlineObject> retainedSign;
        CHECK(SUCCEEDED(formats.captionFont->GetTrimming(&trimming, &retainedSign)));
        CHECK(retainedSign == nullptr);
        CHECK(trimming.granularity == DWRITE_TRIMMING_GRANULARITY_NONE);

        crystune::paint::drawText(
            rt.Get(), device.dwrite.Get(), formats.captionFont.Get(),
            L"01:44", RectF(0.0f, 0.0f, 80.0f, 24.0f),
            Color(255, 255, 255, 255), DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);

        // Verify analytic gradient shadows (circle & rounded-rect), diagonal swatches, and Crystal Note vectors
        crystune::paint::drawRoundedShadow(rt.Get(), RectF(16.0f, 16.0f, 44.0f, 44.0f), 22.0f,
                                           Color(80, 32, 24, 20), 3, 2.0f);
        crystune::paint::drawRoundedShadow(rt.Get(), RectF(72.0f, 16.0f, 64.0f, 64.0f), 12.0f,
                                           Color(80, 32, 24, 20), 4, 3.0f);
        for (uint32_t v = 0; v < kAppIconVariantCount; ++v) {
            crystune::paint::drawCrystalLogo(rt.Get(), RectF(10.0f, 90.0f, 24.0f, 24.0f),
                                             crystalPaletteFor(v, false), false);
            crystune::paint::drawCrystalLogo(rt.Get(), RectF(40.0f, 90.0f, 48.0f, 48.0f),
                                             crystalPaletteFor(v, true), true);
            const ThemeSwatchPair pair = themeSwatchPairFor(v);
            crystune::paint::drawDiagonalSplitSwatch(
                rt.Get(), RectF(100.0f, 90.0f, 26.0f, 26.0f), 6.5f, pair.lightHalf, pair.darkHalf,
                Color(64, 128, 128, 128), v == 0, v == 1 ? 0.65f : -1.0f);
        }

        // 14. Non-square (160x90) artwork decode preserves aspect ratio on both cover and backdrop
        {
            ComPtr<IWICBitmap> wideBmp;
            CHECK(SUCCEEDED(device.wic->CreateBitmap(160, 90, GUID_WICPixelFormat32bppBGRA,
                                                     WICBitmapCacheOnLoad, &wideBmp)));
            {
                ComPtr<IWICBitmapLock> lock;
                WICRect rc{0, 0, 160, 90};
                CHECK(SUCCEEDED(wideBmp->Lock(&rc, WICBitmapLockWrite, &lock)));
                UINT stride = 0, bufSize = 0;
                BYTE* ptr = nullptr;
                CHECK(SUCCEEDED(lock->GetStride(&stride)));
                CHECK(SUCCEEDED(lock->GetDataPointer(&bufSize, &ptr)));
                for (UINT y = 0; y < 90; ++y) {
                    BYTE* row = ptr + static_cast<size_t>(y) * stride;
                    for (UINT x = 0; x < 160; ++x) {
                        row[x * 4 + 0] = static_cast<BYTE>(60 + x);
                        row[x * 4 + 1] = static_cast<BYTE>(80 + y);
                        row[x * 4 + 2] = 175;
                        row[x * 4 + 3] = 255;
                    }
                }
            }
            ComPtr<IStream> memStream;
            CHECK(SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &memStream)));
            ComPtr<IWICBitmapEncoder> encoder;
            CHECK(SUCCEEDED(device.wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)));
            CHECK(SUCCEEDED(encoder->Initialize(memStream.Get(), WICBitmapEncoderNoCache)));
            ComPtr<IWICBitmapFrameEncode> frame;
            CHECK(SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)));
            CHECK(SUCCEEDED(frame->Initialize(nullptr)));
            CHECK(SUCCEEDED(frame->SetSize(160, 90)));
            WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
            CHECK(SUCCEEDED(frame->SetPixelFormat(&pf)));
            CHECK(SUCCEEDED(frame->WriteSource(wideBmp.Get(), nullptr)));
            CHECK(SUCCEEDED(frame->Commit()));
            CHECK(SUCCEEDED(encoder->Commit()));
            STATSTG stat{};
            CHECK(SUCCEEDED(memStream->Stat(&stat, STATFLAG_NONAME)));
            std::vector<std::uint8_t> pngBytes(static_cast<size_t>(stat.cbSize.QuadPart));
            LARGE_INTEGER zero{};
            CHECK(SUCCEEDED(memStream->Seek(zero, STREAM_SEEK_SET, nullptr)));
            ULONG readBytes = 0;
            CHECK(SUCCEEDED(memStream->Read(pngBytes.data(), static_cast<ULONG>(pngBytes.size()),
                                            &readBytes)));
            CHECK(readBytes == pngBytes.size());

            auto assets =
                device.decodeCoverFromMemory(rt.Get(), pngBytes.data(), pngBytes.size(), 320);
            CHECK(assets.cover != nullptr);
            CHECK(assets.backdrop != nullptr);
            const D2D1_SIZE_U coverPx = assets.cover->GetPixelSize();
            const D2D1_SIZE_U backdropPx = assets.backdrop->GetPixelSize();
            const float expectedRatio = 160.0f / 90.0f;
            CHECK(coverPx.width > coverPx.height);
            CHECK(std::fabs(static_cast<float>(coverPx.width) / coverPx.height - expectedRatio) <
                  0.05f);
            CHECK(backdropPx.width > backdropPx.height);
            CHECK(backdropPx.height >= 64u && backdropPx.width <= 192u);
            CHECK(std::fabs(static_cast<float>(backdropPx.width) / backdropPx.height -
                            expectedRatio) < 0.06f);
            crystune::paint::fillRoundedBitmap(
                rt.Get(), assets.cover.Get(), RectF(0.0f, 0.0f, 320.0f, 320.0f), 0.0f,
                crystune::paint::BitmapCropAlign::Center);
            crystune::paint::fillRoundedBitmap(
                rt.Get(), assets.backdrop.Get(), RectF(0.0f, 0.0f, 160.0f, 160.0f), 0.0f,
                crystune::paint::BitmapCropAlign::Center, 0.75f);
        }

        CHECK(SUCCEEDED(rt->EndDraw()));

        formats.reset();
        rt.Reset();
        wicBitmap.Reset();
        device.releaseAll();
    }

    // 12. ThemeMode::System, CoverPresentation::Card, QueuePosition::Bottom, edgeSnap defaults & resolution
    {
        App defaultApp;
        CHECK(defaultApp.theme == ThemeMode::System);
        CHECK(defaultApp.coverStyle == CoverPresentation::Card);
        CHECK(defaultApp.queuePosition == QueuePosition::Bottom);
        CHECK(defaultApp.edgeSnap);
        CHECK(!resolveThemeIsDark(ThemeMode::Cream, false));
        CHECK(!resolveThemeIsDark(ThemeMode::Cream, true));
        CHECK(resolveThemeIsDark(ThemeMode::Dark, false));
        CHECK(resolveThemeIsDark(ThemeMode::Dark, true));
        CHECK(!resolveThemeIsDark(ThemeMode::System, false));
        CHECK(resolveThemeIsDark(ThemeMode::System, true));

        defaultApp.coverBackdrop = false;
        defaultApp.systemDarkTheme = false;
        CHECK(!effectivePalette(defaultApp).dark);
        defaultApp.systemDarkTheme = true;
        CHECK(effectivePalette(defaultApp).dark);
    }

    // 13. Native Windows 11 DWM borderless frame size exactness & DwmExtendFrameIntoClientArea
    {
        const DWORD style = WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX;
        CHECK((style & WS_CAPTION) == 0);
        CHECK(windowSizeForLogicalClient(style, 0, 520, 320, 96).cx == 520);
        CHECK(windowSizeForLogicalClient(style, 0, 520, 320, 96).cy == 320);
        CHECK(windowSizeForLogicalClient(style, 0, 520, 320, 120).cx == 650);
        CHECK(windowSizeForLogicalClient(style, 0, 520, 320, 120).cy == 400);
        CHECK(windowSizeForLogicalClient(style, 0, 700, 544, 144).cx == 1050);
        CHECK(windowSizeForLogicalClient(style, 0, 700, 544, 144).cy == 816);
        CHECK(windowSizeForLogicalClient(style, 0, 520, 320, 192).cx == 1040);
        CHECK(windowSizeForLogicalClient(style, 0, 520, 320, 192).cy == 640);

        struct ShadowHost {
            static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
                switch (msg) {
                case WM_NCCALCSIZE: return 0;
                case WM_NCHITTEST: return HTCLIENT;
                case WM_NCLBUTTONDBLCLK: return 0;
                case WM_NCACTIVATE: return IsIconic(hwnd) ? DefWindowProcW(hwnd, msg, wp, lp) : TRUE;
                case WM_ERASEBKGND: return 1;
                case WM_NCPAINT: return 0;
                default: return DefWindowProcW(hwnd, msg, wp, lp);
                }
            }
        };
        const wchar_t* clsName = L"CrystuneLayoutTestDwmHost";
        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = ShadowHost::proc;
        wc.lpszClassName = clsName;
        CHECK(RegisterClassExW(&wc) != 0);
        const SIZE expected = windowSizeForLogicalClient(style, 0, 520, 320, 96);
        HWND host = CreateWindowExW(0, clsName, L"CrystuneDwmHost", style, 0, 0, expected.cx,
                                    expected.cy, nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(host != nullptr);
        applyWindowTheme(host, paletteFor(ThemeMode::Cream, kDefaultAppIconVariant));
        SetWindowPos(host, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        SetWindowTextW(host, L"Updated Title");
        SendMessageW(host, WM_SETICON, ICON_SMALL, 0);
        CHECK((GetWindowLongPtrW(host, GWL_STYLE) & WS_CAPTION) == 0);
        RECT wr{};
        RECT cr{};
        CHECK(GetWindowRect(host, &wr));
        CHECK(GetClientRect(host, &cr));
        CHECK((wr.right - wr.left) == expected.cx);
        CHECK((wr.bottom - wr.top) == expected.cy);
        CHECK((wr.right - wr.left) == (cr.right - cr.left));
        CHECK((wr.bottom - wr.top) == (cr.bottom - cr.top));
        const MARGINS m{0, 0, 0, 1};
        CHECK(SUCCEEDED(DwmExtendFrameIntoClientArea(host, &m)));

        // Returning from Windows Settings can race a slow previous query. Merge
        // repeated activations, discard stale answers and never start registration.
        {
            using namespace crystune::defaults;
            App controller;
            controller.settingsHwnd = host;
            SetWindowLongPtrW(host, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&controller));
            settingsWndProc(host, WM_ACTIVATE, WA_ACTIVE, 0);
            CHECK(!controller.associationQuery.valid());
            controller.settingsTab = SettingsTab::General;
            std::promise<AssociationStatus> stale;
            controller.associationQuery = stale.get_future();
            settingsWndProc(host, WM_ACTIVATE, WA_INACTIVE, 0);
            CHECK(!controller.refreshAssociationsAgain);
            settingsWndProc(host, WM_ACTIVATE, WA_ACTIVE, 0);
            settingsWndProc(host, WM_ACTIVATE, WA_CLICKACTIVE, 0);
            CHECK(controller.refreshAssociationsAgain && !controller.associations);
            stale.set_value({});
            static std::atomic<int> scans{0};
            consumeAssociationQuery(controller, [] {
                ++scans;
                AssociationStatus fresh;
                fresh.formats.fill(AssociationState::Current);
                return fresh;
            });
            CHECK(!controller.associations && !controller.refreshAssociationsAgain);
            CHECK(controller.associationQuery.wait_for(std::chrono::seconds(3)) ==
                  std::future_status::ready);
            consumeAssociationQuery(controller);
            CHECK(scans == 1 && controller.associations && controller.associations->complete());
            CHECK(!controller.defaultPlayerRequest.valid() && !controller.settingsDirty);
            const auto openDetails = [&] {
                applySettingsChoice(controller, {SettingsHitKind::AssociationSummary});
                CHECK(controller.showAssociationDetails && !controller.defaultPlayerRequest.valid());
            };
            openDetails();
            const auto layout = buildSettingsLayout(SettingsTab::General, 0, kSettingsLogicalWidth);
            // No click-through to the language switch or an uncovered setting.
            for (const auto& control : {layout.english, layout.updateOnExitToggle}) {
                const auto hit = settingsHitTest(layout, control.X + 3, control.Y + 3, true);
                CHECK(hit.kind == SettingsHitKind::DismissAssociations);
                applySettingsChoice(controller, hit);
                CHECK(!controller.showAssociationDetails && !controller.settingsDirty);
                openDetails();
            }
            settingsWndProc(host, WM_KEYDOWN, VK_ESCAPE, 0);
            CHECK(!controller.showAssociationDetails && controller.settingsHwnd == host);
            openDetails();
            settingsWndProc(host, WM_ACTIVATE, WA_INACTIVE, 0);
            CHECK(!controller.showAssociationDetails);
            // On reactivation an old "all linked" must not remain visible
            // while Windows is busy or after an unexpected query failure.
            std::promise<AssociationStatus> failed;
            controller.associationQuery = failed.get_future();
            failed.set_exception(std::make_exception_ptr(std::runtime_error("lookup failed")));
            consumeAssociationQuery(controller);
            CHECK(controller.associations && !controller.associations->complete());
            CHECK(controller.associations->count(AssociationState::Unknown) == std::size(kExtensions));
            requestAssociationQuery(controller, [] {
                AssociationStatus status;
                status.formats.fill(AssociationState::Other);
                return status;
            });
            CHECK(!controller.associations && controller.associationQuery.valid());
            CHECK(controller.associationQuery.wait_for(std::chrono::seconds(3)) ==
                  std::future_status::ready);
            consumeAssociationQuery(controller);
            CHECK(controller.associations && controller.associations->count(AssociationState::Other) ==
                  std::size(kExtensions));
            openDetails();
            // A late answer must not populate another tab or a closed window.
            std::promise<AssociationStatus> late;
            controller.associationQuery = late.get_future();
            applySettingsChoice(controller, {SettingsHitKind::Tab, static_cast<uint32_t>(SettingsTab::Playback)});
            late.set_value({});
            consumeAssociationQuery(controller);
            CHECK(!controller.showAssociationDetails && !controller.associations &&
                  !controller.associationQuery.valid());
            applySettingsChoice(controller, {SettingsHitKind::Tab, static_cast<uint32_t>(SettingsTab::General)});
            CHECK(controller.associationQuery.valid() && !controller.defaultPlayerRequest.valid());
            settingsWndProc(host, WM_DESTROY, 0, 0);
            CHECK(controller.associationQuery.wait_for(std::chrono::seconds(10)) ==
                  std::future_status::ready);
            consumeAssociationQuery(controller);
            CHECK(!controller.associations && !controller.associationQuery.valid());
            SetWindowLongPtrW(host, GWLP_USERDATA, 0);
        }

        // A second click cannot launch a second request. Closing Settings before
        // registration completes must suppress any delayed navigation.
        {
            App controller;
            controller.settingsHwnd = host;
            controller.settingsTab = SettingsTab::General;
            SetWindowLongPtrW(host, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&controller));
            static std::atomic<int> registrations{0};
            const auto prepare = [](bool) {
                ++registrations;
                return true;
            };
            requestDefaultPlayer(controller, prepare);
            requestDefaultPlayer(controller, prepare);
            CHECK(controller.defaultPlayerRequest.valid() && controller.showDefaultPlayerSettings);
            CHECK(controller.defaultPlayerRequest.wait_for(std::chrono::seconds(3)) ==
                  std::future_status::ready);
            CHECK(registrations == 1);
            settingsWndProc(host, WM_DESTROY, 0, 0);
            CHECK(!controller.showDefaultPlayerSettings && !controller.settingsHwnd);
            consumeDefaultPlayerRequest(controller);
            CHECK(!controller.defaultPlayerRequest.valid());
            SetWindowLongPtrW(host, GWLP_USERDATA, 0);
        }

        // Route native clicks through About and WM_CLOSE without networking,
        // changing the user's tray, or installing a package. ShadowHost does
        // not run the real WM_DESTROY handler, so no settings are persisted.
        {
            using namespace crystune::update;
            App controller;
            controller.hwnd = host;
            controller.trayIconAdded = true;
            controller.closeToTray = true;
            controller.updater = Updater(
                [](bool previews, std::stop_token) -> std::optional<Release> {
                    return Release{"1.1.0", {}, 1, previews};
                },
                [](const Release&, std::stop_token) -> std::string { return "verified"; });
            controller.updater.setAutoCheck(false, 0);
            SetWindowLongPtrW(host, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&controller));
            const float scale = crystune::ui::scaleForDpi(GetDpiForWindow(host));
            const auto button = aboutUpdateButton(kAboutLogicalWidth);
            const LPARAM click = MAKELPARAM(static_cast<int>((button.X + 10) * scale),
                                            static_cast<int>((button.Y + 10) * scale));
            auto awaitPhase = [&](Phase expectedPhase) {
                for (int i = 0; i < 200 && controller.updater.phase() != expectedPhase; ++i) {
                    Sleep(5);
                    wndProc(host, WM_TIMER, kUpdateTimer, 0);
                }
                CHECK(controller.updater.phase() == expectedPhase);
            };
            // A notification from a background check never gives the
            // update action keyboard focus, even for a stable release.
            controller.updater.setAutoCheck(true, GetTickCount64());
            awaitPhase(Phase::Available);
            CHECK(!controller.updater.preview());
            aboutWndProc(host, WM_KEYDOWN, VK_SPACE, 0);
            aboutWndProc(host, WM_KEYDOWN, VK_RETURN, 0);
            CHECK(!controller.updater.busy() && !controller.forceQuit);
            CHECK(controller.updater.phase() == Phase::Available);
            controller.updater.setAutoCheck(false, GetTickCount64());
            aboutWndProc(host, WM_LBUTTONDOWN, 0, click);
            awaitPhase(Phase::Available);
            CHECK(controller.updater.preview() && !controller.forceQuit);
            CHECK(aboutUpdateLabel(controller).detail.find(L"1.1.0") != std::wstring::npos);
            // The same key normally pauses music. Entering About or checking
            // with the mouse must never arm an install on the next keypress.
            for (const auto key : {VK_SPACE, VK_RETURN}) {
                aboutWndProc(host, WM_KEYDOWN, key, 0);
                CHECK(!controller.updater.busy() && !controller.forceQuit);
                CHECK(controller.updater.phase() == Phase::Available);
            }
            aboutWndProc(host, WM_KEYDOWN, VK_TAB, 0);
            CHECK(controller.aboutFocus != AboutFocus::None);
            aboutWndProc(host, WM_KILLFOCUS, 0, 0);
            aboutWndProc(host, WM_KEYDOWN, VK_RETURN, 0);
            CHECK(!controller.updater.busy());
            aboutWndProc(host, WM_LBUTTONDOWN, 0, click);
            awaitPhase(Phase::Ready);
            CHECK(controller.updater.restartRequested() && controller.forceQuit);
            MSG quit{};
            CHECK(PeekMessageW(&quit, host, WM_CLOSE, WM_CLOSE, PM_REMOVE));
            controller.updater.cancelRestart();
            controller.forceQuit = false;
            controller.updater.setOnExit(true, GetTickCount64());
            awaitPhase(Phase::Ready);
            CHECK(controller.updater.shouldInstall() && !controller.updater.restartRequested());
            // Explicit keyboard navigation can still activate the ready button.
            aboutWndProc(host, WM_KEYDOWN, VK_TAB, 0);
            if (controller.aboutFocus == AboutFocus::Releases)
                aboutWndProc(host, WM_KEYDOWN, VK_TAB, 0);
            CHECK(controller.aboutFocus == AboutFocus::Update);
            aboutWndProc(host, WM_KEYDOWN, VK_RETURN, 1LL << 30);
            CHECK(!controller.forceQuit);
            aboutWndProc(host, WM_KEYDOWN, VK_RETURN, 0);
            CHECK(controller.forceQuit && controller.updater.restartRequested());
            CHECK(PeekMessageW(&quit, host, WM_CLOSE, WM_CLOSE, PM_REMOVE));
            controller.updater.cancelRestart();
            controller.forceQuit = false;
            wndProc(host, WM_CLOSE, 0, 0);
            CHECK(IsWindow(host) && !controller.confirmedExit);
            controller.closeToTray = false;
            wndProc(host, WM_CLOSE, 0, 0);
            CHECK(!IsWindow(host) && controller.confirmedExit);
            controller.hwnd = nullptr;
            controller.trayIconAdded = false;
        }
        UnregisterClassW(clsName, wc.hInstance);
    }

    // 15. Global 300ms AnimChannel progression, mid-flight reversal, and lerpPalette
    {
        CHECK(kAnimDurationMs == 300.0f);
        AnimChannel ch;
        ch.snap(0.0f);
        CHECK(!ch.active && ch.value == 0.0f);
        CHECK(!ch.advance(16.0f));

        ch.setTarget(1.0f);
        CHECK(ch.active);
        CHECK(ch.advance(150.0f));
        CHECK(std::fabs(ch.value - 0.875f) < 0.001f);
        CHECK(ch.active);

        // Reverse mid-flight without jump
        const float midValue = ch.value;
        ch.setTarget(0.0f);
        CHECK(ch.value == midValue);
        CHECK(ch.startValue == midValue);
        CHECK(ch.target == 0.0f);
        CHECK(ch.active);

        CHECK(ch.advance(150.0f));
        CHECK(ch.active && ch.value > 0.0f && ch.value < midValue);
        CHECK(ch.advance(150.0f));
        CHECK(ch.value == 0.0f && !ch.active);
        CHECK(!ch.advance(16.0f));

        const UiPalette cLight = paletteFor(ThemeMode::Cream, 2);
        const UiPalette cDark = paletteFor(ThemeMode::Dark, 2);
        CHECK(palettesEqual(lerpPalette(cLight, cDark, 0.0f), cLight));
        CHECK(palettesEqual(lerpPalette(cLight, cDark, 1.0f), cDark));
        const UiPalette midPal = lerpPalette(cLight, cDark, 0.5f);
        CHECK(std::fabs(midPal.darkT - 0.5f) < 0.01f);
        CHECK(midPal.shellTop.GetR() != cLight.shellTop.GetR());
        CHECK(midPal.shellTop.GetR() != cDark.shellTop.GetR());
    }

    // 16. Extended chapterHoverZone covers chapters, progress bar, gaps, and time labels
    {
        App chApp;
        PlaylistItem item{};
        item.startMs = 0;
        item.endMs = 120000;
        item.externalChapters = {
            {0, 40000, L"Ch 1", true},
            {40000, 80000, L"Ch 2", true},
            {80000, 120000, L"Ch 3", true},
        };
        chApp.playlist.push_back(std::move(item));
        chApp.order.reset(1);
        CHECK(chapterNavAvailable(chApp));

        const UiLayout card =
            computeUiLayout(false, false, QueuePosition::Side, CoverPresentation::Card);
        CHECK(contains(card.chapterHoverZone, card.timeLeft.X + 4.0f, card.timeLeft.Y + 4.0f));
        CHECK(contains(card.chapterHoverZone, card.progressTrack.X + 20.0f,
                       card.progressTrack.Y + 2.0f));
        CHECK(!contains(card.chapterHoverZone, card.play.X + 10.0f, card.play.Y + 10.0f));

        // Exact 1/3 boundary gap between segments 0 and 1 must still resolve cleanly
        CHECK(chapterIndexForX(chApp, card, card.progressTrack.X + card.progressTrack.Width / 6.0f) ==
              0);
        CHECK(chapterIndexForX(chApp, card, card.progressTrack.X + card.progressTrack.Width / 3.0f) ==
              1);
        CHECK(chapterIndexForX(chApp, card, card.progressTrack.GetRight()) == 2);

        syncAnimationsImmediate(chApp);
        CHECK(chApp.animChapterExpand.value == 0.0f);

        chApp.hover = Hit::None;
        chApp.hoverInChapterZone = true;
        applyMainAnimTargets(chApp, false);
        CHECK(chApp.animChapterExpand.target == 1.0f && chApp.animChapterExpand.active);
        CHECK(!hoverNeedsScene(Hit::TimeToggle, -1));

        chApp.hoverInChapterZone = false;
        chApp.hover = Hit::None;
        chApp.drag = DragTarget::None;
        applyMainAnimTargets(chApp, false);
        CHECK(chApp.animChapterExpand.target == 0.0f);
    }

    // 17. Multi-monitor Screen Edge Snapping (10 logical px, per-monitor DPI, WM_MOVING & DWM frame)
    {
        auto makeRect = [](LONG x, LONG y, LONG w, LONG h) -> RECT {
            return RECT{x, y, x + w, y + h};
        };
        auto checkRect = [](const RECT& actual, LONG x, LONG y, LONG w, LONG h) {
            CHECK(actual.left == x);
            CHECK(actual.top == y);
            CHECK((actual.right - actual.left) == w);
            CHECK((actual.bottom - actual.top) == h);
        };

        // 17a. Exact 10px inclusive boundary at 96 DPI
        const std::vector<SnapMonitorRect> single96 = {
            {RECT{0, 0, 1920, 1040}, 10},
        };
        {
            RECT r = makeRect(10, 200, 520, 320);
            CHECK(snapWindowRectToWorkAreas(r, single96));
            checkRect(r, 0, 200, 520, 320);

            r = makeRect(11, 200, 520, 320);
            CHECK(!snapWindowRectToWorkAreas(r, single96));
            checkRect(r, 11, 200, 520, 320);

            r = makeRect(1920 - 520 + 10, 200, 520, 320);
            CHECK(snapWindowRectToWorkAreas(r, single96));
            checkRect(r, 1920 - 520, 200, 520, 320);

            r = makeRect(1920 - 520 - 11, 200, 520, 320);
            CHECK(!snapWindowRectToWorkAreas(r, single96));

            r = makeRect(400, -10, 520, 320);
            CHECK(snapWindowRectToWorkAreas(r, single96));
            checkRect(r, 400, 0, 520, 320);

            r = makeRect(400, 11, 520, 320);
            CHECK(!snapWindowRectToWorkAreas(r, single96));

            r = makeRect(400, 1040 - 320 - 10, 520, 320);
            CHECK(snapWindowRectToWorkAreas(r, single96));
            checkRect(r, 400, 1040 - 320, 520, 320);

            r = makeRect(400, 1040 - 320 - 11, 520, 320);
            CHECK(!snapWindowRectToWorkAreas(r, single96));

            // Mini mode simultaneous corner snap
            r = makeRect(1920 - 520 - 8, 1040 - 112 + 9, 520, 112);
            CHECK(snapWindowRectToWorkAreas(r, single96));
            checkRect(r, 1920 - 520, 1040 - 112, 520, 112);
        }

        // Empty or zero-threshold monitors do not snap
        {
            RECT r = makeRect(5, 5, 520, 320);
            CHECK(!snapWindowRectToWorkAreas(r, {}));
            checkRect(r, 5, 5, 520, 320);
            const std::vector<SnapMonitorRect> zeroSnap = {{RECT{0, 0, 1920, 1040}, 0}};
            CHECK(!snapWindowRectToWorkAreas(r, zeroSnap));
            checkRect(r, 5, 5, 520, 320);
        }

        // 17b. Heterogeneous 3-monitor layout (negative coords + inter-monitor seam + non-overlap isolation)
        const std::vector<SnapMonitorRect> multi3 = {
            {RECT{-2150, -2160, 1690, -96}, 20},  // DISPLAY1 @ 200% (192 DPI)
            {RECT{0, 0, 3440, 1380}, 13},         // DISPLAY2 @ 125% (120 DPI)
            {RECT{1690, -2160, 5530, -96}, 20},   // DISPLAY3 @ 200% (192 DPI)
        };
        {
            // All 4 corners on each monitor
            for (const auto& m : multi3) {
                const LONG w = 700;
                const LONG h = 320;
                const int s = m.snapPx;
                RECT tl = makeRect(m.work.left + s, m.work.top + s, w, h);
                CHECK(snapWindowRectToWorkAreas(tl, multi3));
                checkRect(tl, m.work.left, m.work.top, w, h);

                RECT tr = makeRect(m.work.right - w - s, m.work.top - s, w, h);
                CHECK(snapWindowRectToWorkAreas(tr, multi3));
                checkRect(tr, m.work.right - w, m.work.top, w, h);

                RECT bl = makeRect(m.work.left - s, m.work.bottom - h - s, w, h);
                CHECK(snapWindowRectToWorkAreas(bl, multi3));
                checkRect(bl, m.work.left, m.work.bottom - h, w, h);

                RECT br = makeRect(m.work.right - w + s, m.work.bottom - h + s, w, h);
                CHECK(snapWindowRectToWorkAreas(br, multi3));
                checkRect(br, m.work.right - w, m.work.bottom - h, w, h);
            }

            // Inter-monitor seam at X = 1690 snaps from both DISPLAY1 (right) and DISPLAY3 (left)
            RECT leftOfSeam = makeRect(1690 - 520 - 15, -1000, 520, 320);
            CHECK(snapWindowRectToWorkAreas(leftOfSeam, multi3));
            checkRect(leftOfSeam, 1690 - 520, -1000, 520, 320);

            RECT rightOfSeam = makeRect(1690 + 20, -1000, 520, 320);
            CHECK(snapWindowRectToWorkAreas(rightOfSeam, multi3));
            checkRect(rightOfSeam, 1690, -1000, 520, 320);

            RECT releasedFromSeam = makeRect(1690 + 21, -1000, 520, 320);
            CHECK(!snapWindowRectToWorkAreas(releasedFromSeam, multi3));

            // Zero phantom snap on DISPLAY2 directly beneath X = 1690
            RECT centerDisplay2A = makeRect(1692, 420, 520, 320);
            CHECK(!snapWindowRectToWorkAreas(centerDisplay2A, multi3));
            RECT centerDisplay2B = makeRect(1690 - 520 - 2, 420, 520, 320);
            CHECK(!snapWindowRectToWorkAreas(centerDisplay2B, multi3));

            // Corner overshoot rejection on flush stacked horizontal seams
            const std::vector<SnapMonitorRect> stacked = {
                {RECT{-1000, -1080, 500, 0}, 10},
                {RECT{0, 0, 1920, 1040}, 10},
            };
            RECT overshoot = makeRect(504, -8, 520, 320);
            CHECK(snapWindowRectToWorkAreas(overshoot, stacked));
            // Must snap Y to 0 without grabbing X = 500 from the upper monitor (overlapY == 8 <= 10)
            checkRect(overshoot, 504, 0, 520, 320);
        }

        // 17c. Live Win32 multi-monitor test against connected displays, DWM extended bounds, and WM_MOVING
        {
            SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            struct LiveSnapHost {
                static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
                    if (msg == WM_NCCREATE || msg == WM_DESTROY || msg == WM_CREATE) {
                        return DefWindowProcW(hwnd, msg, wp, lp);
                    }
                    return wndProc(hwnd, msg, wp, lp);
                }
            };
            const wchar_t* clsName = L"CrystuneLayoutTestLiveSnapHost";
            WNDCLASSEXW wc{sizeof(wc)};
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpfnWndProc = LiveSnapHost::proc;
            wc.lpszClassName = clsName;
            CHECK(RegisterClassExW(&wc) != 0);

            App snapApp;
            CHECK(snapApp.edgeSnap);

            const DWORD style = WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX;
            const SIZE sz = windowSizeForLogicalClient(style, 0, 520, 320, 96);
            HWND host = CreateWindowExW(0, clsName, L"CrystuneSnapTest", style, 100, 100, sz.cx,
                                        sz.cy, nullptr, nullptr, wc.hInstance, nullptr);
            CHECK(host != nullptr);
            SetWindowLongPtrW(host, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&snapApp));
            applyWindowTheme(host, paletteFor(ThemeMode::Cream, kDefaultAppIconVariant));
            SetWindowPos(host, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

            // Cloak + show off-input so DWM computes real frame bounds without any visible flash.
            BOOL cloak = TRUE;
            DwmSetWindowAttribute(host, DWMWA_CLOAK, &cloak, sizeof(cloak));
            ShowWindow(host, SW_SHOWNA);

            RECT wr{};
            RECT extBounds{};
            CHECK(GetWindowRect(host, &wr));
            if (SUCCEEDED(DwmGetWindowAttribute(host, DWMWA_EXTENDED_FRAME_BOUNDS, &extBounds,
                                                sizeof(extBounds)))) {
                CHECK(extBounds.left == wr.left && extBounds.top == wr.top &&
                      extBounds.right == wr.right && extBounds.bottom == wr.bottom);
            }

            const auto liveMonitors = collectSnapMonitors(host);
            CHECK(!liveMonitors.empty());

            const LONG testW = 520;
            const LONG testH = 320;
            for (const auto& m : liveMonitors) {
                const LONG mw = m.work.right - m.work.left;
                const LONG mh = m.work.bottom - m.work.top;
                if (mw < testW + m.snapPx * 4 || mh < testH + m.snapPx * 4) continue;
                const LONG midX = m.work.left + (mw - testW) / 2;
                const LONG midY = m.work.top + (mh - testH) / 2;

                auto hasOtherEdgeInSnapX = [&](const RECT& r) -> bool {
                    for (const auto& o : liveMonitors) {
                        if (&o == &m) continue;
                        const LONG ovY = std::min<LONG>(r.bottom, o.work.bottom) -
                                         std::max<LONG>(r.top, o.work.top);
                        if (ovY > o.snapPx &&
                            (std::abs(o.work.left - r.left) <= o.snapPx ||
                             std::abs(o.work.right - r.right) <= o.snapPx)) {
                            return true;
                        }
                    }
                    return false;
                };
                auto hasOtherEdgeInSnapY = [&](const RECT& r) -> bool {
                    for (const auto& o : liveMonitors) {
                        if (&o == &m) continue;
                        const LONG ovX = std::min<LONG>(r.right, o.work.right) -
                                         std::max<LONG>(r.left, o.work.left);
                        if (ovX > o.snapPx &&
                            (std::abs(o.work.top - r.top) <= o.snapPx ||
                             std::abs(o.work.bottom - r.bottom) <= o.snapPx)) {
                            return true;
                        }
                    }
                    return false;
                };

                // Test both main wndProc and settingsWndProc WM_MOVING paths
                LRESULT(CALLBACK * procs[2])(HWND, UINT, WPARAM, LPARAM) = {wndProc, settingsWndProc};
                for (auto proc : procs) {
                    // Snap: Left / Right / Top / Bottom / TL corner / BR corner
                    RECT rL = makeRect(m.work.left + m.snapPx, midY, testW, testH);
                    CHECK(proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&rL)) == TRUE);
                    checkRect(rL, m.work.left, midY, testW, testH);

                    RECT rR = makeRect(m.work.right - testW - m.snapPx, midY, testW, testH);
                    CHECK(proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&rR)) == TRUE);
                    checkRect(rR, m.work.right - testW, midY, testW, testH);

                    RECT rT = makeRect(midX, m.work.top + m.snapPx, testW, testH);
                    CHECK(proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&rT)) == TRUE);
                    checkRect(rT, midX, m.work.top, testW, testH);

                    RECT rB = makeRect(midX, m.work.bottom - testH - m.snapPx, testW, testH);
                    CHECK(proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&rB)) == TRUE);
                    checkRect(rB, midX, m.work.bottom - testH, testW, testH);

                    RECT rTL = makeRect(m.work.left - m.snapPx, m.work.top + m.snapPx, testW, testH);
                    CHECK(proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&rTL)) == TRUE);
                    checkRect(rTL, m.work.left, m.work.top, testW, testH);

                    RECT rBR = makeRect(m.work.right - testW + m.snapPx,
                                        m.work.bottom - testH - m.snapPx, testW, testH);
                    CHECK(proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&rBR)) == TRUE);
                    checkRect(rBR, m.work.right - testW, m.work.bottom - testH, testW, testH);

                    // Release: 1px outside snap distance must NOT snap (when clear of other monitors)
                    RECT fL = makeRect(m.work.left + m.snapPx + 1, midY, testW, testH);
                    if (!hasOtherEdgeInSnapX(fL)) {
                        const RECT orig = fL;
                        proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&fL));
                        CHECK(EqualRect(&fL, &orig));
                    }
                    RECT fR = makeRect(m.work.right - testW - m.snapPx - 1, midY, testW, testH);
                    if (!hasOtherEdgeInSnapX(fR)) {
                        const RECT orig = fR;
                        proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&fR));
                        CHECK(EqualRect(&fR, &orig));
                    }
                    RECT fT = makeRect(midX, m.work.top + m.snapPx + 1, testW, testH);
                    if (!hasOtherEdgeInSnapY(fT)) {
                        const RECT orig = fT;
                        proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&fT));
                        CHECK(EqualRect(&fT, &orig));
                    }
                    RECT fB = makeRect(midX, m.work.bottom - testH - m.snapPx - 1, testW, testH);
                    if (!hasOtherEdgeInSnapY(fB)) {
                        const RECT orig = fB;
                        proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&fB));
                        CHECK(EqualRect(&fB, &orig));
                    }
                }
            }

            // Verify toggling edgeSnap = false immediately disables WM_MOVING snapping on both windows
            const auto& firstM = liveMonitors.front();
            const LONG midY =
                firstM.work.top + ((firstM.work.bottom - firstM.work.top) - testH) / 2;
            snapApp.edgeSnap = false;
            {
                RECT noSnapMain = makeRect(firstM.work.left + 3, midY, testW, testH);
                const RECT origMain = noSnapMain;
                wndProc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&noSnapMain));
                CHECK(EqualRect(&noSnapMain, &origMain));

                RECT noSnapSettings = makeRect(firstM.work.left + 3, midY, testW, testH);
                const RECT origSettings = noSnapSettings;
                settingsWndProc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&noSnapSettings));
                CHECK(EqualRect(&noSnapSettings, &origSettings));
            }
            snapApp.edgeSnap = true;
            {
                RECT reSnap = makeRect(firstM.work.left + 3, midY, testW, testH);
                CHECK(wndProc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&reSnap)) == TRUE);
                checkRect(reSnap, firstM.work.left, midY, testW, testH);
            }

            // 17d. High-frequency incremental drag-and-detach (prevents sticky edge lock)
            {
                // Case 1: Mouse cursor-anchored incremental +1px ticks starting snapped on DISPLAY1 & DISPLAY2
                const struct {
                    SnapMonitorRect mon;
                    LONG startX;
                    LONG startY;
                } dragCases[] = {
                    {{RECT{-2150, -2160, 1690, -96}, 20}, -2150, -1000},
                    {{RECT{0, 0, 3440, 1380}, 13}, 0, 400},
                };
                for (const auto& dc : dragCases) {
                    const std::vector<SnapMonitorRect> mons = {dc.mon};
                    WindowDragSnapState dragState{};
                    dragState.active = true;
                    dragState.usingCursorAnchor = true;
                    const LONG w = 520;
                    const LONG h = 320;
                    POINT cursor{dc.startX + 120, dc.startY + 20};
                    dragState.grabOffset = {cursor.x - dc.startX, cursor.y - dc.startY};
                    dragState.rawRect = makeRect(dc.startX, dc.startY, w, h);
                    dragState.lastReturned = dragState.rawRect;
                    dragState.hasLastReturned = true;

                    // Simulated Win32 incremental proposal: currentWindowPos + (+1px step)
                    RECT currentPos = dragState.rawRect;
                    for (int step = 1; step <= dc.mon.snapPx + 10; ++step) {
                        cursor.x += 1;
                        RECT proposed = currentPos;
                        OffsetRect(&proposed, 1, 0);
                        CHECK(applyWindowMovingSnap(proposed, dragState, mons, &cursor));
                        if (step <= dc.mon.snapPx) {
                            checkRect(proposed, dc.startX, dc.startY, w, h);
                        } else {
                            checkRect(proposed, dc.startX + step, dc.startY, w, h);
                        }
                        currentPos = proposed;
                    }

                    // Dragging back left by -2px per tick re-snaps at dist <= snapPx, then detaches past -snapPx? No, leftward hits left edge & keeps going past left edge too
                    for (int step = 0; step < 30; ++step) {
                        cursor.x -= 2;
                        RECT proposed = currentPos;
                        OffsetRect(&proposed, -2, 0);
                        CHECK(applyWindowMovingSnap(proposed, dragState, mons, &cursor));
                        const LONG rawX = cursor.x - dragState.grabOffset.x;
                        const LONG expectedX =
                            (std::abs(rawX - dc.startX) <= dc.mon.snapPx) ? dc.startX : rawX;
                        checkRect(proposed, expectedX, dc.startY, w, h);
                        currentPos = proposed;
                    }
                    endWindowDragSnap(dragState);
                    CHECK(!dragState.active);
                }

                // Vertical glide while X stays snapped, and corner detach (X detaches while Y stays snapped)
                {
                    const std::vector<SnapMonitorRect> mons = {
                        {RECT{0, 0, 3440, 1380}, 13},
                    };
                    WindowDragSnapState dragState{};
                    dragState.active = true;
                    dragState.usingCursorAnchor = true;
                    POINT cursor{100, 18};
                    dragState.grabOffset = {100, 18};
                    dragState.rawRect = makeRect(0, 0, 520, 320);
                    dragState.lastReturned = dragState.rawRect;
                    dragState.hasLastReturned = true;

                    // Vertical glide along snapped Left edge
                    RECT p1 = makeRect(0, 200, 520, 320);
                    cursor = {105, 218};  // rawX=5 <= 13 (snapped X=0), rawY=200 (free Y=200)
                    CHECK(applyWindowMovingSnap(p1, dragState, mons, &cursor));
                    checkRect(p1, 0, 200, 520, 320);

                    // Top-Left corner: move +25px right and +5px down -> X detaches to 25, Y stays snapped to 0
                    cursor = {125, 23};
                    RECT p2 = makeRect(25, 5, 520, 320);
                    CHECK(applyWindowMovingSnap(p2, dragState, mons, &cursor));
                    checkRect(p2, 25, 0, 520, 320);
                }

                // Case 2: Keyboard / fallback non-cursor incremental +10px steps detach cleanly past snapPx
                {
                    const std::vector<SnapMonitorRect> mons = {
                        {RECT{0, 0, 3440, 1380}, 13},
                    };
                    WindowDragSnapState kbState{};
                    kbState.active = true;
                    kbState.usingCursorAnchor = false;
                    kbState.rawRect = makeRect(0, 200, 520, 320);
                    kbState.lastReturned = kbState.rawRect;
                    kbState.hasLastReturned = true;

                    RECT t1 = kbState.lastReturned;
                    OffsetRect(&t1, 10, 0);
                    CHECK(applyWindowMovingSnap(t1, kbState, mons, nullptr));
                    checkRect(t1, 0, 200, 520, 320);  // rawLeft = 10 <= 13, still snapped

                    RECT t2 = t1;  // incremental from last snapped rect!
                    OffsetRect(&t2, 10, 0);
                    CHECK(applyWindowMovingSnap(t2, kbState, mons, nullptr));
                    checkRect(t2, 20, 200, 520, 320);  // rawLeft = 20 > 13, cleanly detached!
                }

                // Case 3: Live WM_ENTERSIZEMOVE -> incremental WM_MOVING -> WM_EXITSIZEMOVE on both WndProcs
                for (auto proc :
                     {wndProc, settingsWndProc}) {
                    WindowDragSnapState& st =
                        (proc == wndProc) ? snapApp.mainDragSnap : snapApp.settingsDragSnap;
                    SetWindowPos(host, nullptr, firstM.work.left, midY, testW, testH,
                                 SWP_NOZORDER | SWP_NOACTIVATE);
                    proc(host, WM_ENTERSIZEMOVE, 0, 0);
                    CHECK(st.active);
                    // Force keyboard incremental mode so synthetic test is independent of live cursor moves
                    st.usingCursorAnchor = false;

                    RECT cur = makeRect(firstM.work.left, midY, testW, testH);
                    for (int px = 1; px <= firstM.snapPx + 4; ++px) {
                        RECT prop = cur;
                        OffsetRect(&prop, 1, 0);
                        CHECK(proc(host, WM_MOVING, 0, reinterpret_cast<LPARAM>(&prop)) == TRUE);
                        const LONG expectedX =
                            (px <= firstM.snapPx) ? firstM.work.left : (firstM.work.left + px);
                        checkRect(prop, expectedX, midY, testW, testH);
                        cur = prop;
                    }
                    proc(host, WM_EXITSIZEMOVE, 0, 0);
                    CHECK(!st.active);
                }
            }

            DestroyWindow(host);
            UnregisterClassW(clsName, wc.hInstance);
        }
    }

    // 18. Cover decode dimension guard (>8192px) and independent About render target lifecycle
    {
        const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        CHECK(SUCCEEDED(comHr) || comHr == RPC_E_CHANGED_MODE);

        auto pngChunk = [](const char type[4], const std::vector<std::uint8_t>& data) {
            std::vector<std::uint8_t> out;
            const std::uint32_t len = static_cast<std::uint32_t>(data.size());
            out.push_back(static_cast<std::uint8_t>((len >> 24) & 0xFF));
            out.push_back(static_cast<std::uint8_t>((len >> 16) & 0xFF));
            out.push_back(static_cast<std::uint8_t>((len >> 8) & 0xFF));
            out.push_back(static_cast<std::uint8_t>(len & 0xFF));
            out.insert(out.end(), type, type + 4);
            out.insert(out.end(), data.begin(), data.end());
            std::uint32_t crc = 0xFFFFFFFFu;
            for (size_t idx = 4; idx < out.size(); ++idx) {
                crc ^= out[idx];
                for (int bit = 0; bit < 8; ++bit) {
                    crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
                }
            }
            crc ^= 0xFFFFFFFFu;
            out.push_back(static_cast<std::uint8_t>((crc >> 24) & 0xFF));
            out.push_back(static_cast<std::uint8_t>((crc >> 16) & 0xFF));
            out.push_back(static_cast<std::uint8_t>((crc >> 8) & 0xFF));
            out.push_back(static_cast<std::uint8_t>(crc & 0xFF));
            return out;
        };

        auto makeIhdr = [](std::uint32_t w, std::uint32_t h) {
            return std::vector<std::uint8_t>{
                static_cast<std::uint8_t>((w >> 24) & 0xFF),
                static_cast<std::uint8_t>((w >> 16) & 0xFF),
                static_cast<std::uint8_t>((w >> 8) & 0xFF),
                static_cast<std::uint8_t>(w & 0xFF),
                static_cast<std::uint8_t>((h >> 24) & 0xFF),
                static_cast<std::uint8_t>((h >> 16) & 0xFF),
                static_cast<std::uint8_t>((h >> 8) & 0xFF),
                static_cast<std::uint8_t>(h & 0xFF),
                8, 2, 0, 0, 0,
            };
        };

        std::vector<std::uint8_t> hugePng{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        const auto hugeIhdr = pngChunk("IHDR", makeIhdr(10000, 10000));
        const auto endChunk = pngChunk("IEND", {});
        hugePng.insert(hugePng.end(), hugeIhdr.begin(), hugeIhdr.end());
        hugePng.insert(hugePng.end(), endChunk.begin(), endChunk.end());

        const auto rejected =
            crystune::paint::decodeCoverBuffersFromMemory(hugePng.data(), hugePng.size(), 512);
        CHECK(!rejected.valid());

        crystune::paint::Device dev;
        CHECK(dev.initialize());
        HWND w1 = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 320, 240, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
        HWND w2 = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 240, 180, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
        CHECK(w1 != nullptr && w2 != nullptr);
        // An initialized HWND or a zero-sized paint cannot acknowledge a
        // restart. The first complete Direct2D frame can.
        {
            App window;
            CHECK(window.device.initialize());
            window.hwnd = w1;
            paint(window, RECT{});
            CHECK(!window.firstFramePresented);
            paint(window, RECT{0, 0, 320, 240});
            CHECK(window.firstFramePresented && window.device.sceneValid);
            window.hwnd = nullptr;
        }
        CHECK(dev.ensureSettings(w1, 320, 240));
        CHECK(dev.ensureAbout(w2, 240, 180));
        CHECK(dev.settingsRt.Get() != nullptr && dev.aboutRt.Get() != nullptr);
        CHECK(dev.settingsRt.Get() != dev.aboutRt.Get());
        dev.releaseAboutTarget();
        CHECK(dev.aboutRt.Get() == nullptr);
        CHECK(dev.settingsRt.Get() != nullptr);
        dev.releaseSettingsTarget();
        CHECK(dev.settingsRt.Get() == nullptr);
        dev.releaseAll();
        DestroyWindow(w2);
        DestroyWindow(w1);
        if (SUCCEEDED(comHr)) CoUninitialize();
    }

    return EXIT_SUCCESS;
}
