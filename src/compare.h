#pragma once

#include <QImage>
#include <QList>
#include <QRect>
#include <QString>

#include "diff.h"
#include "imagediff.h"

struct CompareOptions {
    bool ignoreWhitespace = false;
    int tolerance = kDefaultTolerance;
};

// Everything one comparison of two files found. The window and the `check`
// command both read it, so they can never disagree about what differs.
struct CompareOutcome {
    int generation = 0;
    TextFile left;
    TextFile right;
    DiffDocument document;
    bool compared = false;
    bool images = false;
    bool sameSize = false;
    bool firstFrame = false;
    int pixelsDiffer = -1;
    int leftWidth = 0;
    int leftHeight = 0;
    int rightWidth = 0;
    int rightHeight = 0;
    QString compareProblem;
    QImage leftDisplay;
    QImage rightDisplay;
    QImage mask;
    // In the mask's pixels, which are the full picture's unless it was scaled
    // down for the window.
    QList<QRect> boxes;
};

// Reads both files and compares them, as text or as pictures. Slow on large
// files, so the window calls it off the GUI thread. generation is handed back
// untouched, for a caller that needs to tell a stale answer from a fresh one.
CompareOutcome compareFiles(int generation, const QString &leftPath, const QString &rightPath,
                            const CompareOptions &options = {});
