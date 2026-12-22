#pragma once

#include <QString>
#include <cstdint>
#include <string>
#include <vector>

struct sqlite3;

namespace studio {

enum class HandBucket : int {
  Air = 0,          // High card / missed draw
  Draw = 1,         // Flush draw or OESD/gutshot without made pair
  WeakPair = 2,     // Underpair / bottom or middle pair
  TopPair = 3,      // Top pair or overpair
  TwoPairPlus = 4,  // Two pair, set, straight, flush, boat, quads
};

enum class ActionFamily : int {
  Fold = 0,
  Check = 1,
  Call = 2,
  Bet = 3,
  Raise = 4,
  AllIn = 5,
};

struct DecisionRecord {
  int64_t ts = 0;
  int64_t session_id = 0;
  int64_t hand_uid = 0;
  std::string player_name = "Hero";
  int pot_type = 0;       // 0=3BP, 1=SRP, 2=4BP, 3=Preflop
  int street = 0;         // -1=Preflop, 0=Flop, 1=Turn, 2=River
  int hero_pos = 1;       // 0=BB(OOP), 1=BTN(IP)
  int facing_bet = 0;     // 0 or 1
  int is_aggressor = 0;   // 0 or 1
  double pot_bb = 0.0;
  double to_call_bb = 0.0;
  double spr = 0.0;
  std::string hero_cards;
  std::string board;
  HandBucket hand_bucket = HandBucket::Air;
  ActionFamily action_kind = ActionFamily::Check;
  double action_size_pct = 0.0;
  double chosen_gto_pct = 0.0;
  double gto_fold_pct = 0.0;
  double gto_pass_pct = 0.0;  // Check or Call
  double gto_agg_pct = 0.0;   // Bet + Raise + AllIn
  double gto_avg_size_pct = 0.0;
  double ev_loss_bb = -1.0;
  int grade = 0;  // 0=Best, 1=Correct, 2=Inaccuracy, 3=Mistake, 4=Blunder
};

struct LeakItem {
  QString id;
  QString title;
  QString metric_label;   // e.g. "Fold %", "Agg %", "Bluff %", "Raise %"
  QString diagnosis;      // e.g. "Over-Folding", "Under-Bluffing", "Balanced"
  QString severity_color; // hex
  QString confidence;     // "Low N", "Early", "Likely", "Confirmed"
  int sample_n = 0;
  double hero_pct = 0.0;
  double gto_pct = 0.0;
  double diff_pct = 0.0;
  double z_score = 0.0;
  double total_ev_loss_bb = 0.0;
  double avg_ev_loss_bb = 0.0;
  int drill_spot = 0;     // Maps directly to TrainerModel::drillSpot
  int target_pot_type = -1;
};

struct LeakReport {
  int total_decisions = 0;
  int ev_graded_decisions = 0;
  double accuracy_pct = 0.0;
  double total_ev_loss_bb = 0.0;
  double avg_ev_loss_per_dec = 0.0;
  std::vector<LeakItem> items;
};

struct PlayerStats {
  int hands = 0;
  int decisions = 0;
  int correct = 0;
  int blunders = 0;
  int ev_graded = 0;
  double total_ev_loss_bb = 0.0;
};

struct NodeEvStat {
  int street = 0;         // -1=Preflop, 0=Flop, 1=Turn, 2=River
  int hero_pos = 0;       // 0=OOP/BB, 1=IP/BTN
  int facing_bet = 0;     // 0 or 1
  int is_aggressor = 0;   // 0 or 1
  int decisions = 0;
  int correct = 0;
  int ev_graded = 0;
  double total_ev_loss_bb = 0.0;
  double avg_ev_loss_bb = 0.0;
  QString label;
};

struct HandResultRecord {
  int64_t ts = 0;
  int64_t session_id = 0;
  int64_t hand_uid = 0;
  std::string player_name = "Hero";
  int mode = 1;               // 1=Real Poker 100bb, 0=Drill
  int hero_pos = 1;           // 0=BB, 1=BTN
  int saw_flop = 0;           // 0 or 1
  int went_to_showdown = 0;   // 0 or 1
  int won_at_showdown = 0;    // 0=lost, 1=won, 2=split
  double net_bb = 0.0;
  double ev_bb = 0.0;
  double sd_bb = 0.0;         // Blue line delta
  double nonsd_bb = 0.0;      // Red line delta
  double gto_ev_loss_bb = 0.0;
  double pot_bb = 0.0;
};

struct ResultsPoint {
  int hand_num = 0;
  double net_bb = 0.0;
  double ev_bb = 0.0;
  double blue_bb = 0.0;
  double red_bb = 0.0;
  double gto_loss_bb = 0.0;
};

struct ResultsSummary {
  int hands = 0;
  double net_bb = 0.0;
  double ev_bb = 0.0;
  double blue_bb = 0.0;
  double red_bb = 0.0;
  double gto_loss_bb = 0.0;
  int saw_flop_n = 0;
  int wtsd_n = 0;
  int wsd_n = 0;
  int wwsf_n = 0;
  std::vector<ResultsPoint> series;
};

struct HudMetric {
  double pct = 0.0;
  double gto_pct = 0.0;
  int hits = 0;
  int opps = 0;
};

struct HudStats {
  std::string player_name;
  int hands = 0;
  int decisions = 0;
  double net_bb100 = 0.0;
  double ev_bb100 = 0.0;
  double blue_bb100 = 0.0;
  double red_bb100 = 0.0;
  double gto_loss_bb100 = 0.0;

  // Preflop
  HudMetric vpip;
  HudMetric pfr;
  HudMetric rfi_btn;
  HudMetric three_bet;
  HudMetric fold_to_3bet;
  HudMetric four_bet;
  HudMetric fold_to_4bet;

  // Postflop by street [0=Flop, 1=Turn, 2=River]
  HudMetric cbet[3];
  HudMetric fold_to_cbet[3];
  HudMetric check_raise[3];
  HudMetric raise_vs_bet[3];
  HudMetric donk[3];
  HudMetric afq[3];
  double af[3] = {0.0, 0.0, 0.0};
  double total_af = 0.0;

  // Showdown
  double wtsd_pct = 0.0;
  double wsd_pct = 0.0;
  double wwsf_pct = 0.0;
  int saw_flop_n = 0;
  int wtsd_n = 0;
};

struct BucketTendency {
  int opps = 0;
  double fold_shift = 0.0;  // Shrunk (hero - gto) in [-1, 1]
  double pass_shift = 0.0;
  double agg_shift = 0.0;
};

struct OpponentProfile {
  int showdown_hands = 0;
  int turn_public_n = 0;
  int turn_showdown_n = 0;
  int river_public_n = 0;
  int river_showdown_n = 0;
  // [street_idx 0=Turn, 1=River][facing_bet 0..1] public shrunk shifts
  BucketTendency pub[2][2];
  // [street_idx 0=Turn, 1=River][facing_bet 0..1][HandBucket 0..4] zero-centered showdown shifts
  BucketTendency sd_bucket[2][2][5];
  QString summary;
};

class PokerHistoryDb {
 public:
  PokerHistoryDb() = default;
  ~PokerHistoryDb();

  PokerHistoryDb(const PokerHistoryDb&) = delete;
  PokerHistoryDb& operator=(const PokerHistoryDb&) = delete;

  bool open(const QString& db_path);
  void close();
  bool isOpen() const noexcept { return db_ != nullptr; }
  QString path() const { return db_path_; }

  int64_t ensurePlayer(const std::string& name);
  int64_t recordDecision(const DecisionRecord& rec);
  bool deleteDecision(int64_t row_id);
  int totalDecisions(const std::string& player_name = "Hero") const;
  PlayerStats queryStats(const std::string& player_name = "Hero", int64_t since_ts = 0, int pot_type_filter = -1) const;
  std::vector<NodeEvStat> queryNodeEvStats(const std::string& player_name = "Hero", int64_t since_ts = 0, int pot_type_filter = -1) const;
  LeakReport computeLeakReport(const std::string& player_name = "Hero", int pot_type_filter = -1) const;
  int64_t recordHandResult(const HandResultRecord& rec);
  ResultsSummary queryResults(const std::string& player_name = "Hero", int mode_filter = 1) const;
  HudStats queryHudStats(const std::string& player_name = "Hero", int mode_filter = 1) const;
  OpponentProfile queryOpponentProfile(const std::string& player_name = "Hero", bool showdown_only = true) const;

 private:
  sqlite3* db_ = nullptr;
  QString db_path_;
};

}  // namespace studio
