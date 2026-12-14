#include "WasapiPlayer.h"
#include "SeekRequests.h"
#include "player_core.h"
#include "TestChecks.h"

#include <array>
#include <chrono>
#include <memory>

struct player_handle {
    size_t index;
};

namespace {
struct Gate {
    HANDLE entered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE resume = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE closed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~Gate() {
        CloseHandle(entered);
        CloseHandle(resume);
        CloseHandle(closed);
    }
};
std::array<Gate, 3> gates;

void await(HANDLE event) {
    CHECK(WaitForSingleObject(event, 5000) == WAIT_OBJECT_0);
}
}

extern "C" {
int32_t player_core_open(const char* path, player_handle** out) {
    const size_t index = static_cast<size_t>(path[0] - '0');
    CHECK(index < gates.size());
    SetEvent(gates[index].entered);
    await(gates[index].resume);
    *out = new player_handle{index};
    return 0;
}
int32_t player_core_info(const player_handle*, player_info* info) {
    *info = {44100, 2, 1000};
    return 0;
}
int32_t player_core_metadata(const player_handle*, player_metadata*) { return -1; }
int64_t player_core_artwork_copy(const player_handle*, uint8_t*, uint64_t) { return 0; }
int32_t player_core_chapter_count(const player_handle*) { return 0; }
int32_t player_core_chapters_copy(const player_handle*, player_chapter*, uint32_t) { return 0; }
int32_t player_core_read_f32(player_handle*, float*, uint32_t) {
    CHECK(false);
    return -1;
}
int32_t player_core_position_ms(const player_handle*, uint64_t*) { return 0; }
int32_t player_core_seek_ms(player_handle*, uint64_t) { return 0; }
void player_core_close(player_handle* handle) {
    const size_t index = handle->index;
    delete handle;
    SetEvent(gates[index].closed);
}
}

int main() {
    using namespace std::chrono;
    // Supersede a seek both before and during decoding. A stale completion
    // must not clear the new request, and an extra wakeup must be a no-op.
    SeekRequests requests;
    CHECK(!requests.take() && !requests.pending());
    requests.submit(100);
    requests.submit(200);
    CHECK(!requests.closeIfIdle());
    const auto first = requests.take();
    CHECK(first && first->positionMs == 200 && requests.pending());
    CHECK(!requests.closeIfIdle());
    requests.submit(300);
    requests.complete(*first);
    CHECK(requests.pending());
    const auto last = requests.take();
    CHECK(last && last->positionMs == 300 && last->sequence > first->sequence);
    requests.complete(*last);
    CHECK(!requests.pending() && !requests.take());
    requests.submit(UINT64_MAX);
    const auto maximum = requests.take();
    CHECK(maximum && maximum->positionMs == UINT64_MAX);
    requests.complete(*maximum);
    CHECK(!requests.pending());
    CHECK(requests.closeIfIdle());
    CHECK(!requests.submit(500) && !requests.pending() && !requests.take());
    SeekRequests failed;
    CHECK(failed.submit(100));
    const auto inFlight = failed.take();
    CHECK(inFlight && failed.submit(200));
    failed.close();
    failed.complete(*inFlight);
    CHECK(!failed.submit(300) && !failed.pending() && !failed.take());

    WasapiPlayer player;
    player.setVolume(0.25f);
    CHECK(player.start("0"));
    await(gates[0].entered);
    const uint64_t revision = player.metadataRevision();
    const auto start = steady_clock::now();
    CHECK(player.start("1"));
    CHECK(steady_clock::now() - start < milliseconds(200));
    await(gates[1].entered);
    CHECK(player.metadataRevision() > revision);
    CHECK(player.volume() == 0.25f);
    player.setPaused(true);
    CHECK(player.wantPaused());
    CHECK(player.state() == WasapiPlayer::State::Paused);
    player.setPaused(false);
    CHECK(!player.wantPaused());
    CHECK(player.state() == WasapiPlayer::State::Starting);
    SetEvent(gates[0].resume);
    await(gates[0].closed);
    CHECK(player.state() == WasapiPlayer::State::Starting);
    CHECK(player.sampleRate() == 0);
    player.stop();
    CHECK(player.state() == WasapiPlayer::State::Stopped);
    SetEvent(gates[1].resume);
    await(gates[1].closed);
    CHECK(player.state() == WasapiPlayer::State::Stopped);

    auto temporary = std::make_unique<WasapiPlayer>();
    CHECK(temporary->start("2"));
    await(gates[2].entered);
    const auto destruction = steady_clock::now();
    temporary.reset();
    CHECK(steady_clock::now() - destruction < milliseconds(200));
    SetEvent(gates[2].resume);
    await(gates[2].closed);
    std::cout << "slow open cancellation, replacement, and destruction passed\n";
}
