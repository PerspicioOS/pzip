// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Cópia idêntica do componente do Vox 0.1.1 (qml/controls), o mesmo usado no Textus.
// Candidato à Perspicio UI: quando entrar na biblioteca, este arquivo deve ser apagado.
import QtQuick
import Perspicio.UI

// Botão de alternância (liga/desliga) das configurações.
// CÓPIA LOCAL da proposta "ProposalSwitch" da Perspicio UI Gallery, que ainda aguarda aprovação
// e por isso não está no módulo Perspicio.UI. Quando o componente entrar na biblioteca, este
// arquivo deve ser apagado e o PZip passa a usar o da biblioteca.
// Diferença: emite toggled() quando o usuário muda (para gravar a preferência).
Row {
    id: sw
    property bool checked: false
    property string text
    signal toggled(bool checked)
    spacing: 10
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checkable: true
    Accessible.checked: checked
    Keys.onSpacePressed: { checked = !checked; toggled(checked) }

    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: 36; height: 20; radius: 10
        color: sw.checked ? Theme.accent : Theme.fieldBg
        border.color: sw.checked ? Theme.accent : Theme.border
        Behavior on color { ColorAnimation { duration: Theme.durationFade } }
        Rectangle {
            width: 16; height: 16; radius: 8
            y: 2
            x: sw.checked ? track.width - width - 2 : 2
            color: "white"
            border.color: Theme.border
            Behavior on x { NumberAnimation { duration: Theme.durationFade; easing.type: Easing.OutCubic } }
        }
        FocusRing { shown: sw.activeFocus; radius: parent.radius + 3 }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: sw.text
        color: Theme.text
        font.pixelSize: Theme.fontBody
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: { sw.checked = !sw.checked; sw.toggled(sw.checked) } }
}
