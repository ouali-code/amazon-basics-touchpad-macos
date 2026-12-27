import SwiftUI

@main
struct PadGlisse: App {
    @AppStorage("paused", store: store) private var paused = false

    var body: some Scene {
        MenuBarExtra {
            Panel()
        } label: {
            Image(systemName: paused ? "hand.raised.slash" : "hand.draw")
                .accessibilityLabel("PadGlisse")
        }
        .menuBarExtraStyle(.window)
    }
}
