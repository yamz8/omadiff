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

void DiffImageProvider::setImages(const QImage &left, const QImage &right, const QImage &mask) {
    QMutexLocker lock(&m_mutex);
    m_left = left;
    m_right = right;
    m_mask = mask;
    m_cacheValid = false;
    m_cachedLeft = {};
    m_cachedRight = {};
}

void DiffImageProvider::clear() {
    setImages({}, {}, {});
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

QImage DiffImageProvider::compose(const QImage &photo, const QImage &mask, const QColor &tint,
                                  const QColor &background, const QString &style) const {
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

    // Grow the mark so a small change is a patch you can find, not a hairline.
    // The picture underneath stays as opened; only the patch is tinted.
    const int radius = 14;
    const int width = frame.width();
    const int height = frame.height();
    QImage wide(width, height, QImage::Format_Alpha8);
    wide.fill(0);
    QImage grown(width, height, QImage::Format_Alpha8);
    grown.fill(0);
    for (int y = 0; y < height; ++y) {
        const uchar *src = mask.constScanLine(y);
        uchar *dst = wide.scanLine(y);
        for (int x = 0; x < width; ++x) {
            const int x0 = std::max(0, x - radius);
            const int x1 = std::min(width - 1, x + radius);
            uchar value = 0;
            for (int i = x0; i <= x1; ++i)
                value = std::max(value, src[i]);
            dst[x] = value;
        }
    }
    for (int y = 0; y < height; ++y) {
        uchar *dst = grown.scanLine(y);
        const int y0 = std::max(0, y - radius);
        const int y1 = std::min(height - 1, y + radius);
        for (int x = 0; x < width; ++x) {
            uchar value = 0;
            for (int i = y0; i <= y1; ++i)
                value = std::max(value, wide.constScanLine(i)[x]);
            dst[x] = value;
        }
    }

    // The theme accent can be the same hue as the picture, which hides a tint.
    // A light pixel gets a black ring, a dark pixel a white one, with a yellow
    // fill so the spot stays obvious either way.
    auto lum = [](QRgb pixel) {
        return (2126 * qRed(pixel) + 7152 * qGreen(pixel) + 722 * qBlue(pixel)) / 10000;
    };
    auto onMask = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < width && y < height && grown.constScanLine(y)[x];
    };
    const int fill = 110;
    const int keep = 255 - fill;
    for (int y = 0; y < height; ++y) {
        const uchar *mark = grown.constScanLine(y);
        auto *line = reinterpret_cast<QRgb *>(frame.scanLine(y));
        for (int x = 0; x < width; ++x) {
            if (!mark[x])
                continue;
            bool edge = false;
            for (int dy = -3; dy <= 3 && !edge; ++dy)
                for (int dx = -3; dx <= 3 && !edge; ++dx)
                    edge = !onMask(x + dx, y + dy);
            if (edge) {
                line[x] = lum(line[x]) > 140 ? qRgb(0, 0, 0) : qRgb(255, 255, 255);
                continue;
            }
            const QRgb pixel = line[x];
            line[x] = qRgb((qRed(pixel) * keep + 255 * fill) / 255, (qGreen(pixel) * keep + 214 * fill) / 255,
                           (qBlue(pixel) * keep + 10 * fill) / 255);
        }
    }
    Q_UNUSED(tint);
    Q_UNUSED(background);
    return frame;
}

QImage DiffImageProvider::requestImage(const QString &id, QSize *size, const QSize &) {
    const bool right = id.startsWith(QLatin1String("right"));
    QImage photo;
    QImage mask;
    QColor tint;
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
        tint = right ? m_rightTint : m_leftTint;
        background = m_background;
        style = m_style;
    }

    const QImage frame = compose(photo, mask, tint, background, style);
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
