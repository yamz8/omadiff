#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QTemporaryDir>
#include <QTimer>
#include <QVector>

#include "diffmodel.h"
#include "filepicker.h"
#include "imageprovider.h"

// The two files and the diff between them. Reading and comparing happen off
// the GUI thread; everything QML reads is a property updated when that finishes.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString leftPath READ leftPath NOTIFY filesChanged)
    Q_PROPERTY(QString rightPath READ rightPath NOTIFY filesChanged)
    Q_PROPERTY(QString leftName READ leftName NOTIFY filesChanged)
    Q_PROPERTY(QString rightName READ rightName NOTIFY filesChanged)
    Q_PROPERTY(QString leftProblem READ leftProblem NOTIFY diffChanged)
    Q_PROPERTY(QString rightProblem READ rightProblem NOTIFY diffChanged)
    Q_PROPERTY(QString pickerProblem READ pickerProblem NOTIFY messagesChanged)
    Q_PROPERTY(QString pickerDetail READ pickerDetail NOTIFY messagesChanged)
    Q_PROPERTY(bool ignoredExtra READ ignoredExtra NOTIFY messagesChanged)
    Q_PROPERTY(bool leftMissingNewline READ leftMissingNewline NOTIFY diffChanged)
    Q_PROPERTY(bool rightMissingNewline READ rightMissingNewline NOTIFY diffChanged)
    Q_PROPERTY(bool cutOff READ cutOff NOTIFY diffChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY diffChanged)
    Q_PROPERTY(int added READ added NOTIFY diffChanged)
    Q_PROPERTY(int removed READ removed NOTIFY diffChanged)
    Q_PROPERTY(int leftColumns READ leftColumns NOTIFY diffChanged)
    Q_PROPERTY(int rightColumns READ rightColumns NOTIFY diffChanged)
    Q_PROPERTY(int leftDigits READ leftDigits NOTIFY diffChanged)
    Q_PROPERTY(int rightDigits READ rightDigits NOTIFY diffChanged)
    Q_PROPERTY(int cursorRow READ cursorRow NOTIFY cursorRowChanged)
    Q_PROPERTY(bool imageMode READ imageMode NOTIFY diffChanged)
    Q_PROPERTY(bool sameImageSize READ sameImageSize NOTIFY diffChanged)
    Q_PROPERTY(int pixelsDiffer READ pixelsDiffer NOTIFY diffChanged)
    Q_PROPERTY(QVariantList imageBoxes READ imageBoxes NOTIFY diffChanged)
    Q_PROPERTY(int imageRevision READ imageRevision NOTIFY diffChanged)
    Q_PROPERTY(int leftImageWidth READ leftImageWidth NOTIFY diffChanged)
    Q_PROPERTY(int leftImageHeight READ leftImageHeight NOTIFY diffChanged)
    Q_PROPERTY(int rightImageWidth READ rightImageWidth NOTIFY diffChanged)
    Q_PROPERTY(int rightImageHeight READ rightImageHeight NOTIFY diffChanged)
    Q_PROPERTY(bool firstFrame READ firstFrame NOTIFY diffChanged)
    Q_PROPERTY(QString compareProblem READ compareProblem NOTIFY diffChanged)
    Q_PROPERTY(bool ignoreWhitespace READ ignoreWhitespace NOTIFY optionsChanged)
    Q_PROPERTY(int tolerance READ tolerance NOTIFY optionsChanged)
    Q_PROPERTY(QString flash READ flash NOTIFY flashChanged)
    Q_PROPERTY(QString flashDetail READ flashDetail NOTIFY flashChanged)
    Q_PROPERTY(DiffModel *rows READ rows CONSTANT)

public:
    // picker is optional so tests can inject a fake. A null picker uses the portal.
    explicit Backend(FilePicker *picker = nullptr, QObject *parent = nullptr);
    ~Backend() override;

    QString leftPath() const { return m_leftPath; }
    QString rightPath() const { return m_rightPath; }
    QString leftName() const { return sideName(m_leftPath, m_rightPath); }
    QString rightName() const { return sideName(m_rightPath, m_leftPath); }
    QString leftProblem() const { return m_leftProblem; }
    QString rightProblem() const { return m_rightProblem; }
    QString pickerProblem() const { return m_pickerProblem; }
    QString pickerDetail() const { return m_pickerDetail; }
    bool ignoredExtra() const { return m_ignoredExtra; }
    bool leftMissingNewline() const { return m_leftMissingNewline; }
    bool rightMissingNewline() const { return m_rightMissingNewline; }
    bool cutOff() const { return m_cutOff; }
    bool busy() const { return m_busy; }
    bool ready() const { return m_ready; }
    int added() const { return m_added; }
    int removed() const { return m_removed; }
    int leftColumns() const { return m_leftColumns; }
    int rightColumns() const { return m_rightColumns; }
    int leftDigits() const { return m_leftDigits; }
    int rightDigits() const { return m_rightDigits; }
    int cursorRow() const { return m_cursorRow; }
    bool imageMode() const { return m_imageMode; }
    bool sameImageSize() const { return m_sameImageSize; }
    int pixelsDiffer() const { return m_pixelsDiffer; }
    QVariantList imageBoxes() const { return m_imageBoxes; }
    int imageRevision() const { return m_imageRevision; }
    int leftImageWidth() const { return m_leftImageWidth; }
    int leftImageHeight() const { return m_leftImageHeight; }
    int rightImageWidth() const { return m_rightImageWidth; }
    int rightImageHeight() const { return m_rightImageHeight; }
    bool firstFrame() const { return m_firstFrame; }
    QString compareProblem() const { return m_compareProblem; }
    bool ignoreWhitespace() const { return m_ignoreWhitespace; }
    int tolerance() const { return m_tolerance; }
    // Something that just happened ("copied", "saved", "saveFailed",
    // "clipboardEmpty"), shown for a few seconds. A code, so the window
    // translates it; flashDetail is the file it is about, when there is one.
    QString flash() const { return m_flash; }
    QString flashDetail() const { return m_flashDetail; }
    DiffModel *rows() { return &m_rows; }

    // The engine takes ownership. Called once, before the window loads.
    QQuickImageProvider *takeImageProvider();

    Q_INVOKABLE void openPath(int side, const QString &path);
    Q_INVOKABLE void pick(int side);
    // Chooses whichever side has no file yet. The window calls this for Space
    // when a file is still missing; once both are open, Space moves to the
    // next difference instead.
    Q_INVOKABLE void primaryAction();
    Q_INVOKABLE void swapSides();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void setChangesOnly(bool changesOnly, int fromRow);
    Q_INVOKABLE int nextChange(int fromRow);
    Q_INVOKABLE int previousChange(int fromRow);
    Q_INVOKABLE void setIgnoredExtra(bool ignored);
    // One file on the command line: compare it with its last commit when git
    // has one, and open it as the first file when not.
    void openAgainstHead(const QString &path);
    Q_INVOKABLE void toggleIgnoreWhitespace();
    // Normal, loose, exact, and round again.
    Q_INVOKABLE void cycleTolerance();
    // Files, a picture, or text from the clipboard, onto a side. Two copied
    // files take both sides.
    Q_INVOKABLE void paste(int side);
    // The line under the cursor, or the whole run of changed lines it is in,
    // as "-" and "+" lines.
    Q_INVOKABLE void copyRow(int listRow);
    // Both pictures as they are on screen, as one PNG in the Pictures folder.
    Q_INVOKABLE void saveMarked();
    void setSaveFolder(const QString &folder) { m_saveFolder = folder; }
    // Theme colors for the changed pixels. A no-op when nothing changed.
    Q_INVOKABLE void setDiffColors(const QColor &left, const QColor &right, const QColor &background);
    Q_INVOKABLE void setImageStyle(const QString &style);

    static QString usageText();
    static QString unknownOption(const QString &option);

signals:
    void filesChanged();
    void diffChanged();
    void busyChanged();
    void messagesChanged();
    void optionsChanged();
    void flashChanged();
    void cursorRowChanged();
    // Always emitted when the view should move to a row, even when that row
    // was already current, so a reload re-centers.
    void jumped(int row);

private:
    struct Stamp {
        qint64 size = -2;
        qint64 mtime = -2;
        bool operator==(const Stamp &other) const { return size == other.size && mtime == other.mtime; }
        bool operator!=(const Stamp &other) const { return !(*this == other); }
    };

    QString sideName(const QString &path, const QString &other) const;
    void startCompare();
    void noteDiskChange();
    bool diskChanged(const QString &path) const;
    void rewatch();
    void jump(int row);
    void setBusy(bool busy);
    void clearImages();
    void showFlash(const QString &code, const QString &detail = {});
    QString scratchFile(const QString &name);

    FilePicker *m_picker = nullptr;
    DiffImageProvider *m_images = nullptr;
    bool m_imagesOwned = true;
    DiffModel m_rows;
    QString m_leftPath;
    QString m_rightPath;
    QString m_leftProblem;
    QString m_rightProblem;
    QString m_pickerProblem;
    QString m_pickerDetail;
    QString m_shownLeft;
    QString m_shownRight;
    bool m_ignoredExtra = false;
    bool m_leftMissingNewline = false;
    bool m_rightMissingNewline = false;
    bool m_cutOff = false;
    bool m_busy = false;
    bool m_ready = false;
    int m_added = 0;
    int m_removed = 0;
    int m_leftColumns = 0;
    int m_rightColumns = 0;
    int m_leftDigits = 2;
    int m_rightDigits = 2;
    int m_cursorRow = -1;
    int m_generation = 0;
    bool m_imageMode = false;
    bool m_sameImageSize = false;
    bool m_firstFrame = false;
    int m_pixelsDiffer = -1;
    QVariantList m_imageBoxes;
    int m_imageRevision = 0;
    int m_leftImageWidth = 0;
    int m_leftImageHeight = 0;
    int m_rightImageWidth = 0;
    int m_rightImageHeight = 0;
    QString m_compareProblem;
    QVector<int> m_changes;
    QHash<QString, Stamp> m_stamps;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    bool m_ignoreWhitespace = false;
    int m_tolerance = 24;
    QString m_flash;
    QString m_flashDetail;
    QTimer m_flashTimer;
    // Holds what was pasted and what git handed back, until the app closes.
    QTemporaryDir m_scratch;
    int m_scratchCount = 0;
    QString m_saveFolder;
};
