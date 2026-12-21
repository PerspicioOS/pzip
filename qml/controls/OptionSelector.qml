// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Cópia idêntica do componente do Vox 0.1.1 (qml/controls), o mesmo usado no Textus.
// Candidato à Perspicio UI: quando entrar na biblioteca, este arquivo deve ser apagado.
pragma ComponentBehavior: Bound
import QtQuick
import Perspicio.UI

// Escolha de uma opção numa lista (tema, fonte, shell…). Feito só com componentes da biblioteca:
// um PillButton mostra a opção atual e abre um GlassMenu com as opções (a atual marcada com ✓).
// Candidato a componente compartilhado ("seletor").
PillButton {
    id: selector

    property var options: []        // [{ value, text }]
    property var value
    signal activated(var value)

    readonly property string currentText: {
        for (let i = 0; i < options.length; ++i)
            if (options[i].value === value) return options[i].text
        return ""
    }

    text: currentText + "   ▾"
    Accessible.name: currentText
    Accessible.role: Accessible.ComboBox
    // Alinhado pela direita (os seletores ficam na borda direita das configurações)
    onClicked: menu.popup(selector, selector.width - Theme.menuWidth, selector.height + 4)

    GlassMenu {
        id: menu
        Instantiator {
            model: selector.options
            delegate: GlassMenuItem {
                id: option
                required property var modelData
                text: (option.modelData.value === selector.value ? "✓   " : "      ") + option.modelData.text
                onTriggered: selector.activated(option.modelData.value)
            }
            onObjectAdded: (index, object) => menu.insertItem(index, object)
            onObjectRemoved: (index, object) => menu.removeItem(object)
        }
    }
}
