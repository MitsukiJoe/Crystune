#include "WasapiPlayer.h"
#include "SeekRequests.h"

#include "player_core.h"

#include <algorithm>
#include <audioclient.h>
#include <avrt.h>
#include <cstring>
#include <cwctype>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propkey.h>
#include <propsys.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <propvarutil.h>
#include <shlobj_core.h>
#include <utility>
#include <vector>
#include <wrl/client.h>

#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "ksuser.lib")

using Microsoft::WRL::ComPtr;

#ifdef CRYSTUNE_AUDIO_TEST
extern bool testShellLookup(WasapiPlayer::Metadata&);
extern void testRenderedFrames(const float*, uint32_t, uint16_t);
#endif

namespace {
std::string fixedString(const char* value, size_t capacity) {
    const char* end = std::find(value, value + capacity, '\0');
    return std::string(value, end);
}

std::wstring wideFromUtf8(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring value(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(),
                        static_cast<int>(text.size()), value.data(), length);
    return value;
}

std::string utf8FromWide(const wchar_t* text) {
    if (!text || !*text) return {};
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 1) return {};
    std::string value(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                        value.data(), length, nullptr, nullptr);
    value.pop_back();
    return value;
}

std::string propertyString(IPropertyStore* store, REFPROPERTYKEY key) {
    if (!store) return {};
    PROPVARIANT value{};
    PropVariantInit(&value);
    if (FAILED(store->GetValue(key, &value))) return {};
    PWSTR text = nullptr;
    std::string output;
    if (SUCCEEDED(PropVariantToStringAlloc(value, &text)) && text) {
        output = utf8FromWide(text);
        CoTaskMemFree(text);
    }
    PropVariantClear(&value);
    return output;
}

uint32_t propertyUInt32(IPropertyStore* store, REFPROPERTYKEY key) {
    if (!store) return 0;
    PROPVARIANT value{};
    PropVariantInit(&value);
    ULONG number = 0;
    if (FAILED(store->GetValue(key, &value)) ||
        FAILED(PropVariantToUInt32(value, &number))) {
        PropVariantClear(&value);
        return 0;
    }
    PropVariantClear(&value);
    return static_cast<uint32_t>(number);
}

WasapiPlayer::Artwork readArtwork(player_handle* core, uint64_t size) {
    if (!core || size == 0 || size > 8 * 1024 * 1024) return {};
    auto bytes = std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(size));
    if (player_core_artwork_copy(core, bytes->data(), size) != static_cast<int64_t>(size)) {
        return {};
    }
    return bytes;
}

bool isRemotePath(const std::wstring& path) {
    if (path.starts_with(L"\\\\")) return true;
    if (path.size() < 2 || path[1] != L':') return false;
    const wchar_t root[] = {static_cast<wchar_t>(towupper(path[0])), L':', L'\\', L'\0'};
    const UINT type = GetDriveTypeW(root);
    return type == DRIVE_REMOTE || type == DRIVE_UNKNOWN || type == DRIVE_NO_ROOT_DIR;
}

void fillShellMetadata(const std::string& pathUtf8, WasapiPlayer::Metadata& metadata) {
#ifdef CRYSTUNE_AUDIO_TEST
    if (testShellLookup(metadata)) return;
#endif
    const std::wstring path = wideFromUtf8(pathUtf8);
    // Shell property handlers can marshal back to the UI thread and stall the
    // whole window when the path is on a slow or offline network share.
    if (path.empty() || isRemotePath(path)) return;
    ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreFromParsingName(path.c_str(), nullptr, GPS_DEFAULT,
                                                 IID_PPV_ARGS(&store)))) {
        return;
    }
    if (metadata.title.empty()) metadata.title = propertyString(store.Get(), PKEY_Title);
    if (metadata.artist.empty()) metadata.artist = propertyString(store.Get(), PKEY_Music_Artist);
    if (metadata.album.empty()) {
        metadata.album = propertyString(store.Get(), PKEY_Music_AlbumTitle);
    }
    if (metadata.genre.empty()) metadata.genre = propertyString(store.Get(), PKEY_Music_Genre);
    if (metadata.trackNumber == 0) {
        metadata.trackNumber = propertyUInt32(store.Get(), PKEY_Music_TrackNumber);
    }
    if (metadata.year == 0) {
        metadata.year = static_cast<uint16_t>(
            std::min<uint32_t>(propertyUInt32(store.Get(), PKEY_Media_Year), 9999));
    }
}

// Only the thread owning the decoder can access these buffers.
void readCoreDetails(player_handle* core, WasapiPlayer::Metadata& metadata,
                     std::vector<WasapiPlayer::Chapter>& chapters) {
    player_metadata rawMetadata{};
    if (player_core_metadata(core, &rawMetadata) == 0) {
        metadata.title = fixedString(rawMetadata.title, std::size(rawMetadata.title));
        metadata.artist = fixedString(rawMetadata.artist, std::size(rawMetadata.artist));
        metadata.album = fixedString(rawMetadata.album, std::size(rawMetadata.album));
        metadata.genre = fixedString(rawMetadata.genre, std::size(rawMetadata.genre));
        metadata.artworkMediaType = fixedString(
            rawMetadata.artwork_media_type, std::size(rawMetadata.artwork_media_type));
        metadata.trackNumber = rawMetadata.track_number;
        metadata.trackTotal = rawMetadata.track_total;
        metadata.discNumber = rawMetadata.disc_number;
        metadata.discTotal = rawMetadata.disc_total;
        metadata.year = rawMetadata.year;
        metadata.artwork = readArtwork(core, rawMetadata.artwork_size);
    }

    const int32_t chapterCount = player_core_chapter_count(core);
    if (chapterCount > 0 && chapterCount <= 4096) {
        chapters.resize(static_cast<size_t>(chapterCount));
        std::vector<player_chapter> raw(static_cast<size_t>(chapterCount));
        if (player_core_chapters_copy(core, raw.data(),
                                      static_cast<uint32_t>(raw.size())) == chapterCount) {
            for (size_t i = 0; i < raw.size(); ++i) {
                chapters[i].startMs = raw[i].start_ms;
                chapters[i].endMs = raw[i].end_ms;
                chapters[i].title = fixedString(raw[i].title, std::size(raw[i].title));
            }
        } else {
            chapters.clear();
        }
    }
}

// Nonessential file-system work and large buffer destruction do not belong
// on the audio thread. The work pool takes ownership on successful submission.
template<class Task>
void background(Task task) noexcept {
    auto* job = new (std::nothrow) Task(std::move(task));
    if (!job) return;
    if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* context) {
            std::unique_ptr<Task> run(static_cast<Task*>(context));
            try { (*run)(); } catch (...) {}
        }, job, nullptr)) delete job;
}

void releaseHead(std::vector<float>& samples) {
    if (samples.capacity() >= 16 * 1024) {
        background([retired = std::move(samples)] {});
    }
    std::vector<float>().swap(samples);
}

std::atomic<uint64_t> nextRevision{1};

// Limit decoded PCM by time and bytes. A network source gets extra time
// to resume reading without allowing high channel counts to exhaust RAM.
constexpr size_t primeFrames(uint32_t rate, uint16_t channels, uint64_t ms, bool remote) {
    const auto budget = (remote ? 8u : 2u) * 1024 * 1024;
    ms = std::min<uint64_t>(ms, remote ? 10'000 : 2'000);
    return channels ? std::min<size_t>((rate * ms + 999) / 1000,
                                       budget / sizeof(float) / channels) : 0;
}
static_assert(primeFrames(44'100, 2, 10'000, false) == 88'200);
static_assert(primeFrames(44'100, 2, 15'000, true) == 441'000);
static_assert(primeFrames(384'000, 8, 10'000, false) == 65'536);
static_assert(primeFrames(384'000, 8, 10'000, true) == 262'144);

DWORD channelMaskFor(uint16_t channels) noexcept {
    switch (channels) {
    case 1: return SPEAKER_FRONT_CENTER;
    case 2: return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    case 3: return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER;
    case 4: return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT |
                   SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
    case 5: return SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER |
                   SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
    case 6: return KSAUDIO_SPEAKER_5POINT1;
    case 7: return KSAUDIO_SPEAKER_5POINT1 | SPEAKER_BACK_CENTER;
    case 8: return KSAUDIO_SPEAKER_7POINT1_SURROUND;
    default: return 0;
    }
}

bool isAsciiUriScheme(const std::wstring& path) noexcept {
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') return false;
    const size_t colon = path.find(L':');
    if (colon == std::wstring::npos || colon < 2) return false;
    const wchar_t first = path[0];
    if (!((first >= L'A' && first <= L'Z') || (first >= L'a' && first <= L'z'))) return false;
    for (size_t i = 1; i < colon; ++i) {
        const wchar_t c = path[i];
        const bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                        (c >= L'0' && c <= L'9') || c == L'+' || c == L'-' || c == L'.';
        if (!ok) return false;
    }
    return true;
}

class MfDecoder final {
public:
    ~MfDecoder() {
        reader_.Reset();
        if (started_) MFShutdown();
    }

    HRESULT open(const std::string& pathUtf8) {
        const std::wstring path = wideFromUtf8(pathUtf8);
        if (path.empty() || isAsciiUriScheme(path)) return E_INVALIDARG;

        HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
        if (FAILED(hr)) return hr;
        started_ = true;

        ComPtr<IMFByteStream> byteStream;
        hr = MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
                          path.c_str(), &byteStream);
        if (FAILED(hr)) return hr;
        hr = MFCreateSourceReaderFromByteStream(byteStream.Get(), nullptr, &reader_);
        if (FAILED(hr)) return hr;
        reader_->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
        hr = reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
        if (FAILED(hr)) return hr;

        ComPtr<IMFMediaType> outputType;
        hr = MFCreateMediaType(&outputType);
        if (FAILED(hr)) return hr;
        outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        outputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        hr = reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr,
                                          outputType.Get());
        if (FAILED(hr)) return hr;

        ComPtr<IMFMediaType> actualType;
        hr = reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &actualType);
        if (FAILED(hr)) return hr;
        UINT32 channels = 0;
        UINT32 sampleRate = 0;
        hr = actualType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
        if (FAILED(hr)) return hr;
        hr = actualType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sampleRate);
        if (FAILED(hr)) return hr;
        if (channels == 0 || channels > 8 || sampleRate == 0 || sampleRate > 384000) {
            return E_INVALIDARG;
        }
        channels_ = static_cast<uint16_t>(channels);
        sampleRate_ = sampleRate;
        positionFrames_ = 0;

        PROPVARIANT duration{};
        PropVariantInit(&duration);
        if (SUCCEEDED(reader_->GetPresentationAttribute(
                MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &duration)) &&
            duration.vt == VT_UI8) {
            durationMs_ = static_cast<uint64_t>(duration.uhVal.QuadPart / 10'000);
        }
        PropVariantClear(&duration);
        return S_OK;
    }

    uint16_t channels() const noexcept { return channels_; }
    uint32_t sampleRate() const noexcept { return sampleRate_; }
    uint64_t durationMs() const noexcept { return durationMs_; }
    uint64_t positionMs() const noexcept {
        if (sampleRate_ == 0) return 0;
        const uint64_t ms = (positionFrames_ / sampleRate_) * 1000ull +
                            ((positionFrames_ % sampleRate_) * 1000ull) / sampleRate_;
        return durationMs_ > 0 ? std::min(ms, durationMs_) : ms;
    }

    HRESULT seek(uint64_t positionMs) {
        if (!reader_) return E_POINTER;
        uint64_t targetMs = durationMs_ > 0 ? std::min(positionMs, durationMs_) : positionMs;
        const uint64_t maxHnsMs = static_cast<uint64_t>(INT64_MAX) / 10'000ull;
        const uint64_t hns = targetMs > maxHnsMs ? static_cast<uint64_t>(INT64_MAX)
                                                 : targetMs * 10'000ull;
        PROPVARIANT position{};
        PropVariantInit(&position);
        position.vt = VT_I8;
        position.hVal.QuadPart = static_cast<LONGLONG>(hns);
        buffered_.clear();
        bufferedOffset_ = 0;
        eof_ = false;
        const HRESULT hr = reader_->SetCurrentPosition(GUID_NULL, position);
        PropVariantClear(&position);
        if (SUCCEEDED(hr)) {
            positionFrames_ = (targetMs / 1000ull) * sampleRate_ +
                              ((targetMs % 1000ull) * sampleRate_) / 1000ull;
        }
        return hr;
    }

    int32_t read(float* output, uint32_t frames) {
        if (!output || frames == 0) return 0;
        const size_t requestedSamples = static_cast<size_t>(frames) * channels_;
        size_t copied = 0;
        while (copied < requestedSamples) {
            if (bufferedOffset_ >= buffered_.size()) {
                buffered_.clear();
                bufferedOffset_ = 0;
                if (!readNextSample()) {
                    if (!eof_) return -1;
                    break;
                }
                if (buffered_.empty()) continue;
            }
            const size_t available = buffered_.size() - bufferedOffset_;
            const size_t take = std::min(available, requestedSamples - copied);
            std::memcpy(output + copied, buffered_.data() + bufferedOffset_,
                        take * sizeof(float));
            bufferedOffset_ += take;
            copied += take;
        }
        const uint32_t copiedFrames = static_cast<uint32_t>(copied / channels_);
        positionFrames_ += copiedFrames;
        return static_cast<int32_t>(copiedFrames);
    }

private:
    bool readNextSample() {
        if (eof_ || !reader_) return false;
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        HRESULT hr = reader_->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0,
                                         nullptr, &flags, nullptr, &sample);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) return false;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            eof_ = true;
            return false;
        }
        if (!sample) return true;
        ComPtr<IMFMediaBuffer> buffer;
        hr = sample->ConvertToContiguousBuffer(&buffer);
        if (FAILED(hr)) return false;
        BYTE* data = nullptr;
        DWORD length = 0;
        hr = buffer->Lock(&data, nullptr, &length);
        if (FAILED(hr)) return false;
        const size_t samples = length / sizeof(float);
        buffered_.resize(samples);
        std::memcpy(buffered_.data(), data, samples * sizeof(float));
        buffer->Unlock();
        return true;
    }

    bool started_ = false;
    bool eof_ = false;
    uint16_t channels_ = 0;
    uint32_t sampleRate_ = 0;
    uint64_t durationMs_ = 0;
    uint64_t positionFrames_ = 0;
    ComPtr<IMFSourceReader> reader_;
    std::vector<float> buffered_;
    size_t bufferedOffset_ = 0;
};

}

void WasapiPlayer::WarmOpen::reset() noexcept {
    if (core) {
        player_core_close(core);
        core = nullptr;
    }
    metadata = {};
    chapters.clear();
    sampleRate = 0;
    channels = 0;
    durationMs = 0;
    originMs = 0;
    std::vector<float>().swap(headPcm);
    headFrames = 0;
}

bool WasapiPlayer::prepareWarmOpen(const std::string& pathUtf8, uint64_t originMs,
                                   uint64_t maxPrimeMs, WarmOpen& out,
                                   const std::atomic<uint64_t>* cancelGen,
                                   uint64_t generation) {
    out.reset();
    if (pathUtf8.empty() || maxPrimeMs == 0) return false;
    const auto cancelled = [&]() {
        return cancelGen && cancelGen->load(std::memory_order_acquire) != generation;
    };
    if (cancelled()) return false;

    player_handle* core = nullptr;
    player_info info{};
    if (player_core_open(pathUtf8.c_str(), &core) != 0 ||
        player_core_info(core, &info) != 0 ||
        info.channels == 0 || info.channels > 8 || info.sample_rate == 0 ||
        info.sample_rate > 384000) {
        if (core) player_core_close(core);
        return false;
    }
    std::unique_ptr<player_handle, decltype(&player_core_close)> coreGuard(core, player_core_close);
    if (cancelled()) return false;

    if (originMs > 0 && player_core_seek_ms(core, originMs) < 0) {
        return false;
    }
    if (cancelled()) return false;

    // Duration is in whole milliseconds. Allow one more for a partial tail.
    if (info.duration_ms > originMs && info.duration_ms - originMs < maxPrimeMs) {
        maxPrimeMs = info.duration_ms - originMs + 1;
    }
    const bool remote = isRemotePath(wideFromUtf8(pathUtf8));
    const size_t target = primeFrames(info.sample_rate, info.channels, maxPrimeMs, remote);
    // Decode directly into the final allocation. A partial read is normal
    // at a packet boundary. Keep the decoder exactly after the primed PCM.
    std::vector<float> head(target * info.channels);
    size_t gotFrames = 0;
    while (gotFrames < target) {
        if (cancelled()) return false;
        const uint32_t want = static_cast<uint32_t>(std::min<size_t>(4096, target - gotFrames));
        const int32_t n = player_core_read_f32(core, head.data() + gotFrames * info.channels, want);
        if (n < 0) return false;
        if (n == 0) break;
        gotFrames += static_cast<size_t>(n);
    }
    if (!gotFrames) return false;
    head.resize(gotFrames * info.channels);
    if (cancelled()) return false;

    Metadata metadata;
    std::vector<Chapter> chapters;
    readCoreDetails(core, metadata, chapters);

    if (cancelled()) return false;

    out.core = coreGuard.release();
    out.metadata = std::move(metadata);
    out.chapters = std::move(chapters);
    out.sampleRate = info.sample_rate;
    out.channels = info.channels;
    out.durationMs = info.duration_ms;
    out.originMs = originMs;
    out.headPcm = std::move(head);
    out.headFrames = static_cast<uint32_t>(gotFrames);
    return out.usable();
}

struct WasapiPlayer::Session {
    HANDLE stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE controlEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<bool> cancelled{false};
    std::atomic<State> stoppedState{State::Stopped};
    std::atomic<State> state_{State::Starting};
    std::atomic<HRESULT> lastError_{S_OK};
    std::atomic<bool> pauseRequested_{false};
    SeekRequests seeks_;
    std::atomic<bool> sourceFailed_{false};
    std::atomic<uint64_t> durationMs_{0};
    std::atomic<uint64_t> positionMs_{0};
    std::atomic<uint32_t> sampleRate_{0};
    std::atomic<uint16_t> channels_{0};
    std::atomic<float> volume_{1.0f};
    std::mutex metadataMutex_;
    Metadata metadata_;
    std::vector<Chapter> chapters_;
    std::atomic<uint64_t> metadataRevision_{0};

    // One prepared successor. The UI can change the queue right up to the
    // audible boundary. Never perform file I/O with this mutex held.
    std::mutex nextMutex;
    bool acceptsNext = false;
    uint64_t nextId = 0;
    std::string nextPath;
    WarmOpen next;
    uint32_t previewFrames = 0;
    bool flushPreview = false;
    std::atomic<uint64_t> transitioned{0};

    void publish(Metadata tags, std::vector<Chapter> chapters, uint64_t handoff = 0,
                 WarmOpen* retired = nullptr) {
        std::scoped_lock lock(metadataMutex_);
        if (retired) {
            // A large cover or chapter list must not be destroyed while
            // holding the playback or metadata locks at the boundary.
            retired->metadata = std::move(metadata_);
            retired->chapters = std::move(chapters_);
        }
        metadata_ = std::move(tags);
        chapters_ = std::move(chapters);
        if (handoff) transitioned.store(handoff, std::memory_order_release);
        metadataRevision_.store(nextRevision.fetch_add(1), std::memory_order_release);
    }

    // Shell handlers can block independently of audio. A delayed result
    // must match both the active session and the exact track revision.
    static void completeTags(const std::shared_ptr<Session>& session, const std::string& path) {
        const auto revision = session->metadataRevision_.load();
        background([weak = std::weak_ptr(session), revision, path] {
            auto active = weak.lock();
            if (!active || active->cancelled || active->metadataRevision_ != revision) return;
            Metadata tags;
            {
                std::scoped_lock lock(active->metadataMutex_);
                tags = active->metadata_;
                tags.artwork.reset(); // A blocked Shell call must not pin a retired cover.
            }
            active.reset();
            if (!tags.title.empty() && !tags.artist.empty() && !tags.album.empty() &&
                !tags.genre.empty() && tags.trackNumber && tags.year) return;
            const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (FAILED(hr)) return;
            struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
            fillShellMetadata(path, tags);
            active = weak.lock();
            if (!active) return;
            std::scoped_lock lock(active->metadataMutex_);
            if (active->cancelled || active->metadataRevision_ != revision) return;
            const auto& old = active->metadata_;
            if (old.title == tags.title && old.artist == tags.artist && old.album == tags.album &&
                old.genre == tags.genre && old.trackNumber == tags.trackNumber && old.year == tags.year)
                return;
            tags.artwork = old.artwork;
            active->metadata_ = std::move(tags);
            active->metadataRevision_.store(nextRevision.fetch_add(1), std::memory_order_release);
        });
    }

    ~Session() {
        if (controlEvent_) CloseHandle(controlEvent_);
        if (stopEvent_) CloseHandle(stopEvent_);
    }

    void cancel() noexcept {
        if (!cancelled.load(std::memory_order_acquire)) {
            const State old = state_.load(std::memory_order_acquire);
            stoppedState.store(old == State::Error || old == State::Ended ? old : State::Stopped,
                               std::memory_order_relaxed);
            cancelled.store(true, std::memory_order_release);
        }
        if (stopEvent_) SetEvent(stopEvent_);
        if (controlEvent_) SetEvent(controlEvent_);
    }
};

WasapiPlayer::WasapiPlayer() = default;

WasapiPlayer::~WasapiPlayer() {
    stop();
}

WasapiPlayer::State WasapiPlayer::state() const noexcept {
    const auto session = session_.load();
    if (!session) return State::Stopped;
    if (session->cancelled.load(std::memory_order_acquire)) {
        return session->stoppedState.load(std::memory_order_relaxed);
    }
    const State value = session->state_.load(std::memory_order_acquire);
    if (value == State::Playing || value == State::Paused) {
        return session->pauseRequested_.load(std::memory_order_acquire) ? State::Paused
                                                                       : State::Playing;
    }
    if (value == State::Starting && session->pauseRequested_.load(std::memory_order_acquire)) {
        return State::Paused;
    }
    return value;
}

bool WasapiPlayer::wantPaused() const noexcept {
    const auto session = session_.load();
    return session && !session->cancelled.load(std::memory_order_acquire) &&
           session->pauseRequested_.load(std::memory_order_acquire);
}

bool WasapiPlayer::seekPending() const noexcept {
    const auto session = session_.load();
    return session && !session->cancelled.load(std::memory_order_acquire) &&
           session->seeks_.pending();
}

bool WasapiPlayer::sourceFailed() const noexcept {
    const auto session = session_.load();
    return session && !session->cancelled.load(std::memory_order_acquire) &&
           session->sourceFailed_.load(std::memory_order_acquire);
}

HRESULT WasapiPlayer::lastError() const noexcept {
    const auto session = session_.load();
    return session ? session->lastError_.load(std::memory_order_acquire) : S_OK;
}

uint64_t WasapiPlayer::durationMs() const noexcept {
    const auto session = session_.load();
    return session ? session->durationMs_.load(std::memory_order_acquire) : 0;
}

uint64_t WasapiPlayer::positionMs() const noexcept {
    const auto session = session_.load();
    return session ? session->positionMs_.load(std::memory_order_acquire) : 0;
}

uint32_t WasapiPlayer::sampleRate() const noexcept {
    const auto session = session_.load();
    return session ? session->sampleRate_.load(std::memory_order_acquire) : 0;
}

uint16_t WasapiPlayer::channels() const noexcept {
    const auto session = session_.load();
    return session ? session->channels_.load(std::memory_order_acquire) : 0;
}

uint64_t WasapiPlayer::metadataRevision() const noexcept {
    const auto session = session_.load();
    return session ? session->metadataRevision_.load(std::memory_order_acquire) : 0;
}

WasapiPlayer::Metadata WasapiPlayer::metadata() const {
    const auto session = session_.load();
    if (!session) return {};
    std::scoped_lock lock(session->metadataMutex_);
    return session->metadata_;
}

std::vector<WasapiPlayer::Chapter> WasapiPlayer::chapters() const {
    const auto session = session_.load();
    if (!session) return {};
    std::scoped_lock lock(session->metadataMutex_);
    return session->chapters_;
}

bool WasapiPlayer::start(std::string pathUtf8, WarmOpen* warm) {
    if (pathUtf8.empty()) return false;
    std::shared_ptr<Session> next;
    try { next = std::make_shared<Session>(); }
    catch (...) { return false; }
    next->volume_.store(volume_.load(std::memory_order_acquire));
    next->metadataRevision_.store(nextRevision.fetch_add(1));
    const auto previous = session_.exchange(next);
    if (previous) previous->cancel();
    if (!next->stopEvent_ || !next->controlEvent_) {
        next->seeks_.close();
        next->lastError_.store(E_OUTOFMEMORY);
        next->state_.store(State::Error, std::memory_order_release);
        return false;
    }
    WarmOpen taken;
    if (warm && warm->usable()) taken = std::move(*warm);
    try {
        std::thread(&WasapiPlayer::worker, next, std::move(pathUtf8), std::move(taken)).detach();
    } catch (...) {
        next->seeks_.close();
        next->lastError_.store(E_OUTOFMEMORY);
        next->state_.store(State::Error, std::memory_order_release);
        return false;
    }
    return true;
}

bool WasapiPlayer::queueNext(uint64_t id, std::string path, WarmOpen& warm) {
    const auto session = session_.load();
    if (!session || !id || path.empty() || !warm.usable() || warm.originMs ||
        !warm.headFrames || warm.headPcm.size() != size_t(warm.headFrames) * warm.channels ||
        warm.channels != session->channels_ || warm.sampleRate != session->sampleRate_) return false;
    std::scoped_lock lock(session->nextMutex);
    const auto state = session->state_.load();
    if (session->cancelled || !session->acceptsNext || session->nextId || session->transitioned == id ||
        (state != State::Playing && state != State::Paused)) return false;
    session->nextId = id;
    session->nextPath = std::move(path);
    session->next = std::move(warm);
    return true;
}

uint64_t WasapiPlayer::withdrawNext(WarmOpen& warm) {
    const auto session = session_.load();
    if (!session) return 0;
    std::scoped_lock lock(session->nextMutex);
    if (session->nextId) {
        warm = std::move(session->next);
        session->nextId = 0;
        if (session->previewFrames) {
            session->previewFrames = 0;
            session->flushPreview = true;
            SetEvent(session->controlEvent_);
        }
    }
    return session->transitioned.load();
}

uint64_t WasapiPlayer::transitionId() const noexcept {
    const auto session = session_.load();
    return session ? session->transitioned.load(std::memory_order_acquire) : 0;
}

void WasapiPlayer::stop() {
    const auto session = session_.load();
    if (session) session->cancel();
}

void WasapiPlayer::setPaused(bool paused) {
    const auto session = session_.load();
    if (!session || session->cancelled.load(std::memory_order_acquire)) return;
    session->pauseRequested_.store(paused, std::memory_order_release);
    SetEvent(session->controlEvent_);
}

bool WasapiPlayer::seek(uint64_t positionMs) {
    const auto session = session_.load();
    if (!session) return false;
    {
        // Order the request with the last pending-seek check at handoff.
        // The worker never holds this mutex while decoding or seeking.
        std::scoped_lock lock(session->nextMutex);
        if (session->cancelled || !session->seeks_.submit(positionMs)) return false;
    }
    SetEvent(session->controlEvent_);
    return true;
}

void WasapiPlayer::setVolume(float volume) noexcept {
    volume = std::clamp(volume, 0.0f, 1.0f);
    volume_.store(volume, std::memory_order_release);
    const auto session = session_.load();
    if (session) session->volume_.store(volume, std::memory_order_release);
}

void WasapiPlayer::worker(std::shared_ptr<Session> session, std::string pathUtf8,
                          WarmOpen warm) noexcept {
    const auto abandoned = [&session]() noexcept {
        return session->cancelled.load(std::memory_order_acquire);
    };

    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct ApartmentScope {
        bool active;
        ~ApartmentScope() { if (active) CoUninitialize(); }
    } apartment{SUCCEEDED(coHr)};
    if (FAILED(coHr) && coHr != RPC_E_CHANGED_MODE) {
        if (!abandoned()) {
            session->seeks_.close();
            session->lastError_.store(coHr);
            session->state_.store(State::Error);
        }
        return;
    }

    if (abandoned()) {
        return;
    }

    DWORD taskIndex = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
    player_handle* core = nullptr;
    MfDecoder mfDecoder;
    bool usingMfDecoder = false;
    HANDLE audioEvent = nullptr;
    ComPtr<IAudioClient> audioClient;
    bool audioStarted = false;
    std::vector<float> headPcm;
    size_t headFrameOffset = 0;
    uint32_t headChannels = 0;
    uint64_t headOriginMs = 0;
    // A device or worker failure affects every track. Auto-skip only failures
    // attributable to opening or decoding the source.
    bool sourceFailure = true;

    const auto run = [&]() -> HRESULT {
        if (abandoned()) return S_FALSE;
        player_info info{};
        Metadata nextMetadata;
        std::vector<Chapter> nextChapters;

        const bool preloaded = warm.usable();
        if (preloaded) {
            core = warm.core;
            warm.core = nullptr;
            info.sample_rate = warm.sampleRate;
            info.channels = warm.channels;
            info.duration_ms = warm.durationMs;
            nextMetadata = std::move(warm.metadata);
            nextChapters = std::move(warm.chapters);
            headPcm = std::move(warm.headPcm);
            headFrameOffset = 0;
            headChannels = warm.channels;
            headOriginMs = warm.originMs;
            warm.reset();
            usingMfDecoder = false;
        } else {
            warm.reset();
            headOriginMs = 0;
            if (player_core_open(pathUtf8.c_str(), &core) == 0 &&
                player_core_info(core, &info) == 0) {
                if (abandoned()) return S_FALSE;
                if (info.channels == 0 || info.channels > 8 || info.sample_rate == 0 ||
                    info.sample_rate > 384000) return E_INVALIDARG;
                std::vector<float> probe(static_cast<size_t>(info.channels) * 16);
                const int32_t probeFrames = player_core_read_f32(core, probe.data(), 16);
                if (probeFrames < 0) {
                    player_core_close(core);
                    core = nullptr;
                    if (abandoned()) return S_FALSE;
                    const HRESULT mfHr = mfDecoder.open(pathUtf8);
                    if (FAILED(mfHr)) return mfHr;
                    usingMfDecoder = true;
                    info.channels = mfDecoder.channels();
                    info.sample_rate = mfDecoder.sampleRate();
                    info.duration_ms = mfDecoder.durationMs();
                } else {
                    usingMfDecoder = false;
                    if (probeFrames > 0) {
                        probe.resize(static_cast<size_t>(probeFrames) * info.channels);
                        headPcm = std::move(probe);
                        headFrameOffset = 0;
                        headChannels = info.channels;
                        headOriginMs = 0;
                    }
                }
            } else {
                if (core) {
                    player_core_close(core);
                    core = nullptr;
                }
                if (abandoned()) return S_FALSE;
                const HRESULT mfHr = mfDecoder.open(pathUtf8);
                if (FAILED(mfHr)) return mfHr;
                usingMfDecoder = true;
                info.channels = mfDecoder.channels();
                info.sample_rate = mfDecoder.sampleRate();
                info.duration_ms = mfDecoder.durationMs();
            }
        }

        if (abandoned()) return S_FALSE;
        if (info.channels == 0 || info.channels > 8 || info.sample_rate == 0 ||
            info.sample_rate > 384000) return E_INVALIDARG;
        sourceFailure = false;
        ComPtr<IMMDeviceEnumerator> enumerator;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                      CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (FAILED(hr)) return hr;
        ComPtr<IMMDevice> device;
        hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device);
        if (FAILED(hr)) return hr;
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(audioClient.GetAddressOf()));
        if (FAILED(hr)) return hr;

        WAVEFORMATEXTENSIBLE source{};
        source.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        source.Format.nChannels = info.channels;
        source.Format.nSamplesPerSec = info.sample_rate;
        source.Format.wBitsPerSample = 32;
        source.Format.nBlockAlign = static_cast<WORD>(info.channels * sizeof(float));
        source.Format.nAvgBytesPerSec = info.sample_rate * source.Format.nBlockAlign;
        source.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
        source.Samples.wValidBitsPerSample = 32;
        source.dwChannelMask = channelMaskFor(info.channels);
        source.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;

        constexpr REFERENCE_TIME bufferDuration = 100 * 10'000; // 100 ms.
        constexpr DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, bufferDuration,
                                     0, &source.Format, nullptr);
        if (FAILED(hr)) return hr;

        audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!audioEvent) return HRESULT_FROM_WIN32(GetLastError());
        hr = audioClient->SetEventHandle(audioEvent);
        if (FAILED(hr)) return hr;
        ComPtr<IAudioRenderClient> renderClient;
        hr = audioClient->GetService(IID_PPV_ARGS(&renderClient));
        if (FAILED(hr)) return hr;
        UINT32 bufferFrames = 0;
        hr = audioClient->GetBufferSize(&bufferFrames);
        if (FAILED(hr) || bufferFrames == 0) return FAILED(hr) ? hr : E_FAIL;

        std::vector<float> decoded(static_cast<size_t>(bufferFrames) * info.channels);
        bool eof = false;
        const auto decodeUpTo = [&](UINT32 requested) -> int32_t {
            UINT32 total = 0;
            while (total < requested) {
                if (!headPcm.empty() && headChannels == info.channels &&
                    headFrameOffset * headChannels < headPcm.size()) {
                    const size_t availFrames =
                        (headPcm.size() / headChannels) - headFrameOffset;
                    const UINT32 take = static_cast<UINT32>(
                        std::min<size_t>(availFrames, requested - total));
                    std::memcpy(
                        decoded.data() + static_cast<size_t>(total) * info.channels,
                        headPcm.data() + headFrameOffset * headChannels,
                        static_cast<size_t>(take) * info.channels * sizeof(float));
                    headFrameOffset += take;
                    total += take;
                    if (headFrameOffset * headChannels >= headPcm.size()) {
                        releaseHead(headPcm);
                        headFrameOffset = 0;
                    }
                    continue;
                }
                const int32_t n = usingMfDecoder
                    ? mfDecoder.read(decoded.data() + static_cast<size_t>(total) * info.channels,
                                     requested - total)
                    : player_core_read_f32(
                          core, decoded.data() + static_cast<size_t>(total) * info.channels,
                          requested - total);
                if (n < 0) return n;
                if (n == 0) { eof = true; break; }
                total += static_cast<UINT32>(n);
            }
            return static_cast<int32_t>(total);
        };

        // Count only PCM actually submitted to WASAPI. The next decoder
        // stays untouched while we copy the beginning of its primed segment
        // into any space after this track, including a partial final buffer.
        const auto submit = [&](UINT32 requested, bool initial = false) -> HRESULT {
            if (abandoned()) return S_FALSE;
            const int32_t count = eof ? 0 : decodeUpTo(requested);
            if (count < 0 || (initial && count == 0)) {
                sourceFailure = true;
                return E_FAIL;
            }
            UINT32 frames = static_cast<UINT32>(count);
            if (eof && frames < requested) {
                std::scoped_lock lock(session->nextMutex);
                const auto& next = session->next;
                auto& preview = session->previewFrames;
                if (session->nextId && !session->flushPreview && !session->seeks_.pending() &&
                    preview < next.headFrames) {
                    const auto take = std::min<UINT32>(requested - frames, next.headFrames - preview);
                    std::memcpy(decoded.data() + size_t(frames) * info.channels,
                                next.headPcm.data() + size_t(preview) * info.channels,
                                size_t(take) * info.channels * sizeof(float));
                    preview += take;
                    frames += take;
                }
            }
            if (abandoned()) return S_FALSE;
            if (!frames) return S_OK;
#ifdef CRYSTUNE_AUDIO_TEST
            testRenderedFrames(decoded.data(), frames, info.channels);
#endif
            const size_t samples = size_t(frames) * info.channels;
            const float gain = session->volume_.load(std::memory_order_acquire);
            BYTE* output = nullptr;
            HRESULT submitHr = renderClient->GetBuffer(frames, &output);
            if (FAILED(submitHr)) return submitHr;
            if (gain == 1.0f) {
                std::memcpy(output, decoded.data(), samples * sizeof(float));
            } else if (gain != 0.0f) {
                // Combine volume and the final copy into a single pass.
                auto* dst = reinterpret_cast<float*>(output);
                for (size_t i = 0; i < samples; ++i) dst[i] = decoded[i] * gain;
            }
            return renderClient->ReleaseBuffer(frames, gain == 0.0f ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
        };

        // The device buffer may straddle two tracks. Commit only once the
        // old tail has played, so a late seek still targets the old file.
        const auto updatePosition = [&](UINT32 padding) {
            if (eof) {
                WarmOpen old;
                bool changed = false;
                {
                    std::scoped_lock lock(session->nextMutex);
                    const auto preview = session->previewFrames;
                    if (preview && padding <= preview && !session->seeks_.pending()) {
                        auto& next = session->next;
                        old.core = core;
                        core = std::exchange(next.core, nullptr);
                        old.headPcm = std::move(headPcm);
                        headPcm = std::move(next.headPcm);
                        headFrameOffset = preview;
                        headChannels = info.channels;
                        headOriginMs = 0;
                        if (headFrameOffset == next.headFrames) {
                            releaseHead(headPcm);
                            headFrameOffset = 0;
                        }
                        info.duration_ms = next.durationMs;
                        pathUtf8 = std::move(session->nextPath);
                        eof = false;
                        session->durationMs_ = info.duration_ms;
                        session->positionMs_ = uint64_t(preview - padding) * 1000 / info.sample_rate;
                        session->publish(std::move(next.metadata), std::move(next.chapters),
                                         std::exchange(session->nextId, 0), &old);
                        session->previewFrames = 0;
                        changed = true;
                    } else {
                        // Queued samples of the next track do not count as
                        // outstanding frames of the current track.
                        padding -= std::min<UINT32>(padding, preview);
                    }
                }
                if (changed) {
                    background([retired = std::move(old)] {});
                    Session::completeTags(session, pathUtf8);
                }
            }
            uint64_t decodedMs = 0;
            if (!headPcm.empty()) {
                decodedMs = headOriginMs + uint64_t(headFrameOffset) * 1000 / info.sample_rate;
            } else if (usingMfDecoder) {
                decodedMs = mfDecoder.positionMs();
            } else if (player_core_position_ms(core, &decodedMs) < 0) {
                return;
            }
            const uint64_t queuedMs = uint64_t(padding) * 1000 / info.sample_rate;
            const uint64_t floor = !headPcm.empty() ? headOriginMs : 0;
            session->positionMs_.store(decodedMs > queuedMs + floor ? decodedMs - queuedMs : floor,
                                       std::memory_order_release);
        };

        hr = submit(bufferFrames, true);
        if (FAILED(hr)) return hr;
        if (abandoned()) return S_FALSE;

        const auto applyPause = [&](bool publishState = true) -> HRESULT {
            if (abandoned()) return S_FALSE;
            const bool shouldPause = session->pauseRequested_.load(std::memory_order_acquire);
            if (shouldPause && audioStarted) {
                hr = audioClient->Stop();
                if (FAILED(hr)) return hr;
                audioStarted = false;
            } else if (!shouldPause && !audioStarted) {
                hr = audioClient->Start();
                if (FAILED(hr)) return hr;
                audioStarted = true;
            }
            if (publishState && !abandoned()) {
                session->state_.store(shouldPause ? State::Paused : State::Playing,
                                      std::memory_order_release);
            }
            return S_OK;
        };

        const auto applySeek = [&]() -> HRESULT {
            const auto request = session->seeks_.take();
            if (!request) return S_OK;
            const uint64_t requested = request->positionMs;
            struct SeekPendingGuard {
                SeekRequests& requests;
                SeekRequests::Request current;
                ~SeekPendingGuard() { requests.complete(current); }
            } clearPending{session->seeks_, *request};
            {
                std::scoped_lock lock(session->nextMutex);
                session->previewFrames = 0;
                session->flushPreview = false;
            }
            releaseHead(headPcm);
            headFrameOffset = 0;
            uint64_t target = requested;
            if (info.duration_ms > 0) {
                target = std::min(target, info.duration_ms);
                if (target >= info.duration_ms) {
                    target = info.duration_ms > 1 ? info.duration_ms - 1 : 0;
                }
            }
            if (audioStarted) {
                hr = audioClient->Stop();
                if (FAILED(hr)) return hr;
                audioStarted = false;
            }
            hr = audioClient->Reset();
            if (FAILED(hr)) return hr;
            if (usingMfDecoder) {
                hr = mfDecoder.seek(target);
                if (FAILED(hr) && info.duration_ms > 0 && info.duration_ms - target <= 250) {
                    // Near-EOF seeks are flaky on some MF sources; clamp earlier then soft-end.
                    const uint64_t retry =
                        info.duration_ms > 250 ? info.duration_ms - 250 : 0;
                    if (target > retry) {
                        hr = mfDecoder.seek(retry);
                        target = retry;
                    }
                    if (FAILED(hr)) {
                        eof = true;
                        session->positionMs_.store(info.duration_ms, std::memory_order_release);
                        return S_OK;
                    }
                } else if (FAILED(hr)) {
                    sourceFailure = true;
                    return hr;
                }
            } else if (player_core_seek_ms(core, target) < 0) {
                if (info.duration_ms > 0 &&
                    (requested >= info.duration_ms || info.duration_ms - requested <= 500)) {
                    eof = true;
                    session->positionMs_.store(info.duration_ms, std::memory_order_release);
                    return S_OK;
                }
                sourceFailure = true;
                return E_FAIL;
            }
            eof = false;
            hr = submit(bufferFrames);
            if (FAILED(hr)) return hr;
            session->positionMs_.store(std::min(target, info.duration_ms ? info.duration_ms : target),
                              std::memory_order_release);
            return S_OK;
        };

        hr = applySeek();
        if (FAILED(hr)) return hr;
        hr = applyPause(false);
        if (FAILED(hr)) return hr;
        if (abandoned()) return S_FALSE;
        if (!preloaded && core) readCoreDetails(core, nextMetadata, nextChapters);
        if (abandoned()) return S_FALSE;
        session->durationMs_.store(info.duration_ms, std::memory_order_release);
        session->channels_.store(info.channels, std::memory_order_release);
        session->sampleRate_.store(info.sample_rate, std::memory_order_release);
        session->publish(std::move(nextMetadata), std::move(nextChapters));
        // MF readers own COM and file resources on this worker. Retain
        // normal session teardown when either track requires that fallback.
        {
            std::scoped_lock lock(session->nextMutex);
            session->acceptsNext = !usingMfDecoder;
        }
        session->state_.store(audioStarted ? State::Playing : State::Paused, std::memory_order_release);
        Session::completeTags(session, pathUtf8);

        for (;;) {
            if (abandoned()) return S_FALSE;
            HANDLE waits[] = {session->stopEvent_, session->controlEvent_, audioEvent};
            const DWORD wait =
                WaitForMultipleObjects(3, waits, FALSE, audioStarted ? 20u : INFINITE);
            if (abandoned() || wait == WAIT_OBJECT_0) return S_FALSE;
            if (wait == WAIT_OBJECT_0 + 1) {
                {
                    std::scoped_lock lock(session->nextMutex);
                    if (session->flushPreview && !session->seeks_.pending()) {
                        // A queue edit revoked already buffered audio. Reset
                        // only in this narrow window and resume the old tail.
                        session->seeks_.submit(session->positionMs_.load());
                    }
                }
                hr = applySeek();
                if (FAILED(hr)) return hr;
                hr = applyPause();
                if (FAILED(hr)) return hr;
            } else if (wait != WAIT_OBJECT_0 + 2 && wait != WAIT_TIMEOUT) {
                return HRESULT_FROM_WIN32(GetLastError());
            }
            UINT32 padding = 0;
            hr = audioClient->GetCurrentPadding(&padding);
            if (FAILED(hr)) return hr;
            updatePosition(padding);
            if (wait != WAIT_OBJECT_0 + 2) continue;
            if (eof) {
                std::scoped_lock lock(session->nextMutex);
                if (session->flushPreview) continue;
                if (!session->nextId) {
                    if (padding == 0 && session->seeks_.closeIfIdle()) {
                        session->positionMs_.store(info.duration_ms, std::memory_order_release);
                        if (!abandoned()) session->state_.store(State::Ended, std::memory_order_release);
                        return S_OK;
                    }
                    continue;
                }
            }

            const UINT32 available = bufferFrames - padding;
            if (available == 0) continue;
            hr = submit(available);
            if (FAILED(hr)) return hr;
        }
    };

    HRESULT result = E_FAIL;
    try { result = run(); }
    catch (...) { sourceFailure = false; result = E_OUTOFMEMORY; }
    session->seeks_.close();
    if (audioStarted) audioClient->Stop();
    if (audioEvent) CloseHandle(audioEvent);
    // A stopped session may outlive its worker. Retire the queued decoder
    // here, outside the UI thread and without doing I/O under nextMutex.
    WarmOpen unused;
    {
        std::scoped_lock lock(session->nextMutex);
        session->acceptsNext = false;
        unused = std::move(session->next);
        session->nextId = 0;
        session->previewFrames = 0;
    }
    if (core) player_core_close(core);
    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);

    if (abandoned()) {
        return;
    }
    if (FAILED(result)) {
        session->sourceFailed_.store(sourceFailure && result != E_OUTOFMEMORY,
                                     std::memory_order_release);
        session->lastError_.store(result, std::memory_order_release);
        session->state_.store(State::Error, std::memory_order_release);
    } else if (result == S_FALSE) {
        session->state_.store(State::Stopped, std::memory_order_release);
    }
}
