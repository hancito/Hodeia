#pragma once
#include <QSortFilterProxyModel>

class SummaryModel;

class SummaryProxyModel : public QSortFilterProxyModel {
  Q_OBJECT
  Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY
                 filterTextChanged)
  Q_PROPERTY(
      int sortRole READ sortRole WRITE setSortRole NOTIFY sortRoleChanged)
  Q_PROPERTY(bool sortDescending READ isSortDescending WRITE setSortDescending
                 NOTIFY sortDescendingChanged)

public:
  explicit SummaryProxyModel(QObject *parent = nullptr);

  QString filterText() const;
  void setFilterText(const QString &text);

  int sortRole() const;
  void setSortRole(int role);

  bool isSortDescending() const;
  void setSortDescending(bool descending);

  Q_INVOKABLE QVariant get(int index, const QString &roleName) const;

  /// Text folded for searching: lower case, accents removed ("Fréchette"
  /// -> "frechette"), punctuation turned into spaces.
  static QString fold(const QString &text);
  /// Whether every word of @p query is found in @p haystack, in any order,
  /// whatever the case and accents ("drew fudenberg 2012" finds "Fudenberg,
  /// Drew ... 2012").  An empty query matches everything.
  static bool matches(const QString &haystack, const QString &query);

  QHash<int, QByteArray> roleNames() const override;

protected:
  // Qt calls this to decide if a row should be visible
  bool filterAcceptsRow(int source_row,
                        const QModelIndex &source_parent) const override;

  // Qt calls this to sort columns
  bool lessThan(const QModelIndex &source_left,
                const QModelIndex &source_right) const override;

signals:
  void filterTextChanged();
  void sortRoleChanged();
  void sortDescendingChanged();

private:
  QStringList m_filterWords; ///< m_filterText folded, split into words
  QString m_filterText;
};
