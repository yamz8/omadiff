#include "backend.h"

#include "diff.h"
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
};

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
    if (outcome.left.problem.isEmpty() && outcome.right.problem.isEmpty()) {
        outcome.document = diffText(outcome.left.text, outcome.right.text);
        outcome.compared = true;
    }
    return outcome;
}

} // namespace

Backend::Backend(FilePicker *picker, QObject *parent) : QObject(parent), m_picker(picker), m_rows(this) {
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
    if (!other.isEmpty() && info.fileName() == QFileInfo(other).fileName()) {
        const QString parent = info.dir().dirName();
        if (!parent.isEmpty())
            return parent + QLatin1Char('/') + info.fileName();
    }
    return info.fileName();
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

int Backend::nextChange(int fromRow) {
    for (int row : m_changes) {
        if (row > fromRow) {
            jump(row);
            return row;
        }
    }
    return -1;
}

int Backend::previousChange(int fromRow) {
    for (int i = m_changes.size() - 1; i >= 0; --i) {
        if (m_changes[i] < fromRow) {
            jump(m_changes[i]);
            return m_changes[i];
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
                      && (m_rows.count() > 0 || !m_leftProblem.isEmpty() || !m_rightProblem.isEmpty());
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
            self->m_leftMissingNewline = outcome.left.missingNewline;
            self->m_rightMissingNewline = outcome.right.missingNewline;
            self->m_stamps.insert(self->m_leftPath, {outcome.left.stampSize, outcome.left.stampMtime});
            self->m_stamps.insert(self->m_rightPath, {outcome.right.stampSize, outcome.right.stampMtime});
            if (outcome.compared) {
                self->m_rows.setRows(outcome.document.rows);
                self->m_added = outcome.document.added;
                self->m_removed = outcome.document.removed;
                self->m_leftColumns = std::min(outcome.document.leftColumns, kMaxColumns);
                self->m_rightColumns = std::min(outcome.document.rightColumns, kMaxColumns);
                self->m_leftDigits = outcome.document.leftDigits;
                self->m_rightDigits = outcome.document.rightDigits;
                self->m_cutOff = outcome.document.cutOff;
                self->m_changes.clear();
                self->m_changes.reserve(outcome.document.rows.size());
                for (int i = 0; i < outcome.document.rows.size(); ++i)
                    if (outcome.document.rows[i].kind != DiffKind::Equal)
                        self->m_changes.append(i);
                self->m_ready = true;
            } else {
                self->m_rows.setRows({});
                self->m_changes.clear();
                self->m_added = 0;
                self->m_removed = 0;
                self->m_ready = false;
                self->m_cutOff = false;
            }
            emit self->diffChanged();
            self->setBusy(false);
            self->rewatch();
            if (outcome.compared)
                self->jump(self->m_changes.isEmpty() ? 0 : self->m_changes.first());
            // A save that landed while the read was in flight still needs a pass.
            if (self->diskChanged(self->m_leftPath) || self->diskChanged(self->m_rightPath))
                self->m_reload.start();
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run(compareFiles, generation, left, right));
}
