#include "backend.h"

#include "diff.h"
#include "imagediff.h"
#include "portalfilepicker.h"

#include <QCoreApplication>
#include <QEventLoopLocker>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPointer>
#include <QSharedPointer>
#include <QUrl>
#include <QtConcurrent>

#include <algorithm>
#include <utility>

namespace {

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
    QList<QRect> boxes;
};

// A picture is not UTF-8 text, so the text reader refuses it. Try it as a
// picture then, and keep the text error when it is not one of those either.
void considerImage(const QString &path, TextFile *file, ImageLoad *image) {
    if (file->problem != QLatin1String(FileProblem::Binary) && file->problem != QLatin1String(FileProblem::NotUtf8))
        return;
    *image = loadImageFile(path);
    if (image->tooLarge) {
        file->problem = QStringLiteral("imageTooLarge");
        return;
    }
    if (!image->image.isNull())
        file->problem.clear();
}

QString localPath(const QString &path) {
    if (path.startsWith(QLatin1String("file:")))
        return QUrl(path).toLocalFile();
    return path;
}

CompareOutcome compareFiles(int generation, const QString &leftPath, const QString &rightPath) {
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
        const ImagePair pair = compareImages(leftImage.image, rightImage.image);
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

    outcome.document = diffText(outcome.left.text, outcome.right.text);
    outcome.compared = true;
    return outcome;
}

} // namespace

Backend::Backend(FilePicker *picker, QObject *parent)
    : QObject(parent), m_picker(picker), m_images(new DiffImageProvider), m_rows(this) {
    if (!m_picker)
        m_picker = new PortalFilePicker(this);
    connect(m_picker, &FilePicker::fileSelected, this, [this](int side, const QUrl &url) {
        const QString path = url.toLocalFile();
        if (path.isEmpty()) {
            m_pickerProblem = QStringLiteral("notLocal");
            m_pickerDetail.clear();
            emit messagesChanged();
            return;
        }
        openPath(side, path);
    });
    connect(m_picker, &FilePicker::failed, this, [this](const QString &code, const QString &detail) {
        m_pickerProblem = code;
        m_pickerDetail = detail;
        emit messagesChanged();
    });

    m_reload.setSingleShot(true);
    m_reload.setInterval(120);
    connect(&m_reload, &QTimer::timeout, this, [this] {
        if (diskChanged(m_leftPath) || diskChanged(m_rightPath))
            startCompare();
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &Backend::noteDiskChange);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &Backend::noteDiskChange);
}

Backend::~Backend() {
    if (m_imagesOwned)
        delete m_images;
}

QQuickImageProvider *Backend::takeImageProvider() {
    m_imagesOwned = false;
    return m_images;
}

void Backend::setImageStyle(const QString &style) {
    if (!m_images || !m_images->setStyle(style))
        return;
    ++m_imageRevision;
    emit diffChanged();
}

void Backend::setDiffColors(const QColor &left, const QColor &right, const QColor &background) {
    if (!m_images || !m_images->setTints(left, right, background) || !m_imageMode)
        return;
    ++m_imageRevision;
    emit diffChanged();
}

void Backend::clearImages() {
    m_imageMode = false;
    m_sameImageSize = false;
    m_firstFrame = false;
    m_pixelsDiffer = -1;
    m_leftImageWidth = 0;
    m_leftImageHeight = 0;
    m_rightImageWidth = 0;
    m_rightImageHeight = 0;
    m_imageBoxes.clear();
    if (m_images)
        m_images->clear();
}

QString Backend::usageText() {
    return tr("Show the difference between two files.") + QLatin1Char('\n')
           + tr("Usage: %1").arg(QStringLiteral("omadiff [file] [file]"));
}

QString Backend::unknownOption(const QString &option) {
    return tr("Unknown option: %1").arg(option);
}

QString Backend::sideName(const QString &path, const QString &other) const {
    if (path.isEmpty())
        return {};
    const QFileInfo info(path);
    const QString file = info.fileName();
    if (other.isEmpty() || QFileInfo(other).fileName() != file)
        return file;

    // One parent is not always enough: both of these are docs/screenshot.png.
    // Keep walking up until the two labels are not the same string.
    QDir leftDir = info.absoluteDir();
    QDir rightDir = QFileInfo(other).absoluteDir();
    QString left = file;
    QString right = file;
    for (int i = 0; i < 8 && left == right; ++i) {
        const QString leftPart = leftDir.dirName();
        const QString rightPart = rightDir.dirName();
        if (leftPart.isEmpty() && rightPart.isEmpty())
            break;
        left = leftPart + QLatin1Char('/') + left;
        right = rightPart + QLatin1Char('/') + right;
        if (!leftDir.cdUp() || !rightDir.cdUp())
            break;
    }
    return left;
}

void Backend::openPath(int side, const QString &path) {
    const QString absolute = QFileInfo(localPath(path)).absoluteFilePath();
    if (side == 0)
        m_leftPath = absolute;
    else
        m_rightPath = absolute;
    if (!m_pickerProblem.isEmpty()) {
        m_pickerProblem.clear();
        m_pickerDetail.clear();
        emit messagesChanged();
    }
    emit filesChanged();
    startCompare();
}

void Backend::pick(int side) {
    const QString current = side == 0 ? m_leftPath : m_rightPath;
    const QString other = side == 0 ? m_rightPath : m_leftPath;
    const QString hint = !current.isEmpty() ? current : other;
    m_picker->pickFile(side, hint.isEmpty() ? QString() : QFileInfo(hint).absolutePath());
}

void Backend::primaryAction() {
    if (m_leftPath.isEmpty())
        pick(0);
    else if (m_rightPath.isEmpty())
        pick(1);
}

void Backend::swapSides() {
    if (m_leftPath.isEmpty() && m_rightPath.isEmpty())
        return;
    std::swap(m_leftPath, m_rightPath);
    emit filesChanged();
    startCompare();
}

void Backend::reload() {
    startCompare();
}

void Backend::setIgnoredExtra(bool ignored) {
    if (m_ignoredExtra == ignored)
        return;
    m_ignoredExtra = ignored;
    emit messagesChanged();
}

void Backend::setChangesOnly(bool changesOnly, int fromRow) {
    if (m_rows.changesOnly() == changesOnly)
        return;
    // Stay on the line the cursor was on, or the nearest one still shown.
    const int row = m_rows.documentRow(fromRow);
    m_rows.setChangesOnly(changesOnly);
    if (m_rows.rowCount() > 0)
        jump(m_rows.listRow(std::max(0, row)));
}

// Rows are the list's, which holds only the changed ones with changes only,
// while m_changes are rows of the whole document.
int Backend::nextChange(int fromRow) {
    const int from = m_rows.documentRow(fromRow);
    for (int row : m_changes) {
        if (row > from) {
            const int target = m_rows.listRow(row);
            jump(target);
            return target;
        }
    }
    return -1;
}

int Backend::previousChange(int fromRow) {
    const int from = m_rows.documentRow(fromRow);
    for (int i = m_changes.size() - 1; i >= 0; --i) {
        if (m_changes[i] < from) {
            const int target = m_rows.listRow(m_changes[i]);
            jump(target);
            return target;
        }
    }
    return -1;
}

void Backend::jump(int row) {
    if (m_cursorRow != row) {
        m_cursorRow = row;
        emit cursorRowChanged();
    }
    emit jumped(row);
}

void Backend::setBusy(bool busy) {
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void Backend::noteDiskChange() {
    m_reload.start();
}

bool Backend::diskChanged(const QString &path) const {
    // No stamp yet means this path has not been read, so a watch event from
    // adding the path must not start another compare.
    if (path.isEmpty() || !m_stamps.contains(path))
        return false;
    const QFileInfo info(path);
    const Stamp now{info.exists() ? info.size() : -1, info.exists() ? info.lastModified().toMSecsSinceEpoch() : -1};
    return m_stamps.value(path) != now;
}

void Backend::rewatch() {
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);
    QStringList paths;
    for (const QString &path : {m_leftPath, m_rightPath}) {
        if (path.isEmpty())
            continue;
        if (QFileInfo::exists(path))
            paths << path;
        const QString directory = QFileInfo(path).absolutePath();
        if (QFileInfo::exists(directory))
            paths << directory;
    }
    paths.removeDuplicates();
    if (!paths.isEmpty())
        m_watcher.addPaths(paths);
}

void Backend::startCompare() {
    const int generation = ++m_generation;
    const bool keep = m_shownLeft == m_leftPath && m_shownRight == m_rightPath
                      && (m_rows.count() > 0 || m_imageMode || !m_leftProblem.isEmpty() || !m_rightProblem.isEmpty()
                          || !m_compareProblem.isEmpty());
    m_shownLeft = m_leftPath;
    m_shownRight = m_rightPath;
    if (!keep) {
        m_rows.setRows({});
        m_changes.clear();
        m_added = 0;
        m_removed = 0;
        m_leftColumns = 0;
        m_rightColumns = 0;
        m_leftProblem.clear();
        m_rightProblem.clear();
        m_leftMissingNewline = false;
        m_rightMissingNewline = false;
        m_cutOff = false;
        m_ready = false;
        m_compareProblem.clear();
        clearImages();
        if (m_cursorRow != -1) {
            m_cursorRow = -1;
            emit cursorRowChanged();
        }
        emit diffChanged();
    }

    if (m_leftPath.isEmpty() || m_rightPath.isEmpty()) {
        setBusy(false);
        rewatch();
        return;
    }

    setBusy(true);
    const QString left = m_leftPath;
    const QString right = m_rightPath;
    // Held until the finished slot runs, so closing the window does not kill
    // a compare that is still reading.
    auto locker = QSharedPointer<QEventLoopLocker>::create();
    auto *watcher = new QFutureWatcher<CompareOutcome>();
    QPointer<Backend> self(this);
    connect(watcher, &QFutureWatcher<CompareOutcome>::finished, watcher, [self, watcher, locker] {
        const CompareOutcome outcome = watcher->result();
        if (self && outcome.generation == self->m_generation) {
            self->m_leftProblem = outcome.left.problem;
            self->m_rightProblem = outcome.right.problem;
            self->m_compareProblem = outcome.compareProblem;
            self->m_leftMissingNewline = outcome.left.missingNewline;
            self->m_rightMissingNewline = outcome.right.missingNewline;
            self->m_stamps.insert(self->m_leftPath, {outcome.left.stampSize, outcome.left.stampMtime});
            self->m_stamps.insert(self->m_rightPath, {outcome.right.stampSize, outcome.right.stampMtime});
            if (outcome.images) {
                self->m_rows.setRows({});
                self->m_changes.clear();
                self->m_added = 0;
                self->m_removed = 0;
                self->m_cutOff = false;
                self->m_images->setImages(outcome.leftDisplay, outcome.rightDisplay, outcome.mask, outcome.boxes);
                // As fractions of the picture, so the window can place them
                // whatever size it draws the picture at.
                self->m_imageBoxes.clear();
                for (const QRect &box : outcome.boxes)
                    self->m_imageBoxes.append(QRectF(qreal(box.x()) / outcome.mask.width(),
                                                     qreal(box.y()) / outcome.mask.height(),
                                                     qreal(box.width()) / outcome.mask.width(),
                                                     qreal(box.height()) / outcome.mask.height()));
                self->m_imageMode = true;
                self->m_sameImageSize = outcome.sameSize;
                self->m_pixelsDiffer = outcome.pixelsDiffer;
                self->m_firstFrame = outcome.firstFrame;
                self->m_leftImageWidth = outcome.leftWidth;
                self->m_leftImageHeight = outcome.leftHeight;
                self->m_rightImageWidth = outcome.rightWidth;
                self->m_rightImageHeight = outcome.rightHeight;
                ++self->m_imageRevision;
                self->m_ready = true;
            } else if (outcome.compared) {
                self->clearImages();
                self->m_rows.setRows(outcome.document.rows);
                self->m_added = outcome.document.added;
                self->m_removed = outcome.document.removed;
                self->m_leftColumns = std::min(outcome.document.leftColumns, kMaxColumns);
                self->m_rightColumns = std::min(outcome.document.rightColumns, kMaxColumns);
                self->m_leftDigits = outcome.document.leftDigits;
                self->m_rightDigits = outcome.document.rightDigits;
                self->m_cutOff = outcome.document.cutOff;
                self->m_changes.clear();
                // One stop per run of changed lines, at its first line, so a
                // block of forty added lines is one press and not forty.
                for (int i = 0; i < outcome.document.rows.size(); ++i)
                    if (outcome.document.rows[i].kind != DiffKind::Equal
                        && (i == 0 || outcome.document.rows[i - 1].kind == DiffKind::Equal))
                        self->m_changes.append(i);
                self->m_ready = true;
            } else {
                self->m_rows.setRows({});
                self->m_changes.clear();
                self->m_added = 0;
                self->m_removed = 0;
                self->m_ready = false;
                self->m_cutOff = false;
                self->clearImages();
            }
            emit self->diffChanged();
            self->setBusy(false);
            self->rewatch();
            if (outcome.compared && !outcome.images && self->m_rows.rowCount() > 0)
                self->jump(self->m_rows.listRow(self->m_changes.isEmpty() ? 0 : self->m_changes.first()));
            // A save that landed while the read was in flight still needs a pass.
            if (self->diskChanged(self->m_leftPath) || self->diskChanged(self->m_rightPath))
                self->m_reload.start();
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run(compareFiles, generation, left, right));
}
