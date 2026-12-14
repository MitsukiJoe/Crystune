import AppKit
import Combine
import Foundation
import ImageIO

private struct PlaybackMetadata: Sendable {
    var title = ""
    var artist = ""
    var album = ""
    var genre = ""
    var year: UInt16 = 0
    var trackNumber: UInt32 = 0
    var trackTotal: UInt32 = 0
    var artworkImage: CGImage?
}

private struct PlaybackSnapshot: Sendable {
    var request: UInt64
    var revision: UInt64
    var state: Int32
    var error: Int32
    var durationMs: UInt64
    var positionMs: UInt64
    var sampleRate: UInt32
    var channels: UInt16
    var metadata: PlaybackMetadata?
}

private final class ScopedAudioURL: @unchecked Sendable {
    let url: URL
    let acquired: Bool

    init(_ url: URL) {
        self.url = url
        acquired = url.startAccessingSecurityScopedResource()
    }

    deinit {
        if acquired { url.stopAccessingSecurityScopedResource() }
    }
}

private final class NativePlaybackWorker: @unchecked Sendable {
    typealias Receiver = @MainActor @Sendable (PlaybackSnapshot) -> Void

    private let queue = DispatchQueue(label: "io.crystune.playback", qos: .userInitiated)
    private let native = native_audio_player_create()
    private let seekLock = NSLock()
    private var latestSeekRevision: UInt64 = 0
    private var scope: ScopedAudioURL?
    private var metadata: PlaybackMetadata?
    private var activeRequest: UInt64 = 0
    private var explicitlyStopped = true
    private var operationError: Int32?

    // Only deinit can transfer the final handle. Destruction stays behind all
    // prior native operations and keeps the security scope alive until close.
    private struct Release: @unchecked Sendable {
        let handle: OpaquePointer?
        let retainedScope: ScopedAudioURL?

        func destroy() {
            if let handle { native_audio_player_destroy(handle) }
            withExtendedLifetime(retainedScope) {}
        }
    }

    deinit {
        let release = Release(handle: native, retainedScope: scope)
        queue.async { release.destroy() }
    }

    func start(_ url: URL, at position: UInt64 = 0, revision: UInt64,
               receiver: @escaping Receiver) -> UInt64 {
        let request = native_audio_player_cancel_pending(native)
        queue.async { [self] in
            guard isCurrent(request) else { return }
            native_audio_player_stop(native)
            scope = nil
            metadata = nil
            activeRequest = request
            explicitlyStopped = false
            operationError = nil
            guard isCurrent(request) else { return }
            scope = ScopedAudioURL(url)
            let result = url.withUnsafeFileSystemRepresentation { path in
                path.map { native_audio_player_start_at_for_request(native, $0, position, request) } ?? -1
            }
            guard isCurrent(request) else {
                native_audio_player_stop(native)
                scope = nil
                return
            }
            if result == 0 {
                metadata = readMetadata()
            } else {
                native_audio_player_stop(native)
                scope = nil
                operationError = result
            }
            deliver(snapshot(revision: revision), to: receiver)
        }
        return request
    }

    func stop(revision: UInt64, receiver: @escaping Receiver) -> UInt64 {
        let request = native_audio_player_cancel_pending(native)
        queue.async { [self] in
            guard isCurrent(request) else { return }
            native_audio_player_stop(native)
            scope = nil
            activeRequest = request
            explicitlyStopped = true
            operationError = nil
            deliver(snapshot(revision: revision), to: receiver)
        }
        return request
    }

    func shutdown() {
        _ = native_audio_player_cancel_pending(native)
        queue.async { [self] in
            native_audio_player_stop(native)
            scope = nil
            metadata = nil
        }
    }

    func finish(request: UInt64) {
        queue.async { [self] in
            guard isCurrent(request) else { return }
            native_audio_player_stop(native)
            scope = nil
        }
    }

    func setPaused(_ paused: Bool, request: UInt64, revision: UInt64,
                   receiver: @escaping Receiver) {
        native_audio_player_request_paused(native, request, paused ? 1 : 0)
        queue.async { [self] in
            guard isCurrent(request) else { return }
            let result = native_audio_player_apply_requested_pause(native)
            if result != 0 && operationError == nil { operationError = result }
            deliver(snapshot(revision: revision), to: receiver)
        }
    }

    func seek(to position: UInt64, request: UInt64, revision: UInt64,
              receiver: @escaping Receiver) {
        seekLock.lock()
        latestSeekRevision = revision
        seekLock.unlock()
        queue.async { [self] in
            seekLock.lock()
            let latest = latestSeekRevision == revision
            seekLock.unlock()
            guard latest, isCurrent(request) else { return }
            guard scope != nil && !explicitlyStopped else {
                deliver(snapshot(revision: revision), to: receiver)
                return
            }
            let result = native_audio_player_seek_for_request(native, position, request)
            guard isCurrent(request) else { return }
            operationError = result == 0 ? nil : result
            deliver(snapshot(revision: revision), to: receiver)
        }
    }

    func setVolume(_ volume: Float) {
        native_audio_player_set_volume(native, volume)
    }

    func poll(revision: UInt64, receiver: @escaping Receiver) {
        queue.async { [self] in
            deliver(snapshot(revision: revision), to: receiver)
        }
    }

    private func isCurrent(_ request: UInt64) -> Bool {
        native_audio_player_current_request(native) == request
    }

    private func snapshot(revision: UInt64) -> PlaybackSnapshot {
        PlaybackSnapshot(
            request: activeRequest,
            revision: revision,
            state: native == nil || operationError != nil ? 5 :
                explicitlyStopped ? 0 : native_audio_player_state(native),
            error: operationError ?? native_audio_player_last_error(native),
            durationMs: native_audio_player_duration_ms(native),
            positionMs: native_audio_player_position_ms(native),
            sampleRate: native_audio_player_sample_rate(native),
            channels: native_audio_player_channels(native),
            metadata: metadata)
    }

    private func deliver(_ value: PlaybackSnapshot, to receiver: @escaping Receiver) {
        DispatchQueue.main.async { receiver(value) }
    }

    private func readMetadata() -> PlaybackMetadata {
        func string(_ pointer: UnsafePointer<CChar>?) -> String {
            pointer.map { String(cString: $0) } ?? ""
        }
        var result = PlaybackMetadata(
            title: string(native_audio_player_title(native)),
            artist: string(native_audio_player_artist(native)),
            album: string(native_audio_player_album(native)),
            genre: string(native_audio_player_genre(native)),
            year: native_audio_player_year(native),
            trackNumber: native_audio_player_track_number(native),
            trackTotal: native_audio_player_track_total(native))
        let size = native_audio_player_artwork_size(native)
        if size > 0, size <= 8 * 1024 * 1024 {
            var data = Data(count: Int(size))
            let copied = data.withUnsafeMutableBytes { bytes in
                native_audio_player_artwork_copy(
                    native, bytes.bindMemory(to: UInt8.self).baseAddress, size)
            }
            if copied == Int64(size),
               let source = CGImageSourceCreateWithData(data as CFData, nil) {
                let options: [CFString: Any] = [
                    kCGImageSourceCreateThumbnailFromImageAlways: true,
                    kCGImageSourceCreateThumbnailWithTransform: true,
                    kCGImageSourceThumbnailMaxPixelSize: 512,
                ]
                result.artworkImage = CGImageSourceCreateThumbnailAtIndex(
                    source, 0, options as CFDictionary)
            }
        }
        return result
    }
}

@MainActor
final class PlaybackController: ObservableObject {
    enum State: Equatable {
        case stopped, starting, playing, paused, ended, failed(Int32)
    }

    @Published private(set) var state: State = .stopped
    @Published private(set) var playlist: [URL] = []
    @Published private(set) var currentIndex = 0
    @Published private(set) var durationMs: UInt64 = 0
    @Published private(set) var positionMs: UInt64 = 0
    @Published private(set) var sampleRate: UInt32 = 0
    @Published private(set) var channels: UInt16 = 0
    @Published private(set) var title = ""
    @Published private(set) var artist = ""
    @Published private(set) var album = ""
    @Published private(set) var genre = ""
    @Published private(set) var year: UInt16 = 0
    @Published private(set) var trackNumber: UInt32 = 0
    @Published private(set) var trackTotal: UInt32 = 0
    @Published private(set) var artworkImage: NSImage?
    @Published var repeatTrack = false
    @Published var volume: Double = 1 {
        didSet {
            volume = min(max(volume, 0), 1)
            worker.setVolume(Float(volume))
        }
    }

    private let worker = NativePlaybackWorker()
    private var poller: Timer?
    private var request: UInt64 = 0
    private var revision: UInt64 = 0
    private var metadataRequest: UInt64?
    private var pollPending = false
    private var handledEnd = false

    var currentURL: URL? {
        playlist.indices.contains(currentIndex) ? playlist[currentIndex] : nil
    }

    var isPlaying: Bool { state == .playing }
    var canPlay: Bool { currentURL != nil }
    var canSeek: Bool {
        guard durationMs > 0, currentURL != nil else { return false }
        switch state {
        case .playing, .paused, .starting, .ended: return true
        case .failed, .stopped: return false
        }
    }

    var stateText: String {
        switch state {
        case .stopped: "Stopped"
        case .starting: "Opening"
        case .playing: "Playing"
        case .paused: "Paused"
        case .ended: "Finished"
        case .failed: "Could not play this file"
        }
    }

    init() {}

    deinit {
        poller?.invalidate()
        worker.shutdown()
    }

    private func syncPoller() {
        let shouldPoll = (state == .starting || state == .playing)
        if shouldPoll && poller == nil {
            poller = Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
                Task { @MainActor in self?.refresh() }
            }
        } else if !shouldPoll, let timer = poller {
            timer.invalidate()
            poller = nil
        }
    }

    func load(_ urls: [URL]) {
        let files = urls.filter(\.isFileURL)
        guard !files.isEmpty else { return }
        playlist = files
        currentIndex = 0
        playCurrent()
    }

    func playCurrent() {
        guard let url = currentURL else { return }
        revision &+= 1
        handledEnd = false
        state = .starting
        durationMs = 0
        positionMs = 0
        sampleRate = 0
        channels = 0
        clearMetadata()
        syncPoller()
        request = worker.start(url, revision: revision) { [weak self] value in
            self?.apply(value)
        }
    }

    func stop() {
        revision &+= 1
        handledEnd = true
        state = .stopped
        syncPoller()
        request = worker.stop(revision: revision) { [weak self] value in
            self?.apply(value)
        }
    }

    func toggle() {
        let pause: Bool
        switch state {
        case .playing, .starting:
            pause = true
            state = .paused
        case .paused:
            pause = false
            state = sampleRate == 0 ? .starting : .playing
        default:
            playCurrent()
            return
        }
        revision &+= 1
        syncPoller()
        worker.setPaused(pause, request: request, revision: revision) { [weak self] value in
            self?.apply(value)
        }
    }

    func previous() {
        guard !playlist.isEmpty else { return }
        currentIndex = (currentIndex - 1 + playlist.count) % playlist.count
        playCurrent()
    }

    func next() {
        guard !playlist.isEmpty else { return }
        currentIndex = (currentIndex + 1) % playlist.count
        playCurrent()
    }

    func seek(to milliseconds: UInt64) {
        guard canSeek, let url = currentURL else { return }
        let target = min(milliseconds, durationMs)
        if state == .ended && target == durationMs { return }
        revision &+= 1
        handledEnd = false
        positionMs = target
        if state == .ended {
            // finish() has released the decoder and security scope. Reacquire
            // both under a fresh request, retaining the timeline during open.
            state = .starting
            syncPoller()
            request = worker.start(url, at: target, revision: revision) { [weak self] value in
                self?.apply(value)
            }
            return
        }
        worker.seek(to: target, request: request, revision: revision) { [weak self] value in
            self?.apply(value)
        }
    }

    private func refresh() {
        guard !pollPending else { return }
        pollPending = true
        worker.poll(revision: revision) { [weak self] value in
            guard let self else { return }
            self.pollPending = false
            self.apply(value)
        }
    }

    private func apply(_ value: PlaybackSnapshot) {
        guard value.request == request, value.revision == revision else { return }
        let nextState: State
        switch value.state {
        case 1: nextState = .starting
        case 2: nextState = .playing
        case 3: nextState = .paused
        case 4: nextState = .ended
        case 5: nextState = .failed(value.error)
        default: nextState = .stopped
        }
        if state != nextState { state = nextState }
        if durationMs != value.durationMs { durationMs = value.durationMs }
        if positionMs != value.positionMs { positionMs = value.positionMs }
        if sampleRate != value.sampleRate { sampleRate = value.sampleRate }
        if channels != value.channels { channels = value.channels }
        if metadataRequest != value.request, let metadata = value.metadata {
            title = metadata.title
            artist = metadata.artist
            album = metadata.album
            genre = metadata.genre
            year = metadata.year
            trackNumber = metadata.trackNumber
            trackTotal = metadata.trackTotal
            artworkImage = metadata.artworkImage.map {
                NSImage(cgImage: $0, size: NSSize(width: $0.width, height: $0.height))
            }
            metadataRequest = value.request
        }

        if state == .ended && !handledEnd {
            handledEnd = true
            if repeatTrack { playCurrent() }
            else if currentIndex + 1 < playlist.count {
                currentIndex += 1
                playCurrent()
            } else {
                worker.finish(request: request)
            }
        }
        syncPoller()
    }

    private func clearMetadata() {
        metadataRequest = nil
        title = ""
        artist = ""
        album = ""
        genre = ""
        year = 0
        trackNumber = 0
        trackTotal = 0
        artworkImage = nil
    }
}
