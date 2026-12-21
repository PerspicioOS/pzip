// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import PZip
import Perspicio.UI

// Janela do PZip: uma barra só (nome, Extrair, Adicionar, Remover e o menu ⋯) e a lista.
GlassWindow {
    id: win

    readonly property var openDialog: [conflictDialog, passwordDialog, reportDialog, confirmDialog, largeDialog,
                                       extractLoader.item, createLoader.item, settingsLoader.item, aboutLoader.item]
                                      .find(d => d && d.visible) ?? null
    readonly property bool ready: openDialog === null && !Session.busy

    visible: true
    width: 720
    height: 460
    minimumWidth: 600
    minimumHeight: 440
    title: Session.loaded ? Session.fileName + " — PZip" : "PZip"

    Binding { target: Theme; property: "scheme"; value: Settings.theme }
    Component.onCompleted: { entries.forceActiveFocus(); Session.start() }

    // ---------- Ações ----------
    function show(loader) { loader.active = true; return loader.item }
    function pickers() { pickersLoader.active = true; return pickersLoader.item }

    function openArchive() { pickers().archive(url => Session.open(url)) }
    function extract() { if (Session.loaded) show(extractLoader).ask(entries.selection.slice()) }
    function addFiles() {
        pickers().files(Session.loaded ? qsTr("Adicionar arquivos") : qsTr("Escolher arquivos"), urls => win.receive(urls))
    }
    function addFolder() { pickers().folder(qsTr("Adicionar pasta"), Session.folder, url => win.receive([url])) }
    function newArchive() { pickers().files(qsTr("Escolher arquivos para compactar"), urls => win.create(urls, "")) }
    function create(urls, path) { show(createLoader).ask(urls, path) }
    function remove() {
        const rows = entries.selection.slice()
        if (!Session.editable || rows.length === 0) return
        confirmDialog.action = () => Session.remove(rows)
        confirmDialog.danger = true
        confirmDialog.openWith(rows.length === 1 ? qsTr("Remover “%1”?").arg(Session.model.nameAt(rows[0]))
                                                 : qsTr("Remover %1 itens?").arg(rows.length),
                               qsTr("Sai do arquivo compactado e não pode ser desfeito."), qsTr("Remover"))
    }
    // Itens soltos na janela ou escolhidos em Adicionar
    function receive(urls) {
        if (!Session.loaded) { create(urls, ""); return }
        if (!Session.editable) { toast.show(qsTr("Este arquivo só pode ser extraído")); return }
        const same = Session.existing(urls)
        if (same.length === 0) { Session.add(urls); return }
        confirmDialog.action = () => Session.add(urls)
        confirmDialog.danger = false
        confirmDialog.openWith(same.length === 1 ? qsTr("“%1” já está no arquivo").arg(same[0])
                                                 : qsTr("%1 itens já estão no arquivo").arg(same.length),
                               qsTr("Os arquivos com o mesmo nome serão substituídos."), qsTr("Substituir"))
    }
    function goUp() {
        const d = Session.model.dir
        if (d !== "") Session.model.goTo(d.substring(0, Math.max(0, d.lastIndexOf("/"))))
    }

    component Key: Shortcut { enabled: win.ready }
    Key { sequences: [StandardKey.Open]; onActivated: win.openArchive() }
    Key { sequences: [StandardKey.New]; onActivated: win.newArchive() }
    Key { sequence: "Ctrl+E"; onActivated: win.extract() }
    Key { sequences: [StandardKey.SelectAll]; onActivated: entries.selectAll() }
    Key { sequence: "Alt+Up"; onActivated: win.goUp() }
    Key { sequence: "Ctrl+,"; onActivated: win.show(settingsLoader).open() }
    Shortcut { sequences: ["Ctrl+Q", "Ctrl+W"]; onActivated: win.close() }
    Shortcut { sequence: "Esc"; enabled: Session.busy && win.openDialog === null; onActivated: Session.cancel() }

    Connections {
        target: Session
        function onMessage(text) { toast.show(text) }
        function onFailed(text) { reportDialog.show(qsTr("Não deu certo"), text, []) }
        function onReported(title, blocked, problems) {
            const parts = []
            if (blocked.length > 0) parts.push(qsTr("Itens recusados por segurança: %1.").arg(blocked.length))
            if (problems.length > 0) parts.push(qsTr("Itens com problema: %1.").arg(problems.length))
            reportDialog.show(title, parts.join(" "), blocked.concat(problems))
        }
        function onPasswordNeeded(wrong) { passwordDialog.ask(wrong) }
        function onLargeContent(text) { largeDialog.openWith(qsTr("Conteúdo grande demais"), text, qsTr("Extrair mesmo assim")) }
        function onConflictAsked(name, folder) { conflictDialog.ask(name, folder) }
        function onDragReady(urls) {
            if (entries.dragHeld && urls.length > 0)
                dragHelper.start(entries, urls, entries.selection.length > 1 ? qsTr("%1 itens").arg(entries.selection.length)
                                                                              : Session.model.nameAt(entries.selection[0]))
            entries.dragHeld = false
        }
        function onCompressRequested(urls, path) { win.create(urls, path) }
        function onTaskFinished() { win.close() }
    }
    DragHelper { id: dragHelper }

    // ---------- Menus ----------
    component Entry: GlassMenuItem {}

    GlassMenu {
        id: mainMenu
        Entry { text: qsTr("Abrir…"); onTriggered: win.openArchive() }
        Entry { text: qsTr("Criar novo…"); onTriggered: win.newArchive() }
        Entry { text: qsTr("Adicionar pasta…"); onTriggered: win.addFolder(); enabled: !Session.loaded || Session.editable }
        Entry { text: qsTr("Fechar arquivo"); visible: Session.loaded; onTriggered: Session.close() }
        GlassMenuSeparator {}
        Entry { text: qsTr("Configurações"); onTriggered: win.show(settingsLoader).open() }
        Entry { text: qsTr("Sobre o PZip"); onTriggered: win.show(aboutLoader).open() }
        Entry { text: qsTr("Sair"); onTriggered: win.close() }
    }
    GlassMenu {
        id: rowMenu
        Entry { text: qsTr("Extrair…"); onTriggered: win.extract() }
        Entry { text: qsTr("Remover"); enabled: Session.editable && entries.selection.length > 0; onTriggered: win.remove() }
    }

    // ---------- Janela ----------
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        // Com uma janelinha aberta, o clique que a fecha não pode chegar aos botões de trás
        enabled: win.openDialog === null

        TitleBar {
            leftMargin: Session.loaded && Session.model.dir !== "" ? 14 : 18
            ToolbarButton {
                visible: Session.loaded && Session.model.dir !== ""
                glyph: "‹"
                accessibleName: qsTr("Pasta acima")
                enabled: !Session.busy
                onClicked: win.goUp()
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text {
                    Layout.fillWidth: true
                    text: Session.loaded ? Session.fileName : "PZip"
                    textFormat: Text.PlainText
                    color: Theme.text
                    font.pixelSize: Session.model.dir === "" ? Theme.fontTitle : Theme.fontBody
                    font.weight: Font.DemiBold
                    elide: Text.ElideMiddle
                    Accessible.role: Accessible.Heading
                }
                Text {
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: Session.model.dir.replace(/\//g, " › ")
                    textFormat: Text.PlainText
                    color: Theme.subtext
                    font.pixelSize: Theme.fontCaption
                    elide: Text.ElideLeft
                }
            }
            ActionButton {
                text: qsTr("Extrair")
                primary: true
                enabled: Session.loaded && !Session.busy
                onClicked: win.extract()
            }
            ActionButton {
                text: qsTr("Adicionar")
                enabled: !Session.busy && (!Session.loaded || Session.editable)
                onClicked: win.addFiles()
            }
            ActionButton {
                text: qsTr("Remover")
                enabled: Session.editable && !Session.busy && entries.selection.length > 0
                onClicked: win.remove()
            }
            ToolbarButton {
                id: menuButton
                glyph: "⋯"
                accessibleName: qsTr("Menu")
                enabled: !Session.busy
                onClicked: mainMenu.popup(menuButton, menuButton.width - Theme.menuWidth, menuButton.height + 4)
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            EntryList {
                id: entries
                anchors.fill: parent
                visible: Session.loaded
                enabled: !Session.busy || dragHeld
                focus: true
                onContextRequested: (row, x, y) => rowMenu.popup(entries, x, y)
                onRemoveRequested: win.remove()
                onUpRequested: win.goUp()
                onDragRequested: Session.extractForDrag(selection.slice())
            }
            EmptyState {
                anchors.fill: parent
                visible: !Session.loaded && !Session.busy
                iconSource: "qrc:/pzip/icons/pzip.svg"
                title: qsTr("Nenhum arquivo aberto")
                message: qsTr("Arraste para cá um arquivo compactado para abrir, ou outros itens para compactar.")
                actionText: qsTr("Abrir")
                onActionTriggered: win.openArchive()
            }
            DropArea {
                id: drop
                anchors.fill: parent
                enabled: win.ready && !entries.dragHeld
                onDropped: event => {
                    if (!event.hasUrls) return
                    event.accept(Qt.CopyAction)
                    const urls = event.urls
                    if (urls.length === 1 && !Session.editable && Session.isArchive(urls[0])) Session.open(urls[0])
                    else win.receive(urls)
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 8
                    visible: drop.containsDrag
                    radius: Theme.menuRadius
                    color: "transparent"
                    border.width: 2
                    border.color: Theme.accent
                }
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 4
            Layout.bottomMargin: 12
            visible: Session.loaded
            text: entries.selection.length > 0 ? qsTr("%1 de %2 selecionados").arg(entries.selection.length).arg(Session.model.count)
                                               : Session.summary
            color: Theme.subtext
            font.pixelSize: Theme.fontCaption
            elide: Text.ElideRight
        }
    }

    ProgressCard {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 44
        shown: Session.busy && slow.elapsed && win.openDialog === null
        text: Session.activity
        value: Session.progress
        onCanceled: Session.cancel()
        // Operações instantâneas não piscam o cartão
        Timer { id: slow; property bool elapsed: false; interval: 250; onTriggered: elapsed = true }
        Connections {
            target: Session
            function onBusyChanged() { slow.elapsed = slow.elapsed && Session.busy; if (Session.busy) slow.start(); else slow.stop() }
        }
    }
    Toast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 44
    }

    // ---------- Janelinhas ----------
    ConfirmDialog {
        id: confirmDialog
        property var action
        onConfirmed: action()
    }
    ConfirmDialog {
        id: largeDialog
        property bool answered: false
        onAboutToShow: answered = false
        onConfirmed: { answered = true; Session.allowLarge() }
        onClosed: Qt.callLater(() => { if (!answered) Session.dropPending() })
    }
    PasswordDialog {
        id: passwordDialog
        onSubmitted: p => Session.submitPassword(p)
        onCanceled: Session.dropPending()
    }
    ConflictDialog { id: conflictDialog; onAnswer: (action, all) => Session.answerConflict(action, all) }
    ReportDialog { id: reportDialog }

    Loader { id: pickersLoader; active: false; source: "Pickers.qml" }
    Loader {
        id: extractLoader
        active: false
        sourceComponent: ExtractDialog {
            id: extractDialog
            onFolderRequested: win.pickers().folder(qsTr("Extrair em"), folder, url => extractDialog.folder = Session.toLocal(url))
            onAccepted: (rows, dest) => Session.extract(rows, dest)
        }
    }
    Loader {
        id: createLoader
        active: false
        sourceComponent: CreateDialog {
            id: createDialog
            onFolderRequested: win.pickers().folder(qsTr("Salvar em"), folder, url => createDialog.folder = Session.toLocal(url))
            onAccepted: (urls, path, level, password) => {
                if (!Session.pathExists(path)) { Session.compress(urls, path, level, password); return }
                confirmDialog.action = () => Session.compress(urls, path, level, password)
                confirmDialog.danger = false
                confirmDialog.openWith(qsTr("“%1” já existe").arg(path.substring(path.lastIndexOf("/") + 1).replace(/</g, "‹")),
                                       qsTr("O arquivo atual será substituído pelo novo."), qsTr("Substituir"))
            }
        }
    }
    Loader { id: settingsLoader; active: false; sourceComponent: SettingsDialog {} }
    Loader {
        id: aboutLoader
        active: false
        sourceComponent: AboutDialog {
            appName: "PZip"
            version: Session.version
            iconSource: "qrc:/pzip/icons/pzip.svg"
            description: qsTr("Arquivos compactados do Perspicio OS")
            details: qsTr("Software livre · Licença MIT\nUsa a libarchive e o 7-Zip.\nSem anúncios, sem rastreamento, funciona sem internet.")
        }
    }
}
