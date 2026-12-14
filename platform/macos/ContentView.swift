import AppKit
import Foundation
import SwiftUI
import UniformTypeIdentifiers

private enum CrystuneFont {
    static func ui(_ size: CGFloat, weight: Font.Weight = .regular) -> Font {
        let name: String
        switch weight {
        case .bold, .heavy, .black, .semibold:
            name = "PingFangSC-Semibold"
        case .medium:
            name = "PingFangSC-Medium"
        default:
            name = "PingFangSC-Regular"
        }
        return .custom(name, size: size)
    }
}

struct ContentView: View {
    @StateObject private var player = PlaybackController()
    @State private var choosingFile = false
    @State private var scrubbing = false
    @State private var scrubValue = 0.0

    var body: some View {
        ZStack {
            LinearGradient(colors: [Color(red: 0.06, green: 0.07, blue: 0.13),
                                    Color(red: 0.18, green: 0.11, blue: 0.27)],
                           startPoint: .topLeading, endPoint: .bottomTrailing)
            Circle().fill(.purple.opacity(0.35)).frame(width: 390).blur(radius: 2)
                .offset(x: -250, y: -210)
            Circle().fill(.pink.opacity(0.22)).frame(width: 340).blur(radius: 6)
                .offset(x: 250, y: 210)

            VStack(spacing: 0) {
                header
                trackInfo.padding(.top, 36)
                timeline.padding(.top, 36)
                controls.padding(.top, 20)
                footer.padding(.top, 24)
            }
            .padding(24)
            .background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: 28, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 28, style: .continuous)
                .stroke(.white.opacity(0.12), lineWidth: 1))
            .padding(18)
        }
        .frame(width: 620, height: 430)
        .preferredColorScheme(.dark)
        .fileImporter(isPresented: $choosingFile,
                      allowedContentTypes: [.audio, .mpeg4Movie],
                      allowsMultipleSelection: true) { result in
            if case .success(let urls) = result { player.load(urls) }
        }
        .dropDestination(for: URL.self) { urls, _ in
            player.load(urls)
            return !urls.isEmpty
        }
        .onChange(of: player.positionMs) { value in
            if !scrubbing { scrubValue = Double(value) }
        }
        .onMoveCommand { direction in
            switch direction {
            case .left:
                player.seek(to: player.positionMs > 5_000 ? player.positionMs - 5_000 : 0)
            case .right:
                player.seek(to: min(player.durationMs, player.positionMs + 5_000))
            default: break
            }
        }
    }

    private var header: some View {
        HStack {
            Circle().fill(Color(red: 0.62, green: 0.52, blue: 1)).frame(width: 13, height: 13)
            Text("Crystune").font(CrystuneFont.ui(17, weight: .bold))
            Spacer()
            Button("Open") { choosingFile = true }
                .buttonStyle(.bordered)
                .controlSize(.large)
                .keyboardShortcut("o", modifiers: .command)
        }
    }

    private var trackInfo: some View {
        HStack(spacing: 22) {
            artwork
            .frame(width: 92, height: 92)
            .clipShape(RoundedRectangle(cornerRadius: 24, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 24, style: .continuous)
                .stroke(.white.opacity(0.16), lineWidth: 1))
            .shadow(color: .black.opacity(0.25), radius: 16, y: 8)

            VStack(alignment: .leading, spacing: 8) {
                Text(trackTitle)
                    .font(CrystuneFont.ui(25, weight: .bold))
                    .lineLimit(1)
                Text(detailText).font(CrystuneFont.ui(13)).foregroundStyle(.secondary).lineLimit(1)
                Text(statusText).font(CrystuneFont.ui(11)).foregroundStyle(.secondary).lineLimit(1)
            }
            Spacer(minLength: 0)
        }
    }

    @ViewBuilder
    private var artwork: some View {
        if let image = player.artworkImage {
            Image(nsImage: image)
                .resizable()
                .scaledToFill()
        } else {
            ZStack {
                LinearGradient(colors: [.purple, .pink], startPoint: .topLeading,
                               endPoint: .bottomTrailing)
                Image(systemName: "music.note").font(.system(size: 43, weight: .medium))
            }
        }
    }

    private var timeline: some View {
        VStack(spacing: 7) {
            Slider(value: $scrubValue,
                   in: 0...max(Double(player.durationMs), 1),
                   onEditingChanged: { editing in
                       scrubbing = editing
                       if !editing {
                           let clamped = scrubValue.isFinite
                               ? min(max(scrubValue, 0), Double(player.durationMs))
                               : 0
                           player.seek(to: UInt64(clamped))
                       }
                   })
                .disabled(!player.canSeek)
                .tint(Color(red: 0.58, green: 0.47, blue: 1))
            HStack {
                Text(time(player.positionMs))
                Spacer()
                Text(time(player.durationMs))
            }
            .font(.caption.monospacedDigit())
            .foregroundStyle(.secondary)
        }
    }

    private var playbackButtonShape: ButtonBorderShape {
        // Keep the native prominent button on macOS 13, before the circle shape was added.
        if #available(macOS 14.0, *) {
            return .circle
        }
        return .automatic
    }

    private var controls: some View {
        HStack(spacing: 22) {
            Button(action: player.previous) { Image(systemName: "backward.end.fill") }
                .buttonStyle(CircleButtonStyle())
            Button(action: player.toggle) {
                Image(systemName: player.isPlaying ? "pause.fill" : "play.fill")
                    .font(.system(size: 25, weight: .bold))
                    .frame(width: 42, height: 42)
            }
            .buttonStyle(.borderedProminent)
            .buttonBorderShape(playbackButtonShape)
            .tint(Color(red: 0.48, green: 0.38, blue: 1))
            .controlSize(.large)
            .keyboardShortcut(.space, modifiers: [])
            .disabled(!player.canPlay)
            Button(action: player.next) { Image(systemName: "forward.end.fill") }
                .buttonStyle(CircleButtonStyle())
            Spacer().frame(width: 18)
            Button { player.repeatTrack.toggle() } label: {
                Image(systemName: "repeat.1")
                    .foregroundStyle(player.repeatTrack ? .purple : .secondary)
            }
            .buttonStyle(.plain)
        }
    }

    private var footer: some View {
        HStack(spacing: 12) {
            Text("Space  play/pause   ←/→  seek")
                .font(CrystuneFont.ui(11)).foregroundStyle(.secondary)
            Spacer()
            Image(systemName: player.volume == 0 ? "speaker.slash.fill" : "speaker.wave.2.fill")
                .foregroundStyle(.secondary)
            Slider(value: $player.volume, in: 0...1).frame(width: 120)
        }
        .padding(.horizontal, 15).frame(height: 38)
        .background(.white.opacity(0.07), in: Capsule())
    }

    private var detailText: String {
        guard let url = player.currentURL else { return "Open a file or drag a playlist into the window" }
        var metadata: [String] = []
        if !player.artist.isEmpty { metadata.append(player.artist) }
        if !player.album.isEmpty { metadata.append(player.album) }
        if player.year > 0 { metadata.append(String(player.year)) }
        if !metadata.isEmpty { return metadata.joined(separator: "  ·  ") }
        return url.pathExtension.uppercased()
    }

    private var trackTitle: String {
        if !player.title.isEmpty { return player.title }
        return player.currentURL?.deletingPathExtension().lastPathComponent ?? "Drop music here"
    }

    private var statusText: String {
        guard let url = player.currentURL else { return player.stateText }
        var parts = [player.stateText, url.pathExtension.uppercased()]
        if player.sampleRate > 0 { parts.append(String(format: "%.1f kHz", Double(player.sampleRate) / 1000)) }
        if player.channels > 0 { parts.append("\(player.channels) ch") }
        if player.playlist.count > 1 { parts.append("\(player.currentIndex + 1) / \(player.playlist.count)") }
        return parts.filter { !$0.isEmpty }.joined(separator: "  ·  ")
    }

    private func time(_ milliseconds: UInt64) -> String {
        let seconds = milliseconds / 1000
        return String(format: "%llu:%02llu", seconds / 60, seconds % 60)
    }
}

private struct CircleButtonStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 17, weight: .semibold))
            .frame(width: 44, height: 44)
            .background(.white.opacity(configuration.isPressed ? 0.17 : 0.1), in: Circle())
            .overlay(Circle().stroke(.white.opacity(0.1)))
            .scaleEffect(configuration.isPressed ? 0.96 : 1)
    }
}

#Preview { ContentView() }
