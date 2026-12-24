// Site permissions: what each site was allowed or blocked. Qt keeps the
// answers for notifications, location, the clipboard and local fonts (on
// disk; for private windows in memory, until the last one closes) and asks for the
// camera, microphone, screen and mouse lock every time. Here they can be
// switched or forgotten, so the site has to ask again.
import QtQuick
import QtQuick.Layouts
import QtWebEngine
import Hermod

Flickable {
    id: view

    property var browser
    property int version: 0
    // The open tab's: a tab of a colour (Main.containers) has its own.
    readonly property var colour: browser && browser.currentTab ? browser.currentTab.containerInfo : null
    readonly property var profile: browser && browser.currentTab ? browser.currentTab.profile : browser ? browser.profile : null

    // [{ origin, host, permissions: [WebEnginePermission] }], by site name.
    readonly property var sites: {
        version
        if (!profile)
            return []
        const byOrigin = {}
        for (const p of profile.listAllPermissions()) {
            if (!p.isValid || p.state === WebEnginePermission.State.Ask)
                continue
            const origin = p.origin.toString()
            if (!byOrigin[origin])
                byOrigin[origin] = { origin: origin, host: origin.replace(/^https:\/\//, "").replace(/\/$/, ""), permissions: [] }
            byOrigin[origin].permissions.push(p)
        }
        const out = Object.values(byOrigin)
        out.sort((a, b) => a.host.localeCompare(b.host))
        return out
    }

    // A change reaches the profile a moment later: read the list again then.
    function changed() {
        version++
        refreshTimer.restart()
    }
    Timer {
        id: refreshTimer
        interval: 250
        onTriggered: view.version++
    }

    function label(type) {
        switch (type) {
        case WebEnginePermission.PermissionType.MediaAudioCapture: return "Microphone"
        case WebEnginePermission.PermissionType.MediaVideoCapture: return "Camera"
        case WebEnginePermission.PermissionType.MediaAudioVideoCapture: return "Camera and microphone"
        case WebEnginePermission.PermissionType.Notifications: return "Notifications"
        case WebEnginePermission.PermissionType.Geolocation: return "Location"
        case WebEnginePermission.PermissionType.ClipboardReadWrite: return "Read what you copied"
        case WebEnginePermission.PermissionType.LocalFontsAccess: return "Fonts on this computer"
        }
        return "Other"
    }

    clip: true
    contentHeight: column.implicitHeight
    boundsBehavior: Flickable.StopAtBounds

    ColumnLayout {
        id: column
        width: view.width
        spacing: 6

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            wrapMode: Text.WordWrap
            text: view.browser && view.browser.privateMode
                  ? "Private windows' answers to sites. They're never saved, and are gone when you close the last private window."
                  : (view.colour ? "In " + view.colour.name + " tabs: " : "")
                    + "What you allowed or blocked for each site. Switch it here, or forget it so the site has to ask again. Camera and microphone are asked for every time."
                    + (view.colour ? " Tabs of other colours, and those without one, have their own." : "")
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }

        Repeater {
            model: view.sites
            delegate: ColumnLayout {
                id: site
                required property var modelData
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 2

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    spacing: 8
                    Icon { name: "globe"; size: 14; color: Theme.subtext }
                    Text {
                        Layout.fillWidth: true
                        text: site.modelData.host
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.px(13)
                        font.weight: Font.DemiBold
                    }
                }
                Repeater {
                    model: site.modelData.permissions
                    delegate: RowLayout {
                        id: row
                        required property var modelData
                        // Asked again on each refresh: the listed state doesn't follow changes.
                        readonly property bool allowed: {
                            view.version
                            return view.profile.queryPermission(modelData.origin, modelData.permissionType).state
                                    === WebEnginePermission.State.Granted
                        }
                        Layout.fillWidth: true
                        Layout.leftMargin: 30
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                Layout.fillWidth: true
                                text: view.label(row.modelData.permissionType)
                                color: Theme.text
                                font.pixelSize: Theme.px(13)
                            }
                            Text {
                                text: row.allowed ? "Allowed" : "Blocked"
                                color: row.allowed ? Theme.success : Theme.subtext
                                font.pixelSize: Theme.px(11)
                            }
                        }
                        ToggleSwitch {
                            name: view.label(row.modelData.permissionType) + " for " + row.modelData.origin
                            checked: row.allowed
                            onToggled: {
                                const p = view.profile.queryPermission(row.modelData.origin, row.modelData.permissionType)
                                const allowed = p.state === WebEnginePermission.State.Granted
                                if (Backend.debugConsole())
                                    console.log("[permissions] switch:", p.origin, allowed ? "allowed -> block" : "blocked -> allow")
                                if (allowed)
                                    p.deny()
                                else
                                    p.grant()
                                view.changed()
                            }
                        }
                        IconButton {
                            icon: "trash"
                            iconSize: 14
                            tip: "Forget: the site asks again"
                            onClicked: {
                                view.profile.queryPermission(row.modelData.origin, row.modelData.permissionType).reset()
                                view.changed()
                            }
                        }
                    }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.topMargin: 6
            visible: view.sites.length === 0
            wrapMode: Text.WordWrap
            text: "No site has asked for anything yet. When one asks to send notifications, know your location or read what you copied, your answer is remembered and shows up here."
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
        }
    }
}
