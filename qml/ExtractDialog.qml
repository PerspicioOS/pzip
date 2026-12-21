// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import QtQuick.Layouts
import PZip
import Perspicio.UI

// Onde extrair.
GlassDialog {
    id: dlg

    property var rows: []           // vazio = tudo
    property string folder
    signal folderRequested()
    signal accepted(var rows, string dest)

    function ask(selection) { rows = selection; folder = Session.folder; open() }

    width: 420

    contentItem: ColumnLayout {
        spacing: 0
        Text {
            Layout.fillWidth: true
            Layout.bottomMargin: 8
            text: dlg.rows.length === 0 ? qsTr("Extrair tudo")
                : dlg.rows.length === 1 ? qsTr("Extrair “%1”").arg(Session.model.nameAt(dlg.rows[0]))
                                        : qsTr("Extrair %1 itens").arg(dlg.rows.length)
            textFormat: Text.PlainText
            color: Theme.text
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
        }
        SettingRow {
            text: qsTr("Em")
            description: dlg.folder
            PillButton { text: qsTr("Escolher…"); onClicked: dlg.folderRequested() }
        }
        Separator { Layout.fillWidth: true }
        SettingRow {
            text: qsTr("Criar a pasta “%1”").arg(Session.baseName.replace(/</g, "‹"))
            SettingSwitch {
                checked: Settings.ownFolder
                Accessible.name: qsTr("Criar uma pasta com o nome do arquivo")
                onToggled: c => Settings.ownFolder = c
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: 14
            spacing: 8
            PillButton { text: qsTr("Cancelar"); onClicked: dlg.close() }
            PillButton {
                text: qsTr("Extrair")
                primary: true
                onClicked: {
                    dlg.close()
                    dlg.accepted(dlg.rows, dlg.folder + (Settings.ownFolder ? "/" + Session.baseName : ""))
                }
            }
        }
    }
}
