pragma Singleton
import QtQuick

// Visual constants for every screen. Screens use these names instead of
// literal colours, sizes and durations, so the look changes in one place.
// The default is the app's own look ("Depth"); the video player keeps its
// own, unchanging one (Overlay.qml).
QtObject {
    id: theme

    // Set by the application from the "Simplified effects" setting, which
    // by default turns on with integrated or software graphics: no blur,
    // and the durations below are halved.
    property bool reducedEffects: false
    // Blur (MultiEffect, layer effects) only when this is true.
    readonly property bool blurEnabled: !reducedEffects
    // Older name of reducedEffects.
    readonly property bool reduceMotion: reducedEffects

    // TV mode, set by the application from Settings > Interface > TV mode
    // (or --tv), changes at once without a restart: larger text, controls
    // and cards to read across a room (body text 24 px at 1920x1080, every
    // control at least 64 px high), a thicker focus ring, shorter
    // animations. With tvSafeArea the pages keep safeMargin (a share of the
    // window, 5 %) free at each edge, for TVs that cut their edges off.
    property bool tvMode: false
    property bool tvSafeArea: true
    readonly property real safeMargin: tvMode && tvSafeArea ? 0.05 : 0
    // The last input came from a gamepad or the phone's remote, not a
    // keyboard or mouse; the shell sets it (InputMode.gamepad).
    property bool gamepadInput: false
    // Behaviour for a gamepad, in TV mode or whenever a gamepad is in use:
    // the focus is the way around (the player's arrows move between its
    // controls, Select acts, menus open with their first row focused) and a
    // text field offers the on-screen keyboard. Sizes and the safe area stay
    // with tvMode: a gamepad on a desktop keeps the desktop's layout.
    readonly property bool focusDriven: tvMode || gamepadInput

    // Colours come from a palette, a plain map of these names to colours
    // (Palettes.qml has the built-in ones). The names are shared by every
    // screen: they are only ever added, never renamed or removed.
    // The app's default look ("Depth"), so screens made without the app
    // (tests, screenshots) show the colours people see.
    property var colors: Palettes.depth

    // The palette for an item: the `colorScope` of the nearest ancestor that
    // sets one (the video player sets Overlay.colors, so its controls stay
    // dark in a light theme), otherwise `colors`. Controls bind their
    // colours through it.
    function colorsFor(item) {
        for (let node = item; node; node = node.parent) {
            if (node.colorScope)
                return node.colorScope
        }
        return colors
    }

    // Colours
    readonly property color background: colors.background
    readonly property color surface: colors.surface
    readonly property color surfaceRaised: colors.surfaceRaised
    readonly property color surfaceHover: colors.surfaceHover
    readonly property color border: colors.border
    readonly property color accent: colors.accent
    // The accent the look has of its own (set with the palette); the
    // settings show it on the "Theme default" swatch.
    property color themeAccent: colors.accent
    readonly property color accentHover: colors.accentHover
    readonly property color accentText: colors.accentText
    readonly property color text: colors.text
    readonly property color textSecondary: colors.textSecondary
    readonly property color textDisabled: colors.textDisabled
    readonly property color error: colors.error
    readonly property color success: colors.success
    readonly property color focusRing: colors.focusRing
    readonly property color scrim: colors.scrim
    readonly property color progress: colors.progress

    // Colours a palette may add (Palettes.depth has them); without them the
    // fallbacks keep older palettes and theme files working.
    // Glass: the fill of a floating or side panel and its edge.
    readonly property color glassFill: colors.glassFill !== undefined ? colors.glassFill
                                      : Qt.alpha(colors.surface, 0.85)
    readonly property color glassBorder: colors.glassBorder !== undefined ? colors.glassBorder : colors.border
    // The accent as text on the page (a link, the track playing now): any
    // accent, a custom one too, moved towards the text colour until it
    // reads at 4.5:1 on the background.
    readonly property color link: readableOn(colors.accent, colors.background, colors.text)
    function luminance(c) {
        const lin = (v) => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        return 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b)
    }
    function contrast(a, b) {
        const la = luminance(a), lb = luminance(b)
        return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05)
    }
    function readableOn(fg, bg, toward) {
        fg = Qt.color(fg); bg = Qt.color(bg); toward = Qt.color(toward)
        for (let step = 0; step <= 10; ++step) {
            const t = step / 10
            const c = Qt.rgba(fg.r + (toward.r - fg.r) * t, fg.g + (toward.g - fg.g) * t,
                              fg.b + (toward.b - fg.b) * t, 1)
            if (contrast(c, bg) >= 4.5)
                return c
        }
        return toward
    }
    // A line between rows or under a menu's header: barely there, so it
    // groups without drawing the eye (the border colour was too loud).
    readonly property color divider: Qt.alpha(colors.text, 0.06)
    // The main action's button: filled with the accent unless the palette
    // has a colour of its own for it.
    readonly property color primary: colors.primary !== undefined ? colors.primary : colors.accent
    readonly property color primaryText: colors.primaryText !== undefined ? colors.primaryText : colors.accentText
    readonly property color primaryHover: colors.primary !== undefined ? Qt.darker(colors.primary, 1.1) : colors.accentHover
    // What a panel is filled with: the glass when effects are on, a nearly
    // solid surface when they are simplified (no blur is ever drawn then).
    readonly property color panelFill: blurEnabled ? glassFill : Qt.alpha(colors.surface, 0.96)
    // A menu or popup floats over content: kept readable, nearly solid.
    readonly property color popupFill: Qt.alpha(colors.surfaceRaised, blurEnabled ? 0.94 : 0.98)

    // Type: sizes in device-independent pixels; the interface scale setting
    // scales everything through QT_SCALE_FACTOR.
    // A theme file may set a corner radius and an installed font family; the
    // application sets these two (-1 / empty: not set).
    property int radiusOverride: 12
    property string fontFamilyOverride: ""
    readonly property string fontFamily: fontFamilyOverride.length > 0 ? fontFamilyOverride : Qt.application.font.family
    // The "Text size" setting (1, 1.15 or 1.3); set by the application.
    property real textScale: 1.0
    // Line spacing of running text (overviews, descriptions), a factor of
    // the font's own: Nunito's is already tall (about 1.36 of the size),
    // so 1.1 gives about 1.5 of the size between lines.
    readonly property real bodyLineHeight: 1.1
    readonly property int fontSizeSmall: Math.round((tvMode ? 20 : 12) * textScale)
    readonly property int fontSizeBody: Math.round((tvMode ? 24 : 14) * textScale)
    readonly property int fontSizeLarge: Math.round((tvMode ? 28 : 17) * textScale)
    readonly property int fontSizeTitle: Math.round((tvMode ? 34 : 22) * textScale)
    readonly property int fontSizeHeadline: Math.round((tvMode ? 44 : 30) * textScale)
    // Names at the top of a person's or a collection's page.
    readonly property int fontSizeDisplay: Math.round((tvMode ? 64 : 44) * textScale)
    // A film's or series' title drawn as text where it has no logo.
    readonly property int fontSizeHero: Math.round((tvMode ? 92 : 68) * textScale)
    // The seven sizes above and these three weights are the whole type
    // scale: text uses them as they are, not plus or minus a pixel.
    readonly property int fontWeightNormal: Font.Normal
    readonly property int fontWeightBold: Font.DemiBold
    readonly property int fontWeightHeavy: Font.ExtraBold

    // Spacing on a 4 px grid
    readonly property int spacingTiny: 4
    readonly property int spacingSmall: 8
    readonly property int spacing: 12
    readonly property int spacingLarge: 20
    readonly property int spacingHuge: 32
    readonly property int radius: radiusOverride
    readonly property int radiusSmall: Math.max(1, Math.round(radiusOverride / 2))
    readonly property int focusRingWidth: tvMode ? 4 : 3
    // Larger corners for panels and menus ("Depth" uses 10 px and 14 px).
    readonly property int radiusLarge: Math.round(radiusOverride * 1.4)
    // Elevation: popups get one light shadow; flat panels get none.
    readonly property color shadowColor: "#66000000"
    readonly property int shadowRadius: 16
    readonly property int shadowOffset: 6
    // The smallest touch/remote target and the focus ring's gap.
    readonly property int minHitSize: tvMode ? 64 : 44
    readonly property int focusRingOffset: 2

    // Window size classes, by the window's width in logical pixels (the
    // application sets windowWidth): "compact" under 900 (the sidebar
    // becomes an icon rail, cards and margins shrink), "normal", and
    // "spacious" over 1600 (larger cards and margins).
    readonly property int compactBelow: 900
    readonly property int spaciousAbove: 1600
    property int windowWidth: 1280
    readonly property string sizeClass: windowWidth < compactBelow ? "compact"
                                      : windowWidth > spaciousAbove ? "spacious" : "normal"
    readonly property bool compact: sizeClass === "compact"
    // Left and right margin of a page.
    readonly property int pageMargin: compact ? spacingLarge : sizeClass === "spacious" || tvMode ? 56 : 44

    // Sizes
    readonly property int controlHeight: tvMode ? 64 : 38
    // The main buttons of a title's page (a film, a person, a collection).
    readonly property int headerButtonHeight: tvMode ? 72 : compact ? controlHeight : 48
    readonly property int iconSize: tvMode ? 32 : 22
    // Icons beside body text (menus, list rows, field glyphs): 18 px on the
    // desktop, 28 px beside TV mode's larger text.
    readonly property int iconSizeSmall: tvMode ? 28 : 18
    // The widest a list of tracks grows (an album, Popular, Songs, recent
    // plays): one measure for the same rows everywhere.
    readonly property int trackListWidth: 1200
    readonly property int sidebarWidth: tvMode ? 300 : 216
    readonly property int sidebarCollapsedWidth: tvMode ? 96 : 64
    // Card widths; heights follow from the aspect ratios.
    // Poster-shaped cards are 110 to 220 px wide in every size class.
    readonly property int posterWidth: tvMode ? (compact ? 160 : 220)
                                     : compact ? 130 : sizeClass === "spacious" ? 190 : 160
    readonly property int thumbWidth: tvMode ? (compact ? 280 : 400)
                                    : compact ? 220 : sizeClass === "spacious" ? 320 : 280
    readonly property int squareWidth: posterWidth
    // The room under a card's image for its title and subtitle.
    readonly property int cardCaptionHeight: tvMode ? 84 : 52
    readonly property real posterAspect: 2 / 3
    readonly property real thumbAspect: 16 / 9
    readonly property real squareAspect: 1
    // Card shapes: "poster" (2:3), "thumb" (16:9), "square" (album covers)
    // and "circle" (artists: a square image cut round).
    // A person's colour, the same on every screen (room page, player).
    readonly property var avatarColors: ["#c0566b", "#5b6fd6", "#3f9a7f", "#c08a3e", "#8a5bc0"]
    function avatarColor(name) {
        let sum = 0
        for (let i = 0; i < name.length; ++i) sum = (sum + name.charCodeAt(i)) % 997
        return avatarColors[sum % avatarColors.length]
    }

    // A playback speed as everywhere in the app: "1.25×" ("1,25×" in
    // Russian).
    function speedText(rate) {
        return Number(rate).toLocaleString(Qt.locale(), "g", 3) + "×"
    }
    function cardWidthFor(shape) {
        return shape === "thumb" ? thumbWidth : (shape === "square" || shape === "circle") ? squareWidth : posterWidth
    }
    function cardAspectFor(shape) {
        return shape === "thumb" ? thumbAspect : (shape === "square" || shape === "circle") ? squareAspect : posterAspect
    }

    // Animation durations in milliseconds; halved with simplified effects
    // and in TV mode (moving the focus across a big screen should not lag).
    readonly property bool shortAnimations: reducedEffects || tvMode
    readonly property int durationFast: shortAnimations ? 60 : 120
    readonly property int durationNormal: shortAnimations ? 100 : 200
    readonly property int durationSlow: shortAnimations ? 160 : 320
    // Long fades (a backdrop into the page, skeleton shimmer).
    readonly property int durationLong: shortAnimations ? 240 : 600
    readonly property int easing: Easing.OutCubic
}
