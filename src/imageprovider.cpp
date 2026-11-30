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
                                  const QColor &background) const {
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

    if (mask.size() != photo.size())
        return frame;

    const int strength = 150;
    const int keep = 255 - strength;
    const int tr = tint.red();
    const int tg = tint.green();
    const int tb = tint.blue();
    for (int y = 0; y < frame.height(); ++y) {
        const uchar *mark = mask.constScanLine(y);
        auto *line = reinterpret_cast<QRgb *>(frame.scanLine(y));
        for (int x = 0; x < frame.width(); ++x) {
            if (!mark[x])
                continue;
            const QRgb pixel = line[x];
            line[x] = qRgb((qRed(pixel) * keep + tr * strength) / 255, (qGreen(pixel) * keep + tg * strength) / 255,
                           (qBlue(pixel) * keep + tb * strength) / 255);
        }
    }
    return frame;
}

QImage DiffImageProvider::requestImage(const QString &id, QSize *size, const QSize &) {
    const bool right = id.startsWith(QLatin1String("right"));
    QImage photo;
    QImage mask;
    QColor tint;
    QColor background;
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
    }

    const QImage frame = compose(photo, mask, tint, background);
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
