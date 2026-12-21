// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Cópia idêntica do componente do Vox 0.1.1 (qml/controls), o mesmo usado no Textus.
// Candidato à Perspicio UI: quando entrar na biblioteca, este arquivo deve ser apagado.
import QtQuick
import QtQuick.Layouts
import Perspicio.UI

// Uma linha das configurações: nome e explicação à esquerda, controle à direita.
Item {
    id: row

    property string text
    property string description
    default property alias control: controlArea.data

    Layout.fillWidth: true
    implicitHeight: Math.max(52, labels.implicitHeight + 16, controlArea.childrenRect.height + 12)

    ColumnLayout {
        id: labels
        anchors.left: parent.left
        anchors.right: controlArea.left
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text {
            Layout.fillWidth: true
            text: row.text
            color: Theme.text
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: row.description
            color: Theme.subtext
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
    }

    Item {
        id: controlArea
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: childrenRect.width
        height: childrenRect.height
    }
}
