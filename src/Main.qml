import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1040
    height: 680
    minimumWidth: 720
    minimumHeight: 480
    visible: true
    title: "Omadiff"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    font.family: "JetBrainsMono Nerd Font"
    font.pixelSize: theme.textSize

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool typing: help.opened
    readonly property int cell: Math.max(7, cellMetrics.advanceWidth)
    readonly property real lineAlpha: theme.light ? 0.20 : 0.32
    readonly property real markAlpha: theme.light ? 0.42 : 0.58
    // Theme muted colors are often too faint on the header. Mix the foreground
    // toward transparent so secondary text stays readable on light and dark.
    readonly property color secondary: wash(theme.foreground, theme.light ? 0.68 : 0.72)
    // Pictures open on Highlight: a box around the difference, pixels inside
    // readable. Space still flips the file under the patch view.
    property bool showSecond: false
    property string imageView: "highlight"
    // The view bar replaces the resolution line under the pictures.
    readonly property int viewBarHeight: Math.max(36, theme.textSize + 22)
    property string textView: "beside"
    property int viewCursor: 0
    property real wipe: 0.5

    function wash(color, alpha) {
        return Qt.rgba(color.r, color.g, color.b, alpha)
    }

    // Space picks a missing file, then walks the differences. The list index
    // lives in the window, so the choice is made here rather than in C++.
    function doPrimary() {
        if (!backend.leftPath || !backend.rightPath)
            backend.primaryAction()
        else if (backend.imageMode && backend.sameImageSize && win.imageView === "patch")
            win.showSecond = !win.showSecond
        else if (backend.imageMode && win.imageView === "wipe")
            win.wipe = win.wipe < 0.5 ? 0.75 : 0.25
        else
            backend.nextChange(lines.currentIndex)
    }

    function viewChoices() {
        if (backend.imageMode) {
            return [
                { id: "patch", name: qsTr("Patch"), detail: qsTr("One picture. The bright patch is the difference. Space switches file.") },
                { id: "beside", name: qsTr("Side by side"), detail: qsTr("Both pictures, with the difference marked.") },
                { id: "highlight", name: qsTr("Highlight"), detail: qsTr("A box around the difference. The pixels inside stay readable.") },
                { id: "changes", name: qsTr("Changes only"), detail: qsTr("Everything that matches is hidden.") },
                { id: "wipe", name: qsTr("Wipe"), detail: qsTr("Slide the split with Left and Right.") }
            ]
        }
        return [
            { id: "beside", name: qsTr("Side by side"), detail: qsTr("Both files, line by line.") },
            { id: "changes", name: qsTr("Changes only"), detail: qsTr("Hide lines that match.") }
        ]
    }

    function applyView(id) {
        if (backend.imageMode) {
            if ((id === "wipe" || id === "patch") && !backend.sameImageSize)
                id = "beside"
            win.imageView = id
            const style = id === "changes" ? "changes" : (id === "wipe" ? "plain" : (id === "highlight" ? "mark" : "patch"))
            backend.setImageStyle(style)
        } else {
            win.textView = id
        }
        help.close()
    }

    function cycleView() {
        const views = win.viewChoices()
        const current = backend.imageMode ? win.imageView : win.textView
        let index = 0
        for (let i = 0; i < views.length; ++i)
            if (views[i].id === current)
                index = i
        win.applyView(views[(index + 1) % views.length].id)
    }

    function reveal(row) {
        if (row < 0 || lines.height <= 0 || row >= lines.count)
            return
        lines.currentIndex = row
        lines.positionViewAtIndex(row, ListView.Center)
    }

    function formatImageSize(w, h) {
        const _ = translator.language
        if (w <= 0)
            return ""
        return Number(w).toLocaleString(Qt.locale(), "f", 0) + " × "
                + Number(h).toLocaleString(Qt.locale(), "f", 0)
    }

    function fileProblem(code) {
        if (code === "missing")
            return qsTr("No such file")
        if (code === "directory")
            return qsTr("That's a directory")
        if (code === "unreadable")
            return qsTr("Can't read this file")
        if (code === "tooLarge")
            return qsTr("This file is larger than 8 MB")
        if (code === "binary")
            return qsTr("This file isn't text")
        if (code === "notUtf8")
            return qsTr("This file isn't UTF-8 text")
        if (code === "imageTooLarge")
            return qsTr("This image is too large to compare")
        return ""
    }

    function syncImageColors() {
        backend.setDiffColors(theme.accent, theme.accent, theme.background)
    }

    Connections {
        target: theme
        function onChanged() { win.syncImageColors() }
    }
    Component.onCompleted: {
        syncImageColors()
        // The provider starts on the same style, so the first frame is already
        // a box rather than a tint that flashes in and out.
        win.applyView("highlight")
    }

    TextMetrics {
        id: cellMetrics
        font.family: "JetBrainsMono Nerd Font"
        font.pixelSize: theme.textSize
        text: "M"
    }

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "1"; enabled: !win.typing; onActivated: backend.pick(0) }
    Shortcut { sequence: "2"; enabled: !win.typing; onActivated: backend.pick(1) }
    Shortcut { sequence: "S"; enabled: !win.typing; onActivated: backend.swapSides() }
    Shortcut { sequence: "B"; enabled: !win.typing; onActivated: win.cycleView() }
    Shortcut { sequence: "Left"; enabled: !win.typing && win.imageView === "wipe"; onActivated: win.wipe = Math.max(0.02, win.wipe - 0.04) }
    Shortcut { sequence: "Right"; enabled: !win.typing && win.imageView === "wipe"; onActivated: win.wipe = Math.min(0.98, win.wipe + 0.04) }
    Shortcut { sequence: "Up"; enabled: help.opened; onActivated: win.viewCursor = Math.max(0, win.viewCursor - 1) }
    Shortcut { sequence: "Down"; enabled: help.opened; onActivated: win.viewCursor = Math.min(win.viewChoices().length - 1, win.viewCursor + 1) }
    Shortcut {
        sequence: "Return"
        enabled: help.opened
        onActivated: {
            const views = win.viewChoices()
            if (win.viewCursor >= 0 && win.viewCursor < views.length)
                win.applyView(views[win.viewCursor].id)
        }
    }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: backend.reload() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: backend.nextChange(lines.currentIndex) }
    Shortcut { sequence: "P"; enabled: !win.typing; onActivated: backend.previousChange(lines.currentIndex) }
    Shortcut { sequence: "Space"; enabled: !win.typing; onActivated: win.doPrimary() }
    Shortcut {
        sequence: "Up"
        enabled: !win.typing && lines.count > 0
        onActivated: win.textView === "changes" ? backend.previousChange(lines.currentIndex) : lines.decrementCurrentIndex()
    }
    Shortcut {
        sequence: "Down"
        enabled: !win.typing && lines.count > 0
        onActivated: win.textView === "changes" ? backend.nextChange(lines.currentIndex) : lines.incrementCurrentIndex()
    }

    Connections {
        target: backend
        function onJumped(row) { Qt.callLater(function() { win.reveal(row) }) }
        function onDiffChanged() {
            win.showSecond = false
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(44, theme.textSize + 28)
                color: theme.colors.lighter_background || theme.background

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 16

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: 48

                        RowLayout {
                            anchors.fill: parent
                            spacing: 8

                            Label {
                                text: "1"
                                color: theme.accent
                                font.bold: true
                            }
                            Label {
                                id: leftName
                                objectName: "leftName"
                                Layout.fillWidth: true
                                text: backend.leftName || qsTr("Choose the first file")
                                color: backend.leftName ? theme.foreground : win.secondary
                                elide: Text.ElideMiddle
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: backend.pick(0)
                        }
                        HoverHandler { id: leftHover }
                        ToolTip {
                            visible: leftHover.hovered && backend.leftPath !== ""
                            text: backend.leftPath
                            delay: 500
                        }
                    }

                    Label {
                        id: status
                        objectName: "status"
                        horizontalAlignment: Text.AlignHCenter
                        text: {
                            const _ = translator.language
                            const busy = backend.busy
                            const added = backend.added
                            const removed = backend.removed
                            const ready = backend.ready
                            const images = backend.imageMode
                            const pixels = backend.pixelsDiffer
                            const sameSize = backend.sameImageSize
                            if (busy && (images || backend.rows.count === 0))
                                return qsTr("Comparing…")
                            if (!backend.leftPath || !backend.rightPath || backend.leftProblem || backend.rightProblem || backend.compareProblem)
                                return ""
                            if (!ready)
                                return ""
                            if (images) {
                                if (!sameSize)
                                    return qsTr("Different sizes")
                                if (pixels === 0)
                                    return qsTr("No differences")
                                return qsTr("%Ln pixels differ", "", pixels)
                            }
                            if (added === 0 && removed === 0)
                                return qsTr("No differences")
                            return qsTr("%1 added, %2 removed")
                                .arg(Number(added).toLocaleString(Qt.locale(), 'f', 0))
                                .arg(Number(removed).toLocaleString(Qt.locale(), 'f', 0))
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: 48

                        RowLayout {
                            anchors.fill: parent
                            spacing: 8

                            Label {
                                id: rightName
                                objectName: "rightName"
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignRight
                                text: backend.rightName || qsTr("Choose the second file")
                                color: backend.rightName ? theme.foreground : win.secondary
                                elide: Text.ElideMiddle
                            }
                            Label {
                                text: "2"
                                color: theme.accent
                                font.bold: true
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: backend.pick(1)
                        }
                        HoverHandler { id: rightHover }
                        ToolTip {
                            visible: rightHover.hovered && backend.rightPath !== ""
                            text: backend.rightPath
                            delay: 500
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: theme.colors.selection || theme.colors.muted
                }
            }

            Label {
                id: banner
                objectName: "banner"
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: text ? 10 : 0
                Layout.bottomMargin: text ? 2 : 0
                wrapMode: Text.Wrap
                color: theme.colors.red
                visible: text !== ""
                text: {
                    const _ = translator.language
                    const left = backend.leftProblem
                    const right = backend.rightProblem
                    const picker = backend.pickerProblem
                    const detail = backend.pickerDetail
                    const extra = backend.ignoredExtra
                    const mismatch = backend.compareProblem
                    const leftName = backend.leftName
                    const rightName = backend.rightName
                    let parts = []
                    if (mismatch === "kindMismatch")
                        parts.push(qsTr("Can't compare an image with a text file"))
                    if (picker === "unavailable")
                        parts.push(qsTr("The XDG desktop portal file chooser is not available."))
                    else if (picker === "listen")
                        parts.push(qsTr("Could not listen for the portal file picker response."))
                    else if (picker === "failed")
                        parts.push(qsTr("The portal file picker failed: %1").arg(detail))
                    else if (picker === "notLocal")
                        parts.push(qsTr("Only local files can be compared"))
                    if (left)
                        parts.push(qsTr("%1: %2").arg(leftName || qsTr("Choose the first file")).arg(win.fileProblem(left)))
                    if (right)
                        parts.push(qsTr("%1: %2").arg(rightName || qsTr("Choose the second file")).arg(win.fileProblem(right)))
                    if (extra)
                        parts.push(qsTr("Omadiff compares two files. Showing the first two."))
                    return parts.join("\n")
                }
            }

            Label {
                id: notice
                objectName: "notice"
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: text ? 8 : 0
                visible: text !== ""
                wrapMode: Text.Wrap
                color: win.secondary
                text: {
                    const _ = translator.language
                    const leftNl = backend.leftMissingNewline
                    const rightNl = backend.rightMissingNewline
                    const cut = backend.cutOff
                    const ready = backend.ready
                    const frame = backend.firstFrame
                    let parts = []
                    if (ready && frame)
                        parts.push(qsTr("Showing the first frame."))
                    if (ready && leftNl && rightNl)
                        parts.push(qsTr("No newline at the end of either file"))
                    else if (ready && leftNl)
                        parts.push(qsTr("No newline at the end of %1").arg(backend.leftName))
                    else if (ready && rightNl)
                        parts.push(qsTr("No newline at the end of %1").arg(backend.rightName))
                    if (cut)
                        parts.push(qsTr("Lines longer than 10000 characters are cut off on screen."))
                    if (backend.imageMode && backend.sameImageSize && backend.pixelsDiffer > 0 && win.imageView === "patch")
                        parts.push(qsTr("The bright patch is where they differ."))
                    if (backend.imageMode && win.imageView === "highlight")
                        parts.push(qsTr("A box marks where they differ."))
                    if (backend.imageMode && win.imageView === "changes")
                        parts.push(qsTr("Only the pixels that differ are shown."))
                    if (backend.imageMode && win.imageView === "wipe")
                        parts.push(qsTr("Slide the split with Left and Right."))
                    if (!backend.imageMode && win.textView === "changes" && backend.ready)
                        parts.push(qsTr("Hide lines that match."))
                    return parts.join("\n")
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    id: empty
                    objectName: "empty"
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 520)
                    spacing: 16
                    visible: !backend.busy && backend.rows.count === 0 && !backend.ready && !backend.imageMode
                             && backend.compareProblem === "" && backend.leftProblem === "" && backend.rightProblem === ""

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: win.secondary
                        text: qsTr("Press 1 for the first file, 2 for the second")
                    }
                    Button {
                        id: choose
                        objectName: "choose"
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Choose a file")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: win.doPrimary()
                        contentItem: Label {
                            text: choose.text
                            font: choose.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                Label {
                    objectName: "busy"
                    anchors.centerIn: parent
                    visible: backend.busy && backend.rows.count === 0
                    text: qsTr("Comparing…")
                    color: win.secondary
                }

                Label {
                    objectName: "blank"
                    anchors.centerIn: parent
                    visible: backend.ready && backend.rows.count === 0 && !backend.imageMode
                    text: qsTr("Both files are empty.")
                    color: win.secondary
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.bottomMargin: win.viewBarHeight
                    visible: backend.imageMode && backend.sameImageSize && win.imageView === "patch"
                    spacing: 6

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 12
                        text: win.showSecond ? qsTr("Second file") : qsTr("First file")
                        color: theme.accent
                        font.bold: true
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Space shows the other file.")
                        color: win.secondary
                    }
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        Image {
                            id: flipImage
                            objectName: "flipImage"
                            anchors.fill: parent
                            anchors.margins: 24
                            fillMode: Image.PreserveAspectFit
                            asynchronous: false
                            cache: false
                            smooth: true
                            source: backend.imageMode
                                   ? "image://omadiff/" + (win.showSecond ? "right/" : "left/") + backend.imageRevision
                                   : ""
                        }
                    }
                }

                Item {
                    id: wipeFrame
                    objectName: "wipe"
                    anchors.fill: parent
                    anchors.margins: 24
                    anchors.bottomMargin: 24 + win.viewBarHeight
                    visible: backend.imageMode && backend.sameImageSize && win.imageView === "wipe"

                    Image {
                        id: wipeBase
                        anchors.centerIn: parent
                        width: Math.min(parent.width, implicitWidth > 0 ? implicitWidth : parent.width)
                        height: implicitWidth > 0 ? width * implicitHeight / implicitWidth : parent.height
                        fillMode: Image.PreserveAspectFit
                        asynchronous: false
                        cache: false
                        smooth: true
                        source: wipeFrame.visible ? "image://omadiff/right/" + backend.imageRevision : ""
                    }
                    Item {
                        anchors.left: wipeBase.left
                        anchors.top: wipeBase.top
                        width: wipeBase.width * win.wipe
                        height: wipeBase.height
                        clip: true
                        visible: wipeBase.width > 0

                        Image {
                            width: wipeBase.width
                            height: wipeBase.height
                            fillMode: Image.Stretch
                            asynchronous: false
                            cache: false
                            smooth: true
                            source: wipeFrame.visible ? "image://omadiff/left/" + backend.imageRevision : ""
                        }
                    }
                    Rectangle {
                        x: wipeBase.x + wipeBase.width * win.wipe - 1
                        y: wipeBase.y
                        width: 3
                        height: wipeBase.height
                        color: theme.accent
                        visible: wipeBase.width > 0
                    }
                }

                RowLayout {
                    id: pictures
                    objectName: "pictures"
                    anchors.fill: parent
                    anchors.bottomMargin: win.viewBarHeight
                    visible: backend.imageMode && (win.imageView === "beside" || win.imageView === "changes" || win.imageView === "highlight" || !backend.sameImageSize)
                    spacing: 0

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 4

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: 12
                            Layout.rightMargin: 12

                            Image {
                                id: leftImage
                                objectName: "leftImage"
                                anchors.fill: parent
                                fillMode: Image.PreserveAspectFit
                                asynchronous: false
                                cache: false
                                smooth: true
                                source: backend.imageMode ? "image://omadiff/left/" + backend.imageRevision : ""
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillHeight: true
                        Layout.preferredWidth: 1
                        Layout.maximumWidth: 1
                        color: theme.colors.selection || theme.colors.muted
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 4

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: 12
                            Layout.rightMargin: 12

                            Image {
                                id: rightImage
                                objectName: "rightImage"
                                anchors.fill: parent
                                fillMode: Image.PreserveAspectFit
                                asynchronous: false
                                cache: false
                                smooth: true
                                source: backend.imageMode ? "image://omadiff/right/" + backend.imageRevision : ""
                            }
                        }
                    }
                }

                Flickable {
                    id: scroller
                    anchors.fill: parent
                    visible: backend.rows.count > 0 && !backend.imageMode
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    flickableDirection: Flickable.HorizontalFlick
                    interactive: contentWidth > width
                    contentWidth: Math.max(width, lines.width)
                    contentHeight: height

                    readonly property int gutter: Math.max(backend.leftDigits, backend.rightDigits) * win.cell + 14
                    readonly property int half: Math.max(160, Math.floor(width / 2))
                    readonly property int leftPane: Math.max(half, backend.leftColumns * win.cell + gutter + 12)
                    readonly property int rightPane: Math.max(half, backend.rightColumns * win.cell + gutter + 12)

                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

                    ListView {
                        id: lines
                        objectName: "lines"
                        width: Math.max(scroller.width, scroller.leftPane + scroller.rightPane)
                        height: scroller.height
                        model: backend.rows
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        // Arrows are window Shortcuts, so the list must not handle
                        // them too, or one press moves two lines.
                        keyNavigationEnabled: false
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Item {
                            id: row
                            required property int index
                            required property int leftLine
                            required property int rightLine
                            required property string leftText
                            required property string rightText
                            required property string kind
                            required property var leftMarks
                            required property var rightMarks

                            width: ListView.view.width
                            height: win.textView === "changes" && kind === "equal" ? 0 : Math.max(22, theme.textSize + 8)
                            visible: height > 0

                            Rectangle {
                                // Drawn after the panes, or their fill covers the marker.
                                // anchors.left follows mirroring, so the marker stays on
                                // the start edge when the panes swap for Arabic.
                                z: 2
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: 3
                                color: row.ListView.isCurrentItem ? theme.accent : "transparent"
                            }

                            Row {
                                anchors.fill: parent
                                spacing: 0

                                DiffPane {
                                    paneWidth: scroller.leftPane
                                    lineNumber: row.leftLine
                                    lineText: row.leftText
                                    marks: row.leftMarks
                                    fill: row.kind === "delete" || row.kind === "change"
                                          ? win.wash(row.kind === "change" ? theme.colors.yellow : theme.colors.red, win.lineAlpha)
                                          : (row.kind === "insert" ? win.wash(theme.foreground, theme.light ? 0.04 : 0.05) : "transparent")
                                    mark: win.wash(theme.colors.red, win.markAlpha)
                                    showMarks: row.kind === "change"
                                }
                                Rectangle {
                                    width: 1
                                    height: parent.height
                                    color: theme.colors.selection || theme.colors.muted
                                }
                                DiffPane {
                                    paneWidth: scroller.rightPane - 1
                                    lineNumber: row.rightLine
                                    lineText: row.rightText
                                    marks: row.rightMarks
                                    fill: row.kind === "insert" || row.kind === "change"
                                          ? win.wash(row.kind === "change" ? theme.colors.yellow : theme.colors.green, win.lineAlpha)
                                          : (row.kind === "delete" ? win.wash(theme.foreground, theme.light ? 0.04 : 0.05) : "transparent")
                                    mark: win.wash(theme.colors.green, win.markAlpha)
                                    showMarks: row.kind === "change"
                                }
                            }
                        }
                    }
                }

                // The size stays under its picture. The icons sit on that same line,
                // and only they take the accent, so the size still reads as it did.
                Item {
                    visible: backend.imageMode
                    z: 2
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: win.viewBarHeight

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 8

                        Label {
                            objectName: "imageSize"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideMiddle
                            color: win.secondary
                            text: win.formatImageSize(backend.leftImageWidth, backend.leftImageHeight)
                        }

                        Rectangle {
                            id: viewBar
                            objectName: "viewBar"
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredHeight: 32
                            implicitWidth: viewIcons.implicitWidth + 8
                            radius: Math.min(4, theme.radius)
                            color: theme.accent

                            Row {
                                id: viewIcons
                                anchors.centerIn: parent
                                spacing: 0

                                Repeater {
                                    model: {
                                        const images = backend.imageMode
                                        const _ = translator.language
                                        return images ? win.viewChoices() : []
                                    }
                                    delegate: Item {
                                        id: viewButton
                                        required property var modelData
                                        objectName: "view-" + modelData.id
                                        width: 40
                                        height: 30
                                        readonly property bool current: win.imageView === modelData.id
                                        readonly property bool usable: (modelData.id !== "wipe" && modelData.id !== "patch") || backend.sameImageSize
                                        opacity: usable ? 1 : 0.38

                                        Rectangle {
                                            anchors.fill: parent
                                            anchors.margins: 2
                                            radius: Math.min(4, theme.radius)
                                            visible: viewButton.current
                                            color: theme.background
                                        }
                                        ViewGlyph {
                                            anchors.centerIn: parent
                                            kind: viewButton.modelData.id
                                            ink: viewButton.current ? theme.accent : theme.accentForeground
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            enabled: viewButton.usable
                                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                            onClicked: win.applyView(viewButton.modelData.id)
                                        }
                                        HoverHandler { id: viewHover }
                                        ToolTip {
                                            visible: viewHover.hovered
                                            text: viewButton.modelData.name
                                            delay: 400
                                        }
                                        Accessible.name: viewButton.modelData.name
                                        Accessible.role: Accessible.Button
                                    }
                                }
                            }
                        }

                        Label {
                            objectName: "imageSizeRight"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideMiddle
                            color: win.secondary
                            text: win.formatImageSize(backend.rightImageWidth, backend.rightImageHeight)
                        }
                    }
                }
            }
        }
    }

    component ViewGlyph: Item {
        id: glyph
        required property string kind
        property color ink: theme.accentForeground
        width: 18
        height: 16

        // Two panes.
        Row {
            anchors.centerIn: parent
            spacing: 2
            visible: glyph.kind === "beside"
            Rectangle { width: 7; height: 14; color: "transparent"; border.color: glyph.ink; border.width: 1; radius: 1 }
            Rectangle { width: 7; height: 14; color: "transparent"; border.color: glyph.ink; border.width: 1; radius: 1 }
        }

        // A frame, and a box around the change.
        Item {
            anchors.fill: parent
            visible: glyph.kind === "highlight"
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                color: "transparent"
                border.color: glyph.ink
                border.width: 1
                radius: 1
            }
            Rectangle {
                anchors.centerIn: parent
                width: 9
                height: 7
                color: "transparent"
                border.color: glyph.ink
                border.width: 1
            }
        }

        // One picture, with the bright patch in the corner.
        Item {
            anchors.fill: parent
            visible: glyph.kind === "patch"
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                color: "transparent"
                border.color: glyph.ink
                border.width: 1
                radius: 1
            }
            Rectangle {
                x: 9
                y: 8
                width: 6
                height: 5
                radius: 1
                color: glyph.ink
            }
        }

        // Only the differing blocks remain.
        Item {
            anchors.fill: parent
            visible: glyph.kind === "changes"
            Rectangle { x: 2; y: 2; width: 6; height: 4; radius: 1; color: glyph.ink }
            Rectangle { x: 10; y: 7; width: 6; height: 4; radius: 1; color: glyph.ink }
            Rectangle { x: 3; y: 11; width: 5; height: 3; radius: 1; color: glyph.ink }
        }

        // A split, the first file on the left of it.
        Item {
            anchors.fill: parent
            visible: glyph.kind === "wipe"
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                color: "transparent"
                border.color: glyph.ink
                border.width: 1
                radius: 1
            }
            Rectangle {
                x: 2
                y: 2
                width: 7
                height: 12
                color: glyph.ink
            }
            Rectangle {
                x: 8
                y: 2
                width: 1
                height: 12
                color: glyph.ink
            }
        }
    }

    component DiffPane: Item {
        id: pane
        required property int paneWidth
        required property int lineNumber
        required property string lineText
        required property var marks
        required property color fill
        required property color mark
        required property bool showMarks

        width: paneWidth
        height: parent ? parent.height : 0
        // The two panes swap sides in a right-to-left layout, but a file's
        // text does not: code stays left to right inside the pane.
        LayoutMirroring.enabled: false
        LayoutMirroring.childrenInherit: true

        Rectangle {
            anchors.fill: parent
            color: pane.fill
        }

        Label {
            width: scroller.gutter - 10
            anchors.left: parent.left
            anchors.leftMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: Text.AlignRight
            color: win.secondary
            font.pixelSize: theme.textSize
            font.family: "JetBrainsMono Nerd Font"
            text: {
                const _ = translator.language
                return pane.lineNumber > 0 ? Number(pane.lineNumber).toLocaleString(Qt.locale(), 'f', 0) : ""
            }
        }

        Row {
            x: scroller.gutter
            height: parent.height
            spacing: 0

            Repeater {
                model: pane.segments()
                delegate: Item {
                    required property var modelData
                    width: seg.implicitWidth
                    height: parent ? parent.height : 0

                    Rectangle {
                        anchors.fill: parent
                        visible: modelData.marked
                        color: pane.mark
                    }
                    Text {
                        id: seg
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.text
                        font.family: "JetBrainsMono Nerd Font"
                        font.pixelSize: theme.textSize
                        color: theme.foreground
                        renderType: Text.QtRendering
                    }
                }
            }
        }

        function segments() {
            const text = pane.lineText.length > 10000 ? pane.lineText.substring(0, 10000) : pane.lineText
            const marks = pane.showMarks ? pane.marks : []
            if (!marks || marks.length === 0)
                return [{ text: text, marked: false }]
            const out = []
            let at = 0
            for (let i = 0; i < marks.length; ++i) {
                const start = marks[i].start
                if (start >= text.length)
                    break
                const end = Math.min(text.length, start + marks[i].length)
                if (start > at)
                    out.push({ text: text.substring(at, start), marked: false })
                if (end > start)
                    out.push({ text: text.substring(start, end), marked: true })
                at = end
            }
            if (at < text.length)
                out.push({ text: text.substring(at), marked: false })
            return out.length === 0 ? [{ text: text, marked: false }] : out
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        width: 488
        height: Math.min(560, win.height - 80)
        onOpened: {
            const views = win.viewChoices()
            const current = backend.imageMode ? win.imageView : win.textView
            win.viewCursor = 0
            for (let i = 0; i < views.length; ++i)
                if (views[i].id === current)
                    win.viewCursor = i
        }
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        Flickable {
            id: helpScroll
            anchors.fill: parent
            contentWidth: width
            contentHeight: helpColumn.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            ColumnLayout {
            id: helpColumn
            width: helpScroll.width
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Diff view")
                font.bold: true
                font.pixelSize: theme.textSize + 2
            }
            Label {
                text: qsTr("Up and Down choose, Return applies.")
                color: win.secondary
                Layout.bottomMargin: 4
            }

            Repeater {
                model: {
                    const _ = translator.language
                    const images = backend.imageMode
                    return win.viewChoices()
                }
                delegate: Rectangle {
                    id: viewRow
                    required property int index
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: viewText.implicitHeight + 16
                    radius: Math.min(4, theme.radius)
                    color: index === win.viewCursor ? (theme.colors.selection || theme.colors.muted) : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 10

                        Label {
                            text: (backend.imageMode ? win.imageView : win.textView) === viewRow.modelData.id ? "●" : "○"
                            color: theme.accent
                        }
                        ColumnLayout {
                            id: viewText
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: viewRow.modelData.name
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: viewRow.modelData.detail
                                wrapMode: Text.Wrap
                                color: win.secondary
                            }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            win.viewCursor = viewRow.index
                            win.applyView(viewRow.modelData.id)
                        }
                    }
                }
            }

            Label {
                text: qsTr("Shortcuts")
                font.bold: true
                font.pixelSize: theme.textSize + 2
                Layout.topMargin: 12
                Layout.bottomMargin: 4
            }

            Repeater {
                model: [
                    { keys: "1", action: qsTr("Choose the first file") },
                    { keys: "2", action: qsTr("Choose the second file") },
                    { keys: "Space", action: qsTr("Choose a file, switch picture, or the next difference") },
                    { keys: "B", action: qsTr("Next diff view") },
                    { keys: "Left / Right", action: qsTr("Move the wipe") },
                    { keys: "Return", action: qsTr("Apply the diff view") },
                    { keys: "N", action: qsTr("Next difference") },
                    { keys: "P", action: qsTr("Previous difference") },
                    { keys: "Down", action: qsTr("Move down a line") },
                    { keys: "Up", action: qsTr("Move up a line") },
                    { keys: "S", action: qsTr("Swap the files") },
                    { keys: "R", action: qsTr("Reload the files") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 108
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label {
                        text: modelData.action
                        wrapMode: Text.Wrap
                        Layout.preferredWidth: 250
                    }
                }
            }
            }
        }
    }
}
