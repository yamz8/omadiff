#include "imagediff.h"

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QPoint>

#include <algorithm>
#include <vector>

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
    // Only the start is needed to tell whether this is a picture at all, so a
    // huge file that isn't one is never read whole.
    const QByteArray head = file.peek(4096);
    {
        QBuffer probe;
        probe.setData(head);
        probe.open(QIODevice::ReadOnly);
        if (QImageReader::imageFormat(&probe).isEmpty())
            return result;
    }
    if (file.size() > kMaxImageBytes) {
        result.tooLarge = true;
        return result;
    }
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

QList<QRect> differenceBoxes(const QImage &mask) {
    // Marks are gathered on a coarse grid and neighbouring cells joined, so
    // marks within a cell's width of each other share a box. One pass over the
    // picture, however many marks there are: two unrelated photographs have
    // tens of thousands, and joining them pair by pair would never finish.
    const int cell = 16;
    const int width = mask.width();
    const int height = mask.height();
    if (width <= 0 || height <= 0)
        return {};
    const int columns = (width + cell - 1) / cell;
    const int rows = (height + cell - 1) / cell;
    // The marked pixels' own bounds in each cell, so a box hugs its marks and
    // not the grid.
    std::vector<QRect> bounds(size_t(columns) * rows);
    for (int y = 0; y < height; ++y) {
        const uchar *line = mask.constScanLine(y);
        for (int x = 0; x < width; ++x) {
            if (!line[x])
                continue;
            QRect &box = bounds[size_t(y / cell) * columns + x / cell];
            box = box.isNull() ? QRect(x, y, 1, 1) : box.united(QRect(x, y, 1, 1));
        }
    }

    std::vector<char> seen(bounds.size(), 0);
    std::vector<int> stack;
    std::vector<QRect> boxes;
    for (int start = 0; start < int(bounds.size()); ++start) {
        if (bounds[start].isNull() || seen[start])
            continue;
        QRect box;
        stack.assign(1, start);
        seen[start] = 1;
        while (!stack.empty()) {
            const int at = stack.back();
            stack.pop_back();
            box = box.isNull() ? bounds[at] : box.united(bounds[at]);
            const int cx = at % columns;
            const int cy = at / columns;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = cx + dx;
                    const int ny = cy + dy;
                    if (nx < 0 || ny < 0 || nx >= columns || ny >= rows)
                        continue;
                    const int next = ny * columns + nx;
                    if (bounds[next].isNull() || seen[next])
                        continue;
                    seen[next] = 1;
                    stack.push_back(next);
                }
            }
        }
        boxes.push_back(box);
    }

    // Reading order, in rough rows, so stepping through them crosses the
    // picture the way the eye does.
    const int band = std::max(1, height / 8);
    std::sort(boxes.begin(), boxes.end(), [band](const QRect &a, const QRect &b) {
        const int rowA = a.center().y() / band;
        const int rowB = b.center().y() / band;
        return rowA != rowB ? rowA < rowB : a.left() < b.left();
    });
    return QList<QRect>(boxes.begin(), boxes.end());
}

ImagePair compareImages(const QImage &left, const QImage &right, int tolerance) {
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
            if (dr > tolerance || dg > tolerance || db > tolerance || da > tolerance) {
                mark[x] = 255;
                ++differ;
            }
        }
    }
    pair.pixelsDiffer = differ;
    pair.mask = displayMask(full, pair.leftDisplay);
    pair.boxes = differenceBoxes(pair.mask);
    return pair;
}
