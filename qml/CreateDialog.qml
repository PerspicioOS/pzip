// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import QtQuick.Layouts
import PZip
import Perspicio.UI

// Novo arquivo compactado com os itens escolhidos.
GlassDialog {
    id: dlg

    property var urls: []
    property string folder
    property string suffix
    property string format: Settings.format
    property int level: Settings.level
    readonly property bool lockable: format === "zip" || format === "7z"
    readonly property bool passwordsMatch: password.text === repeat.text
    signal folderRequested()
    signal accepted(var urls, string path, int level, string password)

    // path: saída pedida pela linha de comando (opcional)
    function ask(list, path) {
        urls = list
        format = Settings.format
        level = Settings.level
        password.text = ""
        repeat.text = ""
        const s = Session.suggest(list, format)
        folder = s.folder
        suffix = s.suffix
        nameField.text = s.name
        if (path) {
            const file = path.substring(path.lastIndexOf("/") + 1)
            const end = file.match(/(\.tar)?\.(zip|7z|tar|gz|xz|bz2)$/i)
            if (end) format = end[2].toLowerCase()
            const natural = Session.suggest(list, format).suffix
            // "x.gz" com vários itens vira "x.tar.gz"; fora isso, vale o nome pedido
            suffix = end && (end[1] || !natural.startsWith(".tar.")) ? end[0] : natural
            folder = path.substring(0, path.lastIndexOf("/")) || "/"
            nameField.text = end ? file.slice(0, -end[0].length) : file
        }
        open()
    }
    function submit() {
        const n = nameField.text.trim()
        if (n === "" || n.includes("/") || (lockable && !passwordsMatch)) return
        const p = lockable ? password.text : ""
        password.text = ""
        repeat.text = ""
        close()
        accepted(urls, folder + "/" + n + suffix, format === "tar" ? 6 : level, p)
    }
    onFormatChanged: {
        if (urls.length > 0) suffix = Session.suggest(urls, format).suffix
        if (!lockable && level === 0) level = 6
    }

    width: 420
    onOpened: { nameField.forceActiveFocus(); nameField.selectAll() }

    contentItem: ColumnLayout {
        spacing: 0
        Text {
            Layout.bottomMargin: 12
            text: qsTr("Criar arquivo compactado")
            color: Theme.text
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.bottomMargin: 6
            spacing: 8
            GlassTextField {
                id: nameField
                Layout.fillWidth: true
                placeholderText: qsTr("Nome")
                onAccepted: dlg.submit()
            }
            Text { text: dlg.suffix; color: Theme.subtext; font.pixelSize: Theme.fontBody }
        }
        SettingRow {
            text: qsTr("Em")
            description: dlg.folder
            PillButton { text: qsTr("Escolher…"); onClicked: dlg.folderRequested() }
        }
        Separator { Layout.fillWidth: true }
        SettingRow {
            text: qsTr("Formato")
            OptionSelector {
                options: [{ value: "zip", text: "ZIP" }, { value: "7z", text: "7Z" }, { value: "tar", text: "TAR" },
                          { value: "gz", text: "GZ" }, { value: "xz", text: "XZ" }, { value: "bz2", text: "BZ2" }]
                value: dlg.format
                onActivated: v => dlg.format = v
            }
        }
        Separator { Layout.fillWidth: true; visible: dlg.format !== "tar" }
        SettingRow {
            visible: dlg.format !== "tar"
            text: qsTr("Compactação")
            OptionSelector {
                options: (dlg.lockable ? [{ value: 0, text: qsTr("Nenhuma") }] : [])
                         .concat([{ value: 2, text: qsTr("Rápida") }, { value: 6, text: qsTr("Normal") }, { value: 9, text: qsTr("Máxima") }])
                value: dlg.level
                onActivated: v => dlg.level = v
            }
        }
        PasswordField {
            id: password
            visible: dlg.lockable
            Layout.fillWidth: true
            Layout.topMargin: 6
            placeholderText: qsTr("Senha (opcional)")
            onAccepted: text === "" ? dlg.submit() : repeat.forceActiveFocus()
        }
        PasswordField {
            id: repeat
            visible: dlg.lockable && password.text !== ""
            Layout.fillWidth: true
            Layout.topMargin: 8
            placeholderText: qsTr("Repita a senha")
            onAccepted: dlg.submit()
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 16
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: dlg.lockable && repeat.text !== "" && !dlg.passwordsMatch ? qsTr("As senhas não são iguais") : ""
                color: Theme.danger
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
            PillButton { text: qsTr("Cancelar"); onClicked: dlg.close() }
            ActionButton {
                implicitHeight: Theme.buttonHeight
                text: qsTr("Criar")
                primary: true
                enabled: nameField.text.trim() !== "" && !nameField.text.includes("/") && (!dlg.lockable || dlg.passwordsMatch)
                onClicked: dlg.submit()
            }
        }
    }
}
