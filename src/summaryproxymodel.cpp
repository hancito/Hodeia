#include "summaryproxymodel.h"
#include "summary.h" // Needed for the roles

SummaryProxyModel::SummaryProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent) {
  // Tell Qt to dynamically re-sort/re-filter when data changes
  setDynamicSortFilter(true);
  setSortRole(SummaryModel::TitleRole);
}

QString SummaryProxyModel::filterText() const { return m_filterText; }

void SummaryProxyModel::setFilterText(const QString &text) {
  if (m_filterText == text)
    return;
  beginFilterChange();
  m_filterText = text;
  m_filterWords = fold(text).split(u' ', Qt::SkipEmptyParts);
  endFilterChange();
  emit filterTextChanged();
}

int SummaryProxyModel::sortRole() const {
  return QSortFilterProxyModel::sortRole();
}

void SummaryProxyModel::setSortRole(int role) {
  QSortFilterProxyModel::setSortRole(role);
  emit sortRoleChanged();
  sort(0, sortOrder());
}

bool SummaryProxyModel::isSortDescending() const {
  return sortOrder() == Qt::DescendingOrder;
}

void SummaryProxyModel::setSortDescending(bool descending) {
  auto newOrder = descending ? Qt::DescendingOrder : Qt::AscendingOrder;
  if (sortOrder() == newOrder)
    return;
  sort(0, newOrder);
  emit sortDescendingChanged();
}

QHash<int, QByteArray> SummaryProxyModel::roleNames() const {
  return sourceModel()->roleNames();
}

QVariant SummaryProxyModel::get(int row, const QString &roleName) const {
  QHash<int, QByteArray> roles = roleNames();
  int roleInt = -1;
  for (auto it = roles.begin(); it != roles.end(); ++it) {
    if (it.value() == roleName.toUtf8()) {
      roleInt = it.key();
      break;
    }
  }
  if (roleInt == -1)
    return QVariant();

  QModelIndex idx = QSortFilterProxyModel::index(row, 0, QModelIndex());
  return data(idx, roleInt);
}

QString SummaryProxyModel::fold(const QString &text) {
  const QString decomposed = text.normalized(QString::NormalizationForm_KD);
  QString out;
  out.reserve(decomposed.size());
  for (const QChar c : decomposed) {
    if (c.isMark())
      continue; // the accent of a decomposed letter
    out += c.isLetterOrNumber() ? c.toLower() : QChar(u' ');
  }
  return out;
}

static bool containsAll(const QString &folded, const QStringList &words) {
  for (const QString &w : words)
    if (!folded.contains(w))
      return false;
  return true;
}

bool SummaryProxyModel::matches(const QString &haystack, const QString &query) {
  return containsAll(fold(haystack), fold(query).split(u' ', Qt::SkipEmptyParts));
}

bool SummaryProxyModel::filterAcceptsRow(
    int source_row, const QModelIndex &source_parent) const {
  if (m_filterWords.isEmpty())
    return true;
  const QModelIndex idx = sourceModel()->index(source_row, 0, source_parent);
  // What the list shows of a paper: its title, authors, year and journal.
  QString shown;
  for (const int role : {int(SummaryModel::TitleRole), int(SummaryModel::AuthorsRole),
                         int(SummaryModel::YearRole), int(SummaryModel::JournalRole)})
    shown += sourceModel()->data(idx, role).toString() + u' ';
  return containsAll(fold(shown), m_filterWords);
}

bool SummaryProxyModel::lessThan(const QModelIndex &source_left,
                                 const QModelIndex &source_right) const {
  QVariant leftData = sourceModel()->data(source_left, sortRole());
  QVariant rightData = sourceModel()->data(source_right, sortRole());

  if (leftData.userType() != rightData.userType())
    return leftData.userType() < rightData.userType();
  return QVariant::compare(leftData, rightData) < 0;
}
