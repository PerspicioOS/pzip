// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import Perspicio.UI

// Ação da barra superior: PillButton da biblioteca, apagado quando não pode ser usado.
PillButton {
    id: button
    opacity: enabled ? 1 : Theme.opacityDisabledButton
    implicitHeight: Theme.toolbarButtonSize
    implicitWidth: metrics.advanceWidth + 28
    TextMetrics { id: metrics; text: button.text; font.pixelSize: Theme.fontBody }
}
