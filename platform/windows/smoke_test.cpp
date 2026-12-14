#include "WasapiPlayer.h"
#include "AudioTestSupport.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

namespace {

std::string utf8(const std::filesystem::path& path) {
    const std::wstring wide = path.wstring();
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.c_str(), -1,
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.c_str(), -1,
                        result.data(), size, nullptr, nullptr);
    result.pop_back();
    return result;
}
}

int main() {
    if (audio_test::noOutputDevice()) return 77;
    std::filesystem::path wav;
    try { wav = audio_test::makeSilentWav(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 2; }

    WasapiPlayer player;
    if (!player.start(utf8(wav))) {
        std::filesystem::remove(wav);
        return 3;
    }

    bool played = false;
    bool paused = false;
    bool resumed = false;
    bool seekIssued = false;
    bool ended = false;
    for (int i = 0; i < 500; ++i) {
        const auto state = player.state();
        played = played || state == WasapiPlayer::State::Playing;
        if (played && !paused) {
            if (player.durationMs() != 1000) {
                std::cerr << "unexpected duration\n";
                break;
            }
            player.setVolume(0.25f);
            player.setPaused(true);
            paused = true;
        } else if (paused && !resumed && state == WasapiPlayer::State::Paused) {
            if (!seekIssued) {
                for (int step = 0; step < 500; ++step) player.seek((step * 17) % 950);
                player.seek(600);
                seekIssued = true;
            } else if (!player.seekPending()) {
                const auto ms = player.positionMs();
                if (ms < 575 || ms > 625) {
                    std::cerr << "last seek did not land at 600ms: " << ms << '\n';
                    break;
                }
                player.setPaused(false);
                resumed = true;
            }
        }
        if (state == WasapiPlayer::State::Ended) {
            ended = true;
            // The worker has drained its last buffer. A late UI command must
            // not remain pending on a session that can no longer process it.
            if (player.seek(250) || player.seekPending()) {
                std::cerr << "ended player accepted a seek without a worker\n";
                ended = false;
            }
            break;
        }
        if (state == WasapiPlayer::State::Error) {
            std::cerr << "WASAPI error: 0x" << std::hex
                      << static_cast<uint32_t>(player.lastError()) << '\n';
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    player.stop();
    std::filesystem::remove(wav);
    if (!played) { std::cerr << "playback never entered Playing state\n"; return 4; }
    if (!ended) { std::cerr << "playback did not drain to EOF\n"; return 5; }
    if (!paused || !resumed) { std::cerr << "playback controls were not exercised\n"; return 6; }
    std::cout << "WASAPI playback, pause, seek, volume, and EOF passed\n";
    return 0;
}
