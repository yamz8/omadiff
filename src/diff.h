#pragma once

#include <QList>
#include <QString>

// A file larger than this is refused rather than read into the diff. 8 MiB
// covers source, notes and config; past that the line list alone stops being
// a useful thing to scroll.
inline constexpr qint64 kMaxFileBytes = 8 * 1024 * 1024;

// A line longer than this is still compared in full, but cut off on screen.
// A multi-megabyte minified line would otherwise ask the view for a scene
// millions of pixels wide.
inline constexpr int kMaxColumns = 10000;

enum class DiffKind { Equal, Delete, Insert, Change };

struct DiffSpan {
    int start = 0;
    int length = 0;
};

struct DiffRow {
    int leftLine = 0;
    int rightLine = 0;
    QString leftText;
    QString rightText;
    DiffKind kind = DiffKind::Equal;
    QList<DiffSpan> leftMarks;
    QList<DiffSpan> rightMarks;
};

struct DiffDocument {
    QList<DiffRow> rows;
    int added = 0;
    int removed = 0;
    int leftColumns = 0;
    int rightColumns = 0;
    int leftDigits = 2;
    int rightDigits = 2;
    bool cutOff = false;
};

// What readTextFile could not turn into text. Empty when the read worked.
// These are codes, not sentences: the window translates them, so a language
// switch does not leave a string that was translated once.
namespace FileProblem {
inline constexpr auto Missing = "missing";
inline constexpr auto Directory = "directory";
inline constexpr auto Unreadable = "unreadable";
inline constexpr auto TooLarge = "tooLarge";
inline constexpr auto Binary = "binary";
inline constexpr auto NotUtf8 = "notUtf8";
}

struct TextFile {
    QString text;
    QString problem;
    bool missingNewline = false;
    qint64 bytes = 0;
    // size and mtime observed with the read, so a later save is detectable
    // without hashing the whole file. -1 when the file was not there.
    qint64 stampSize = -1;
    qint64 stampMtime = -1;
};

TextFile readTextFile(const QString &path, qint64 maxBytes = kMaxFileBytes);

// Line diff of two texts. missingNewline is recorded by the caller; it is not
// part of the line comparison (a missing final newline is a notice, not a
// changed line, when the line text matches).
// With ignoreWhitespace, lines that differ only in spaces and tabs are
// equal, each side still showing its own text, and a change in spacing alone
// is not marked inside a changed line.
DiffDocument diffText(const QString &left, const QString &right, bool ignoreWhitespace = false);
