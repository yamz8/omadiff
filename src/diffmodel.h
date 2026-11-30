#pragma once

#include <QAbstractListModel>

#include "diff.h"

// The rows of a side-by-side diff. A value QML shows is a role, not a getter,
// so the list updates when the document is replaced.
class DiffModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        LeftLineRole = Qt::UserRole + 1,
        RightLineRole,
        LeftTextRole,
        RightTextRole,
        KindRole,
        LeftMarksRole,
        RightMarksRole,
    };

    explicit DiffModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return m_rows.size(); }

    void setRows(const QList<DiffRow> &rows);

signals:
    void countChanged();

private:
    struct Cached {
        DiffRow row;
        QString kind;
        QVariantList leftMarks;
        QVariantList rightMarks;
    };

    static QVariantList marksOf(const QList<DiffSpan> &spans);
    static QString kindOf(DiffKind kind);

    QList<Cached> m_rows;
};
