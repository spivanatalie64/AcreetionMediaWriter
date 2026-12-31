/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie Spiva <natalie@acreetionos.org>
 *
 * System theme — adopts the active Cinnamon/GTK3/GTK4 (or Flatpak portal)
 * theme instead of inventing one. Colours come from ThemeHelper (C++):
 *   1. the platform theme palette (gtk3, kde, qt6ct, native), then
 *   2. GTK3/GTK4 CSS (@define-color) from the active theme + user overrides,
 *   3. the XDG settings portal (Flatpak/Snap, colour-scheme + accent-color).
 * The AcreetionOS brand palette is the fallback when the system has none.
 *
 * Based on Fedora Media Writer by the Fedora Project
 */

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic  // for SystemPalette fallback

QtObject {
    id: theme

    // why: resolved once in C++ so QML never has to guess whether the theme is
    // dark or what the accent is. Declared as `var` because a context property
    // of a QObject type is not a QML type.
    readonly property var sys: (typeof systemTheme !== "undefined") ? systemTheme : null
    readonly property bool hasSystem: sys !== null && sys !== undefined

    // Fallback when ThemeHelper is absent (e.g. a build that ran without it)
    property SystemPalette sysPalette: SystemPalette {
        colorGroup: SystemPalette.Active
    }

    function detectDarkFromPalette() {
        var windowColor = sysPalette.window
        var luminance = 0.299 * windowColor.r + 0.587 * windowColor.g + 0.114 * windowColor.b
        return luminance < 0.5
    }

    readonly property bool isDark: hasSystem ? sys.isDark : detectDarkFromPalette()

    // ── AcreetionOS brand colours (identity fallback) ──────────────────
    readonly property color green:          "#2ecc71"
    readonly property color greenHover:     "#27ae60"
    readonly property color greenPressed:   "#1e8449"
    readonly property color greenDim:       Qt.rgba(0.18, 0.80, 0.44, 0.1)

    readonly property color storm:          "#61afef"
    readonly property color flasher:        "#f39c12"
    readonly property color purple:         "#9b59b6"
    readonly property color danger:         "#e74c3c"

    // ── Surfaces — adopted from the system palette ─────────────────────
    readonly property color surface:        hasSystem ? sys.windowColor : (isDark ? "#121212" : "#f5f5f5")
    readonly property color surfaceAlt:     hasSystem ? sys.alternateBaseColor : (isDark ? "#1a1a1a" : "#ffffff")
    readonly property color surfaceCard:    hasSystem ? sys.baseColor : (isDark ? "#222222" : "#ffffff")
    readonly property color surfaceDark:    hasSystem ? sys.buttonColor : (isDark ? "#0d0d0d" : "#e0e0e0")
    readonly property color surfaceHover:   hasSystem ? sys.midlightColor : (isDark ? "#2a2a2a" : "#ebebeb")

    // Borders
    readonly property color border:         hasSystem ? sys.midColor : (isDark ? "#333333" : "#cccccc")

    // Text
    readonly property color textPrimary:    hasSystem ? sys.windowTextColor : (isDark ? "#e5e5e5" : "#1a1a1a")
    readonly property color textSecondary:  hasSystem ? sys.placeholderTextColor : (isDark ? "#b2b2b2" : "#666666")
    readonly property color textOnAccent:   hasSystem ? sys.highlightedTextColor : "#000000"

    // Link colour — matches the GTK theme's link colour when it defines one
    readonly property color linkColor:      hasSystem ? sys.linkColor : (isDark ? "#61afef" : "#2a7ab0")

    // Status
    readonly property color success:        hasSystem ? sys.successColor : "#2ecc71"
    readonly property color warning:        hasSystem ? sys.warningColor : "#f39c12"
    readonly property color error:          hasSystem ? sys.errorColor : "#e74c3c"

    // ── Accent — the desktop's own selection/accent colour ─────────────
    // Falls back to the AcreetionOS brand green only when the system gives
    // us nothing (bare Qt palette, no GTK CSS, no portal accent).
    readonly property color accent: hasSystem && sys.accentFromSystem
                                    ? sys.accent
                                    : (isDark ? green : "#27ae60")
    readonly property color accentHover: isDark ? Qt.lighter(accent, 1.12) : Qt.darker(accent, 1.12)
    readonly property color accentPressed: isDark ? Qt.lighter(accent, 1.25) : Qt.darker(accent, 1.25)

    // Button helper
    function buttonBackground(enabled, hovered, pressed) {
        if (!enabled) return surfaceDark
        if (pressed) return accentPressed
        if (hovered) return accentHover
        return accent
    }

    // Indicator (radio / checkbox)
    readonly property color indicatorBorder:    hasSystem ? sys.midColor : (isDark ? "#555555" : "#999999")
    readonly property color indicatorChecked:   accent
}
