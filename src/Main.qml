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
    Shortcut { sequence: "Space"; onActivated: backend.pour(430) }
    Shortcut { sequence: "B"; onActivated: backend.pour(500) }
    Shortcut { sequence: "R"; onActivated: backend.refill() }
    Shortcut { sequence: "C"; onActivated: backend.charged() }
    Shortcut { sequence: "F"; onActivated: backend.newFilter() }
    Shortcut { sequence: "V"; enabled: camera.enabled; onActivated: camera.read() }

    // The camera has no event for "the water moved", so it looks once a
    // minute, and only while the window is open.
    Timer {
        interval: 60000
        repeat: true
        triggeredOnStart: true
        running: camera.enabled && win.visible
        onTriggered: camera.read()
    }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: backend.undo() }
    Shortcut { sequences: [StandardKey.Redo]; onActivated: backend.redo() }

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
            }

            Label {
                objectName: "camera"
                Layout.fillWidth: true
                visible: camera.enabled && camera.state !== 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: camera.state === 1 ? qsTr("Camera sees the water at %1%").arg(camera.percent)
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
                    { keys: "V", action: qsTr("Read the camera now") },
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
}
