#include "pictures.h"

#include <QImageReader>

#include <algorithm>

QByteArray Pictures::format(const QByteArray &start)
{
    return start.startsWith("\x89PNG\r\n\x1a\n")                        ? "png"
            : start.startsWith("\xff\xd8\xff")                          ? "jpeg"
            : start.startsWith("RIFF") && start.mid(8, 4) == "WEBP"     ? "webp"
            : start.startsWith("GIF87a") || start.startsWith("GIF89a")  ? "gif"
            : start.startsWith(QByteArray("\0\0\1\0", 4))               ? "ico"
                                                                        : "";
}

QImage Pictures::read(QIODevice *device, int maxSide, const QSize &bound)
{
    const QByteArray kind = format(device->peek(16));
    if (kind.isEmpty())
        return {};
    QImageReader reader(device, kind);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true); // photos are turned the right way up
    const auto sane = [maxSide](const QSize &size) { return size.isEmpty() || (size.width() <= maxSide && size.height() <= maxSide); };
    QImage best;
    for (int i = 0, count = kind == "ico" ? std::clamp(reader.imageCount(), 1, 32) : 1; i < count; ++i) {
        if (i > 0 && !reader.jumpToImage(i))
            break;
        const QSize size = reader.size();
        if (!sane(size))
            continue;
        if (bound.isValid() && size.isValid() && (size.width() > bound.width() || size.height() > bound.height()))
            reader.setScaledSize(size.scaled(bound, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
        const QImage image = reader.read();
        if (!image.isNull() && sane(image.size()) && image.width() > best.width())
            best = image;
    }
    return best;
}
