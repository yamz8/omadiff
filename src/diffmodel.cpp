#include "diffmodel.h"

#include <algorithm>

int DiffModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid())
        return 0;
    return m_changesOnly ? m_shown.size() : m_rows.size();
}

QHash<int, QByteArray> DiffModel::roleNames() const {
    return {
        {LeftLineRole, "leftLine"},   {RightLineRole, "rightLine"}, {LeftTextRole, "leftText"},
        {RightTextRole, "rightText"}, {KindRole, "kind"},           {LeftMarksRole, "leftMarks"},
        {RightMarksRole, "rightMarks"}, {GapBeforeRole, "gapBefore"},
    };
}

QVariant DiffModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount())
        return {};
    const int at = m_changesOnly ? m_shown.at(index.row()) : index.row();
    const Cached &row = m_rows.at(at);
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
    case GapBeforeRole:
        // Matching lines were left out between this row and the one above.
        return m_changesOnly && index.row() > 0 && m_shown.at(index.row() - 1) != at - 1;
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
    rebuildShown();
    endResetModel();
    emit countChanged();
}

void DiffModel::rebuildShown() {
    m_shown.clear();
    if (!m_changesOnly)
        return;
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows.at(i).row.kind != DiffKind::Equal)
            m_shown.append(i);
}

void DiffModel::setChangesOnly(bool changesOnly) {
    if (m_changesOnly == changesOnly)
        return;
    beginResetModel();
    m_changesOnly = changesOnly;
    rebuildShown();
    endResetModel();
    emit changesOnlyChanged();
}

int DiffModel::documentRow(int listRow) const {
    if (listRow < 0 || listRow >= rowCount())
        return -1;
    return m_changesOnly ? m_shown.at(listRow) : listRow;
}

int DiffModel::listRow(int documentRow) const {
    if (rowCount() == 0)
        return -1;
    if (!m_changesOnly)
        return std::clamp(documentRow, 0, int(m_rows.size()) - 1);
    const auto found = std::lower_bound(m_shown.cbegin(), m_shown.cend(), documentRow);
    return found == m_shown.cend() ? int(m_shown.size()) - 1 : int(found - m_shown.cbegin());
}
