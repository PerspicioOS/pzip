// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Cópia idêntica da pasta do Fine 0.1.4: a mesma pasta em todo o sistema.
import QtQuick
import Perspicio.UI

// Pasta no estilo macOS: painel de trás com aba, painel da frente mais claro,
// cantos suaves (não exagerados) e um brilho fino na borda.
Item {
    id: root

    readonly property real s: Math.min(width, height)
    readonly property real ox: (width - s) / 2
    readonly property real oy: (height - s) / 2

    // Aba
    Rectangle {
        x: root.ox + root.s * 0.04
        y: root.oy + root.s * 0.13
        width: root.s * 0.42
        height: root.s * 0.22
        radius: root.s * 0.06
        topRightRadius: root.s * 0.12
        color: Theme.folderBack
    }
    // Painel de trás
    Rectangle {
        x: root.ox + root.s * 0.04
        y: root.oy + root.s * 0.22
        width: root.s * 0.92
        height: root.s * 0.64
        radius: root.s * 0.07
        topLeftRadius: 0
        color: Theme.folderBack
    }
    // Painel da frente
    Rectangle {
        x: root.ox + root.s * 0.04
        y: root.oy + root.s * 0.32
        width: root.s * 0.92
        height: root.s * 0.54
        radius: root.s * 0.07
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.30)
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.folderTop }
            GradientStop { position: 1.0; color: Theme.folderBottom }
        }
    }
}
