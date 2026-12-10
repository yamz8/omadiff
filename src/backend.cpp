#include "backend.h"

#include "diff.h"
#include "compare.h"
#include "imagediff.h"
#include "portalfilepicker.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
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

QString localPath(const QString &path) {
    if (path.startsWith(QLatin1String("file:")))
        return QUrl(path).toLocalFile();
    return path;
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
    m_flashTimer.setSingleShot(true);
    m_flashTimer.setInterval(3000);
    connect(&m_flashTimer, &QTimer::timeout, this, [this] { showFlash({}); });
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
           + tr("Usage: %1").arg(QStringLiteral("omadiff [file] [file]")) + QLatin1Char('\n')
           + tr("Usage: %1").arg(QStringLiteral("omadiff check [--json] [--tolerance 0-255] [--ignore-whitespace] "
                                                "[--save marked.png] file file"));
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

void Backend::showFlash(const QString &code, const QString &detail) {
    if (m_flash == code && m_flashDetail == detail)
        return;
    m_flash = code;
    m_flashDetail = detail;
    if (code.isEmpty())
        m_flashTimer.stop();
    else
        m_flashTimer.start();
    emit flashChanged();
}

QString Backend::scratchFile(const QString &name) {
    // A folder each, so two pasted pictures can both be called clipboard.png
    // and still be told apart by the header.
    const QString folder = m_scratch.filePath(QString::number(++m_scratchCount));
    QDir().mkpath(folder);
    return folder + QLatin1Char('/') + name;
}

void Backend::toggleIgnoreWhitespace() {
    m_ignoreWhitespace = !m_ignoreWhitespace;
    emit optionsChanged();
    startCompare();
}

void Backend::cycleTolerance() {
    m_tolerance = m_tolerance == kDefaultTolerance ? 64 : (m_tolerance == 0 ? kDefaultTolerance : 0);
    emit optionsChanged();
    startCompare();
}

void Backend::openAgainstHead(const QString &path) {
    const QFileInfo info(QFileInfo(localPath(path)).absoluteFilePath());
    auto *git = new QProcess(this);
    git->setWorkingDirectory(info.absolutePath());
    const QString file = info.absoluteFilePath();
    // Either the committed copy arrives and the file is compared with it, or
    // it doesn't (no git, no repository, never committed) and the file simply
    // opens as the first one.
    auto settle = [this, git, file, name = info.fileName()](bool committed) {
        if (git->property("settled").toBool())
            return;
        git->setProperty("settled", true);
        QString head;
        if (committed) {
            const QString folder = m_scratch.filePath(QStringLiteral("HEAD"));
            QDir().mkpath(folder);
            QFile copy(folder + QLatin1Char('/') + name);
            const QByteArray bytes = git->readAllStandardOutput();
            if (copy.open(QIODevice::WriteOnly) && copy.write(bytes) == bytes.size())
                head = copy.fileName();
        }
        if (head.isEmpty()) {
            openPath(0, file);
        } else {
            openPath(0, head);
            openPath(1, file);
        }
        git->deleteLater();
    };
    connect(git, &QProcess::finished, this, [settle](int code, QProcess::ExitStatus status) {
        settle(status == QProcess::NormalExit && code == 0);
    });
    connect(git, &QProcess::errorOccurred, this, [settle](QProcess::ProcessError) { settle(false); });
    git->start(QStringLiteral("git"), {QStringLiteral("show"), QStringLiteral("HEAD:./") + info.fileName()});
}

void Backend::paste(int side) {
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    QStringList files;
    if (data && data->hasUrls())
        for (const QUrl &url : data->urls())
            if (url.isLocalFile())
                files << url.toLocalFile();
    if (files.size() == 1) {
        openPath(side, files.first());
    } else if (files.size() > 1) {
        setIgnoredExtra(files.size() > 2);
        openPath(0, files.at(0));
        openPath(1, files.at(1));
    } else if (data && data->hasImage()) {
        const QImage image = qvariant_cast<QImage>(data->imageData());
        const QString path = scratchFile(QStringLiteral("clipboard.png"));
        if (image.isNull() || !image.save(path))
            showFlash(QStringLiteral("clipboardEmpty"));
        else
            openPath(side, path);
    } else if (data && data->hasText() && !data->text().isEmpty()) {
        const QString path = scratchFile(QStringLiteral("clipboard.txt"));
        QFile file(path);
        const QByteArray bytes = data->text().toUtf8();
        if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()) {
            file.close();
            openPath(side, path);
        }
    } else {
        showFlash(QStringLiteral("clipboardEmpty"));
    }
}

void Backend::copyRow(int listRow) {
    const int at = m_rows.documentRow(listRow);
    if (at < 0)
        return;
    QStringList lines;
    if (m_rows.rowAt(at).kind == DiffKind::Equal) {
        lines << m_rows.rowAt(at).leftText;
    } else {
        int first = at, last = at;
        while (first > 0 && m_rows.rowAt(first - 1).kind != DiffKind::Equal)
            --first;
        while (last + 1 < m_rows.count() && m_rows.rowAt(last + 1).kind != DiffKind::Equal)
            ++last;
        for (int i = first; i <= last; ++i)
            if (m_rows.rowAt(i).leftLine > 0)
                lines << QLatin1Char('-') + m_rows.rowAt(i).leftText;
        for (int i = first; i <= last; ++i)
            if (m_rows.rowAt(i).rightLine > 0)
                lines << QLatin1Char('+') + m_rows.rowAt(i).rightText;
    }
    QGuiApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
    showFlash(QStringLiteral("copied"));
}

void Backend::saveMarked() {
    if (!m_imageMode || !m_images)
        return;
    const QImage both = m_images->sideBySide();
    if (both.isNull())
        return;
    QString folder = m_saveFolder;
    if (folder.isEmpty())
        folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (folder.isEmpty())
        folder = QDir::homePath();
    const QString base = QFileInfo(m_leftPath).completeBaseName() + QStringLiteral(" vs ")
                         + QFileInfo(m_rightPath).completeBaseName();
    // Encoding a large PNG takes a moment, so it happens off the GUI thread,
    // and the app stays up until the file is whole even if the window closes.
    auto locker = QSharedPointer<QEventLoopLocker>::create();
    auto *watcher = new QFutureWatcher<QString>();
    QPointer<Backend> self(this);
    connect(watcher, &QFutureWatcher<QString>::finished, watcher, [self, watcher, locker, folder, base] {
        const QString saved = watcher->result();
        if (self)
            self->showFlash(saved.isEmpty() ? QStringLiteral("saveFailed") : QStringLiteral("saved"),
                            saved.isEmpty() ? folder + QLatin1Char('/') + base + QStringLiteral(".png") : saved);
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([both, folder, base]() -> QString {
        QDir().mkpath(folder);
        // Never over a picture that is already there.
        QString path = folder + QLatin1Char('/') + base + QStringLiteral(".png");
        for (int n = 2; QFileInfo::exists(path); ++n)
            path = folder + QLatin1Char('/') + base + QLatin1Char(' ') + QString::number(n) + QStringLiteral(".png");
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly) || !both.save(&file, "PNG") || !file.commit())
            return {};
        return path;
    }));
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
    const CompareOptions options{m_ignoreWhitespace, m_tolerance};
    watcher->setFuture(QtConcurrent::run(compareFiles, generation, left, right, options));
}
