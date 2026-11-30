#include "diffmodel.h"

int DiffModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_rows.size();
}

QHash<int, QByteArray> DiffModel::roleNames() const {
    return {
        {LeftLineRole, "leftLine"},   {RightLineRole, "rightLine"}, {LeftTextRole, "leftText"},
        {RightTextRole, "rightText"}, {KindRole, "kind"},           {LeftMarksRole, "leftMarks"},
        {RightMarksRole, "rightMarks"},
    };
}

QVariant DiffModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Cached &row = m_rows.at(index.row());
    switch (role) {
    case LeftLineRole:
        return row.row.leftLine;
    case RightLineRole:
        return row.row.rightLine;
    case LeftTextRole:
        return row.row.leftText;
    case RightTextRole:
        return row.row.rightText;
    case KindRole:
        return row.kind;
    case LeftMarksRole:
        return row.leftMarks;
    case RightMarksRole:
        return row.rightMarks;
    default:
        return {};
    }
}

QVariantList DiffModel::marksOf(const QList<DiffSpan> &spans) {
    QVariantList marks;
    marks.reserve(spans.size());
    for (const DiffSpan &span : spans)
        marks.append(QVariantMap{{QStringLiteral("start"), span.start}, {QStringLiteral("length"), span.length}});
    return marks;
}

QString DiffModel::kindOf(DiffKind kind) {
    switch (kind) {
    case DiffKind::Delete:
        return QStringLiteral("delete");
    case DiffKind::Insert:
        return QStringLiteral("insert");
    case DiffKind::Change:
        return QStringLiteral("change");
    case DiffKind::Equal:
        return QStringLiteral("equal");
    }
    return QStringLiteral("equal");
}

void DiffModel::setRows(const QList<DiffRow> &rows) {
    beginResetModel();
    m_rows.clear();
    m_rows.reserve(rows.size());
    for (const DiffRow &row : rows)
        m_rows.append({row, kindOf(row.kind), marksOf(row.leftMarks), marksOf(row.rightMarks)});
    endResetModel();
    emit countChanged();
}
