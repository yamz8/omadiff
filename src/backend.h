#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVector>

#include "diffmodel.h"
#include "filepicker.h"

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
    Q_PROPERTY(DiffModel *rows READ rows CONSTANT)

public:
    // picker is optional so tests can inject a fake. A null picker uses the portal.
    explicit Backend(FilePicker *picker = nullptr, QObject *parent = nullptr);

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
    DiffModel *rows() { return &m_rows; }

    Q_INVOKABLE void openPath(int side, const QString &path);
    Q_INVOKABLE void pick(int side);
    // Chooses whichever side has no file yet. The window calls this for Space
    // when a file is still missing; once both are open, Space moves to the
    // next difference instead.
    Q_INVOKABLE void primaryAction();
    Q_INVOKABLE void swapSides();
    Q_INVOKABLE void reload();
    Q_INVOKABLE int nextChange(int fromRow);
    Q_INVOKABLE int previousChange(int fromRow);
    Q_INVOKABLE void setIgnoredExtra(bool ignored);

    static QString usageText();
    static QString unknownOption(const QString &option);

signals:
    void filesChanged();
    void diffChanged();
    void busyChanged();
    void messagesChanged();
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

    FilePicker *m_picker = nullptr;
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
    QVector<int> m_changes;
    QHash<QString, Stamp> m_stamps;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
};
