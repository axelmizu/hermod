// Reading pictures from outside (site icons, files from a phone). Qt may have
// plugins for dozens of formats; only the web's are tried, going by the
// file's first bytes, and never huge ones.
#pragma once

#include <QImage>
#include <QIODevice>
#include <QSize>

namespace Pictures {

// "png", "jpeg", "webp", "gif" or "ico"; "" for anything else.
QByteArray format(const QByteArray &start);
// The picture (an icon file's largest), or a null one if it's another format
// or wider or higher than maxSide. With bound: made smaller to fit in it.
QImage read(QIODevice *device, int maxSide, const QSize &bound = QSize());

} // namespace Pictures
