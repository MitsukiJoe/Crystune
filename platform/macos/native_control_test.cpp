#include "NativeAudioPlayer.h"
#include "player_core.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <thread>

namespace {
std::mutex openMutex;
std::condition_variable openChanged;
bool entered = false;
bool released = false;
std::atomic<unsigned> opened{0};
std::atomic<unsigned> closed{0};
std::atomic<uint64_t> lastSeek{0};

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}
}

extern "C" {
int32_t player_core_open(const char*, player_handle** out) {
    ++opened;
    std::unique_lock lock(openMutex);
    entered = true;
    openChanged.notify_all();
    openChanged.wait(lock, [] { return released; });
    *out = reinterpret_cast<player_handle*>(1);
    return 0;
}

int32_t player_core_info(const player_handle*, player_info* out) {
    *out = {44100, 2, 1000};
    return 0;
}

int32_t player_core_metadata(const player_handle*, player_metadata*) { return -1; }
int64_t player_core_artwork_copy(const player_handle*, uint8_t*, uint64_t) { return 0; }
int32_t player_core_read_f32(player_handle*, float*, uint32_t) { return 0; }
int32_t player_core_seek_ms(player_handle*, uint64_t target) {
    lastSeek = target;
    return -1; // Force a prebuffer failure before any real output device is used.
}
void player_core_close(player_handle*) { ++closed; }
}

int main() {
    native_audio_player* player = native_audio_player_create();
    require(player != nullptr, "player allocation failed");
    const uint64_t first = native_audio_player_cancel_pending(player);
    int32_t result = 0;
    std::thread opener([&] {
        result = native_audio_player_start_for_request(player, "controlled-open.wav", first);
    });
    {
        std::unique_lock lock(openMutex);
        require(openChanged.wait_for(lock, std::chrono::seconds(2), [] { return entered; }),
                "open did not reach the controlled wait");
    }
    native_audio_player_request_paused(player, first, 1);
    require(native_audio_player_pause_requested(player) == 1,
            "pause intent was not visible during open");
    const auto began = std::chrono::steady_clock::now();
    const uint64_t second = native_audio_player_cancel_pending(player);
    require(std::chrono::steady_clock::now() - began < std::chrono::milliseconds(100),
            "cancellation waited for the blocked open");
    require(second != first, "cancellation did not advance the request");
    native_audio_player_request_paused(player, first, 1);
    require(native_audio_player_pause_requested(player) == 0,
            "an obsolete request changed the next track's pause intent");
    {
        std::scoped_lock lock(openMutex);
        released = true;
    }
    openChanged.notify_all();
    opener.join();
    require(result == -7, "superseded open was not cancelled");
    require(closed == 1, "cancelled open did not release its decoder exactly once");
    require(native_audio_player_state(player) == NATIVE_AUDIO_STOPPED,
            "cancelled open published an active playback state");
    require(native_audio_player_start_for_request(player, "obsolete.wav", first) == -7,
            "stale queued start was accepted");
    require(opened == 1, "stale queued start opened another file");
    native_audio_player_request_paused(player, second, 1);
    require(native_audio_player_pause_requested(player) == 1,
            "current request could not update pause intent");
    require(native_audio_player_start_at_for_request(player, "reopen.wav", 350, second) == -6,
            "reopen did not propagate the initial seek failure");
    require(lastSeek == 350 && opened == 2 && closed == 2,
            "reopen did not seek before audio output and clean up once");
    require(native_audio_player_start_at_for_request(player, "obsolete.wav", 200, first) == -7,
            "stale reopen was accepted");
    require(opened == 2 && lastSeek == 350, "stale request touched the decoder");
    native_audio_player_destroy(player);
    require(closed == 2, "destruction closed the decoder twice");
    std::cout << "native control cancellation passed\n";
}
