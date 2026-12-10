#include "compare.h"

namespace {

// A picture is not UTF-8 text, so the text reader refuses it. Try it as a
// picture then, and keep the text error when it is not one of those either.
// The size limit is the text reader's too: a photograph or a large screenshot
// is often past 8 MB on disk and still a picture worth comparing.
void considerImage(const QString &path, TextFile *file, ImageLoad *image) {
    if (file->problem != QLatin1String(FileProblem::Binary) && file->problem != QLatin1String(FileProblem::NotUtf8)
        && file->problem != QLatin1String(FileProblem::TooLarge))
        return;
    *image = loadImageFile(path);
    if (image->tooLarge) {
        file->problem = QStringLiteral("imageTooLarge");
        return;
    }
    if (!image->image.isNull())
        file->problem.clear();
}

} // namespace

CompareOutcome compareFiles(int generation, const QString &leftPath, const QString &rightPath,
                            const CompareOptions &options) {
    CompareOutcome outcome;
    outcome.generation = generation;
    outcome.left = readTextFile(leftPath);
    outcome.right = readTextFile(rightPath);
    ImageLoad leftImage;
    ImageLoad rightImage;
    considerImage(leftPath, &outcome.left, &leftImage);
    considerImage(rightPath, &outcome.right, &rightImage);
    if (!outcome.left.problem.isEmpty() || !outcome.right.problem.isEmpty())
        return outcome;

    const bool leftIsImage = !leftImage.image.isNull();
    const bool rightIsImage = !rightImage.image.isNull();
    if (leftIsImage != rightIsImage) {
        outcome.compareProblem = QStringLiteral("kindMismatch");
        return outcome;
    }
    if (leftIsImage) {
        const ImagePair pair = compareImages(leftImage.image, rightImage.image, options.tolerance);
        outcome.images = true;
        outcome.compared = true;
        outcome.sameSize = pair.sameSize;
        outcome.pixelsDiffer = pair.pixelsDiffer;
        outcome.firstFrame = leftImage.firstFrame || rightImage.firstFrame;
        outcome.leftWidth = leftImage.image.width();
        outcome.leftHeight = leftImage.image.height();
        outcome.rightWidth = rightImage.image.width();
        outcome.rightHeight = rightImage.image.height();
        outcome.leftDisplay = pair.leftDisplay;
        outcome.rightDisplay = pair.rightDisplay;
        outcome.mask = pair.mask;
        outcome.boxes = pair.boxes;
        return outcome;
    }

    outcome.document = diffText(outcome.left.text, outcome.right.text, options.ignoreWhitespace);
    outcome.compared = true;
    return outcome;
}
