// The translation of some selected text, in a little card over the page.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Hermod

Popup {
    id: card

    property var browser
    property string text: ""
    property string from: ""
    property string to: ""
    property string result: ""
    property string problem: ""
    property bool fetching: false
    property bool working: false
    property int run: 0
    readonly property var way: {
        Translator.version
        return Translator.route(from, to)
    }

    function show(selection, declared, px, py) {
        text = selection.slice(0, 5000)
        from = Translator.languageOf(text, declared)
        if (!Translator.knows(from))
            from = ""
        to = Prefs.translateInto()
        x = Math.max(8, Math.min(px, parent.width - width - 8))
        y = Math.max(8, Math.min(py, parent.height - 320))
        open()
        begin(false)
    }
    // Fetching a language waits for the button; the rest goes by itself.
    function begin(asked) {
        ++run
        browser.app.translator.forget(card)
        result = ""
        problem = ""
        working = false
        fetching = false
        if (!way.possible)
            return
        if (!way.ready) {
            if (asked) {
                fetching = true
                Translator.prepare(from, to)
            }
            return
        }
        const now = run
        // Paragraph by paragraph; the engine takes marked up text.
        const lines = text.split(/\n+/).map(l => l.trim()).filter(l => l !== "")
        if (lines.length === 0)
            return
        working = true
        browser.app.translator.translate(card, way.steps, lines.map(l => l.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")),
            function (texts, why) {
                if (now !== card.run)
                    return
                card.working = false
                if (texts)
                    card.result = texts.map(card.plain).join("\n\n")
                else {
                    card.problem = "The translator stopped. Try again."
                    Translator.refresh()
                }
            })
    }
    function plain(s) {
        const names = { amp: "&", lt: "<", gt: ">", quot: "\"", apos: "'", nbsp: "\u00a0" }
        return String(s).replace(/<[^>]*>/g, "").replace(/&(#x?[0-9a-f]+|[a-z]+);/gi, (all, e) =>
            e[0] !== "#" ? names[e.toLowerCase()] || all : String.fromCodePoint(Math.min(0x10ffff, /^#x/i.test(e) ? parseInt(e.slice(2), 16) : parseInt(e.slice(1), 10)) || 0xfffd))
    }

    parent: Overlay.overlay
    width: 380
    padding: 14
    onClosed: {
        ++run
        browser.app.translator.forget(card)
        if (fetching) {
            fetching = false
            Translator.cancel()
        }
    }

    Connections {
        target: Translator
        enabled: card.fetching
        function onPrepared(source, target) {
            if (source === card.from && target === card.to)
                card.begin(false)
        }
        function onFailed(source, target, message) {
            if (source !== card.from || target !== card.to)
                return
            card.fetching = false
            card.problem = message
        }
    }

    background: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.border
    }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            enabled: !card.fetching
            spacing: 8
            LanguagePicker {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                placeholder: "From…"
                code: card.from
                onPicked: code => { card.from = code; card.begin(false) }
            }
            Icon { name: "forward"; size: 13; color: Theme.subtext }
            LanguagePicker {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                code: card.to
                onPicked: code => { card.to = code; card.begin(false) }
            }
        }
        Flickable {
            visible: card.result !== ""
            Layout.fillWidth: true
            implicitHeight: Math.min(220, shown.implicitHeight)
            contentHeight: shown.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            TextEdit {
                id: shown
                width: parent.width - 10
                readOnly: true
                selectByMouse: true
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                text: card.result
                color: Theme.text
                selectionColor: Theme.alpha(Theme.accent, 0.45)
                selectedTextColor: Theme.text
                font.pixelSize: Theme.px(14)
            }
        }
        Text {
            visible: text !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: card.problem !== "" ? card.problem : card.working ? "Translating…" : card.from === "" ? "Which language is it in?"
                : card.from === card.to ? "It's in " + Translator.name(card.from) + " already." : ""
            color: card.problem !== "" ? Theme.danger : Theme.subtext
            font.pixelSize: Theme.px(13)
        }
        TranslateNeeds {
            visible: card.way.possible && (!card.way.ready || card.fetching)
            Layout.fillWidth: true
            from: card.from
            to: card.to
            fetching: card.fetching
        }
        RowLayout {
            spacing: 8
            Btn {
                visible: card.way.possible && !card.way.ready && !card.fetching || card.problem !== "" && !card.fetching
                Layout.fillWidth: true
                primary: true
                text: card.way.ready ? "Try again" : "Get it and translate"
                onClicked: card.begin(true)
            }
            Btn {
                visible: card.fetching
                Layout.fillWidth: true
                text: "Cancel"
                onClicked: Translator.cancel()
            }
            Btn {
                visible: card.result !== ""
                Layout.fillWidth: true
                text: "Copy"
                onClicked: {
                    Backend.copyText(card.result, false)
                    card.close()
                }
            }
        }
    }
}
