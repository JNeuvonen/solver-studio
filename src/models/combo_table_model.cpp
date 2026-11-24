#include "models/combo_table_model.hpp"

#include <QColor>
#include <QVariantList>
#include <algorithm>

namespace studio {

ComboTableModel::ComboTableModel(QObject* parent) : QAbstractListModel(parent) {}

int ComboTableModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(filtered_indices_.size());
}

QHash<int, QByteArray> ComboTableModel::roleNames() const {
  return {
      {SortedIdxRole, "sortedIdx"},
      {HandStrRole, "handStr"},
      {MadeNameRole, "madeName"},
      {ReachRole, "reach"},
      {EvRole, "ev"},
      {FreqsRole, "freqs"},
      {ColorsRole, "colors"},
  };
}

void ComboTableModel::setNodeView(std::shared_ptr<const NodeViewData> view) {
  view_ = std::move(view);
  rebuildFilteredIndices();
}

void ComboTableModel::setFilter(int made_bucket, int draw_bucket, int nlhe_row, int nlhe_col,
                                uint8_t blocker_mask, const QString& search_text, int sort_mode) {
  filter_made_ = made_bucket;
  filter_draw_ = draw_bucket;
  filter_nlhe_row_ = nlhe_row;
  filter_nlhe_col_ = nlhe_col;
  filter_blocker_ = blocker_mask;
  search_text_ = search_text.trimmed();
  sort_mode_ = sort_mode;
  rebuildFilteredIndices();
}

int ComboTableModel::sortedIdxAt(int row) const noexcept {
  if (row < 0 || row >= static_cast<int>(filtered_indices_.size())) return -1;
  return filtered_indices_[static_cast<size_t>(row)];
}

QString ComboTableModel::formatHand(int32_t sorted_idx) const {
  if (!view_ || !view_->snapshot) return {};
  const auto& snap = *view_->snapshot;
  const int k = snap.k;
  const uint32_t packed = snap.combo_cards[static_cast<size_t>(sorted_idx)];
  std::array<solver::Card, 4> cards{};
  for (int i = 0; i < k; ++i) {
    cards[static_cast<size_t>(i)] = static_cast<solver::Card>((packed >> (i * 8)) & 0xFF);
  }
  std::sort(cards.begin(), cards.begin() + k, [](solver::Card a, solver::Card b) {
    if (solver::card_rank(a) != solver::card_rank(b))
      return solver::card_rank(a) > solver::card_rank(b);
    return solver::card_suit(a) > solver::card_suit(b);
  });
  std::string s;
  s.reserve(static_cast<size_t>(k * 2));
  for (int i = 0; i < k; ++i) s += solver::card_to_str(cards[static_cast<size_t>(i)]);
  return QString::fromStdString(s);
}

void ComboTableModel::rebuildFilteredIndices() {
  beginResetModel();
  filtered_indices_.clear();

  if (view_ && view_->snapshot) {
    const auto& snap = *view_->snapshot;
    const int n = snap.active_combos;
    const int anode = view_->action_node_id;
    const float* reach_ptr =
        snap.hero_reach.data() + static_cast<size_t>(anode) * static_cast<size_t>(n);
    const float* ev_ptr =
        snap.node_ev.data() + static_cast<size_t>(anode) * static_cast<size_t>(n);
    const int32_t edge_off = snap.tree.node_edge_offset[static_cast<size_t>(anode)];
    const float* strat_ptr =
        snap.avg_strategy.data() + static_cast<size_t>(edge_off) * static_cast<size_t>(n);

    const bool has_search = !search_text_.isEmpty();
    const QString search_lower = search_text_.toLower();

    filtered_indices_.reserve(std::min(n, 4096));
    for (int i = 0; i < n; ++i) {
      if (reach_ptr[i] <= 1e-6f) continue;

      if (filter_made_ >= 0 &&
          static_cast<int>(snap.semantic.made[static_cast<size_t>(i)]) != filter_made_) {
        continue;
      }
      if (filter_draw_ >= 0 &&
          static_cast<int>(snap.semantic.draw[static_cast<size_t>(i)]) != filter_draw_) {
        continue;
      }
      if (filter_blocker_ != 0 &&
          ((snap.semantic.blockers[static_cast<size_t>(i)] & filter_blocker_) != filter_blocker_)) {
        continue;
      }

      if (!snap.is_plo4 && filter_nlhe_row_ >= 0 && filter_nlhe_col_ >= 0) {
        const uint32_t packed = snap.combo_cards[static_cast<size_t>(i)];
        solver::Card c0 = static_cast<solver::Card>(packed & 0xFF);
        solver::Card c1 = static_cast<solver::Card>((packed >> 8) & 0xFF);
        int r0 = 12 - solver::card_rank(c0);
        int r1 = 12 - solver::card_rank(c1);
        bool suited = (solver::card_suit(c0) == solver::card_suit(c1));
        int hi = std::min(r0, r1);
        int lo = std::max(r0, r1);
        int row = suited ? hi : lo;
        int col = suited ? lo : hi;
        if (row != filter_nlhe_row_ || col != filter_nlhe_col_) continue;
      }

      if (has_search) {
        QString hs = formatHand(i).toLower();
        if (!hs.contains(search_lower)) continue;
      }

      filtered_indices_.push_back(i);
    }

    if (sort_mode_ == 0) {
      std::sort(filtered_indices_.begin(), filtered_indices_.end(),
                [&](int32_t a, int32_t b) { return ev_ptr[a] > ev_ptr[b]; });
    } else if (sort_mode_ == 1) {
      std::sort(filtered_indices_.begin(), filtered_indices_.end(),
                [&](int32_t a, int32_t b) { return reach_ptr[a] > reach_ptr[b]; });
    } else {
      const int act = std::clamp(sort_mode_ - 2, 0, std::max(0, view_->num_actions - 1));
      std::sort(filtered_indices_.begin(), filtered_indices_.end(), [&](int32_t a, int32_t b) {
        return strat_ptr[static_cast<size_t>(act) * n + a] >
               strat_ptr[static_cast<size_t>(act) * n + b];
      });
    }
  }

  endResetModel();
  emit filterChanged();
}

QVariant ComboTableModel::data(const QModelIndex& index, int role) const {
  if (!view_ || !view_->snapshot || !index.isValid()) return {};
  const int row = index.row();
  if (row < 0 || row >= static_cast<int>(filtered_indices_.size())) return {};

  const auto& snap = *view_->snapshot;
  const int n = snap.active_combos;
  const int32_t idx = filtered_indices_[static_cast<size_t>(row)];
  const int anode = view_->action_node_id;
  const int32_t edge_off = snap.tree.node_edge_offset[static_cast<size_t>(anode)];

  switch (role) {
    case SortedIdxRole:
      return idx;
    case HandStrRole:
      return formatHand(idx);
    case MadeNameRole:
      return QString::fromLatin1(
          solver::made_bucket_name(snap.semantic.made[static_cast<size_t>(idx)]));
    case ReachRole:
      return static_cast<double>(snap.hero_reach[static_cast<size_t>(anode) * n + idx]);
    case EvRole:
      return static_cast<double>(snap.node_ev[static_cast<size_t>(anode) * n + idx]);
    case FreqsRole: {
      QVariantList out;
      for (int a = 0; a < view_->num_actions; ++a) {
        out.push_back(static_cast<double>(
            snap.avg_strategy[static_cast<size_t>(edge_off + a) * n + idx]));
      }
      return out;
    }
    case ColorsRole: {
      QVariantList out;
      for (const auto& act : view_->actions) {
        out.push_back(QColor(act.rgb[0], act.rgb[1], act.rgb[2]).name());
      }
      return out;
    }
    default:
      return {};
  }
}

}  // namespace studio
