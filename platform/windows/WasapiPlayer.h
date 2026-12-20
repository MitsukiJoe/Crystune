#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <windows.h>

struct player_handle;

class WasapiPlayer final {
public:
    enum class State : int32_t { Stopped, Starting, Playing, Paused, Ended, Error };

    // Immutable compressed bytes shared by metadata snapshots and WIC workers.
    using Artwork = std::shared_ptr<const std::vector<uint8_t>>;

    struct Metadata {
        std::string title;
        std::string artist;
        std::string album;
        std::string genre;
        std::string artworkMediaType;
        uint32_t trackNumber = 0;
        uint32_t trackTotal = 0;
        uint32_t discNumber = 0;
        uint32_t discTotal = 0;
        uint16_t year = 0;
        Artwork artwork;
    };

    struct Chapter {
        uint64_t startMs = 0;
        uint64_t endMs = 0;
        std::string title;
    };

    // Ownership of `core` transfers into start() when accepted; destructor closes leftovers.
    struct WarmOpen {
        player_handle* core = nullptr;
        Metadata metadata;
        std::vector<Chapter> chapters;
        uint32_t sampleRate = 0;
        uint16_t channels = 0;
        uint64_t durationMs = 0;
        uint64_t originMs = 0;
        std::vector<float> headPcm;
        uint32_t headFrames = 0;

        WarmOpen() = default;
        WarmOpen(const WarmOpen&) = delete;
        WarmOpen& operator=(const WarmOpen&) = delete;
        WarmOpen(WarmOpen&& other) noexcept { *this = std::move(other); }
        WarmOpen& operator=(WarmOpen&& other) noexcept {
            if (this == &other) return *this;
            reset();
            core = other.core;
            other.core = nullptr;
            metadata = std::move(other.metadata);
            chapters = std::move(other.chapters);
            sampleRate = other.sampleRate;
            channels = other.channels;
            durationMs = other.durationMs;
            originMs = other.originMs;
            headPcm = std::move(other.headPcm);
            headFrames = other.headFrames;
            other.sampleRate = 0;
            other.channels = 0;
            other.durationMs = 0;
            other.originMs = 0;
            other.headFrames = 0;
            return *this;
        }
        ~WarmOpen() { reset(); }

        void reset() noexcept;
        bool usable() const noexcept {
            return core != nullptr && sampleRate > 0 && channels > 0;
        }
    };

    WasapiPlayer();
    ~WasapiPlayer();
    WasapiPlayer(const WasapiPlayer&) = delete;
    WasapiPlayer& operator=(const WasapiPlayer&) = delete;

    bool start(std::string pathUtf8, WarmOpen* warm = nullptr);
    // A nonzero token identifies one handoff. Until its first frame reaches
    // the playhead, withdrawing it returns the entire original warm opening.
    bool queueNext(uint64_t id, std::string path, WarmOpen& warm);
    uint64_t withdrawNext(WarmOpen& warm);
    uint64_t transitionId() const noexcept;
    void stop();
    void setPaused(bool paused);
    bool seek(uint64_t positionMs);
    void setVolume(float volume) noexcept;
    State state() const noexcept;
    bool wantPaused() const noexcept;
    bool seekPending() const noexcept;
    bool sourceFailed() const noexcept;
    HRESULT lastError() const noexcept;
    uint64_t durationMs() const noexcept;
    uint64_t positionMs() const noexcept;
    uint32_t sampleRate() const noexcept;
    uint16_t channels() const noexcept;
    float volume() const noexcept { return volume_.load(std::memory_order_acquire); }
    uint64_t metadataRevision() const noexcept;
    Metadata metadata() const;
    std::vector<Chapter> chapters() const;

    // Open path, optionally seek to originMs, prime up to maxPrimeMs of PCM, leave core ready.
    // Returns false if cancelled or the file needs Media Foundation (no warm core).
    static bool prepareWarmOpen(const std::string& pathUtf8, uint64_t originMs,
                                uint64_t maxPrimeMs, WarmOpen& out,
                                const std::atomic<uint64_t>* cancelGen = nullptr,
                                uint64_t generation = 0);

private:
    struct Session;
    static void worker(std::shared_ptr<Session> session, std::string pathUtf8,
                       WarmOpen warm) noexcept;

    std::atomic<std::shared_ptr<Session>> session_;
    std::atomic<float> volume_{1.0f};
};
