// Memory and processor (side panel): open tabs and extensions with what they
// use, to put a tab to sleep or close it. Pages of the same site can share a
// process; they're shown together, since the computer counts them together.
import QtQuick
import QtQuick.Layouts
import Hermod

Flickable {
    id: view

    property var browser
    readonly property var app: browser ? browser.app : null
    property string sortBy: "memory"
    // What's listed, which changes rarely: [{ key, kind, tabs, extensions }].
    property var rows: []
    // Their numbers, every two seconds: key -> { memory, cpu }.
    property var numbers: ({})
    property var totals: ({ memory: 0, cpu: -1 })
    property var computer: Usage.system()
    property int sleeping: 0
    property string note: ""
    property var known: []
    property string shape: ""
    property real sortedAt: 0

    contentHeight: column.implicitHeight + 8
    clip: true

    Timer {
        interval: 2000
        repeat: true
        running: view.visible && view.app !== null
        triggeredOnStart: true
        onTriggered: view.refresh()
    }

    function idOf(t) {
        let i = known.indexOf(t)
        if (i < 0) {
            known.push(t)
            i = known.length - 1
        }
        return i
    }
    function add(list) {
        let memory = 0, cpu = -1
        for (const p of list) {
            if (p.memory > 0)
                memory += p.memory
            if (p.cpu >= 0)
                cpu = Math.max(cpu, 0) + p.cpu
        }
        return { memory: memory, cpu: cpu }
    }
    function refresh() {
        const procs = Usage.sample()
        const byPid = {}
        for (const p of procs)
            byPid[p.pid] = p
        const claimed = {}
        const groups = []
        const byGroup = {}
        let asleep = 0
        for (const w of app.windows) {
            for (const t of w.tabs) {
                const pid = t.view ? t.view.renderProcessPid : 0
                if (pid > 0 && byPid[pid]) {
                    if (!byGroup[pid]) {
                        byGroup[pid] = { key: "p" + pid, kind: "tabs", pids: [pid], tabs: [] }
                        groups.push(byGroup[pid])
                    }
                    byGroup[pid].tabs.push(t)
                    claimed[pid] = true
                } else if (!t.isNewTab && t.asleep) {
                    asleep++
                }
            }
        }
        // Extensions run in page processes of their own, which this engine
        // doesn't mark: with service workers and developer tools, they're the
        // page processes no tab has, counted together.
        const background = procs.filter(p => p.kind === "extension" || (p.kind === "renderer" && !claimed[p.pid])).map(p => p.pid)
        const on = (app.extensions || []).filter(e => e.enabled)
        if (background.length > 0 || on.length > 0)
            groups.push({ key: "background", kind: "background", pids: background, tabs: [], extensions: on })
        groups.push({ key: "hermod", kind: "hermod", tabs: [],
                      pids: procs.filter(p => p.kind !== "renderer" && p.kind !== "extension").map(p => p.pid) })

        const n = {}
        for (const g of groups)
            n[g.key] = add(g.pids.map(pid => byPid[pid]).filter(p => !!p))
        numbers = n
        totals = add(procs)
        sleeping = asleep
        if (Backend.debugConsole())
            console.log("[usage]", procs.length, "processes,", Math.round(totals.memory / 1048576), "MB,",
                        groups.map(g => g.key + ":" + Math.round(n[g.key].memory / 1048576) + "MB/"
                                   + (n[g.key].cpu < 0 ? "-" : n[g.key].cpu.toFixed(1) + "%")
                                   + (g.tabs.length > 0 ? "[" + g.tabs.map(t => Backend.host(t.url) || "new").join(",") + "]" : "")).join(" "))

        // Listed again (which rebuilds the rows) only when what's there changed,
        // or every 10 s for the order, and not while a button in it is in use.
        const value = g => sortBy === "cpu" ? Math.max(n[g.key].cpu, 0) : n[g.key].memory
        const fixed = groups.filter(g => g.kind === "hermod")
        const sorted = groups.filter(g => g.kind !== "hermod").sort((a, b) => value(b) - value(a)).concat(fixed)
        const newShape = groups.map(g => g.key + ":" + g.tabs.map(t => idOf(t)).join(",") + ":" + (g.extensions || []).map(e => e.id).join(",")).sort().join("|")
        const busy = hover.hovered || (browser && browser.activeFocusItem && within(browser.activeFocusItem))
        if (newShape !== shape || (!busy && Date.now() - sortedAt > 10000)) {
            shape = newShape
            sortedAt = Date.now()
            rows = sorted
        }
    }
    function within(item) {
        for (let p = item; p; p = p.parent)
            if (p === column)
                return true
        return false
    }
    function resort(by) {
        sortBy = by
        shape = ""
        refresh()
    }
    function mb(bytes) {
        return bytes > 0 ? app.formatBytes(bytes) : "–"
    }
    function percent(cpu) {
        return cpu < 0 ? "–" : cpu < 1 && cpu > 0 ? "<1%" : Math.round(cpu) + "%"
    }
    function closeTab(t) {
        if (!t)
            return
        note = ""
        t.browser.askToClose(t, () => {
            view.shape = ""
            view.refresh()
        })
    }
    function sleepTab(t) {
        // The memory of a shared process is freed when all of its tabs sleep.
        const pid = t.view ? t.view.renderProcessPid : 0
        const title = t.title || "New tab"
        t.sleepNow(function (r) {
            let awake = 0
            if (pid > 0)
                for (const w of app.windows)
                    for (const x of w.tabs)
                        if (x !== t && x.view && x.view.renderProcessPid === pid && !x.asleep)
                            awake++
            note = r === "typed" ? "“" + title + "” has text typed in it: it's paused, but stays in memory so the text isn't lost"
                 : r !== "unloaded" ? ""
                 : awake === 0 ? "“" + title + "” is asleep: it loads again when you go back to it"
                 : "“" + title + "” is asleep. It shares its process with " + (awake === 1 ? "another tab" : awake + " other tabs")
                   + ", so the memory is freed when " + (awake === 1 ? "that one sleeps" : "they sleep") + " too"
            refresh()
        })
    }

    HoverHandler { id: hover }

    component Numbers: RowLayout {
        property string key
        spacing: 10
        Text {
            Layout.preferredWidth: 64
            horizontalAlignment: Text.AlignRight
            text: view.numbers[parent.key] ? view.mb(view.numbers[parent.key].memory) : "–"
            color: Theme.text
            font.pixelSize: Theme.px(12)
            font.features: { "tnum": 1 }
        }
        Text {
            Layout.preferredWidth: 38
            horizontalAlignment: Text.AlignRight
            text: view.numbers[parent.key] ? view.percent(view.numbers[parent.key].cpu) : "–"
            color: Theme.subtext
            font.pixelSize: Theme.px(12)
            font.features: { "tnum": 1 }
        }
    }

    ColumnLayout {
        id: column
        width: view.width
        spacing: 6

        // All of Hermod, against the computer.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: totalColumn.implicitHeight + 20
            radius: 10
            color: Theme.alpha(Theme.text, 0.05)
            ColumnLayout {
                id: totalColumn
                anchors.fill: parent
                anchors.margins: 10
                spacing: 4
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "Hermod uses " + view.mb(view.totals.memory) + " of memory"
                          + (view.computer.memory > 0 ? ", " + Math.max(1, Math.round(view.totals.memory * 100 / view.computer.memory)) + "% of this computer's " + view.mb(view.computer.memory) : "")
                    color: Theme.text
                    font.pixelSize: Theme.px(13)
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "Processor: " + view.percent(view.totals.cpu) + (view.computer.cores > 1 ? " (100% is one of its " + view.computer.cores + " cores working all the time)" : "")
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
                Text {
                    Layout.fillWidth: true
                    visible: view.sleeping > 0
                    wrapMode: Text.WordWrap
                    text: view.sleeping === 1 ? "1 tab is asleep and uses almost nothing." : view.sleeping + " tabs are asleep and use almost nothing."
                    color: Theme.subtext
                    font.pixelSize: Theme.px(12)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 6
            Text {
                text: "Most first:"
                color: Theme.subtext
                font.pixelSize: Theme.px(12)
            }
            Btn {
                text: "Memory"
                primary: view.sortBy === "memory"
                onClicked: view.resort("memory")
            }
            Btn {
                text: "Processor"
                primary: view.sortBy === "cpu"
                onClicked: view.resort("cpu")
            }
            Item { Layout.fillWidth: true }
        }

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            visible: view.note !== ""
            wrapMode: Text.WordWrap
            text: view.note
            color: Theme.text
            font.pixelSize: Theme.px(12)
        }
        Spoken { text: view.note }

        Repeater {
            model: view.rows
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property string key: modelData.key
                readonly property string kind: modelData.kind
                readonly property var tabs: modelData.tabs
                Layout.fillWidth: true
                implicitHeight: rowColumn.implicitHeight + 14
                radius: 8
                color: Theme.alpha(Theme.text, 0.035)
                Accessible.role: Accessible.Grouping
                Accessible.name: heading.text + ", " + view.mb(view.numbers[key] ? view.numbers[key].memory : 0) + " of memory, processor "
                                 + view.percent(view.numbers[key] ? view.numbers[key].cpu : -1)

                ColumnLayout {
                    id: rowColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 10
                    anchors.rightMargin: 6
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Icon {
                            visible: row.kind !== "tabs" || row.tabs.length > 1
                            name: row.kind === "background" ? (row.modelData.extensions.length > 0 ? "puzzle" : "apps") : row.kind === "hermod" ? "gauge" : "globe"
                            color: Theme.subtext
                        }
                        Text {
                            id: heading
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: row.kind === "background" ? (row.modelData.extensions.length > 0 ? "Extensions and background pages" : "Background pages")
                                : row.kind === "hermod" ? "Hermod itself"
                                : row.tabs.length > 1 ? row.tabs.length + " tabs of " + (Backend.siteName(row.tabs[0].url) || "one site") + ", in one process"
                                : ""
                            visible: text !== ""
                            color: Theme.text
                            font.pixelSize: Theme.px(13)
                        }
                        Numbers { key: row.key; visible: row.kind !== "tabs" || row.tabs.length > 1 }
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: 24
                        visible: row.kind === "hermod"
                        wrapMode: Text.WordWrap
                        text: "The windows, graphics, network and sound"
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }

                    // The tabs: each with its buttons.
                    Repeater {
                        model: row.tabs
                        delegate: RowLayout {
                            id: tabLine
                            required property var modelData
                            readonly property var tab: modelData
                            // A tab closed a moment ago is null until the list is made again.
                            readonly property var t: tab || ({ view: null, isPrivate: false, title: "", url: "", visible: false,
                                                               asleep: false, inPip: false, isNewTab: true })
                            Layout.fillWidth: true
                            Layout.leftMargin: row.tabs.length > 1 ? 22 : 0
                            spacing: 8
                            Image {
                                Layout.preferredWidth: 16
                                Layout.preferredHeight: 16
                                source: tabLine.t.view && tabLine.t.view.icon ? tabLine.t.view.icon : ""
                                sourceSize: Qt.size(16, 16)
                                visible: status === Image.Ready
                            }
                            Icon {
                                visible: !(tabLine.t.view && tabLine.t.view.icon && String(tabLine.t.view.icon) !== "")
                                name: tabLine.t.isPrivate ? "private" : "globe"
                                color: Theme.subtext
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0
                                Text {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: tabLine.t.title || "New tab"
                                    color: Theme.text
                                    font.pixelSize: Theme.px(13)
                                }
                                Text {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: [Backend.siteName(tabLine.t.url), tabLine.t.isPrivate ? "Private" : "",
                                           tabLine.t.visible ? "In sight" : "", tabLine.t.asleep ? "Paused" : ""].filter(x => x !== "").join(" · ")
                                    visible: text !== ""
                                    color: Theme.subtext
                                    font.pixelSize: Theme.px(11)
                                }
                            }
                            Numbers { key: row.key; visible: row.tabs.length === 1 }
                            IconButton {
                                icon: "moon"
                                iconSize: 14
                                enabled: !tabLine.t.visible && !tabLine.t.inPip && !tabLine.t.isNewTab
                                tip: tabLine.t.visible ? "It's in sight: it can't sleep now" : "Put to sleep"
                                name: "Put “" + (tabLine.t.title || "New tab") + "” to sleep"
                                onClicked: if (tabLine.tab) view.sleepTab(tabLine.tab)
                            }
                            IconButton {
                                icon: "close"
                                iconSize: 12
                                tip: "Close the tab"
                                name: "Close “" + (tabLine.t.title || "New tab") + "”"
                                onClicked: view.closeTab(tabLine.tab)
                            }
                        }
                    }

                    // Extensions: which are on, each to turn off.
                    Repeater {
                        model: row.kind === "background" ? row.modelData.extensions : []
                        delegate: RowLayout {
                            id: extensionLine
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.leftMargin: 22
                            spacing: 8
                            Text {
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                text: extensionLine.modelData.name
                                color: Theme.text
                                font.pixelSize: Theme.px(12)
                            }
                            Btn {
                                text: "Turn off"
                                Accessible.name: "Turn off " + extensionLine.modelData.name
                                onClicked: {
                                    view.app.setExtensionEnabled(extensionLine.modelData, false)
                                    view.note = extensionLine.modelData.name + " is off: turn it on again in Extensions"
                                    view.shape = ""
                                }
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: 24
                        visible: row.kind === "background"
                        wrapMode: Text.WordWrap
                        text: (row.modelData.extensions || []).length > 0
                              ? "Extensions, service workers and developer tools are counted together: the system doesn't tell them apart."
                              : "Service workers and developer tools."
                        color: Theme.subtext
                        font.pixelSize: Theme.px(11)
                    }
                }
            }
        }
    }
}
