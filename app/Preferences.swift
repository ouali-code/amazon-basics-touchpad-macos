import SwiftUI

let store = UserDefaults(suiteName: "local.amazon-touchpad")!

let firstChoices = [
    "cornerLeft": "open-app",
    "cornerRight": "mute",
    "edgeLeft": "brightness",
    "edgeRight": "volume",
    "slideLeft": "spotlight",
]

private let isFrench = Locale.preferredLanguages.first?.hasPrefix("fr") ?? false

func text(_ french: String, _ english: String) -> String {
    isFrench ? french : english
}

func tellTouchpad() {
    store.synchronize()
    DistributedNotificationCenter.default().postNotificationName(
        .init("local.amazon-touchpad.changed"), object: nil, deliverImmediately: true)
}

struct Choice: Identifiable {
    let id: String
    let title: String
    let icon: String

    static let nothing = Choice(id: "none", title: text("Rien", "Nothing"), icon: "minus")
    static let normalClick = Choice(
        id: "none", title: text("Clic normal", "Normal click"), icon: "cursorarrow")
    static let openApp = Choice(
        id: "open-app", title: text("Ouvrir une app", "Open an app"), icon: "square.grid.2x2")

    static let edge = [
        Choice(id: "volume", title: "Volume", icon: "speaker.wave.2"),
        Choice(id: "brightness", title: text("Luminosité", "Brightness"), icon: "sun.max"),
        nothing,
    ]
    static let corner = [
        openApp,
        Choice(id: "mute", title: text("Couper le son", "Mute"), icon: "speaker.slash"),
        Choice(id: "handy", title: text("Dictée avec Handy", "Dictate with Handy"), icon: "mic"),
        Choice(
            id: "screenshot", title: text("Capture d’écran", "Screenshot"),
            icon: "camera.viewfinder"),
        Choice(
            id: "minimize", title: text("Réduire la fenêtre", "Minimize window"),
            icon: "arrow.down.right.and.arrow.up.left"),
        normalClick,
    ]
    static let slide = [
        Choice(
            id: "spotlight", title: text("Recherche Spotlight", "Spotlight search"),
            icon: "magnifyingglass"),
        Choice(
            id: "control-center", title: text("Centre de contrôle", "Control Center"),
            icon: "switch.2"),
        openApp,
        nothing,
    ]
}

struct Gesture: Identifiable {
    enum Motion {
        case tap, doubleTap, spread, pinch
        case slide(Double, Double)
        case fromRightEdge
    }

    let id: String
    let fingers: Int
    let motion: Motion
    let title: String
    let detail: String
    var isOnAtFirst = true

    static let all = [
        Gesture(
            id: "tap", fingers: 1, motion: .tap,
            title: text("Toucher à 1 doigt", "1-finger tap"), detail: text("Clic", "Click")),
        Gesture(
            id: "zoom", fingers: 2, motion: .spread,
            title: text("Écarter ou pincer 2 doigts", "Spread or pinch 2 fingers"), detail: "Zoom"),
        Gesture(
            id: "smartZoom", fingers: 2, motion: .doubleTap,
            title: text("Double toucher à 2 doigts", "2-finger double tap"),
            detail: text("Zoom sur l’élément", "Zoom on the item")),
        Gesture(
            id: "notifications", fingers: 2, motion: .fromRightEdge,
            title: text("2 doigts depuis le bord droit", "2 fingers from the right edge"),
            detail: "Notifications"),
        Gesture(
            id: "desktops", fingers: 3, motion: .slide(1, 0),
            title: text("Gauche ou droite", "Left or right"),
            detail: text("Changer de bureau", "Change desktop")),
        Gesture(
            id: "overview", fingers: 3, motion: .slide(0, -1),
            title: text("Haut ou bas", "Up or down"),
            detail: text(
                "Voir les fenêtres, aussi avec 4 doigts vers le haut",
                "Show windows, also with 4 fingers up")),
        Gesture(
            id: "middleClick", fingers: 3, motion: .tap,
            title: text("Toucher", "Tap"), detail: text("Clic du milieu", "Middle click")),
        Gesture(
            id: "threeFingerDrag", fingers: 3, motion: .slide(1, 1),
            title: text("Déplacer", "Drag"),
            detail: text(
                "Fenêtres et texte, à la place des deux premiers",
                "Windows and text, instead of the first two"),
            isOnAtFirst: false),
        Gesture(
            id: "tabs", fingers: 4, motion: .slide(1, 0),
            title: text("Gauche ou droite", "Left or right"),
            detail: text("Changer d’onglet", "Change tab")),
        Gesture(
            id: "minimize", fingers: 4, motion: .slide(0, 1),
            title: text("Bas", "Down"), detail: text("Réduire la fenêtre", "Minimize the window")),
        Gesture(
            id: "apps", fingers: 4, motion: .pinch,
            title: text("Pincer ou écarter", "Pinch or spread"),
            detail: text("Apps ou bureau", "Apps or desktop")),
        Gesture(
            id: "screenshot", fingers: 4, motion: .tap,
            title: text("Toucher", "Tap"), detail: text("Capture d’écran", "Screenshot")),
    ]
}
