// Extension files from the Chrome Web Store (.crx): whether one really is the
// extension it's said to be, unpacking it, and what it may do compared with
// the version before. Nothing here asks the network or the web engine.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace ExtensionPackage {

// The 32 letters (a to p) an extension goes by in the store: they come from
// its public key, so nobody else can sign a file that has them.
QString storeIdOf(const QByteArray &publicKey);

// The Chrome Web Store's own key, as its SHA-256 (from Chromium's
// components/crx_file/crx_verifier.cc, kPublisherKeyHash). The store signs
// every file it gives out with it, besides the extension's own signature.
QByteArray webStoreKey();

// What's wrong with the file, or "" if it's whole and signed both by the
// extension with that id and by the store whose key has the SHA-256 storeKey.
// As in Chrome, every signature in it has to be right. *zipStart: where the
// zip in it begins.
QString verify(const QByteArray &crx, const QString &storeId, qint64 *zipStart, const QByteArray &storeKey = webStoreKey());

// Unpacks a zip into a new folder; what went wrong, or "". Names that would
// end up outside of it, links and absurd sizes are refused.
QString unpack(const QByteArray &zip, const QString &folder);

// The manifest.json in an extension's folder (empty if there's none).
QJsonObject manifestIn(const QString &folder);

// "1.10" is newer than "1.9".
bool isNewer(const QString &version, const QString &than);

// What the new version may do that the old one couldn't, in words for the
// user. Rights that Chrome doesn't warn of either are left out.
QStringList newRights(const QJsonObject &before, const QJsonObject &after);

// What the store's update server offers. *ok: it was an answer at all.
struct Offer
{
    QString storeId;
    QString version;
    QUrl from;
    QByteArray sha256; // of the file, in hex
};
QList<Offer> offersIn(const QByteArray &answer, bool *ok);

} // namespace ExtensionPackage
