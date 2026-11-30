#include "imagediff.h"

#include <QBuffer>
#include <QFile>
#include <QImageReader>

namespace {

QImage scaledForDisplay(const QImage &image) {
    QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    if (argb.width() <= kMaxImageDisplay && argb.height() <= kMaxImageDisplay)
        return argb;
    return argb.scaled(kMaxImageDisplay, kMaxImageDisplay, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

// A changed pixel must survive the scale-down, so a display pixel is marked
// when any source pixel in its block changed. A smooth scale would fade a
// one-pixel change out of a large photo.
QImage displayMask(const QImage &full, const QImage &display) {
    QImage mask(display.size(), QImage::Format_Alpha8);
    mask.fill(0);
    if (full.isNull() || display.isNull())
        return mask;
    const int sw = full.width();
    const int sh = full.height();
    const int dw = display.width();
    const int dh = display.height();
    for (int y = 0; y < sh; ++y) {
        const uchar *src = full.constScanLine(y);
        uchar *dst = mask.scanLine(y * dh / sh);
        for (int x = 0; x < sw; ++x)
            if (src[x])
                dst[x * dw / sw] = 255;
    }
    return mask;
}

} // namespace

ImageLoad loadImageFile(const QString &path, qint64 maxPixels) {
    ImageLoad result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return result;
    const QByteArray bytes = file.readAll();
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);

    QImageReader reader(&buffer);
    // A phone photo is stored sideways and the orientation lives in EXIF.
    // Without this the two sides can "differ" by a rotation the camera wrote.
    reader.setAutoTransform(true);
    if (!reader.canRead())
        return result;

    const QSize reported = reader.size();
    if (reported.isValid() && qint64(reported.width()) * reported.height() > maxPixels) {
        result.tooLarge = true;
        return result;
    }
    result.firstFrame = reader.imageCount() > 1;
    QImage image = reader.read();
    if (image.isNull())
        return result;
    if (qint64(image.width()) * image.height() > maxPixels) {
        result.tooLarge = true;
        return result;
    }
    result.image = image;
    return result;
}

ImagePair compareImages(const QImage &left, const QImage &right) {
    ImagePair pair;
    if (left.isNull() || right.isNull())
        return pair;

    pair.leftDisplay = scaledForDisplay(left);
    pair.rightDisplay = scaledForDisplay(right);
    pair.sameSize = left.size() == right.size();
    if (!pair.sameSize)
        return pair;

    const QImage a = left.convertToFormat(QImage::Format_ARGB32);
    const QImage b = right.convertToFormat(QImage::Format_ARGB32);
    QImage full(a.size(), QImage::Format_Alpha8);
    full.fill(0);
    int differ = 0;
    for (int y = 0; y < a.height(); ++y) {
        const auto *pa = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const auto *pb = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        uchar *mark = full.scanLine(y);
        for (int x = 0; x < a.width(); ++x) {
            // A few levels of difference is compression noise, not a change
            // you can see. A real edit clears this easily.
            const int dr = qAbs(qRed(pa[x]) - qRed(pb[x]));
            const int dg = qAbs(qGreen(pa[x]) - qGreen(pb[x]));
            const int db = qAbs(qBlue(pa[x]) - qBlue(pb[x]));
            const int da = qAbs(qAlpha(pa[x]) - qAlpha(pb[x]));
            if (dr > 24 || dg > 24 || db > 24 || da > 24) {
                mark[x] = 255;
                ++differ;
            }
        }
    }
    pair.pixelsDiffer = differ;
    pair.mask = displayMask(full, pair.leftDisplay);
    return pair;
}
