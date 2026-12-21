// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import QtQuick.Dialogs
import PZip

// Diálogos de arquivo do sistema. Num arquivo à parte: só são carregados quando usados.
Item {
    id: root

    property var callback

    function files(title, done) { callback = done; filesDialog.title = title; filesDialog.open() }
    function archive(done) { callback = done; archiveDialog.open() }
    function folder(title, start, done) {
        callback = done
        folderDialog.title = title
        folderDialog.currentFolder = Session.toUrl(start)
        folderDialog.open()
    }

    FileDialog { id: filesDialog; fileMode: FileDialog.OpenFiles; onAccepted: root.callback(selectedFiles) }
    FileDialog {
        id: archiveDialog
        title: qsTr("Abrir arquivo compactado")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Arquivos compactados") + " (*.zip *.7z *.rar *.tar *.tar.gz *.tgz *.tar.xz *.txz *.tar.bz2 *.tbz2 *.gz *.xz *.bz2)",
                      qsTr("Todos os arquivos") + " (*)"]
        onAccepted: root.callback(selectedFile)
    }
    FolderDialog { id: folderDialog; onAccepted: root.callback(selectedFolder) }
}
