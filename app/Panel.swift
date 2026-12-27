import ServiceManagement
import SwiftUI

private let launchpad = "/System/Applications/Launchpad.app"
private let privacySettings =
    "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"
private let settingsChanged = NotificationCenter.default.publisher(
    for: UserDefaults.didChangeNotification, object: store)

struct Panel: View {
    @AppStorage("status", store: store) private var status = ""
    @AppStorage("paused", store: store) private var paused = false
    @AppStorage("cornerApp", store: store) private var cornerApp = launchpad
    @AppStorage("cornerLeft", store: store) private var cornerLeft = firstChoices["cornerLeft"]!
    @AppStorage("cornerRight", store: store) private var cornerRight = firstChoices["cornerRight"]!
    @AppStorage("slideLeft", store: store) private var slideLeft = firstChoices["slideLeft"]!
    @State private var fingers = 2
    @State private var hovered: Gesture?
    @State private var opensAtLogin = SMAppService.mainApp.status == .enabled

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            header
            TouchpadMap(shown: hovered)
            if [cornerLeft, cornerRight, slideLeft].contains("open-app") { appChoice }
            gestures
            Divider()
            SpeedRow(title: text("Pointeur", "Pointer"), key: "pointer")
            SpeedRow(title: text("Défilement", "Scrolling"), key: "scroll")
            Divider()
            footer
        }
        .padding(16)
        .frame(width: 330)
        .onReceive(settingsChanged) { _ in tellTouchpad() }
        .onChange(of: opensAtLogin) { _, wanted in
            try? wanted ? SMAppService.mainApp.register() : SMAppService.mainApp.unregister()
            opensAtLogin = SMAppService.mainApp.status == .enabled
        }
    }

    private var header: some View {
        HStack {
            VStack(alignment: .leading, spacing: 1) {
                Text("PadGlisse").font(.headline)
                Text(statusText)
                    .font(.caption)
                    .foregroundStyle(status == "running" ? .secondary : .primary)
            }
            Spacer()
            if status == "permission" {
                Button(text("Autoriser…", "Allow…"), action: openPrivacySettings)
            } else {
                Button(paused ? text("Relancer", "Resume") : text("Pause", "Pause")) {
                    paused.toggle()
                }
            }
        }
    }

    private var statusText: String {
        switch status {
        case "running": text("Actif", "Running")
        case "paused": text("En pause : simple souris", "Paused: plain mouse")
        case "unplugged": text("Touchpad débranché", "Touchpad unplugged")
        case "permission":
            text("Autorisation Accessibilité manquante", "Accessibility permission missing")
        default:
            text("Le programme du touchpad est arrêté", "The touchpad program is not running")
        }
    }

    private var appChoice: some View {
        HStack {
            Text(text("App à ouvrir", "App to open"))
            Spacer()
            Button(FileManager.default.displayName(atPath: cornerApp), action: chooseApp)
        }
    }

    private var gestures: some View {
        VStack(alignment: .leading, spacing: 10) {
            Picker(text("Nombre de doigts", "Number of fingers"), selection: $fingers) {
                Text(text("1 et 2 doigts", "1 and 2 fingers")).tag(2)
                Text(text("3 doigts", "3 fingers")).tag(3)
                Text(text("4 doigts", "4 fingers")).tag(4)
            }
            .pickerStyle(.segmented)
            .labelsHidden()

            VStack(spacing: 8) {
                ForEach(Gesture.all.filter { max($0.fingers, 2) == fingers }) { gesture in
                    GestureRow(gesture: gesture)
                        .onHover { isInside in
                            if isInside {
                                hovered = gesture
                            } else if hovered?.id == gesture.id {
                                hovered = nil
                            }
                        }
                }
            }
        }
    }

    private var footer: some View {
        HStack {
            Toggle(text("Ouvrir au démarrage", "Open at login"), isOn: $opensAtLogin)
            Spacer()
            Button(text("Quitter", "Quit")) { NSApp.terminate(nil) }
        }
    }

    private func openPrivacySettings() {
        NSWorkspace.shared.open(URL(string: privacySettings)!)
    }

    private func chooseApp() {
        let panel = NSOpenPanel()
        panel.directoryURL = URL(fileURLWithPath: "/Applications")
        panel.allowedContentTypes = [.application]
        NSApp.activate()
        guard panel.runModal() == .OK, let url = panel.url else { return }
        cornerApp = url.path
        tellTouchpad()
    }
}

private struct GestureRow: View {
    let gesture: Gesture
    @AppStorage private var isOn: Bool
    @AppStorage("threeFingerDrag", store: store) private var dragReplacesSwipes = false

    init(gesture: Gesture) {
        self.gesture = gesture
        _isOn = AppStorage(wrappedValue: gesture.isOnAtFirst, gesture.id, store: store)
    }

    private var isReplaced: Bool {
        dragReplacesSwipes && gesture.id == "desktops"
    }

    var body: some View {
        Toggle(isOn: $isOn) {
            VStack(alignment: .leading, spacing: 0) {
                Text(gesture.title)
                Text(gesture.detail).font(.caption).foregroundStyle(.secondary)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .toggleStyle(.switch)
        .controlSize(.mini)
        .contentShape(.rect)
        .disabled(isReplaced)
    }
}

private struct SpeedRow: View {
    let title: String
    @AppStorage private var speed: Double

    init(title: String, key: String) {
        self.title = title
        _speed = AppStorage(wrappedValue: 1, key, store: store)
    }

    var body: some View {
        HStack {
            Text(title).frame(width: 80, alignment: .leading)
            Slider(value: $speed, in: 0.5...3).accessibilityLabel(title)
            Text(speed, format: .number.precision(.fractionLength(1)))
                .monospacedDigit()
                .frame(width: 28, alignment: .trailing)
        }
    }
}
