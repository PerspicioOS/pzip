// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import QtQuick.Layouts
import PZip
import Perspicio.UI

// Configurações: poucas, numa janelinha só. Tudo é salvo na hora.
GlassDialog {
    id: dlg
    width: 400

    contentItem: ColumnLayout {
        spacing: 0
        Text {
            Layout.fillWidth: true
            Layout.bottomMargin: 8
            text: qsTr("Configurações")
            color: Theme.text
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        SettingRow {
            text: qsTr("Tema")
            OptionSelector {
                options: [{ value: "system", text: qsTr("Igual ao sistema") }, { value: "light", text: qsTr("Claro") },
                          { value: "dark", text: qsTr("Escuro") }]
                value: Settings.theme
                onActivated: v => Settings.theme = v
            }
        }
        Separator { Layout.fillWidth: true }
        SettingRow {
            text: qsTr("Formato ao criar")
            OptionSelector {
                options: [{ value: "zip", text: "ZIP" }, { value: "7z", text: "7Z" }, { value: "tar", text: "TAR" },
                          { value: "gz", text: "GZ" }, { value: "xz", text: "XZ" }, { value: "bz2", text: "BZ2" }]
                value: Settings.format
                onActivated: v => Settings.format = v
            }
        }
        Separator { Layout.fillWidth: true }
        SettingRow {
            text: qsTr("Compactação ao criar")
            OptionSelector {
                options: [{ value: 0, text: qsTr("Nenhuma") }, { value: 2, text: qsTr("Rápida") },
                          { value: 6, text: qsTr("Normal") }, { value: 9, text: qsTr("Máxima") }]
                value: Settings.level
                onActivated: v => Settings.level = v
            }
        }
        PillButton {
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: 14
            text: qsTr("Fechar")
            onClicked: dlg.close()
        }
    }
}
