import QtQuick
import QtQuick.Layouts
import Hermod

ColumnLayout {
    id: view

    property var browser
    readonly property var app: browser ? browser.app : null

    spacing: 10

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 6
        model: view.app ? view.app.downloads : null

        delegate: Rectangle {
            readonly property string path: model.dir + "/" + model.fileName
            width: list.width
            height: 70
            radius: 10
            color: Theme.alpha(Theme.text, 0.05)

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 6
                spacing: 10

                Icon {
                    name: "file"
                    size: 22
                    color: model.status === "failed" || model.status === "cancelled" ? Theme.subtext : Theme.accent
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    Text {
                        Layout.fillWidth: true
                        text: model.fileName
                        elide: Text.ElideMiddle
                        color: model.status === "cancelled" ? Theme.subtext : Theme.text
                        font.pixelSize: Theme.px(13)
                        font.strikeout: model.status === "cancelled"
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        visible: model.status === "progress" || model.status === "paused"
                        implicitHeight: 4
                        radius: 2
                        color: Theme.alpha(Theme.text, 0.1)
                        Rectangle {
                            height: parent.height
                            radius: 2
                            color: model.status === "paused" ? Theme.subtext : Theme.accent
                            width: model.total > 0 ? parent.width * Math.min(1, model.received / model.total) : 0
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        color: model.status === "failed" ? Theme.danger : Theme.subtext
                        font.pixelSize: Theme.px(11)
                        text: model.status === "done" ? view.app.formatBytes(model.total || model.received) + " · Done"
                            : model.status === "cancelled" ? "Cancelled"
                            : model.status === "failed" ? (model.reason ? "Failed: " + model.reason : "Failed")
                            : view.app.formatBytes(model.received) + (model.total > 0 ? " of " + view.app.formatBytes(model.total) : "")
                              + (model.status === "paused" ? " · Paused" : "")
                    }
                }

                IconButton {
                    visible: model.status === "done"
                    icon: "external"
                    tip: "Open"
                    onClicked: Qt.openUrlExternally("file://" + parent.parent.path)
                }
                IconButton {
                    visible: model.status === "done"
                    icon: "folder"
                    tip: "Show in folder"
                    onClicked: Backend.showInFolder(parent.parent.path)
                }
                IconButton {
                    visible: model.status === "progress" || model.status === "paused"
                    icon: model.status === "paused" ? "play" : "pause"
                    tip: model.status === "paused" ? "Resume" : "Pause"
                    onClicked: model.status === "paused" ? view.app.resumeDownload(model.did) : view.app.pauseDownload(model.did)
                }
                IconButton {
                    visible: model.status === "progress" || model.status === "paused"
                    icon: "close"
                    iconSize: 13
                    tip: "Cancel"
                    onClicked: view.app.cancelDownload(model.did)
                }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: list.count === 0
            text: "Files you download appear here."
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Btn {
            Layout.fillWidth: true
            text: "Open Downloads folder"
            onClicked: Qt.openUrlExternally("file://" + Backend.downloadsDir)
        }
        Btn {
            text: "Clear list"
            enabled: list.count > 0
            onClicked: view.app.clearFinishedDownloads()
        }
    }
}
