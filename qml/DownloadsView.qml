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
                        visible: model.status === "progress" || model.status === "paused" || (model.status === "cut" && model.received > 0)
                        implicitHeight: 4
                        radius: 2
                        color: Theme.alpha(Theme.text, 0.1)
                        Rectangle {
                            height: parent.height
                            radius: 2
                            color: model.status === "paused" || model.status === "cut" ? Theme.subtext : Theme.accent
                            width: model.total > 0 ? parent.width * Math.min(1, model.received / model.total) : 0
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        color: model.status === "failed" ? Theme.danger : Theme.subtext
                        font.pixelSize: Theme.px(11)
                        readonly property string amount: view.app.formatBytes(model.received) + (model.total > 0 ? " of " + view.app.formatBytes(model.total) : "")
                        text: model.status === "done" ? view.app.formatBytes(model.total || model.received) + " · Done"
                            : model.status === "cancelled" ? "Cancelled"
                            : model.status === "failed" ? (model.reason ? "Failed: " + model.reason : "Failed")
                            : model.status === "cut" ? (model.reason !== "" ? model.reason : "Stopped at " + amount)
                            : model.asking ? amount + " · Choose where to save it"
                            : amount + (model.status === "paused" ? " · Paused" : "") + (model.reason !== "" ? " · " + model.reason : "")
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
                // Stopped when Hermod closed, or a continued one that stopped.
                IconButton {
                    visible: model.status === "cut"
                    icon: "play"
                    tip: model.received > 0 ? "Continue" : "Download again"
                    onClicked: view.app.resumeDownload(model.did)
                }
                // Cut off by the connection: the engine can try again.
                IconButton {
                    visible: model.status === "failed" && model.url !== "" && model.job === 0
                    icon: "reload"
                    tip: "Try again"
                    onClicked: view.app.resumeDownload(model.did)
                }
                IconButton {
                    visible: model.status === "progress" || model.status === "paused" || model.status === "cut"
                    icon: "close"
                    iconSize: 13
                    tip: model.status === "cut" ? "Remove" : "Cancel"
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
            text: Prefs.values.downloadFolder !== "" ? "Open the downloads folder" : "Open Downloads folder"
            onClicked: Qt.openUrlExternally("file://" + view.app.downloadFolder)
        }
        Btn {
            text: "Clear list"
            enabled: list.count > 0
            onClicked: view.app.clearFinishedDownloads()
        }
    }
}
