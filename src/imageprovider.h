#pragma once

#include <QColor>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>

// Hands the window the two pictures, with the differences already marked.
// requestImage can run off the GUI thread, so the pictures are guarded.
class DiffImageProvider : public QQuickImageProvider {
public:
    DiffImageProvider();

    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override;

    void setImages(const QImage &left, const QImage &right, const QImage &mask, const QList<QRect> &boxes);
    void clear();
    // Returns whether the tint changed, so the window can reload the pictures.
    bool setTints(const QColor &left, const QColor &right, const QColor &background);
    // "mark" boxes the differences, "changes" hides what matches, and "plain"
    // is the picture alone. Pictures open on "mark".
    bool setStyle(const QString &style);

    // One picture as the window shows it in a style, on a checker so that
    // transparency is visible.
    static QImage compose(const QImage &photo, const QImage &mask, const QList<QRect> &boxes,
                          const QColor &background, const QString &style);
    // Both pictures in a style, next to each other, as one picture to save.
    static QImage joined(const QImage &left, const QImage &right, const QImage &mask, const QList<QRect> &boxes,
                         const QColor &background, const QString &style);
    // That, for the pictures and the style on screen now.
    QImage sideBySide() const;

private:

    mutable QMutex m_mutex;
    QImage m_left;
    QImage m_right;
    QImage m_mask;
    QList<QRect> m_boxes;
    QColor m_leftTint = QColor("#f7768e");
    QColor m_rightTint = QColor("#9ece6a");
    QColor m_background = QColor("#0e0e10");
    QString m_style = QStringLiteral("mark");
    QImage m_cachedLeft;
    QImage m_cachedRight;
    bool m_cacheValid = false;
};
