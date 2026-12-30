// Shown instead of a site whose security certificate can't be trusted. Going
// back is the main choice; continuing needs "Advanced" first.
import QtQuick
import QtQuick.Layouts
import Hermod

Rectangle {
    id: warning

    property var error: null
    property bool advanced: false
    readonly property string host: error ? Backend.siteName(error.url.toString()) : ""

    function show(e) {
        error = e
        advanced = false
    }
    function goBack() {
        const e = error
        error = null
        e.rejectCertificate()
    }
    function proceed() {
        const e = error
        error = null
        e.acceptCertificate()
    }

    visible: error !== null
    z: 6
    color: Theme.surface

    MouseArea { anchors.fill: parent }

    // Scrolls where there isn't room for all of it.
    Flickable {
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, column.implicitHeight + 48)
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: column
            anchors.centerIn: parent
            width: Math.min(580, parent.width - 48)
            spacing: 14

            Icon { name: "shield"; size: 46; strokeWidth: 1.6; color: Theme.danger }
            Text {
                id: spokenText
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "This connection isn't private"
                color: Theme.text
                font.pixelSize: Theme.px(24)
                font.weight: Font.Light
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.StyledText
                text: "Hermod stopped loading <b>" + warning.host + "</b> because its security certificate can't be trusted. "
                      + "Someone may be trying to steal your passwords, messages or card details."
                color: Theme.subtext
                font.pixelSize: Theme.px(14)
            }
            Text {
                Layout.fillWidth: true
                visible: warning.advanced
                wrapMode: Text.WordWrap
                text: warning.error ? "Details: " + warning.error.description : ""
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
            }
            GridLayout {
                Layout.topMargin: 8
                // One above the other in a narrow side of a split view.
                columns: warning.width < 480 ? 1 : 3
                columnSpacing: 10
                rowSpacing: 10
                Btn {
                    text: "Go back to safety"
                    primary: true
                    onClicked: warning.goBack()
                }
                Item { visible: warning.width >= 480; Layout.fillWidth: true }
                Btn {
                    Layout.maximumWidth: warning.width - 48
                    text: warning.advanced ? "Continue to " + warning.host + " (unsafe)" : "Advanced"
                    danger: warning.advanced
                    onClicked: {
                        if (warning.advanced)
                            warning.proceed()
                        else
                            warning.advanced = true
                    }
                }
            }
        }
    }

    Spoken { text: spokenText.text }
}
