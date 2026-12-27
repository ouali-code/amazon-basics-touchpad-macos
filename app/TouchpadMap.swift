import SwiftUI

private func reflection(from top: Double, to bottom: Double) -> LinearGradient {
    LinearGradient(
        colors: [.white.opacity(top), .white.opacity(bottom)],
        startPoint: .top, endPoint: .bottom)
}

struct TouchpadMap: View {
    let shown: Gesture?
    private let advice = text(
        "Clique sur un bord ou un coin pour choisir son action.",
        "Click an edge or a corner to choose what it does.")

    var body: some View {
        ZStack {
            plate
            if let shown {
                FingerDemo(gesture: shown).id(shown.id).transition(.opacity)
            } else {
                Text(advice)
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .multilineTextAlignment(.center)
                    .frame(width: 150)
            }
            zones
        }
        .aspectRatio(155.8 / 115.2, contentMode: .fit)
        .animation(.easeOut(duration: 0.15), value: shown?.id)
    }

    private var plate: some View {
        RoundedRectangle(cornerRadius: 18, style: .continuous)
            .fill(.quaternary.opacity(0.5))
            .strokeBorder(reflection(from: 0.35, to: 0.06))
    }

    private var zones: some View {
        VStack {
            HStack {
                Zone(text("Coin haut gauche", "Top left corner"), "cornerLeft", Choice.corner)
                Spacer()
                Zone(text("Coin haut droit", "Top right corner"), "cornerRight", Choice.corner)
            }
            Spacer()
            HStack {
                Zone(text("Bord gauche", "Left edge"), "edgeLeft", Choice.edge, height: 74)
                Spacer()
                Zone(text("Bord droit", "Right edge"), "edgeRight", Choice.edge, height: 74)
            }
            Spacer()
            HStack {
                Zone(
                    text("2 doigts depuis le bord gauche", "2 fingers from the left edge"),
                    "slideLeft", Choice.slide, showsArrow: true)
                Spacer()
            }
        }
        .padding(8)
    }
}

private struct Zone: View {
    let name: String
    let choices: [Choice]
    let height: Double
    let showsArrow: Bool
    @AppStorage private var selected: String
    @State private var isHovered = false

    init(
        _ name: String, _ key: String, _ choices: [Choice],
        height: Double = 34, showsArrow: Bool = false
    ) {
        self.name = name
        self.choices = choices
        self.height = height
        self.showsArrow = showsArrow
        _selected = AppStorage(wrappedValue: firstChoices[key]!, key, store: store)
    }

    private var current: Choice {
        choices.first { $0.id == selected } ?? choices[0]
    }

    var body: some View {
        Menu {
            Picker(name, selection: $selected) {
                ForEach(choices) { Label($0.title, systemImage: $0.icon).tag($0.id) }
            }
            .pickerStyle(.inline)
        } label: {
            HStack(spacing: 5) {
                Image(systemName: current.icon)
                if showsArrow {
                    Image(systemName: "arrow.right")
                        .font(.caption2.weight(.bold))
                        .foregroundStyle(.secondary)
                }
            }
            .frame(width: showsArrow ? 52 : 34, height: height)
            .glass(isHovered: isHovered)
            .contentShape(.rect)
        }
        .buttonStyle(.plain)
        .menuIndicator(.hidden)
        .onHover { isHovered = $0 }
        .help("\(name) : \(current.title)")
        .accessibilityLabel(name)
        .accessibilityValue(current.title)
    }
}

private struct FingerDemo: View {
    let gesture: Gesture
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    private let duration = 1.6

    var body: some View {
        TimelineView(.animation(paused: reduceMotion)) { timeline in
            let progress = reduceMotion ? 0.5 : progress(at: timeline.date)
            GeometryReader { area in
                ForEach(0..<gesture.fingers, id: \.self) { finger in
                    Circle()
                        .fill(.tint)
                        .frame(width: 22, height: 22)
                        .scaleEffect(pressure(progress))
                        .opacity(pressure(progress))
                        .position(position(of: finger, at: progress, in: area.size))
                }
            }
        }
        .allowsHitTesting(false)
        .accessibilityHidden(true)
    }

    private func progress(at date: Date) -> Double {
        let time = date.timeIntervalSinceReferenceDate
        return time.truncatingRemainder(dividingBy: duration) / duration
    }

    private func pressure(_ progress: Double) -> Double {
        switch gesture.motion {
        case .tap: bump(progress, around: 0.5, width: 0.22)
        case .doubleTap:
            max(
                bump(progress, around: 0.35, width: 0.12),
                bump(progress, around: 0.62, width: 0.12))
        default: min(1, progress * 8, (1 - progress) * 5)
        }
    }

    private func bump(_ progress: Double, around center: Double, width: Double) -> Double {
        max(0.25, 1 - pow(abs(progress - center) / width, 3))
    }

    private func position(of finger: Int, at progress: Double, in size: CGSize) -> CGPoint {
        let column = Double(finger) - Double(gesture.fingers - 1) / 2
        let arch = gesture.fingers > 2 && (finger == 0 || finger == gesture.fingers - 1) ? 9.0 : 0
        var x = size.width / 2 + column * 30
        var y = size.height / 2 + arch
        let eased = progress * progress * (3 - 2 * progress)

        switch gesture.motion {
        case .tap, .doubleTap: break
        case .spread: x += column * 60 * eased
        case .pinch: x += column * 34 * (1 - eased)
        case let .slide(dx, dy):
            x += dx * (eased - 0.5) * 76
            y += dy * (eased - 0.5) * 60
        case .fromRightEdge: x += size.width / 2 - 34 - eased * 110
        }
        return CGPoint(x: x, y: y)
    }
}

private extension View {
    @ViewBuilder func glass(isHovered: Bool) -> some View {
        let shape = RoundedRectangle(cornerRadius: 11, style: .continuous)
        if #available(macOS 26, *) {
            glassEffect(.regular.interactive(), in: shape)
        } else {
            background(.regularMaterial, in: shape)
                .overlay(shape.fill(.white.opacity(isHovered ? 0.12 : 0)))
                .overlay(shape.strokeBorder(reflection(from: 0.5, to: 0.08)))
                .shadow(color: .black.opacity(0.18), radius: 5, y: 2)
        }
    }
}
