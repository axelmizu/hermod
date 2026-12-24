// Hermod's own settings, kept in ~/.config/valkyrieos/hermod.conf.
pragma Singleton
import QtQuick
import QtCore
import Hermod

QtObject {
    readonly property var engines: [
        { id: "duckduckgo", name: "DuckDuckGo", url: "https://duckduckgo.com/?q=%s" },
        { id: "google", name: "Google", url: "https://www.google.com/search?q=%s" },
        { id: "bing", name: "Bing", url: "https://www.bing.com/search?q=%s" },
        { id: "brave", name: "Brave Search", url: "https://search.brave.com/search?q=%s" },
        { id: "startpage", name: "Startpage", url: "https://www.startpage.com/do/search?q=%s" },
        { id: "ecosia", name: "Ecosia", url: "https://www.ecosia.org/search?q=%s" }
    ]

    property Settings values: Settings {
        category: "browser"
        property string searchEngine: "duckduckgo"
        property string startup: "newtab"      // or "restore"
        // Search shortcuts, as JSON: [{ key, name, url }] (empty: the first ones).
        property string searchShortcuts: ""
        property bool bookmarksBar: true
        // Ask to save the passwords of logins (Tab.loginSent).
        property bool savePasswords: true
        // Offer a made-up one in fields for a new password (Tab.offerPassword).
        property bool suggestPasswords: true
        // A card with the page's title and a picture of it, when pointing at a tab.
        property bool tabPreviews: true
        // Tabs down a sidebar at the left instead of along the title bar, and
        // that sidebar showing only their icons.
        property bool verticalTabs: false
        property bool sidebarNarrow: false
        // Tabs out of sight for a while are frozen, then unloaded (Tab.rest).
        property bool sleepTabs: true
        // http:// pages are asked for over https://, with a warning before
        // a site without it (Tab, HttpsWarning).
        property bool httpsOnly: true
        // A warning before sites on the lists of scam and malware sites
        // (ScamCheck, ScamWarning).
        property bool scamWarnings: true
        // Dark mode for websites: "off" (only sites you choose) or "all"
        // (except sites you choose); Store keeps the choices.
        property string darkWebsites: "off"
        // Spell checking as you type, in these languages (comma-separated
        // dictionary codes; empty: the system's language). See SpellCheck.
        property bool spellCheck: true
        property string spellCheckLanguages: ""
        // Media keys and the desktop's media controls work on a tab that
        // plays sound (Mpris), private windows excepted.
        property bool mediaControls: true
        // Videos don't start by themselves with sound (AutoplayGuard), except
        // on sites in autoplaySites (comma-separated).
        property bool blockAutoplay: true
        property string autoplaySites: ""
        // Reader view: its text size (the view's zoom) and font, "sans" or "serif".
        property real readerZoom: 1.0
        property string readerFont: "sans"
        // Picture-in-picture: the longer side of its window (PipWindow).
        property int pipSize: 480
        // Translation (Translator, TranslatePage): offer it for pages in other
        // languages; the language to translate into (empty: the system's);
        // languages always translated, and never offered (comma-separated).
        property bool translateOffer: true
        // Reading pages aloud (ReadAloud): off until it's wanted; the voice
        // chosen for each language (ids, comma-separated), and how fast.
        property bool readAloud: false
        // Where downloads go ("": the Downloads folder), and whether to ask
        // for each one (Main.startDownload).
        property string downloadFolder: ""
        property bool askWhereToSave: false
        // Keyboard shortcuts changed in Settings, as JSON (qml/KeyMap.qml).
        property string keyboardShortcuts: ""
        // Two fingers sideways on a touchpad: back and forward.
        property bool swipeToNavigate: true
        property string readVoices: ""
        property real readSpeed: 1
        property string translateTarget: ""
        property string translateAlways: ""
        property string translateNever: ""
        // Encrypted DNS (SecureDns): a provider's id, "custom" for the address
        // in secureDnsCustom, or empty: the network's own. Strict: never
        // the network's own instead.
        property string secureDns: ""
        property string secureDnsCustom: ""
        property bool secureDnsStrict: false
        // Global Privacy Control: tells sites not to sell or share your data.
        property bool gpc: true
        // Cookies of other sites inside a page (trackers, mostly) are refused,
        // except on sites in thirdPartyCookieSites (comma-separated).
        property bool blockThirdPartyCookies: true
        property string thirdPartyCookieSites: ""
        // Tracking taken out of links (utm_source, fbclid...; AdBlock and
        // AdGuard's URL Tracking filter), except links to the sites in
        // keepLinksSites (comma-separated).
        property bool cleanLinks: true
        property string keepLinksSites: ""
        // Forgetting sites when their last tab closes (Main.forgetLeftSites):
        // "off", "chosen" (the sites in forgetChosen) or "allBut" (every site
        // but those in forgetKept); both comma-separated.
        property string forgetSites: "off"
        property string forgetChosen: ""
        property string forgetKept: ""
        // Tabs in colours (Main.containers): [{ id, name, color }] as JSON,
        // and the sites that always open in one, { site: id }.
        property string containers: '[{"id":"personal","name":"Personal","color":"blue"},{"id":"work","name":"Work","color":"amber"}]'
        property string containerSites: "{}"
        // The reading list's pages kept to read offline (Main.keepForOffline),
        // and the room they may take, in MB.
        property bool offlineReading: true
        property int offlineSpace: 500
        // Ids of the extensions switched on, comma-separated. Qt loads every
        // installed extension switched off, so Hermod switches these on.
        property string enabledExtensions: ""
        // Extensions added from the Chrome Web Store: "storeId:extensionId,...".
        property string storeExtensions: ""
        // They're kept up to date (Main.checkExtensions): when the store was
        // last asked, and versions that aren't wanted: "storeId:version,...".
        property bool updateExtensions: true
        property real extensionsChecked: 0
        property string extensionVersionsKept: ""
    }

    // The language pages are translated into, and the two lists above.
    function translateInto() { return Translator.knows(values.translateTarget) ? values.translateTarget : Translator.systemLanguage() }
    function listed(name, code) { return values[name].split(",").indexOf(code) >= 0 }
    function setListed(name, code, on) {
        const list = values[name].split(",").filter(c => c !== "" && c !== code)
        if (on)
            list.push(code)
        values[name] = list.join(",")
    }

    function engine() {
        for (const e of engines)
            if (e.id === values.searchEngine)
                return e
        return engines[0]
    }
    function searchTemplate() { return engine().url }

    // ---- search shortcuts: "w bridges" in the address bar. None of the
    // first ones is a word people start a search with ("a", "map").
    readonly property var firstShortcuts: {
        const language = Qt.locale().name.split("_")[0]
        return [
            { key: "w", name: "Wikipedia", url: "https://" + (/^[a-z]{2,3}$/.test(language) ? language : "en") + ".wikipedia.org/w/index.php?search=%s" },
            { key: "yt", name: "YouTube", url: "https://www.youtube.com/results?search_query=%s" },
            { key: "gh", name: "GitHub", url: "https://github.com/search?type=repositories&q=%s" },
            { key: "aw", name: "ArchWiki", url: "https://wiki.archlinux.org/index.php?search=%s" },
            { key: "osm", name: "OpenStreetMap", url: "https://www.openstreetmap.org/search?query=%s" },
            { key: "ddg", name: "DuckDuckGo", url: "https://duckduckgo.com/?q=%s" }
        ]
    }
    readonly property var shortcuts: {
        if (values.searchShortcuts === "")
            return firstShortcuts
        try {
            return JSON.parse(values.searchShortcuts).filter(s => s.key && /^https?:/i.test(s.url))
        } catch (e) {
            return firstShortcuts
        }
    }
    // { name, query, url } when text starts with a shortcut and goes on, or null.
    function shortcutFor(text) {
        const m = /^\s*(\S+)\s+(\S.*?)\s*$/.exec(text)
        const s = m ? shortcuts.find(x => x.key === m[1].toLowerCase()) : null
        return s ? { name: s.name, query: m[2], url: Backend.searchUrl(m[2], s.url) } : null
    }
    // Returns what's wrong with it, or "" once it's added (or replaced).
    function addShortcut(key, name, url) {
        const k = key.trim().toLowerCase()
        const u = url.trim()
        if (k === "" || /[\s.:/?#]/.test(k))
            return "The shortcut is one short word, without dots or slashes."
        if (!/^https?:\/\/[^\s/]+/i.test(u))
            return "The address has to start with https://"
        if (u.indexOf("%s") < 0)
            return "Put %s in the address, where your words go."
        values.searchShortcuts = JSON.stringify(shortcuts.filter(s => s.key !== k).concat([{ key: k, name: name.trim() || Backend.host(u), url: u }]))
        return ""
    }
    function removeShortcut(key) { values.searchShortcuts = JSON.stringify(shortcuts.filter(s => s.key !== key)) }
    function isSearchUrl(url) { return url.indexOf(engine().url.split("%s")[0]) === 0 }
}
