#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QProcess>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>

#include "backend.h"
#include "cli.h"
#include "compare.h"
#include "imageprovider.h"
#include "diff.h"
#include "filepicker.h"
#include "imagediff.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

class FakePicker : public FilePicker {
public:
    explicit FakePicker(QObject *parent = nullptr) : FilePicker(parent) {}
    void pickFile(int side, const QString &) override { picked = side; }
    int picked = -1;
};

QString checkRoundTrip(const QStringList &left, const QStringList &right) {
    const DiffDocument doc = diffText(left.join('\n') + (left.isEmpty() ? "" : "\n"),
                                      right.join('\n') + (right.isEmpty() ? "" : "\n"));
    QStringList gotLeft, gotRight;
    int previousLeft = 0, previousRight = 0;
    for (int i = 0; i < doc.rows.size(); ++i) {
        const DiffRow &row = doc.rows[i];
        if (row.kind != DiffKind::Insert) {
            if (row.leftLine != previousLeft + 1)
                return QString("row %1 left line %2").arg(i).arg(row.leftLine);
            gotLeft << row.leftText;
            previousLeft = row.leftLine;
        } else if (row.leftLine != 0) {
            return QString("row %1 has a left line on an insert").arg(i);
        }
        if (row.kind != DiffKind::Delete) {
            if (row.rightLine != previousRight + 1)
                return QString("row %1 right line %2").arg(i).arg(row.rightLine);
            gotRight << row.rightText;
            previousRight = row.rightLine;
        } else if (row.rightLine != 0) {
            return QString("row %1 has a right line on a delete").arg(i);
        }
        if (row.kind == DiffKind::Equal && row.leftText != row.rightText)
            return QString("row %1 equal texts differ").arg(i);
    }
    if (gotLeft != left)
        return QString("left became %1").arg(gotLeft.join('|'));
    if (gotRight != right)
        return QString("right became %1").arg(gotRight.join('|'));
    return {};
}

} // namespace

class OmadiffTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void identicalFilesHaveNoChanges() {
        const DiffDocument doc = diffText("alpha\nbeta\n", "alpha\nbeta\n");
        QCOMPARE(doc.added, 0);
        QCOMPARE(doc.removed, 0);
        QCOMPARE(doc.rows.size(), 2);
        QCOMPARE(doc.rows[0].kind, DiffKind::Equal);
        QCOMPARE(doc.rows[1].leftText, QString("beta"));
    }

    void emptyAgainstLinesIsAnInsert() {
        const DiffDocument doc = diffText("", "one\ntwo\n");
        QCOMPARE(doc.added, 2);
        QCOMPARE(doc.removed, 0);
        QCOMPARE(doc.rows[0].kind, DiffKind::Insert);
        QCOMPARE(doc.rows[0].rightText, QString("one"));
        QCOMPARE(doc.rows[1].rightLine, 2);
    }

    void aDeletedLineStaysOnTheLeft() {
        const DiffDocument doc = diffText("one\ngone\ntwo\n", "one\ntwo\n");
        QCOMPARE(doc.removed, 1);
        QCOMPARE(doc.added, 0);
        QCOMPARE(doc.rows[1].kind, DiffKind::Delete);
        QCOMPARE(doc.rows[1].leftText, QString("gone"));
        QCOMPARE(doc.rows[1].rightLine, 0);
        QCOMPARE(doc.rows[2].kind, DiffKind::Equal);
        QCOMPARE(doc.rows[2].rightLine, 2);
    }

    void aChangedWordIsMarkedAndTheRestIsNot() {
        const DiffDocument doc = diffText("the cat sat\n", "the dog sat\n");
        QCOMPARE(doc.rows.size(), 1);
        QCOMPARE(doc.rows[0].kind, DiffKind::Change);
        QCOMPARE(doc.added, 1);
        QCOMPARE(doc.removed, 1);
        QCOMPARE(doc.rows[0].leftMarks.size(), 1);
        QCOMPARE(doc.rows[0].leftText.mid(doc.rows[0].leftMarks[0].start, doc.rows[0].leftMarks[0].length),
                 QString("cat"));
        QCOMPARE(doc.rows[0].rightText.mid(doc.rows[0].rightMarks[0].start, doc.rows[0].rightMarks[0].length),
                 QString("dog"));
    }

    void duplicateLinesDoNotSwallowANeighbor() {
        QVERIFY2(checkRoundTrip({"a", "b", "b", "c"}, {"a", "b", "c"}).isEmpty(),
                 qPrintable(checkRoundTrip({"a", "b", "b", "c"}, {"a", "b", "c"})));
        const DiffDocument doc = diffText("a\nb\nb\nc\n", "a\nb\nc\n");
        QCOMPARE(doc.removed, 1);
        QCOMPARE(doc.added, 0);
    }

    void aChangeInALongFileStaysAChange() {
        QStringList left;
        for (int i = 0; i < 3000; ++i)
            left << QString("line %1").arg(i);
        QStringList right = left;
        right[1500] = "changed";
        const DiffDocument doc = diffText(left.join('\n') + '\n', right.join('\n') + '\n');
        QCOMPARE(doc.added, 1);
        QCOMPARE(doc.removed, 1);
    }

    void unrelatedFilesStillDiff() {
        QStringList left, right;
        for (int i = 0; i < 2500; ++i) {
            left << QString("L%1").arg(i);
            right << QString("R%1").arg(i);
        }
        const DiffDocument doc = diffText(left.join('\n') + '\n', right.join('\n') + '\n');
        QCOMPARE(doc.added, 2500);
        QCOMPARE(doc.removed, 2500);
        const QString problem = checkRoundTrip(left, right);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    void randomDiffsRoundTrip() {
        QRandomGenerator random(1);
        for (int n = 0; n < 40; ++n) {
            QStringList left, right;
            for (int i = 0; i < random.bounded(0, 30); ++i)
                left << QString("L%1-%2").arg(random.bounded(6)).arg(i);
            for (int i = 0; i < random.bounded(0, 30); ++i)
                right << QString("R%1-%2").arg(random.bounded(6)).arg(i);
            if (!left.isEmpty() && !right.isEmpty())
                right[random.bounded(right.size())] = left[random.bounded(left.size())];
            const QString problem = checkRoundTrip(left, right);
            QVERIFY2(problem.isEmpty(), qPrintable(problem));
        }
    }

    void readTextFileReportsWhatIsWrong() {
        QTemporaryDir dir;
        const TextFile missing = readTextFile(dir.filePath("nope.txt"));
        QCOMPARE(missing.problem, QString(FileProblem::Missing));

        QCOMPARE(readTextFile(dir.path()).problem, QString(FileProblem::Directory));

        const QString binary = dir.filePath("binary");
        QVERIFY(write(binary, QByteArray("a\0b", 3)));
        QCOMPARE(readTextFile(binary).problem, QString(FileProblem::Binary));

        const QString latin = dir.filePath("latin");
        QVERIFY(write(latin, QByteArray("caf\xe9")));
        QCOMPARE(readTextFile(latin).problem, QString(FileProblem::NotUtf8));

        const QString big = dir.filePath("big");
        QVERIFY(write(big, QByteArray("abcdef")));
        QCOMPARE(readTextFile(big, 4).problem, QString(FileProblem::TooLarge));

        const QString text = dir.filePath("notes.txt");
        QVERIFY(write(text, "one\r\ntwo"));
        const TextFile notes = readTextFile(text);
        QVERIFY(notes.problem.isEmpty());
        QVERIFY(notes.missingNewline);
        QCOMPARE(notes.text, QString("one\ntwo"));
    }

    void missingFileIsReported() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "a\n"));
        Backend backend;
        backend.openPath(0, dir.filePath("a.txt"));
        backend.openPath(1, dir.filePath("nope.txt"));
        QTRY_COMPARE(backend.rightProblem(), QString(FileProblem::Missing));
        QVERIFY(!backend.ready());
        QVERIFY(!backend.busy());
    }

    void swapSidesSwapsTheDiff() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "one\n"));
        QVERIFY(write(dir.filePath("b.txt"), "one\ntwo\n"));
        Backend backend;
        backend.openPath(0, dir.filePath("a.txt"));
        backend.openPath(1, dir.filePath("b.txt"));
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.added(), 1);
        QCOMPARE(backend.removed(), 0);
        backend.swapSides();
        QTRY_COMPARE(backend.removed(), 1);
        QCOMPARE(backend.added(), 0);
        QCOMPARE(backend.leftName(), QString("b.txt"));
    }

    void reloadSeesASave() {
        QTemporaryDir dir;
        const QString left = dir.filePath("left.txt");
        const QString right = dir.filePath("right.txt");
        QVERIFY(write(left, "same\n"));
        QVERIFY(write(right, "same\n"));
        Backend backend;
        backend.openPath(0, left);
        backend.openPath(1, right);
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.added(), 0);
        QVERIFY(write(right, "same\nchanged\n"));
        QTRY_COMPARE(backend.added(), 1);
    }

    void changedPixelsAreCounted() {
        QImage left(6, 4, QImage::Format_ARGB32);
        left.fill(Qt::white);
        QImage right = left;
        right.setPixel(1, 2, qRgb(1, 2, 3));
        const ImagePair pair = compareImages(left, right);
        QVERIFY(pair.sameSize);
        QCOMPARE(pair.pixelsDiffer, 1);
        QImage noisy = left;
        noisy.setPixel(0, 0, qRgb(250, 250, 250));
        QCOMPARE(compareImages(left, noisy).pixelsDiffer, 0);
        QImage edited = left;
        edited.setPixel(0, 0, qRgb(80, 80, 80));
        QCOMPARE(compareImages(left, edited).pixelsDiffer, 1);
        QCOMPARE(pair.mask.size(), pair.leftDisplay.size());
        QVERIFY(pair.mask.constScanLine(2)[1] == 255);

        right = left;
        QCOMPARE(compareImages(left, right).pixelsDiffer, 0);

        QImage taller(6, 5, QImage::Format_ARGB32);
        taller.fill(Qt::white);
        const ImagePair sizes = compareImages(left, taller);
        QVERIFY(!sizes.sameSize);
        QCOMPARE(sizes.pixelsDiffer, -1);
    }

    void differencesAreBoxedInReadingOrder() {
        QImage left(200, 200, QImage::Format_ARGB32);
        left.fill(Qt::black);
        QImage right = left;
        // Three changes: bottom left, top right, and two marks near enough
        // to each other at the top left to count as one.
        for (const QRect &spot : {QRect(20, 160, 6, 6), QRect(150, 20, 6, 6), QRect(20, 20, 4, 4), QRect(30, 22, 4, 4)})
            for (int y = spot.top(); y <= spot.bottom(); ++y)
                for (int x = spot.left(); x <= spot.right(); ++x)
                    right.setPixel(x, y, qRgb(255, 255, 255));
        const ImagePair pair = compareImages(left, right);
        QCOMPARE(pair.boxes.size(), 3);
        QCOMPARE(pair.boxes.at(0), QRect(QPoint(20, 20), QPoint(33, 25)));
        QCOMPARE(pair.boxes.at(1), QRect(150, 20, 6, 6));
        QCOMPARE(pair.boxes.at(2), QRect(20, 160, 6, 6));
    }

    void aPictureFilePastTheTextLimitIsStillAPicture() {
        // Noise doesn't compress, so this PNG is well over the 8 MB a text
        // file may be.
        QTemporaryDir dir;
        QImage left(2000, 1500, QImage::Format_RGB32);
        auto *random = QRandomGenerator::global();
        for (int y = 0; y < left.height(); ++y) {
            auto *line = reinterpret_cast<QRgb *>(left.scanLine(y));
            for (int x = 0; x < left.width(); ++x)
                line[x] = random->generate() | 0xff000000;
        }
        QImage right = left;
        right.setPixel(10, 10, left.pixel(10, 10) ^ 0x00ffffff);
        QVERIFY(left.save(dir.filePath("a.png")));
        QVERIFY(right.save(dir.filePath("b.png")));
        QVERIFY(QFileInfo(dir.filePath("a.png")).size() > kMaxFileBytes);
        const CompareOutcome outcome = compareFiles(0, dir.filePath("a.png"), dir.filePath("b.png"));
        QVERIFY2(outcome.left.problem.isEmpty(), qPrintable(outcome.left.problem));
        QVERIFY(outcome.images);
        QCOMPARE(outcome.pixelsDiffer, 1);

        // A big file that is not a picture is still just too large.
        QVERIFY(write(dir.filePath("big.txt"), QByteArray(kMaxFileBytes + 1, 'x')));
        const CompareOutcome text = compareFiles(0, dir.filePath("big.txt"), dir.filePath("a.png"));
        QCOMPARE(text.left.problem, QString("tooLarge"));
    }

    void anImageOverTheCapIsRefused() {
        QTemporaryDir dir;
        QImage image(3, 3, QImage::Format_ARGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(dir.filePath("big.png")));
        const ImageLoad loaded = loadImageFile(dir.filePath("big.png"), 4);
        QVERIFY(loaded.tooLarge);
        QVERIFY(loaded.image.isNull());
    }

    void imagesReportChangedPixels() {
        QTemporaryDir dir;
        QImage left(8, 6, QImage::Format_ARGB32);
        left.fill(Qt::white);
        QImage right = left;
        right.setPixel(2, 3, qRgb(0, 0, 0));
        QVERIFY(left.save(dir.filePath("a.png")));
        QVERIFY(right.save(dir.filePath("b.png")));

        Backend backend;
        backend.openPath(0, dir.filePath("a.png"));
        backend.openPath(1, dir.filePath("b.png"));
        QTRY_VERIFY(backend.imageMode());
        QVERIFY(!backend.busy());
        QVERIFY(backend.sameImageSize());
        QCOMPARE(backend.pixelsDiffer(), 1);
        QCOMPARE(backend.leftImageWidth(), 8);
        QCOMPARE(backend.rightImageHeight(), 6);
    }

    void anImageAndTextAreNotCompared() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("note.txt"), "hello\n"));
        QImage image(4, 4, QImage::Format_ARGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(dir.filePath("pic.png")));

        Backend backend;
        backend.openPath(0, dir.filePath("note.txt"));
        backend.openPath(1, dir.filePath("pic.png"));
        QTRY_COMPARE(backend.compareProblem(), QString("kindMismatch"));
        QVERIFY(!backend.imageMode());
        QVERIFY(!backend.ready());
    }

    void aBinaryFileThatIsNotAnImageStaysBinary() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("note.txt"), "hello\n"));
        QVERIFY(write(dir.filePath("blob"), QByteArray("a\0b", 3)));
        Backend backend;
        backend.openPath(0, dir.filePath("note.txt"));
        backend.openPath(1, dir.filePath("blob"));
        QTRY_COMPARE(backend.rightProblem(), QString(FileProblem::Binary));
        QVERIFY(!backend.imageMode());
    }

    void namesWalkUpUntilTheyDiffer() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("omacad/docs"));
        QVERIFY(QDir(dir.path()).mkpath("omacad-edits/docs"));
        QVERIFY(write(dir.filePath("omacad/docs/screenshot.png"), "a\n"));
        QVERIFY(write(dir.filePath("omacad-edits/docs/screenshot.png"), "b\n"));
        Backend backend;
        backend.openPath(0, dir.filePath("omacad/docs/screenshot.png"));
        backend.openPath(1, dir.filePath("omacad-edits/docs/screenshot.png"));
        QCOMPARE(backend.leftName(), QString("omacad/docs/screenshot.png"));
        QCOMPARE(backend.rightName(), QString("omacad-edits/docs/screenshot.png"));
    }

    void nextChangeWalksTheDifferences() {
        Backend backend;
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "a\nb\nc\n"));
        QVERIFY(write(dir.filePath("b.txt"), "a\nB\nc\nD\n"));
        backend.openPath(0, dir.filePath("a.txt"));
        backend.openPath(1, dir.filePath("b.txt"));
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.cursorRow(), 1);
        QCOMPARE(backend.nextChange(1), 3);
        QCOMPARE(backend.previousChange(3), 1);
        QCOMPARE(backend.nextChange(3), -1);
    }

    void nextChangeStopsOncePerRunOfChanges() {
        Backend backend;
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "a\nb\nc\nd\ne\n"));
        QVERIFY(write(dir.filePath("b.txt"), "a\nB\nC\nd\ne\nF\nG\n"));
        backend.openPath(0, dir.filePath("a.txt"));
        backend.openPath(1, dir.filePath("b.txt"));
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.cursorRow(), 1);
        QCOMPARE(backend.nextChange(1), 5);
        QCOMPARE(backend.nextChange(5), -1);
        // From inside a run, back is the start of that run.
        QCOMPARE(backend.previousChange(6), 5);
        QCOMPARE(backend.previousChange(5), 1);
    }

    void changesOnlyListsJustTheChangedRows() {
        Backend backend;
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "a\nb\nc\nd\ne\n"));
        QVERIFY(write(dir.filePath("b.txt"), "a\nB\nC\nd\ne\nF\nG\n"));
        backend.openPath(0, dir.filePath("a.txt"));
        backend.openPath(1, dir.filePath("b.txt"));
        QTRY_VERIFY(backend.ready());
        DiffModel *rows = backend.rows();
        QCOMPARE(rows->rowCount(), 7);

        // The cursor stays on the line it was on.
        backend.setChangesOnly(true, 5);
        QVERIFY(rows->changesOnly());
        QCOMPARE(rows->rowCount(), 4);
        QCOMPARE(rows->count(), 7);
        QCOMPARE(backend.cursorRow(), 2);
        QCOMPARE(rows->data(rows->index(0), DiffModel::RightTextRole).toString(), QString("B"));
        QCOMPARE(rows->data(rows->index(2), DiffModel::RightTextRole).toString(), QString("F"));
        // Lines d and e were left out above F, and nothing between B and C.
        QVERIFY(!rows->data(rows->index(1), DiffModel::GapBeforeRole).toBool());
        QVERIFY(rows->data(rows->index(2), DiffModel::GapBeforeRole).toBool());
        QCOMPARE(backend.nextChange(0), 2);
        QCOMPARE(backend.previousChange(2), 0);

        // A hidden line maps to the next one shown.
        backend.setChangesOnly(false, 2);
        QCOMPARE(rows->rowCount(), 7);
        QCOMPARE(backend.cursorRow(), 5);
        backend.setChangesOnly(true, 3);
        QCOMPARE(backend.cursorRow(), 2);

        // A reload keeps the view.
        QVERIFY(write(dir.filePath("b.txt"), "a\nb\nc\nd\ne\n"));
        backend.reload();
        QTRY_COMPARE(rows->rowCount(), 0);
        QCOMPARE(rows->count(), 5);
        QVERIFY(backend.ready());
    }

    void aLongFileWithChangesOnlyStaysSmall() {
        Backend backend;
        QTemporaryDir dir;
        QByteArray left, right;
        for (int i = 0; i < 100000; ++i) {
            left += "line " + QByteArray::number(i) + "\n";
            right += (i == 50000 ? QByteArray("changed") : "line " + QByteArray::number(i)) + "\n";
        }
        QVERIFY(write(dir.filePath("a.txt"), left));
        QVERIFY(write(dir.filePath("b.txt"), right));
        backend.openPath(0, dir.filePath("a.txt"));
        backend.openPath(1, dir.filePath("b.txt"));
        QTRY_VERIFY_WITH_TIMEOUT(backend.ready(), 20000);
        backend.setChangesOnly(true, 50000);
        QCOMPARE(backend.rows()->rowCount(), 1);
        QCOMPARE(backend.cursorRow(), 0);
    }

    void spacingCanBeIgnored() {
        const QString left = "int a = 1;\n    return a;\nend\n";
        const QString right = "int  a=1;\n\treturn b;\nend\n";
        const DiffDocument strict = diffText(left, right);
        QCOMPARE(strict.added, 2);
        const DiffDocument loose = diffText(left, right, true);
        // The first line differs only in spacing: equal, each side as written.
        QCOMPARE(loose.rows.at(0).kind, DiffKind::Equal);
        QCOMPARE(loose.rows.at(0).leftText, QString("int a = 1;"));
        QCOMPARE(loose.rows.at(0).rightText, QString("int  a=1;"));
        // The second changed a word, and only the word is marked.
        QCOMPARE(loose.rows.at(1).kind, DiffKind::Change);
        QCOMPARE(loose.rows.at(1).rightMarks.size(), 1);
        QCOMPARE(loose.rows.at(1).rightText.mid(loose.rows.at(1).rightMarks.at(0).start,
                                                  loose.rows.at(1).rightMarks.at(0).length), QString("b"));
        QCOMPARE(loose.added, 1);
        QCOMPARE(loose.removed, 1);

        Backend backend;
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), left.toUtf8()));
        QVERIFY(write(dir.filePath("b.txt"), right.toUtf8()));
        backend.openPath(0, dir.filePath("a.txt"));
        backend.openPath(1, dir.filePath("b.txt"));
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.added(), 2);
        backend.toggleIgnoreWhitespace();
        QVERIFY(backend.ignoreWhitespace());
        QTRY_COMPARE(backend.added(), 1);
    }

    void toleranceDecidesWhatCounts() {
        QImage left(40, 40, QImage::Format_ARGB32);
        left.fill(qRgb(100, 100, 100));
        QImage right = left;
        right.setPixel(5, 5, qRgb(110, 100, 100));
        right.setPixel(20, 20, qRgb(140, 100, 100));
        right.setPixel(30, 30, qRgb(200, 100, 100));
        QCOMPARE(compareImages(left, right).pixelsDiffer, 2);
        QCOMPARE(compareImages(left, right, 0).pixelsDiffer, 3);
        QCOMPARE(compareImages(left, right, 64).pixelsDiffer, 1);

        QTemporaryDir dir;
        QVERIFY(left.save(dir.filePath("a.png")));
        QVERIFY(right.save(dir.filePath("b.png")));
        Backend backend;
        backend.openPath(0, dir.filePath("a.png"));
        backend.openPath(1, dir.filePath("b.png"));
        QTRY_COMPARE(backend.pixelsDiffer(), 2);
        backend.cycleTolerance();
        QTRY_COMPARE(backend.pixelsDiffer(), 1);
        backend.cycleTolerance();
        QTRY_COMPARE(backend.pixelsDiffer(), 3);
        backend.cycleTolerance();
        QTRY_COMPARE(backend.pixelsDiffer(), 2);
    }

    void manyScatteredDifferencesAreBoxedQuickly() {
        // Two unrelated pictures: a mark every few pixels, tens of thousands
        // of them. Joining them pair by pair would take minutes.
        QImage mask(1600, 1600, QImage::Format_Alpha8);
        mask.fill(0);
        for (int y = 0; y < 1600; y += 40)
            for (int x = 0; x < 1600; x += 40)
                mask.scanLine(y)[x] = 255;
        QElapsedTimer timer;
        timer.start();
        const QList<QRect> boxes = differenceBoxes(mask);
        QCOMPARE(boxes.size(), 1600);
        const QImage photo(1600, 1600, QImage::Format_ARGB32);
        const QImage marked = DiffImageProvider::compose(photo, mask, boxes, QColor("#0e0e10"), "mark");
        QCOMPARE(marked.size(), photo.size());
        QVERIFY2(timer.elapsed() < 2000, qPrintable(QString::number(timer.elapsed())));
    }

    void pasteTakesTextPicturesAndFiles() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "one\ntwo\n"));
        Backend backend;
        backend.openPath(0, dir.filePath("a.txt"));

        QGuiApplication::clipboard()->setText("one\nTWO\n");
        backend.paste(1);
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.rightName(), QString("clipboard.txt"));
        QCOMPARE(backend.added(), 1);

        // Two copied files take both sides.
        QVERIFY(write(dir.filePath("b.txt"), "one\n"));
        auto *files = new QMimeData;
        files->setUrls({QUrl::fromLocalFile(dir.filePath("b.txt")), QUrl::fromLocalFile(dir.filePath("a.txt"))});
        QGuiApplication::clipboard()->setMimeData(files);
        backend.paste(0);
        QCOMPARE(backend.leftName(), QString("b.txt"));
        QCOMPARE(backend.rightName(), QString("a.txt"));

        // Two pasted pictures can be told apart.
        QImage image(8, 8, QImage::Format_ARGB32);
        image.fill(Qt::red);
        QGuiApplication::clipboard()->setImage(image);
        backend.paste(0);
        image.fill(Qt::blue);
        QGuiApplication::clipboard()->setImage(image);
        backend.paste(1);
        QTRY_VERIFY(backend.imageMode());
        QCOMPARE(backend.pixelsDiffer(), 64);
        QVERIFY(backend.leftName() != backend.rightName());

        QGuiApplication::clipboard()->clear();
        backend.paste(0);
        QCOMPARE(backend.flash(), QString("clipboardEmpty"));
    }

    void copyTakesTheLineOrTheWholeChange() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "a\nb\nc\nd\n"));
        QVERIFY(write(dir.filePath("b.txt"), "a\nB\nC\nd\nE\n"));
        Backend backend;
        backend.openPath(0, dir.filePath("a.txt"));
        backend.openPath(1, dir.filePath("b.txt"));
        QTRY_VERIFY(backend.ready());
        backend.copyRow(0);
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("a"));
        QCOMPARE(backend.flash(), QString("copied"));
        backend.copyRow(2);
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("-b\n-c\n+B\n+C"));
        backend.copyRow(4);
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("+E"));
    }

    void theMarkedPicturesAreSavedWithoutOverwriting() {
        QTemporaryDir dir;
        QImage left(60, 40, QImage::Format_ARGB32);
        left.fill(Qt::black);
        QImage right = left;
        right.setPixel(10, 10, qRgb(255, 255, 255));
        QVERIFY(left.save(dir.filePath("before.png")));
        QVERIFY(right.save(dir.filePath("after.png")));
        Backend backend;
        backend.setSaveFolder(dir.filePath("out"));
        backend.openPath(0, dir.filePath("before.png"));
        backend.openPath(1, dir.filePath("after.png"));
        QTRY_VERIFY(backend.imageMode());
        backend.saveMarked();
        QTRY_COMPARE(backend.flash(), QString("saved"));
        QCOMPARE(backend.flashDetail(), dir.filePath("out/before vs after.png"));
        const QImage saved(backend.flashDetail());
        QCOMPARE(saved.size(), QSize(60 + 16 + 60, 40));
        backend.saveMarked();
        QTRY_COMPARE(backend.flashDetail(), dir.filePath("out/before vs after 2.png"));
    }

    void oneFileIsComparedWithItsLastCommit() {
        QTemporaryDir dir;
        auto git = [&](const QStringList &arguments) {
            QProcess process;
            process.setWorkingDirectory(dir.path());
            process.start("git", QStringList{"-c", "user.name=Test", "-c", "user.email=test@example.com",
                                             "-c", "commit.gpgsign=false"} + arguments);
            return process.waitForFinished(20000) && process.exitCode() == 0;
        };
        QVERIFY(git({"init", "-q"}));
        QVERIFY(write(dir.filePath("notes.txt"), "one\ntwo\n"));
        QVERIFY(git({"add", "notes.txt"}));
        QVERIFY(git({"commit", "-q", "-m", "Add notes"}));
        QVERIFY(write(dir.filePath("notes.txt"), "one\ntwo\nthree\n"));
        QVERIFY(write(dir.filePath("loose.txt"), "never committed\n"));

        Backend backend;
        backend.openAgainstHead(dir.filePath("notes.txt"));
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.leftName(), QString("HEAD/notes.txt"));
        QCOMPARE(backend.rightPath(), dir.filePath("notes.txt"));
        QCOMPARE(backend.added(), 1);
        QCOMPARE(backend.removed(), 0);

        // A file git has no copy of just opens as the first file.
        Backend other;
        other.openAgainstHead(dir.filePath("loose.txt"));
        QTRY_COMPARE(other.leftPath(), dir.filePath("loose.txt"));
        QVERIFY(other.rightPath().isEmpty());
    }

    void checkComparesWithoutAWindow() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a.txt"), "one\ntwo\n"));
        QVERIFY(write(dir.filePath("b.txt"), "one\nTWO\nthree\n"));
        auto run = [](const QStringList &arguments, QString *printed, QString *complained = nullptr) {
            QString outText, errText;
            QTextStream out(&outText), err(&errText);
            const int code = runCheck(arguments, out, err);
            *printed = outText;
            if (complained)
                *complained = errText;
            return code;
        };
        QString printed, complained;
        QCOMPARE(run({dir.filePath("a.txt"), dir.filePath("a.txt")}, &printed), 0);
        QCOMPARE(printed, QString("No differences\n"));
        QCOMPARE(run({dir.filePath("a.txt"), dir.filePath("b.txt")}, &printed), 1);
        QCOMPARE(printed, QString("2 added, 1 removed\n"));
        QCOMPARE(run({"--json", dir.filePath("a.txt"), dir.filePath("b.txt")}, &printed), 1);
        QJsonObject json = QJsonDocument::fromJson(printed.toUtf8()).object();
        QCOMPARE(json.value("kind").toString(), QString("text"));
        QCOMPARE(json.value("same").toBool(), false);
        QCOMPARE(json.value("added").toInt(), 2);
        QCOMPARE(run({dir.filePath("a.txt"), dir.filePath("gone.txt")}, &printed, &complained), 2);
        QVERIFY(complained.contains("no such file"));
        QCOMPARE(run({dir.filePath("a.txt")}, &printed, &complained), 2);

        QImage left(3200, 2400, QImage::Format_RGB32);
        left.fill(Qt::black);
        QImage right = left;
        for (int y = 2000; y < 2040; ++y)
            for (int x = 3000; x < 3040; ++x)
                right.setPixel(x, y, qRgb(255, 255, 255));
        QVERIFY(left.save(dir.filePath("a.png")));
        QVERIFY(right.save(dir.filePath("b.png")));
        QCOMPARE(run({"--json", "--save", dir.filePath("marked.png"), dir.filePath("a.png"), dir.filePath("b.png")},
                     &printed), 1);
        json = QJsonDocument::fromJson(printed.toUtf8()).object();
        QCOMPARE(json.value("kind").toString(), QString("image"));
        QCOMPARE(json.value("pixelsDiffer").toInt(), 1600);
        // In the picture's own pixels, though it was scaled down to compare.
        const QJsonObject box = json.value("differences").toArray().at(0).toObject();
        QCOMPARE(json.value("differences").toArray().size(), 1);
        QCOMPARE(box.value("x").toInt(), 3000);
        QCOMPARE(box.value("y").toInt(), 2000);
        QCOMPARE(box.value("width").toInt(), 40);
        QVERIFY(QFileInfo::exists(dir.filePath("marked.png")));
        QCOMPARE(run({dir.filePath("a.png"), dir.filePath("a.png")}, &printed), 0);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
        QCOMPARE(theme.textSize(), 12);
    }

    void themeReadsTheTextSize() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/shell.toml", "[font]\nbase-size = 18\n"));
        Theme theme(dir.path());
        QCOMPARE(theme.textSize(), 18);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowShowsTheDiffAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("morning.txt"), "alpha\nbeta\ngamma\n"));
        QVERIFY(write(dir.filePath("evening.txt"), "alpha\nbeta!\ngamma\ndelta\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend;
        backend.openPath(0, dir.filePath("morning.txt"));
        backend.openPath(1, dir.filePath("evening.txt"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *status = item(window->contentItem(), "status");
        QVERIFY(status);
        QTRY_COMPARE(status->property("text").toString(), QString("2 added, 1 removed"));
        QCOMPARE(item(window->contentItem(), "leftName")->property("text").toString(), QString("morning.txt"));
        QCOMPARE(item(window->contentItem(), "rightName")->property("text").toString(), QString("evening.txt"));

        auto *lines = item(window->contentItem(), "lines");
        QVERIFY(lines);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 1);
        QTest::keyClick(window, Qt::Key_N);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 3);
        QTest::keyClick(window, Qt::Key_P);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 2);

        // B hides the lines that match, and the cursor stays on its line.
        QTest::keyClick(window, Qt::Key_P);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 1);
        QTest::keyClick(window, Qt::Key_B);
        QTRY_COMPARE(lines->property("count").toInt(), 2);
        QCOMPARE(window->property("textView").toString(), QString("changes"));
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 1);
        QTest::keyClick(window, Qt::Key_B);
        QTRY_COMPARE(lines->property("count").toInt(), 4);
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 3);

        // Ctrl+C copies the change under the cursor, a click moves the
        // cursor, and W stops counting changes in spacing.
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("+delta"));
        QTRY_COMPARE(item(window->contentItem(), "notice")->property("text").toString(), QString("Copied"));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          lines->mapToScene(QPointF(60, 5)).toPoint());
        QTRY_COMPARE(lines->property("currentIndex").toInt(), 0);
        QTest::keyClick(window, Qt::Key_W);
        QVERIFY(backend.ignoreWhitespace());
        QTRY_VERIFY(item(window->contentItem(), "notice")->property("text").toString().contains("spacing"));
        QTest::keyClick(window, Qt::Key_W);
        QTRY_COMPARE(status->property("text").toString(), QString("2 added, 1 removed"));

        // A file dropped on the second half replaces the second file, and two
        // dropped together take both sides.
        QVERIFY(write(dir.filePath("night.txt"), "alpha\n"));
        auto drop = [&](const QList<QUrl> &urls, const QPointF &at) {
            QMimeData data;
            data.setUrls(urls);
            QDragEnterEvent enter(at, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &enter);
            QDropEvent event(at, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &event);
        };
        drop({QUrl::fromLocalFile(dir.filePath("night.txt"))}, QPointF(window->width() - 40, window->height() / 2));
        QTRY_COMPARE(item(window->contentItem(), "rightName")->property("text").toString(), QString("night.txt"));
        QCOMPARE(item(window->contentItem(), "leftName")->property("text").toString(), QString("morning.txt"));
        QTRY_COMPARE(status->property("text").toString(), QString("0 added, 2 removed"));
        drop({QUrl::fromLocalFile(dir.filePath("evening.txt")), QUrl::fromLocalFile(dir.filePath("morning.txt"))},
             QPointF(40, window->height() / 2));
        QTRY_COMPARE(item(window->contentItem(), "leftName")->property("text").toString(), QString("evening.txt"));
        QTRY_COMPARE(item(window->contentItem(), "rightName")->property("text").toString(), QString("morning.txt"));
        QTRY_COMPARE(status->property("text").toString(), QString("1 added, 2 removed"));

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowShowsAnImageDifference() {
        QTemporaryDir dir;
        QImage left(640, 480, QImage::Format_ARGB32);
        left.fill(QColor("#1a1b26"));
        left.fill(QColor("#FFD60A"));
        QImage right = left;
        for (int y = 200; y < 212; ++y)
            for (int x = 300; x < 312; ++x)
                right.setPixel(x, y, qRgb(26, 27, 38));
        QVERIFY(left.save(dir.filePath("left.png")));
        QVERIFY(right.save(dir.filePath("right.png")));

        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend;
        backend.openPath(0, dir.filePath("left.png"));
        backend.openPath(1, dir.filePath("right.png"));

        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("omadiff"), backend.takeImageProvider());
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *status = item(window->contentItem(), "status");
        QVERIFY(status);
        QTRY_VERIFY(status->property("text").toString().contains(QString("pixel")));
        QCOMPARE(window->property("imageView").toString(), QString("highlight"));
        auto *picture = item(window->contentItem(), "leftImage");
        QVERIFY(picture);
        QTRY_COMPARE(picture->property("status").toInt(), 1);

        // The header names the view, and B moves to the next one.
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *viewName = item(window->contentItem(), "viewName");
        QVERIFY(viewName);
        QCOMPARE(viewName->property("text").toString(), QString("Highlight"));

        // N zooms in on the one difference, and Escape shows it all again.
        QCOMPARE(backend.imageBoxes().size(), 1);
        QCOMPARE(window->property("zoomBox").toInt(), -1);
        const qreal fitted = picture->width();
        QTest::keyClick(window, Qt::Key_N);
        QCOMPARE(window->property("zoomBox").toInt(), 0);
        QCOMPARE(status->property("text").toString(), QString("Difference 1 of 1"));
        QTRY_VERIFY(picture->width() > fitted * 1.5);
        QTest::keyClick(window, Qt::Key_B);
        QCOMPARE(window->property("imageView").toString(), QString("beside"));
        QCOMPARE(viewName->property("text").toString(), QString("Side by side"));
        QCOMPARE(window->property("zoomBox").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(window->property("zoomBox").toInt(), -1);
        QTRY_COMPARE(picture->width(), fitted);
        QVERIFY(status->property("text").toString().contains(QString("pixel")));

        // A click on the difference goes to it, the wheel zooms about the
        // pointer, a drag moves the picture, and Escape undoes all of it.
        const QPointF onBox = picture->mapToScene(QPointF(picture->width() * 306 / 640, picture->height() * 206 / 480));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, onBox.toPoint());
        QCOMPARE(window->property("zoomBox").toInt(), 0);
        QTRY_VERIFY(picture->width() > fitted * 1.5);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(picture->width(), fitted);

        const QPointF middle = picture->mapToScene(QPointF(picture->width() / 2, picture->height() / 2));
        QWheelEvent wheel(middle, window->mapToGlobal(middle), QPoint(), QPoint(0, 240), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &wheel);
        QTRY_COMPARE(picture->width(), fitted * 1.44);
        const qreal before = picture->x();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, middle.toPoint());
        QTest::mouseMove(window, middle.toPoint() + QPoint(-20, 0));
        QTest::mouseMove(window, middle.toPoint() + QPoint(-40, 0));
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, middle.toPoint() + QPoint(-40, 0));
        QTRY_COMPARE(picture->x(), before - 40);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(picture->width(), fitted);

        // T asks for a bigger change before a pixel counts.
        QTest::keyClick(window, Qt::Key_T);
        QTRY_COMPARE(backend.tolerance(), 64);
        QTRY_VERIFY(item(window->contentItem(), "notice")->property("text").toString().startsWith("Loose"));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowChoosesAFileFromTheKeyboard() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        FakePicker picker;
        Backend backend(&picker);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *empty = item(window->contentItem(), "empty");
        QVERIFY(empty);
        QVERIFY(empty->isVisible());
        // The caption reads on the accent: black on the fallback yellow.
        auto *choose = item(window->contentItem(), "choose");
        QVERIFY(choose);
        QCOMPARE(choose->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        QTest::keyClick(window, Qt::Key_1);
        QCOMPARE(picker.picked, 0);
        QTest::keyClick(window, Qt::Key_2);
        QCOMPARE(picker.picked, 1);
        const QPoint pos = choose->mapToScene(QPointF(choose->width() / 2, choose->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pos);
        QCOMPARE(picker.picked, 0);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(OmadiffTests)
#include "omadiff_tests.moc"
