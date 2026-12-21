// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import PZip
import Perspicio.UI

// "Já existe um arquivo com esse nome": mesmas opções e textos do Fine.
GlassDialog {
    id: dlg

    property string itemName
    property string folderName
    property bool answered: false
    signal answer(string action, bool applyToAll)

    function ask(name, folder) { itemName = name; folderName = folder; answered = false; all.checked = false; open() }
    function choose(action) { answered = true; close(); answer(action, all.checked) }

    onClosed: if (!answered) { answered = true; answer("cancel", false) }
    width: 520
    closePolicy: Popup.CloseOnEscape

    contentItem: ColumnLayout {
        spacing: 12
        Text {
            Layout.fillWidth: true
            text: qsTr("Já existe um arquivo com esse nome")
            color: Theme.text
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("O arquivo «%1» já existe em «%2». O que você quer fazer?").arg(dlg.itemName).arg(dlg.folderName)
            textFormat: Text.PlainText
            color: Theme.subtext
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
        SettingSwitch { id: all; text: qsTr("Fazer o mesmo para os próximos") }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: 4
            spacing: 8
            PillButton { text: qsTr("Cancelar"); onClicked: dlg.choose("cancel") }
            PillButton { text: qsTr("Ignorar"); onClicked: dlg.choose("skip") }
            PillButton { text: qsTr("Manter os dois"); onClicked: dlg.choose("keep") }
            PillButton { text: qsTr("Substituir"); primary: true; onClicked: dlg.choose("replace") }
        }
    }
}
