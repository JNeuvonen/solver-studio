#pragma once

#include <QString>
#include <QStringList>
#include <vector>

namespace studio {

struct HandAction {
  QString street;  // "Preflop", "Flop", "Turn", "River"
  QString player;
  QString action;  // "folds", "checks", "calls", "bets", "raises"
  double amount_bb = 0.0;
  double pot_after_bb = 0.0;
};

struct HistoricalHand {
  QString hand_id;
  QString site;         // "PokerStars", "GGPoker"
  QString timestamp;
  bool is_plo4 = true;
  double big_blind = 1.0;
  QString stakes_label; // e.g. "$1/$2 PLO4"
  QString pot_type;     // "SRP", "3BP", "4BP"
  QString hero_name;
  QString hero_pos;     // "BTN", "BB", "CO", "SB"
  QString villain_pos;
  QStringList hero_cards;
  QStringList flop_cards;
  QString turn_card;
  QString river_card;
  double eff_stack_bb = 100.0;
  double flop_pot_bb = 6.5;
  double final_pot_bb = 0.0;
  double hero_net_bb = 0.0;
  QString match_quality;  // "Approximate (Formation Preset)" or "Custom Solve Required"
  QString matched_preset_id;
  std::vector<HandAction> actions;
};

// Streaming C++23 parser for PokerStars / GGPoker PLO4 & NLHE hand histories.
std::vector<HistoricalHand> parse_hand_history_text(const QString& text);
std::vector<HistoricalHand> load_hand_history_file(const QString& file_path);

}  // namespace studio
