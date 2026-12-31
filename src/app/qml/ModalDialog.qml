/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 * Copyright (C) 2024 Jan Grulich <jgrulich@redhat.com>
 * Copyright (C) 2021-2022 Evžen Gasta <evzen.ml@seznam.cz>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

import QtQuick
import QtQuick.Controls as QQC2

QQC2.Dialog {
    parent: QQC2.Overlay.overlay
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    modal: true
    focus: true
    closePolicy: QQC2.Popup.CloseOnEscape
    padding: units.gridUnit

    // why: the default Basic dialog background ignores the GTK palette, so
    // paint it from the adopted theme colours to match Cinnamon/GTK3/4.
    background: Rectangle {
        color: acreetionOSTheme.surfaceCard
        border.color: acreetionOSTheme.border
        border.width: 1
        radius: 8
    }

    palette.window: acreetionOSTheme.surfaceCard
    palette.windowText: acreetionOSTheme.textPrimary
    palette.base: acreetionOSTheme.surfaceAlt
    palette.text: acreetionOSTheme.textPrimary
    palette.button: acreetionOSTheme.surfaceAlt
    palette.buttonText: acreetionOSTheme.textPrimary
    palette.brightText: acreetionOSTheme.textOnAccent
    palette.highlight: acreetionOSTheme.accent
    palette.highlightedText: acreetionOSTheme.textOnAccent
    palette.mid: acreetionOSTheme.border
}
