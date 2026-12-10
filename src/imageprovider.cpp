#include "imageprovider.h"

#include <QPainter>

#include <algorithm>

namespace {

QColor lifted(const QColor &color) {
    return QColor::fromRgbF(std::min(1.0, color.redF() + 0.07), std::min(1.0, color.greenF() + 0.07),
                            std::min(1.0, color.blueF() + 0.07));
}

} // namespace

DiffImageProvider::DiffImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

void DiffImageProvider::setImages(const QImage &left, const QImage &right, const QImage &mask,
                                  const QList<QRect> &boxes) {
    QMutexLocker lock(&m_mutex);
    m_left = left;
    m_right = right;
    m_mask = mask;
    m_boxes = boxes;
    m_cacheValid = false;
    m_cachedLeft = {};
    m_cachedRight = {};
}

void DiffImageProvider::clear() {
    setImages({}, {}, {}, {});
}

bool DiffImageProvider::setStyle(const QString &style) {
    QMutexLocker lock(&m_mutex);
    if (style == m_style)
        return false;
    m_style = style;
    m_cacheValid = false;
    m_cachedLeft = {};
    m_cachedRight = {};
    return true;
}

bool DiffImageProvider::setTints(const QColor &left, const QColor &right, const QColor &background) {
    QMutexLocker lock(&m_mutex);
    if (left == m_leftTint && right == m_rightTint && background == m_background)
        return false;
    m_leftTint = left;
    m_rightTint = right;
    m_background = background;
    m_cacheValid = false;
    m_cachedLeft = {};
    m_cachedRight = {};
    return true;
}

QImage DiffImageProvider::compose(const QImage &photo, const QImage &mask, const QList<QRect> &boxes,
                                  const QColor &background, const QString &style) {
    if (photo.isNull())
        return {};

    // A checker behind the picture so a transparent pixel is visible, and so a
    // change that is only in the alpha channel still has something to sit on.
    QImage frame(photo.size(), QImage::Format_ARGB32_Premultiplied);
    frame.fill(background);
    const QColor alt = lifted(background);
    for (int y = 0; y < frame.height(); y += 12) {
        for (int x = 0; x < frame.width(); x += 12) {
            if (((x / 12) + (y / 12)) % 2 == 0)
                continue;
            for (int yy = y; yy < std::min(y + 12, frame.height()); ++yy) {
                auto *line = reinterpret_cast<QRgb *>(frame.scanLine(yy));
                for (int xx = x; xx < std::min(x + 12, frame.width()); ++xx)
                    line[xx] = alt.rgba();
            }
        }
    }

    QPainter painter(&frame);
    painter.drawImage(0, 0, photo);
    painter.end();

    if (mask.size() != photo.size() || style == QLatin1String("plain"))
        return frame;

    if (style == QLatin1String("mark")) {
        // A box around the change, not a fill on top of it. The pixels inside
        // stay as they were opened, so a changed label can still be read.
        if (!boxes.isEmpty()) {
            // Which pixels are inside a box is painted once, so the dim is
            // one pass however many boxes there are.
            QImage inside(frame.size(), QImage::Format_Alpha8);
            inside.fill(0);
            {
                QPainter insidePainter(&inside);
                for (const QRect &box : boxes)
                    insidePainter.fillRect(box.adjusted(-10, -10, 10, 10), Qt::white);
            }
            for (int y = 0; y < frame.height(); ++y) {
                const uchar *keep = inside.constScanLine(y);
                auto *line = reinterpret_cast<QRgb *>(frame.scanLine(y));
                for (int x = 0; x < frame.width(); ++x) {
                    if (keep[x])
                        continue;
                    const QRgb pixel = line[x];
                    // Dimmed enough that the boxes stand out, and no further:
                    // the rest of the picture is how you find your place.
                    line[x] = qRgb((qRed(pixel) * 140 + background.red() * 115) / 255,
                                   (qGreen(pixel) * 140 + background.green() * 115) / 255,
                                   (qBlue(pixel) * 140 + background.blue() * 115) / 255);
                }
            }
            QPainter boxPainter(&frame);
            for (const QRect &box : boxes) {
                const QRect outline = box.adjusted(-8, -8, 8, 8).intersected(frame.rect().adjusted(2, 2, -3, -3));
                boxPainter.setBrush(Qt::NoBrush);
                boxPainter.setPen(QPen(Qt::black, 5));
                boxPainter.drawRect(outline);
                boxPainter.setPen(QPen(Qt::white, 2));
                boxPainter.drawRect(outline);
            }
        }
        return frame;
    }

    if (style == QLatin1String("changes")) {
        // Hide every pixel that matches, so a similar pair is empty except the change.
        for (int y = 0; y < frame.height(); ++y) {
            const uchar *mark = mask.constScanLine(y);
            auto *line = reinterpret_cast<QRgb *>(frame.scanLine(y));
            for (int x = 0; x < frame.width(); ++x)
                if (!mark[x])
                    line[x] = background.rgba();
        }
        return frame;
    }

    return frame;
}

QImage DiffImageProvider::requestImage(const QString &id, QSize *size, const QSize &) {
    const bool right = id.startsWith(QLatin1String("right"));
    QImage photo;
    QImage mask;
    QList<QRect> boxes;
    QColor background;
    QString style;
    {
        QMutexLocker lock(&m_mutex);
        const QImage &cached = right ? m_cachedRight : m_cachedLeft;
        if (m_cacheValid && !cached.isNull()) {
            if (size)
                *size = cached.size();
            return cached;
        }
        photo = right ? m_right : m_left;
        mask = m_mask;
        boxes = m_boxes;
        background = m_background;
        style = m_style;
    }

    const QImage frame = compose(photo, mask, boxes, background, style);
    {
        QMutexLocker lock(&m_mutex);
        if (right)
            m_cachedRight = frame;
        else
            m_cachedLeft = frame;
        m_cacheValid = !m_cachedLeft.isNull() && !m_cachedRight.isNull();
    }
    if (size)
        *size = frame.size();
    return frame.isNull() ? QImage(1, 1, QImage::Format_ARGB32) : frame;
}

QImage DiffImageProvider::sideBySide() const {
    QImage left, right, mask;
    QList<QRect> boxes;
    QColor background;
    QString style;
    {
        QMutexLocker lock(&m_mutex);
        left = m_left;
        right = m_right;
        mask = m_mask;
        boxes = m_boxes;
        background = m_background;
        style = m_style;
    }
    return joined(left, right, mask, boxes, background, style);
}

QImage DiffImageProvider::joined(const QImage &left, const QImage &right, const QImage &mask,
                                 const QList<QRect> &boxes, const QColor &background, const QString &style) {
    if (left.isNull() || right.isNull())
        return {};
    const QImage first = compose(left, mask, boxes, background, style);
    const QImage second = compose(right, mask, boxes, background, style);
    const int gap = 16;
    QImage both(first.width() + gap + second.width(), std::max(first.height(), second.height()),
                QImage::Format_ARGB32_Premultiplied);
    both.fill(background);
    QPainter painter(&both);
    painter.drawImage(0, (both.height() - first.height()) / 2, first);
    painter.drawImage(first.width() + gap, (both.height() - second.height()) / 2, second);
    return both;
}
