#pragma once

#include <QImage>
#include <QList>
#include <QRect>
#include <QString>

// Past this, a decoded picture is too big to compare on the GUI machine
// without a long stall. A 12 megapixel photo still fits; an 8K frame does not.
inline constexpr qint64 kMaxImagePixels = 16000000;

// Longest side of the picture handed to the window. The pixel count is from
// the full image; only the on-screen copy is scaled.
inline constexpr int kMaxImageDisplay = 1600;

struct ImageLoad {
    QImage image;
    bool tooLarge = false;
    bool firstFrame = false;
};

// Reads a picture Qt can decode. tooLarge is set when it decoded, or would
// decode, to more than maxPixels. A null image with tooLarge false means this
// is not a picture (the caller keeps the text-file error).
ImageLoad loadImageFile(const QString &path, qint64 maxPixels = kMaxImagePixels);

struct ImagePair {
    bool sameSize = false;
    // Full-resolution count. -1 when the sizes differ and no count was made.
    int pixelsDiffer = -1;
    QImage leftDisplay;
    QImage rightDisplay;
    // Display-sized, one byte per pixel, 255 where the matching source block
    // has any changed pixel. Empty when the sizes differ.
    QImage mask;
    // One box per difference, in the mask's pixels, in reading order.
    QList<QRect> boxes;
};

// Boxes around the clusters of marked pixels in a mask. Marks that nearly
// touch share a box, so a changed word is one difference and not one per letter.
QList<QRect> differenceBoxes(const QImage &mask);

ImagePair compareImages(const QImage &left, const QImage &right);
