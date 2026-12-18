// Runs on chromewebstore.google.com pages in Hermod (in the page's own
// world, so the store can see it). The store installs extensions through
// chrome.webstorePrivate, an API only Google Chrome (and browsers that copy
// it) have. This stands in for it and passes each request to Hermod,
// which asks the user before installing anything.
//
// Hermod fills in @INSTALLED@ (the store items it has installed:
// { storeId: { name, enabled, version } }) and @VERSION@ (its Chromium
// version), and listens for console messages from this script only.
(() => {
    if (window.__hermodStore)
        return;

    const state = { installed: @INSTALLED@, version: "@VERSION@", next: 1, pending: {} };
    const send = (message) => console.debug("hermod-store:" + JSON.stringify(message));
    const ask = (op, data) => new Promise((resolve, reject) => {
        const call = state.next++;
        state.pending[call] = { resolve, reject };
        send(Object.assign({ op, call }, data));
    });

    // chrome.management events, which the store listens to after an install
    // or removal. Hermod's engine doesn't send them (nor know store ids).
    const makeEvent = () => {
        const listeners = new Set();
        return {
            addListener: (f) => { if (typeof f === "function") listeners.add(f); },
            removeListener: (f) => { listeners.delete(f); },
            hasListener: (f) => listeners.has(f),
            hasListeners: () => listeners.size > 0,
            fire: (...args) => { for (const f of listeners) { try { f(...args); } catch (e) { console.error(e); } } },
        };
    };
    const events = { onInstalled: makeEvent(), onUninstalled: makeEvent(), onEnabled: makeEvent(), onDisabled: makeEvent() };

    // A new list of installed items: tell the store what changed.
    const setInstalled = (installed) => {
        if (!installed || typeof installed !== "object")
            return;
        const old = state.installed;
        state.installed = installed;
        setTimeout(() => {
            for (const id of Object.keys(installed)) {
                if (!old[id])
                    events.onInstalled.fire(info(id));
                else if (old[id].enabled !== installed[id].enabled)
                    (installed[id].enabled ? events.onEnabled : events.onDisabled).fire(info(id));
            }
            for (const id of Object.keys(old))
                if (!installed[id])
                    events.onUninstalled.fire(id);
        }, 0);
    };

    // Hermod answers through this.
    Object.defineProperty(window, "__hermodStore", {
        value: Object.freeze({
            reply(call, ok, value, installed) {
                const p = state.pending[call];
                if (p) {
                    delete state.pending[call];
                    ok ? p.resolve(value) : p.reject(new Error(value || "Unknown error"));
                }
                setInstalled(installed);
            },
            setInstalled,
        }),
    });

    // Chrome's APIs take an optional callback as well as returning a promise.
    const both = (promise, callback, failValue) => {
        if (typeof callback === "function")
            promise.then((v) => callback(v), () => callback(failValue));
        return promise;
    };
    const lastFunction = (args) => [...args].reverse().find((a) => typeof a === "function");

    let announced = false;
    const status = (id) => {
        if (!announced) {
            announced = true;
            send({ op: "ready" });
        }
        const e = state.installed[id];
        return e ? (e.enabled ? "enabled" : "disabled") : "installable";
    };

    const api = {
        getExtensionStatus: (id) => Promise.resolve(status(id)),
        getFullChromeVersion: () => Promise.resolve({ version_number: state.version, app_name: "Chrome" }),
        isInIncognitoMode: () => Promise.resolve(false),
        getReferrerChain: () => Promise.resolve(""),
        shouldShowEnterprisePromotionBanner: () => Promise.resolve(false),
        beginInstallWithManifest3: (details) =>
            ask("begin", { id: String(details && details.id), name: String((details && details.localizedName) || "") }).then(() => ""),
        completeInstall: (id) => ask("complete", { id: String(id) }).then(() => undefined),
    };
    const failValues = { beginInstallWithManifest3: "user_cancelled" };

    window.chrome = window.chrome || {};
    chrome.webstorePrivate = new Proxy(api, {
        get(target, name) {
            if (typeof name !== "string" || name === "then" || name === "toJSON")
                return undefined;
            const f = target[name] || (() => Promise.resolve(undefined));
            return (...args) => both(f(...args.filter((a) => typeof a !== "function")), lastFunction(args), failValues[name]);
        },
    });

    // The store also looks for installed items here, by its own ids.
    const management = chrome.management || (chrome.management = {});
    const info = (id) => {
        const e = state.installed[id];
        return e && {
            id, name: e.name, shortName: e.name, description: "", version: e.version || "",
            enabled: e.enabled, mayDisable: true, isApp: false, type: "extension", installType: "normal",
            offlineEnabled: false, optionsUrl: "", permissions: [], hostPermissions: [], icons: [],
        };
    };
    for (const [name, event] of Object.entries(events))
        Object.defineProperty(management, name, { value: event, configurable: true });
    management.getAll = (...args) => both(Promise.resolve(Object.keys(state.installed).map(info)), lastFunction(args), []);
    management.get = (id, ...args) => both(info(id) ? Promise.resolve(info(id)) : Promise.reject(new Error("Failed to find extension with id " + id + ".")),
                                           lastFunction(args), undefined);
    management.uninstall = (id, ...args) => both(ask("uninstall", { id: String(id) }), lastFunction(args), undefined);
})();
