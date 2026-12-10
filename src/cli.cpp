#include "cli.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include "compare.h"
#include "imageprovider.h"

namespace {

// The window translates these codes. A command's output is read by scripts as
// often as by people, so here they stay in English.
QString problemText(const QString &code) {
    if (code == QLatin1String("missing"))
        return QStringLiteral("no such file");
    if (code == QLatin1String("directory"))
        return QStringLiteral("is a directory");
    if (code == QLatin1String("unreadable"))
        return QStringLiteral("can't be read");
    if (code == QLatin1String("tooLarge"))
        return QStringLiteral("is larger than 8 MB");
    if (code == QLatin1String("binary"))
        return QStringLiteral("isn't text or a picture");
    if (code == QLatin1String("notUtf8"))
        return QStringLiteral("isn't UTF-8 text");
    if (code == QLatin1String("imageTooLarge"))
        return QStringLiteral("is too large a picture to compare");
    return code;
}

void print(QTextStream &out, const QJsonObject &object) {
    out << QJsonDocument(object).toJson(QJsonDocument::Indented);
}

int fail(bool json, QTextStream &out, QTextStream &err, const QString &message) {
    err << "omadiff: " << message << "\n";
    if (json)
        print(out, {{QStringLiteral("error"), message}});
    return 2;
}

} // namespace

int runCheck(const QStringList &arguments, QTextStream &out, QTextStream &err) {
    bool json = false;
    bool options = true;
    CompareOptions compare;
    QString save;
    QStringList files;
    for (int i = 0; i < arguments.size(); ++i) {
        const QString &arg = arguments.at(i);
        if (options && arg == QLatin1String("--")) {
            options = false;
        } else if (options && arg == QLatin1String("--json")) {
            json = true;
        } else if (options && arg == QLatin1String("--ignore-whitespace")) {
            compare.ignoreWhitespace = true;
        } else if (options && arg == QLatin1String("--tolerance") && i + 1 < arguments.size()) {
            bool number = false;
            compare.tolerance = arguments.at(++i).toInt(&number);
            if (!number || compare.tolerance < 0 || compare.tolerance > 255)
                return fail(json, out, err, QStringLiteral("--tolerance takes a number from 0 to 255"));
        } else if (options && arg == QLatin1String("--save") && i + 1 < arguments.size()) {
            save = arguments.at(++i);
        } else if (options && arg.startsWith(QLatin1Char('-')) && arg.size() > 1) {
            return fail(json, out, err, QStringLiteral("unknown option %1").arg(arg));
        } else {
            files << arg;
        }
    }
    if (files.size() != 2)
        return fail(json, out, err,
                    QStringLiteral("check takes two files: omadiff check [--json] [--tolerance 0-255] "
                                   "[--ignore-whitespace] [--save marked.png] file file"));

    const CompareOutcome outcome = compareFiles(0, files.at(0), files.at(1), compare);
    if (!outcome.left.problem.isEmpty())
        return fail(json, out, err, QStringLiteral("%1 %2").arg(files.at(0), problemText(outcome.left.problem)));
    if (!outcome.right.problem.isEmpty())
        return fail(json, out, err, QStringLiteral("%1 %2").arg(files.at(1), problemText(outcome.right.problem)));
    if (!outcome.compareProblem.isEmpty())
        return fail(json, out, err, QStringLiteral("can't compare a picture with a text file"));

    if (!outcome.images) {
        const bool same = outcome.document.added == 0 && outcome.document.removed == 0;
        if (json)
            print(out, {{QStringLiteral("kind"), QStringLiteral("text")},
                        {QStringLiteral("same"), same},
                        {QStringLiteral("added"), outcome.document.added},
                        {QStringLiteral("removed"), outcome.document.removed}});
        else if (same)
            out << "No differences\n";
        else
            out << outcome.document.added << " added, " << outcome.document.removed << " removed\n";
        return same ? 0 : 1;
    }

    const bool same = outcome.sameSize && outcome.pixelsDiffer == 0;
    if (!save.isEmpty()) {
        const QImage both = DiffImageProvider::joined(outcome.leftDisplay, outcome.rightDisplay, outcome.mask,
                                                      outcome.boxes, QColor("#0e0e10"), QStringLiteral("mark"));
        QSaveFile file(save);
        file.setDirectWriteFallback(false);
        if (both.isNull() || !file.open(QIODevice::WriteOnly) || !both.save(&file, "PNG") || !file.commit())
            return fail(json, out, err, QStringLiteral("could not save %1").arg(save));
    }
    // The boxes were found on the copy sized for a window. Report them in the
    // picture's own pixels.
    const qreal scaleX = outcome.mask.width() > 0 ? qreal(outcome.leftWidth) / outcome.mask.width() : 1;
    const qreal scaleY = outcome.mask.height() > 0 ? qreal(outcome.leftHeight) / outcome.mask.height() : 1;
    if (json) {
        QJsonArray boxes;
        for (const QRect &box : outcome.boxes)
            boxes.append(QJsonObject{{QStringLiteral("x"), qRound(box.x() * scaleX)},
                                     {QStringLiteral("y"), qRound(box.y() * scaleY)},
                                     {QStringLiteral("width"), qRound(box.width() * scaleX)},
                                     {QStringLiteral("height"), qRound(box.height() * scaleY)}});
        print(out, {{QStringLiteral("kind"), QStringLiteral("image")},
                    {QStringLiteral("same"), same},
                    {QStringLiteral("sameSize"), outcome.sameSize},
                    {QStringLiteral("leftSize"), QJsonArray{outcome.leftWidth, outcome.leftHeight}},
                    {QStringLiteral("rightSize"), QJsonArray{outcome.rightWidth, outcome.rightHeight}},
                    {QStringLiteral("pixelsDiffer"), outcome.sameSize ? QJsonValue(outcome.pixelsDiffer) : QJsonValue()},
                    {QStringLiteral("differences"), boxes}});
    } else if (!outcome.sameSize) {
        out << "Different sizes: " << outcome.leftWidth << "x" << outcome.leftHeight << " and " << outcome.rightWidth
            << "x" << outcome.rightHeight << "\n";
    } else if (same) {
        out << "No differences\n";
    } else {
        out << outcome.pixelsDiffer << (outcome.pixelsDiffer == 1 ? " pixel differs in " : " pixels differ in ")
            << outcome.boxes.size() << (outcome.boxes.size() == 1 ? " place\n" : " places\n");
    }
    return same ? 0 : 1;
}
