// PadGlisse: menu bar app that changes the settings of the trackpad program while it runs.
// A separate process: if it stops or is rebuilt, the trackpad and its permission are not affected.
// SPDX-License-Identifier: MIT
import ServiceManagement
import SwiftUI

let store = UserDefaults(suiteName: "local.amazon-touchpad")!
let french = Locale.preferredLanguages.first?.hasPrefix("fr") ?? false
func L(_ fr: String, _ en: String) -> String { french ? fr : en }

func notifyTrackpad() {
    store.synchronize()
    DistributedNotificationCenter.default().postNotificationName(.init("local.amazon-touchpad.changed"), object: nil, deliverImmediately: true)
}

@main
struct SettingsApp: App {
    @AppStorage("paused", store: store) private var paused = false

    var body: some Scene {
        MenuBarExtra { Panel() } label: {
            Image(systemName: paused ? "hand.raised.slash" : "hand.draw").accessibilityLabel("PadGlisse")
        }
        .menuBarExtraStyle(.window)
    }
}

struct Panel: View {
    @AppStorage("status", store: store) private var status = ""
    @AppStorage("paused", store: store) private var paused = false
    @AppStorage("threeFingerDrag", store: store) private var threeDrag = false
    @AppStorage("cornerApp", store: store) private var cornerApp = "/System/Applications/Launchpad.app"
    @State private var atLogin = SMAppService.mainApp.status == .enabled

    private let edges = [("volume", L("Volume", "Volume")), ("brightness", L("Luminosité", "Brightness")), ("none", L("Rien", "Nothing"))]
    private let corners = [("open-app", L("Ouvrir une app", "Open an app")), ("mute", L("Couper le son", "Mute")),
                           ("screenshot", L("Capture d’écran", "Screenshot")), ("minimize", L("Réduire la fenêtre", "Minimize window")), ("none", L("Clic normal", "Normal click"))]

    private let slides = [("spotlight", L("Recherche Spotlight", "Spotlight search")), ("control-center", L("Centre de contrôle", "Control Center")),
                          ("open-app", L("Ouvrir une app", "Open an app")), ("none", L("Rien", "Nothing"))]

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                VStack(alignment: .leading) {
                    Text("PadGlisse").font(.headline)
                    Text(statusText).font(.caption).foregroundStyle(.secondary)
                }
                Spacer()
                if status == "permission" {
                    Button(L("Autoriser…", "Allow…")) { NSWorkspace.shared.open(URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility")!) }
                } else {
                    Button(paused ? L("Relancer", "Resume") : L("Pause", "Pause")) { paused.toggle() }
                }
            }
            Divider()
            SpeedRow(title: L("Pointeur", "Pointer"), key: "pointer")
            SpeedRow(title: L("Défilement", "Scrolling"), key: "scroll")
            Divider()
            VStack(alignment: .leading, spacing: 6) {
                GestureRow(L("Toucher pour cliquer", "Tap to click"), key: "tap")
                GestureRow(L("Zoom à 2 doigts", "2-finger zoom"), key: "zoom")
                GestureRow(L("Double toucher à 2 doigts : zoom", "2-finger double tap: zoom"), key: "smartZoom")
                GestureRow(L("2 doigts depuis le bord droit : notifications", "2 fingers from the right edge: notifications"), key: "notifications")
                GestureRow(L("3 doigts : déplacer fenêtres et texte", "3 fingers: drag windows and text"), key: "threeFingerDrag", initial: false)
                GestureRow(L("3 doigts ← → : bureaux", "3 fingers ← →: desktops"), key: "desktops").disabled(threeDrag)
                GestureRow(L("3 doigts ↑ ↓, 4 doigts ↑ : fenêtres", "3 fingers ↑ ↓, 4 fingers ↑: windows"), key: "overview")
                GestureRow(L("Toucher à 3 doigts : clic du milieu", "3-finger tap: middle click"), key: "middleClick")
                GestureRow(L("4 doigts ← → : onglets", "4 fingers ← →: tabs"), key: "tabs")
                GestureRow(L("4 doigts ↓ : réduire la fenêtre", "4 fingers ↓: minimize window"), key: "minimize")
                GestureRow(L("Pincer à 4 doigts : apps et bureau", "4-finger pinch: apps and desktop"), key: "apps")
                GestureRow(L("Toucher à 4 doigts : capture", "4-finger tap: screenshot"), key: "screenshot")
            }
            Divider()
            ChoiceRow(title: L("Bord gauche", "Left edge"), key: "edgeLeft", initial: "brightness", choices: edges)
            ChoiceRow(title: L("Bord droit", "Right edge"), key: "edgeRight", initial: "volume", choices: edges)
            ChoiceRow(title: L("2 doigts, bord gauche", "2 fingers, left edge"), key: "slideLeft", initial: "spotlight", choices: slides)
            ChoiceRow(title: L("Coin haut gauche", "Top left corner"), key: "cornerLeft", initial: "open-app", choices: corners)
            ChoiceRow(title: L("Coin haut droit", "Top right corner"), key: "cornerRight", initial: "mute", choices: corners)
            HStack {
                Text(L("App à ouvrir", "App to open"))
                Spacer()
                Button(FileManager.default.displayName(atPath: cornerApp)) { chooseApp() }
            }
            Divider()
            HStack {
                Toggle(L("Ouvrir au démarrage", "Open at login"), isOn: $atLogin)
                Spacer()
                Button(L("Quitter", "Quit")) { NSApp.terminate(nil) }
            }
        }
        .padding(14)
        .frame(width: 340)
        .onReceive(NotificationCenter.default.publisher(for: UserDefaults.didChangeNotification, object: store)) { _ in notifyTrackpad() }
        .onChange(of: atLogin) { _, wanted in
            try? wanted ? SMAppService.mainApp.register() : SMAppService.mainApp.unregister()
            atLogin = SMAppService.mainApp.status == .enabled    // show what macOS really did
        }
    }

    private var statusText: String {
        switch status {
        case "running": L("Actif", "Running")
        case "paused": L("En pause : simple souris", "Paused: plain mouse")
        case "unplugged": L("Trackpad débranché", "Trackpad unplugged")
        case "permission": L("Autorisation Accessibilité manquante", "Accessibility permission missing")
        default: L("Le programme du trackpad est arrêté", "The trackpad program is not running")
        }
    }

    private func chooseApp() {
        let panel = NSOpenPanel()
        panel.directoryURL = URL(fileURLWithPath: "/Applications")
        panel.allowedContentTypes = [.application]
        NSApp.activate()
        if panel.runModal() == .OK, let url = panel.url {
            cornerApp = url.path
            notifyTrackpad()                                      // the menu may have closed behind the dialog
        }
    }
}

struct SpeedRow: View {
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
            Text(speed, format: .number.precision(.fractionLength(2))).monospacedDigit()
        }
    }
}

struct GestureRow: View {
    let title: String
    @AppStorage private var on: Bool

    init(_ title: String, key: String, initial: Bool = true) {
        self.title = title
        _on = AppStorage(wrappedValue: initial, key, store: store)
    }

    var body: some View { Toggle(title, isOn: $on) }
}

struct ChoiceRow: View {
    let title: String
    let choices: [(String, String)]
    @AppStorage private var choice: String

    init(title: String, key: String, initial: String, choices: [(String, String)]) {
        self.title = title
        self.choices = choices
        _choice = AppStorage(wrappedValue: initial, key, store: store)
    }

    var body: some View {
        HStack {
            Text(title)
            Spacer()
            Picker(title, selection: $choice) { ForEach(choices, id: \.0) { Text($0.1).tag($0.0) } }.labelsHidden().fixedSize()
        }
    }
}
