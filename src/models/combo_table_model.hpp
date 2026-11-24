#pragma once

#include <QAbstractListModel>
#include <QString>
#include <memory>
#include <vector>

#include "core/solve_snapshot.hpp"

namespace studio {

// Virtualized list model over contiguous native solver buffers (ZERO per-combo QML objects).
// Supports filtering by NLHE 13x13 cell, PLO4 made-hand category, blocker flags, or hand search.
class ComboTableModel : public QAbstractListModel {
  Q_OBJECT
  Q_PROPERTY(int totalFiltered READ rowCount NOTIFY filterChanged)

 public:
  enum Roles {
    SortedIdxRole = Qt::UserRole + 1,
    HandStrRole,
    MadeNameRole,
    ReachRole,
    EvRole,
    FreqsRole,
    ColorsRole,
  };

  explicit ComboTableModel(QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  void setNodeView(std::shared_ptr<const NodeViewData> view);
  void setFilter(int made_bucket, int draw_bucket, int nlhe_row, int nlhe_col, uint8_t blocker_mask,
                 const QString& search_text, int sort_mode);

  int sortedIdxAt(int row) const noexcept;

 signals:
  void filterChanged();

 private:
  void rebuildFilteredIndices();
  QString formatHand(int32_t sorted_idx) const;

  std::shared_ptr<const NodeViewData> view_;
  std::vector<int32_t> filtered_indices_;

  int filter_made_ = -1;
  int filter_draw_ = -1;
  int filter_nlhe_row_ = -1;
  int filter_nlhe_col_ = -1;
  uint8_t filter_blocker_ = 0;
  QString search_text_;
  int sort_mode_ = 0;  // 0 = EV desc, 1 = Weight desc, 2 = Action0 desc
};

}  // namespace studio
