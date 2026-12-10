import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs

ApplicationWindow {
    id: win
    visible: true
    width: 1080; height: 740
    minimumWidth: 780; minimumHeight: 620
    title: backend.name ? backend.name + " · A16 Photo Studio" : "A16 Photo Studio"
    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground
    color: theme.background
    readonly property color ink: theme.foreground
    readonly property color muted: Qt.alpha(ink, 0.66)
    readonly property color line: Qt.alpha(ink, 0.15)
    readonly property color panel: Qt.tint(theme.background, Qt.alpha(ink, 0.035))
    property string tool: "select"
    property string view: "mask"
    property bool modelMode: false
    property color swatch: "#238354"
    property string pendingAction: ""
    property bool allowClose: false
    readonly property bool ready: backend.photoVersion > 0 && !backend.busy
    readonly property bool typing: prompt.activeFocus || hexInput.activeFocus
    function ask(action) {
        if (backend.busy) return
        if (backend.dirty) { pendingAction = action; discard.open() }
        else perform(action)
    }
    function perform(action) {
        if (action === "open") backend.choose("photo")
        else { allowClose = true; win.close() }
    }
    function pickTool(value) { tool = value; view = "mask" }
    function runEdit() {
        if (modelMode) backend.apply(prompt.text, true, Number(resolution.currentText))
        else backend.apply(swatch.toString(), false)
    }
    onClosing: event => {
        if (backend.busy) event.accepted = false
        else if (backend.dirty && !allowClose) {
            event.accepted = false; pendingAction = "quit"; discard.open()
        }
    }
    Connections {
        target: backend
        function onResultReady() { win.view = "result" }
        function onPhotoReady() { win.view = "mask" }
        function onChanged() { if (!backend.hasResult && win.view === "result") win.view = "mask" }
    }
    Shortcut { sequence: "Ctrl+O"; enabled: !backend.busy; onActivated: win.ask("open") }
    Shortcut { sequence: "Ctrl+S"; enabled: win.ready && backend.hasResult; onActivated: backend.choose("save") }
    Shortcut { sequence: "Ctrl+Z"; enabled: win.ready && !win.typing; onActivated: backend.undo() }
    Shortcut { sequence: "Ctrl+Shift+Z"; enabled: win.ready && !win.typing; onActivated: backend.redo() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.ask("quit") }
    Shortcut { sequence: "B"; enabled: !win.typing; onActivated: win.pickTool("brush") }
    Shortcut { sequence: "E"; enabled: !win.typing; onActivated: win.pickTool("erase") }
    Shortcut { sequence: "W"; enabled: !win.typing; onActivated: win.pickTool("select") }
    Shortcut { sequence: "F1"; onActivated: shortcuts.open() }
    Shortcut { sequence: "Ctrl+Return"; enabled: win.ready && backend.selected && (!win.modelMode || prompt.text.trim().length > 0); onActivated: win.runEdit() }

    component Action: Button {
        Material.roundedScale: theme.radius
        font.pixelSize: 13
        topInset: 3; bottomInset: 3
    }
    component Segment: AbstractButton {
        id: seg
        property bool chosen: false
        Layout.fillWidth: true
        implicitHeight: 34
        background: Rectangle {
            radius: Math.min(5, theme.radius)
            color: seg.chosen ? Qt.alpha(theme.accent, 0.16) : seg.hovered ? Qt.alpha(win.ink,0.07) : "transparent"
            border.color: seg.chosen ? Qt.alpha(theme.accent,0.52) : "transparent"
        }
        contentItem: Label { text: seg.text; font.pixelSize: 13; font.bold: seg.chosen
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            opacity: seg.enabled ? 1 : 0.35 }
    }
    component Heading: Label { font.pixelSize: 15; font.bold: true; color: win.ink }
    component Rule: Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: win.line }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true
        RowLayout {
            Layout.fillWidth: true; Layout.preferredHeight: 62
            Layout.leftMargin: 20; Layout.rightMargin: 18; spacing: 12
            Image { source: "qrc:/a16-studio.svg"; sourceSize: Qt.size(30,30) }
            Label { text: "A16 Photo Studio"; font.bold: true; font.pixelSize: 19 }
            Item { Layout.fillWidth: true }
            Action { text: qsTr("Open photo"); enabled: !backend.busy; onClicked: win.ask("open") }
            Action { text: qsTr("Export PNG"); highlighted: true; enabled: win.ready && backend.hasResult; onClicked: backend.choose("save") }
        }
        Rule {}
        RowLayout {
            Layout.fillHeight: true; Layout.fillWidth: true; spacing: 0
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
                RowLayout {
                    Layout.fillWidth: true; Layout.preferredHeight: 48; Layout.margins: 8
                    Segment { objectName: "originalTab"; text: qsTr("Original"); chosen: win.view === "original"; onClicked: win.view = "original" }
                    Segment { objectName: "selectionTab"; text: qsTr("Selection"); chosen: win.view === "mask"; onClicked: win.view = "mask" }
                    Segment { text: qsTr("Result"); chosen: win.view === "result"; enabled: backend.hasResult; onClicked: win.view = "result" }
                }
                Rectangle {
                    id: stage
                    Layout.fillWidth: true; Layout.fillHeight: true
                    color: theme.light ? "#deded8" : "#151716"
                    Item {
                        id: frame
                        anchors.centerIn: parent
                        readonly property real fit: Math.max(0,Math.min((stage.width-28)/Math.max(1,backend.dimensions.width),
                                                                         (stage.height-28)/Math.max(1,backend.dimensions.height)))
                        width: Math.round(backend.dimensions.width * fit)
                        height: Math.round(backend.dimensions.height * fit)
                        Image {
                            anchors.fill: parent; cache: false
                            source: !backend.photoVersion ? "" : win.view === "result" && backend.hasResult ?
                                "image://studio/result/"+backend.revision : "image://studio/photo/"+backend.photoVersion
                        }
                        Image {
                            anchors.fill: parent; opacity: 0.5; cache: false
                            source: win.view === "mask" && backend.selected ? "image://studio/mask/"+backend.revision : ""
                        }
                        MouseArea {
                            id: paint; objectName: "paint"; anchors.fill: parent
                            enabled: win.ready && win.view === "mask"; hoverEnabled: true; preventStealing: true
                            cursorShape: Qt.CrossCursor
                            onPressed: ev => {
                                forceActiveFocus()
                                if (win.tool === "select") backend.selectAt(ev.x/width, ev.y/height, tolerance.value)
                                else backend.beginStroke(ev.x/width, ev.y/height, brush.value/2, win.tool === "erase")
                            }
                            onPositionChanged: ev => { if (pressed && win.tool !== "select") backend.extendStroke(ev.x/width,ev.y/height) }
                            onReleased: backend.endStroke()
                            onCanceled: backend.endStroke()
                            Rectangle {
                                visible: paint.containsMouse && win.tool !== "select"
                                x: paint.mouseX-width/2; y: paint.mouseY-height/2
                                width: Math.max(2,brush.value*frame.fit); height: width; radius: width/2
                                color: "transparent"; border.color: "white"
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.leftMargin: 14; Layout.rightMargin: 14; Layout.preferredHeight: 39
                    Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: backend.name; font.pixelSize: 12 }
                    Label { text: backend.photoVersion ? backend.dimensions.width+" × "+backend.dimensions.height : ""; color: win.muted; font.pixelSize: 12 }
                }
            }
            Rectangle { Layout.fillHeight: true; implicitWidth: 1; color: win.line }
            Rectangle {
                Layout.preferredWidth: 305; Layout.fillHeight: true; color: win.panel
                ScrollView {
                    id: scroll; anchors.fill: parent; clip: true; contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ColumnLayout {
                        width: scroll.availableWidth-36; x: 18; spacing: 9
                        Item { implicitHeight: 6 }
                        RowLayout {
                            Layout.fillWidth: true
                            Heading { text: qsTr("Selection tools"); Layout.fillWidth: true }
                            ToolButton { text: "↶"; Accessible.name: qsTr("Undo"); enabled: win.ready && backend.canUndo; onClicked: backend.undo() }
                            ToolButton { text: "↷"; Accessible.name: qsTr("Redo"); enabled: win.ready && backend.canRedo; onClicked: backend.redo() }
                        }
                        RowLayout {
                            Layout.fillWidth: true; spacing: 3
                            Segment { text: qsTr("Select"); chosen: win.tool === "select"; onClicked: win.pickTool("select") }
                            Segment { text: qsTr("Brush"); chosen: win.tool === "brush"; onClicked: win.pickTool("brush") }
                            Segment { text: qsTr("Erase"); chosen: win.tool === "erase"; onClicked: win.pickTool("erase") }
                        }
                        Label { text: win.tool === "select" ? qsTr("Click the garment to select connected colors.") : qsTr("Drag on the photo to refine the mask.")
                            wrapMode: Text.Wrap; Layout.fillWidth: true; font.pixelSize: 12; color: win.muted }
                        RowLayout {
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; text: win.tool === "select" ? qsTr("Tolerance") : qsTr("Brush size"); font.pixelSize: 13 }
                            Label { text: win.tool === "select" ? Math.round(tolerance.value) : Math.round(brush.value)+" px"; color: win.muted }
                        }
                        Slider { id: tolerance; visible: win.tool === "select"; Layout.fillWidth: true; from: 1; to: 100; value: 40; stepSize: 1; Accessible.name: qsTr("Tolerance") }
                        Slider { id: brush; visible: win.tool !== "select"; Layout.fillWidth: true; from: 1; to: Math.max(80,backend.dimensions.width/8); value: 18; stepSize: 1; Accessible.name: qsTr("Brush size") }
                        RowLayout {
                            Layout.fillWidth: true; spacing: 1
                            Action { flat: true; text: qsTr("Load mask"); enabled: win.ready; onClicked: backend.choose("mask") }
                            Action { flat: true; text: qsTr("Save mask"); enabled: win.ready && backend.selected; onClicked: backend.choose("saveMask") }
                            Action { flat: true; text: qsTr("Clear"); enabled: win.ready && backend.selected; onClicked: backend.clearMask() }
                        }
                        Rule {}
                        Heading { text: qsTr("Edit selection") }
                        RowLayout {
                            Layout.fillWidth: true; spacing: 3
                            Segment { text: qsTr("Color"); chosen: !win.modelMode; onClicked: win.modelMode = false }
                            Segment { objectName: "modelTab"; text: "Ideogram"; chosen: win.modelMode; onClicked: win.modelMode = true }
                        }
                        RowLayout {
                            visible: !win.modelMode; Layout.fillWidth: true; spacing: 8
                            Repeater {
                                model: ["#238354","#254ca0","#b15338","#703c86","#ddba53","#383c41"]
                                delegate: AbstractButton {
                                    required property string modelData
                                    implicitWidth: 30; implicitHeight: 30
                                    Accessible.name: modelData
                                    onClicked: win.swatch = modelData
                                    background: Rectangle { radius: width/2; color: modelData; border.width: win.swatch.toString()===modelData ? 3 : 1; border.color: win.swatch.toString()===modelData ? win.ink : win.line }
                                }
                            }
                        }
                        RowLayout {
                            visible: !win.modelMode; Layout.fillWidth: true
                            Action { text: qsTr("Pick color"); onClicked: { picker.selectedColor=win.swatch; picker.open() } }
                            TextField { id: hexInput; text: win.swatch.toString(); Layout.fillWidth: true; selectByMouse: true
                                validator: RegularExpressionValidator { regularExpression: /#[a-fA-F0-9]{6}/ }
                                onEditingFinished: { if (acceptableInput) win.swatch=text; text=Qt.binding(() => win.swatch.toString()) }
                                Accessible.name: qsTr("Hex color") }
                        }
                        TextArea {
                            id: prompt; objectName: "prompt"; visible: win.modelMode; Layout.fillWidth: true
                            placeholderText: qsTr("Describe the change…"); wrapMode: TextEdit.Wrap
                            implicitHeight: 85; selectByMouse: true
                        }
                        RowLayout {
                            visible: win.modelMode; Layout.fillWidth: true
                            Label { text: qsTr("Model size"); Layout.fillWidth: true }
                            ComboBox { id: resolution; model: ["256","384","512"]; Accessible.name: qsTr("Model size") }
                        }
                        Action { objectName: "apply"; text: win.modelMode ? qsTr("Generate edit") : qsTr("Apply color"); highlighted: true; Layout.fillWidth: true
                            enabled: win.ready && backend.selected && (!win.modelMode || prompt.text.trim().length>0)
                            onClicked: win.runEdit() }
                        BusyIndicator { running: backend.busy; visible: running; Layout.alignment: Qt.AlignHCenter; implicitWidth: 32; implicitHeight: 32 }
                        Label { visible: text.length>0; text: backend.status; color: win.muted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; font.pixelSize: 12 }
                        Item { implicitHeight: 10 }
                    }
                }
            }
        }
    }
    Dialogs.ColorDialog { id: picker; title: qsTr("Fabric color"); onAccepted: win.swatch = selectedColor }
    Dialog { id: discard; anchors.centerIn: Overlay.overlay; modal: true; title: qsTr("Discard unsaved work?")
        standardButtons: Dialog.Discard | Dialog.Cancel; onDiscarded: win.perform(win.pendingAction) }
    Dialog { id: shortcuts; anchors.centerIn: Overlay.overlay; modal: true; title: qsTr("Keyboard shortcuts"); standardButtons: Dialog.Close
        Label { text: qsTr("W  Select    B  Brush    E  Erase\nCtrl+O  Open    Ctrl+S  Export PNG\nCtrl+Z  Undo    Ctrl+Shift+Z  Redo\nCtrl+Enter  Apply    Ctrl+Q  Quit"); lineHeight: 1.5 } }
}
