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
    property bool subtract: false
    property bool compare: false
    property bool hand: false
    property real split: 0.5
    property real zoom: 1
    property real offsetX: 0
    property real offsetY: 0
    readonly property bool comparing: compare && (view === "result" || view === "live")
    function showLive() {
        if (!backend.selected || backend.busy) return
        view = "live"
        backend.previewColor(swatch)
    }
    onSwatchChanged: if (!modelMode && backend.selected) showLive()
    function clamp(v,low,high) { return Math.max(low,Math.min(high,v)) }
    function resetZoom() { zoom = 1; offsetX = 0; offsetY = 0; hand = false }
    function setZoom(value, x, y) {
        const next = clamp(value,1,8)
        const ratio = next / zoom
        const dx = x-stage.width/2
        const dy = y-stage.height/2
        const ox = dx + (frame.x+frame.width/2-stage.width/2-dx)*ratio
        const oy = dy + (frame.y+frame.height/2-stage.height/2-dy)*ratio
        zoom = next
        offsetX = clamp(ox,-frame.limitX,frame.limitX)
        offsetY = clamp(oy,-frame.limitY,frame.limitY)
    }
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
    function pickTool(value) { hand = false; tool = value; view = "mask" }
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
        function onPhotoReady() { win.resetZoom(); win.split=0.5;win.view = "mask" }
        function onChanged() {
            if ((!backend.hasResult && win.view === "result") || (!backend.selected && win.view === "live")) win.view = "mask"
            else if (win.view === "live" && win.ready && !backend.previewAvailable) backend.previewColor(win.swatch)
        }
    }
    Shortcut { sequence: "Ctrl+O"; enabled: !backend.busy; onActivated: win.ask("open") }
    Shortcut { sequence: "Ctrl+S"; enabled: win.ready && backend.hasResult; onActivated: backend.choose("save") }
    Shortcut { sequence: "Ctrl+Z"; enabled: win.ready && !win.typing; onActivated: backend.undo() }
    Shortcut { sequence: "Ctrl+Shift+Z"; enabled: win.ready && !win.typing; onActivated: backend.redo() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.ask("quit") }
    Shortcut { sequence: "B"; enabled: !win.typing; onActivated: win.pickTool("brush") }
    Shortcut { sequence: "E"; enabled: !win.typing; onActivated: win.pickTool("erase") }
    Shortcut { sequence: "W"; enabled: !win.typing; onActivated: win.pickTool("select") }
    Shortcut { sequence: "Escape"; enabled: backend.cancellable && !picker.visible; onActivated: backend.cancelJob() }
    Shortcut { sequence: "0"; enabled: !win.typing; onActivated: win.resetZoom() }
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
        RowLayout {
            visible: backend.busy
            Layout.fillWidth: true; Layout.leftMargin: 18; Layout.rightMargin: 18
            Label { text: backend.status; Layout.fillWidth: true; elide: Text.ElideRight }
            ProgressBar { Layout.preferredWidth: 150; indeterminate: backend.stepsTotal <= 0
                from: 0; to: Math.max(1,backend.stepsTotal); value: backend.stepsDone }
            Action { objectName: "cancelJob"; visible: backend.cancellable; text: qsTr("Cancel edit"); onClicked: backend.cancelJob() }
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
                    Segment { objectName: "liveTab"; text: qsTr("Live color"); chosen: win.view === "live"; enabled: backend.selected && !backend.busy; onClicked: win.showLive() }
                    Segment { text: qsTr("Result"); chosen: win.view === "result"; enabled: backend.hasResult; onClicked: win.view = "result" }
                }
                Rectangle {
                    id: stage; clip: true
                    Layout.fillWidth: true; Layout.fillHeight: true
                    color: theme.light ? "#deded8" : "#151716"
                    Item {
                        id: frame
                        readonly property real fit: win.zoom*Math.max(0,Math.min((stage.width-28)/Math.max(1,backend.dimensions.width),
                                                                         (stage.height-28)/Math.max(1,backend.dimensions.height)))
                        width: Math.max(0,Math.round(backend.dimensions.width * fit))
                        height: Math.max(0,Math.round(backend.dimensions.height * fit))
                        readonly property real limitX: Math.max(0,(width-stage.width)/2)
                        readonly property real limitY: Math.max(0,(height-stage.height)/2)
                        x: (stage.width-width)/2+win.clamp(win.offsetX,-limitX,limitX)
                        y: (stage.height-height)/2+win.clamp(win.offsetY,-limitY,limitY)
                        Image {
                            anchors.fill: parent; cache: false
                            source: !backend.photoVersion ? "" : win.view === "result" && backend.hasResult ?
                                "image://studio/result/"+backend.revision : win.view === "live" && backend.previewAvailable ?
                                "image://studio/preview/"+backend.previewVersion : "image://studio/photo/"+backend.photoVersion
                        }
                        Item {
                            visible: win.comparing; clip: true
                            width: win.clamp(divider.x+divider.width/2-frame.x,0,frame.width); height: frame.height
                            Image { width: frame.width; height: frame.height; cache: false
                                source: parent.visible && backend.photoVersion ? "image://studio/photo/"+backend.photoVersion : "" }
                        }
                        Image {
                            anchors.fill: parent; opacity: 0.5; cache: false
                            source: win.view === "mask" && backend.selected ? "image://studio/mask/"+backend.revision : ""
                        }
                        MouseArea {
                            id: paint; objectName: "paint"; anchors.fill: parent
                            enabled: win.ready && win.view === "mask" && !win.hand; hoverEnabled: true; preventStealing: true
                            cursorShape: Qt.CrossCursor
                            onPressed: ev => {
                                forceActiveFocus()
                                if (win.tool === "select") backend.selectAt(ev.x/width, ev.y/height, tolerance.value, win.subtract !== Boolean(ev.modifiers & Qt.ShiftModifier))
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
                    MouseArea {
                        anchors.fill: parent; objectName: "panSurface"
                        acceptedButtons: win.hand ? Qt.MiddleButton | Qt.LeftButton : Qt.MiddleButton
                        cursorShape: win.hand ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.ArrowCursor
                        property point previous
                        onPressed: ev => { previous=Qt.point(ev.x,ev.y) }
                        onPositionChanged: ev => {
                            if (!pressed) return
                            win.offsetX=win.clamp(win.offsetX+ev.x-previous.x,-frame.limitX,frame.limitX)
                            win.offsetY=win.clamp(win.offsetY+ev.y-previous.y,-frame.limitY,frame.limitY)
                            previous=Qt.point(ev.x,ev.y)
                        }
                        onWheel: ev => {
                            win.setZoom(win.zoom*Math.pow(1.2,ev.angleDelta.y/120),ev.x,ev.y)
                            ev.accepted=true
                        }
                    }
                    Item {
                        id: divider; objectName: "comparisonDivider"; visible: win.comparing
                        readonly property real leftEdge: Math.max(0,frame.x)
                        readonly property real span: Math.max(1, Math.min(stage.width,frame.x+frame.width)-leftEdge)
                        width: 26; x: leftEdge+win.split*span-width/2
                        y: Math.max(0,frame.y); height: Math.min(stage.height-y,frame.height)
                        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 2; height: parent.height; color: "white" }
                        Rectangle { anchors.centerIn: parent; width: 25; height: 34; radius: 6; color: "#27302f"
                            Label { anchors.centerIn: parent; text: "↔"; color: "white" } }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.SplitHCursor
                            onPositionChanged: ev => { if (pressed) win.split=win.clamp((mapToItem(stage,ev.x,ev.y).x-divider.leftEdge)/divider.span,0,1) } }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.leftMargin: 12; Layout.rightMargin: 12; spacing: 4
                    ToolButton { text: "−"; Accessible.name: qsTr("Zoom out"); enabled: win.zoom>1; onClicked: win.setZoom(win.zoom/1.5,stage.width/2,stage.height/2) }
                    ToolButton { objectName: "zoomIn"; text: "+"; Accessible.name: qsTr("Zoom in"); enabled: win.zoom<8; onClicked: win.setZoom(win.zoom*1.5,stage.width/2,stage.height/2) }
                    Action { flat: true; text: qsTr("Fit") + " · " + Math.round(win.zoom*100)+"%"; onClicked: win.resetZoom() }
                    Action { flat: true; text: qsTr("Pan"); checkable: true; checked: win.hand; onClicked: win.hand=checked }
                    Item { Layout.fillWidth: true }
                    CheckBox { objectName: "compare"; text: qsTr("Compare"); checked: win.compare; enabled: win.view==="live" || win.view==="result"; onToggled: win.compare=checked }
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
                        RowLayout {
                            visible: win.tool === "select"; Layout.fillWidth: true
                            Segment { text: qsTr("Include"); chosen: !win.subtract; onClicked: { win.subtract=false;win.pickTool("select") } }
                            Segment { objectName: "exclude"; text: qsTr("Exclude"); chosen: win.subtract; onClicked: {win.subtract=true;win.pickTool("select")} }
                        }
                        Label { text: win.tool === "select" ? qsTr("Click connected colors. Shift reverses the tool.") : qsTr("Drag on the photo to refine the mask.")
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
                        RowLayout { Layout.fillWidth: true
                            Label { text: qsTr("Edge softness"); font.pixelSize: 13 }
                            Slider { id: feather; objectName: "feather"; Layout.fillWidth: true; from: 0; to: 24; stepSize: 1
                                enabled: win.ready && backend.selected; value: backend.softness
                                Accessible.name: qsTr("Edge softness")
                                onPressedChanged: if(!pressed) { backend.setSoftness(Math.round(value)); if(win.view==="live")win.showLive() }
                                onMoved: if(!pressed) {backend.setSoftness(Math.round(value));if(win.view==="live")win.showLive()} }
                            Label { text: Math.round(feather.value)+" px"; color: win.muted }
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
                                    onClicked: {win.swatch = modelData;win.showLive()}
                                    background: Rectangle { radius: width/2; color: modelData; border.width: win.swatch.toString()===modelData ? 3 : 1; border.color: win.swatch.toString()===modelData ? win.ink : win.line }
                                }
                            }
                        }
                        RowLayout {
                            visible: !win.modelMode; Layout.fillWidth: true
                            Action { text: qsTr("Pick color"); onClicked: { picker.original=win.swatch;picker.selectedColor=win.swatch;picker.open() } }
                            TextField { id: hexInput; text: win.swatch.toString(); Layout.fillWidth: true; selectByMouse: true
                                validator: RegularExpressionValidator { regularExpression: /#[a-fA-F0-9]{6}/ }
                                onTextEdited: if(acceptableInput)win.swatch=text
                                onEditingFinished: { if (acceptableInput) win.swatch=text; text=Qt.binding(() => win.swatch.toString()) }
                                Accessible.name: qsTr("Hex color") }
                        }
                        Slider { id: hue; objectName: "hue"; visible: !win.modelMode; Layout.fillWidth: true; from: 0; to: 1
                            Accessible.name: qsTr("Preview hue")
                            value: Math.max(0,win.swatch.hsvHue)
                            onMoved: win.swatch=Qt.hsva(value,Math.max(0.4,win.swatch.hsvSaturation),Math.max(0.35,win.swatch.hsvValue),1)
                            background: Rectangle { x: hue.leftPadding; y: hue.topPadding+hue.availableHeight/2-3
                                width: hue.availableWidth; height: 6; radius: 3
                                gradient: Gradient { orientation: Gradient.Horizontal
                                    GradientStop { position: 0; color: "#cf5858" }
                                    GradientStop { position: 0.17; color: "#d3ce59" }
                                    GradientStop { position: 0.33; color: "#58bd64" }
                                    GradientStop { position: 0.5; color: "#57bfcd" }
                                    GradientStop { position: 0.67; color: "#626ad1" }
                                    GradientStop { position: 0.83; color: "#ca63c5" }
                                    GradientStop { position: 1; color: "#cf5858" }
                                }
                            }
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

                        Label { visible: text.length>0 && !backend.busy; text: backend.status; color: win.muted; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; font.pixelSize: 12 }
                        Item { implicitHeight: 10 }
                    }
                }
            }
        }
    }
    Dialogs.ColorDialog { id: picker; title: qsTr("Fabric color"); property color original
        onSelectedColorChanged: if(visible) win.swatch=selectedColor
        onAccepted: {win.swatch=selectedColor;win.showLive()}
        onRejected: win.swatch=original }
    Dialog { id: discard; anchors.centerIn: Overlay.overlay; modal: true; title: qsTr("Discard unsaved work?")
        standardButtons: Dialog.Discard | Dialog.Cancel; onDiscarded: win.perform(win.pendingAction) }
    Dialog { id: shortcuts; anchors.centerIn: Overlay.overlay; modal: true; title: qsTr("Keyboard shortcuts"); standardButtons: Dialog.Close
        Label { text: qsTr("W  Select    B  Brush    E  Erase\nCtrl+O  Open    Ctrl+S  Export PNG\nCtrl+Z  Undo    Ctrl+Shift+Z  Redo\nCtrl+Enter  Apply    Ctrl+Q  Quit"); lineHeight: 1.5 } }
}
