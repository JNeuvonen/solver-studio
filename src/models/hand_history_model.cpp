#include "models/hand_history_model.hpp"

#include <QCoreApplication>
#include <QFileInfo>

namespace studio {

HandHistoryModel::HandHistoryModel(QObject* parent) : QAbstractListModel(parent) {
  loadDefaultFixtures();
}

int HandHistoryModel::rowCount(const QModelIndex& parent) const {
  return parent.isValid() ? 0 : static_cast<int>(hands_.size());
}

QHash<int, QByteArray> HandHistoryModel::roleNames() const {
  return {
      {HandIdRole, "handId"},
      {VariantRole, "variant"},
      {StakesRole, "stakes"},
      {PotTypeRole, "potType"},
      {HeroCardsRole, "heroCards"},
      {BoardStrRole, "boardStr"},
      {NetBbRole, "netBb"},
      {FinalPotBbRole, "finalPotBb"},
      {MatchQualityRole, "matchQuality"},
      {TimestampRole, "timestamp"},
  };
}

QVariant HandHistoryModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(hands_.size())) {
    return {};
  }
  const auto& h = hands_[static_cast<size_t>(index.row())];
  QString board = h.flop_cards.join(" ");
  if (!h.turn_card.isEmpty()) board += " " + h.turn_card;
  if (!h.river_card.isEmpty()) board += " " + h.river_card;

  switch (role) {
    case HandIdRole: return h.hand_id;
    case VariantRole: return h.is_plo4 ? "PLO4" : "NLHE";
    case StakesRole: return h.stakes_label;
    case PotTypeRole: return h.pot_type;
    case HeroCardsRole: return h.hero_cards.join("");
    case BoardStrRole: return board;
    case NetBbRole: return h.hero_net_bb;
    case FinalPotBbRole: return h.final_pot_bb;
    case MatchQualityRole: return h.match_quality;
    case TimestampRole: return h.timestamp;
    default: return {};
  }
}

double HandHistoryModel::netWonBb() const noexcept {
  double sum = 0.0;
  for (const auto& h : hands_) sum += h.hero_net_bb;
  return sum;
}

void HandHistoryModel::setSelectedRow(int row) {
  if (row < 0 || row >= static_cast<int>(hands_.size())) row = -1;
  if (selected_row_ == row) return;
  selected_row_ = row;
  emit selectedHandChanged();
}

const HistoricalHand* HandHistoryModel::handAt(int row) const noexcept {
  if (row < 0 || row >= static_cast<int>(hands_.size())) return nullptr;
  return &hands_[static_cast<size_t>(row)];
}

QVariantMap HandHistoryModel::selectedHand() const {
  QVariantMap m;
  const HistoricalHand* h = handAt(selected_row_);
  if (!h) {
    m["valid"] = false;
    return m;
  }
  m["valid"] = true;
  m["handId"] = h->hand_id;
  m["site"] = h->site;
  m["variant"] = h->is_plo4 ? "PLO4" : "NLHE";
  m["isPlo4"] = h->is_plo4;
  m["stakes"] = h->stakes_label;
  m["potType"] = h->pot_type;
  m["heroPos"] = h->hero_pos;
  m["villainPos"] = h->villain_pos;
  m["heroCards"] = h->hero_cards;
  QStringList board = h->flop_cards;
  if (!h->turn_card.isEmpty()) board.push_back(h->turn_card);
  if (!h->river_card.isEmpty()) board.push_back(h->river_card);
  m["boardCards"] = board;
  m["flopPotBb"] = h->flop_pot_bb;
  m["effStackBb"] = h->eff_stack_bb;
  m["finalPotBb"] = h->final_pot_bb;
  m["netBb"] = h->hero_net_bb;
  m["matchQuality"] = h->match_quality;
  m["matchedPresetId"] = h->matched_preset_id;
  m["timestamp"] = h->timestamp;
  return m;
}

QVariantList HandHistoryModel::selectedActions() const {
  QVariantList out;
  const HistoricalHand* h = handAt(selected_row_);
  if (!h) return out;
  for (const auto& a : h->actions) {
    QVariantMap m;
    m["street"] = a.street;
    m["player"] = a.player;
    m["isHero"] = (a.player == h->hero_name);
    m["action"] = a.action;
    m["amountBb"] = a.amount_bb;
    m["potAfterBb"] = a.pot_after_bb;
    out.push_back(m);
  }
  return out;
}

int HandHistoryModel::importFile(const QString& path) {
  auto parsed = load_hand_history_file(path);
  if (parsed.empty()) return 0;
  beginResetModel();
  hands_.insert(hands_.end(), parsed.begin(), parsed.end());
  if (selected_row_ < 0 && !hands_.empty()) selected_row_ = 0;
  endResetModel();
  emit handsChanged();
  emit selectedHandChanged();
  return static_cast<int>(parsed.size());
}

void HandHistoryModel::loadDefaultFixtures() {
  // Locate fixtures/sample_hands.txt relative to executable or repo root.
  const QStringList candidates = {
      QCoreApplication::applicationDirPath() + "/../fixtures/sample_hands.txt",
      "/home/jneuv/code/solver-studio/fixtures/sample_hands.txt",
  };
  for (const QString& p : candidates) {
    if (QFileInfo::exists(p)) {
      auto parsed = load_hand_history_file(p);
      if (!parsed.empty()) {
        beginResetModel();
        hands_ = std::move(parsed);
        selected_row_ = 0;
        endResetModel();
        emit handsChanged();
        emit selectedHandChanged();
        return;
      }
    }
  }
}

}  // namespace studio
