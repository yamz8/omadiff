#pragma once

#include <QAbstractListModel>

#include "diff.h"

// The rows of a side-by-side diff. A value QML shows is a role, not a getter,
// so the list updates when the document is replaced.
class DiffModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool changesOnly READ changesOnly NOTIFY changesOnlyChanged)

public:
    enum Roles {
        LeftLineRole = Qt::UserRole + 1,
        RightLineRole,
        LeftTextRole,
        RightTextRole,
        KindRole,
        LeftMarksRole,
        RightMarksRole,
        GapBeforeRole,
    };

    explicit DiffModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    // Every row of the document, whether or not the list is showing it.
    int count() const { return m_rows.size(); }

    void setRows(const QList<DiffRow> &rows);

    // With changes only, the list holds just the rows that differ. Hiding the
    // others in the delegate instead would have the view build one item per
    // matching line to fill the window, which stalls on a long file.
    bool changesOnly() const { return m_changesOnly; }
    void setChangesOnly(bool changesOnly);

    // A row of the list as a row of the document, and back. A document row
    // that is hidden maps to the next one shown, or the last when none follows.
    int documentRow(int listRow) const;
    const DiffRow &rowAt(int documentRow) const { return m_rows.at(documentRow).row; }
    int listRow(int documentRow) const;

signals:
    void countChanged();
    void changesOnlyChanged();

private:
    struct Cached {
        DiffRow row;
        QString kind;
        QVariantList leftMarks;
        QVariantList rightMarks;
    };

    static QVariantList marksOf(const QList<DiffSpan> &spans);
    static QString kindOf(DiffKind kind);

    void rebuildShown();

    QList<Cached> m_rows;
    QList<int> m_shown;
    bool m_changesOnly = false;
};
