// Report a problem: what goes to Hermod's GitHub page, shown before anything
// is opened. Only versions and the system are filled in; the person writes
// the rest on GitHub and sends it there themselves.
import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    readonly property string details: Backend.problemDetails()
    property bool copied: false

    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 6
        color: Theme.subtext
        font.pixelSize: Theme.px(11)
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1
    }
    component Note: Text {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        wrapMode: Text.WordWrap
        color: Theme.subtext
        font.pixelSize: Theme.px(12)
    }

    clip: true
    contentHeight: column.implicitHeight
    boundsBehavior: Flickable.StopAtBounds

    ColumnLayout {
        id: column
        width: view.width
        spacing: 8

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: "Tell Hermod's makers what went wrong. The report is written on Hermod's page on GitHub, where anyone can read it, and you need a GitHub account to send it."
            color: Theme.text
            font.pixelSize: Theme.px(13)
        }

        Heading { text: "Filled in for you" }
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            implicitHeight: detailsText.implicitHeight + 20
            radius: 8
            color: Theme.alpha(Theme.text, 0.05)
            border.color: Theme.border
            TextEdit {
                id: detailsText
                anchors.fill: parent
                anchors.margins: 10
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                text: view.details
                color: Theme.text
                selectionColor: Theme.alpha(Theme.accent, 0.4)
                font.family: "monospace"
                font.pixelSize: Theme.px(12)
                Accessible.name: "Filled in for you"
            }
        }
        Note {
            text: "The page you're on, your name and the sites you've opened are never added. You can change or remove anything on GitHub before you send it, and nothing is sent until you do."
        }

        RowLayout {
            Layout.leftMargin: 8
            Layout.topMargin: 4
            spacing: 8
            Btn {
                text: "Write the report on GitHub"
                primary: true
                onClicked: {
                    view.browser.newTab(Backend.problemReportUrl())
                    view.browser.panelPage = ""
                }
            }
            Btn {
                text: view.copied ? "Copied" : "Copy"
                onClicked: {
                    Backend.copyText(view.details, false)
                    view.copied = true
                }
            }
        }
    }
}
