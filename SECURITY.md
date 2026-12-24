# Security

## Reporting a problem

Please don't open a public issue for a security problem. Report it privately
on GitHub instead: the Security tab, then "Report a vulnerability"
(https://github.com/axelmizu/hermod/security/advisories/new). Say which version
it is (`valkyrie-browser --version`), what happens, and how to make it happen.
The report stays between you and the maintainer until it's fixed.

## Releases are signed

From 0.3.7 on, every release tag is signed with this OpenPGP key:

    4F93 8E9A 0F27 3DA9 DB2C 7797 DCC6 1062 CE27 A30D

It's the same key ValkyrieOS trusts for packages (its `valkyrie-keyring`).
With the key imported, `git verify-tag v0.3.7` checks a release. ValkyrieOS
builds its `hermod-browser` package from the signed tag, and the build stops
when the tag isn't signed with this key. Tags up to 0.3.6 aren't signed.

## How Hermod keeps things safe

What follows was checked against the code of 0.3.7. [DESIGN.md](DESIGN.md) has
the details of each part.

**Saved passwords** are encrypted with AES-256-GCM and a random nonce, each with
its site bound to it, so one can't be moved to another site. The key exists only
in the desktop's keyring (the Secret Service). Without a keyring, nothing is
saved: the key is never put in a file. Sites and usernames aren't encrypted.

**Sync** has no server of Hermod's: it uses a folder or WebDAV server you choose.
Everything is encrypted (ChaCha20-Poly1305) with keys that come from the sync
code, 136 random bits. Each file's name is bound to what's in it, and Hermod
reads only files named the way it names them. A server's address has to start
with https://, except on your own network. Redirects aren't followed, so the
server's password isn't sent anywhere else.

**Extensions from the Chrome Web Store** are checked as Chrome checks them. A
file has to be signed by the key its extension's id comes from and by the
store's own key, and every signature in it has to be right. Unpacking refuses
paths that lead outside the extension's folder, links, and absurd sizes. An
update that asks for more than the version before waits until you allow it.
Extensions can't talk to other programs on the computer: Hermod has no native
messaging.

**Its own connections** never switch off certificate checks, and don't follow a
redirect from https:// to http://.

**Gná** (your phone) is off until you set it up, and then works only on networks
you chose as your own. A phone joins once, with a code that's good for five
minutes; after that, messages are encrypted with the phone's own key.

## What Hermod can't protect against

- A program running as you on your computer. It can ask the keyring for
  Hermod's key while the keyring is unlocked, as Hermod does.
- Whoever has both the sync code and access to the sync folder or server. They
  can read what's synced, and saved passwords too if they're synced. Switching
  that on says so.
- Someone who controls your home network while your phone loads Gná's page. They
  could change the page and so get the phone's key. There's no certificate for an
  address at home, which is why Gná works only on networks you chose.
- Scam sites that aren't on its lists yet. Hermod's lists catch less than
  Firefox's Safe Browsing, so keep another browser for banking.
