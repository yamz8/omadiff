#include "diff.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStringDecoder>
#include <QVector>

#include <algorithm>

namespace {

int columnsOf(const QString &line) {
    int columns = 0;
    for (const QChar c : line)
        columns += c == QLatin1Char('\t') ? 4 : 1;
    return columns;
}

int digitsOf(int lineCount) {
    int digits = 1;
    for (int n = std::max(1, lineCount); n >= 10; n /= 10)
        ++digits;
    return std::max(2, digits);
}

QStringList splitLines(const QString &text) {
    if (text.isEmpty())
        return {};
    QStringList lines = text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
    // A terminating newline is the end of the last line, not an extra empty one.
    if (text.endsWith(QLatin1Char('\n')))
        lines.removeLast();
    return lines;
}

struct Edit {
    enum class Op { Equal, Delete, Insert } op;
    int left = -1;
    int right = -1;
};

// Longest increasing subsequence of matches, by the right-hand index. The
// matches are already in left-hand order. Patience sorting, O(n log n).
QVector<QPair<int, int>> increasing(const QVector<QPair<int, int>> &matches) {
    const int n = matches.size();
    QVector<int> piles;
    QVector<int> previous(n, -1);
    piles.reserve(n);
    for (int i = 0; i < n; ++i) {
        auto it = std::lower_bound(piles.begin(), piles.end(), i, [&](int pile, int index) {
            return matches[pile].second < matches[index].second;
        });
        if (it != piles.begin())
            previous[i] = *(it - 1);
        if (it == piles.end())
            piles.append(i);
        else
            *it = i;
    }
    QVector<QPair<int, int>> sequence;
    for (int i = piles.isEmpty() ? -1 : piles.last(); i >= 0; i = previous[i])
        sequence.prepend(matches[i]);
    return sequence;
}

// Exact line diff for a region small enough to table. Direction is recovered
// on the way back, so the table only stores lengths.
void diffTable(const QStringList &left, int a0, int a1, const QStringList &right, int b0, int b1,
               QList<Edit> *out) {
    const int n = a1 - a0;
    const int m = b1 - b0;
    QVector<int> lengths((n + 1) * (m + 1), 0);
    auto at = [m](int i, int j) { return i * (m + 1) + j; };
    for (int i = 1; i <= n; ++i) {
        for (int j = 1; j <= m; ++j) {
            if (left[a0 + i - 1] == right[b0 + j - 1])
                lengths[at(i, j)] = lengths[at(i - 1, j - 1)] + 1;
            else
                lengths[at(i, j)] = std::max(lengths[at(i - 1, j)], lengths[at(i, j - 1)]);
        }
    }
    QList<Edit> backward;
    int i = n, j = m;
    while (i > 0 && j > 0) {
        if (left[a0 + i - 1] == right[b0 + j - 1]) {
            backward.append({Edit::Op::Equal, a0 + i - 1, b0 + j - 1});
            --i;
            --j;
        } else if (lengths[at(i - 1, j)] >= lengths[at(i, j - 1)]) {
            backward.append({Edit::Op::Delete, a0 + i - 1, -1});
            --i;
        } else {
            backward.append({Edit::Op::Insert, -1, b0 + j - 1});
            --j;
        }
    }
    while (i > 0)
        backward.append({Edit::Op::Delete, a0 + --i, -1});
    while (j > 0)
        backward.append({Edit::Op::Insert, -1, b0 + --j});
    for (int k = backward.size() - 1; k >= 0; --k)
        out->append(backward[k]);
}

// A region with nothing safe to anchor on, and too big to table, is shown as
// every left line removed and every right line added. That is a real diff,
// just not the tightest one, and it stays fast on two unrelated files.
void diffUnaligned(int a0, int a1, int b0, int b1, QList<Edit> *out) {
    for (int i = a0; i < a1; ++i)
        out->append({Edit::Op::Delete, i, -1});
    for (int j = b0; j < b1; ++j)
        out->append({Edit::Op::Insert, -1, j});
}

// Patience diff: lines that occur once on each side, in the same order, are
// anchors, and only the gaps between them are compared. Recursion is capped
// because a chain of single anchors would otherwise be one frame per line;
// past the cap the remainder is tabled or shown unaligned, which is still a
// correct diff.
void diffRange(const QStringList &left, int a0, int a1, const QStringList &right, int b0, int b1,
               QList<Edit> *out, int depth) {
    while (a0 < a1 && b0 < b1 && left[a0] == right[b0]) {
        out->append({Edit::Op::Equal, a0, b0});
        ++a0;
        ++b0;
    }
    int suffix = 0;
    while (a0 < a1 - suffix && b0 < b1 - suffix && left[a1 - 1 - suffix] == right[b1 - 1 - suffix])
        ++suffix;
    a1 -= suffix;
    b1 -= suffix;

    if (a0 == a1) {
        for (int j = b0; j < b1; ++j)
            out->append({Edit::Op::Insert, -1, j});
    } else if (b0 == b1) {
        for (int i = a0; i < a1; ++i)
            out->append({Edit::Op::Delete, i, -1});
    } else if (depth >= 500) {
        const qint64 cells = qint64(a1 - a0) * (b1 - b0);
        if (cells <= 1000000)
            diffTable(left, a0, a1, right, b0, b1, out);
        else
            diffUnaligned(a0, a1, b0, b1, out);
    } else {
        QHash<QString, int> countLeft, countRight, onlyRight;
        for (int i = a0; i < a1; ++i)
            ++countLeft[left[i]];
        for (int j = b0; j < b1; ++j)
            ++countRight[right[j]];
        for (int j = b0; j < b1; ++j)
            if (countRight.value(right[j]) == 1 && countLeft.value(right[j]) == 1)
                onlyRight.insert(right[j], j);

        QVector<QPair<int, int>> matches;
        for (int i = a0; i < a1; ++i)
            if (const auto found = onlyRight.constFind(left[i]); found != onlyRight.cend())
                matches.append({i, found.value()});

        const QVector<QPair<int, int>> anchors = increasing(matches);
        if (anchors.isEmpty()) {
            const qint64 cells = qint64(a1 - a0) * (b1 - b0);
            if (cells <= 1000000)
                diffTable(left, a0, a1, right, b0, b1, out);
            else
                diffUnaligned(a0, a1, b0, b1, out);
        } else {
            int fromLeft = a0, fromRight = b0;
            for (const auto &anchor : anchors) {
                diffRange(left, fromLeft, anchor.first, right, fromRight, anchor.second, out, depth + 1);
                out->append({Edit::Op::Equal, anchor.first, anchor.second});
                fromLeft = anchor.first + 1;
                fromRight = anchor.second + 1;
            }
            diffRange(left, fromLeft, a1, right, fromRight, b1, out, depth + 1);
        }
    }

    for (int s = suffix; s > 0; --s)
        out->append({Edit::Op::Equal, a1 + suffix - s, b1 + suffix - s});
}

bool isWord(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }

struct Token {
    int start = 0;
    int length = 0;
};

QList<Token> tokensOf(const QString &text) {
    QList<Token> tokens;
    for (int i = 0; i < text.size();) {
        const bool word = isWord(text[i]);
        int j = i + 1;
        while (j < text.size() && isWord(text[j]) == word)
            ++j;
        tokens.append({i, j - i});
        i = j;
    }
    return tokens;
}

QList<DiffSpan> marksFor(const QString &text, bool whole) {
    if (text.isEmpty())
        return {};
    if (whole)
        return {{0, int(text.size())}};
    return {};
}

// Intra-line marks for one changed pair. A line that is huge, or that changed
// in every token, is marked as a whole so the row still shows what moved.
void markChange(const QString &left, const QString &right, QList<DiffSpan> *leftMarks,
                QList<DiffSpan> *rightMarks, bool ignoreWhitespace) {
    const QList<Token> leftTokens = tokensOf(left);
    const QList<Token> rightTokens = tokensOf(right);
    if (leftTokens.size() > 400 || rightTokens.size() > 400 || left.size() > kMaxColumns
        || right.size() > kMaxColumns) {
        *leftMarks = marksFor(left, true);
        *rightMarks = marksFor(right, true);
        return;
    }

    QStringList leftText, rightText;
    leftText.reserve(leftTokens.size());
    rightText.reserve(rightTokens.size());
    // Ignoring whitespace, a token is compared without its spaces, so "a  =  b"
    // and "a = b" are the same three tokens.
    for (const Token &token : leftTokens)
        leftText.append(ignoreWhitespace ? left.mid(token.start, token.length).simplified()
                                         : left.mid(token.start, token.length));
    for (const Token &token : rightTokens)
        rightText.append(ignoreWhitespace ? right.mid(token.start, token.length).simplified()
                                          : right.mid(token.start, token.length));

    QList<Edit> edits;
    diffRange(leftText, 0, leftText.size(), rightText, 0, rightText.size(), &edits, 0);

    auto collect = [](const QList<Edit> &edits, Edit::Op op, const QList<Token> &tokens, const QStringList &text) {
        QList<DiffSpan> spans;
        for (const Edit &edit : edits) {
            if (edit.op != op)
                continue;
            const int index = op == Edit::Op::Delete ? edit.left : edit.right;
            // Only spaces, and spaces are being ignored.
            if (text[index].isEmpty())
                continue;
            const Token &token = tokens[index];
            if (!spans.isEmpty() && spans.last().start + spans.last().length == token.start)
                spans.last().length += token.length;
            else
                spans.append({token.start, token.length});
        }
        return spans;
    };
    *leftMarks = collect(edits, Edit::Op::Delete, leftTokens, leftText);
    *rightMarks = collect(edits, Edit::Op::Insert, rightTokens, rightText);
}

} // namespace

// QStringDecoder's hasError() does not flag every illegal byte, so reject
// UTF-8 here before decoding. A lone continuation byte is not text.
static bool validUtf8(const QByteArray &bytes) {
    const auto *data = reinterpret_cast<const uchar *>(bytes.constData());
    const int size = bytes.size();
    for (int i = 0; i < size;) {
        const uchar c = data[i];
        int extra = 0;
        if (c <= 0x7F) {
            ++i;
            continue;
        }
        if ((c & 0xE0) == 0xC0) {
            extra = 1;
            if (c < 0xC2)
                return false;
        } else if ((c & 0xF0) == 0xE0) {
            extra = 2;
        } else if ((c & 0xF8) == 0xF0) {
            extra = 3;
            if (c > 0xF4)
                return false;
        } else {
            return false;
        }
        if (i + extra >= size)
            return false;
        for (int k = 1; k <= extra; ++k)
            if ((data[i + k] & 0xC0) != 0x80)
                return false;
        // U+D800–U+DFFF are UTF-16 surrogates, not Unicode scalar values.
        if (c == 0xED && extra == 2 && data[i + 1] >= 0xA0)
            return false;
        if (c == 0xE0 && extra == 2 && data[i + 1] < 0xA0)
            return false;
        if (c == 0xF0 && extra == 3 && data[i + 1] < 0x90)
            return false;
        if (c == 0xF4 && extra == 3 && data[i + 1] > 0x8F)
            return false;
        i += extra + 1;
    }
    return true;
}

TextFile readTextFile(const QString &path, qint64 maxBytes) {
    TextFile result;
    const QFileInfo info(path);
    if (!info.exists()) {
        result.problem = QLatin1String(FileProblem::Missing);
        return result;
    }
    if (info.isDir()) {
        result.problem = QLatin1String(FileProblem::Directory);
        result.stampSize = info.size();
        result.stampMtime = info.lastModified().toMSecsSinceEpoch();
        return result;
    }
    if (!info.isReadable()) {
        result.problem = QLatin1String(FileProblem::Unreadable);
        result.bytes = info.size();
        result.stampSize = info.size();
        result.stampMtime = info.lastModified().toMSecsSinceEpoch();
        return result;
    }
    if (info.size() > maxBytes) {
        result.problem = QLatin1String(FileProblem::TooLarge);
        result.bytes = info.size();
        result.stampSize = info.size();
        result.stampMtime = info.lastModified().toMSecsSinceEpoch();
        return result;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        result.problem = QLatin1String(FileProblem::Unreadable);
        return result;
    }
    const QByteArray bytes = file.readAll();
    result.bytes = bytes.size();
    result.stampSize = bytes.size();
    result.stampMtime = QFileInfo(path).lastModified().toMSecsSinceEpoch();
    if (bytes.size() > maxBytes) {
        result.problem = QLatin1String(FileProblem::TooLarge);
        return result;
    }
    if (bytes.contains('\0')) {
        result.problem = QLatin1String(FileProblem::Binary);
        return result;
    }
    if (!validUtf8(bytes)) {
        result.problem = QLatin1String(FileProblem::NotUtf8);
        return result;
    }

    QString text = QString::fromUtf8(bytes);
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    result.missingNewline = !text.isEmpty() && !text.endsWith(QLatin1Char('\n'));
    result.text = text;
    return result;
}

DiffDocument diffText(const QString &left, const QString &right, bool ignoreWhitespace) {
    const QStringList leftLines = splitLines(left);
    const QStringList rightLines = splitLines(right);

    // Lines are matched by what they say without their spacing, and shown as
    // they are in each file.
    QStringList leftKeys = leftLines, rightKeys = rightLines;
    if (ignoreWhitespace) {
        // All of it, so "a = 1" and "a=1" are the same line.
        auto squeezed = [](QString &line) {
            line.removeIf([](QChar c) { return c.isSpace(); });
        };
        for (QString &line : leftKeys)
            squeezed(line);
        for (QString &line : rightKeys)
            squeezed(line);
    }

    QList<Edit> edits;
    diffRange(leftKeys, 0, leftKeys.size(), rightKeys, 0, rightKeys.size(), &edits, 0);

    DiffDocument document;
    document.rows.reserve(edits.size());
    for (int i = 0; i < edits.size();) {
        if (edits[i].op == Edit::Op::Equal) {
            const int leftIndex = edits[i].left;
            const int rightIndex = edits[i].right;
            const QString &text = leftLines[leftIndex];
            const QString &other = rightLines[rightIndex];
            document.rows.append({leftIndex + 1, rightIndex + 1, text, other, DiffKind::Equal, {}, {}});
            document.leftColumns = std::max(document.leftColumns, columnsOf(text));
            document.rightColumns = std::max(document.rightColumns, columnsOf(other));
            document.cutOff = document.cutOff || columnsOf(text) > kMaxColumns || columnsOf(other) > kMaxColumns;
            ++i;
            continue;
        }

        QList<Edit> deleted, inserted;
        while (i < edits.size() && edits[i].op != Edit::Op::Equal) {
            if (edits[i].op == Edit::Op::Delete)
                deleted.append(edits[i]);
            else
                inserted.append(edits[i]);
            ++i;
        }
        const int paired = std::min(deleted.size(), inserted.size());
        for (int p = 0; p < paired; ++p) {
            const QString &leftText = leftLines[deleted[p].left];
            const QString &rightText = rightLines[inserted[p].right];
            QList<DiffSpan> leftMarks, rightMarks;
            markChange(leftText, rightText, &leftMarks, &rightMarks, ignoreWhitespace);
            document.rows.append({deleted[p].left + 1, inserted[p].right + 1, leftText, rightText,
                                  DiffKind::Change, leftMarks, rightMarks});
            document.leftColumns = std::max(document.leftColumns, columnsOf(leftText));
            document.rightColumns = std::max(document.rightColumns, columnsOf(rightText));
            document.cutOff = document.cutOff || columnsOf(leftText) > kMaxColumns
                              || columnsOf(rightText) > kMaxColumns;
            ++document.added;
            ++document.removed;
        }
        for (int p = paired; p < deleted.size(); ++p) {
            const QString &text = leftLines[deleted[p].left];
            document.rows.append({deleted[p].left + 1, 0, text, {}, DiffKind::Delete, {}, {}});
            document.leftColumns = std::max(document.leftColumns, columnsOf(text));
            document.cutOff = document.cutOff || columnsOf(text) > kMaxColumns;
            ++document.removed;
        }
        for (int p = paired; p < inserted.size(); ++p) {
            const QString &text = rightLines[inserted[p].right];
            document.rows.append({0, inserted[p].right + 1, {}, text, DiffKind::Insert, {}, {}});
            document.rightColumns = std::max(document.rightColumns, columnsOf(text));
            document.cutOff = document.cutOff || columnsOf(text) > kMaxColumns;
            ++document.added;
        }
    }

    document.leftDigits = digitsOf(leftLines.size());
    document.rightDigits = digitsOf(rightLines.size());
    return document;
}
