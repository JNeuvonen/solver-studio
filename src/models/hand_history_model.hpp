#pragma once

#include <QAbstractListModel>
#include <QVariantList>
#include <QVariantMap>
#include <vector>

#include "analytics/hand_history.hpp"

namespace studio {

class HandHistoryModel : public QAbstractListModel {
  Q_OBJECT
  Q_PROPERTY(int handCount READ rowCount NOTIFY handsChanged)
  Q_PROPERTY(double netWonBb READ netWonBb NOTIFY handsChanged)
  Q_PROPERTY(int selectedRow READ selectedRow WRITE setSelectedRow NOTIFY selectedHandChanged)
  Q_PROPERTY(QVariantMap selectedHand READ selectedHand NOTIFY selectedHandChanged)
  Q_PROPERTY(QVariantList selectedActions READ selectedActions NOTIFY selectedHandChanged)

 public:
  enum Roles {
    HandIdRole = Qt::UserRole + 1,
    VariantRole,
    StakesRole,
    PotTypeRole,
    HeroCardsRole,
    BoardStrRole,
    NetBbRole,
    FinalPotBbRole,
    MatchQualityRole,
    TimestampRole,
  };

  explicit HandHistoryModel(QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  double netWonBb() const noexcept;
  int selectedRow() const noexcept { return selected_row_; }
  void setSelectedRow(int row);

  QVariantMap selectedHand() const;
  QVariantList selectedActions() const;
  const HistoricalHand* handAt(int row) const noexcept;

  Q_INVOKABLE int importFile(const QString& path);
  Q_INVOKABLE void loadDefaultFixtures();

 signals:
  void handsChanged();
  void selectedHandChanged();

 private:
  std::vector<HistoricalHand> hands_;
  int selected_row_ = -1;
};

}  // namespace studio
