// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import PZip
import Perspicio.UI

// Lista do arquivo aberto (nome, tamanho e tipo), com as medidas e a seleção da lista do Fine.
FocusScope {
    id: root

    property var selection: []
    property int anchorRow: -1
    readonly property int iconSize: 24
    readonly property int sizeColumn: 90
    readonly property int typeColumn: Math.max(110, Math.min(200, width * 0.28))

    signal contextRequested(int row, real x, real y)
    signal removeRequested()
    signal upRequested()
    signal dragRequested()

    function isSelected(row) { return selection.indexOf(row) !== -1 }
    function clearSelection() { selection = []; anchorRow = -1 }
    function selectOnly(row) { selection = [row]; anchorRow = row; list.currentIndex = row }
    function selectAll() { selection = Array.from({ length: list.count }, (_, i) => i) }
    function selectRange(to) {
        const from = Math.max(0, anchorRow), lo = Math.min(from, to), hi = Math.max(from, to)
        selection = Array.from({ length: hi - lo + 1 }, (_, i) => lo + i)
        list.currentIndex = to
    }
    function click(row, button, modifiers) {
        list.forceActiveFocus()
        if (button === Qt.RightButton) {
            if (!isSelected(row)) selectOnly(row)
        } else if (modifiers & Qt.ControlModifier) {
            const s = selection.slice(), at = s.indexOf(row)
            if (at >= 0) s.splice(at, 1); else s.push(row)
            selection = s
            anchorRow = row
        } else if ((modifiers & Qt.ShiftModifier) && anchorRow >= 0) {
            selectRange(row)
        } else {
            selectOnly(row)
        }
    }

    Connections {
        target: Session.model
        function onModelReset() { root.clearSelection(); list.currentIndex = -1; list.positionViewAtBeginning() }
    }

    RowLayout {
        id: header
        anchors { left: parent.left; right: parent.right; leftMargin: 24; rightMargin: 24 }
        height: 26
        spacing: 12
        component Head: Text { color: Theme.subtext; font.pixelSize: Theme.fontCaption }
        Head { text: qsTr("Nome"); Layout.fillWidth: true }
        Head { text: qsTr("Tamanho"); Layout.preferredWidth: root.sizeColumn; horizontalAlignment: Text.AlignRight }
        Head { text: qsTr("Tipo"); Layout.leftMargin: 10; Layout.preferredWidth: root.typeColumn }
    }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        leftMargin: 12; rightMargin: 12; bottomMargin: 8
        clip: true
        focus: true
        activeFocusOnTab: true
        spacing: 2
        model: Session.model
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: true
        reuseItems: true
        ScrollBar.vertical: ScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Conteúdo do arquivo")

        Keys.onPressed: event => {
            const step = event.key === Qt.Key_Down ? 1 : event.key === Qt.Key_Up ? -1 : 0
            if (step !== 0 && count > 0) {
                const row = Math.max(0, Math.min(count - 1, currentIndex + step))
                if (event.modifiers & Qt.ShiftModifier) root.selectRange(row); else root.selectOnly(row)
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                Session.model.enter(currentIndex)
            } else if (event.key === Qt.Key_Backspace) {
                root.upRequested()
            } else if (event.key === Qt.Key_Delete) {
                root.removeRequested()
            } else if (event.key === Qt.Key_Escape) {
                root.clearSelection()
            } else {
                return
            }
            event.accepted = true
        }

        MouseArea {
            parent: list.contentItem
            z: -1
            x: -list.leftMargin
            width: list.width
            height: Math.max(list.contentHeight, list.height)
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: mouse => {
                list.forceActiveFocus()
                root.clearSelection()
                if (mouse.button === Qt.RightButton) {
                    const p = mapToItem(root, mouse.x, mouse.y)
                    root.contextRequested(-1, p.x, p.y)
                }
            }
        }

        delegate: Rectangle {
            id: row
            required property int index
            required property string name
            required property string sizeText
            required property string typeText
            required property string iconName
            required property bool isDir

            width: list.width - list.leftMargin - list.rightMargin
            height: root.iconSize + 14
            radius: Theme.itemRadius + 2
            color: root.isSelected(index) ? Theme.selected : area.containsMouse ? Theme.hover : "transparent"
            Accessible.role: Accessible.ListItem
            Accessible.name: name + ", " + typeText + ", " + sizeText

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 12

                Item {
                    Layout.preferredWidth: root.iconSize
                    Layout.preferredHeight: root.iconSize
                    FolderIcon { anchors.fill: parent; visible: row.isDir }
                    Image {
                        anchors.fill: parent
                        visible: !row.isDir
                        sourceSize: Qt.size(root.iconSize, root.iconSize)
                        source: row.isDir ? "" : "image://icon/" + row.iconName
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: row.name
                    textFormat: Text.PlainText
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    elide: Text.ElideMiddle
                }
                Text {
                    Layout.preferredWidth: root.sizeColumn
                    text: row.sizeText
                    color: Theme.subtext
                    font.pixelSize: Theme.fontSmall
                    horizontalAlignment: Text.AlignRight
                }
                Text {
                    Layout.leftMargin: 10
                    Layout.preferredWidth: root.typeColumn
                    text: row.typeText
                    color: Theme.subtext
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                }
            }

            MouseArea {
                id: area
                property point origin
                property bool dragged: false
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: mouse => { origin = Qt.point(mouse.x, mouse.y); dragged = false }
                onPositionChanged: mouse => {
                    if (!(pressedButtons & Qt.LeftButton) || dragged
                        || Math.abs(mouse.x - origin.x) + Math.abs(mouse.y - origin.y) < 12) return
                    dragged = true
                    if (!root.isSelected(row.index)) root.selectOnly(row.index)
                    root.dragHeld = true
                    root.dragRequested()
                }
                onReleased: root.dragHeld = false
                onCanceled: root.dragHeld = false
                onClicked: mouse => {
                    if (dragged) return
                    root.click(row.index, mouse.button, mouse.modifiers)
                    if (mouse.button === Qt.RightButton) {
                        const p = mapToItem(root, mouse.x, mouse.y)
                        root.contextRequested(row.index, p.x, p.y)
                    }
                }
                onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) Session.model.enter(row.index) }
            }
        }
    }

    property bool dragHeld: false       // o botão continua pressionado: a preparação ainda interessa

    EmptyState {
        anchors.fill: parent
        visible: list.count === 0
        message: qsTr("Esta pasta está vazia")
    }
}
