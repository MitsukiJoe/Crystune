import Foundation

private final class FakePlayer: @unchecked Sendable {
    let lock = NSLock()
    var request: UInt64 = 0
    var state: Int32 = 0
    var paused = false
    var position: UInt64 = 0
    var hasDecoder = false

    func withLock<T>(_ operation: () -> T) -> T {
        lock.lock()
        defer { lock.unlock() }
        return operation()
    }
}

private final class TestObservations: @unchecked Sendable {
    let lock = NSLock()
    let openGate = DispatchSemaphore(value: 0)
    var opened: [String] = []
    var destroyed = 0
    var heavyWorkOnMain = false
    var seekCompleted = false
    var pauseApplied = false
    private var finished = 0
    private var starts: [UInt64] = []
    private var releasedSeeks = 0

    func observe(start: UInt64? = nil, ended: Bool = false, releasedSeek: Bool = false) {
        lock.lock()
        defer { lock.unlock() }
        if let start { starts.append(start) }
        if ended { finished += 1 }
        if releasedSeek { releasedSeeks += 1 }
    }

    func playback() -> (finished: Int, starts: [UInt64], releasedSeeks: Int) {
        lock.lock()
        defer { lock.unlock() }
        return (finished, starts, releasedSeeks)
    }

    func record(_ path: String? = nil) {
        lock.lock()
        heavyWorkOnMain = heavyWorkOnMain || Thread.isMainThread
        if let path { opened.append(path) }
        lock.unlock()
    }

    func values() -> ([String], Int, Bool) {
        lock.lock()
        defer { lock.unlock() }
        return (opened, destroyed, heavyWorkOnMain)
    }

    func controlsCompleted() -> Bool {
        lock.lock()
        defer { lock.unlock() }
        return seekCompleted && pauseApplied
    }
}

private let observations = TestObservations()

private func player(_ pointer: OpaquePointer?) -> FakePlayer {
    Unmanaged<FakePlayer>.fromOpaque(UnsafeRawPointer(pointer!)).takeUnretainedValue()
}

func native_audio_player_create() -> OpaquePointer? {
    OpaquePointer(Unmanaged.passRetained(FakePlayer()).toOpaque())
}

func native_audio_player_cancel_pending(_ pointer: OpaquePointer?) -> UInt64 {
    let p = player(pointer)
    return p.withLock {
        p.request &+= 1
        p.paused = false
        return p.request
    }
}

func native_audio_player_current_request(_ pointer: OpaquePointer?) -> UInt64 {
    let p = player(pointer)
    return p.withLock { p.request }
}

func native_audio_player_start_for_request(_ pointer: OpaquePointer?, _ path: UnsafePointer<CChar>,
                                           _ request: UInt64) -> Int32 {
    native_audio_player_start_at_for_request(pointer, path, 0, request)
}

func native_audio_player_start_at_for_request(_ pointer: OpaquePointer?, _ path: UnsafePointer<CChar>,
                                              _ position: UInt64, _ request: UInt64) -> Int32 {
    let name = URL(fileURLWithPath: String(cString: path)).lastPathComponent
    observations.record(name)
    if name.hasPrefix("slow") { _ = observations.openGate.wait(timeout: .now() + 5) }
    let p = player(pointer)
    return p.withLock {
        guard p.request == request else { return -7 }
        p.hasDecoder = true
        observations.observe(start: position)
        p.state = p.paused ? 3 : 2
        p.position = position
        return 0
    }
}

func native_audio_player_stop(_ pointer: OpaquePointer?) {
    observations.record()
    let p = player(pointer)
    p.withLock {
        if p.state == 4 && p.hasDecoder { observations.observe(ended: true) }
        p.hasDecoder = false
        if p.state != 4 { p.state = 0 }
    }
}

func native_audio_player_request_paused(_ pointer: OpaquePointer?, _ request: UInt64,
                                       _ value: Int32) {
    let p = player(pointer)
    p.withLock { if p.request == request { p.paused = value != 0 } }
}

func native_audio_player_apply_requested_pause(_ pointer: OpaquePointer?) -> Int32 {
    observations.record()
    let p = player(pointer)
    let result: Int32 = p.withLock {
        p.state = p.paused ? 3 : 2
        return 0
    }
    observations.lock.lock()
    observations.pauseApplied = true
    observations.lock.unlock()
    return result
}

func native_audio_player_seek_for_request(_ pointer: OpaquePointer?, _ position: UInt64,
                                          _ request: UInt64) -> Int32 {
    observations.record()
    Thread.sleep(forTimeInterval: 0.05)
    let p = player(pointer)
    let result: Int32 = p.withLock {
        guard p.request == request else { return -7 }
        guard p.hasDecoder else {
            observations.observe(releasedSeek: true)
            return -1
        }
        p.position = position
        p.state = position == 1000 ? 4 : (p.paused ? 3 : 2)
        return 0
    }
    observations.lock.lock()
    observations.seekCompleted = result == 0
    observations.lock.unlock()
    return result
}

func native_audio_player_set_volume(_ pointer: OpaquePointer?, _ volume: Float) {}
func native_audio_player_state(_ pointer: OpaquePointer?) -> Int32 {
    let p = player(pointer)
    return p.withLock { p.state }
}
func native_audio_player_last_error(_ pointer: OpaquePointer?) -> Int32 { 0 }
func native_audio_player_duration_ms(_ pointer: OpaquePointer?) -> UInt64 { 1000 }
func native_audio_player_position_ms(_ pointer: OpaquePointer?) -> UInt64 {
    let p = player(pointer)
    return p.withLock { p.position }
}
func native_audio_player_sample_rate(_ pointer: OpaquePointer?) -> UInt32 { 44100 }
func native_audio_player_channels(_ pointer: OpaquePointer?) -> UInt16 { 2 }
func native_audio_player_title(_ pointer: OpaquePointer?) -> UnsafePointer<CChar>? { nil }
func native_audio_player_artist(_ pointer: OpaquePointer?) -> UnsafePointer<CChar>? { nil }
func native_audio_player_album(_ pointer: OpaquePointer?) -> UnsafePointer<CChar>? { nil }
func native_audio_player_genre(_ pointer: OpaquePointer?) -> UnsafePointer<CChar>? { nil }
func native_audio_player_year(_ pointer: OpaquePointer?) -> UInt16 { 0 }
func native_audio_player_track_number(_ pointer: OpaquePointer?) -> UInt32 { 0 }
func native_audio_player_track_total(_ pointer: OpaquePointer?) -> UInt32 { 0 }
func native_audio_player_artwork_size(_ pointer: OpaquePointer?) -> UInt64 { 0 }
func native_audio_player_artwork_copy(_ pointer: OpaquePointer?, _ out: UnsafeMutablePointer<UInt8>?,
                                    _ capacity: UInt64) -> Int64 { 0 }
func native_audio_player_destroy(_ pointer: OpaquePointer?) {
    observations.record()
    observations.lock.lock()
    observations.destroyed += 1
    observations.lock.unlock()
    Unmanaged<FakePlayer>.fromOpaque(UnsafeRawPointer(pointer!)).release()
}

@main
struct PlaybackControllerTest {
    static func require(_ condition: Bool, _ message: String) {
        if !condition { fatalError(message) }
    }

    @MainActor
    static func waitUntil(_ condition: @MainActor () -> Bool) async {
        for _ in 0..<300 {
            if condition() { return }
            try? await Task.sleep(nanoseconds: 10_000_000)
        }
        fatalError("Timed out waiting for playback control")
    }

    @MainActor
    static func main() async {
        var controller: PlaybackController? = PlaybackController()
        let began = Date()
        controller!.load([URL(fileURLWithPath: "/tmp/slow-first.wav")])
        require(Date().timeIntervalSince(began) < 0.5, "load blocked the main actor")
        require(controller!.state == .starting, "load did not update UI immediately")
        await waitUntil { observations.values().0.count == 1 }
        controller!.toggle()
        require(controller!.state == .paused, "pause intent did not update UI immediately")
        controller!.load([URL(fileURLWithPath: "/tmp/obsolete.wav"),
                          URL(fileURLWithPath: "/tmp/latest.wav")])
        controller!.next()
        observations.openGate.signal()
        await waitUntil { controller!.state == .playing }
        require(observations.values().0 == ["slow-first.wav", "latest.wav"],
                "queued obsolete track was opened")
        controller!.seek(to: 700)
        require(controller!.positionMs == 700, "seek did not update UI immediately")
        controller!.toggle()
        await waitUntil {
            observations.controlsCompleted() && controller!.state == .paused &&
                controller!.positionMs == 700
        }
        try? await Task.sleep(nanoseconds: 150_000_000)
        require(controller!.state == .paused, "stale completion overwrote pause intent")
        controller!.toggle()
        controller!.seek(to: 1000)
        await waitUntil { controller!.state == .ended && observations.playback().finished == 1 }
        require(controller!.canSeek, "the ended timeline must remain interactive")
        controller!.seek(to: UInt64.max)
        require(controller!.state == .ended && controller!.positionMs == 1000,
                "dragging to the end reopened an already finished track")
        controller!.seek(to: 350)
        require(controller!.positionMs == 350, "ended seek did not update the timeline")
        await waitUntil { controller!.state == .playing || controller!.state == .failed(-1) }
        require(observations.playback().releasedSeeks == 0, "seek used a released decoder")
        require(controller!.state == .playing && controller!.positionMs == 350,
                "ended track did not restart at the requested position")
        require(observations.playback().starts == [0, 350], "audio restarted at the wrong position")
        require(observations.values().0.last == "latest.wav", "seek reopened another track")
        controller!.seek(to: 1000)
        await waitUntil { controller!.state == .ended && observations.playback().finished == 2 }
        controller!.seek(to: 200)
        controller!.seek(to: 400)
        controller!.seek(to: 650)
        await waitUntil { controller!.state == .playing && controller!.positionMs == 650 }
        require(observations.playback().starts == [0, 350, 200],
                "dragging during reopen started multiple decoders")
        controller!.stop()
        require(controller!.state == .stopped && !controller!.canSeek,
                "stop did not disable seeking immediately")
        controller!.seek(to: 300)
        require(controller!.state == .stopped, "seek restarted a stopped track")
        controller = nil
        await waitUntil { observations.values().1 == 1 }
        require(observations.playback().releasedSeeks == 0, "seek used a released decoder")

        controller = PlaybackController()
        let isReleased = { [weak controller] in controller == nil }
        let nextOpen = observations.values().0.count + 1
        controller!.load([URL(fileURLWithPath: "/tmp/slow-shutdown.wav")])
        await waitUntil { observations.values().0.count == nextOpen }
        controller = nil
        require(isReleased(), "background operation retained the controller")
        observations.openGate.signal()
        await waitUntil { observations.values().1 == 2 }
        require(!observations.values().2, "blocking native work ran on the main thread")
        print("playback controller responsiveness passed")
    }
}
