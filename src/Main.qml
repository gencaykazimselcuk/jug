import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 720
    height: 600
    minimumWidth: 560
    minimumHeight: 480
    visible: true
    title: "Jug"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    // The filter's days left move with the calendar while the app sits open.
    onActiveChanged: if (active) backend.refresh()

    // Litres in the user's number format; reads the language so it re-renders
    // on a switch.
    function litres(ml) {
        void translator.language
        return (ml / 1000).toLocaleString(Qt.locale(), 'f', ml >= 10000 ? 0 : 1)
    }

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; enabled: !aim.opened; onActivated: backend.pour(430) }
    Shortcut { sequence: "B"; enabled: !aim.opened; onActivated: backend.pour(500) }
    Shortcut { sequence: "R"; enabled: !aim.opened; onActivated: backend.refill() }
    Shortcut { sequence: "C"; enabled: !aim.opened; onActivated: backend.charged() }
    Shortcut { sequence: "F"; enabled: !aim.opened; onActivated: backend.newFilter() }
    Shortcut { sequence: "A"; enabled: !aim.opened; onActivated: aim.open() }
    Shortcut { sequence: "S"; enabled: !aim.opened && camera.state === 1; onActivated: backend.syncCamera() }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: backend.undo() }
    Shortcut { sequences: [StandardKey.Redo]; onActivated: backend.redo() }

    // The camera watches for as long as the window is open. Starting it again
    // does nothing while it runs, so this also brings it back after it was
    // unplugged, busy, or lent to the aiming picture.
    Timer {
        interval: 10000
        repeat: true
        triggeredOnStart: true
        running: camera.enabled && win.visible && !aim.opened
        onTriggered: camera.watch()
    }

    // One level: a tall bar that drains, its percentage, and what that means.
    component Gauge: ColumnLayout {
        id: gauge
        property string name
        property string title
        property int percent
        property string detail
        property string sub
        readonly property bool low: percent <= 15

        spacing: 8
        Layout.fillWidth: true
        Layout.fillHeight: true
        // Equal thirds, whatever the labels' lengths.
        Layout.preferredWidth: 1

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: gauge.title
            font.pixelSize: 16
            opacity: 0.7
            elide: Text.ElideRight
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width, 96)
                height: parent.height
                color: "transparent"
                border.color: theme.colors.selection
                border.width: 2
                radius: theme.radius

                Rectangle {
                    objectName: gauge.name + "Fill"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    height: (parent.height - 12) * gauge.percent / 100
                    color: gauge.low ? theme.colors.red : theme.accent
                    radius: Math.min(4, theme.radius)
                    Behavior on height { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                }
            }
        }

        Label {
            objectName: gauge.name + "Percent"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("%1%").arg(gauge.percent)
            font.pixelSize: 40
            font.bold: true
            color: gauge.low ? theme.colors.red : theme.foreground
        }

        Label {
            objectName: gauge.name + "Detail"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: gauge.detail
            elide: Text.ElideRight
        }

        Label {
            objectName: gauge.name + "Sub"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: gauge.sub
            opacity: 0.7
            elide: Text.ElideRight
        }
    }

    component ActionButton: Button {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        // Material.roundedScale isn't inherited, and takes a binding, not a
        // literal number.
        Material.roundedScale: theme.radius
        focusPolicy: Qt.NoFocus
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 32
            spacing: 24

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 24

                Gauge {
                    name: "water"
                    title: qsTr("Water")
                    percent: backend.waterPercent
                    detail: qsTr("%1 L left").arg(win.litres(backend.waterMl))
                    sub: qsTr("%Ln glasses left", "", backend.glassesLeft)
                }
                Gauge {
                    name: "battery"
                    title: qsTr("Battery")
                    percent: backend.batteryPercent
                    detail: qsTr("%1 L left").arg(win.litres(backend.batteryMlLeft))
                    sub: qsTr("until the next charge")
                }
                Gauge {
                    name: "filter"
                    title: qsTr("Filter")
                    percent: backend.filterPercent
                    detail: qsTr("%1 L left").arg(win.litres(backend.filterMlLeft))
                    sub: qsTr("%Ln days left", "", backend.filterDaysLeft)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ActionButton {
                    id: pourButton
                    objectName: "pourButton"
                    text: qsTr("Pour a glass")
                    highlighted: true
                    enabled: backend.waterMl > 0
                    onClicked: backend.pour(430)
                    // A highlighted button colors its caption by Material's own
                    // rule, not Material.foreground, so it can't read on every accent.
                    contentItem: Label {
                        text: pourButton.text
                        font: pourButton.font
                        color: pourButton.enabled ? theme.accentForeground : theme.foreground
                        opacity: pourButton.enabled ? 1 : 0.4
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                }
                ActionButton {
                    objectName: "refillButton"
                    text: qsTr("Refill")
                    onClicked: backend.refill()
                }
                ActionButton {
                    objectName: "chargedButton"
                    text: qsTr("Charged")
                    onClicked: backend.charged()
                }
                ActionButton {
                    objectName: "filterButton"
                    text: qsTr("New filter")
                    onClicked: backend.newFilter()
                }
                ActionButton {
                    objectName: "syncButton"
                    visible: camera.enabled
                    enabled: camera.state === 1
                    text: qsTr("Sync")
                    onClicked: backend.syncCamera()
                }
            }

            Label {
                objectName: "camera"
                Layout.fillWidth: true
                visible: camera.enabled && camera.state !== 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: camera.state === 1 && backend.cameraDoubtPercent >= 0
                        ? qsTr("Camera sees %1%, far from the estimate. Press S to sync, or A to aim again.").arg(backend.cameraDoubtPercent)
                    : camera.state === 1 ? qsTr("Camera sees the water at %1%").arg(camera.percent)
                    : camera.state === 2 ? qsTr("Camera can't see the water line. Showing the estimate.")
                    : qsTr("Camera not working: %1").arg(camera.error)
                color: camera.state === 3 ? theme.colors.red : theme.foreground
                opacity: camera.state === 3 ? 1 : 0.6
                font.pixelSize: 13
            }

            Label {
                objectName: "note"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: backend.saveError !== ""
                    ? qsTr("Could not save to %1").arg(backend.saveError)
                    : qsTr("Estimates from what you log. Press ? for the shortcuts.")
                color: backend.saveError !== "" ? theme.colors.red : theme.foreground
                opacity: backend.saveError !== "" ? 1 : 0.6
                font.pixelSize: 13
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Pour a glass (430 ml)") },
                    { keys: "B", action: qsTr("Pour a bottle (500 ml)") },
                    { keys: "R", action: qsTr("Tank refilled") },
                    { keys: "C", action: qsTr("Battery fully charged") },
                    { keys: "F", action: qsTr("New filter fitted") },
                    { keys: "A", action: qsTr("Aim the camera at the tank") },
                    { keys: "S", action: qsTr("Sync the water with the camera") },
                    { keys: "Ctrl+Z", action: qsTr("Undo") },
                    { keys: "Ctrl+Shift+Z", action: qsTr("Redo") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 112
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }

    // Shows what the camera sees, for the user to mark the tank on: the jug
    // rarely goes back to the exact spot after a refill.
    Popup {
        id: aim
        objectName: "aim"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        closePolicy: Popup.CloseOnEscape
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onAboutToShow: {
            box.visible = false
            camera.takeSnapshot()
        }

        function save() {
            if (box.visible && camera.calibrate(box.x / picture.width, box.y / picture.height,
                                                box.width / picture.width, box.height / picture.height))
                aim.close()
        }

        Shortcut { sequences: ["Return", "Enter"]; enabled: aim.opened; onActivated: aim.save() }

        ColumnLayout {
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                Layout.maximumWidth: picture.width
                wrapMode: Text.WordWrap
                text: qsTr("Drag a box over the tank: its top at the full mark, its bottom at the tank's floor, clear of the handle.")
            }

            // Sixteen to nine, as the camera's picture is, so a place in the
            // box is the same place in the picture.
            Rectangle {
                id: picture
                Layout.preferredWidth: Math.min(win.width - 96, (win.height - 240) * 16 / 9)
                Layout.preferredHeight: Layout.preferredWidth * 9 / 16
                color: theme.colors.selection
                radius: Math.min(4, theme.radius)
                clip: true
                // The picture is not text: it stays as the camera sees it.
                LayoutMirroring.enabled: false

                Image {
                    anchors.fill: parent
                    source: camera.snapshot
                    cache: false
                    fillMode: Image.Stretch
                }

                Label {
                    objectName: "aimStatus"
                    anchors.centerIn: parent
                    width: parent.width - 32
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    visible: camera.snapshot.toString() === ""
                    text: camera.snapshotError !== "" ? qsTr("Camera not working: %1").arg(camera.snapshotError)
                                                      : qsTr("Taking a picture…")
                    color: camera.snapshotError !== "" ? theme.colors.red : theme.foreground
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: camera.snapshot.toString() !== ""
                    property real startX: 0
                    property real startY: 0
                    function stretch(mouse) {
                        const x = Math.max(0, Math.min(width, mouse.x)), y = Math.max(0, Math.min(height, mouse.y))
                        box.x = Math.min(startX, x)
                        box.y = Math.min(startY, y)
                        box.width = Math.abs(x - startX)
                        box.height = Math.abs(y - startY)
                    }
                    onPressed: mouse => {
                        startX = mouse.x
                        startY = mouse.y
                        stretch(mouse)
                        box.visible = true
                    }
                    onPositionChanged: mouse => stretch(mouse)
                }

                Rectangle {
                    id: box
                    objectName: "aimBox"
                    visible: false
                    color: "transparent"
                    border.color: theme.accent
                    border.width: 2
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: aim.close()
                }
                Button {
                    id: saveButton
                    objectName: "aimSave"
                    text: qsTr("Save")
                    highlighted: true
                    enabled: box.visible && box.width > 8 && box.height > 24
                    Material.roundedScale: theme.radius
                    onClicked: aim.save()
                    contentItem: Label {
                        text: saveButton.text
                        font: saveButton.font
                        color: saveButton.enabled ? theme.accentForeground : theme.foreground
                        opacity: saveButton.enabled ? 1 : 0.4
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }
}
