#include "NativeAudioPlayer.h"
#include "player_core.h"

#include <AudioToolbox/AudioToolbox.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <iterator>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

namespace {
std::string fixedString(const char* value, size_t capacity) {
    const char* end = std::find(value, value + capacity, '\0');
    return std::string(value, end);
}

class PcmRing final {
public:
    PcmRing(size_t capacityFrames, size_t channels)
        : samples_(capacityFrames * channels), capacity_(capacityFrames), channels_(channels) {}

    size_t readable() const noexcept {
        return static_cast<size_t>(write_.load(std::memory_order_acquire) -
                                   read_.load(std::memory_order_acquire));
    }
    size_t writable() const noexcept { return capacity_ - readable(); }

    size_t write(const float* source, size_t frames) noexcept {
        const uint64_t write = write_.load(std::memory_order_relaxed);
        const uint64_t read = read_.load(std::memory_order_acquire);
        frames = std::min(frames, capacity_ - static_cast<size_t>(write - read));
        const size_t start = static_cast<size_t>(write % capacity_);
        const size_t first = std::min(frames, capacity_ - start);
        std::memcpy(samples_.data() + start * channels_, source,
                    first * channels_ * sizeof(float));
        std::memcpy(samples_.data(), source + first * channels_,
                    (frames - first) * channels_ * sizeof(float));
        write_.store(write + frames, std::memory_order_release);
        return frames;
    }

    size_t read(float* destination, size_t frames) noexcept {
        const uint64_t read = read_.load(std::memory_order_relaxed);
        const uint64_t write = write_.load(std::memory_order_acquire);
        frames = std::min(frames, static_cast<size_t>(write - read));
        const size_t start = static_cast<size_t>(read % capacity_);
        const size_t first = std::min(frames, capacity_ - start);
        std::memcpy(destination, samples_.data() + start * channels_,
                    first * channels_ * sizeof(float));
        std::memcpy(destination + first * channels_, samples_.data(),
                    (frames - first) * channels_ * sizeof(float));
        read_.store(read + frames, std::memory_order_release);
        return frames;
    }

    void reset() noexcept {
        read_.store(0, std::memory_order_relaxed);
        write_.store(0, std::memory_order_release);
    }

private:
    std::vector<float> samples_;
    size_t capacity_;
    size_t channels_;
    alignas(64) std::atomic<uint64_t> write_{0};
    alignas(64) std::atomic<uint64_t> read_{0};
};
}

struct native_audio_player {
    AudioUnit unit = nullptr;
    player_handle* core = nullptr;
    player_info info{};
    uint16_t outputChannels = 0;
    std::unique_ptr<PcmRing> ring;
    std::thread decoder;
    std::atomic<bool> stopRequested{false};
    std::atomic<bool> eof{false};
    std::atomic<bool> paused{false};
    std::atomic<bool> pauseRequested{false};
    std::atomic<uint64_t> request{0};
    std::atomic<uint64_t> activeRequest{0};
    std::atomic<int32_t> state{NATIVE_AUDIO_STOPPED};
    std::atomic<int32_t> lastError{0};
    std::atomic<uint64_t> positionFrames{0};
    std::atomic<float> volume{1.0f};
    std::string title;
    std::string artist;
    std::string album;
    std::string genre;
    std::string artworkMediaType;
    uint32_t trackNumber = 0;
    uint32_t trackTotal = 0;
    uint16_t year = 0;
    std::vector<uint8_t> artwork;

    static OSStatus renderCallback(void* refCon, AudioUnitRenderActionFlags* flags,
                                   const AudioTimeStamp*, UInt32, UInt32 frames,
                                   AudioBufferList* data) noexcept {
        return static_cast<native_audio_player*>(refCon)->render(flags, frames, data);
    }

    OSStatus render(AudioUnitRenderActionFlags* flags, UInt32 frames,
                    AudioBufferList* data) noexcept {
        if (!ring || !data || data->mNumberBuffers != 1 || !data->mBuffers[0].mData) {
            return kAudio_ParamError;
        }
        const size_t requiredBytes = static_cast<size_t>(frames) * outputChannels * sizeof(float);
        if (data->mBuffers[0].mDataByteSize < requiredBytes) return kAudio_ParamError;
        float* output = static_cast<float*>(data->mBuffers[0].mData);
        if (request.load(std::memory_order_acquire) !=
                activeRequest.load(std::memory_order_acquire) ||
            pauseRequested.load(std::memory_order_acquire)) {
            std::memset(output, 0, requiredBytes);
            data->mBuffers[0].mDataByteSize = static_cast<UInt32>(requiredBytes);
            *flags |= kAudioUnitRenderAction_OutputIsSilence;
            return noErr;
        }
        const size_t copied = ring->read(output, frames);
        if (copied < frames) {
            std::memset(output + copied * outputChannels, 0,
                        (frames - copied) * outputChannels * sizeof(float));
        }
        const float gain = volume.load(std::memory_order_relaxed);
        if (gain != 1.0f) {
            for (size_t i = 0; i < copied * outputChannels; ++i) output[i] *= gain;
        }
        positionFrames.fetch_add(copied, std::memory_order_relaxed);
        data->mBuffers[0].mDataByteSize = static_cast<UInt32>(requiredBytes);
        if (copied == 0) *flags |= kAudioUnitRenderAction_OutputIsSilence;
        if (eof.load(std::memory_order_acquire) && ring->readable() == 0) {
            state.store(NATIVE_AUDIO_ENDED, std::memory_order_release);
        }
        return noErr;
    }

    void decode() noexcept {
        try {
            constexpr uint32_t chunkFrames = 2048;
            std::vector<float> staging(static_cast<size_t>(chunkFrames) * info.channels);
            std::vector<float> mixed;
            if (info.channels > 2) mixed.resize(static_cast<size_t>(chunkFrames) * 2);
            while (!stopRequested.load(std::memory_order_acquire) &&
                   request.load(std::memory_order_acquire) ==
                       activeRequest.load(std::memory_order_acquire)) {
                const size_t space = ring->writable();
                if (space == 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    continue;
                }
                const uint32_t requested = static_cast<uint32_t>(std::min<size_t>(space, chunkFrames));
                const int32_t frames = player_core_read_f32(core, staging.data(), requested);
                if (frames < 0) {
                    lastError.store(frames, std::memory_order_release);
                    state.store(NATIVE_AUDIO_ERROR, std::memory_order_release);
                    break;
                }
                if (frames == 0) {
                    eof.store(true, std::memory_order_release);
                    break;
                }
                const float* source = staging.data();
                if (info.channels > 2) {
                    for (int32_t frame = 0; frame < frames; ++frame) {
                        const float* input = staging.data() + static_cast<size_t>(frame) * info.channels;
                        float left = input[0];
                        float right = input[1];
                        if (info.channels > 2) { left += input[2] * 0.7071f; right += input[2] * 0.7071f; }
                        if (info.channels > 3) { left += input[3] * 0.35f; right += input[3] * 0.35f; }
                        if (info.channels > 4) left += input[4] * 0.7071f;
                        if (info.channels > 5) right += input[5] * 0.7071f;
                        if (info.channels > 6) left += input[6] * 0.5f;
                        if (info.channels > 7) right += input[7] * 0.5f;
                        mixed[static_cast<size_t>(frame) * 2] = std::clamp(left * 0.5f, -1.0f, 1.0f);
                        mixed[static_cast<size_t>(frame) * 2 + 1] = std::clamp(right * 0.5f, -1.0f, 1.0f);
                    }
                    source = mixed.data();
                }
                ring->write(source, static_cast<size_t>(frames));
            }
        } catch (...) {
            lastError.store(-5, std::memory_order_release);
            state.store(NATIVE_AUDIO_ERROR, std::memory_order_release);
        }
    }

    void stop() noexcept {
        stopRequested.store(true, std::memory_order_release);
        if (unit) AudioOutputUnitStop(unit); // Stop callback access before freeing the ring.
        if (decoder.joinable()) decoder.join();
        if (unit) {
            AudioUnitUninitialize(unit);
            AudioComponentInstanceDispose(unit);
            unit = nullptr;
        }
        ring.reset();
        if (core) { player_core_close(core); core = nullptr; }
        paused.store(false, std::memory_order_release);
        if (state.load(std::memory_order_acquire) != NATIVE_AUDIO_ERROR &&
            state.load(std::memory_order_acquire) != NATIVE_AUDIO_ENDED) {
            state.store(NATIVE_AUDIO_STOPPED, std::memory_order_release);
        }
    }
};

native_audio_player* native_audio_player_create(void) {
    return new (std::nothrow) native_audio_player();
}

uint64_t native_audio_player_cancel_pending(native_audio_player* player) {
    if (!player) return 0;
    const uint64_t request = player->request.fetch_add(1, std::memory_order_acq_rel) + 1;
    player->stopRequested.store(true, std::memory_order_release);
    player->pauseRequested.store(false, std::memory_order_release);
    return request;
}

uint64_t native_audio_player_current_request(const native_audio_player* player) {
    return player ? player->request.load(std::memory_order_acquire) : 0;
}

int32_t native_audio_player_start(native_audio_player* player, const char* path) {
    return native_audio_player_start_for_request(
        player, path, native_audio_player_cancel_pending(player));
}

int32_t native_audio_player_start_for_request(native_audio_player* player, const char* path,
                                              uint64_t request) {
    return native_audio_player_start_at_for_request(player, path, 0, request);
}

int32_t native_audio_player_start_at_for_request(native_audio_player* player, const char* path,
                                                 uint64_t positionMs, uint64_t request) {
    if (!player || !path) return -1;
    const auto cancelled = [&]() {
        return player->request.load(std::memory_order_acquire) != request;
    };
    if (cancelled()) return -7;
    player->stop();
    if (cancelled()) return -7;
    player->activeRequest.store(request, std::memory_order_release);
    player->state.store(NATIVE_AUDIO_STARTING, std::memory_order_release);
    player->lastError.store(0, std::memory_order_release);
    player->stopRequested.store(false, std::memory_order_release);
    player->eof.store(false, std::memory_order_release);
    player->paused.store(false, std::memory_order_release);
    player->positionFrames.store(0, std::memory_order_release);
    player->info = {};
    player->title.clear();
    player->artist.clear();
    player->album.clear();
    player->genre.clear();
    player->artworkMediaType.clear();
    player->trackNumber = 0;
    player->trackTotal = 0;
    player->year = 0;
    player->artwork.clear();

    if (player_core_open(path, &player->core) < 0 ||
        player_core_info(player->core, &player->info) < 0 ||
        player->info.sample_rate == 0 || player->info.channels == 0 ||
        player->info.channels > 8 || player->info.sample_rate > 384000) {
        player->lastError.store(-2); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return -2;
    }
    if (cancelled()) { player->stop(); return -7; }

    if (positionMs != 0) {
        const uint64_t target = player->info.duration_ms > 0
            ? std::min(positionMs, player->info.duration_ms) : positionMs;
        if (player_core_seek_ms(player->core, target) < 0) {
            player->lastError.store(-6, std::memory_order_release);
            player->state.store(NATIVE_AUDIO_ERROR, std::memory_order_release);
            player->stop();
            return -6;
        }
        if (cancelled()) { player->stop(); return -7; }
        player->positionFrames.store(
            static_cast<uint64_t>((static_cast<__uint128_t>(target) * player->info.sample_rate) /
                                  1000),
            std::memory_order_release);
    }

    player_metadata metadata{};
    if (player_core_metadata(player->core, &metadata) == 0) {
        player->title = fixedString(metadata.title, std::size(metadata.title));
        player->artist = fixedString(metadata.artist, std::size(metadata.artist));
        player->album = fixedString(metadata.album, std::size(metadata.album));
        player->genre = fixedString(metadata.genre, std::size(metadata.genre));
        player->artworkMediaType = fixedString(metadata.artwork_media_type,
                                               std::size(metadata.artwork_media_type));
        player->trackNumber = metadata.track_number;
        player->trackTotal = metadata.track_total;
        player->year = metadata.year;
        if (metadata.artwork_size > 0 && metadata.artwork_size <= 8 * 1024 * 1024) {
            player->artwork.resize(static_cast<size_t>(metadata.artwork_size));
            if (player_core_artwork_copy(player->core, player->artwork.data(),
                                        metadata.artwork_size) < 0) {
                player->artwork.clear();
            }
        }
    }

    try {
        if (cancelled()) { player->stop(); return -7; }
        player->outputChannels = std::min<uint16_t>(player->info.channels, 2);
        player->ring = std::make_unique<PcmRing>(
            std::max<size_t>(1, static_cast<size_t>(player->info.sample_rate) / 2),
            player->outputChannels);
    } catch (...) {
        player->lastError.store(-5); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return -5;
    }
    AudioComponentDescription description{};
    description.componentType = kAudioUnitType_Output;
    description.componentSubType = kAudioUnitSubType_DefaultOutput;
    description.componentManufacturer = kAudioUnitManufacturer_Apple;
    AudioComponent component = AudioComponentFindNext(nullptr, &description);
    if (!component) { player->lastError.store(kAudio_ParamError); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return -3; }
    OSStatus status = AudioComponentInstanceNew(component, &player->unit);
    if (status != noErr) { player->lastError.store(status); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return status; }

    AudioStreamBasicDescription format{};
    format.mSampleRate = player->info.sample_rate;
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    format.mBytesPerPacket = player->outputChannels * sizeof(float);
    format.mFramesPerPacket = 1;
    format.mBytesPerFrame = player->outputChannels * sizeof(float);
    format.mChannelsPerFrame = player->outputChannels;
    format.mBitsPerChannel = 32;
    status = AudioUnitSetProperty(player->unit, kAudioUnitProperty_StreamFormat,
                                  kAudioUnitScope_Input, 0, &format, sizeof(format));
    if (status != noErr) { player->lastError.store(status); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return status; }

    AURenderCallbackStruct callback{};
    callback.inputProc = native_audio_player::renderCallback;
    callback.inputProcRefCon = player;
    status = AudioUnitSetProperty(player->unit, kAudioUnitProperty_SetRenderCallback,
                                  kAudioUnitScope_Input, 0, &callback, sizeof(callback));
    if (status != noErr) { player->lastError.store(status); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return status; }
    status = AudioUnitInitialize(player->unit);
    if (status != noErr) { player->lastError.store(status); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return status; }

    if (cancelled()) { player->stop(); return -7; }
    try { player->decoder = std::thread(&native_audio_player::decode, player); }
    catch (...) {
        player->lastError.store(-5); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return -5;
    }
    const size_t prebuffer = std::max<size_t>(1, player->info.sample_rate / 20); // 50 ms.
    for (int i = 0; i < 50 && player->ring->readable() < prebuffer &&
                        !player->eof.load() && player->state.load() != NATIVE_AUDIO_ERROR &&
                        !cancelled(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (cancelled()) { player->stop(); return -7; }
    if (player->state.load(std::memory_order_acquire) == NATIVE_AUDIO_ERROR) {
        const int32_t error = player->lastError.load(std::memory_order_acquire);
        player->stop();
        return error == 0 ? -4 : error;
    }
    const bool startPaused = player->pauseRequested.load(std::memory_order_acquire);
    if (!startPaused) {
        status = AudioOutputUnitStart(player->unit);
        if (status != noErr) { player->lastError.store(status); player->state.store(NATIVE_AUDIO_ERROR); player->stop(); return status; }
    }
    player->paused.store(startPaused, std::memory_order_release);
    player->state.store(startPaused ? NATIVE_AUDIO_PAUSED : NATIVE_AUDIO_PLAYING,
                        std::memory_order_release);
    return 0;
}

void native_audio_player_stop(native_audio_player* player) {
    if (player) player->stop();
}

void native_audio_player_request_paused(native_audio_player* player, uint64_t request,
                                        int32_t value) {
    if (player && player->request.load(std::memory_order_acquire) == request) {
        player->pauseRequested.store(value != 0, std::memory_order_release);
    }
}

int32_t native_audio_player_pause_requested(const native_audio_player* player) {
    return player && player->pauseRequested.load(std::memory_order_acquire) ? 1 : 0;
}

int32_t native_audio_player_set_paused(native_audio_player* player, int32_t value) {
    if (!player) return -1;
    player->pauseRequested.store(value != 0, std::memory_order_release);
    return native_audio_player_apply_requested_pause(player);
}

int32_t native_audio_player_apply_requested_pause(native_audio_player* player) {
    if (!player || !player->unit) return -1;
    const bool shouldPause = player->pauseRequested.load(std::memory_order_acquire);
    if (shouldPause == player->paused.load(std::memory_order_acquire)) return 0;
    const OSStatus status = shouldPause ? AudioOutputUnitStop(player->unit)
                                        : AudioOutputUnitStart(player->unit);
    if (status != noErr) {
        player->lastError.store(status, std::memory_order_release);
        player->state.store(NATIVE_AUDIO_ERROR, std::memory_order_release);
        return status;
    }
    player->paused.store(shouldPause, std::memory_order_release);
    player->state.store(shouldPause ? NATIVE_AUDIO_PAUSED : NATIVE_AUDIO_PLAYING,
                        std::memory_order_release);
    return 0;
}

int32_t native_audio_player_seek(native_audio_player* player, uint64_t positionMs) {
    return native_audio_player_seek_for_request(
        player, positionMs, native_audio_player_current_request(player));
}

int32_t native_audio_player_seek_for_request(native_audio_player* player, uint64_t positionMs,
                                             uint64_t request) {
    if (!player || !player->unit || !player->core || !player->ring) return -1;
    const auto cancelled = [&]() {
        return player->request.load(std::memory_order_acquire) != request;
    };
    if (cancelled()) return -7;
    OSStatus status = AudioOutputUnitStop(player->unit);
    if (status != noErr) return status;
    player->stopRequested.store(true, std::memory_order_release);
    if (player->decoder.joinable()) player->decoder.join();
    if (cancelled()) { player->stop(); return -7; }
    player->ring->reset();
    if (player_core_seek_ms(player->core, positionMs) < 0) {
        player->lastError.store(-6, std::memory_order_release);
        player->state.store(NATIVE_AUDIO_ERROR, std::memory_order_release);
        return -6;
    }
    if (cancelled()) { player->stop(); return -7; }
    const uint64_t target = player->info.duration_ms > 0
        ? std::min(positionMs, player->info.duration_ms) : positionMs;
    player->positionFrames.store(
        static_cast<uint64_t>((static_cast<__uint128_t>(target) * player->info.sample_rate) /
                              1000),
        std::memory_order_release);
    player->eof.store(false, std::memory_order_release);
    player->stopRequested.store(false, std::memory_order_release);
    player->lastError.store(0, std::memory_order_release);
    player->state.store(NATIVE_AUDIO_STARTING, std::memory_order_release);
    try { player->decoder = std::thread(&native_audio_player::decode, player); }
    catch (...) {
        player->lastError.store(-5, std::memory_order_release);
        player->state.store(NATIVE_AUDIO_ERROR, std::memory_order_release);
        return -5;
    }
    const size_t prebuffer = std::max<size_t>(1, player->info.sample_rate / 20);
    for (int i = 0; i < 50 && player->ring->readable() < prebuffer &&
                        !player->eof.load() && player->state.load() != NATIVE_AUDIO_ERROR &&
                        !cancelled(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (cancelled()) { player->stop(); return -7; }
    if (player->state.load(std::memory_order_acquire) == NATIVE_AUDIO_ERROR) {
        const int32_t error = player->lastError.load(std::memory_order_acquire);
        player->stop();
        return error == 0 ? -4 : error;
    }
    const bool wasPaused = player->pauseRequested.load(std::memory_order_acquire);
    if (!wasPaused) {
        status = AudioOutputUnitStart(player->unit);
        if (status != noErr) {
            player->lastError.store(status, std::memory_order_release);
            player->state.store(NATIVE_AUDIO_ERROR, std::memory_order_release);
            player->stop();
            return status;
        }
    }
    player->paused.store(wasPaused, std::memory_order_release);
    player->state.store(wasPaused ? NATIVE_AUDIO_PAUSED : NATIVE_AUDIO_PLAYING,
                        std::memory_order_release);
    return 0;
}

void native_audio_player_set_volume(native_audio_player* player, float value) {
    if (player) player->volume.store(std::clamp(value, 0.0f, 1.0f), std::memory_order_release);
}

int32_t native_audio_player_state(const native_audio_player* player) {
    return player ? player->state.load(std::memory_order_acquire) : NATIVE_AUDIO_ERROR;
}

int32_t native_audio_player_last_error(const native_audio_player* player) {
    return player ? player->lastError.load(std::memory_order_acquire) : -1;
}

uint64_t native_audio_player_duration_ms(const native_audio_player* player) {
    return player ? player->info.duration_ms : 0;
}

uint64_t native_audio_player_position_ms(const native_audio_player* player) {
    if (!player || player->info.sample_rate == 0) return 0;
    const uint64_t millis = static_cast<uint64_t>(
        (static_cast<__uint128_t>(player->positionFrames.load(std::memory_order_acquire)) *
         1000) /
        player->info.sample_rate);
    return player->info.duration_ms > 0 ? std::min(millis, player->info.duration_ms) : millis;
}

uint32_t native_audio_player_sample_rate(const native_audio_player* player) {
    return player ? player->info.sample_rate : 0;
}

uint16_t native_audio_player_channels(const native_audio_player* player) {
    return player ? player->info.channels : 0;
}

const char* native_audio_player_title(const native_audio_player* player) {
    return player ? player->title.c_str() : "";
}

const char* native_audio_player_artist(const native_audio_player* player) {
    return player ? player->artist.c_str() : "";
}

const char* native_audio_player_album(const native_audio_player* player) {
    return player ? player->album.c_str() : "";
}

const char* native_audio_player_genre(const native_audio_player* player) {
    return player ? player->genre.c_str() : "";
}

const char* native_audio_player_artwork_media_type(const native_audio_player* player) {
    return player ? player->artworkMediaType.c_str() : "";
}

uint32_t native_audio_player_track_number(const native_audio_player* player) {
    return player ? player->trackNumber : 0;
}

uint32_t native_audio_player_track_total(const native_audio_player* player) {
    return player ? player->trackTotal : 0;
}

uint16_t native_audio_player_year(const native_audio_player* player) {
    return player ? player->year : 0;
}

uint64_t native_audio_player_artwork_size(const native_audio_player* player) {
    return player ? player->artwork.size() : 0;
}

int64_t native_audio_player_artwork_copy(const native_audio_player* player,
                                         uint8_t* out, uint64_t capacity) {
    if (!player) return -1;
    if (player->artwork.empty()) return 0;
    if (!out || capacity < player->artwork.size()) return -2;
    std::memcpy(out, player->artwork.data(), player->artwork.size());
    return static_cast<int64_t>(player->artwork.size());
}

void native_audio_player_destroy(native_audio_player* player) {
    if (!player) return;
    player->stop();
    delete player;
}
