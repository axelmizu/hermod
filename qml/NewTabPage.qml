// The new-tab page: Hermod's rune over the desktop wallpaper, a search
// box, and the bookmarks and most visited sites.
import QtQuick
import QtQuick.Layouts
import QtMultimedia
import Hermod

Item {
    id: page

    property var browser
    property var tiles: []
    // The welcome shows here instead of the search box and sites.
    property bool welcome: false
    readonly property bool isPrivate: browser ? browser.privateMode : false

    function refresh() {
        const seen = {}
        const out = []
        for (const b of Store.bookmarks())
            if (!seen[b.url]) { seen[b.url] = true; out.push(b) }
        for (const h of Store.topSites(12))
            if (!seen[h.url]) { seen[h.url] = true; out.push(h) }
        tiles = out.slice(0, 8)
    }

    onVisibleChanged: if (visible) refresh()
    Component.onCompleted: refresh()
    Connections {
        target: Store
        function onBookmarksVersionChanged() { if (page.visible) page.refresh() }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.surface
    }
    // The desktop wallpaper, whatever kind it is (Backend.wallpaper): a still
    // picture or an animated GIF (a Wallpaper Engine preview) underneath, and
    // a live video wallpaper on top, muted, playing only while this page shows.
    // The screen's own wallpaper when it has one (each screen can have its own).
    readonly property string screenName: Window.window && Window.window.screen ? Window.window.screen.name : ""
    readonly property var wallpaper: {
        Backend.wallpaper       // changes to any screen's come with it
        return Backend.wallpaperFor(screenName)
    }
    onWallpaperChanged: if (Backend.debugConsole()) console.log("[wallpaper] screen", screenName, wallpaper.still)
    readonly property bool showing: visible && Window.window !== null
                                    && Window.window.visibility !== Window.Minimized
                                    && Window.window.visibility !== Window.Hidden
    readonly property bool hasWallpaper: still.status === Image.Ready
                                         || animated.status === AnimatedImage.Ready
                                         || video.visible

    Image {
        id: still
        anchors.fill: parent
        source: page.wallpaper.animated ? "" : page.wallpaper.still
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        sourceSize.width: 1920
        visible: status === Image.Ready
    }
    AnimatedImage {
        id: animated
        anchors.fill: parent
        source: page.wallpaper.animated ? page.wallpaper.still : ""
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        playing: page.showing
        visible: status === AnimatedImage.Ready
    }
    MediaPlayer {
        id: player
        // No audio output: a wallpaper stays silent. The source is dropped
        // while the page is hidden, so hidden tabs hold no video decoder.
        source: page.showing ? page.wallpaper.video : ""
        loops: MediaPlayer.Infinite
        videoOutput: video
        onSourceChanged: if (source.toString() !== "") play()
        onErrorOccurred: (error, errorString) => console.warn("Wallpaper video: " + errorString)
    }
    VideoOutput {
        id: video
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectCrop
        visible: player.playbackState === MediaPlayer.PlayingState && player.hasVideo
    }
    Rectangle {
        anchors.fill: parent
        visible: page.hasWallpaper
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.alpha(Theme.bg, page.isPrivate ? 0.7 : 0.42) }
            GradientStop { position: 1.0; color: Theme.alpha(Theme.bg, 0.85) }
        }
    }

    Loader {
        anchors.fill: parent
        active: page.welcome
        sourceComponent: Welcome {
            browser: page.browser
            Component.onCompleted: begin(Store.welcomeStep())
        }
    }

    ColumnLayout {
        visible: !page.welcome
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(24, parent.height * 0.18)
        width: Math.min(620, parent.width - 48)
        spacing: 14

        Text {
            Layout.alignment: Qt.AlignHCenter
            text: "ᚼ"
            color: page.isPrivate ? Theme.violet : Theme.accent
            font.pixelSize: 68
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: page.isPrivate ? "Private window" : "Hermod"
            color: Theme.text
            font.pixelSize: Theme.px(26)
            font.weight: Font.Light
            font.letterSpacing: 2
        }
        Text {
            Layout.fillWidth: true
            Layout.bottomMargin: 6
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: page.isPrivate
                  ? "Hermod forgets the pages, cookies and searches of private windows once you close them all. Downloads and bookmarks you make here are kept."
                  : "The messenger's road across the nine worlds"
            color: Theme.subtext
            font.pixelSize: Theme.px(13)
        }

        SearchField {
            id: search
            Layout.fillWidth: true
            implicitHeight: 48
            radius: 14
            fontSize: 15
            color: Theme.alpha(Theme.surface, 0.92)
            placeholder: "Search with " + Prefs.engine().name + " or type a web address"
            onAccepted: {
                page.browser.navigate(text)
                text = ""
            }
        }

        Grid {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 10
            visible: !page.isPrivate && page.tiles.length > 0
            columns: Math.max(1, Math.min(page.tiles.length, Math.floor((page.width - 48) / 96), 8))
            spacing: 8

            Repeater {
                model: page.tiles
                delegate: Rectangle {
                    width: 88
                    height: 92
                    radius: 12
                    color: tileArea.containsMouse ? Theme.alpha(Theme.text, 0.08) : "transparent"

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 8
                        width: 48
                        height: 48
                        radius: 14
                        color: Theme.alpha(Theme.raised, 0.95)
                        border.color: Theme.alpha(Theme.border, 0.9)
                        Text {
                            anchors.centerIn: parent
                            text: (Backend.host(modelData.url) || "?").charAt(0).toUpperCase()
                            color: Theme.accent
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 64
                        width: 80
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        text: modelData.title || Backend.siteName(modelData.url)
                        color: Theme.text
                        font.pixelSize: Theme.px(11)
                    }
                    Pressable {
                        id: tileArea
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        name: modelData.title || Backend.siteName(modelData.url)
                        description: Backend.displayUrl(modelData.url)
                        onClicked: function (mouse) {
                            if (mouse.button === Qt.MiddleButton)
                                page.browser.openInNewTab(modelData.url, true)
                        }
                        onActivated: page.browser.openUrl(modelData.url)
                    }
                    Tip { text: modelData.url; shown: tileArea.containsMouse }
                }
            }
        }
    }
}
