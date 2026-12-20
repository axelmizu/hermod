// The page's side of saved passwords (Tab.applyPasswordScript). It runs in
// a world of its own (WebEngineScript.ApplicationWorld): the page's scripts
// can't see it, call it, or speak for it. It tells Hermod, over Qt
// WebChannel:
//   formsFound  { login, fresh }: is there a login form on the page, and a
//               field for a new password
//   candidate   { username, password, sure }: a login was sent (sure: by a
//               form; else a button or Enter, which counts once the password
//               field goes or the page does)
//   settled     {}: the password field of an unsure one is gone
//   usernameStep { username }: a name was sent without a password (logins
//               that ask for the password on the next page)
//   fieldClicked { x, y, width, height }: the user clicked a login field
//   newField    { the same, min, max, rules, pattern, username }: an empty
//               field for a new password, and what the page says it takes
//   fieldLeft   {}: that field has moved or gone
//   passwordFocus { password }: whether the keyboard is in a password field
// and Hermod calls fill() when the user has picked a login, and fillNew()
// when they took a password Hermod made up. Nothing is ever filled in
// without that. Only in the page itself, not in its frames.
// qwebchannel.js, Qt's client, is put before it.
(function () {
    'use strict';
    if (window.__hermodPasswords || typeof QWebChannel === 'undefined' || !window.qt || !qt.webChannelTransport)
        return;

    let bridge = null;
    const waiting = [];
    function tell(name, data) {
        if (bridge)
            bridge[name](JSON.stringify(data));
        else
            waiting.push([name, data]);
    }
    new QWebChannel(qt.webChannelTransport, function (channel) {
        bridge = channel.objects.hermodPasswords;
        for (const [name, data] of waiting.splice(0))
            tell(name, data);
    });

    // ---- which fields

    const hint = el => (el.getAttribute('autocomplete') || '').toLowerCase();
    const shown = el => el.isConnected && el.getClientRects().length > 0 && getComputedStyle(el).visibility !== 'hidden';
    // "Show password" buttons turn a password field into a text one.
    const wasPassword = new WeakSet();
    function isPassword(el) {
        if (!(el instanceof HTMLInputElement) || /^cc-|one-time-code/.test(hint(el)))
            return false;
        if (el.type === 'password')
            wasPassword.add(el);
        return wasPassword.has(el) && (el.type === 'password' || el.type === 'text');
    }
    function passwordsIn(scope) {
        return Array.from(scope.querySelectorAll('input')).filter(el => isPassword(el) && shown(el));
    }
    const isText = el => el instanceof HTMLInputElement && ['text', 'email', 'tel'].includes(el.type) && !isPassword(el);
    const namesUser = el => /username|email/.test(hint(el)) || el.type === 'email'
        || /user|e-?mail|login|account|identifier/i.test((el.name || '') + ' ' + (el.id || ''));
    // A form, or for fields outside one, the page.
    const scopeOf = el => el.form || document;
    // The fields of scope that belong to el's form (or to none).
    const ownFields = scope => Array.from(scope.querySelectorAll('input')).filter(el => scope !== document || !el.form);
    function usernameField(scope, password) {
        const texts = ownFields(scope).filter(el => isText(el) && shown(el));
        const named = texts.find(el => /username/.test(hint(el)));
        if (named)
            return named;
        // The last one before the password.
        const before = texts.filter(el => !password || (el.compareDocumentPosition(password) & Node.DOCUMENT_POSITION_FOLLOWING));
        return before.filter(namesUser).pop() || (password ? before.pop() : null) || null;
    }

    // ---- a login being sent

    let unsure = null;     // the password field of the last unsure one
    let last = '';
    function sent(scope, sure) {
        const fields = passwordsIn(scope).filter(el => (scope !== document || !el.form) && el.value !== '');
        if (fields.length === 0) {
            const user = usernameField(scope, null);
            if (user && namesUser(user) && user.value.trim() !== '' && passwordsIn(scope).length === 0)
                tell('usernameStep', { username: user.value.trim() });
            return;
        }
        // New and again; old, new (and again): the new one.
        const values = fields.map(el => el.value);
        const password = values.length === 1 ? values[0] : values[1];
        const user = usernameField(scope, fields[0]);
        const login = { username: user ? user.value.trim() : '', password: password, sure: sure };
        const key = JSON.stringify(login);
        if (key === last)
            return;
        last = key;
        setTimeout(() => { last = ''; }, 1500);
        unsure = sure ? null : fields[0];
        tell('candidate', login);
    }
    document.addEventListener('submit', e => {
        if (e.target instanceof HTMLFormElement)
            sent(e.target, true);
    }, true);
    document.addEventListener('keydown', e => {
        if (e.isTrusted && e.key === 'Enter' && (isPassword(e.target) || isText(e.target)))
            sent(scopeOf(e.target), false);
    }, true);
    document.addEventListener('click', e => {
        if (!e.isTrusted || !(e.target instanceof Element))
            return;
        const button = e.target.closest('button, input[type=submit], input[type=button], input[type=image], [role=button], a');
        if (button)
            sent(button.form || button.closest('form') || document, false);
    }, true);

    // ---- fields for a new password

    // What a field or button is called, by the page's author and for people.
    function callings(el) {
        const label = el.labels && el.labels[0] ? el.labels[0].textContent : '';
        return [el.name, el.id, el.placeholder, el.getAttribute('aria-label'), label].join(' ').slice(0, 300);
    }
    const isOld = el => hint(el) === 'current-password' || /old|current|existing/i.test(callings(el));
    const signUp = /sign[\s_-]*up|regist(er|r)|(create|new|open)[\s_-]*(an?|your|my)?[\s_-]*account|\bjoin\b|get started/i;
    const logIn = /log[\s_-]*[io]n|sign[\s_-]*in/i;
    // A form with one password field: is it for somebody new?
    function signsUp(scope, el) {
        if (/new|create|choose|set/i.test([el.name, el.id, el.placeholder].join(' ')))
            return true;
        const buttons = Array.from(scope.querySelectorAll('button, input[type=submit]'))
            .filter(b => shown(b) && (scope !== document || !b.form) && b.type !== 'reset');
        const said = buttons.map(b => (b.value || '') + ' ' + b.textContent).join(' ').slice(0, 500);
        const named = scope === document ? '' : [scope.id, scope.getAttribute('name'), scope.className, scope.getAttribute('action')].join(' ');
        // The buttons know best; then the form; then the page's address.
        for (const text of [said, named, location.pathname]) {
            if (logIn.test(text))
                return false;
            if (signUp.test(text))
                return true;
        }
        return false;
    }
    // The fields for the new password, if el is one: the field, and the one
    // to type it again in. Else none.
    function newFields(el) {
        if (!isPassword(el) || isOld(el))
            return [];
        const scope = scopeOf(el);
        const all = passwordsIn(scope).filter(p => scope !== document || !p.form);
        const said = all.findIndex(p => hint(p) === 'new-password');
        let fields;
        if (said >= 0)
            fields = all.slice(said);
        else if (all.length === 1)
            fields = signsUp(scope, el) ? all : [];
        else if (all.length === 2)     // new and again; or old and new
            fields = isOld(all[0]) || (/new/i.test(callings(all[1])) && !/new/i.test(callings(all[0]))) ? all.slice(1) : all;
        else
            fields = all.slice(1);
        fields = fields.filter(p => !isOld(p) && !p.readOnly && !p.disabled).slice(0, 2);
        return fields.includes(el) ? fields : [];
    }

    let offered = null;    // the field a password is being offered for
    let target = [];       // the fields it goes in
    function describe(el, fields) {
        offered = el;
        target = fields;
        const box = el.getBoundingClientRect();
        const user = usernameField(scopeOf(el), fields[0]);
        const longest = fields.map(p => p.maxLength).filter(n => n > 0);
        return {
            x: box.x, y: box.y, width: box.width, height: box.height,
            min: Math.max(0, ...fields.map(p => p.minLength)),
            max: longest.length > 0 ? Math.min(...longest) : 0,
            rules: fields.map(p => p.getAttribute('passwordrules') || '').find(r => r !== '') || '',
            pattern: fields.some(p => p.pattern !== ''),
            username: user ? user.value.trim() : ''
        };
    }
    addEventListener('scroll', () => {
        if (offered)
            tell('fieldLeft', {});
        offered = null;
    }, true);
    let focused = false;
    function focusMoved(e) {
        const now = e.type === 'focusin' && isPassword(e.target);
        if (now !== focused) {
            focused = now;
            tell('passwordFocus', { password: now });
        }
    }
    document.addEventListener('focusin', focusMoved, true);
    document.addEventListener('focusout', focusMoved, true);

    // ---- what's on the page

    let reported = '';
    function look() {
        if (unsure && !shown(unsure)) {
            unsure = null;
            tell('settled', {});
        }
        if (offered && !shown(offered)) {
            offered = null;
            tell('fieldLeft', {});
        }
        const passwords = passwordsIn(document);
        const login = passwords.length > 0
            || Array.from(document.querySelectorAll('input')).some(el => isText(el) && shown(el) && /username/.test(hint(el)));
        const found = { login: login, fresh: passwords.some(el => newFields(el).length > 0) };
        if (JSON.stringify(found) !== reported) {
            reported = JSON.stringify(found);
            tell('formsFound', found);
        }
    }
    let soon = 0;
    const lookSoon = () => {
        if (!soon)
            soon = setTimeout(() => { soon = 0; look(); }, 250);
    };
    function start() {
        look();
        new MutationObserver(lookSoon).observe(document.documentElement,
            { childList: true, subtree: true, attributes: true, attributeFilter: ['type', 'style', 'class', 'hidden', 'disabled'] });
    }
    if (document.readyState === 'loading')
        document.addEventListener('DOMContentLoaded', start);
    else
        start();

    // ---- filling in

    // The login form a field is part of: { user, password }, or null (a
    // sign-up or change of password, or no login at all).
    function formOf(el) {
        const scope = scopeOf(el);
        const passwords = passwordsIn(scope).filter(p => (scope !== document || !p.form) && hint(p) !== 'new-password');
        if (passwords.length > 1)
            return null;
        const user = isText(el) ? el : usernameField(scope, passwords[0] || null);
        if (passwords.length === 0 && !(user && namesUser(user)))
            return null;
        return { user: user, password: passwords[0] || null };
    }
    let clicked = null;
    document.addEventListener('click', e => {
        const el = e.target;
        if (!e.isTrusted || !(isPassword(el) || isText(el)) || el.readOnly || el.disabled)
            return;
        const fresh = newFields(el);
        if (fresh.length > 0) {
            // Not once something's been typed there.
            if (fresh.every(p => p.value === ''))
                tell('newField', describe(el, fresh));
            return;
        }
        const form = formOf(el);
        if (!form || (el !== form.user && el !== form.password) || (el === form.user && form.password === null && !namesUser(el)))
            return;
        // A text field is a login's only with a password field, or by its name.
        if (isText(el) && form.password && usernameField(scopeOf(el), form.password) !== el)
            return;
        clicked = el;
        const box = el.getBoundingClientRect();
        tell('fieldClicked', { x: box.x, y: box.y, width: box.width, height: box.height });
    }, true);

    function put(el, value) {
        el.focus();
        Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set.call(el, value);
        el.dispatchEvent(new Event('input', { bubbles: true }));
        el.dispatchEvent(new Event('change', { bubbles: true }));
    }
    window.__hermodPasswords = {
        // origin: the page the login was picked for, in case it has changed.
        fill(origin, username, password) {
            if (location.origin !== origin)
                return 'another page';
            const start = clicked && shown(clicked) ? clicked
                : passwordsIn(document)[0] || Array.from(document.querySelectorAll('input')).find(el => isText(el) && shown(el) && namesUser(el));
            const form = start ? formOf(start) : null;
            if (!form)
                return 'no login form';
            if (form.user && username !== '')
                put(form.user, username);
            if (form.password)
                put(form.password, password);
            return form.password ? 'filled' : 'username';
        },
        // The user asked for a new password: for the field the keyboard is
        // in, or the one clicked last, or the first that looks like one.
        askNew() {
            const all = passwordsIn(document).filter(p => !p.readOnly && !p.disabled);
            const el = [document.activeElement, offered, clicked].find(p => all.includes(p))
                || all.find(p => newFields(p).length > 0) || all.find(p => p.value === '') || all[0];
            if (!el)
                return null;
            const fields = newFields(el);
            return describe(el, fields.length > 0 ? fields : [el]);
        },
        // The first of these that fits the fields' own pattern; -1 if none does.
        fitting(passwords) {
            return passwords.findIndex(password => target.every(field => {
                const probe = document.createElement('input');
                probe.pattern = field.pattern;
                probe.value = password;
                return field.pattern === '' || !probe.validity.patternMismatch;
            }));
        },
        fillNew(origin, password) {
            if (location.origin !== origin)
                return 'another page';
            const fields = target.filter(shown);
            if (fields.length === 0)
                return 'no field';
            for (const field of fields)
                put(field, password);
            // The page may cut it or take characters out: then nobody would
            // know what it has.
            if (fields.some(field => field.value !== password)) {
                for (const field of fields)
                    put(field, '');
                return 'changed';
            }
            return 'filled';
        }
    };
})();
