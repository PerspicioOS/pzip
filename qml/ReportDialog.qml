// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import PZip
import Perspicio.UI

// Falha, ou operação concluída com itens recusados ou com erro.
GlassDialog {
    id: dlg

    property string title
    property string message
    property var items: []

    function show(titleText, messageText, list) { title = titleText; message = messageText; items = list; open() }

    width: 440

    contentItem: ColumnLayout {
        spacing: 12
        Text {
            Layout.fillWidth: true
            text: dlg.title
            textFormat: Text.PlainText
            color: Theme.text
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: dlg.message
            textFormat: Text.PlainText
            color: Theme.subtext
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
        }
        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(200, contentHeight)
            visible: dlg.items.length > 0
            clip: true
            spacing: 4
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            model: dlg.items
            delegate: Text {
                required property string modelData
                width: ListView.view.width - 12
                text: modelData
                textFormat: Text.PlainText
                color: Theme.text
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
            }
        }
        PillButton {
            Layout.alignment: Qt.AlignRight
            text: qsTr("Fechar")
            onClicked: dlg.close()
        }
    }
}
