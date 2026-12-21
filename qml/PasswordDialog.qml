// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import PZip
import Perspicio.UI

// Pede a senha de um arquivo protegido.
GlassDialog {
    id: dlg

    property bool wrong: false
    property bool answered: false
    signal submitted(string password)
    signal canceled()

    function ask(isWrong) { wrong = isWrong; answered = false; field.text = ""; open() }
    function submit() {
        if (field.text === "") return
        const p = field.text
        answered = true
        field.text = ""
        close()
        submitted(p)
    }

    width: 380
    closePolicy: Popup.CloseOnEscape
    onOpened: field.forceActiveFocus()
    onClosed: if (!answered) { field.text = ""; canceled() }

    contentItem: ColumnLayout {
        spacing: 14
        Text {
            text: qsTr("Arquivo protegido por senha")
            color: Theme.text
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
        }
        PasswordField {
            id: field
            Layout.fillWidth: true
            placeholderText: qsTr("Senha")
            onAccepted: dlg.submit()
        }
        Text {
            visible: dlg.wrong
            text: qsTr("Senha incorreta. Tente de novo.")
            color: Theme.danger
            font.pixelSize: Theme.fontSmall
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8
            PillButton { text: qsTr("Cancelar"); onClicked: dlg.close() }
            PillButton { text: qsTr("Continuar"); primary: true; onClicked: dlg.submit() }
        }
    }
}
