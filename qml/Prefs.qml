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
        property bool bookmarksBar: true
        // Ask to save the passwords of logins (Tab.loginSent).
        property bool savePasswords: true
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
        // Reader view: its text size (the view's zoom) and font, "sans" or "serif".
        property real readerZoom: 1.0
        property string readerFont: "sans"
        // Picture-in-picture: the longer side of its window (PipWindow).
        property int pipSize: 480
        // Translation (Translator, TranslatePage): offer it for pages in other
        // languages; the language to translate into (empty: the system's);
        // languages always translated, and never offered (comma-separated).
        property bool translateOffer: true
        property string translateTarget: ""
        property string translateAlways: ""
        property string translateNever: ""
        // Global Privacy Control: tells sites not to sell or share your data.
        property bool gpc: true
        // Cookies of other sites inside a page (trackers, mostly) are refused,
        // except on sites in thirdPartyCookieSites (comma-separated).
        property bool blockThirdPartyCookies: true
        property string thirdPartyCookieSites: ""
        // Ids of the extensions switched on, comma-separated. Qt loads every
        // installed extension switched off, so Hermod switches these on.
        property string enabledExtensions: ""
        // Extensions added from the Chrome Web Store: "storeId:extensionId,...".
        property string storeExtensions: ""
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
    function isSearchUrl(url) { return url.indexOf(engine().url.split("%s")[0]) === 0 }
}
