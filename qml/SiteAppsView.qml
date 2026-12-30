// Site apps (SiteApps, in C++): makes an app of the open page, and opens or
// removes the ones there are.
import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    readonly property var tab: browser ? browser.currentTab : null
    // The page that could become an app: "" in private windows and site apps.
    readonly property string page: browser && browser.ordinary && browser.panelPage === "siteapps" && tab
                                   && /^https?:\/\//i.test(tab.url) ? tab.url : ""
    property var found: null            // what SiteApps.looked told about it
    property string problem: ""
    property string removing: ""
    readonly property var installed: found ? SiteApps.list.find(a => a.url === found.url) || null : null

    readonly property string pageSays: "(function () {"
        + "const links = [...document.querySelectorAll('link[rel]')].slice(0, 300);"
        + "const is = (l, r) => String(l.rel).toLowerCase().split(/\\s+/).includes(r);"
        + "const meta = n => { const m = document.querySelector('meta[name=\"' + n + '\"],meta[property=\"' + n + '\"]'); return m ? String(m.content).slice(0, 200) : '' };"
        + "const manifest = links.find(l => is(l, 'manifest'));"
        + "const apple = l => is(l, 'apple-touch-icon') || is(l, 'apple-touch-icon-precomposed');"
        + "return JSON.stringify({ manifest: manifest ? String(manifest.href) : '',"
        + " name: meta('application-name') || meta('apple-mobile-web-app-title') || meta('og:site_name'),"
        + " icons: links.filter(l => is(l, 'icon') || apple(l)).slice(0, 20).map(l => ({ src: String(l.href), sizes: String(l.getAttribute('sizes') || ''), apple: apple(l) })) })"
        + "})()"

    // Once the page is there: it says what it is. Some never finish loading.
    readonly property bool loading: page !== "" && tab.view.loading
    onPageChanged: {
        found = null
        problem = ""
        if (page !== "" && !loading)
            lookAtPage()
    }
    onLoadingChanged: if (!loading && page !== "") lookAtPage()
    Timer {
        interval: 4000
        running: view.loading && !view.found
        onTriggered: view.lookAtPage()
    }
    function lookAtPage() {
        const url = page, title = tab.title
        tab.view.runJavaScript(pageSays, 1 /* ApplicationWorld */, function (says) {
            if (url === view.page)
                SiteApps.look(url, title, typeof says === "string" ? says : "{}")
        })
    }
    Connections {
        target: SiteApps
        function onLooked(details) {
            if (Backend.debugConsole())
                console.log("[siteapps] found", details.name, details.url, "icon", details.size)
            if (Backend.host(details.page) !== Backend.host(view.page))
                return
            view.found = details
            nameInput.text = details.name
        }
    }
    function install() {
        const name = nameInput.text, url = found.url
        tile.grabToImage(function (grab) {
            const r = SiteApps.install(name, url, grab.image)
            view.problem = r.error || ""
            if (Backend.debugConsole())
                console.log("[siteapps] install", JSON.stringify(r))
        }, Qt.size(256, 256))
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
            wrapMode: Text.WordWrap
            text: "A site app has a window of its own and a place in the app menu. It shares this profile's logins."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Rectangle {
            visible: view.page !== ""
            Layout.fillWidth: true
            Layout.topMargin: 4
            implicitHeight: pageColumn.implicitHeight + 24
            radius: 10
            color: Theme.alpha(Theme.text, 0.05)
            ColumnLayout {
                id: pageColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                spacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    // What's shown here is the icon that is saved: the site's,
                    // or its small one or first letter on a tile.
                    Item {
                        id: tile
                        readonly property bool large: !!view.found && view.found.size >= 96
                        readonly property string small: !view.found || large ? "" : view.found.icon || (view.tab ? String(view.tab.view.icon) : "")
                        readonly property bool ready: !!view.found && (large ? largeImage.status === Image.Ready
                                                                             : smallImage.status !== Image.Loading)
                        implicitWidth: 52
                        implicitHeight: 52
                        Image {
                            id: largeImage
                            anchors.fill: parent
                            visible: tile.large
                            source: tile.large ? view.found.icon : ""
                            fillMode: Image.PreserveAspectFit
                            mipmap: true
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: !tile.large
                            radius: width * 0.22
                            color: "#2B3340"
                            Image {
                                id: smallImage
                                anchors.centerIn: parent
                                width: parent.width * 0.56
                                height: width
                                source: tile.small
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                            }
                            Text {
                                anchors.centerIn: parent
                                visible: smallImage.status !== Image.Ready
                                textFormat: Text.PlainText
                                text: nameInput.text.trim().substring(0, 1).toUpperCase()
                                color: "#E5E9F0"
                                font.pixelSize: parent.height * 0.5
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 32
                            radius: 8
                            color: Theme.alpha(Theme.text, 0.05)
                            border.color: nameInput.activeFocus ? Theme.accent : Theme.alpha(Theme.border, 0.8)
                            TextInput {
                                id: nameInput
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                verticalAlignment: TextInput.AlignVCenter
                                clip: true
                                selectByMouse: true
                                maximumLength: 60
                                color: Theme.text
                                selectionColor: Theme.alpha(Theme.accent, 0.45)
                                selectedTextColor: Theme.text
                                font.pixelSize: Theme.px(13)
                                onAccepted: if (installButton.enabled) view.install()
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: view.found ? Backend.displayUrl(view.found.url) : "Looking for its name and icon…"
                            elide: Text.ElideRight
                            color: Theme.subtext
                            font.pixelSize: Theme.px(11)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        visible: view.problem !== "" || !!view.installed
                        wrapMode: Text.WordWrap
                        text: view.problem || "It's in the app menu."
                        color: view.problem !== "" ? Theme.warning : Theme.subtext
                        font.pixelSize: Theme.px(12)
                    }
                    Item { Layout.fillWidth: true; visible: view.problem === "" && !view.installed }
                    Btn {
                        visible: !!view.installed
                        text: "Open"
                        onClicked: view.browser.app.openSiteApp(view.installed.id)
                    }
                    Btn {
                        id: installButton
                        primary: !view.installed
                        text: view.installed ? "Update" : "Install this page"
                        enabled: tile.ready && nameInput.text.trim() !== ""
                        onClicked: view.install()
                    }
                }
            }
        }

        Text {
            visible: SiteApps.list.length > 0
            Layout.topMargin: 10
            text: "Installed"
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
            font.weight: Font.DemiBold
        }
        Repeater {
            model: SiteApps.list
            delegate: RowLayout {
                id: row
                required property var modelData
                readonly property bool asked: view.removing === modelData.id
                Layout.fillWidth: true
                spacing: 10
                Image {
                    source: "file://" + encodeURI(row.modelData.icon)
                    cache: false
                    sourceSize: Qt.size(64, 64)
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    fillMode: Image.PreserveAspectFit
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: row.modelData.name
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: Backend.siteName(row.modelData.url)
                        elide: Text.ElideRight
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
                Btn {
                    visible: !row.asked
                    text: "Open"
                    onClicked: view.browser.app.openSiteApp(row.modelData.id)
                }
                Btn {
                    text: row.asked ? "Really remove it?" : "Remove"
                    danger: row.asked
                    onClicked: {
                        if (row.asked) {
                            view.removing = ""
                            SiteApps.remove(row.modelData.id)
                        } else {
                            view.removing = row.modelData.id
                        }
                    }
                }
            }
        }
        Text {
            visible: SiteApps.list.length > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: "Removing an app leaves you logged in to the site."
            color: Theme.subtext
            font.pixelSize: Theme.px(11)
        }
    }
}
