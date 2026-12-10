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
    readonly property real lineAlpha: theme.light ? 0.18 : 0.20
    readonly property real markAlpha: theme.light ? 0.42 : 0.58
    // Theme muted colors are often too faint on the header. Mix the foreground
    // toward transparent so secondary text stays readable on light and dark.
    readonly property color secondary: wash(theme.foreground, theme.light ? 0.68 : 0.72)
    // Pictures open on Highlight: a box around each difference, with the
    // pixels inside left readable.
    property string imageView: "highlight"
    // Which difference the pictures are zoomed in on, or -1 for all of both.
    property int zoomBox: -1
    // Which half the pointer is over, for a paste when both sides are taken.
    property int hoverSide: 1
    readonly property string textView: backend.rows.changesOnly ? "changes" : "beside"
    property real wipe: 0.5

    function wash(color, alpha) {
        return Qt.rgba(color.r, color.g, color.b, alpha)
    }

    // Space picks a missing file, then walks the differences. The list index
    // lives in the window, so the choice is made here rather than in C++.
    function doPrimary() {
        if (!backend.leftPath || !backend.rightPath)
            backend.primaryAction()
        else if (backend.imageMode && win.imageView === "wipe")
            win.wipe = win.wipe < 0.5 ? 0.75 : 0.25
        else if (backend.imageMode)
            { win.zoomBox = win.zoomBox + 1 < backend.imageBoxes.length ? win.zoomBox + 1 : -1; pictures.manual = false }
        else
            backend.nextChange(lines.currentIndex)
    }

    function viewChoices() {
        if (backend.imageMode) {
            const all = [
                { id: "highlight", name: qsTr("Highlight") },
                { id: "beside", name: qsTr("Side by side") },
                { id: "changes", name: qsTr("Changes only") },
                { id: "wipe", name: qsTr("Wipe") }
            ]
            // Pictures of two sizes have no pixels to line up, so there is
            // nothing to mark: they are only ever shown next to each other.
            return backend.sameImageSize ? all : all.filter(view => view.id === "beside")
        }
        return [
            { id: "beside", name: qsTr("Side by side") },
            { id: "changes", name: qsTr("Changes only") }
        ]
    }

    function viewName() {
        const views = win.viewChoices()
        const current = backend.imageMode ? win.imageView : win.textView
        for (let i = 0; i < views.length; ++i)
            if (views[i].id === current)
                return views[i].name
        return views.length > 0 ? views[0].name : ""
    }

    function applyView(id) {
        if (backend.imageMode) {
            win.imageView = id
            backend.setImageStyle(id === "changes" ? "changes" : (id === "highlight" ? "mark" : "plain"))
        } else {
            backend.setChangesOnly(id === "changes", lines.currentIndex)
        }
    }

    function cycleView() {
        const views = win.viewChoices()
        const current = backend.imageMode ? win.imageView : win.textView
        let index = -1
        for (let i = 0; i < views.length; ++i)
            if (views[i].id === current)
                index = i
        win.applyView(views[(index + 1) % views.length].id)
    }

    // N and P walk the differences: boxes in a picture, runs of lines in text.
    function step(by) {
        if (!backend.imageMode) {
            if (by > 0)
                backend.nextChange(lines.currentIndex)
            else
                backend.previousChange(lines.currentIndex)
        } else if (win.imageView !== "wipe" && backend.imageBoxes.length > 0) {
            win.zoomBox = Math.max(0, Math.min(backend.imageBoxes.length - 1, win.zoomBox + by))
            pictures.manual = false
        }
    }

    function reveal(row) {
        if (row < 0 || lines.height <= 0 || row >= lines.count)
            return
        lines.currentIndex = row
        lines.positionViewAtIndex(row, ListView.Center)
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
    Shortcut {
        sequence: "Escape"
        enabled: !win.typing && (win.zoomBox >= 0 || pictures.manual)
        onActivated: { win.zoomBox = -1; pictures.manual = false }
    }
    Shortcut {
        sequence: "Ctrl+V"
        enabled: !win.typing
        onActivated: backend.paste(!backend.leftPath ? 0 : (!backend.rightPath ? 1 : win.hoverSide))
    }
    Shortcut { sequence: "Ctrl+C"; enabled: !win.typing && !backend.imageMode && lines.count > 0; onActivated: backend.copyRow(lines.currentIndex) }
    Shortcut { sequence: "Ctrl+S"; enabled: !win.typing && backend.imageMode; onActivated: backend.saveMarked() }
    Shortcut { sequence: "W"; enabled: !win.typing && !backend.imageMode; onActivated: backend.toggleIgnoreWhitespace() }
    Shortcut { sequence: "T"; enabled: !win.typing && backend.imageMode && backend.sameImageSize; onActivated: backend.cycleTolerance() }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: backend.reload() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: win.step(1) }
    Shortcut { sequence: "P"; enabled: !win.typing; onActivated: win.step(-1) }
    Shortcut { sequence: "Space"; enabled: !win.typing; onActivated: win.doPrimary() }
    Shortcut {
        sequence: "Up"
        enabled: !win.typing && lines.count > 0
        onActivated: lines.decrementCurrentIndex()
    }
    Shortcut {
        sequence: "Down"
        enabled: !win.typing && lines.count > 0
        onActivated: lines.incrementCurrentIndex()
    }

    Connections {
        target: backend
        function onJumped(row) { Qt.callLater(function() { win.reveal(row) }) }
        function onDiffChanged() {
            // A view change redraws the same pictures, so the zoom holds
            // unless the difference it was on is gone.
            if (win.zoomBox >= backend.imageBoxes.length || !backend.imageMode)
                win.zoomBox = -1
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
                                // Written out so mirroring flips it: left alone,
                                // a Latin file name stays on the left in Arabic,
                                // away from its number.
                                horizontalAlignment: Text.AlignLeft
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

                    RowLayout {
                    spacing: 14

                    Label {
                        id: status
                        objectName: "status"
                        horizontalAlignment: Text.AlignHCenter
                        visible: text !== ""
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
                                if (win.zoomBox >= 0)
                                    return qsTr("Difference %1 of %2")
                                        .arg(Number(win.zoomBox + 1).toLocaleString(Qt.locale(), 'f', 0))
                                        .arg(Number(backend.imageBoxes.length).toLocaleString(Qt.locale(), 'f', 0))
                                return qsTr("%Ln pixels differ", "", pixels)
                            }
                            if (added === 0 && removed === 0)
                                return qsTr("No differences")
                            return qsTr("%1 added, %2 removed")
                                .arg(Number(added).toLocaleString(Qt.locale(), 'f', 0))
                                .arg(Number(removed).toLocaleString(Qt.locale(), 'f', 0))
                        }
                    }

                    // Which view this is, and the key that changes it, so the
                    // other views can be found without opening the shortcuts.
                    Item {
                        id: viewSwitch
                        objectName: "viewSwitch"
                        visible: backend.ready && win.viewChoices().length > 1
                        implicitWidth: viewRow.implicitWidth
                        implicitHeight: viewRow.implicitHeight

                        RowLayout {
                            id: viewRow
                            spacing: 6
                            Label {
                                objectName: "viewName"
                                color: win.secondary
                                text: {
                                    const _ = translator.language
                                    const images = backend.imageMode
                                    const same = backend.sameImageSize
                                    const view = images ? win.imageView : win.textView
                                    return win.viewName()
                                }
                            }
                            Label {
                                text: "B"
                                color: theme.accent
                                font.bold: true
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            onClicked: win.cycleView()
                        }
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
                    const flash = backend.flash
                    const about = backend.flashDetail
                    let parts = []
                    if (flash === "copied")
                        parts.push(qsTr("Copied"))
                    else if (flash === "saved")
                        parts.push(qsTr("Saved %1").arg(about))
                    else if (flash === "saveFailed")
                        parts.push(qsTr("Could not save %1").arg(about))
                    else if (flash === "clipboardEmpty")
                        parts.push(qsTr("Nothing on the clipboard to compare"))
                    if (ready && !backend.imageMode && backend.ignoreWhitespace)
                        parts.push(qsTr("Changes in spacing are ignored"))
                    if (ready && backend.imageMode && backend.sameImageSize && backend.tolerance === 0)
                        parts.push(qsTr("Exact: every changed pixel counts"))
                    else if (ready && backend.imageMode && backend.sameImageSize && backend.tolerance > 24)
                        parts.push(qsTr("Loose: small shifts in colour are ignored"))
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
                    Label {
                        Layout.fillWidth: true
                        Layout.topMargin: -8
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: win.secondary
                        text: qsTr("Or drop files onto the window")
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

                Item {
                    id: wipeFrame
                    objectName: "wipe"
                    anchors.fill: parent
                    anchors.margins: 12
                    anchors.bottomMargin: wipeHint.height + 16
                    visible: backend.imageMode && backend.sameImageSize && win.imageView === "wipe"

                    readonly property real fit: backend.leftImageWidth > 0 && backend.leftImageHeight > 0
                        ? Math.min(width / backend.leftImageWidth, height / backend.leftImageHeight) : 0

                    Label {
                        id: wipeHint
                        anchors.top: parent.bottom
                        anchors.topMargin: 4
                        anchors.horizontalCenter: parent.horizontalCenter
                        color: win.secondary
                        text: qsTr("Slide the split with Left and Right.")
                    }

                    Image {
                        id: wipeBase
                        anchors.centerIn: parent
                        width: backend.leftImageWidth * wipeFrame.fit
                        height: backend.leftImageHeight * wipeFrame.fit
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
                    visible: backend.imageMode && (win.imageView === "beside" || win.imageView === "changes" || win.imageView === "highlight" || !backend.sameImageSize)
                    spacing: 0

                    // One scale for both pictures, so a smaller one looks
                    // smaller rather than being stretched to fill its half.
                    function fit(width, height) {
                        const w = Math.max(backend.leftImageWidth, backend.rightImageWidth)
                        const h = Math.max(backend.leftImageHeight, backend.rightImageHeight)
                        return w > 0 && h > 0 ? Math.min(width / w, height / h) : 0
                    }

                    // Zoomed in on one difference, both pictures show the same
                    // part at the same size. These are fractions of the picture
                    // and a multiple of the fitted size, so they glide between
                    // differences and stay put when the window is resized.
                    readonly property var box: win.zoomBox >= 0 && win.zoomBox < backend.imageBoxes.length
                                               ? backend.imageBoxes[win.zoomBox] : null
                    // The scroll wheel and a drag take the view over from
                    // there, until N, P or Escape hand it back.
                    property bool manual: false
                    property bool dragging: false
                    property real manX: 0.5
                    property real manY: 0.5
                    property real manZoom: 1
                    readonly property real boxZoom: {
                        const scale = fit(leftFrame.width, leftFrame.height)
                        if (!box || scale <= 0)
                            return 1
                        // The difference fills about a third of its half, with
                        // its surroundings, and a pixel never grows past four,
                        // where a small change is still a shape and not blocks.
                        const wanted = Math.min(leftFrame.width / (3 * box.width * backend.leftImageWidth),
                                                leftFrame.height / (3 * box.height * backend.leftImageHeight))
                        return Math.max(1, Math.min(wanted, 4) / scale)
                    }
                    // By hand, a pixel can grow to eight.
                    readonly property real maxZoom: {
                        const scale = fit(leftFrame.width, leftFrame.height)
                        return scale > 0 ? Math.max(1, 8 / scale) : 1
                    }
                    property real focusX: manual ? manX : (box ? box.x + box.width / 2 : 0.5)
                    property real focusY: manual ? manY : (box ? box.y + box.height / 2 : 0.5)
                    property real magnify: manual ? manZoom : boxZoom

                    function takeOver() {
                        if (manual)
                            return
                        manX = focusX
                        manY = focusY
                        manZoom = magnify
                        manual = true
                    }

                    // Zooms about the pointer: the pixel under it stays put.
                    function zoomAt(frame, x, y, factor) {
                        takeOver()
                        const scale = fit(frame.width, frame.height)
                        const zoom = Math.max(1, Math.min(maxZoom, manZoom * factor))
                        const before = backend.leftImageWidth * scale * manZoom
                        const after = backend.leftImageWidth * scale * zoom
                        const beforeH = backend.leftImageHeight * scale * manZoom
                        const afterH = backend.leftImageHeight * scale * zoom
                        if (before <= 0 || beforeH <= 0)
                            return
                        const underX = manX + (x - frame.width / 2) / before
                        const underY = manY + (y - frame.height / 2) / beforeH
                        manZoom = zoom
                        manX = zoom <= 1 ? 0.5 : Math.max(0, Math.min(1, underX - (x - frame.width / 2) / after))
                        manY = zoom <= 1 ? 0.5 : Math.max(0, Math.min(1, underY - (y - frame.height / 2) / afterH))
                    }

                    function panBy(frame, dx, dy) {
                        if (magnify <= 1)
                            return
                        takeOver()
                        const scale = fit(frame.width, frame.height) * manZoom
                        manX = Math.max(0, Math.min(1, manX - dx / (backend.leftImageWidth * scale)))
                        manY = Math.max(0, Math.min(1, manY - dy / (backend.leftImageHeight * scale)))
                    }

                    // The difference under a point of the frame, or -1.
                    function boxAt(frame, x, y) {
                        const scale = fit(frame.width, frame.height) * magnify
                        if (scale <= 0)
                            return -1
                        const atX = focusX + (x - frame.width / 2) / (backend.leftImageWidth * scale)
                        const atY = focusY + (y - frame.height / 2) / (backend.leftImageHeight * scale)
                        const pad = 0.01
                        for (let i = 0; i < backend.imageBoxes.length; ++i) {
                            const b = backend.imageBoxes[i]
                            if (atX >= b.x - pad && atX <= b.x + b.width + pad && atY >= b.y - pad && atY <= b.y + b.height + pad)
                                return i
                        }
                        return -1
                    }
                    // A drag follows the hand exactly; everything else glides.
                    Behavior on focusX { enabled: !pictures.dragging; NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                    Behavior on focusY { enabled: !pictures.dragging; NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                    Behavior on magnify { enabled: !pictures.dragging; NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 4

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            id: leftFrame
                            Layout.leftMargin: 12
                            Layout.rightMargin: 12
                            Layout.topMargin: 12
                            clip: true

                            Image {
                                id: leftImage
                                objectName: "leftImage"
                                width: backend.leftImageWidth * pictures.fit(parent.width, parent.height) * pictures.magnify
                                height: backend.leftImageHeight * pictures.fit(parent.width, parent.height) * pictures.magnify
                                x: parent.width / 2 - pictures.focusX * width
                                y: parent.height / 2 - pictures.focusY * height
                                fillMode: Image.Stretch
                                asynchronous: false
                                cache: false
                                // Up close, the pixels themselves are the point.
                                smooth: pictures.fit(parent.width, parent.height) * pictures.magnify < 2
                                source: backend.imageMode ? "image://omadiff/left/" + backend.imageRevision : ""
                            }
                            PictureMouse {}
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.bottomMargin: 8
                            color: win.secondary
                            text: {
                                const _ = translator.language
                                const w = backend.leftImageWidth
                                const h = backend.leftImageHeight
                                if (w <= 0)
                                    return ""
                                return Number(w).toLocaleString(Qt.locale(), "f", 0) + " × "
                                        + Number(h).toLocaleString(Qt.locale(), "f", 0)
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
                            id: rightFrame
                            Layout.leftMargin: 12
                            Layout.rightMargin: 12
                            Layout.topMargin: 12
                            clip: true

                            Image {
                                id: rightImage
                                objectName: "rightImage"
                                width: backend.rightImageWidth * pictures.fit(parent.width, parent.height) * pictures.magnify
                                height: backend.rightImageHeight * pictures.fit(parent.width, parent.height) * pictures.magnify
                                x: parent.width / 2 - pictures.focusX * width
                                y: parent.height / 2 - pictures.focusY * height
                                fillMode: Image.Stretch
                                asynchronous: false
                                cache: false
                                // Up close, the pixels themselves are the point.
                                smooth: pictures.fit(parent.width, parent.height) * pictures.magnify < 2
                                source: backend.imageMode ? "image://omadiff/right/" + backend.imageRevision : ""
                            }
                            PictureMouse {}
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.bottomMargin: 8
                            color: win.secondary
                            text: {
                                const _ = translator.language
                                const w = backend.rightImageWidth
                                const h = backend.rightImageHeight
                                if (w <= 0)
                                    return ""
                                return Number(w).toLocaleString(Qt.locale(), "f", 0) + " × "
                                        + Number(h).toLocaleString(Qt.locale(), "f", 0)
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
                            required property bool gapBefore

                            height: Math.max(22, theme.textSize + 8)

                            Rectangle {
                                // Lines were left out above this one.
                                z: 2
                                visible: row.gapBefore
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                height: 1
                                color: win.wash(theme.foreground, 0.28)
                            }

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

                            MouseArea {
                                anchors.fill: parent
                                onClicked: lines.currentIndex = row.index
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
                                          ? win.wash(theme.colors.red, win.lineAlpha)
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
                                          ? win.wash(theme.colors.green, win.lineAlpha)
                                          : (row.kind === "delete" ? win.wash(theme.foreground, theme.light ? 0.04 : 0.05) : "transparent")
                                    mark: win.wash(theme.colors.green, win.markAlpha)
                                    showMarks: row.kind === "change"
                                }
                            }
                        }
                    }
                }

            }
        }

        // A file dragged in lands on the half it is dropped on, and two
        // dropped together take both sides.
        HoverHandler {
            onPointChanged: win.hoverSide = dropZone.sideAt(point.position.x)
        }

        DropArea {
            id: dropZone
            objectName: "dropZone"
            anchors.fill: parent
            keys: ["text/uri-list"]

            // The first file's half is on the right in a right-to-left layout.
            function sideAt(x) {
                return (x < width / 2) !== win.rightToLeft ? 0 : 1
            }

            onDropped: function(drop) {
                if (!drop.hasUrls || drop.urls.length === 0)
                    return
                if (drop.urls.length === 1) {
                    backend.openPath(sideAt(drop.x), drop.urls[0].toString())
                } else {
                    backend.setIgnoredExtra(drop.urls.length > 2)
                    backend.openPath(0, drop.urls[0].toString())
                    backend.openPath(1, drop.urls[1].toString())
                }
                drop.accept()
            }

            Rectangle {
                visible: dropZone.containsDrag
                x: dropZone.drag.x < parent.width / 2 ? 0 : parent.width / 2
                width: parent.width / 2
                height: parent.height
                color: win.wash(theme.accent, 0.12)
                border.color: theme.accent
                border.width: 2
            }
        }
    }

    // Scroll to zoom, drag to move, click a difference to go to it.
    component PictureMouse: MouseArea {
        anchors.fill: parent
        enabled: backend.sameImageSize
        property real lastX: 0
        property real lastY: 0
        property bool moved: false
        cursorShape: pictures.magnify > 1 ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor
        onPressed: function(mouse) { lastX = mouse.x; lastY = mouse.y; moved = false }
        onPositionChanged: function(mouse) {
            if (!pressed)
                return
            if (!moved && Math.abs(mouse.x - lastX) + Math.abs(mouse.y - lastY) < 4)
                return
            moved = true
            pictures.dragging = true
            pictures.panBy(parent, mouse.x - lastX, mouse.y - lastY)
            lastX = mouse.x
            lastY = mouse.y
        }
        onReleased: function(mouse) {
            pictures.dragging = false
            if (moved)
                return
            const hit = pictures.boxAt(parent, mouse.x, mouse.y)
            if (hit >= 0) {
                win.zoomBox = hit
                pictures.manual = false
            }
        }
        onCanceled: pictures.dragging = false
        onWheel: function(wheel) {
            pictures.zoomAt(parent, wheel.x, wheel.y, Math.pow(1.2, wheel.angleDelta.y / 120))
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
                if (pane.lineNumber <= 0)
                    return ""
                // The language's digits, but no thousands separator: a line
                // number is a label, and the gutter is sized by its digits.
                const locale = Qt.locale()
                locale.numberOptions = Locale.OmitGroupSeparator
                return Number(pane.lineNumber).toLocaleString(locale, 'f', 0)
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

        // A tab runs to the next multiple of four columns, counted from the
        // start of the line. Text would otherwise measure it from the start
        // of its own segment, and to a stop eighty pixels wide.
        function untabbed(part, column) {
            if (part.indexOf("\t") < 0)
                return part
            let out = ""
            for (let i = 0; i < part.length; ++i) {
                if (part[i] === "\t")
                    out += " ".repeat(4 - (column + out.length) % 4)
                else
                    out += part[i]
            }
            return out
        }

        function segments() {
            const text = pane.lineText.length > 10000 ? pane.lineText.substring(0, 10000) : pane.lineText
            const marks = pane.showMarks ? pane.marks : []
            if (!marks || marks.length === 0)
                return [{ text: pane.untabbed(text, 0), marked: false }]
            const out = []
            const push = function(part, marked) {
                let column = 0
                for (let i = 0; i < out.length; ++i)
                    column += out[i].text.length
                out.push({ text: pane.untabbed(part, column), marked: marked })
            }
            let at = 0
            for (let i = 0; i < marks.length; ++i) {
                const start = marks[i].start
                if (start >= text.length)
                    break
                const end = Math.min(text.length, start + marks[i].length)
                if (start > at)
                    push(text.substring(at, start), false)
                if (end > start)
                    push(text.substring(start, end), true)
                at = end
            }
            if (at < text.length)
                push(text.substring(at), false)
            return out.length === 0 ? [{ text: pane.untabbed(text, 0), marked: false }] : out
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
        height: Math.min(helpColumn.implicitHeight + 48, win.height - 80)
        Material.roundedScale: theme.radius
        // Material dims with a fixed gray, which washes a dark theme out.
        Overlay.modal: Rectangle { color: win.wash(theme.light ? theme.foreground : "black", 0.5) }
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
                text: qsTr("Shortcuts")
                font.bold: true
                font.pixelSize: theme.textSize + 2
                Layout.bottomMargin: 4
            }

            Repeater {
                model: [
                    { keys: "1", action: qsTr("Choose the first file") },
                    { keys: "2", action: qsTr("Choose the second file") },
                    { keys: "Space", action: qsTr("Choose a file, or the next difference") },
                    { keys: "N", action: qsTr("Next difference") },
                    { keys: "P", action: qsTr("Previous difference") },
                    { keys: "Escape", action: qsTr("Show the whole picture") },
                    { keys: "B", action: qsTr("Next view") },
                    { keys: "Left / Right", action: qsTr("Move the wipe") },
                    { keys: "Down", action: qsTr("Move down a line") },
                    { keys: "Up", action: qsTr("Move up a line") },
                    { keys: "Scroll / Drag", action: qsTr("Zoom and move a picture") },
                    { keys: "T", action: qsTr("How different a pixel must be") },
                    { keys: "W", action: qsTr("Ignore changes in spacing") },
                    { keys: "Ctrl+V", action: qsTr("Paste a file, picture or text") },
                    { keys: "Ctrl+C", action: qsTr("Copy the difference") },
                    { keys: "Ctrl+S", action: qsTr("Save the marked pictures") },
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
