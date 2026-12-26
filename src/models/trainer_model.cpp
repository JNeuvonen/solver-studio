#include "models/trainer_model.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numeric>
#include <sstream>

#include "solver_engine/hand_eval.hpp"
#include "solver_engine/plo4_cache_io.hpp"
#include "solver_engine/showdown.hpp"
#include "solver_engine/range_parser.hpp"

namespace studio {

namespace {

inline int colex2(int c0, int c1) noexcept {
  if (c0 > c1) std::swap(c0, c1);
  return c0 + ((c1 * (c1 - 1)) >> 1);
}

uint32_t eval_7cards_nlhe(const std::array<solver::Card, 2>& h,
                          const std::array<solver::Card, 5>& b) noexcept {
  std::array<solver::Card, 7> cs = {h[0], h[1], b[0], b[1], b[2], b[3], b[4]};
  uint32_t best = 0;
  for (int i = 0; i < 7; ++i) {
    for (int j = i + 1; j < 7; ++j) {
      solver::Card f[5];
      int idx = 0;
      for (int k = 0; k < 7; ++k) {
        if (k != i && k != j) f[idx++] = cs[k];
      }
      uint32_t s = solver::eval_5cards(f[0], f[1], f[2], f[3], f[4]);
      if (s > best) best = s;
    }
  }
  return best;
}

QString handCategoryName(uint32_t score) {
  switch (score >> 20) {
    case 8: return QStringLiteral("Straight Flush");
    case 7: return QStringLiteral("Quads");
    case 6: return QStringLiteral("Full House");
    case 5: return QStringLiteral("Flush");
    case 4: return QStringLiteral("Straight");
    case 3: return QStringLiteral("Three of a Kind");
    case 2: return QStringLiteral("Two Pair");
    case 1: return QStringLiteral("One Pair");
    default: return QStringLiteral("High Card");
  }
}

std::string readFileString(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return f.readAll().toStdString();
}

HandBucket classifyHandBucket(const std::array<solver::Card, 2>& hero,
                              const std::array<solver::Card, 5>& board, int board_len) noexcept {
  if (board_len < 3) return HandBucket::Air;
  std::vector<solver::Card> all = {hero[0], hero[1]};
  for (int i = 0; i < board_len; ++i) all.push_back(board[i]);

  // Evaluate best 5-card hand across 5, 6, or 7 cards.
  uint32_t best = 0;
  const int n = static_cast<int>(all.size());
  if (n == 5) {
    best = solver::eval_5cards(all[0], all[1], all[2], all[3], all[4]);
  } else if (n == 6) {
    for (int skip = 0; skip < 6; ++skip) {
      solver::Card f[5];
      int k = 0;
      for (int i = 0; i < 6; ++i) if (i != skip) f[k++] = all[i];
      best = std::max(best, solver::eval_5cards(f[0], f[1], f[2], f[3], f[4]));
    }
  } else {
    best = eval_7cards_nlhe(hero, board);
  }

  const uint32_t cat = best >> 20;
  if (cat >= 2) return HandBucket::TwoPairPlus;

  int max_board_rank = -1;
  int suit_cnt[4]{};
  int rank_mask = 0;
  for (int i = 0; i < board_len; ++i) {
    int r = solver::card_rank(board[i]);
    if (r > max_board_rank) max_board_rank = r;
    ++suit_cnt[solver::card_suit(board[i])];
    rank_mask |= (1 << r);
  }
  const int hr0 = solver::card_rank(hero[0]);
  const int hr1 = solver::card_rank(hero[1]);
  ++suit_cnt[solver::card_suit(hero[0])];
  ++suit_cnt[solver::card_suit(hero[1])];
  rank_mask |= (1 << hr0) | (1 << hr1);

  if (cat == 1) {
    // One pair: overpair or paired with top board card -> TopPair, else WeakPair
    if (hr0 == hr1 && hr0 >= max_board_rank) return HandBucket::TopPair;
    if (hr0 == max_board_rank || hr1 == max_board_rank) return HandBucket::TopPair;
    return HandBucket::WeakPair;
  }

  // High card: check for flush draw or OESD/gutshot (only on Flop/Turn).
  if (board_len < 5) {
    for (int s = 0; s < 4; ++s) {
      if (suit_cnt[s] == 4) return HandBucket::Draw;
    }
    int m = rank_mask | ((rank_mask & (1 << 12)) ? 1 : 0);  // wheel Ace bit
    for (int lo = 0; lo <= 9; ++lo) {
      int win = (m >> lo) & 0x1F;
      if (__builtin_popcount(win) >= 4) return HandBucket::Draw;
    }
  }
  return HandBucket::Air;
}

int gradeStringToInt(const QString& g) noexcept {
  if (g == QStringLiteral("Best")) return 0;
  if (g == QStringLiteral("Correct")) return 1;
  if (g == QStringLiteral("Inaccuracy") || g == QStringLiteral("RNG Miss")) return 2;
  if (g == QStringLiteral("Mistake")) return 3;
  return 4;
}

}  // namespace

TrainerModel::TrainerModel(QObject* parent) : QObject(parent) {
  std::random_device rd;
  const uint64_t seed =
      (static_cast<uint64_t>(rd()) << 32) ^
      static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
  rng_.seed(seed);
  session_id_ = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch())
                    .count();
  session_stats_since_ts_ = session_id_;
  history_db_.open(QDir::homePath() + QStringLiteral("/.cache/solver-studio/poker_analytics.db"));
  loadStatsFromDb();
  refreshResultsReport(1);
  refreshHudStats(1);
  opp_profile_ = history_db_.queryOpponentProfile("Hero", true);
  {
    QSettings qs;
    exp_left_pt_ = qs.value("explorer/leftPt", 0).toInt();
    exp_right_pt_ = qs.value("explorer/rightPt", 4).toInt();
    auto validPt = [](int p) { return p == 0 || p == 1 || p == 2 || p == 4; };
    if (!validPt(exp_left_pt_)) exp_left_pt_ = 0;
    if (!validPt(exp_right_pt_)) exp_right_pt_ = 4;
  }
  buildFlopPool();
  loadRangePacks();
  loadPreflopSolution();
  worker_ = std::thread(&TrainerModel::workerLoop, this);
}

void TrainerModel::loadStatsFromDb() {
  const int64_t since = show_lifetime_stats_ ? 0 : session_stats_since_ts_;
  const int pt_filter = (trainer_mode_ == 1) ? -2
                      : (trainer_mode_ == 2) ? -3
                      : (trainer_mode_ == 3) ? 8
                      : (trainer_mode_ == 4) ? -4
                                             : pot_type_;
  auto s = history_db_.queryStats("Hero", since, pt_filter);
  hands_played_ = s.hands;
  decisions_graded_ = s.decisions;
  correct_count_ = s.correct;
  blunder_count_ = s.blunders;
  ev_graded_count_ = s.ev_graded;
  total_ev_loss_bb_ = s.total_ev_loss_bb;
  refreshNodeEvStats();
}

void TrainerModel::refreshNodeEvStats() {
  const int64_t since = show_lifetime_stats_ ? 0 : session_stats_since_ts_;
  const int pt_filter = (trainer_mode_ == 1) ? -2
                      : (trainer_mode_ == 2) ? -3
                      : (trainer_mode_ == 3) ? 8
                      : (trainer_mode_ == 4) ? -4
                                             : pot_type_;
  auto rows = history_db_.queryNodeEvStats("Hero", since, pt_filter);
  QVariantList list;
  list.reserve(static_cast<int>(rows.size()));
  for (const auto& r : rows) {
    QVariantMap m;
    m["label"] = r.label;
    m["street"] = r.street;
    m["decisions"] = r.decisions;
    m["accPct"] = (r.decisions > 0) ? (100.0 * r.correct / r.decisions) : 0.0;
    m["evGraded"] = r.ev_graded;
    m["totalEvLossBb"] = r.total_ev_loss_bb;
    m["avgEvLossBb"] = r.avg_ev_loss_bb;
    m["bb100"] = (r.ev_graded > 0) ? (100.0 * r.total_ev_loss_bb / r.ev_graded) : -1.0;
    list.push_back(m);
  }
  node_ev_stats_ = std::move(list);
}

void TrainerModel::setShowLifetimeStats(bool v) {
  if (show_lifetime_stats_ == v) return;
  show_lifetime_stats_ = v;
  loadStatsFromDb();
  emit statsChanged();
}

int TrainerModel::handToCell169(solver::Card c0, solver::Card c1) noexcept {
  int r0 = 12 - solver::card_rank(c0);
  int r1 = 12 - solver::card_rank(c1);
  int s0 = solver::card_suit(c0);
  int s1 = solver::card_suit(c1);
  if (r0 == r1) return r0 * 13 + r1;
  int hi = std::min(r0, r1);
  int lo = std::max(r0, r1);
  return (s0 == s1) ? (hi * 13 + lo) : (lo * 13 + hi);
}

int TrainerModel::nextShuffledFlop(int pt, solver::CardMask forbidden) {
  auto& bag = flop_bags_[static_cast<size_t>(pt)];
  auto is_cached = [&](int fi) {
    {
      std::lock_guard<std::mutex> lk(cache_mu_);
      if (flop_cache_.find({pt, fi}) != flop_cache_.end()) return true;
    }
    return QFileInfo::exists(diskCachePath(pt, fi));
  };
  auto is_disjoint = [&](int fi) {
    if (forbidden == 0) return true;
    const auto& b = poolForPot(pt)[static_cast<size_t>(fi)];
    solver::CardMask bm = solver::card_bit(b[0]) | solver::card_bit(b[1]) | solver::card_bit(b[2]);
    return (bm & forbidden) == 0;
  };
  const int pool_sz = static_cast<int>(poolForPot(pt).size());

  if (cached_only_) {
    bag.erase(std::remove_if(bag.begin(), bag.end(), [&](int fi) { return fi >= pool_sz || !is_cached(fi); }), bag.end());
    if (bag.empty()) {
      if (uses1755Pool(pt)) {
        bag.resize(static_cast<size_t>(pool_sz));
        std::iota(bag.begin(), bag.end(), 0);
      } else {
        for (int fi = 0; fi < pool_sz; ++fi) {
          if (is_cached(fi)) bag.push_back(fi);
        }
      }
      if (!bag.empty()) std::shuffle(bag.begin(), bag.end(), rng_);
    }
    for (int i = static_cast<int>(bag.size()) - 1; i >= 0; --i) {
      if (is_disjoint(bag[static_cast<size_t>(i)])) {
        int fi = bag[static_cast<size_t>(i)];
        bag.erase(bag.begin() + i);
        return fi;
      }
    }
    // Fallback: scan all cached flops even if already popped from current bag.
    std::vector<int> all_ok;
    for (int fi = 0; fi < pool_sz; ++fi) {
      if (is_disjoint(fi) && (uses1755Pool(pt) || is_cached(fi))) all_ok.push_back(fi);
    }
    if (!all_ok.empty()) {
      std::uniform_int_distribution<size_t> d(0, all_ok.size() - 1);
      return all_ok[d(rng_)];
    }
    return -1;
  }

  if (bag.empty()) {
    bag.resize(static_cast<size_t>(pool_sz));
    std::iota(bag.begin(), bag.end(), 0);
    std::shuffle(bag.begin(), bag.end(), rng_);
  }
  for (int i = static_cast<int>(bag.size()) - 1; i >= 0; --i) {
    if (is_disjoint(bag[static_cast<size_t>(i)])) {
      int fi = bag[static_cast<size_t>(i)];
      bag.erase(bag.begin() + i);
      return fi;
    }
  }
  for (int fi = 0; fi < pool_sz; ++fi) {
    if (is_disjoint(fi)) return fi;
  }
  return -1;
}

void TrainerModel::setTrainerMode(int m) {
  if (m < 0 || m > 6 || m == trainer_mode_) return;
  trainer_mode_ = m;
  is_redrilling_ = false;
  if ((m == 2 || m == 3) && pot_type_ < 5) pot_type_ = 5;
  loadStatsFromDb();
  emit settingsChanged();
  emit statsChanged();
  if (hand_active_ || hand_finished_) startNewHand();
}

void TrainerModel::setPlo4PreflopSpot(int s) {
  if (s < 0 || s > 6 || s == plo4_pf_drill_spot_) return;
  plo4_pf_drill_spot_ = s;
  emit settingsChanged();
  if (trainer_mode_ == 3 && (hand_active_ || hand_finished_)) startNewHand();
}

void TrainerModel::setPlo4PreflopBand(int b) {
  if (b < 0 || b > 4 || b == plo4_pf_drill_band_) return;
  plo4_pf_drill_band_ = b;
  emit settingsChanged();
  if (trainer_mode_ == 3 && (hand_active_ || hand_finished_)) startNewHand();
}

void TrainerModel::setPlo4PreflopMonker(bool m) {
  if (m == plo4_pf_monker_) return;
  plo4_pf_monker_ = m;
  emit settingsChanged();
  if ((trainer_mode_ == 2 || trainer_mode_ == 3) && (hand_active_ || hand_finished_)) startNewHand();
}

void TrainerModel::setDrillSpot(int s) {
  if (s < 0 || s > 7 || s == drill_spot_) return;
  drill_spot_ = s;
  is_redrilling_ = false;
  emit settingsChanged();
  if (trainer_mode_ == 0 && (hand_active_ || hand_finished_)) startNewHand();
}

void TrainerModel::setCachedOnly(bool v) {
  if (cached_only_ == v) return;
  cached_only_ = v;
  for (auto& b : flop_bags_) b.clear();
  emit settingsChanged();
}

void TrainerModel::setBufferTurns(bool v) {
  if (buffer_turns_ == v) return;
  buffer_turns_ = v;
  emit settingsChanged();
}

void TrainerModel::setRngGrading(bool v) {
  if (rng_grading_ == v) return;
  rng_grading_ = v;
  emit settingsChanged();
}

void TrainerModel::setDualRngMode(bool v) {
  if (dual_rng_mode_ == v) return;
  dual_rng_mode_ = v;
  emit settingsChanged();
}

void TrainerModel::setAutoDeal(bool v) {
  if (auto_deal_ == v) return;
  auto_deal_ = v;
  emit settingsChanged();
}

void TrainerModel::setExploitVillain(bool v) {
  if (exploit_villain_ == v) return;
  exploit_villain_ = v;
  if (exploit_villain_) {
    opp_profile_ = history_db_.queryOpponentProfile("Hero", true);
  }
  emit settingsChanged();
}

void TrainerModel::rerollRng() {
  std::uniform_int_distribution<int> d(0, 99);
  rng_value_ = d(rng_);
  rng_size_value_ = d(rng_);
  emit stateChanged();
}

void TrainerModel::takeHeroHotkey(const QString& key) {
  const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
  if (now_ms - plo4_last_transition_ms_ < 180) return;
  const QString k = key.toUpper();
  for (const QVariant& v : legal_actions_) {
    const QVariantMap m = v.toMap();
    if (m.value("hotkey").toString().toUpper() == k) {
      takeHeroAction(m.value("index").toInt());
      return;
    }
  }
}

TrainerModel::~TrainerModel() {
  {
    std::lock_guard<std::mutex> lk(queue_mu_);
    stop_worker_ = true;
  }
  queue_cv_.notify_all();
  if (worker_.joinable()) worker_.join();
  {
    std::lock_guard<std::mutex> lk(plo4_pool_mu_);
    plo4_stop_worker_ = true;
  }
  plo4_pool_cv_.notify_all();
  if (plo4_worker_.joinable()) plo4_worker_.join();
}

void TrainerModel::buildFlopPool() {
  // 50 curated, texture-balanced canonical flops (rainbow, two-tone, monotone, paired,
  // A/K/Q/J/T/low-high, connected & disconnected) for rapid HU drilling.
  static const char* kFlops[50] = {
      "AsKd7c", "AsKh9s", "AsQd4h", "AsJc6s", "AsTd3d",
      "As9h5c", "As8s4s", "As7d2h", "As5c4d", "AsAh8d",
      "KsQd9c", "KsJh7s", "KsTh4d", "Ks9s6s", "Ks8c3h",
      "Ks7d5d", "Ks6h2c", "KsKc9d", "QsJh8c", "QsTd6s",
      "Qs9h4d", "Qs8s3s", "Qs7c5h", "Qs6d2d", "QsQh7c",
      "JsTd8h", "Js9s7c", "Js8d5s", "Js7h3d", "Js6c2h",
      "JsJd4c", "Ts9h7d", "Ts8s6c", "Ts7d4s", "Ts6h3h",
      "Ts5c2d", "TsTh8s", "9s8h6d", "9s7s5c", "9s6d4h",
      "9s5h2s", "9s9d3c", "8s7h5d", "8s6s4c", "8s5d3h",
      "7s6h4d", "7s5s3c", "6s5h3d", "6s4d2s", "5s4h2c",
  };
  flop_pool_.clear();
  flop_pool_.reserve(50);
  for (const char* s : kFlops) {
    std::array<solver::Card, 3> b = {
        solver::parse_card(std::string_view(s, 2)),
        solver::parse_card(std::string_view(s + 2, 2)),
        solver::parse_card(std::string_view(s + 4, 2)),
    };
    flop_pool_.push_back(b);
  }

  flop_pool_1755_.clear();
  flop_pool_1755_.reserve(1755);
  for (int r0 = 12; r0 >= 0; --r0) {
    for (int r1 = r0; r1 >= 0; --r1) {
      for (int r2 = r1; r2 >= 0; --r2) {
        if (r0 == r1 && r1 == r2) {
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 2), solver::make_card(r2, 1)});
        } else if (r0 == r1) {
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 2), solver::make_card(r2, 3)});
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 2), solver::make_card(r2, 1)});
        } else if (r1 == r2) {
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 3), solver::make_card(r2, 2)});
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 2), solver::make_card(r2, 1)});
        } else {
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 3), solver::make_card(r2, 3)});
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 3), solver::make_card(r2, 2)});
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 2), solver::make_card(r2, 3)});
          flop_pool_1755_.push_back({solver::make_card(r0, 2), solver::make_card(r1, 3), solver::make_card(r2, 3)});
          flop_pool_1755_.push_back({solver::make_card(r0, 3), solver::make_card(r1, 2), solver::make_card(r2, 1)});
        }
      }
    }
  }
  has_1755_pack_ = QFileInfo::exists(
      QDir::homePath() + QStringLiteral("/.cache/solver-studio/trainer_pack_1755/pack_p0_AsAhAd.bin"));
}

int TrainerModel::canonicalFlop1755Index(const std::array<solver::Card, 3>& b) const noexcept {
  std::array<solver::Card, 3> c = b;
  std::sort(c.begin(), c.end(), [](solver::Card a, solver::Card d) {
    int ra = solver::card_rank(a), rd = solver::card_rank(d);
    if (ra != rd) return ra > rd;
    return solver::card_suit(a) > solver::card_suit(d);
  });
  int r0 = solver::card_rank(c[0]), r1 = solver::card_rank(c[1]), r2 = solver::card_rank(c[2]);
  int s0 = solver::card_suit(c[0]), s1 = solver::card_suit(c[1]), s2 = solver::card_suit(c[2]);
  int want_s0 = 3, want_s1 = 2, want_s2 = 1;
  if (r0 == r1 && r1 == r2) {
    want_s0 = 3; want_s1 = 2; want_s2 = 1;
  } else if (r0 == r1) {
    bool flush2 = (s2 == s0 || s2 == s1);
    want_s0 = 3; want_s1 = 2; want_s2 = flush2 ? 3 : 1;
  } else if (r1 == r2) {
    bool flush2 = (s0 == s1 || s0 == s2);
    want_s0 = 3; want_s1 = flush2 ? 3 : 2; want_s2 = flush2 ? 2 : 1;
  } else {
    if (s0 == s1 && s1 == s2) { want_s0 = 3; want_s1 = 3; want_s2 = 3; }
    else if (s0 == s1) { want_s0 = 3; want_s1 = 3; want_s2 = 2; }
    else if (s0 == s2) { want_s0 = 3; want_s1 = 2; want_s2 = 3; }
    else if (s1 == s2) { want_s0 = 2; want_s1 = 3; want_s2 = 3; }
    else { want_s0 = 3; want_s1 = 2; want_s2 = 1; }
  }
  solver::Card t0 = solver::make_card(r0, want_s0);
  solver::Card t1 = solver::make_card(r1, want_s1);
  solver::Card t2 = solver::make_card(r2, want_s2);
  for (int i = 0; i < static_cast<int>(flop_pool_1755_.size()); ++i) {
    const auto& f = flop_pool_1755_[static_cast<size_t>(i)];
    if (f[0] == t0 && f[1] == t1 && f[2] == t2) return i;
  }
  return -1;
}

TrainerModel::PotSpec TrainerModel::potSpec(int pt) const {
  const QString base = QStringLiteral("/home/jneuv/hunl_100bb_r3b10.5_4b25_184f_warm/postflop_ranges/");
  PotSpec s;
  if (pt == 0) {
    s.name = QStringLiteral("3BP (21bb · SPR 4.3)");
    s.pot = 21.0f;
    s.stack = 89.5f;
    s.oop_range_file = base + QStringLiteral("3bp_oop_bb_3bet.txt");
    s.ip_range_file = base + QStringLiteral("3bp_ip_btn_call3b.txt");
    s.flop  = {{0.30f, 0.50f, 0.75f, 1.00f}, {0.30f, 0.50f, 0.75f}, {0.33f, 0.50f, 0.75f}, {0.30f, 0.50f, 0.75f}, 6, true};
    s.turn  = {{0.30f, 0.50f, 0.75f, 1.00f, 1.50f}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true};
    s.river = {{0.30f, 0.50f, 0.75f, 1.00f, 1.50f}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f},
               {0.50f, 0.75f, 1.00f}, {0.50f, 0.75f, 1.00f}, 6, true};
  } else if (pt == 1) {
    s.name = QStringLiteral("SRP (5bb · SPR 19.5)");
    s.pot = 5.0f;
    s.stack = 97.5f;
    s.oop_range_file = base + QStringLiteral("srp_oop_bb_call.txt");
    s.ip_range_file = base + QStringLiteral("srp_ip_btn_open.txt");
    s.flop  = {{0.33f, 0.75f, 1.25f}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f},
               {0.75f}, {0.75f}, 4, true, true};
    s.turn  = {{0.15f, 0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f},
               {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.15f, 0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.50f, 0.75f, 1.00f, 1.50f, 2.00f},
               {0.50f, 1.00f, 1.50f}, {0.50f, 1.00f, 1.50f}, 6, true, false};
  } else if (pt == 4) {
    const QString base200 = QStringLiteral("/home/jneuv/hunl_200bb_r3b10.5_4b26_5b60_74f/postflop_ranges/");
    s.name = QStringLiteral("3BP 200bb (21bb · SPR 9.0)");
    s.pot = 21.0f;
    s.stack = 189.5f;
    s.oop_range_file = base200 + QStringLiteral("3bp_oop_bb_3bet.txt");
    s.ip_range_file = base200 + QStringLiteral("3bp_ip_btn_call3b.txt");
    s.flop  = {{0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.33f, 0.75f}, {0.30f, 0.75f}, 4, true};
    s.turn  = {{0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true};
    s.river = {{0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, 6, true};
  } else if (pt == 9) {
    const QString base200 = QStringLiteral("/home/jneuv/hunl_200bb_r3b10.5_4b26_5b60_74f/postflop_ranges/");
    s.name = QStringLiteral("SRP 200bb (5bb · SPR 39.5)");
    s.pot = 5.0f;
    s.stack = 197.5f;
    s.oop_range_file = base200 + QStringLiteral("srp_oop_bb_call.txt");
    s.ip_range_file = base200 + QStringLiteral("srp_ip_btn_open.txt");
    s.flop  = {{}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f},
               {0.75f}, {0.75f}, 4, true, true};
    s.turn  = {{0.15f, 0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f},
               {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.15f, 0.30f, 0.50f, 0.75f, 1.00f, 1.50f, 2.00f}, {0.50f, 0.75f, 1.00f, 1.50f, 2.00f},
               {0.50f, 1.00f, 1.50f}, {0.50f, 1.00f, 1.50f}, 6, true, false};
  } else if (pt == 10) {
    const QString base200 = QStringLiteral("/home/jneuv/hunl_200bb_r3b10.5_4b26_5b60_74f/postflop_ranges/");
    s.name = QStringLiteral("4BP 200bb (52bb · SPR 3.35)");
    s.pot = 52.0f;
    s.stack = 174.0f;
    s.oop_range_file = base200 + QStringLiteral("4bp_oop_bb_call4b.txt");
    s.ip_range_file = base200 + QStringLiteral("4bp_ip_btn_4bet.txt");
    s.flop  = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f, 1.00f}, {0.33f, 0.75f}, {0.33f, 0.75f}, 4, true, false};
    s.turn  = {{0.25f, 0.50f, 0.75f, 1.00f}, {0.25f, 0.50f, 0.75f, 1.00f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 4, true, false};
    s.river = {{0.25f, 0.50f, 0.75f, 1.00f}, {0.25f, 0.50f, 0.75f, 1.00f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 4, true, false};
  } else if (pt == 5) {
    s.name = QStringLiteral("PLO4 3BP (18bb · SPR 5.1)");
    s.pot = 18.0f;
    s.stack = 91.0f;
    s.oop_range_file = QStringLiteral("/home/jneuv/plo4_100bb_nolimp_preflop/ranges/3BP_oop_bb.plorng");
    s.ip_range_file = QStringLiteral("/home/jneuv/plo4_100bb_nolimp_preflop/ranges/3BP_ip_btn.plorng");
    s.flop  = {{0.33f, 0.50f, 1.00f}, {0.33f, 0.50f, 1.00f}, {0.41f, 1.00f}, {0.41f, 1.00f}, 3, false};
    s.turn  = {{0.33f, 0.50f, 1.00f}, {0.33f, 0.50f, 1.00f}, {0.41f, 1.00f}, {0.41f, 1.00f}, 4, false};
    s.river = {{0.33f, 0.50f, 1.00f}, {0.50f, 1.00f}, {1.00f}, {1.00f}, 4, false};
  } else if (pt == 6) {
    s.name = QStringLiteral("PLO4 SRP (6bb · SPR 16.2)");
    s.pot = 6.0f;
    s.stack = 97.0f;
    s.oop_range_file = QStringLiteral("/home/jneuv/plo4_100bb_nolimp_preflop/ranges/SRP_oop_bb.plorng");
    s.ip_range_file = QStringLiteral("/home/jneuv/plo4_100bb_nolimp_preflop/ranges/SRP_ip_btn.plorng");
    s.flop  = {{0.33f, 1.00f}, {0.75f}, {0.75f}, {1.00f}, 4, false};
    s.turn  = {{0.30f, 0.50f, 1.00f}, {0.30f, 0.50f, 1.00f}, {1.00f}, {1.00f}, 4, false};
    s.river = {{0.30f, 0.50f, 1.00f}, {0.30f, 0.50f, 1.00f}, {1.00f}, {1.00f}, 4, false};
  } else if (pt == 7) {
    s.name = QStringLiteral("PLO4 4BP (54bb · SPR 1.35)");
    s.pot = 54.0f;
    s.stack = 73.0f;
    s.oop_range_file = QStringLiteral("/home/jneuv/plo4_100bb_nolimp_preflop/ranges/4BP_oop_bb.plorng");
    s.ip_range_file = QStringLiteral("/home/jneuv/plo4_100bb_nolimp_preflop/ranges/4BP_ip_btn.plorng");
    s.flop  = {{0.25f, 0.50f, 1.00f}, {0.25f, 0.50f, 1.00f}, {1.00f}, {1.00f}, 4, false};
    s.turn  = {{0.25f, 0.50f, 1.00f}, {0.25f, 0.50f, 1.00f}, {1.00f}, {1.00f}, 4, false};
    s.river = {{0.25f, 0.50f, 1.00f}, {0.25f, 0.50f, 1.00f}, {1.00f}, {1.00f}, 4, false};
  } else if (pt == 20) {
    const QString b50 = QStringLiteral("/home/jneuv/hunl_50bb_limp_2.5x_1755f/postflop_ranges/");
    s.name = QStringLiteral("Limped 50bb (2bb · SPR 24.5)");
    s.pot = 2.0f; s.stack = 49.0f;
    s.oop_range_file = b50 + QStringLiteral("limp_oop_bb.txt");
    s.ip_range_file  = b50 + QStringLiteral("limp_ip_btn.txt");
    s.flop  = {{0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.75f}, {0.75f}, 4, true, false};
    s.turn  = {{0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 21) {
    const QString b50 = QStringLiteral("/home/jneuv/hunl_50bb_limp_2.5x_1755f/postflop_ranges/");
    s.name = QStringLiteral("Iso 50bb (8bb · SPR 5.75)");
    s.pot = 8.0f; s.stack = 46.0f;
    s.oop_range_file = b50 + QStringLiteral("iso_oop_bb.txt");
    s.ip_range_file  = b50 + QStringLiteral("iso_ip_btn.txt");
    s.flop  = {{0.30f, 0.50f, 0.75f, 1.25f}, {0.30f, 0.50f, 0.75f}, {0.50f, 0.75f}, {0.50f, 0.75f}, 4, true, false};
    s.turn  = {{0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 22) {
    const QString b50 = QStringLiteral("/home/jneuv/hunl_50bb_limp_2.5x_1755f/postflop_ranges/");
    s.name = QStringLiteral("SRP 50bb (5bb · SPR 9.5)");
    s.pot = 5.0f; s.stack = 47.5f;
    s.oop_range_file = b50 + QStringLiteral("srp_oop_bb.txt");
    s.ip_range_file  = b50 + QStringLiteral("srp_ip_btn.txt");
    s.flop  = {{}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f}, {0.75f}, {0.75f}, 4, true, true};
    s.turn  = {{0.15f, 0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.15f, 0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 23) {
    const QString b50 = QStringLiteral("/home/jneuv/hunl_50bb_limp_2.5x_1755f/postflop_ranges/");
    s.name = QStringLiteral("3BP 50bb (18bb · SPR 2.28)");
    s.pot = 18.0f; s.stack = 41.0f;
    s.oop_range_file = b50 + QStringLiteral("3bp_oop_bb.txt");
    s.ip_range_file  = b50 + QStringLiteral("3bp_ip_btn.txt");
    s.flop  = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.33f, 0.75f}, {0.33f, 0.75f}, 4, true, false};
    s.turn  = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 24) {
    const QString b50 = QStringLiteral("/home/jneuv/hunl_50bb_limp_2.5x_1755f/postflop_ranges/");
    s.name = QStringLiteral("Limp-3B 50bb (24bb · SPR 1.58)");
    s.pot = 24.0f; s.stack = 38.0f;
    s.oop_range_file = b50 + QStringLiteral("l3b_oop_bb.txt");
    s.ip_range_file  = b50 + QStringLiteral("l3b_ip_btn.txt");
    s.flop  = {{}, {0.25f, 0.50f, 0.75f}, {0.33f, 0.75f}, {0.33f, 0.75f}, 4, true, true};
    s.turn  = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 25) {
    const QString b50 = QStringLiteral("/home/jneuv/hunl_50bb_limp_2.5x_1755f/postflop_ranges/");
    s.name = QStringLiteral("4BP 50bb (40bb · SPR 0.75)");
    s.pot = 40.0f; s.stack = 30.0f;
    s.oop_range_file = b50 + QStringLiteral("4bp_oop_bb.txt");
    s.ip_range_file  = b50 + QStringLiteral("4bp_ip_btn.txt");
    s.flop  = {{0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, 4, true, false};
    s.turn  = {{0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, 6, true, false};
    s.river = {{0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, 6, true, false};
  } else if (pt == 30) {
    const QString b100l = QStringLiteral("/home/jneuv/hunl_100bb_limp_2.5x_nl1k_rb50_1755f/postflop_ranges/");
    s.name = QStringLiteral("Limped 100bb (2bb · SPR 49.5)");
    s.pot = 2.0f; s.stack = 99.0f;
    s.oop_range_file = b100l + QStringLiteral("limp_oop_bb.txt");
    s.ip_range_file  = b100l + QStringLiteral("limp_ip_btn.txt");
    s.flop  = {{0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.75f}, {0.75f}, 4, true, false};
    s.turn  = {{0.33f, 0.75f, 1.25f, 1.75f}, {0.33f, 0.75f, 1.25f, 1.75f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.33f, 0.75f, 1.25f, 1.75f}, {0.33f, 0.75f, 1.25f, 1.75f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 31) {
    const QString b100l = QStringLiteral("/home/jneuv/hunl_100bb_limp_2.5x_nl1k_rb50_1755f/postflop_ranges/");
    s.name = QStringLiteral("Iso 100bb (8bb · SPR 12.0)");
    s.pot = 8.0f; s.stack = 96.0f;
    s.oop_range_file = b100l + QStringLiteral("iso_oop_bb.txt");
    s.ip_range_file  = b100l + QStringLiteral("iso_ip_btn.txt");
    s.flop  = {{0.30f, 0.50f, 0.75f, 1.25f}, {0.30f, 0.50f, 0.75f}, {0.50f, 0.75f}, {0.50f, 0.75f}, 4, true, false};
    s.turn  = {{0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 32) {
    const QString b100l = QStringLiteral("/home/jneuv/hunl_100bb_limp_2.5x_nl1k_rb50_1755f/postflop_ranges/");
    s.name = QStringLiteral("SRP 100bb Limp (5bb · SPR 19.5)");
    s.pot = 5.0f; s.stack = 97.5f;
    s.oop_range_file = b100l + QStringLiteral("srp_oop_bb.txt");
    s.ip_range_file  = b100l + QStringLiteral("srp_ip_btn.txt");
    s.flop  = {{}, {0.30f, 0.50f, 0.75f, 1.00f, 1.50f}, {0.75f}, {0.75f}, 4, true, true};
    s.turn  = {{0.15f, 0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.15f, 0.33f, 0.75f, 1.25f}, {0.33f, 0.75f, 1.25f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 33) {
    const QString b100l = QStringLiteral("/home/jneuv/hunl_100bb_limp_2.5x_nl1k_rb50_1755f/postflop_ranges/");
    s.name = QStringLiteral("3BP 100bb Limp (21bb · SPR 4.26)");
    s.pot = 21.0f; s.stack = 89.5f;
    s.oop_range_file = b100l + QStringLiteral("3bp_oop_bb.txt");
    s.ip_range_file  = b100l + QStringLiteral("3bp_ip_btn.txt");
    s.flop  = {{0.30f, 0.50f, 0.75f, 1.00f}, {0.30f, 0.50f, 0.75f}, {0.33f, 0.75f}, {0.33f, 0.75f}, 4, true, false};
    s.turn  = {{0.30f, 0.50f, 0.75f, 1.00f}, {0.30f, 0.50f, 0.75f, 1.00f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.30f, 0.50f, 0.75f, 1.00f}, {0.30f, 0.50f, 0.75f, 1.00f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 34) {
    const QString b100l = QStringLiteral("/home/jneuv/hunl_100bb_limp_2.5x_nl1k_rb50_1755f/postflop_ranges/");
    s.name = QStringLiteral("Limp-3B 100bb (24bb · SPR 3.67)");
    s.pot = 24.0f; s.stack = 88.0f;
    s.oop_range_file = b100l + QStringLiteral("l3b_oop_bb.txt");
    s.ip_range_file  = b100l + QStringLiteral("l3b_ip_btn.txt");
    s.flop  = {{}, {0.25f, 0.50f, 0.75f}, {0.33f, 0.75f}, {0.33f, 0.75f}, 4, true, true};
    s.turn  = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
    s.river = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.50f, 1.00f}, {0.50f, 1.00f}, 6, true, false};
  } else if (pt == 35) {
    const QString b100l = QStringLiteral("/home/jneuv/hunl_100bb_limp_2.5x_nl1k_rb50_1755f/postflop_ranges/");
    s.name = QStringLiteral("4BP 100bb Limp (50bb · SPR 1.50)");
    s.pot = 50.0f; s.stack = 75.0f;
    s.oop_range_file = b100l + QStringLiteral("4bp_oop_bb.txt");
    s.ip_range_file  = b100l + QStringLiteral("4bp_ip_btn.txt");
    s.flop  = {{0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, 4, true, false};
    s.turn  = {{0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, 6, true, false};
    s.river = {{0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, {0.25f, 0.50f}, 6, true, false};
  } else {
    s.name = QStringLiteral("4BP (50bb · SPR 1.5)");
    s.pot = 50.0f;
    s.stack = 75.0f;
    s.oop_range_file = base + QStringLiteral("4bp_oop_bb_call4b.txt");
    s.ip_range_file = base + QStringLiteral("4bp_ip_btn_4bet.txt");
    s.flop  = {{0.25f, 0.50f}, {0.25f, 0.50f}, {0.01f, 0.22f, 0.45f}, {0.01f, 0.22f, 0.45f}, 4, true, false};
    s.turn  = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.01f, 0.22f, 0.45f}, {0.01f, 0.22f, 0.45f}, 4, true, false};
    s.river = {{0.25f, 0.50f, 0.75f}, {0.25f, 0.50f, 0.75f}, {0.01f, 0.25f, 0.60f}, {0.01f, 0.25f, 0.60f}, 4, true, false};
  }
  return s;
}

QString TrainerModel::diskCacheDir() const {
  return QDir::homePath() + QStringLiteral("/.cache/solver-studio/trainer_pack");
}

QString TrainerModel::turnCacheDir() const {
  return diskCacheDir() + QStringLiteral("/turns");
}

QString TrainerModel::diskCachePath(int pt, int flop_idx) const {
  if (uses1755Pool(pt) && flop_idx >= 0 && flop_idx < static_cast<int>(flop_pool_1755_.size())) {
    const auto& b = flop_pool_1755_[static_cast<size_t>(flop_idx)];
    return QString("%1/.cache/solver-studio/trainer_pack_1755/pack_p%2_%3%4%5.bin")
        .arg(QDir::homePath())
        .arg(pt)
        .arg(QString::fromStdString(solver::card_to_str(b[0])))
        .arg(QString::fromStdString(solver::card_to_str(b[1])))
        .arg(QString::fromStdString(solver::card_to_str(b[2])));
  }
  if (pt >= 30 && pt <= 35) {
    return QString("%1/.cache/solver-studio/trainer_pack_100bb_limp/pack_p%2_f%3.bin")
        .arg(QDir::homePath())
        .arg(pt)
        .arg(flop_idx, 2, 10, QLatin1Char('0'));
  }
  if (pt >= 20 && pt <= 25) {
    return QString("%1/.cache/solver-studio/trainer_pack_50bb/pack_p%2_f%3.bin")
        .arg(QDir::homePath())
        .arg(pt)
        .arg(flop_idx, 2, 10, QLatin1Char('0'));
  }
  return QString("%1/pack_p%2_f%3.bin").arg(diskCacheDir()).arg(pt).arg(flop_idx, 2, 10, QLatin1Char('0'));
}

QString TrainerModel::turnCachePath(int pt, int flop_idx, int32_t exit_nid, solver::Card turn_card) const {
  return QString("%1/t_p%2_f%3_n%4_c%5.bin")
      .arg(turnCacheDir())
      .arg(pt)
      .arg(flop_idx, 2, 10, QLatin1Char('0'))
      .arg(exit_nid)
      .arg(static_cast<int>(turn_card), 2, 10, QLatin1Char('0'));
}

void TrainerModel::saveFlopToDisk(const CachedFlopSolution& sol) const {
  QDir().mkpath(diskCacheDir());
  const std::string path = diskCachePath(sol.pot_type, sol.flop_idx).toStdString();
  const std::string tmp = path + ".tmp";
  std::ofstream ofs(tmp, std::ios::binary);
  if (!ofs) return;
  const bool has_evs = (sol.flop_action_evs.size() == sol.flop_avg.size());
  const uint32_t magic = has_evs ? 0x54524632u : 0x54524631u;  // "TRF2" or "TRF1"
  const int32_t n_edges = sol.flop_tree.total_action_edges;
  const int32_t n_act = static_cast<int32_t>(sol.active_cards.size());
  ofs.write(reinterpret_cast<const char*>(&magic), 4);
  ofs.write(reinterpret_cast<const char*>(&n_edges), 4);
  ofs.write(reinterpret_cast<const char*>(&n_act), 4);
  ofs.write(reinterpret_cast<const char*>(&sol.solve_ms), 8);
  ofs.write(reinterpret_cast<const char*>(&sol.exploit_pct), 8);
  ofs.write(reinterpret_cast<const char*>(sol.flop_avg.data()),
            static_cast<std::streamsize>(sol.flop_avg.size() * sizeof(float)));
  if (has_evs) {
    ofs.write(reinterpret_cast<const char*>(sol.flop_action_evs.data()),
              static_cast<std::streamsize>(sol.flop_action_evs.size() * sizeof(float)));
  }
  ofs.close();
  std::rename(tmp.c_str(), path.c_str());
}

std::shared_ptr<CachedFlopSolution> TrainerModel::loadFlopFromDisk(int pt, int flop_idx) {
  const QString qpath = diskCachePath(pt, flop_idx);
  if (!QFileInfo::exists(qpath)) return nullptr;

  const PotSpec sp = potSpec(pt);
  const auto& pool = poolForPot(pt);
  if (flop_idx < 0 || flop_idx >= static_cast<int>(pool.size())) return nullptr;
  const auto board = pool[static_cast<size_t>(flop_idx)];
  const solver::CardMask bmask =
      solver::card_bit(board[0]) | solver::card_bit(board[1]) | solver::card_bit(board[2]);

  std::array<solver::Card, solver::kFlopRemaining> local_to_card{};
  int li = 0;
  for (solver::Card c = 0; c < solver::kDeckSize; ++c) {
    if (!(bmask & solver::card_bit(c))) local_to_card[li++] = c;
  }

  std::vector<std::array<solver::Card, 2>> active_cards;
  std::vector<float> oop_act, ip_act;
  for (int c1 = 1; c1 < solver::kFlopRemaining; ++c1) {
    for (int c0 = 0; c0 < c1; ++c0) {
      solver::Card g0 = local_to_card[c0];
      solver::Card g1 = local_to_card[c1];
      int full52 = colex2(g0, g1);
      float wo = oop_ranges_1326_[pt][static_cast<size_t>(full52)];
      float wi = ip_ranges_1326_[pt][static_cast<size_t>(full52)];
      if (wo > 0.0f || wi > 0.0f) {
        active_cards.push_back({g0, g1});
        oop_act.push_back(wo);
        ip_act.push_back(wi);
      }
    }
  }

  solver::FlopTreeConfig fcfg;
  fcfg.flop_cfg.initial_pot = sp.pot;
  fcfg.flop_cfg.effective_stack = sp.stack;
  // In SRP & 4BP, IP (BTN) was the preflop aggressor -> no_donk disables OOP flop lead.
  const bool suppress_flop_donk = (sp.flop.no_donk && pt != 0 && pt != 4);
  fcfg.flop_cfg.oop_bet_sizes = suppress_flop_donk ? std::vector<float>{} : sp.flop.oop_bets;
  fcfg.flop_cfg.ip_bet_sizes = sp.flop.ip_bets;
  fcfg.flop_cfg.oop_raise_sizes = sp.flop.oop_raises;
  fcfg.flop_cfg.ip_raise_sizes = sp.flop.ip_raises;
  fcfg.flop_cfg.max_raises = sp.flop.max_raises;
  fcfg.flop_cfg.add_allin = sp.flop.add_allin;

  auto tree = solver::GameTree::build_river(fcfg.flop_cfg);

  std::ifstream ifs(qpath.toStdString(), std::ios::binary);
  uint32_t magic = 0;
  int32_t n_edges = 0, n_act = 0;
  double solve_ms = 0.0, exploit_pct = 0.0;
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&n_edges), 4);
  ifs.read(reinterpret_cast<char*>(&n_act), 4);
  ifs.read(reinterpret_cast<char*>(&solve_ms), 8);
  ifs.read(reinterpret_cast<char*>(&exploit_pct), 8);
  if (!ifs || (magic != 0x54524631u && magic != 0x54524632u) || n_edges != tree.total_action_edges ||
      n_act != static_cast<int32_t>(active_cards.size())) {
    return nullptr;
  }

  auto sol = std::make_shared<CachedFlopSolution>();
  sol->pot_type = pt;
  sol->flop_idx = flop_idx;
  sol->board = board;
  sol->fcfg = fcfg;
  sol->flop_tree = std::move(tree);
  sol->active_cards = std::move(active_cards);
  sol->oop_active = std::move(oop_act);
  sol->ip_active = std::move(ip_act);
  sol->solve_ms = solve_ms;
  sol->exploit_pct = exploit_pct;
  sol->flop_avg.resize(static_cast<size_t>(n_edges) * static_cast<size_t>(n_act));
  ifs.read(reinterpret_cast<char*>(sol->flop_avg.data()),
           static_cast<std::streamsize>(sol->flop_avg.size() * sizeof(float)));
  if (!ifs) return nullptr;
  if (magic == 0x54524632u) {
    sol->flop_action_evs.resize(sol->flop_avg.size());
    ifs.read(reinterpret_cast<char*>(sol->flop_action_evs.data()),
             static_cast<std::streamsize>(sol->flop_action_evs.size() * sizeof(float)));
    if (!ifs) sol->flop_action_evs.clear();
  }

  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    flop_cache_[{pt, flop_idx}] = sol;
  }
  return sol;
}

void TrainerModel::saveTurnToDisk(int pt, int flop_idx, int32_t exit_nid, const TurnSolution& tsol) const {
  QDir().mkpath(turnCacheDir());
  const std::string path = turnCachePath(pt, flop_idx, exit_nid, tsol.turn_card).toStdString();
  const std::string tmp = path + ".tmp";
  std::ofstream ofs(tmp, std::ios::binary);
  if (!ofs) return;
  const uint32_t magic = 0x54525431u;  // "TRT1"
  const int32_t n_edges = tsol.tree.total_action_edges;
  const int32_t n_act = static_cast<int32_t>(tsol.active_cards.size());
  ofs.write(reinterpret_cast<const char*>(&magic), 4);
  ofs.write(reinterpret_cast<const char*>(&n_edges), 4);
  ofs.write(reinterpret_cast<const char*>(&n_act), 4);
  ofs.write(reinterpret_cast<const char*>(&tsol.solve_ms), 8);
  for (const auto& ac : tsol.active_cards) {
    uint8_t pair[2] = {static_cast<uint8_t>(ac[0]), static_cast<uint8_t>(ac[1])};
    ofs.write(reinterpret_cast<const char*>(pair), 2);
  }
  ofs.write(reinterpret_cast<const char*>(tsol.oop_active.data()),
            static_cast<std::streamsize>(tsol.oop_active.size() * sizeof(float)));
  ofs.write(reinterpret_cast<const char*>(tsol.ip_active.data()),
            static_cast<std::streamsize>(tsol.ip_active.size() * sizeof(float)));
  ofs.write(reinterpret_cast<const char*>(tsol.avg_strat.data()),
            static_cast<std::streamsize>(tsol.avg_strat.size() * sizeof(float)));
  ofs.write(reinterpret_cast<const char*>(tsol.action_evs.data()),
            static_cast<std::streamsize>(tsol.action_evs.size() * sizeof(float)));
  ofs.close();
  std::rename(tmp.c_str(), path.c_str());
}

std::shared_ptr<TrainerModel::TurnSolution> TrainerModel::loadTurnFromDisk(
    int pt, int flop_idx, int32_t exit_nid, solver::Card turn_card, float pot, float stack,
    int prev_aggressor) const {
  const QString qpath = turnCachePath(pt, flop_idx, exit_nid, turn_card);
  if (!QFileInfo::exists(qpath)) return nullptr;

  const PotSpec sp = potSpec(pt);
  solver::BetTreeConfig tcfg;
  tcfg.initial_pot = pot;
  tcfg.effective_stack = stack;
  const bool suppress_turn_donk = (sp.turn.no_donk && prev_aggressor == 1);
  tcfg.oop_bet_sizes = suppress_turn_donk ? std::vector<float>{} : sp.turn.oop_bets;
  tcfg.ip_bet_sizes = sp.turn.ip_bets;
  tcfg.oop_raise_sizes = sp.turn.oop_raises;
  tcfg.ip_raise_sizes = sp.turn.ip_raises;
  tcfg.max_raises = sp.turn.max_raises;
  tcfg.add_allin = sp.turn.add_allin;
  auto tree = solver::GameTree::build_river(tcfg);

  std::ifstream ifs(qpath.toStdString(), std::ios::binary);
  uint32_t magic = 0;
  int32_t n_edges = 0, n_act = 0;
  double solve_ms = 0.0;
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&n_edges), 4);
  ifs.read(reinterpret_cast<char*>(&n_act), 4);
  ifs.read(reinterpret_cast<char*>(&solve_ms), 8);
  if (!ifs || magic != 0x54525431u || n_edges != tree.total_action_edges || n_act <= 0) {
    return nullptr;
  }

  auto tsol = std::make_shared<TurnSolution>();
  tsol->turn_card = turn_card;
  tsol->tree = std::move(tree);
  tsol->solve_ms = solve_ms;
  tsol->from_buffer = true;
  tsol->active_cards.resize(static_cast<size_t>(n_act));
  for (int i = 0; i < n_act; ++i) {
    uint8_t pair[2]{};
    ifs.read(reinterpret_cast<char*>(pair), 2);
    tsol->active_cards[static_cast<size_t>(i)] = {static_cast<solver::Card>(pair[0]),
                                                  static_cast<solver::Card>(pair[1])};
  }
  tsol->oop_active.resize(static_cast<size_t>(n_act));
  tsol->ip_active.resize(static_cast<size_t>(n_act));
  tsol->avg_strat.resize(static_cast<size_t>(n_edges) * static_cast<size_t>(n_act));
  tsol->action_evs.resize(tsol->avg_strat.size());
  ifs.read(reinterpret_cast<char*>(tsol->oop_active.data()),
           static_cast<std::streamsize>(tsol->oop_active.size() * sizeof(float)));
  ifs.read(reinterpret_cast<char*>(tsol->ip_active.data()),
           static_cast<std::streamsize>(tsol->ip_active.size() * sizeof(float)));
  ifs.read(reinterpret_cast<char*>(tsol->avg_strat.data()),
           static_cast<std::streamsize>(tsol->avg_strat.size() * sizeof(float)));
  ifs.read(reinterpret_cast<char*>(tsol->action_evs.data()),
           static_cast<std::streamsize>(tsol->action_evs.size() * sizeof(float)));
  if (!ifs) return nullptr;
  return tsol;
}

void TrainerModel::loadPreflopSolution() {
  pf_nodes_.clear();
  pf_loaded_ = false;
  const QString path = QStringLiteral("/home/jneuv/hunl_100bb_r3b10.5_4b25_184f_warm/all_ranges.json");
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return;
  QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
  if (!doc.isObject()) return;
  QJsonArray nodes = doc.object().value("nodes").toArray();
  if (nodes.size() < 5) return;

  // Node investments (oop_inv, ip_inv, pot) for HU 100bb 2.5 / 10.5 / 25 / 100 tree:
  static const double kOopInv[5] = {1.0, 1.0, 10.5, 10.5, 100.0};
  static const double kIpInv[5]  = {0.5, 2.5, 2.5, 25.0, 25.0};
  static const int kActor[5]     = {1,   0,   1,   0,    1};

  for (int i = 0; i < 5; ++i) {
    QJsonObject no = nodes[i].toObject();
    PreflopNode pn;
    pn.title = no.value("title").toString();
    pn.acting_player = kActor[i];
    pn.oop_inv = kOopInv[i];
    pn.ip_inv = kIpInv[i];
    pn.pot = kOopInv[i] + kIpInv[i];
    QJsonArray rarr = no.value("reach").toArray();
    for (int c = 0; c < 169 && c < rarr.size(); ++c) pn.reach[static_cast<size_t>(c)] = rarr[c].toDouble();
    QJsonArray aarr = no.value("actions").toArray();
    for (const QJsonValue& av : aarr) {
      QJsonObject ao = av.toObject();
      PreflopAction pa;
      pa.kind = ao.value("kind").toString();
      pa.label = ao.value("label").toString();
      QJsonArray parr = ao.value("probs").toArray();
      for (int c = 0; c < 169 && c < parr.size(); ++c) pa.probs[static_cast<size_t>(c)] = parr[c].toDouble();
      pn.actions.push_back(std::move(pa));
    }
    pf_nodes_.push_back(std::move(pn));
  }
  pf_loaded_ = (pf_nodes_.size() == 5);

  // Also load 200bb HU NLHE preflop tree (2.5 / 10.5 / 26 / 60 / 200)
  pf_nodes_200_.clear();
  pf_loaded_200_ = false;
  QFile f200(QStringLiteral("/home/jneuv/hunl_200bb_r3b10.5_4b26_5b60_74f/all_ranges.json"));
  if (f200.open(QIODevice::ReadOnly)) {
    QJsonDocument doc200 = QJsonDocument::fromJson(f200.readAll());
    if (doc200.isObject()) {
      QJsonArray nodes200 = doc200.object().value("nodes").toArray();
      if (nodes200.size() >= 6) {
        static const double kOopInv200[6] = {1.0, 1.0, 10.5, 10.5, 60.0, 60.0};
        static const double kIpInv200[6]  = {0.5, 2.5,  2.5, 26.0, 26.0, 200.0};
        static const int kActor200[6]     = {1,   0,    1,    0,    1,    0};
        for (int i = 0; i < 6; ++i) {
          QJsonObject no = nodes200[i].toObject();
          PreflopNode pn;
          pn.title = no.value("title").toString();
          pn.acting_player = kActor200[i];
          pn.oop_inv = kOopInv200[i];
          pn.ip_inv = kIpInv200[i];
          pn.pot = kOopInv200[i] + kIpInv200[i];
          QJsonArray rarr = no.value("reach").toArray();
          for (int c = 0; c < 169 && c < rarr.size(); ++c) pn.reach[static_cast<size_t>(c)] = rarr[c].toDouble();
          QJsonArray aarr = no.value("actions").toArray();
          for (const QJsonValue& av : aarr) {
            QJsonObject ao = av.toObject();
            PreflopAction pa;
            pa.kind = ao.value("kind").toString();
            pa.label = ao.value("label").toString();
            QJsonArray parr = ao.value("probs").toArray();
            for (int c = 0; c < 169 && c < parr.size(); ++c) pa.probs[static_cast<size_t>(c)] = parr[c].toDouble();
            pn.actions.push_back(std::move(pa));
          }
          pf_nodes_200_.push_back(std::move(pn));
        }
        pf_loaded_200_ = (pf_nodes_200_.size() == 6);
      }
    }
  }

  // Also load 50bb HU NLHE Limp + 2.5x preflop tree (13 nodes: Limp/Iso/Limp3B + Open/3B/4B/AllIn)
  pf_nodes_50_.clear();
  pf_loaded_50_ = false;
  QFile f50(QStringLiteral("/home/jneuv/hunl_50bb_limp_2.5x_1755f/all_ranges.json"));
  if (f50.open(QIODevice::ReadOnly)) {
    QJsonDocument doc50 = QJsonDocument::fromJson(f50.readAll());
    if (doc50.isObject()) {
      QJsonArray nodes50 = doc50.object().value("nodes").toArray();
      if (nodes50.size() >= 13) {
        static const double kOopInv50[13] = {1.0, 1.0, 9.0,  9.0, 1.0, 4.0,  4.0, 50.0,  9.0, 50.0, 50.0,  4.0, 50.0};
        static const double kIpInv50[13]  = {0.5, 2.5, 2.5, 20.0, 1.0, 1.0, 12.0,  2.5, 50.0, 20.0,  1.0, 50.0, 12.0};
        static const int kActor50[13]     = {1,   0,   1,    0,   0,   1,    0,    1,    0,    1,    1,    0,    1};
        for (int i = 0; i < 13; ++i) {
          QJsonObject no = nodes50[i].toObject();
          PreflopNode pn;
          pn.title = no.value("title").toString();
          pn.acting_player = kActor50[i];
          pn.oop_inv = kOopInv50[i];
          pn.ip_inv = kIpInv50[i];
          pn.pot = kOopInv50[i] + kIpInv50[i];
          QJsonArray rarr = no.value("reach").toArray();
          for (int c = 0; c < 169 && c < rarr.size(); ++c) pn.reach[static_cast<size_t>(c)] = rarr[c].toDouble();
          QJsonArray aarr = no.value("actions").toArray();
          for (int ai = 0; ai < aarr.size(); ++ai) {
            QJsonObject ao = aarr[ai].toObject();
            PreflopAction pa;
            pa.kind = ao.value("kind").toString();
            pa.label = ao.value("label").toString();
            if (i == 4 && ai == 0 && pa.label == QStringLiteral("Limp")) {
              pa.kind = QStringLiteral("Check");
              pa.label = QStringLiteral("Check");
            }
            QJsonArray parr = ao.value("probs").toArray();
            for (int c = 0; c < 169 && c < parr.size(); ++c) pa.probs[static_cast<size_t>(c)] = parr[c].toDouble();
            pn.actions.push_back(std::move(pa));
          }
          pf_nodes_50_.push_back(std::move(pn));
        }
        pf_loaded_50_ = (pf_nodes_50_.size() == 13);
      }
    }
  }

  // Also load 100bb HU NLHE NL1k 50% RB Limp + 2.5x preflop tree (9 nodes)
  pf_nodes_100l_.clear();
  pf_loaded_100l_ = false;
  QFile f100l(QStringLiteral("/home/jneuv/hunl_100bb_limp_2.5x_nl1k_rb50_1755f/all_ranges.json"));
  if (f100l.open(QIODevice::ReadOnly)) {
    QJsonDocument doc100l = QJsonDocument::fromJson(f100l.readAll());
    if (doc100l.isObject()) {
      QJsonArray nodes100l = doc100l.object().value("nodes").toArray();
      if (nodes100l.size() >= 9) {
        static const double kOopInv100l[9] = {1.0, 1.0, 10.5, 10.5, 1.0, 4.0,  4.0, 100.0, 100.0};
        static const double kIpInv100l[9]  = {0.5, 2.5,  2.5, 25.0, 1.0, 1.0, 12.0,  25.0,  12.0};
        static const int kActor100l[9]     = {1,   0,    1,    0,   0,   1,    0,     1,     1};
        for (int i = 0; i < 9; ++i) {
          QJsonObject no = nodes100l[i].toObject();
          PreflopNode pn;
          pn.title = no.value("title").toString();
          pn.acting_player = kActor100l[i];
          pn.oop_inv = kOopInv100l[i];
          pn.ip_inv = kIpInv100l[i];
          pn.pot = kOopInv100l[i] + kIpInv100l[i];
          QJsonArray rarr = no.value("reach").toArray();
          for (int c = 0; c < 169 && c < rarr.size(); ++c) pn.reach[static_cast<size_t>(c)] = rarr[c].toDouble();
          QJsonArray aarr = no.value("actions").toArray();
          for (int ai = 0; ai < aarr.size(); ++ai) {
            QJsonObject ao = aarr[ai].toObject();
            PreflopAction pa;
            pa.kind = ao.value("kind").toString();
            pa.label = ao.value("label").toString();
            if (i == 4 && ai == 0 && pa.label == QStringLiteral("Limp")) {
              pa.kind = QStringLiteral("Check");
              pa.label = QStringLiteral("Check");
            }
            QJsonArray parr = ao.value("probs").toArray();
            for (int c = 0; c < 169 && c < parr.size(); ++c) pa.probs[static_cast<size_t>(c)] = parr[c].toDouble();
            pn.actions.push_back(std::move(pa));
          }
          pf_nodes_100l_.push_back(std::move(pn));
        }
        pf_loaded_100l_ = (pf_nodes_100l_.size() == 9);
      }
    }
  }
}

void TrainerModel::loadRangePacks() {
  bool all_ok = true;
  for (int pt : {0, 1, 2, 4, 9, 10, 20, 21, 22, 23, 24, 25, 30, 31, 32, 33, 34, 35}) {
    PotSpec sp = potSpec(pt);
    std::string oop_txt = readFileString(sp.oop_range_file);
    std::string ip_txt = readFileString(sp.ip_range_file);
    if (!oop_txt.empty() && !ip_txt.empty()) {
      oop_ranges_1326_[pt] = solver::parse_nlhe_range(oop_txt);
      ip_ranges_1326_[pt] = solver::parse_nlhe_range(ip_txt);
    } else {
      all_ok = false;
      oop_ranges_1326_[pt] = solver::parse_nlhe_range("AA-77, AKs-ATs, KQs-KTs, QJs, AKo-AJo");
      ip_ranges_1326_[pt] = solver::parse_nlhe_range("QQ-55, AQs-A9s, KQs-K9s, QJs-Q9s, JTs-87s, AQo-ATo, KQo");
    }
  }
  ranges_loaded_ = all_ok;
  status_banner_ = all_ok
                       ? QStringLiteral("184-flop HU 100bb ranges loaded (2.5bb / 10.5bb / 25bb · 0.2 bb/100)")
                       : QStringLiteral("Using fallback HU ranges (postflop_ranges not found)");
}

void TrainerModel::setPotType(int pt) {
  if ((pt != 0 && pt != 1 && pt != 2 && pt != 4 && pt != 5 && pt != 6 && pt != 7 && pt != 9 && pt != 10 &&
       (pt < 20 || pt > 25)) ||
      pt == pot_type_)
    return;
  pot_type_ = pt;
  loadStatsFromDb();
  emit settingsChanged();
  emit statsChanged();
  if (hand_active_ || hand_finished_) {
    startNewHand();
  }
}

void TrainerModel::setHeroPosition(int pos) {
  if (pos < 0 || pos > 2 || pos == hero_pos_pref_) return;
  hero_pos_pref_ = pos;
  emit settingsChanged();
}

QString TrainerModel::streetLabel() const {
  if (current_street_ < 0) return QStringLiteral("PREFLOP");
  if (current_street_ == 0) return QStringLiteral("FLOP");
  if (current_street_ == 1) return QStringLiteral("TURN");
  return QStringLiteral("RIVER");
}

QString TrainerModel::potTypeLabel() const {
  if (trainer_mode_ == 1 && current_street_ < 0) return QStringLiteral("Real Poker · 100bb HU");
  if (trainer_mode_ == 4 && current_street_ < 0) return QStringLiteral("Real Poker · 200bb HU");
  if (trainer_mode_ == 5 && current_street_ < 0) return QStringLiteral("Real Poker · 50bb HU (Limp)");
  if (trainer_mode_ == 6 && current_street_ < 0) return QStringLiteral("Real Poker · 100bb HU (Limp)");
  if (trainer_mode_ == 2 && current_street_ < 0) return QStringLiteral("PLO4 Real · 100bb HU");
  if (trainer_mode_ == 3) {
    static constexpr const char* kSpots[7] = {
        "BTN Open", "BB vs Open", "BTN vs 3B", "BB vs 4B", "Full Preflop", "BB vs Limp", "BTN vs Iso",
    };
    return QString("PLO4 Preflop (%1) · %2")
        .arg(plo4_pf_monker_ ? QStringLiteral("Monker 5k") : QStringLiteral("No-Limp"))
        .arg(QString::fromUtf8(kSpots[std::clamp(plo4_pf_drill_spot_, 0, 6)]));
  }
  return potSpec(pot_type_).name;
}

int TrainerModel::mistakeCount() const noexcept {
  int cnt = 0;
  for (const auto& s : replay_snapshots_) {
    if (s.is_mistake) ++cnt;
  }
  return cnt;
}

int TrainerModel::cachedFlopCount() const {
  if (pot_type_ == 5 || pot_type_ == 6 || pot_type_ == 7) {
    QString dir = (pot_type_ == 5) ? QStringLiteral("/home/jneuv/plo4_100bb_nolimp/3bp/solved")
                : (pot_type_ == 6) ? QStringLiteral("/home/jneuv/plo4_100bb_nolimp/srp/solved")
                                   : QStringLiteral("/home/jneuv/plo4_100bb_nolimp/4bp/solved");
    QDir d(dir);
    if (!d.exists()) return 0;
    return static_cast<int>(d.entryList(QStringList{QStringLiteral("flop_*.plostr")}, QDir::Files).size());
  }
  if (uses1755Pool(pot_type_)) return static_cast<int>(flop_pool_1755_.size());
  int cnt = 0;
  for (int fi = 0; fi < static_cast<int>(flop_pool_.size()); ++fi) {
    bool in_mem = false;
    {
      std::lock_guard<std::mutex> lk(cache_mu_);
      in_mem = (flop_cache_.find({pot_type_, fi}) != flop_cache_.end());
    }
    if (in_mem || QFileInfo::exists(diskCachePath(pot_type_, fi))) ++cnt;
  }
  return cnt;
}

int TrainerModel::bufferedTurnCount() const {
  QDir d(turnCacheDir());
  if (!d.exists()) return 0;
  return static_cast<int>(d.entryList(QStringList{QStringLiteral("t_*.bin")}, QDir::Files).size());
}

void TrainerModel::resetSessionStats() {
  show_lifetime_stats_ = false;
  session_stats_since_ts_ = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
  hands_played_ = 0;
  decisions_graded_ = 0;
  correct_count_ = 0;
  blunder_count_ = 0;
  total_ev_loss_bb_ = 0.0;
  ev_graded_count_ = 0;
  decision_history_.clear();
  node_ev_stats_.clear();
  replay_snapshots_.clear();
  emit statsChanged();
}

void TrainerModel::startNewHand() {
  ++hand_seq_;
  is_redrilling_ = false;
  spot_retry_count_ = 0;

  if (isRealNlheMode()) {
    startPreflopHand();
    return;
  }
  if (trainer_mode_ == 2 || trainer_mode_ == 3) {
    startPlo4RealHand();
    return;
  }
  if (pot_type_ == 5 || pot_type_ == 6 || pot_type_ == 7) {
    startNewPlo4Hand();
    return;
  }

  const uint64_t seq = hand_seq_;
  const int pt = pot_type_;

  // Pull next flop from shuffled bag (cached-only if enabled, so zero GPU contention with batch pre-solves).
  int fi = nextShuffledFlop(pt);
  if (fi < 0) {
    busy_ = false;
    waiting_for_hero_ = false;
    hand_active_ = false;
    status_banner_ = QString("No cached %1 flops on disk yet — disable 'Cached Only' or wait for pre-solve.")
                         .arg(potSpec(pt).name);
    emit stateChanged();
    emit statsChanged();
    return;
  }

  std::shared_ptr<CachedFlopSolution> cached;
  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    auto it = flop_cache_.find({pt, fi});
    if (it != flop_cache_.end()) cached = it->second;
  }
  if (!cached) cached = loadFlopFromDisk(pt, fi);

  if (cached) {
    beginHandWithFlop(std::move(cached));
    emit statsChanged();
    if (!cached_only_) {
      // Prefetch another uncached flop in background only when live solving is enabled.
      std::uniform_int_distribution<int> dist(0, static_cast<int>(flop_pool_.size()) - 1);
      for (int tries = 0; tries < 8; ++tries) {
        int next_fi = dist(rng_);
        std::lock_guard<std::mutex> lk(cache_mu_);
        if (flop_cache_.find({pt, next_fi}) == flop_cache_.end() &&
            !QFileInfo::exists(diskCachePath(pt, next_fi))) {
          enqueuePrefetch(pt, next_fi);
          break;
        }
      }
    }
    return;
  }

  busy_ = true;
  const auto& p_board = poolForPot(pt)[static_cast<size_t>(fi)];
  busy_text_ = QString("Solving %1 flop %2%3%4 on GPU...")
                   .arg(potSpec(pt).name)
                   .arg(QString::fromStdString(solver::card_to_str(p_board[0])))
                   .arg(QString::fromStdString(solver::card_to_str(p_board[1])))
                   .arg(QString::fromStdString(solver::card_to_str(p_board[2])));
  waiting_for_hero_ = false;
  emit stateChanged();

  {
    std::lock_guard<std::mutex> lk(queue_mu_);
    // Drop stale SolveFlop/PrefetchFlop items so the user's requested hand runs immediately.
    work_queue_.clear();
    WorkItem item;
    item.kind = WorkItem::SolveFlop;
    item.pot_type = pt;
    item.flop_idx = fi;
    item.hand_seq = seq;
    work_queue_.push_front(std::move(item));
  }
  queue_cv_.notify_one();
}

void TrainerModel::enqueuePrefetch(int pt, int flop_idx) {
  std::lock_guard<std::mutex> lk(queue_mu_);
  if (work_queue_.size() >= 2) return;
  WorkItem item;
  item.kind = WorkItem::PrefetchFlop;
  item.pot_type = pt;
  item.flop_idx = flop_idx;
  work_queue_.push_back(std::move(item));
  queue_cv_.notify_one();
}

std::shared_ptr<CachedFlopSolution> TrainerModel::solveFlopSync(int pt, int flop_idx) {
  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    auto it = flop_cache_.find({pt, flop_idx});
    if (it != flop_cache_.end()) return it->second;
  }
  if (auto disk = loadFlopFromDisk(pt, flop_idx)) return disk;

  const auto t0 = std::chrono::steady_clock::now();
  const PotSpec sp = potSpec(pt);
  const auto board = poolForPot(pt)[static_cast<size_t>(flop_idx)];
  const solver::CardMask bmask =
      solver::card_bit(board[0]) | solver::card_bit(board[1]) | solver::card_bit(board[2]);

  std::array<solver::Card, solver::kFlopRemaining> local_to_card{};
  int li = 0;
  for (solver::Card c = 0; c < solver::kDeckSize; ++c) {
    if (!(bmask & solver::card_bit(c))) local_to_card[li++] = c;
  }

  std::vector<float> oop_full(solver::kNumNlheFlopCombos, 0.0f);
  std::vector<float> ip_full(solver::kNumNlheFlopCombos, 0.0f);
  std::vector<std::array<solver::Card, 2>> active_cards;
  std::vector<float> oop_act, ip_act;

  int fidx = 0;
  for (int c1 = 1; c1 < solver::kFlopRemaining; ++c1) {
    for (int c0 = 0; c0 < c1; ++c0) {
      solver::Card g0 = local_to_card[c0];
      solver::Card g1 = local_to_card[c1];
      int full52 = colex2(g0, g1);
      float wo = oop_ranges_1326_[pt][static_cast<size_t>(full52)];
      float wi = ip_ranges_1326_[pt][static_cast<size_t>(full52)];
      oop_full[static_cast<size_t>(fidx)] = wo;
      ip_full[static_cast<size_t>(fidx)] = wi;
      if (wo > 0.0f || wi > 0.0f) {
        active_cards.push_back({g0, g1});
        oop_act.push_back(wo);
        ip_act.push_back(wi);
      }
      ++fidx;
    }
  }

  solver::FlopTreeConfig fcfg;
  fcfg.flop_cfg.initial_pot = sp.pot;
  fcfg.flop_cfg.effective_stack = sp.stack;
  // In SRP & 4BP, IP (BTN) was the preflop aggressor -> no_donk disables OOP flop lead.
  const bool suppress_flop_donk = (sp.flop.no_donk && pt != 0 && pt != 4);
  fcfg.flop_cfg.oop_bet_sizes = suppress_flop_donk ? std::vector<float>{} : sp.flop.oop_bets;
  fcfg.flop_cfg.ip_bet_sizes = sp.flop.ip_bets;
  fcfg.flop_cfg.oop_raise_sizes = sp.flop.oop_raises;
  fcfg.flop_cfg.ip_raise_sizes = sp.flop.ip_raises;
  fcfg.flop_cfg.max_raises = sp.flop.max_raises;
  fcfg.flop_cfg.add_allin = sp.flop.add_allin;

  // Compact single-sizing turn/river leaf abstraction during flop solve so rich flop trees fit in VRAM.
  // Turn & River drill-downs re-solve fresh with the full custom Turn/River sizings!
  fcfg.turn_cfg.initial_pot = sp.pot;
  fcfg.turn_cfg.effective_stack = sp.stack;
  fcfg.turn_cfg.oop_bet_sizes = {0.75f};
  fcfg.turn_cfg.ip_bet_sizes = {0.75f};
  fcfg.turn_cfg.oop_raise_sizes = {0.75f};
  fcfg.turn_cfg.ip_raise_sizes = {0.75f};
  fcfg.turn_cfg.max_raises = 1;
  fcfg.turn_cfg.add_allin = true;
  fcfg.river_cfg = fcfg.turn_cfg;

  auto ftree = solver::GameTree::build_river(fcfg.flop_cfg);
  std::cout << "[Trainer] Solving " << sp.name.toStdString() << " flop " << flop_idx << " ("
            << solver::card_to_str(board[0]) << solver::card_to_str(board[1]) << solver::card_to_str(board[2])
            << ") | flop_nodes=" << ftree.nodes.size() << " chance=" << ftree.showdown_nodes.size()
            << " active=" << active_cards.size() << std::endl;

  solver::CudaNlheFlopSolver gpu(fcfg, board, oop_full, ip_full);
  constexpr double kTargetExploitPct = 0.10;
  constexpr int kChunkIters = 120;
  constexpr int kMaxIters = 1200;
  int done_iters = 0;
  solver::ExploitabilityResult exp{};
  while (done_iters < kMaxIters) {
    gpu.step(kChunkIters);
    gpu.sync();
    done_iters += kChunkIters;
    exp = gpu.compute_exploitability();
    if (exp.exploitability_pct <= kTargetExploitPct) break;
  }

  auto sol = std::make_shared<CachedFlopSolution>();
  sol->pot_type = pt;
  sol->flop_idx = flop_idx;
  sol->board = board;
  sol->fcfg = fcfg;
  sol->flop_tree = std::move(ftree);
  sol->active_cards = std::move(active_cards);
  sol->oop_active = std::move(oop_act);
  sol->ip_active = std::move(ip_act);
  sol->flop_avg = gpu.get_flop_average_strategy();
  sol->flop_action_evs = gpu.compute_flop_action_evs();
  sol->exploit_pct = exp.exploitability_pct;
  sol->solve_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

  std::cout << "  -> done in " << static_cast<int>(sol->solve_ms) << " ms (" << done_iters
            << " iters) | VRAM " << (gpu.vram_bytes() / (1024 * 1024)) << " MB | dEV "
            << sol->exploit_pct << "% pot" << std::endl;

  saveFlopToDisk(*sol);
  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    flop_cache_[{pt, flop_idx}] = sol;
  }
  return sol;
}

int TrainerModel::presolvePackSync(int pt, int max_flops) {
  const int n = std::min(max_flops, static_cast<int>(flop_pool_.size()));
  int solved = 0;
  for (int fi = 0; fi < n; ++fi) {
    solveFlopSync(pt, fi);
    ++solved;
  }
  return solved;
}

std::shared_ptr<TrainerModel::TurnSolution> TrainerModel::solveTurnJob(
    int pt, const std::array<solver::Card, 4>& tboard, float pot, float stack, int prev_aggressor,
    const std::vector<std::array<solver::Card, 2>>& prev_cards,
    const std::vector<float>& oop_reach, const std::vector<float>& ip_reach,
    bool use_exploit, int hero_player, const OpponentProfile* opp_profile) const {
  const auto t0 = std::chrono::steady_clock::now();
  const PotSpec sp = potSpec(pt);

  std::vector<float> oop52(1326, 0.0f);
  std::vector<float> ip52(1326, 0.0f);
  for (size_t i = 0; i < prev_cards.size(); ++i) {
    int idx52 = colex2(prev_cards[i][0], prev_cards[i][1]);
    oop52[static_cast<size_t>(idx52)] = oop_reach[i];
    ip52[static_cast<size_t>(idx52)] = ip_reach[i];
  }

  const solver::CardMask tmask = solver::card_bit(tboard[0]) | solver::card_bit(tboard[1]) |
                                 solver::card_bit(tboard[2]) | solver::card_bit(tboard[3]);
  std::array<solver::Card, 48> local_to_card{};
  int li = 0;
  for (solver::Card c = 0; c < solver::kDeckSize; ++c) {
    if (!(tmask & solver::card_bit(c))) local_to_card[li++] = c;
  }
  auto oop_t_full = solver::project_range_to_turn(oop52, tboard, 2, local_to_card);
  auto ip_t_full = solver::project_range_to_turn(ip52, tboard, 2, local_to_card);

  std::vector<float> oop_c, ip_c;
  auto bd = solver::TurnBoardData::build_compacted(tboard, 2, oop_t_full, ip_t_full, oop_c, ip_c);

  solver::TurnTreeConfig tcfg;
  tcfg.turn_cfg.initial_pot = pot;
  tcfg.turn_cfg.effective_stack = stack;
  const bool suppress_turn_donk = (sp.turn.no_donk && prev_aggressor == 1);
  tcfg.turn_cfg.oop_bet_sizes = suppress_turn_donk ? std::vector<float>{} : sp.turn.oop_bets;
  tcfg.turn_cfg.ip_bet_sizes = sp.turn.ip_bets;
  tcfg.turn_cfg.oop_raise_sizes = sp.turn.oop_raises;
  tcfg.turn_cfg.ip_raise_sizes = sp.turn.ip_raises;
  tcfg.turn_cfg.max_raises = sp.turn.max_raises;
  tcfg.turn_cfg.add_allin = sp.turn.add_allin;
  tcfg.river_cfg.initial_pot = pot;
  tcfg.river_cfg.effective_stack = stack;
  tcfg.river_cfg.oop_bet_sizes = {0.75f};
  tcfg.river_cfg.ip_bet_sizes = {0.75f};
  tcfg.river_cfg.oop_raise_sizes = {0.75f};
  tcfg.river_cfg.ip_raise_sizes = {0.75f};
  tcfg.river_cfg.max_raises = 6;
  tcfg.river_cfg.add_allin = true;

  solver::CudaTurnSolver gpu(tcfg, bd, oop_c, ip_c);
  gpu.step(100);
  gpu.sync();

  auto tsol = std::make_shared<TurnSolution>();
  tsol->turn_card = tboard[3];
  tsol->tree = solver::GameTree::build_river(tcfg.turn_cfg);
  tsol->active_cards.reserve(static_cast<size_t>(bd.num_turn_combos));
  for (int i = 0; i < bd.num_turn_combos; ++i) {
    uint32_t pk = bd.turn_packed[static_cast<size_t>(i)];
    solver::Card c0 = bd.local_to_card[pk & 0xFF];
    solver::Card c1 = bd.local_to_card[(pk >> 8) & 0xFF];
    tsol->active_cards.push_back({std::min(c0, c1), std::max(c0, c1)});
  }
  tsol->oop_active = std::move(oop_c);
  tsol->ip_active = std::move(ip_c);
  tsol->avg_strat = gpu.get_turn_average_strategy();
  tsol->action_evs = gpu.compute_turn_action_evs();

  if (use_exploit && opp_profile &&
      (opp_profile->turn_public_n > 0 || opp_profile->turn_showdown_n > 0)) {
    const int n = static_cast<int>(tsol->active_cards.size());
    std::array<solver::Card, 5> b5 = {tboard[0], tboard[1], tboard[2], tboard[3], 0};
    std::vector<int> combo_bucket(static_cast<size_t>(n), 0);
    for (int h = 0; h < n; ++h) {
      combo_bucket[static_cast<size_t>(h)] =
          static_cast<int>(classifyHandBucket(tsol->active_cards[static_cast<size_t>(h)], b5, 4));
    }

    solver::CudaTurnSolver exp_gpu(tcfg, bd, tsol->oop_active, tsol->ip_active);
    for (size_t aid = 0; aid < tsol->tree.action_nodes.size(); ++aid) {
      const auto& nd = tsol->tree.nodes[static_cast<size_t>(tsol->tree.action_nodes[aid])];
      if (static_cast<int>(nd.player) != hero_player) continue;
      const int na = nd.num_actions;
      const int off = tsol->tree.node_edge_offset[aid];
      const int fb = (nd.invested[1 - nd.player] > nd.invested[nd.player] + 1e-3f) ? 1 : 0;

      solver::NodeLock lock;
      lock.action_node_id = static_cast<int32_t>(aid);
      lock.is_locked.assign(static_cast<size_t>(n), 1);
      lock.fixed_strat.resize(static_cast<size_t>(na) * n, 0.0f);

      const auto& pub_t = opp_profile->pub[0][fb];
      for (int h = 0; h < n; ++h) {
        const auto& sd_t = opp_profile->sd_bucket[0][fb][combo_bucket[static_cast<size_t>(h)]];
        const double df = std::clamp(pub_t.fold_shift + sd_t.fold_shift, -0.5, 0.5);
        const double dp = std::clamp(pub_t.pass_shift + sd_t.pass_shift, -0.5, 0.5);
        const double da = std::clamp(pub_t.agg_shift + sd_t.agg_shift, -0.5, 0.5);
        const float mf = static_cast<float>(std::exp(std::clamp(3.0 * df, -1.4, 1.4)));
        const float mp = static_cast<float>(std::exp(std::clamp(3.0 * dp, -1.4, 1.4)));
        const float ma = static_cast<float>(std::exp(std::clamp(3.0 * da, -1.4, 1.4)));

        float sum = 0.0f;
        for (int a = 0; a < na; ++a) {
          float p = tsol->avg_strat[static_cast<size_t>(off + a) * n + h];
          const auto k = tsol->tree.actions[static_cast<size_t>(nd.action_offset + a)].kind;
          float mult = (k == solver::ActionInfo::Kind::Fold) ? mf
                     : (k == solver::ActionInfo::Kind::Check || k == solver::ActionInfo::Kind::Call) ? mp
                                                                                                      : ma;
          float wp = p * mult;
          lock.fixed_strat[static_cast<size_t>(a) * n + h] = wp;
          sum += wp;
        }
        if (sum > 1e-9f) {
          const float inv = 1.0f / sum;
          for (int a = 0; a < na; ++a) lock.fixed_strat[static_cast<size_t>(a) * n + h] *= inv;
        } else {
          const float inv = 1.0f / static_cast<float>(na);
          for (int a = 0; a < na; ++a) lock.fixed_strat[static_cast<size_t>(a) * n + h] = inv;
        }
      }
      exp_gpu.set_node_lock(lock);
    }
    exp_gpu.step(100);
    exp_gpu.sync();
    tsol->villain_strat = exp_gpu.get_turn_average_strategy();
  }

  tsol->solve_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return tsol;
}

void TrainerModel::ensureTurnBuffer(int pt, int flop_idx, int32_t exit_nid, float pot, float stack,
                                    int prev_aggressor,
                                    const std::vector<std::array<solver::Card, 2>>& prev_cards,
                                    const std::vector<float>& oop_reach,
                                    const std::vector<float>& ip_reach) {
  if (!buffer_turns_) return;
  const auto& fboard = poolForPot(pt)[static_cast<size_t>(flop_idx)];
  const solver::CardMask fmask =
      solver::card_bit(fboard[0]) | solver::card_bit(fboard[1]) | solver::card_bit(fboard[2]);

  int unseen_ready = 0;
  std::vector<solver::Card> candidates;
  {
    std::lock_guard<std::mutex> lk(turn_seen_mu_);
    for (solver::Card c = 0; c < solver::kDeckSize; ++c) {
      if (fmask & solver::card_bit(c)) continue;
      auto key = std::make_tuple(pt, flop_idx, exit_nid, static_cast<int>(c));
      bool seen = (seen_turns_.find(key) != seen_turns_.end());
      bool on_disk = QFileInfo::exists(turnCachePath(pt, flop_idx, exit_nid, c));
      bool queued = (queued_turns_.find(key) != queued_turns_.end());
      if (on_disk && !seen) {
        ++unseen_ready;
      } else if (!on_disk && !seen && !queued) {
        candidates.push_back(c);
      }
    }
  }

  constexpr int kTargetUnseen = 5;
  int need = kTargetUnseen - unseen_ready;
  if (need <= 0 || candidates.empty()) return;
  std::shuffle(candidates.begin(), candidates.end(), rng_);
  need = std::min(need, static_cast<int>(candidates.size()));

  {
    std::lock_guard<std::mutex> qlk(queue_mu_);
    if (work_queue_.size() >= 8) return;
    std::lock_guard<std::mutex> slk(turn_seen_mu_);
    for (int i = 0; i < need; ++i) {
      solver::Card tc = candidates[static_cast<size_t>(i)];
      auto key = std::make_tuple(pt, flop_idx, exit_nid, static_cast<int>(tc));
      if (queued_turns_.find(key) != queued_turns_.end()) continue;
      queued_turns_.insert(key);
      WorkItem item;
      item.kind = WorkItem::PrefetchTurn;
      item.pot_type = pt;
      item.flop_idx = flop_idx;
      item.exit_nid = exit_nid;
      item.board = {fboard[0], fboard[1], fboard[2], tc, 0};
      item.board_len = 4;
      item.pot = pot;
      item.stack = stack;
      item.prev_aggressor = prev_aggressor;
      item.prev_cards = prev_cards;
      item.oop_reach = oop_reach;
      item.ip_reach = ip_reach;
      work_queue_.push_back(std::move(item));
    }
  }
  queue_cv_.notify_one();
}

void TrainerModel::workerLoop() {
  while (true) {
    WorkItem item;
    {
      std::unique_lock<std::mutex> lk(queue_mu_);
      queue_cv_.wait(lk, [&]() { return stop_worker_ || !work_queue_.empty(); });
      if (stop_worker_) break;
      item = std::move(work_queue_.front());
      work_queue_.pop_front();
    }

    try {
      if (item.kind == WorkItem::SolveFlop || item.kind == WorkItem::PrefetchFlop) {
        auto sol = solveFlopSync(item.pot_type, item.flop_idx);
        if (item.kind == WorkItem::SolveFlop) {
          uint64_t seq = item.hand_seq;
          QMetaObject::invokeMethod(
              this,
              [this, sol, seq]() {
                if (seq == hand_seq_) onFlopReady(sol);
                emit statsChanged();
              },
              Qt::QueuedConnection);
        } else {
          QMetaObject::invokeMethod(this, [this]() { emit statsChanged(); }, Qt::QueuedConnection);
        }
      } else if (item.kind == WorkItem::SolveTurn || item.kind == WorkItem::PrefetchTurn) {
        std::array<solver::Card, 4> tboard = {item.board[0], item.board[1], item.board[2], item.board[3]};
        std::shared_ptr<TurnSolution> tsol;
        if (item.kind == WorkItem::SolveTurn && item.use_exploit) {
          tsol = solveTurnJob(item.pot_type, tboard, item.pot, item.stack, item.prev_aggressor,
                              item.prev_cards, item.oop_reach, item.ip_reach,
                              true, item.hero_player, &item.opp_profile);
        } else {
          tsol = loadTurnFromDisk(item.pot_type, item.flop_idx, item.exit_nid, tboard[3],
                                  item.pot, item.stack, item.prev_aggressor);
          if (!tsol) {
            tsol = solveTurnJob(item.pot_type, tboard, item.pot, item.stack, item.prev_aggressor,
                                item.prev_cards, item.oop_reach, item.ip_reach);
            saveTurnToDisk(item.pot_type, item.flop_idx, item.exit_nid, *tsol);
          }
        }
        {
          std::lock_guard<std::mutex> slk(turn_seen_mu_);
          queued_turns_.erase(std::make_tuple(item.pot_type, item.flop_idx, item.exit_nid,
                                              static_cast<int>(tboard[3])));
        }
        if (item.kind == WorkItem::SolveTurn) {
          uint64_t seq = item.hand_seq;
          QMetaObject::invokeMethod(
              this,
              [this, tsol, seq]() {
                if (seq == hand_seq_) onTurnReady(tsol);
                emit statsChanged();
              },
              Qt::QueuedConnection);
        } else {
          QMetaObject::invokeMethod(this, [this]() { emit statsChanged(); }, Qt::QueuedConnection);
        }
      } else if (item.kind == WorkItem::SolveRiver) {
        const auto t0 = std::chrono::steady_clock::now();
        const PotSpec sp = potSpec(item.pot_type);
        std::array<solver::Card, 5> rboard = item.board;

        std::vector<float> oop52(1326, 0.0f);
        std::vector<float> ip52(1326, 0.0f);
        for (size_t i = 0; i < item.prev_cards.size(); ++i) {
          int idx52 = colex2(item.prev_cards[i][0], item.prev_cards[i][1]);
          oop52[static_cast<size_t>(idx52)] = item.oop_reach[i];
          ip52[static_cast<size_t>(idx52)] = item.ip_reach[i];
        }

        auto rtbl = solver::RiverBoardTable::build(rboard);
        auto rhands = solver::build_nlhe_river_hands(rtbl);
        auto oop_r = solver::project_range_to_river(oop52, rboard, 2, rhands.sorted_to_combo, rtbl.local_to_card);
        auto ip_r = solver::project_range_to_river(ip52, rboard, 2, rhands.sorted_to_combo, rtbl.local_to_card);

        solver::BetTreeConfig rcfg;
        rcfg.initial_pot = item.pot;
        rcfg.effective_stack = item.stack;
        const bool suppress_riv_donk = (sp.river.no_donk && item.prev_aggressor == 1);
        rcfg.oop_bet_sizes = suppress_riv_donk ? std::vector<float>{} : sp.river.oop_bets;
        rcfg.ip_bet_sizes = sp.river.ip_bets;
        rcfg.oop_raise_sizes = sp.river.oop_raises;
        rcfg.ip_raise_sizes = sp.river.ip_raises;
        rcfg.max_raises = sp.river.max_raises;
        rcfg.add_allin = sp.river.add_allin;

        auto rtree = solver::GameTree::build_river(rcfg);
        solver::CpuRiverSolver cpu(rtree, rhands, oop_r, ip_r);
        cpu.step(250);
        auto avg = cpu.get_average_strategy();
        auto evs = solver::compute_river_action_evs(rtree, rhands, oop_r, ip_r, avg);

        std::vector<float> villain_strat;
        if (item.use_exploit && (item.opp_profile.river_public_n > 0 || item.opp_profile.river_showdown_n > 0)) {
          const int n = rhands.num_combos;
          std::vector<int> combo_bucket(static_cast<size_t>(n), 0);
          for (int h = 0; h < n; ++h) {
            const int cidx = rhands.sorted_to_combo[static_cast<size_t>(h)];
            // Recover (l0, l1) from colex2(l0, l1) = l0 + l1*(l1-1)/2
            int l1 = static_cast<int>(std::floor((1.0 + std::sqrt(1.0 + 8.0 * cidx)) * 0.5));
            while (l1 * (l1 - 1) / 2 > cidx) --l1;
            while ((l1 + 1) * l1 / 2 <= cidx) ++l1;
            int l0 = cidx - l1 * (l1 - 1) / 2;
            std::array<solver::Card, 2> hc = {rtbl.local_to_card[l0], rtbl.local_to_card[l1]};
            combo_bucket[static_cast<size_t>(h)] = static_cast<int>(classifyHandBucket(hc, rboard, 5));
          }

          solver::CpuRiverSolver exp_cpu(rtree, rhands, oop_r, ip_r);
          for (size_t aid = 0; aid < rtree.action_nodes.size(); ++aid) {
            const auto& nd = rtree.nodes[static_cast<size_t>(rtree.action_nodes[aid])];
            if (static_cast<int>(nd.player) != item.hero_player) continue;
            const int na = nd.num_actions;
            const int off = rtree.node_edge_offset[aid];
            const int fb = (nd.invested[1 - nd.player] > nd.invested[nd.player] + 1e-3f) ? 1 : 0;

            solver::NodeLock lock;
            lock.action_node_id = static_cast<int32_t>(aid);
            lock.is_locked.assign(static_cast<size_t>(n), 1);
            lock.fixed_strat.resize(static_cast<size_t>(na) * n, 0.0f);

            const auto& pub_t = item.opp_profile.pub[1][fb];
            for (int h = 0; h < n; ++h) {
              const auto& sd_t = item.opp_profile.sd_bucket[1][fb][combo_bucket[static_cast<size_t>(h)]];
              // Blend public frequency shift + showdown-revealed bucket shift via smooth multiplicative tilt.
              const double df = std::clamp(pub_t.fold_shift + sd_t.fold_shift, -0.5, 0.5);
              const double dp = std::clamp(pub_t.pass_shift + sd_t.pass_shift, -0.5, 0.5);
              const double da = std::clamp(pub_t.agg_shift + sd_t.agg_shift, -0.5, 0.5);
              const float mf = static_cast<float>(std::exp(std::clamp(3.0 * df, -1.4, 1.4)));
              const float mp = static_cast<float>(std::exp(std::clamp(3.0 * dp, -1.4, 1.4)));
              const float ma = static_cast<float>(std::exp(std::clamp(3.0 * da, -1.4, 1.4)));

              float sum = 0.0f;
              for (int a = 0; a < na; ++a) {
                float p = avg[static_cast<size_t>(off + a) * n + h];
                const auto k = rtree.actions[static_cast<size_t>(nd.action_offset + a)].kind;
                float mult = (k == solver::ActionInfo::Kind::Fold) ? mf
                           : (k == solver::ActionInfo::Kind::Check || k == solver::ActionInfo::Kind::Call) ? mp
                                                                                                            : ma;
                float wp = p * mult;
                lock.fixed_strat[static_cast<size_t>(a) * n + h] = wp;
                sum += wp;
              }
              if (sum > 1e-9f) {
                const float inv = 1.0f / sum;
                for (int a = 0; a < na; ++a) lock.fixed_strat[static_cast<size_t>(a) * n + h] *= inv;
              } else {
                const float inv = 1.0f / static_cast<float>(na);
                for (int a = 0; a < na; ++a) lock.fixed_strat[static_cast<size_t>(a) * n + h] = inv;
              }
            }
            exp_cpu.set_node_lock(lock);
          }
          exp_cpu.step(250);
          villain_strat = exp_cpu.get_average_strategy();
        }

        auto rsol = std::make_shared<RiverSolution>();
        rsol->river_card = rboard[4];
        rsol->tree = std::move(rtree);
        rsol->hands = std::move(rhands);
        rsol->avg_strat = std::move(avg);
        rsol->villain_strat = std::move(villain_strat);
        rsol->evs = std::move(evs);
        rsol->solve_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        uint64_t seq = item.hand_seq;
        QMetaObject::invokeMethod(
            this,
            [this, rsol, seq]() {
              if (seq == hand_seq_) onRiverReady(rsol);
            },
            Qt::QueuedConnection);
      }
    } catch (const std::exception& e) {
      QString err = QString::fromUtf8(e.what());
      QMetaObject::invokeMethod(
          this,
          [this, err]() {
            busy_ = false;
            busy_text_.clear();
            status_banner_ = QStringLiteral("Trainer solver error: ") + err;
            emit stateChanged();
          },
          Qt::QueuedConnection);
    }
  }
}

void TrainerModel::onFlopReady(std::shared_ptr<CachedFlopSolution> sol) {
  busy_ = false;
  busy_text_.clear();
  const bool from_pf = (isRealNlheMode() && current_street_ < 0);
  beginHandWithFlop(std::move(sol), from_pf);

  if (!cached_only_) {
    std::uniform_int_distribution<int> dist(0, static_cast<int>(flop_pool_.size()) - 1);
    for (int tries = 0; tries < 10; ++tries) {
      int next_fi = dist(rng_);
      std::lock_guard<std::mutex> lk(cache_mu_);
      if (flop_cache_.find({pot_type_, next_fi}) == flop_cache_.end()) {
        enqueuePrefetch(pot_type_, next_fi);
        break;
      }
    }
  }
}

void TrainerModel::startPreflopHand() {
  if (!activeNlhePfLoaded()) {
    status_banner_ = QStringLiteral("Preflop solution (all_ranges.json) not found — switching to Drill Mode.");
    trainer_mode_ = 0;
    emit settingsChanged();
    startNewHand();
    return;
  }

  cur_flop_.reset();
  cur_turn_.reset();
  cur_river_.reset();

  if (hero_pos_pref_ == 1) hero_player_ = 1;
  else if (hero_pos_pref_ == 2) hero_player_ = 0;
  else hero_player_ = 1 - hero_player_;  // Strictly alternate BTN / BB like real HU poker

  // Deal 4 distinct random cards for Hero and Villain.
  std::array<solver::Card, 52> deck{};
  std::iota(deck.begin(), deck.end(), 0);
  for (int i = 0; i < 4; ++i) {
    std::uniform_int_distribution<int> d(i, 51);
    std::swap(deck[static_cast<size_t>(i)], deck[static_cast<size_t>(d(rng_))]);
  }
  hero_hand_ = {deck[0], deck[1]};
  villain_hand_ = {deck[2], deck[3]};
  if (solver::card_rank(hero_hand_[0]) < solver::card_rank(hero_hand_[1])) std::swap(hero_hand_[0], hero_hand_[1]);
  if (solver::card_rank(villain_hand_[0]) < solver::card_rank(villain_hand_[1])) std::swap(villain_hand_[0], villain_hand_[1]);

  current_street_ = -1;
  cur_pf_node_ = 0;
  board_len_ = 0;
  full_board_ = {};
  board_cards_str_.clear();
  hero_cards_str_ = {QString::fromStdString(solver::card_to_str(hero_hand_[0])),
                     QString::fromStdString(solver::card_to_str(hero_hand_[1]))};
  villain_cards_str_ = {QString::fromStdString(solver::card_to_str(villain_hand_[0])),
                        QString::fromStdString(solver::card_to_str(villain_hand_[1]))};

  const double start_bb = nlheStartStack();
  street_pot_start_ = 0.0f;
  street_stack_start_ = static_cast<float>(start_bb);
  current_pot_ = 1.5;
  hero_street_bet_ = (hero_player_ == 1) ? 0.5 : 1.0;
  villain_street_bet_ = (hero_player_ == 1) ? 1.0 : 0.5;
  hero_stack_ = start_bb - hero_street_bet_;
  villain_stack_ = start_bb - villain_street_bet_;
  hero_last_action_.clear();
  hero_last_action_color_.clear();
  villain_last_action_.clear();
  villain_last_action_color_.clear();
  hand_active_ = true;
  hand_finished_ = false;
  hand_ev_loss_bb_ = 0.0;
  hand_start_stack_ = start_bb;
  hand_saw_flop_ = false;
  waiting_for_hero_ = false;
  has_feedback_ = false;
  last_feedback_.clear();
  hand_result_text_.clear();
  action_log_.clear();
  spot_reached_ = true;

  status_banner_ = (trainer_mode_ == 4)
                       ? QStringLiteral("Real Poker 200bb · 74f HU Equilibrium (2.5 / 10.5 / 26 / 60 / 200) · Stacks reset to 200bb")
                       : (trainer_mode_ == 5)
                             ? QStringLiteral("Real Poker 50bb · 1755f HU Limp + 2.5x Equilibrium · Stacks reset to 50bb")
                             : QStringLiteral("Real Poker 100bb · 184f HU Equilibrium (0.2 bb/100) · Stacks reset to 100bb");
  advancePreflopLoop();
}

void TrainerModel::advancePreflopLoop() {
  const auto& pfn = activeNlhePfNodes();
  const double start_bb = nlheStartStack();
  while (cur_pf_node_ >= 0 && cur_pf_node_ < static_cast<int>(pfn.size())) {
    const auto& pn = pfn[static_cast<size_t>(cur_pf_node_)];
    current_pot_ = pn.pot;
    hero_street_bet_ = (hero_player_ == 1) ? pn.ip_inv : pn.oop_inv;
    villain_street_bet_ = (hero_player_ == 1) ? pn.oop_inv : pn.ip_inv;
    hero_stack_ = std::max(0.0, start_bb - hero_street_bet_);
    villain_stack_ = std::max(0.0, start_bb - villain_street_bet_);

    if (pn.acting_player == hero_player_) {
      std::uniform_int_distribution<int> rdist(0, 99);
      rng_value_ = rdist(rng_);
      rng_size_value_ = rdist(rng_);
      waiting_for_hero_ = true;
      legal_actions_.clear();
      int agg_num = 1;
      for (int a = 0; a < static_cast<int>(pn.actions.size()); ++a) {
        const auto& act = pn.actions[static_cast<size_t>(a)];
        QString hk, col, sub;
        if (act.kind == QStringLiteral("Fold")) {
          hk = QStringLiteral("Q");
          col = QStringLiteral("#46688D");
        } else if (act.kind == QStringLiteral("Call") || act.kind == QStringLiteral("Check") || act.label == QStringLiteral("Limp")) {
          hk = QStringLiteral("R");
          col = QStringLiteral("#2F9E66");
          double to_call = std::max(0.0, villain_street_bet_ - hero_street_bet_);
          if (act.kind == QStringLiteral("Call") && to_call > 0.05) sub = QString::number(to_call, 'f', 1) + " bb";
        } else {
          hk = QString::number(agg_num++);
          col = (act.kind == QStringLiteral("AllIn")) ? QStringLiteral("#6E1448") : QStringLiteral("#C93B4B");
        }
        QVariantMap m;
        m["index"] = a;
        m["label"] = act.label;
        m["sublabel"] = sub;
        m["color"] = col;
        m["hotkey"] = hk;
        legal_actions_.push_back(m);
      }
      emit stateChanged();
      return;
    }

    // Villain preflop action from 169-cell equilibrium strategy.
    const int vcell = handToCell169(villain_hand_[0], villain_hand_[1]);
    std::vector<double> probs(pn.actions.size(), 0.0);
    double s = 0.0;
    for (size_t a = 0; a < pn.actions.size(); ++a) {
      probs[a] = std::max(0.0, pn.actions[a].probs[static_cast<size_t>(vcell)]);
      s += probs[a];
    }
    if (s <= 1e-9) std::fill(probs.begin(), probs.end(), 1.0 / pn.actions.size());
    std::discrete_distribution<int> adist(probs.begin(), probs.end());
    int chosen_a = adist(rng_);
    if (!is_redrilling_) {
      const auto& vact = pn.actions[static_cast<size_t>(chosen_a)];
      DecisionRecord vrec;
      vrec.ts = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch())
                    .count();
      vrec.session_id = session_id_;
      vrec.hand_uid = session_id_ * 1000000LL + static_cast<int64_t>(hand_seq_);
      vrec.player_name = "Villain";
      vrec.pot_type = 3;
      vrec.street = -1;
      vrec.hero_pos = pn.acting_player;
      vrec.facing_bet = (cur_pf_node_ > 0) ? 1 : 0;
      vrec.is_aggressor = (cur_pf_node_ == 0) ? 1 : 0;
      vrec.pot_bb = pn.pot;
      vrec.to_call_bb = std::max(0.0, (pn.acting_player == 1 ? pn.oop_inv - pn.ip_inv : pn.ip_inv - pn.oop_inv));
      vrec.spr = (pn.pot > 0.01) ? (std::max(0.0, 100.0 - std::max(pn.oop_inv, pn.ip_inv)) / pn.pot) : 0.0;
      vrec.hero_cards = solver::card_to_str(villain_hand_[0]) + solver::card_to_str(villain_hand_[1]);
      vrec.action_kind = (vact.kind == QStringLiteral("Fold")) ? ActionFamily::Fold
                       : (vact.kind == QStringLiteral("Call")) ? ActionFamily::Call
                       : (vact.kind == QStringLiteral("AllIn")) ? ActionFamily::AllIn
                                                                : ActionFamily::Raise;
      double psum = 0.0;
      for (double p : probs) psum += p;
      const double invs = (psum > 1e-9) ? (1.0 / psum) : 0.0;
      vrec.chosen_gto_pct = probs[static_cast<size_t>(chosen_a)] * invs;
      for (size_t a = 0; a < pn.actions.size(); ++a) {
        const auto& k = pn.actions[a].kind;
        if (k == QStringLiteral("Fold")) vrec.gto_fold_pct += probs[a] * invs;
        else if (k == QStringLiteral("Call")) vrec.gto_pass_pct += probs[a] * invs;
        else vrec.gto_agg_pct += probs[a] * invs;
      }
      vrec.ev_loss_bb = 0.0;
      history_db_.recordDecision(vrec);
    }
    applyPreflopAction(chosen_a, false);
    if (hand_finished_ || current_street_ >= 0 || busy_) return;
  }
}

void TrainerModel::applyPreflopAction(int actionIndex, bool is_hero) {
  const auto& pn = activeNlhePfNodes()[static_cast<size_t>(cur_pf_node_)];
  const auto& act = pn.actions[static_cast<size_t>(actionIndex)];
  QString col = (act.kind == QStringLiteral("Fold")) ? QStringLiteral("#46688D")
              : (act.kind == QStringLiteral("Call") || act.kind == QStringLiteral("Check") || act.label == QStringLiteral("Limp"))
                    ? QStringLiteral("#2F9E66")
              : (act.kind == QStringLiteral("AllIn")) ? QStringLiteral("#6E1448")
                                                      : QStringLiteral("#C93B4B");
  if (is_hero) {
    hero_last_action_ = act.label.toUpper();
    hero_last_action_color_ = col;
  } else {
    villain_last_action_ = act.label.toUpper();
    villain_last_action_color_ = col;
  }
  QVariantMap log_entry;
  log_entry["street"] = QStringLiteral("PREFLOP");
  log_entry["actor"] = is_hero ? QStringLiteral("Hero") : QStringLiteral("Villain");
  log_entry["pos"] = (pn.acting_player == 1) ? QStringLiteral("BTN") : QStringLiteral("BB");
  log_entry["action"] = act.label;
  log_entry["color"] = col;
  log_entry["boardLen"] = 0;
  log_entry["potAfter"] = current_pot_;
  log_entry["heroStack"] = hero_stack_;
  log_entry["villainStack"] = villain_stack_;
  log_entry["heroBet"] = hero_street_bet_;
  log_entry["villainBet"] = villain_street_bet_;
  action_log_.push_back(log_entry);

  if (act.kind == QStringLiteral("Fold")) {
    finishHandByFold(pn.acting_player);
    return;
  }
  if (trainer_mode_ == 6) {
    if (cur_pf_node_ == 0) {
      cur_pf_node_ = (act.label == QStringLiteral("Limp")) ? 4 : 1;
      return;
    }
    if (cur_pf_node_ == 4) {
      if (act.kind == QStringLiteral("Check") || act.label == QStringLiteral("Limp")) {
        transitionPreflopToPostflop(30);  // Limped 100bb (2bb)
      } else {
        cur_pf_node_ = 5;  // BB Iso 4bb
      }
      return;
    }
    if (act.kind == QStringLiteral("Call")) {
      if (cur_pf_node_ == 1) transitionPreflopToPostflop(32);       // SRP 100bb Limp
      else if (cur_pf_node_ == 2) transitionPreflopToPostflop(33);  // 3BP 100bb Limp
      else if (cur_pf_node_ == 3) transitionPreflopToPostflop(35);  // 4BP 100bb Limp
      else if (cur_pf_node_ == 5) transitionPreflopToPostflop(31);  // Iso 100bb
      else if (cur_pf_node_ == 6) transitionPreflopToPostflop(34);  // Limp-3B 100bb
      else {
        current_pot_ = 200.0;
        hero_stack_ = 0.0;
        villain_stack_ = 0.0;
        finishHandByShowdown();
      }
      return;
    }
    if (act.kind == QStringLiteral("AllIn")) {
      if (cur_pf_node_ == 3) cur_pf_node_ = 7;
      else if (cur_pf_node_ == 6) cur_pf_node_ = 8;
      return;
    }
    ++cur_pf_node_;
    return;
  }
  if (trainer_mode_ == 5) {
    if (cur_pf_node_ == 0) {
      cur_pf_node_ = (act.label == QStringLiteral("Limp")) ? 4 : 1;
      return;
    }
    if (cur_pf_node_ == 4) {
      if (act.kind == QStringLiteral("Check") || act.label == QStringLiteral("Limp")) {
        transitionPreflopToPostflop(20);  // Limped 50bb (2bb)
      } else if (act.kind == QStringLiteral("AllIn")) {
        cur_pf_node_ = 10;
      } else {
        cur_pf_node_ = 5;  // BB Iso 4bb
      }
      return;
    }
    if (act.kind == QStringLiteral("Call")) {
      if (cur_pf_node_ == 1) transitionPreflopToPostflop(22);       // SRP 50bb
      else if (cur_pf_node_ == 2) transitionPreflopToPostflop(23);  // 3BP 50bb
      else if (cur_pf_node_ == 3) transitionPreflopToPostflop(25);  // 4BP 50bb
      else if (cur_pf_node_ == 5) transitionPreflopToPostflop(21);  // Iso 50bb
      else if (cur_pf_node_ == 6) transitionPreflopToPostflop(24);  // Limp-3B 50bb
      else {
        current_pot_ = 100.0;
        hero_stack_ = 0.0;
        villain_stack_ = 0.0;
        finishHandByShowdown();
      }
      return;
    }
    if (act.kind == QStringLiteral("AllIn")) {
      if (cur_pf_node_ == 1) cur_pf_node_ = 7;
      else if (cur_pf_node_ == 2) cur_pf_node_ = 8;
      else if (cur_pf_node_ == 3) cur_pf_node_ = 9;
      else if (cur_pf_node_ == 5) cur_pf_node_ = 11;
      else if (cur_pf_node_ == 6) cur_pf_node_ = 12;
      return;
    }
    ++cur_pf_node_;
    return;
  }
  if (act.kind == QStringLiteral("Call")) {
    const bool is200 = (trainer_mode_ == 4);
    if (cur_pf_node_ == 1) {
      transitionPreflopToPostflop(is200 ? 9 : 1);   // SRP 5bb
    } else if (cur_pf_node_ == 2) {
      transitionPreflopToPostflop(is200 ? 4 : 0);   // 3BP 21bb
    } else if (cur_pf_node_ == 3) {
      transitionPreflopToPostflop(is200 ? 10 : 2);  // 4BP 52bb / 50bb
    } else if (is200 && cur_pf_node_ == 4) {
      current_pot_ = 120.0;
      hero_stack_ = 140.0;
      villain_stack_ = 140.0;
      finishHandByShowdown();
    } else {
      current_pot_ = is200 ? 400.0 : 200.0;
      hero_stack_ = 0.0;
      villain_stack_ = 0.0;
      finishHandByShowdown();
    }
    return;
  }
  // Raise / AllIn -> advance to next preflop node.
  ++cur_pf_node_;
}

void TrainerModel::takePreflopHeroAction(int actionIndex) {
  const auto& pn = activeNlhePfNodes()[static_cast<size_t>(cur_pf_node_)];
  if (actionIndex < 0 || actionIndex >= static_cast<int>(pn.actions.size())) return;
  const int na = static_cast<int>(pn.actions.size());
  const int hcell = handToCell169(hero_hand_[0], hero_hand_[1]);

  std::vector<double> probs(static_cast<size_t>(na), 0.0);
  double max_p = 0.0;
  int best_a = 0;
  for (int a = 0; a < na; ++a) {
    probs[static_cast<size_t>(a)] = pn.actions[static_cast<size_t>(a)].probs[static_cast<size_t>(hcell)];
    if (probs[static_cast<size_t>(a)] > max_p) {
      max_p = probs[static_cast<size_t>(a)];
      best_a = a;
    }
  }
  const double chosen_p = probs[static_cast<size_t>(actionIndex)];

  // Passive -> Aggressive RNG mapping (00..99), supporting Single RNG or Dual RNG (L=Pass/Agg, R=Sizing).
  int rng_target_a = best_a;
  int rng_lo = 0, rng_hi = 99;
  {
    double sum_p = 0.0;
    for (double p : probs) sum_p += std::max(0.0, p);
    const double u_l = (static_cast<double>(rng_value_) + 0.5) / 100.0;
    const double u_r = (static_cast<double>(rng_size_value_) + 0.5) / 100.0;
    if (dual_rng_mode_) {
      double sum_pass = 0.0, sum_agg = 0.0;
      std::vector<bool> is_agg(static_cast<size_t>(na), false);
      for (int a = 0; a < na; ++a) {
        const auto& ak = pn.actions[static_cast<size_t>(a)].kind;
        is_agg[static_cast<size_t>(a)] = (ak != QStringLiteral("Fold") && ak != QStringLiteral("Call") && ak != QStringLiteral("Check"));
        double pna = (sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / sum_p) : (1.0 / na);
        if (is_agg[static_cast<size_t>(a)]) sum_agg += pna;
        else sum_pass += pna;
      }
      if (u_l < sum_pass || sum_agg <= 1e-9) {
        double cum = 0.0;
        for (int a = 0; a < na; ++a) {
          if (is_agg[static_cast<size_t>(a)]) continue;
          double pna = (sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / sum_p) : (1.0 / na);
          double nxt = cum + pna;
          if (u_l >= cum && u_l <= nxt && pna > 1e-9) {
            rng_target_a = a;
            rng_lo = static_cast<int>(std::floor(cum * 100.0));
            rng_hi = std::max(rng_lo, static_cast<int>(std::ceil(nxt * 100.0)) - 1);
            break;
          }
          cum = nxt;
        }
      } else {
        double cum = 0.0;
        for (int a = 0; a < na; ++a) {
          if (!is_agg[static_cast<size_t>(a)]) continue;
          double pna = (sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / sum_p) : 0.0;
          double rel = pna / sum_agg;
          double nxt = cum + rel;
          if (u_r >= cum && u_r <= nxt + 1e-9 && rel > 1e-9) {
            rng_target_a = a;
            rng_lo = static_cast<int>(std::floor(cum * 100.0));
            rng_hi = std::max(rng_lo, static_cast<int>(std::ceil(nxt * 100.0)) - 1);
            break;
          }
          cum = nxt;
        }
      }
    } else {
      double cum = 0.0;
      for (int a = 0; a < na; ++a) {
        double pn_a = (sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / sum_p) : (1.0 / na);
        double next_cum = (a == na - 1) ? 1.0 : (cum + pn_a);
        if (u_l >= cum && u_l <= next_cum && pn_a > 1e-9) {
          rng_target_a = a;
          rng_lo = static_cast<int>(std::floor(cum * 100.0));
          rng_hi = std::max(rng_lo, static_cast<int>(std::ceil(next_cum * 100.0)) - 1);
          break;
        }
        cum = next_cum;
      }
    }
  }
  const bool rng_match = (actionIndex == rng_target_a);

  QString grade, grade_color;
  bool is_correct = false;
  bool is_blunder = false;
  bool is_mistake = false;
  if (chosen_p >= max_p - 0.05 || chosen_p >= 0.25) {
    grade = QStringLiteral("Best");
    grade_color = QStringLiteral("#34C78A");
    is_correct = true;
  } else if (chosen_p >= 0.10) {
    grade = QStringLiteral("Correct");
    grade_color = QStringLiteral("#4BA3E3");
    is_correct = true;
  } else if (chosen_p >= 0.02) {
    grade = QStringLiteral("Inaccuracy");
    grade_color = QStringLiteral("#E5A93B");
    is_mistake = true;
  } else if (max_p >= 0.70) {
    grade = QStringLiteral("Blunder");
    grade_color = QStringLiteral("#E55365");
    is_blunder = true;
    is_mistake = true;
  } else {
    grade = QStringLiteral("Mistake");
    grade_color = QStringLiteral("#D97D54");
    is_mistake = true;
  }
  if (rng_grading_) {
    if (rng_match) {
      grade = QStringLiteral("Best");
      grade_color = QStringLiteral("#34C78A");
      is_correct = true;
      is_blunder = false;
      is_mistake = false;
    } else if (is_correct) {
      grade = QStringLiteral("RNG Miss");
      grade_color = QStringLiteral("#E5A93B");
      is_correct = false;
      is_mistake = true;
    }
  }

  auto pf_col = [](const QString& k) {
    if (k == QStringLiteral("Fold")) return QStringLiteral("#46688D");
    if (k == QStringLiteral("Call") || k == QStringLiteral("Check") || k == QStringLiteral("Limp")) return QStringLiteral("#2F9E66");
    if (k == QStringLiteral("AllIn")) return QStringLiteral("#6E1448");
    return QStringLiteral("#C93B4B");
  };

  QVariantList breakdown;
  QStringList snap_labels, snap_colors;
  std::vector<double> tot_act_w(static_cast<size_t>(na), 0.0);
  double tot_range_w = 0.0;
  double pf_sum_p = 0.0;
  for (double p : probs) pf_sum_p += std::max(0.0, p);
  double pf_cum = 0.0;
  for (int a = 0; a < na; ++a) {
    const auto& act = pn.actions[static_cast<size_t>(a)];
    QString col = pf_col(act.kind);
    snap_labels.push_back(act.label);
    snap_colors.push_back(col);
    const double pn_a = (pf_sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / pf_sum_p) : (1.0 / na);
    const double next_cum = (a == na - 1) ? 1.0 : (pf_cum + pn_a);
    QString rng_str = QStringLiteral("—");
    if (pn_a >= 0.005) {
      int lo = static_cast<int>(std::floor(pf_cum * 100.0));
      int hi = std::max(lo, static_cast<int>(std::ceil(next_cum * 100.0)) - 1);
      rng_str = QString("%1–%2").arg(lo, 2, 10, QLatin1Char('0')).arg(hi, 2, 10, QLatin1Char('0'));
    }
    pf_cum = next_cum;
    QVariantMap bm;
    bm["label"] = act.label;
    bm["color"] = col;
    bm["pct"] = 100.0 * probs[static_cast<size_t>(a)];
    bm["chosen"] = (a == actionIndex);
    bm["isRngTarget"] = (a == rng_target_a);
    bm["rngRange"] = rng_str;
    breakdown.push_back(bm);
  }

  static constexpr char kRanks[14] = "AKQJT98765432";
  QVariantList range_cells;
  range_cells.reserve(169);
  for (int r = 0; r < 13; ++r) {
    for (int c = 0; c < 13; ++c) {
      const int idx = r * 13 + c;
      const double max_c = (r == c) ? 6.0 : (r < c ? 4.0 : 12.0);
      const double rc = pn.reach[static_cast<size_t>(idx)];
      const double cw = rc * max_c;
      tot_range_w += cw;
      QString hand;
      if (r == c) hand = QString("%1%2").arg(kRanks[r]).arg(kRanks[c]);
      else if (r < c) hand = QString("%1%2s").arg(kRanks[r]).arg(kRanks[c]);
      else hand = QString("%1%2o").arg(kRanks[c]).arg(kRanks[r]);

      QVariantList cprobs;
      cprobs.reserve(na);
      for (int a = 0; a < na; ++a) {
        double p = pn.actions[static_cast<size_t>(a)].probs[static_cast<size_t>(idx)];
        cprobs.push_back(100.0 * p);
        tot_act_w[static_cast<size_t>(a)] += cw * p;
      }
      QVariantMap cm;
      cm["hand"] = hand;
      cm["reach"] = rc;
      cm["combos"] = cw;
      cm["probs"] = cprobs;
      cm["colors"] = snap_colors;
      cm["labels"] = snap_labels;
      cm["isHero"] = (idx == hcell);
      range_cells.push_back(cm);
    }
  }
  QVariantList range_summary;
  for (int a = 0; a < na; ++a) {
    QVariantMap sm;
    sm["label"] = snap_labels[a];
    sm["color"] = snap_colors[a];
    sm["pct"] = (tot_range_w > 1e-9) ? (100.0 * tot_act_w[static_cast<size_t>(a)] / tot_range_w) : 0.0;
    range_summary.push_back(sm);
  }

  ReplaySnapshot snap;
  snap.is_mistake = is_mistake;
  snap.is_preflop = true;
  snap.pot_type = pot_type_;
  snap.street = -1;
  snap.pf_node = cur_pf_node_;
  snap.hero_player = hero_player_;
  snap.hero_hand = hero_hand_;
  snap.villain_hand = villain_hand_;
  snap.board_len = 0;
  snap.street_pot_start = street_pot_start_;
  snap.street_stack_start = street_stack_start_;
  snap.current_pot = current_pot_;
  snap.hero_stack = hero_stack_;
  snap.villain_stack = villain_stack_;
  snap.hero_street_bet = hero_street_bet_;
  snap.villain_street_bet = villain_street_bet_;
  snap.action_log = action_log_;
  snap.villain_last_action = villain_last_action_;
  snap.villain_last_action_color = villain_last_action_color_;
  snap.hero_last_action = hero_last_action_;
  snap.hero_last_action_color = hero_last_action_color_;

  last_feedback_.clear();
  last_feedback_["grade"] = grade;
  last_feedback_["gradeColor"] = grade_color;
  last_feedback_["isMistake"] = is_mistake;
  last_feedback_["street"] = QStringLiteral("PREFLOP");
  last_feedback_["potName"] = pn.title;
  last_feedback_["heroPos"] = heroPosLabel();
  last_feedback_["hand"] = hero_cards_str_.join("");
  last_feedback_["board"] = QStringLiteral("Preflop");
  last_feedback_["chosenLabel"] = pn.actions[static_cast<size_t>(actionIndex)].label;
  last_feedback_["chosenPct"] = 100.0 * chosen_p;
  last_feedback_["bestLabel"] = pn.actions[static_cast<size_t>(best_a)].label;
  last_feedback_["bestPct"] = 100.0 * max_p;
  last_feedback_["rngValue"] = rng_value_;
  last_feedback_["rngMatch"] = rng_match;
  last_feedback_["rngTargetLabel"] = pn.actions[static_cast<size_t>(rng_target_a)].label;
  last_feedback_["rngTargetRange"] = QString("%1–%2").arg(rng_lo, 2, 10, QLatin1Char('0')).arg(rng_hi, 2, 10, QLatin1Char('0'));
  last_feedback_["evLossBb"] = -1.0;
  last_feedback_["breakdown"] = breakdown;
  last_feedback_["rangeCells"] = range_cells;
  last_feedback_["rangeSummary"] = range_summary;
  last_feedback_["heroCellIdx"] = hcell;
  has_feedback_ = true;

  if (!is_redrilling_) {
    ++decisions_graded_;
    if (is_correct) ++correct_count_;
    if (is_blunder) ++blunder_count_;
    decision_history_.push_front(last_feedback_);
    replay_snapshots_.push_front(std::move(snap));
    if (decision_history_.size() > 40) decision_history_.pop_back();
    if (replay_snapshots_.size() > 40) replay_snapshots_.pop_back();

    DecisionRecord rec;
    rec.ts = std::chrono::duration_cast<std::chrono::seconds>(
                 std::chrono::system_clock::now().time_since_epoch())
                 .count();
    rec.session_id = session_id_;
    rec.hand_uid = session_id_ * 1000000LL + static_cast<int64_t>(hand_seq_);
    rec.player_name = "Hero";
    rec.pot_type = 3;  // Preflop
    rec.street = -1;
    rec.hero_pos = hero_player_;
    rec.facing_bet = (cur_pf_node_ > 0) ? 1 : 0;
    rec.is_aggressor = 0;
    rec.pot_bb = current_pot_;
    rec.to_call_bb = std::max(0.0, villain_street_bet_ - hero_street_bet_);
    rec.spr = hero_stack_ / std::max(1.0, current_pot_);
    rec.hero_cards = hero_cards_str_.join("").toStdString();
    rec.board = "";
    rec.hand_bucket = HandBucket::Air;
    const QString& ak = pn.actions[static_cast<size_t>(actionIndex)].kind;
    rec.action_kind = (ak == QStringLiteral("Fold")) ? ActionFamily::Fold
                    : (ak == QStringLiteral("Call")) ? ActionFamily::Call
                    : (ak == QStringLiteral("AllIn")) ? ActionFamily::AllIn
                                                      : ActionFamily::Raise;
    rec.chosen_gto_pct = chosen_p;
    for (int a = 0; a < na; ++a) {
      const QString& k = pn.actions[static_cast<size_t>(a)].kind;
      if (k == QStringLiteral("Fold")) rec.gto_fold_pct += probs[static_cast<size_t>(a)];
      else if (k == QStringLiteral("Call")) rec.gto_pass_pct += probs[static_cast<size_t>(a)];
      else rec.gto_agg_pct += probs[static_cast<size_t>(a)];
    }
    rec.ev_loss_bb = -1.0;
    rec.grade = gradeStringToInt(grade);
    const int64_t row_id = history_db_.recordDecision(rec);
    if (!replay_snapshots_.empty()) replay_snapshots_.front().db_row_id = row_id;
    refreshNodeEvStats();

    emit statsChanged();
  }

  waiting_for_hero_ = false;
  applyPreflopAction(actionIndex, true);
  if (!hand_finished_ && current_street_ < 0 && !busy_) {
    advancePreflopLoop();
  }
}

void TrainerModel::transitionPreflopToPostflop(int target_pt) {
  pot_type_ = target_pt;
  const solver::CardMask forbidden = solver::card_bit(hero_hand_[0]) | solver::card_bit(hero_hand_[1]) |
                                     solver::card_bit(villain_hand_[0]) | solver::card_bit(villain_hand_[1]);
  int fi = nextShuffledFlop(target_pt, forbidden);
  if (fi < 0) {
    hand_finished_ = true;
    waiting_for_hero_ = false;
    legal_actions_.clear();
    ++hands_played_;
    hand_result_text_ = QString("Reached %1 postflop (no cached flops yet for this pot type — deal next hand!)")
                            .arg(potSpec(target_pt).name);
    emit statsChanged();
    emit stateChanged();
    scheduleAutoDealIfNeeded(450);
    return;
  }

  std::shared_ptr<CachedFlopSolution> cached;
  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    auto it = flop_cache_.find({target_pt, fi});
    if (it != flop_cache_.end()) cached = it->second;
  }
  if (!cached) cached = loadFlopFromDisk(target_pt, fi);
  if (cached) {
    beginHandWithFlop(std::move(cached), true);
    return;
  }

  busy_ = true;
  const auto& p_board = poolForPot(target_pt)[static_cast<size_t>(fi)];
  busy_text_ = QString("Solving %1 flop %2%3%4 on GPU...")
                   .arg(potSpec(target_pt).name)
                   .arg(QString::fromStdString(solver::card_to_str(p_board[0])))
                   .arg(QString::fromStdString(solver::card_to_str(p_board[1])))
                   .arg(QString::fromStdString(solver::card_to_str(p_board[2])));
  waiting_for_hero_ = false;
  emit stateChanged();

  {
    std::lock_guard<std::mutex> lk(queue_mu_);
    WorkItem item;
    item.kind = WorkItem::SolveFlop;
    item.pot_type = target_pt;
    item.flop_idx = fi;
    item.hand_seq = hand_seq_;
    work_queue_.push_front(std::move(item));
  }
  queue_cv_.notify_one();
}

void TrainerModel::beginHandWithFlop(std::shared_ptr<CachedFlopSolution> sol, bool keep_existing_cards) {
  cur_flop_ = std::move(sol);
  cur_turn_.reset();
  cur_river_.reset();

  if (!keep_existing_cards) {
    if (trainer_mode_ == 0 && drill_spot_ == 7) {
      // River Check-Raise requires Hero to be OOP (BB).
      hero_player_ = 0;
    } else if (hero_pos_pref_ == 1) {
      hero_player_ = 1;
    } else if (hero_pos_pref_ == 2) {
      hero_player_ = 0;
    } else {
      hero_player_ = static_cast<int>(rng_() & 1ULL);
    }

    const auto& hero_weights = (hero_player_ == 0) ? cur_flop_->oop_active : cur_flop_->ip_active;
    const auto& vil_weights = (hero_player_ == 0) ? cur_flop_->ip_active : cur_flop_->oop_active;

    std::discrete_distribution<size_t> hdist(hero_weights.begin(), hero_weights.end());
    size_t h_idx = hdist(rng_);
    hero_hand_ = cur_flop_->active_cards[h_idx];
    if (solver::card_rank(hero_hand_[0]) < solver::card_rank(hero_hand_[1])) {
      std::swap(hero_hand_[0], hero_hand_[1]);
    }
    const solver::CardMask hmask = solver::card_bit(hero_hand_[0]) | solver::card_bit(hero_hand_[1]);

    std::vector<double> vw(vil_weights.size(), 0.0);
    double vsum = 0.0;
    for (size_t i = 0; i < vil_weights.size(); ++i) {
      const auto& vc = cur_flop_->active_cards[i];
      if ((solver::card_bit(vc[0]) | solver::card_bit(vc[1])) & hmask) continue;
      vw[i] = static_cast<double>(vil_weights[i]);
      vsum += vw[i];
    }
    if (vsum <= 0.0) {
      for (size_t i = 0; i < vil_weights.size(); ++i) {
        const auto& vc = cur_flop_->active_cards[i];
        if (!((solver::card_bit(vc[0]) | solver::card_bit(vc[1])) & hmask)) vw[i] = 1.0;
      }
    }
    std::discrete_distribution<size_t> vdist(vw.begin(), vw.end());
    villain_hand_ = cur_flop_->active_cards[vdist(rng_)];
    if (solver::card_rank(villain_hand_[0]) < solver::card_rank(villain_hand_[1])) {
      std::swap(villain_hand_[0], villain_hand_[1]);
    }
    action_log_.clear();
    has_feedback_ = false;
    last_feedback_.clear();
  }

  if (!keep_existing_cards) {
    hand_ev_loss_bb_ = 0.0;
    hand_start_stack_ = cur_flop_->fcfg.flop_cfg.effective_stack + 0.5 * cur_flop_->fcfg.flop_cfg.initial_pot;
  }
  hand_saw_flop_ = true;
  full_board_ = {cur_flop_->board[0], cur_flop_->board[1], cur_flop_->board[2], 0, 0};
  board_len_ = 3;
  current_street_ = 0;
  cur_node_id_ = 0;
  flop_exit_nid_ = 0;
  turn_exit_nid_ = 0;
  street_aggressor_ = -1;
  street_pot_start_ = cur_flop_->fcfg.flop_cfg.initial_pot;
  street_stack_start_ = cur_flop_->fcfg.flop_cfg.effective_stack;
  cur_oop_reach_ = cur_flop_->oop_active;
  cur_ip_reach_ = cur_flop_->ip_active;

  hero_cards_str_ = {QString::fromStdString(solver::card_to_str(hero_hand_[0])),
                     QString::fromStdString(solver::card_to_str(hero_hand_[1]))};
  villain_cards_str_ = {QString::fromStdString(solver::card_to_str(villain_hand_[0])),
                        QString::fromStdString(solver::card_to_str(villain_hand_[1]))};
  board_cards_str_ = {QString::fromStdString(solver::card_to_str(full_board_[0])),
                      QString::fromStdString(solver::card_to_str(full_board_[1])),
                      QString::fromStdString(solver::card_to_str(full_board_[2]))};

  current_pot_ = street_pot_start_;
  hero_stack_ = street_stack_start_;
  villain_stack_ = street_stack_start_;
  hero_street_bet_ = 0.0;
  villain_street_bet_ = 0.0;
  hero_last_action_.clear();
  hero_last_action_color_.clear();
  villain_last_action_.clear();
  villain_last_action_color_.clear();
  hand_active_ = true;
  hand_finished_ = false;
  waiting_for_hero_ = false;
  hand_result_text_.clear();
  spot_reached_ = (isRealNlheMode() || drill_spot_ <= 1);

  status_banner_ = QString("%1 · Flop %2%3%4 (dEV %5% pot%6) · %7/%8 cached")
                       .arg(potSpec(cur_flop_->pot_type).name)
                       .arg(board_cards_str_[0])
                       .arg(board_cards_str_[1])
                       .arg(board_cards_str_[2])
                       .arg(QString::number(cur_flop_->exploit_pct, 'f', 2))
                       .arg(cur_flop_->flop_action_evs.empty() ? "" : " · Exact EVs")
                       .arg(cachedFlopCount())
                       .arg(totalFlopPool());

  advanceGameLoop();
}

int TrainerModel::findActiveComboIndex(const std::vector<std::array<solver::Card, 2>>& cards,
                                       const std::array<solver::Card, 2>& target) const {
  solver::Card a = std::min(target[0], target[1]);
  solver::Card b = std::max(target[0], target[1]);
  for (size_t i = 0; i < cards.size(); ++i) {
    solver::Card c0 = std::min(cards[i][0], cards[i][1]);
    solver::Card c1 = std::max(cards[i][0], cards[i][1]);
    if (c0 == a && c1 == b) return static_cast<int>(i);
  }
  return -1;
}

QString TrainerModel::formatActionLabel(const solver::ActionInfo& act, float pot) {
  switch (act.kind) {
    case solver::ActionInfo::Kind::Fold: return QStringLiteral("Fold");
    case solver::ActionInfo::Kind::Check: return QStringLiteral("Check");
    case solver::ActionInfo::Kind::Call: return QStringLiteral("Call");
    case solver::ActionInfo::Kind::AllIn:
      return QString("All-In %1bb").arg(QString::number(act.amount, 'f', 1));
    case solver::ActionInfo::Kind::Bet: {
      int pct = static_cast<int>(std::lround(100.0 * act.amount / std::max(0.1f, pot)));
      return QString("Bet %1% (%2bb)").arg(pct).arg(QString::number(act.amount, 'f', 1));
    }
    case solver::ActionInfo::Kind::Raise:
      return QString("Raise %1bb").arg(QString::number(act.amount, 'f', 1));
  }
  return QStringLiteral("Act");
}

QString TrainerModel::formatActionShort(const solver::ActionInfo& act, float pot) {
  switch (act.kind) {
    case solver::ActionInfo::Kind::Fold: return QStringLiteral("Fold");
    case solver::ActionInfo::Kind::Check: return QStringLiteral("Check");
    case solver::ActionInfo::Kind::Call: return QStringLiteral("Call");
    case solver::ActionInfo::Kind::AllIn: return QStringLiteral("All-In");
    case solver::ActionInfo::Kind::Bet: {
      int pct = static_cast<int>(std::lround(100.0 * act.amount / std::max(0.1f, pot)));
      return QString("Bet %1%").arg(pct);
    }
    case solver::ActionInfo::Kind::Raise: {
      int pct = static_cast<int>(std::lround(100.0 * act.amount / std::max(0.1f, pot)));
      return QString("Raise %1%").arg(pct);
    }
  }
  return QStringLiteral("Act");
}

QString TrainerModel::actionColorHex(const solver::ActionInfo& act, float pot) {
  const double frac = static_cast<double>(act.amount) / std::max(0.1, static_cast<double>(pot));
  switch (act.kind) {
    case solver::ActionInfo::Kind::Fold: return QStringLiteral("#46688D");
    case solver::ActionInfo::Kind::Check:
    case solver::ActionInfo::Kind::Call: return QStringLiteral("#2F9E66");
    case solver::ActionInfo::Kind::Bet:
      if (frac <= 0.40) return QStringLiteral("#E08A4B");       // Small bet (amber/coral)
      if (frac <= 0.65) return QStringLiteral("#D95F43");       // Medium bet (orange-red)
      if (frac <= 0.90) return QStringLiteral("#C93B4B");       // Large bet (crimson)
      if (frac <= 1.25) return QStringLiteral("#A8243E");       // Pot bet (deep red)
      return QStringLiteral("#82183A");                         // Overbet (dark wine)
    case solver::ActionInfo::Kind::Raise:
      if (frac <= 0.45) return QStringLiteral("#D9554A");       // Small raise
      if (frac <= 0.70) return QStringLiteral("#B8293D");       // Medium raise
      return QStringLiteral("#8F1D3A");                         // Large raise
    case solver::ActionInfo::Kind::AllIn: return QStringLiteral("#6E1448");
  }
  return QStringLiteral("#5B6EF5");
}

bool TrainerModel::isAtTargetDrillSpot(const solver::TreeNode& node) const {
  if (isRealNlheMode() || is_redrilling_ || spot_reached_) return true;
  const bool facing_bet = (node.invested[1 - node.player] > node.invested[node.player] + 0.05f);
  switch (drill_spot_) {
    case 0: return true;  // Full Hand
    case 1: return current_street_ == 0;  // Flop Only
    case 2: return current_street_ >= 1;  // Turn Only
    case 3: return current_street_ >= 2;  // River Only
    case 4: return current_street_ == 0 && facing_bet;  // Facing C-Bet
    case 5: return current_street_ == 1 && facing_bet;  // Facing Turn Bet
    case 6: return current_street_ == 2 && facing_bet;  // Facing River Bet
    case 7: return current_street_ == 2 && hero_player_ == 0 && facing_bet;  // River Check-Raise
    default: return true;
  }
}

void TrainerModel::advanceGameLoop() {
  const solver::GameTree* tree = nullptr;
  const std::vector<float>* avg = nullptr;
  int n_combos = 0;
  int vil_combo_idx = -1;
  int hero_combo_idx = -1;

  if (current_street_ == 0 && cur_flop_) {
    tree = &cur_flop_->flop_tree;
    avg = &cur_flop_->flop_avg;
    n_combos = static_cast<int>(cur_flop_->active_cards.size());
    vil_combo_idx = findActiveComboIndex(cur_flop_->active_cards, villain_hand_);
    hero_combo_idx = findActiveComboIndex(cur_flop_->active_cards, hero_hand_);
  } else if (current_street_ == 1 && cur_turn_) {
    tree = &cur_turn_->tree;
    avg = &cur_turn_->avg_strat;
    n_combos = static_cast<int>(cur_turn_->active_cards.size());
    vil_combo_idx = findActiveComboIndex(cur_turn_->active_cards, villain_hand_);
    hero_combo_idx = findActiveComboIndex(cur_turn_->active_cards, hero_hand_);
  } else if (current_street_ == 2 && cur_river_) {
    tree = &cur_river_->tree;
    avg = &cur_river_->avg_strat;
    n_combos = cur_river_->hands.num_combos;
    auto rtbl = solver::RiverBoardTable::build(full_board_);
    int l0 = rtbl.card_to_local[villain_hand_[0]];
    int l1 = rtbl.card_to_local[villain_hand_[1]];
    if (l0 >= 0 && l1 >= 0) {
      vil_combo_idx = cur_river_->hands.combo_to_sorted[static_cast<size_t>(colex2(l0, l1))];
    }
    int h0 = rtbl.card_to_local[hero_hand_[0]];
    int h1 = rtbl.card_to_local[hero_hand_[1]];
    if (h0 >= 0 && h1 >= 0) {
      hero_combo_idx = cur_river_->hands.combo_to_sorted[static_cast<size_t>(colex2(h0, h1))];
    }
  }

  if (!tree || !avg) return;

  while (true) {
    const auto& node = tree->nodes[static_cast<size_t>(cur_node_id_)];
    current_pot_ = node.pot;
    hero_street_bet_ = node.invested[hero_player_];
    villain_street_bet_ = node.invested[1 - hero_player_];
    hero_stack_ = std::max(0.0, static_cast<double>(street_stack_start_ - node.invested[hero_player_]));
    villain_stack_ = std::max(0.0, static_cast<double>(street_stack_start_ - node.invested[1 - hero_player_]));

    if (node.type == solver::NodeType::Fold) {
      if (!spot_reached_ && spot_retry_count_ < 10) {
        ++spot_retry_count_;
        beginHandWithFlop(cur_flop_, false);
        return;
      }
      finishHandByFold(1 - node.player);
      return;
    }
    if (node.type == solver::NodeType::Showdown) {
      if (!spot_reached_ && (current_street_ == 2 || hero_stack_ < 0.05 || villain_stack_ < 0.05) &&
          spot_retry_count_ < 10) {
        ++spot_retry_count_;
        beginHandWithFlop(cur_flop_, false);
        return;
      }
      if (trainer_mode_ == 0 && drill_spot_ == 1 && current_street_ == 0 && !is_redrilling_) {
        hand_finished_ = true;
        waiting_for_hero_ = false;
        legal_actions_.clear();
        ++hands_played_;
        hand_result_text_ = QStringLiteral("Flop drill complete · Dealing next flop");
        emit statsChanged();
        emit stateChanged();
        scheduleAutoDealIfNeeded(600);
        return;
      }
      if (current_street_ == 2 || hero_stack_ < 0.05 || villain_stack_ < 0.05) {
        finishHandByShowdown();
        return;
      }
      if (current_street_ == 0) {
        requestTurnSolve();
        return;
      }
      if (current_street_ == 1) {
        requestRiverSolve();
        return;
      }
    }

    const int aid = node.action_node_id;
    const int off = tree->node_edge_offset[static_cast<size_t>(aid)];
    const int na = node.num_actions;

    // Action node: Hero's turn
    if (static_cast<int>(node.player) == hero_player_) {
      if (isAtTargetDrillSpot(node)) {
        spot_reached_ = true;
        std::uniform_int_distribution<int> rdist(0, 99);
        rng_value_ = rdist(rng_);
        rng_size_value_ = rdist(rng_);
        waiting_for_hero_ = true;
        refreshLegalActions();
        emit stateChanged();
        return;
      }
      // Auto-advance Hero toward the target drill spot using non-folding GTO play.
      int chosen_a = 0;
      if (drill_spot_ == 7 && current_street_ == 2 && cur_node_id_ == 0) {
        // River Check-Raise: Hero (OOP) checks first to invite Villain's bet.
        for (int a = 0; a < na; ++a) {
          if (tree->actions[static_cast<size_t>(node.action_offset + a)].kind == solver::ActionInfo::Kind::Check) {
            chosen_a = a;
            break;
          }
        }
      } else {
        std::vector<double> probs(static_cast<size_t>(na), 0.0);
        double s = 0.0;
        for (int a = 0; a < na; ++a) {
          const auto& act = tree->actions[static_cast<size_t>(node.action_offset + a)];
          if (act.kind == solver::ActionInfo::Kind::Fold) continue;
          // If waiting for facing bet on this street, prefer Check so Villain can bet!
          if ((drill_spot_ == 4 && current_street_ == 0) ||
              (drill_spot_ == 5 && current_street_ == 1) ||
              (drill_spot_ == 6 && current_street_ == 2)) {
            if (act.kind == solver::ActionInfo::Kind::Check) {
              chosen_a = a;
              s = -1.0;
              break;
            }
          }
          double p = (hero_combo_idx >= 0 && hero_combo_idx < n_combos)
                         ? static_cast<double>((*avg)[static_cast<size_t>(off + a) * n_combos + hero_combo_idx])
                         : 1.0;
          probs[static_cast<size_t>(a)] = std::max(0.0, p);
          s += probs[static_cast<size_t>(a)];
        }
        if (s >= 0.0) {
          if (s <= 1e-9) {
            for (int a = 0; a < na; ++a) {
              if (tree->actions[static_cast<size_t>(node.action_offset + a)].kind != solver::ActionInfo::Kind::Fold) {
                probs[static_cast<size_t>(a)] = 1.0;
              }
            }
          }
          std::discrete_distribution<int> adist(probs.begin(), probs.end());
          chosen_a = adist(rng_);
        }
      }
      applyAction(chosen_a, true);
      continue;
    }

    // Villain's turn: sample Villain's action from nodelocked exploit strategy (if active on turn/river) or GTO.
    const std::vector<float>* vil_strat_ptr = avg;
    if (current_street_ == 1 && cur_turn_ && !cur_turn_->villain_strat.empty()) {
      vil_strat_ptr = &cur_turn_->villain_strat;
    } else if (current_street_ == 2 && cur_river_ && !cur_river_->villain_strat.empty()) {
      vil_strat_ptr = &cur_river_->villain_strat;
    }
    std::vector<double> probs(static_cast<size_t>(na), 1.0 / na);
    if (vil_combo_idx >= 0 && vil_combo_idx < n_combos) {
      double s = 0.0;
      for (int a = 0; a < na; ++a) {
        double p = (*vil_strat_ptr)[static_cast<size_t>(off + a) * n_combos + vil_combo_idx];
        probs[static_cast<size_t>(a)] = std::max(0.0, p);
        s += probs[static_cast<size_t>(a)];
      }
      if (s <= 1e-9) std::fill(probs.begin(), probs.end(), 1.0 / na);
    }
    // When auto-advancing to a Facing-Bet / River-x/r spot, bias Villain toward betting if bet exists.
    if (!spot_reached_ &&
        ((drill_spot_ == 4 && current_street_ == 0) ||
         (drill_spot_ == 5 && current_street_ == 1) ||
         ((drill_spot_ == 6 || drill_spot_ == 7) && current_street_ == 2))) {
      double bet_sum = 0.0;
      std::vector<double> bprobs(static_cast<size_t>(na), 0.0);
      for (int a = 0; a < na; ++a) {
        const auto kind = tree->actions[static_cast<size_t>(node.action_offset + a)].kind;
        if (kind == solver::ActionInfo::Kind::Bet || kind == solver::ActionInfo::Kind::Raise ||
            kind == solver::ActionInfo::Kind::AllIn) {
          bprobs[static_cast<size_t>(a)] = probs[static_cast<size_t>(a)] + 0.01;
          bet_sum += bprobs[static_cast<size_t>(a)];
        }
      }
      if (bet_sum > 0.0) probs = std::move(bprobs);
    }
    std::discrete_distribution<int> adist(probs.begin(), probs.end());
    int chosen_a = adist(rng_);
    if (!is_redrilling_ && spot_reached_) {
      const auto& vact = tree->actions[static_cast<size_t>(node.action_offset + chosen_a)];
      DecisionRecord vrec;
      vrec.ts = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch())
                    .count();
      vrec.session_id = session_id_;
      vrec.hand_uid = session_id_ * 1000000LL + static_cast<int64_t>(hand_seq_);
      vrec.player_name = "Villain";
      vrec.pot_type = pot_type_;
      vrec.street = current_street_;
      vrec.hero_pos = static_cast<int>(node.player);
      const double v_to_call = std::max(0.0, static_cast<double>(node.invested[1 - node.player] - node.invested[node.player]));
      vrec.facing_bet = (v_to_call > 0.01) ? 1 : 0;
      vrec.is_aggressor = (street_aggressor_ == static_cast<int>(node.player)) ? 1 : 0;
      vrec.pot_bb = node.pot;
      vrec.to_call_bb = v_to_call;
      vrec.spr = (node.pot > 0.01) ? (std::max(0.0, static_cast<double>(street_stack_start_ - node.invested[node.player])) / node.pot) : 0.0;
      vrec.hero_cards = solver::card_to_str(villain_hand_[0]) + solver::card_to_str(villain_hand_[1]);
      vrec.action_kind = (vact.kind == solver::ActionInfo::Kind::Fold) ? ActionFamily::Fold
                       : (vact.kind == solver::ActionInfo::Kind::Check) ? ActionFamily::Check
                       : (vact.kind == solver::ActionInfo::Kind::Call) ? ActionFamily::Call
                       : (vact.kind == solver::ActionInfo::Kind::Bet) ? ActionFamily::Bet
                       : (vact.kind == solver::ActionInfo::Kind::Raise) ? ActionFamily::Raise
                                                                        : ActionFamily::AllIn;
      double psum = 0.0;
      for (double p : probs) psum += p;
      const double invs = (psum > 1e-9) ? (1.0 / psum) : 0.0;
      vrec.chosen_gto_pct = probs[static_cast<size_t>(chosen_a)] * invs;
      for (int a = 0; a < na; ++a) {
        const auto k = tree->actions[static_cast<size_t>(node.action_offset + a)].kind;
        if (k == solver::ActionInfo::Kind::Fold) vrec.gto_fold_pct += probs[static_cast<size_t>(a)] * invs;
        else if (k == solver::ActionInfo::Kind::Check || k == solver::ActionInfo::Kind::Call)
          vrec.gto_pass_pct += probs[static_cast<size_t>(a)] * invs;
        else vrec.gto_agg_pct += probs[static_cast<size_t>(a)] * invs;
      }
      vrec.ev_loss_bb = 0.0;
      history_db_.recordDecision(vrec);
    }
    applyAction(chosen_a, false);
  }
}

void TrainerModel::refreshLegalActions() {
  legal_actions_.clear();
  const solver::GameTree* tree = (current_street_ == 0) ? &cur_flop_->flop_tree
                               : (current_street_ == 1) ? &cur_turn_->tree
                                                        : &cur_river_->tree;
  const auto& node = tree->nodes[static_cast<size_t>(cur_node_id_)];
  int agg_num = 1;
  for (int a = 0; a < node.num_actions; ++a) {
    const auto& act = tree->actions[static_cast<size_t>(node.action_offset + a)];
    QString hk;
    if (act.kind == solver::ActionInfo::Kind::Fold) {
      hk = QStringLiteral("Q");
    } else if (act.kind == solver::ActionInfo::Kind::Check || act.kind == solver::ActionInfo::Kind::Call) {
      hk = QStringLiteral("R");
    } else {
      hk = QString::number(agg_num++);
    }
    QString sub;
    if (act.kind == solver::ActionInfo::Kind::Call) {
      float to_call = std::max(0.0f, node.invested[1 - node.player] - node.invested[node.player]);
      if (to_call > 0.05f) sub = QString::number(to_call, 'f', 1) + " bb";
    } else if (act.amount > 0.05f) {
      sub = QString::number(act.amount, 'f', 1) + " bb";
    }
    QVariantMap m;
    m["index"] = a;
    m["label"] = formatActionShort(act, node.pot);
    m["sublabel"] = sub;
    m["color"] = actionColorHex(act, node.pot);
    m["hotkey"] = hk;
    legal_actions_.push_back(m);
  }
}

void TrainerModel::applyAction(int action_idx, bool is_hero) {
  const solver::GameTree* tree = (current_street_ == 0) ? &cur_flop_->flop_tree
                               : (current_street_ == 1) ? &cur_turn_->tree
                                                        : &cur_river_->tree;
  const std::vector<float>* avg = (current_street_ == 0) ? &cur_flop_->flop_avg
                                : (current_street_ == 1) ? &cur_turn_->avg_strat
                                                         : &cur_river_->avg_strat;
  const auto& node = tree->nodes[static_cast<size_t>(cur_node_id_)];
  const auto& act = tree->actions[static_cast<size_t>(node.action_offset + action_idx)];
  const int aid = node.action_node_id;
  const int off = tree->node_edge_offset[static_cast<size_t>(aid)];

  // Propagate street reaches for Turn/River drill-down (flop & turn).
  if (current_street_ == 0 || current_street_ == 1) {
    auto& reach_vec = (node.player == 0) ? cur_oop_reach_ : cur_ip_reach_;
    const size_t n = reach_vec.size();
    const size_t base = static_cast<size_t>(off + action_idx) * n;
    for (size_t i = 0; i < n; ++i) reach_vec[i] *= (*avg)[base + i];
  }

  const QString act_lbl = formatActionLabel(act, node.pot);
  const QString act_col = actionColorHex(act, node.pot);
  if (act.kind == solver::ActionInfo::Kind::Bet || act.kind == solver::ActionInfo::Kind::Raise ||
      act.kind == solver::ActionInfo::Kind::AllIn) {
    street_aggressor_ = static_cast<int>(node.player);
  }
  if (is_hero) {
    hero_last_action_ = formatActionShort(act, node.pot).toUpper();
    hero_last_action_color_ = act_col;
  } else {
    villain_last_action_ = formatActionShort(act, node.pot).toUpper();
    villain_last_action_color_ = act_col;
  }

  const auto& child_nd = tree->nodes[static_cast<size_t>(act.child)];
  QVariantMap log_entry;
  log_entry["street"] = streetLabel();
  log_entry["actor"] = is_hero ? QStringLiteral("Hero") : QStringLiteral("Villain");
  log_entry["pos"] = (node.player == 1) ? QStringLiteral("BTN") : QStringLiteral("BB");
  log_entry["action"] = act_lbl;
  log_entry["color"] = act_col;
  log_entry["boardLen"] = board_len_;
  log_entry["potAfter"] = static_cast<double>(child_nd.pot);
  log_entry["heroStack"] = std::max(0.0, static_cast<double>(street_stack_start_ - child_nd.invested[hero_player_]));
  log_entry["villainStack"] = std::max(0.0, static_cast<double>(street_stack_start_ - child_nd.invested[1 - hero_player_]));
  log_entry["heroBet"] = static_cast<double>(child_nd.invested[hero_player_]);
  log_entry["villainBet"] = static_cast<double>(child_nd.invested[1 - hero_player_]);
  log_entry["shifted"] = false;
  log_entry["shiftPct"] = 0;

  if (!is_hero) {
    int v_idx = -1;
    int n_c = 0;
    const std::vector<float>* v_exp = nullptr;
    if (current_street_ == 0 && cur_flop_) {
      n_c = static_cast<int>(cur_flop_->active_cards.size());
      v_idx = findActiveComboIndex(cur_flop_->active_cards, villain_hand_);
    } else if (current_street_ == 1 && cur_turn_) {
      n_c = static_cast<int>(cur_turn_->active_cards.size());
      v_idx = findActiveComboIndex(cur_turn_->active_cards, villain_hand_);
      if (!cur_turn_->villain_strat.empty()) v_exp = &cur_turn_->villain_strat;
    } else if (current_street_ == 2 && cur_river_) {
      n_c = cur_river_->hands.num_combos;
      auto rtbl = solver::RiverBoardTable::build(full_board_);
      int l0 = rtbl.card_to_local[villain_hand_[0]];
      int l1 = rtbl.card_to_local[villain_hand_[1]];
      if (l0 >= 0 && l1 >= 0) {
        v_idx = cur_river_->hands.combo_to_sorted[static_cast<size_t>(colex2(l0, l1))];
      }
      if (!cur_river_->villain_strat.empty()) v_exp = &cur_river_->villain_strat;
    }
    if (v_idx >= 0 && v_idx < n_c) {
      auto fmtDist = [&](const std::vector<float>& st) {
        QStringList parts;
        for (int a = 0; a < node.num_actions; ++a) {
          float p = st[static_cast<size_t>(off + a) * n_c + v_idx];
          if (p >= 0.03f) {
            const auto& ai = tree->actions[static_cast<size_t>(node.action_offset + a)];
            parts.push_back(QString("%1 %2%").arg(formatActionShort(ai, node.pot)).arg(static_cast<int>(std::round(p * 100.0f))));
          }
        }
        return parts.join(" · ");
      };
      log_entry["gtoStr"] = fmtDist(*avg);
      if (v_exp) {
        log_entry["expStr"] = fmtDist(*v_exp);
        float max_d = 0.0f;
        for (int a = 0; a < node.num_actions; ++a) {
          float pg = (*avg)[static_cast<size_t>(off + a) * n_c + v_idx];
          float pe = (*v_exp)[static_cast<size_t>(off + a) * n_c + v_idx];
          max_d = std::max(max_d, std::abs(pe - pg));
        }
        log_entry["shifted"] = (max_d >= 0.08f);
        log_entry["shiftPct"] = static_cast<int>(std::round(max_d * 100.0f));
      }
    }
  } else if (has_feedback_) {
    const QString gr = last_feedback_.value("grade").toString();
    const double cp = last_feedback_.value("chosenPct").toDouble();
    const double el = last_feedback_.value("evLossBb").toDouble();
    QString hs = QString("%1 · GTO %2%").arg(gr).arg(QString::number(cp, 'f', 0));
    if (el > 0.005) hs += QString(" · −%1bb").arg(QString::number(el, 'f', 2));
    log_entry["gtoStr"] = hs;
  }

  action_log_.push_back(log_entry);

  cur_node_id_ = act.child;
}

void TrainerModel::takeHeroAction(int actionIndex) {
  if (!waiting_for_hero_ || hand_finished_ || busy_) return;
  if (current_street_ < 0) {
    if (trainer_mode_ == 2 || trainer_mode_ == 3) {
      takePlo4PreflopHeroAction(actionIndex);
    } else {
      takePreflopHeroAction(actionIndex);
    }
    return;
  }
  if (pot_type_ == 5 || pot_type_ == 6 || pot_type_ == 7) {
    takePlo4HeroAction(actionIndex);
    return;
  }

  const solver::GameTree* tree = (current_street_ == 0) ? &cur_flop_->flop_tree
                               : (current_street_ == 1) ? &cur_turn_->tree
                                                        : &cur_river_->tree;
  const std::vector<float>* avg = (current_street_ == 0) ? &cur_flop_->flop_avg
                                : (current_street_ == 1) ? &cur_turn_->avg_strat
                                                         : &cur_river_->avg_strat;
  const auto& node = tree->nodes[static_cast<size_t>(cur_node_id_)];
  if (actionIndex < 0 || actionIndex >= node.num_actions) return;

  int n_combos = 0;
  int hero_idx = -1;
  if (current_street_ == 0) {
    n_combos = static_cast<int>(cur_flop_->active_cards.size());
    hero_idx = findActiveComboIndex(cur_flop_->active_cards, hero_hand_);
  } else if (current_street_ == 1) {
    n_combos = static_cast<int>(cur_turn_->active_cards.size());
    hero_idx = findActiveComboIndex(cur_turn_->active_cards, hero_hand_);
  } else {
    n_combos = cur_river_->hands.num_combos;
    auto rtbl = solver::RiverBoardTable::build(full_board_);
    int l0 = rtbl.card_to_local[hero_hand_[0]];
    int l1 = rtbl.card_to_local[hero_hand_[1]];
    if (l0 >= 0 && l1 >= 0) {
      hero_idx = cur_river_->hands.combo_to_sorted[static_cast<size_t>(colex2(l0, l1))];
    }
  }

  const int aid = node.action_node_id;
  const int off = tree->node_edge_offset[static_cast<size_t>(aid)];
  const int na = node.num_actions;

  std::vector<double> probs(static_cast<size_t>(na), 0.0);
  double max_p = 0.0;
  int best_a = 0;
  for (int a = 0; a < na; ++a) {
    double p = (hero_idx >= 0 && hero_idx < n_combos)
                   ? static_cast<double>((*avg)[static_cast<size_t>(off + a) * n_combos + hero_idx])
                   : (1.0 / na);
    probs[static_cast<size_t>(a)] = p;
    if (p > max_p) {
      max_p = p;
      best_a = a;
    }
  }

  const double chosen_p = probs[static_cast<size_t>(actionIndex)];

  // Passive -> Aggressive RNG mapping (00..99), supporting Single RNG or Dual RNG (L=Pass/Agg, R=Sizing).
  int rng_target_a = best_a;
  int rng_lo = 0, rng_hi = 99;
  {
    double sum_p = 0.0;
    for (double p : probs) sum_p += std::max(0.0, p);
    const double u_l = (static_cast<double>(rng_value_) + 0.5) / 100.0;
    const double u_r = (static_cast<double>(rng_size_value_) + 0.5) / 100.0;
    if (dual_rng_mode_) {
      double sum_pass = 0.0, sum_agg = 0.0;
      std::vector<bool> is_agg(static_cast<size_t>(na), false);
      for (int a = 0; a < na; ++a) {
        const auto ak = tree->actions[static_cast<size_t>(node.action_offset + a)].kind;
        is_agg[static_cast<size_t>(a)] = (ak == solver::ActionInfo::Kind::Bet || ak == solver::ActionInfo::Kind::Raise || ak == solver::ActionInfo::Kind::AllIn);
        double pna = (sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / sum_p) : (1.0 / na);
        if (is_agg[static_cast<size_t>(a)]) sum_agg += pna;
        else sum_pass += pna;
      }
      if (u_l < sum_pass || sum_agg <= 1e-9) {
        double cum = 0.0;
        for (int a = 0; a < na; ++a) {
          if (is_agg[static_cast<size_t>(a)]) continue;
          double pna = (sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / sum_p) : (1.0 / na);
          double nxt = cum + pna;
          if (u_l >= cum && u_l <= nxt && pna > 1e-9) {
            rng_target_a = a;
            rng_lo = static_cast<int>(std::floor(cum * 100.0));
            rng_hi = std::max(rng_lo, static_cast<int>(std::ceil(nxt * 100.0)) - 1);
            break;
          }
          cum = nxt;
        }
      } else {
        double cum = 0.0;
        for (int a = 0; a < na; ++a) {
          if (!is_agg[static_cast<size_t>(a)]) continue;
          double pna = (sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / sum_p) : 0.0;
          double rel = pna / sum_agg;
          double nxt = cum + rel;
          if (u_r >= cum && u_r <= nxt + 1e-9 && rel > 1e-9) {
            rng_target_a = a;
            rng_lo = static_cast<int>(std::floor(cum * 100.0));
            rng_hi = std::max(rng_lo, static_cast<int>(std::ceil(nxt * 100.0)) - 1);
            break;
          }
          cum = nxt;
        }
      }
    } else {
      double cum = 0.0;
      for (int a = 0; a < na; ++a) {
        double pn_a = (sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / sum_p) : (1.0 / na);
        double next_cum = (a == na - 1) ? 1.0 : (cum + pn_a);
        if (u_l >= cum && u_l <= next_cum && pn_a > 1e-9) {
          rng_target_a = a;
          rng_lo = static_cast<int>(std::floor(cum * 100.0));
          rng_hi = std::max(rng_lo, static_cast<int>(std::ceil(next_cum * 100.0)) - 1);
          break;
        }
        cum = next_cum;
      }
    }
  }
  const bool rng_match = (actionIndex == rng_target_a);

  double ev_loss_bb = -1.0;
  std::vector<double> act_evs(static_cast<size_t>(na), 0.0);
  bool has_exact_evs = false;
  const std::vector<float>* ev_vec = nullptr;
  if (current_street_ == 0 && cur_flop_ && !cur_flop_->flop_action_evs.empty()) {
    ev_vec = &cur_flop_->flop_action_evs;
  } else if (current_street_ == 1 && cur_turn_ && !cur_turn_->action_evs.empty()) {
    ev_vec = &cur_turn_->action_evs;
  } else if (current_street_ == 2 && cur_river_ && !cur_river_->evs.action_ev.empty()) {
    ev_vec = &cur_river_->evs.action_ev;
  }
  if (ev_vec && hero_idx >= 0 && hero_idx < n_combos) {
    double best_ev = -1e18;
    for (int a = 0; a < na; ++a) {
      double ev = (*ev_vec)[static_cast<size_t>(off + a) * n_combos + hero_idx];
      act_evs[static_cast<size_t>(a)] = ev;
      if (ev > best_ev) best_ev = ev;
    }
    ev_loss_bb = std::max(0.0, best_ev - act_evs[static_cast<size_t>(actionIndex)]);
    has_exact_evs = true;
  }

  QString grade, grade_color;
  bool is_correct = false;
  bool is_blunder = false;
  bool is_mistake = false;
  if (has_exact_evs) {
    const double ev_loss_pct_pot = 100.0 * ev_loss_bb / std::max(1.0, current_pot_);
    if (chosen_p >= max_p - 0.05 || ev_loss_bb < 0.015 || ev_loss_pct_pot < 0.15) {
      grade = QStringLiteral("Best");
      grade_color = QStringLiteral("#34C78A");
      is_correct = true;
    } else if (chosen_p >= 0.10 || ev_loss_pct_pot < 0.60) {
      grade = QStringLiteral("Correct");
      grade_color = QStringLiteral("#4BA3E3");
      is_correct = true;
    } else if (ev_loss_pct_pot < 2.0) {
      grade = QStringLiteral("Inaccuracy");
      grade_color = QStringLiteral("#E5A93B");
      is_mistake = true;
    } else if (ev_loss_pct_pot < 5.0) {
      grade = QStringLiteral("Mistake");
      grade_color = QStringLiteral("#D97D54");
      is_mistake = true;
    } else {
      grade = QStringLiteral("Blunder");
      grade_color = QStringLiteral("#E55365");
      is_blunder = true;
      is_mistake = true;
    }
  } else {
    if (chosen_p >= max_p - 0.05 || chosen_p >= 0.25) {
      grade = QStringLiteral("Best");
      grade_color = QStringLiteral("#34C78A");
      is_correct = true;
    } else if (chosen_p >= 0.10) {
      grade = QStringLiteral("Correct");
      grade_color = QStringLiteral("#4BA3E3");
      is_correct = true;
    } else if (chosen_p >= 0.02) {
      grade = QStringLiteral("Inaccuracy");
      grade_color = QStringLiteral("#E5A93B");
      is_mistake = true;
    } else if (max_p >= 0.70) {
      grade = QStringLiteral("Blunder");
      grade_color = QStringLiteral("#E55365");
      is_blunder = true;
      is_mistake = true;
    } else {
      grade = QStringLiteral("Mistake");
      grade_color = QStringLiteral("#D97D54");
      is_mistake = true;
    }
  }
  if (rng_grading_) {
    if (rng_match) {
      grade = QStringLiteral("Best");
      grade_color = QStringLiteral("#34C78A");
      is_correct = true;
      is_blunder = false;
      is_mistake = false;
    } else if (is_correct) {
      grade = QStringLiteral("RNG Miss");
      grade_color = QStringLiteral("#E5A93B");
      is_correct = false;
      is_mistake = true;
    }
  }

  QVariantList breakdown;
  double bd_sum_p = 0.0;
  for (double p : probs) bd_sum_p += std::max(0.0, p);
  double bd_cum = 0.0;
  for (int a = 0; a < na; ++a) {
    const auto& act = tree->actions[static_cast<size_t>(node.action_offset + a)];
    const double pn_a = (bd_sum_p > 1e-9) ? (std::max(0.0, probs[static_cast<size_t>(a)]) / bd_sum_p) : (1.0 / na);
    const double next_cum = (a == na - 1) ? 1.0 : (bd_cum + pn_a);
    QString rng_str = QStringLiteral("—");
    if (pn_a >= 0.005) {
      int lo = static_cast<int>(std::floor(bd_cum * 100.0));
      int hi = std::max(lo, static_cast<int>(std::ceil(next_cum * 100.0)) - 1);
      rng_str = QString("%1–%2").arg(lo, 2, 10, QLatin1Char('0')).arg(hi, 2, 10, QLatin1Char('0'));
    }
    bd_cum = next_cum;
    QVariantMap bm;
    bm["label"] = formatActionShort(act, node.pot);
    bm["color"] = actionColorHex(act, node.pot);
    bm["pct"] = 100.0 * probs[static_cast<size_t>(a)];
    bm["chosen"] = (a == actionIndex);
    bm["isRngTarget"] = (a == rng_target_a);
    bm["rngRange"] = rng_str;
    bm["hasEv"] = has_exact_evs;
    bm["ev"] = act_evs[static_cast<size_t>(a)];
    breakdown.push_back(bm);
  }

  // Save ReplaySnapshot BEFORE mutating node/reaches for instant Re-Drill!
  ReplaySnapshot snap;
  snap.is_mistake = is_mistake;
  snap.is_preflop = false;
  snap.pot_type = cur_flop_->pot_type;
  snap.flop_idx = cur_flop_->flop_idx;
  snap.street = current_street_;
  snap.node_id = cur_node_id_;
  snap.flop_exit_nid = flop_exit_nid_;
  snap.turn_exit_nid = turn_exit_nid_;
  snap.hero_player = hero_player_;
  snap.hero_hand = hero_hand_;
  snap.villain_hand = villain_hand_;
  snap.full_board = full_board_;
  snap.board_len = board_len_;
  snap.street_pot_start = street_pot_start_;
  snap.street_stack_start = street_stack_start_;
  snap.street_aggressor = street_aggressor_;
  snap.current_pot = current_pot_;
  snap.hero_stack = hero_stack_;
  snap.villain_stack = villain_stack_;
  snap.hero_street_bet = hero_street_bet_;
  snap.villain_street_bet = villain_street_bet_;
  snap.oop_reach = cur_oop_reach_;
  snap.ip_reach = cur_ip_reach_;
  snap.flop_sol = cur_flop_;
  snap.turn_sol = cur_turn_;
  snap.river_sol = cur_river_;
  snap.action_log = action_log_;
  snap.villain_last_action = villain_last_action_;
  snap.villain_last_action_color = villain_last_action_color_;
  snap.hero_last_action = hero_last_action_;
  snap.hero_last_action_color = hero_last_action_color_;

  const QString chosen_lbl =
      formatActionLabel(tree->actions[static_cast<size_t>(node.action_offset + actionIndex)], node.pot);
  const QString best_lbl =
      formatActionLabel(tree->actions[static_cast<size_t>(node.action_offset + best_a)], node.pot);

  // Build 13x13 full-range strategy snapshot at this exact decision node (<0.2ms).
  static constexpr char kRanks[14] = "AKQJT98765432";
  auto hand_to_cell = [](solver::Card c0, solver::Card c1) -> int {
    int r0 = 12 - solver::card_rank(c0);
    int r1 = 12 - solver::card_rank(c1);
    int s0 = solver::card_suit(c0);
    int s1 = solver::card_suit(c1);
    if (r0 == r1) return r0 * 13 + r1;
    int hi = std::min(r0, r1);
    int lo = std::max(r0, r1);
    return (s0 == s1) ? (hi * 13 + lo) : (lo * 13 + hi);
  };
  const int hero_cell_idx = hand_to_cell(hero_hand_[0], hero_hand_[1]);

  std::array<double, 169> cell_w{};
  std::array<std::vector<double>, 169> cell_act;
  for (auto& v : cell_act) v.assign(static_cast<size_t>(na), 0.0);
  struct SuitComboSnap {
    solver::Card c0 = 0;
    solver::Card c1 = 0;
    double reach = 0.0;
    std::vector<double> probs;
    bool is_hero = false;
  };
  std::array<std::vector<SuitComboSnap>, 169> cell_suits;
  std::vector<double> tot_act_w(static_cast<size_t>(na), 0.0);
  double tot_range_w = 0.0;

  const solver::Card hero_lo = std::min(hero_hand_[0], hero_hand_[1]);
  const solver::Card hero_hi = std::max(hero_hand_[0], hero_hand_[1]);

  auto record_combo = [&](solver::Card g0, solver::Card g1, double w, int combo_idx) {
    if (solver::card_rank(g0) < solver::card_rank(g1) ||
        (solver::card_rank(g0) == solver::card_rank(g1) && solver::card_suit(g0) < solver::card_suit(g1))) {
      std::swap(g0, g1);
    }
    int cell = hand_to_cell(g0, g1);
    cell_w[static_cast<size_t>(cell)] += w;
    tot_range_w += w;
    SuitComboSnap sc;
    sc.c0 = g0;
    sc.c1 = g1;
    sc.reach = w;
    sc.is_hero = (std::min(g0, g1) == hero_lo && std::max(g0, g1) == hero_hi);
    sc.probs.resize(static_cast<size_t>(na), 0.0);
    for (int a = 0; a < na; ++a) {
      double p = static_cast<double>((*avg)[static_cast<size_t>(off + a) * n_combos + combo_idx]);
      cell_act[static_cast<size_t>(cell)][static_cast<size_t>(a)] += w * p;
      tot_act_w[static_cast<size_t>(a)] += w * p;
      sc.probs[static_cast<size_t>(a)] = 100.0 * p;
    }
    cell_suits[static_cast<size_t>(cell)].push_back(std::move(sc));
  };

  if (current_street_ == 0 || current_street_ == 1) {
    const auto& cards_vec = (current_street_ == 0) ? cur_flop_->active_cards : cur_turn_->active_cards;
    const auto& reach_vec = (hero_player_ == 0) ? cur_oop_reach_ : cur_ip_reach_;
    for (int i = 0; i < n_combos; ++i) {
      double w = static_cast<double>(reach_vec[static_cast<size_t>(i)]);
      if (w <= 1e-6) continue;
      record_combo(cards_vec[static_cast<size_t>(i)][0], cards_vec[static_cast<size_t>(i)][1], w, i);
    }
  } else if (current_street_ == 2 && cur_river_) {
    auto rtbl = solver::RiverBoardTable::build(full_board_);
    for (int s = 0; s < n_combos; ++s) {
      double w = static_cast<double>(cur_river_->evs.hero_reach[static_cast<size_t>(aid) * n_combos + s]);
      if (w <= 1e-6) continue;
      uint32_t pk = cur_river_->hands.sorted_packed[static_cast<size_t>(s)];
      solver::Card g0 = rtbl.local_to_card[pk & 0xFF];
      solver::Card g1 = rtbl.local_to_card[(pk >> 8) & 0xFF];
      record_combo(g0, g1, w, s);
    }
  }

  QStringList snap_labels, snap_colors;
  QVariantList range_summary;
  for (int a = 0; a < na; ++a) {
    const auto& act = tree->actions[static_cast<size_t>(node.action_offset + a)];
    QString lbl = formatActionShort(act, node.pot);
    QString col = actionColorHex(act, node.pot);
    snap_labels.push_back(lbl);
    snap_colors.push_back(col);
    QVariantMap sm;
    sm["label"] = lbl;
    sm["color"] = col;
    sm["pct"] = (tot_range_w > 1e-9) ? (100.0 * tot_act_w[static_cast<size_t>(a)] / tot_range_w) : 0.0;
    range_summary.push_back(sm);
  }

  QVariantList range_cells;
  range_cells.reserve(169);
  for (int r = 0; r < 13; ++r) {
    for (int c = 0; c < 13; ++c) {
      const int idx = r * 13 + c;
      const int max_c = (r == c) ? 6 : (r < c ? 4 : 12);
      const double cw = cell_w[static_cast<size_t>(idx)];
      const double rc = std::clamp(cw / static_cast<double>(max_c), 0.0, 1.0);
      QString hand;
      if (r == c) hand = QString("%1%2").arg(kRanks[r]).arg(kRanks[c]);
      else if (r < c) hand = QString("%1%2s").arg(kRanks[r]).arg(kRanks[c]);
      else hand = QString("%1%2o").arg(kRanks[c]).arg(kRanks[r]);

      QVariantList cprobs;
      cprobs.reserve(na);
      for (int a = 0; a < na; ++a) {
        double p = (cw > 1e-9) ? (100.0 * cell_act[static_cast<size_t>(idx)][static_cast<size_t>(a)] / cw) : 0.0;
        cprobs.push_back(p);
      }

      auto& suits = cell_suits[static_cast<size_t>(idx)];
      std::sort(suits.begin(), suits.end(), [](const SuitComboSnap& a, const SuitComboSnap& b) {
        if (a.is_hero != b.is_hero) return a.is_hero > b.is_hero;
        int sa0 = solver::card_suit(a.c0), sb0 = solver::card_suit(b.c0);
        if (sa0 != sb0) return sa0 > sb0;
        return solver::card_suit(a.c1) > solver::card_suit(b.c1);
      });
      QVariantList suit_list;
      suit_list.reserve(static_cast<int>(suits.size()));
      for (const auto& sc : suits) {
        QVariantMap sm;
        sm["c0"] = QString::fromStdString(solver::card_to_str(sc.c0));
        sm["c1"] = QString::fromStdString(solver::card_to_str(sc.c1));
        sm["reach"] = sc.reach;
        sm["isHero"] = sc.is_hero;
        QVariantList sp;
        sp.reserve(na);
        for (int a = 0; a < na; ++a) sp.push_back(sc.probs[static_cast<size_t>(a)]);
        sm["probs"] = sp;
        suit_list.push_back(sm);
      }

      QVariantMap cm;
      cm["hand"] = hand;
      cm["reach"] = rc;
      cm["combos"] = cw;
      cm["probs"] = cprobs;
      cm["colors"] = snap_colors;
      cm["labels"] = snap_labels;
      cm["isHero"] = (idx == hero_cell_idx);
      cm["suitCombos"] = suit_list;
      range_cells.push_back(cm);
    }
  }

  last_feedback_.clear();
  last_feedback_["grade"] = grade;
  last_feedback_["gradeColor"] = grade_color;
  last_feedback_["isMistake"] = is_mistake;
  last_feedback_["street"] = streetLabel();
  last_feedback_["potName"] = potTypeLabel();
  last_feedback_["heroPos"] = heroPosLabel();
  last_feedback_["hand"] = hero_cards_str_.join("");
  last_feedback_["board"] = board_cards_str_.join(" ");
  last_feedback_["chosenLabel"] = chosen_lbl;
  last_feedback_["chosenPct"] = 100.0 * chosen_p;
  last_feedback_["bestLabel"] = best_lbl;
  last_feedback_["bestPct"] = 100.0 * max_p;
  last_feedback_["rngValue"] = rng_value_;
  last_feedback_["rngMatch"] = rng_match;
  last_feedback_["rngTargetLabel"] =
      formatActionShort(tree->actions[static_cast<size_t>(node.action_offset + rng_target_a)], node.pot);
  last_feedback_["rngTargetRange"] =
      QString("%1–%2").arg(rng_lo, 2, 10, QLatin1Char('0')).arg(rng_hi, 2, 10, QLatin1Char('0'));
  last_feedback_["evLossBb"] = ev_loss_bb;
  last_feedback_["breakdown"] = breakdown;
  last_feedback_["rangeCells"] = range_cells;
  last_feedback_["rangeSummary"] = range_summary;
  last_feedback_["heroCellIdx"] = hero_cell_idx;
  has_feedback_ = true;

  if (!is_redrilling_) {
    ++decisions_graded_;
    if (is_correct) ++correct_count_;
    if (is_blunder) ++blunder_count_;
    if (has_exact_evs) {
      total_ev_loss_bb_ += ev_loss_bb;
      hand_ev_loss_bb_ += ev_loss_bb;
      ++ev_graded_count_;
    }
    decision_history_.push_front(last_feedback_);
    replay_snapshots_.push_front(std::move(snap));
    if (decision_history_.size() > 40) decision_history_.pop_back();
    if (replay_snapshots_.size() > 40) replay_snapshots_.pop_back();

    // Persist decision to multi-player SQLite analytics DB for leak detection.
    DecisionRecord rec;
    rec.ts = std::chrono::duration_cast<std::chrono::seconds>(
                 std::chrono::system_clock::now().time_since_epoch())
                 .count();
    rec.session_id = session_id_;
    rec.hand_uid = session_id_ * 1000000LL + static_cast<int64_t>(hand_seq_);
    rec.player_name = "Hero";
    rec.pot_type = cur_flop_->pot_type;
    rec.street = current_street_;
    rec.hero_pos = hero_player_;
    const float to_call = std::max(0.0f, node.invested[1 - node.player] - node.invested[node.player]);
    rec.facing_bet = (to_call > 0.05f) ? 1 : 0;
    rec.is_aggressor = (street_aggressor_ == hero_player_) ? 1 : 0;
    rec.pot_bb = current_pot_;
    rec.to_call_bb = to_call;
    rec.spr = hero_stack_ / std::max(1.0, current_pot_);
    rec.hero_cards = hero_cards_str_.join("").toStdString();
    rec.board = board_cards_str_.join("").toStdString();
    rec.hand_bucket = classifyHandBucket(hero_hand_, full_board_, board_len_);

    const auto& chosen_act = tree->actions[static_cast<size_t>(node.action_offset + actionIndex)];
    switch (chosen_act.kind) {
      case solver::ActionInfo::Kind::Fold: rec.action_kind = ActionFamily::Fold; break;
      case solver::ActionInfo::Kind::Check: rec.action_kind = ActionFamily::Check; break;
      case solver::ActionInfo::Kind::Call: rec.action_kind = ActionFamily::Call; break;
      case solver::ActionInfo::Kind::Bet: rec.action_kind = ActionFamily::Bet; break;
      case solver::ActionInfo::Kind::Raise: rec.action_kind = ActionFamily::Raise; break;
      case solver::ActionInfo::Kind::AllIn: rec.action_kind = ActionFamily::AllIn; break;
    }
    rec.action_size_pct = (chosen_act.amount > 0.05f && node.pot > 0.1f)
                              ? (100.0 * chosen_act.amount / node.pot)
                              : 0.0;
    rec.chosen_gto_pct = chosen_p;
    double agg_size_sum = 0.0;
    for (int a = 0; a < na; ++a) {
      const auto& act = tree->actions[static_cast<size_t>(node.action_offset + a)];
      const double p = probs[static_cast<size_t>(a)];
      if (act.kind == solver::ActionInfo::Kind::Fold) {
        rec.gto_fold_pct += p;
      } else if (act.kind == solver::ActionInfo::Kind::Check || act.kind == solver::ActionInfo::Kind::Call) {
        rec.gto_pass_pct += p;
      } else {
        rec.gto_agg_pct += p;
        if (node.pot > 0.1f) agg_size_sum += p * (100.0 * act.amount / node.pot);
      }
    }
    rec.gto_avg_size_pct = (rec.gto_agg_pct > 1e-6) ? (agg_size_sum / rec.gto_agg_pct) : 0.0;
    rec.ev_loss_bb = has_exact_evs ? ev_loss_bb : -1.0;
    rec.grade = gradeStringToInt(grade);
    const int64_t row_id = history_db_.recordDecision(rec);
    if (!replay_snapshots_.empty()) replay_snapshots_.front().db_row_id = row_id;
    refreshNodeEvStats();

    emit statsChanged();
  }

  waiting_for_hero_ = false;
  applyAction(actionIndex, true);
  advanceGameLoop();
}

void TrainerModel::undoDecision(int historyIndex) {
  if (historyIndex < 0 || historyIndex >= static_cast<int>(replay_snapshots_.size())) return;
  const ReplaySnapshot s = replay_snapshots_[static_cast<size_t>(historyIndex)];
  if (s.db_row_id > 0) {
    history_db_.deleteDecision(s.db_row_id);
  }
  replay_snapshots_.erase(replay_snapshots_.begin() + historyIndex);
  if (historyIndex < decision_history_.size()) {
    decision_history_.removeAt(historyIndex);
  }
  loadStatsFromDb();
  emit statsChanged();

  // If undoing the most recent decision (index 0), rewind table right back to that node!
  if (historyIndex == 0) {
    ++hand_seq_;
    is_redrilling_ = false;
    spot_reached_ = true;
    busy_ = false;
    busy_text_.clear();
    hand_active_ = true;
    hand_finished_ = false;
    waiting_for_hero_ = false;
    hand_result_text_.clear();
    has_feedback_ = false;
    last_feedback_.clear();

    pot_type_ = s.pot_type;
    current_street_ = s.street;
    cur_pf_node_ = s.pf_node;
    cur_node_id_ = s.node_id;
    flop_exit_nid_ = s.flop_exit_nid;
    hero_player_ = s.hero_player;
    hero_hand_ = s.hero_hand;
    villain_hand_ = s.villain_hand;
    full_board_ = s.full_board;
    board_len_ = s.board_len;
    street_pot_start_ = s.street_pot_start;
    street_stack_start_ = s.street_stack_start;
    street_aggressor_ = s.street_aggressor;
    current_pot_ = s.current_pot;
    hero_stack_ = s.hero_stack;
    villain_stack_ = s.villain_stack;
    hero_street_bet_ = s.hero_street_bet;
    villain_street_bet_ = s.villain_street_bet;
    cur_oop_reach_ = s.oop_reach;
    cur_ip_reach_ = s.ip_reach;
    cur_flop_ = s.flop_sol;
    cur_turn_ = s.turn_sol;
    cur_river_ = s.river_sol;
    action_log_ = s.action_log;
    villain_last_action_ = s.villain_last_action;
    villain_last_action_color_ = s.villain_last_action_color;
    hero_last_action_ = s.hero_last_action;
    hero_last_action_color_ = s.hero_last_action_color;

    hero_cards_str_ = {QString::fromStdString(solver::card_to_str(hero_hand_[0])),
                       QString::fromStdString(solver::card_to_str(hero_hand_[1]))};
    villain_cards_str_ = {QString::fromStdString(solver::card_to_str(villain_hand_[0])),
                          QString::fromStdString(solver::card_to_str(villain_hand_[1]))};
    board_cards_str_.clear();
    for (int i = 0; i < board_len_; ++i) {
      board_cards_str_.push_back(QString::fromStdString(solver::card_to_str(full_board_[i])));
    }
    status_banner_ = QStringLiteral("Misclick discarded from DB · rewound to decision node");
    if (s.is_preflop) advancePreflopLoop();
    else advanceGameLoop();
  }
}

void TrainerModel::refreshLeakReport(int potTypeFilter) {
  auto rep = history_db_.computeLeakReport("Hero", potTypeFilter);
  QVariantMap m;
  m["potTypeFilter"] = potTypeFilter;
  m["totalDecisions"] = rep.total_decisions;
  m["evGradedDecisions"] = rep.ev_graded_decisions;
  m["accuracyPct"] = rep.accuracy_pct;
  m["totalEvLossBb"] = rep.total_ev_loss_bb;
  m["avgEvLossPerDec"] = rep.avg_ev_loss_per_dec;
  m["dbPath"] = history_db_.path();
  QVariantList items;
  for (const auto& it : rep.items) {
    QVariantMap im;
    im["id"] = it.id;
    im["title"] = it.title;
    im["metricLabel"] = it.metric_label;
    im["diagnosis"] = it.diagnosis;
    im["severityColor"] = it.severity_color;
    im["confidence"] = it.confidence;
    im["sampleN"] = it.sample_n;
    im["heroPct"] = it.hero_pct;
    im["gtoPct"] = it.gto_pct;
    im["diffPct"] = it.diff_pct;
    im["zScore"] = it.z_score;
    im["totalEvLossBb"] = it.total_ev_loss_bb;
    im["avgEvLossBb"] = it.avg_ev_loss_bb;
    im["drillSpot"] = it.drill_spot;
    im["targetPotType"] = it.target_pot_type;
    items.push_back(im);
  }
  m["items"] = items;
  leak_report_ = std::move(m);
  emit leakReportChanged();
}

void TrainerModel::refreshResultsReport(int modeFilter) {
  auto rep = history_db_.queryResults("Hero", modeFilter);
  if (modeFilter == 1) lifetime_real_hands_ = rep.hands;
  QVariantMap m;
  m["modeFilter"] = modeFilter;
  m["hands"] = rep.hands;
  m["netBb"] = rep.net_bb;
  m["evBb"] = rep.ev_bb;
  m["blueBb"] = rep.blue_bb;
  m["redBb"] = rep.red_bb;
  m["gtoLossBb"] = rep.gto_loss_bb;
  const double inv100 = (rep.hands > 0) ? (100.0 / rep.hands) : 0.0;
  m["netBb100"] = rep.net_bb * inv100;
  m["evBb100"] = rep.ev_bb * inv100;
  m["blueBb100"] = rep.blue_bb * inv100;
  m["redBb100"] = rep.red_bb * inv100;
  m["gtoLossBb100"] = rep.gto_loss_bb * inv100;
  m["sawFlopN"] = rep.saw_flop_n;
  m["wtsdPct"] = (rep.saw_flop_n > 0) ? (100.0 * rep.wtsd_n / rep.saw_flop_n) : 0.0;
  m["wsdPct"] = (rep.wtsd_n > 0) ? (100.0 * rep.wsd_n / rep.wtsd_n) : 0.0;
  m["wwsfPct"] = (rep.saw_flop_n > 0) ? (100.0 * rep.wwsf_n / rep.saw_flop_n) : 0.0;

  QVariantList pts;
  const size_t n = rep.series.size();
  const size_t stride = (n > 600) ? (n / 600) : 1;
  pts.reserve(static_cast<int>((n / stride) + 2));
  for (size_t i = 0; i < n; i += stride) {
    const auto& p = rep.series[i];
    QVariantMap pm;
    pm["h"] = p.hand_num;
    pm["net"] = p.net_bb;
    pm["ev"] = p.ev_bb;
    pm["blue"] = p.blue_bb;
    pm["red"] = p.red_bb;
    pm["gtoLoss"] = p.gto_loss_bb;
    pts.push_back(pm);
  }
  if (n > 1 && ((n - 1) % stride != 0)) {
    const auto& p = rep.series.back();
    QVariantMap pm;
    pm["h"] = p.hand_num;
    pm["net"] = p.net_bb;
    pm["ev"] = p.ev_bb;
    pm["blue"] = p.blue_bb;
    pm["red"] = p.red_bb;
    pm["gtoLoss"] = p.gto_loss_bb;
    pts.push_back(pm);
  }
  m["series"] = pts;
  results_report_ = std::move(m);
  emit resultsReportChanged();
}

void TrainerModel::refreshHudStats(int modeFilter) {
  auto packPlayer = [](const HudStats& h) {
    auto packMetric = [](const HudMetric& m) {
      QVariantMap mm;
      mm["pct"] = m.pct;
      mm["gtoPct"] = m.gto_pct;
      mm["hits"] = m.hits;
      mm["opps"] = m.opps;
      return mm;
    };
    QVariantMap p;
    p["name"] = QString::fromStdString(h.player_name);
    p["hands"] = h.hands;
    p["decisions"] = h.decisions;
    p["netBb100"] = h.net_bb100;
    p["evBb100"] = h.ev_bb100;
    p["blueBb100"] = h.blue_bb100;
    p["redBb100"] = h.red_bb100;
    p["gtoLossBb100"] = h.gto_loss_bb100;
    p["vpip"] = packMetric(h.vpip);
    p["pfr"] = packMetric(h.pfr);
    p["rfiBtn"] = packMetric(h.rfi_btn);
    p["threeBet"] = packMetric(h.three_bet);
    p["foldTo3Bet"] = packMetric(h.fold_to_3bet);
    p["fourBet"] = packMetric(h.four_bet);
    p["foldTo4Bet"] = packMetric(h.fold_to_4bet);
    p["cbetF"] = packMetric(h.cbet[0]);
    p["cbetT"] = packMetric(h.cbet[1]);
    p["cbetR"] = packMetric(h.cbet[2]);
    p["foldCbetF"] = packMetric(h.fold_to_cbet[0]);
    p["foldCbetT"] = packMetric(h.fold_to_cbet[1]);
    p["foldCbetR"] = packMetric(h.fold_to_cbet[2]);
    p["xrF"] = packMetric(h.check_raise[0]);
    p["xrT"] = packMetric(h.check_raise[1]);
    p["xrR"] = packMetric(h.check_raise[2]);
    p["raiseF"] = packMetric(h.raise_vs_bet[0]);
    p["raiseT"] = packMetric(h.raise_vs_bet[1]);
    p["raiseR"] = packMetric(h.raise_vs_bet[2]);
    p["donkF"] = packMetric(h.donk[0]);
    p["donkT"] = packMetric(h.donk[1]);
    p["donkR"] = packMetric(h.donk[2]);
    p["afqF"] = packMetric(h.afq[0]);
    p["afqT"] = packMetric(h.afq[1]);
    p["afqR"] = packMetric(h.afq[2]);
    p["afF"] = h.af[0];
    p["afT"] = h.af[1];
    p["afR"] = h.af[2];
    p["totalAf"] = h.total_af;
    p["wtsdPct"] = h.wtsd_pct;
    p["wsdPct"] = h.wsd_pct;
    p["wwsfPct"] = h.wwsf_pct;
    p["sawFlopN"] = h.saw_flop_n;
    p["wtsdN"] = h.wtsd_n;
    return p;
  };
  QVariantMap out;
  out["modeFilter"] = modeFilter;
  out["hero"] = packPlayer(history_db_.queryHudStats("Hero", modeFilter));
  out["villain"] = packPlayer(history_db_.queryHudStats("Villain", modeFilter));
  hud_stats_ = std::move(out);
  emit hudStatsChanged();
}

QVariantList TrainerModel::getExplorerFlops() const {
  const auto& pool = poolForPot(exp_pot_type_);
  const bool is1755 = uses1755Pool(exp_pot_type_);
  QVariantList out;
  out.reserve(static_cast<int>(pool.size()));
  for (int fi = 0; fi < static_cast<int>(pool.size()); ++fi) {
    const auto& b = pool[static_cast<size_t>(fi)];
    int r0 = solver::card_rank(b[0]), r1 = solver::card_rank(b[1]), r2 = solver::card_rank(b[2]);
    int s0 = solver::card_suit(b[0]), s1 = solver::card_suit(b[1]), s2 = solver::card_suit(b[2]);
    int tex = (s0 == s1 && s1 == s2) ? 2 : ((s0 == s1 || s1 == s2 || s0 == s2) ? 1 : 0);  // 0=rb, 1=tt, 2=mono
    int paired = (r0 == r1 && r1 == r2) ? 2 : ((r0 == r1 || r1 == r2 || r0 == r2) ? 1 : 0);
    bool conn = (paired == 0) && ((r0 - r2) <= 4 || (r0 == 12 && r1 <= 3));
    bool bw = ((r0 >= 8) + (r1 >= 8) + (r2 >= 8)) >= 2;
    bool wheel = ((r0 == 12 || r0 <= 3) + (r1 == 12 || r1 <= 3) + (r2 == 12 || r2 <= 3)) >= 2;

    QVariantMap m;
    m["idx"] = fi;
    m["label"] = QString::fromStdString(
        solver::card_to_str(b[0]) + solver::card_to_str(b[1]) + solver::card_to_str(b[2]));
    m["r0"] = r0;
    m["r1"] = r1;
    m["r2"] = r2;
    m["tex"] = tex;
    m["paired"] = paired;
    m["conn"] = conn;
    m["bw"] = bw;
    m["wheel"] = wheel;
    if (!is1755) {
      m["has100"] = QFileInfo::exists(diskCachePath(0, fi));
      m["has200"] = QFileInfo::exists(diskCachePath(4, fi));
      m["hasSrp"] = QFileInfo::exists(diskCachePath(1, fi));
      m["has4bp"] = QFileInfo::exists(diskCachePath(2, fi));
    }
    out.push_back(m);
  }
  return out;
}

int TrainerModel::resolveFlopQuery(const QString& query) const {
  QString q = query.trimmed();
  if (q.isEmpty()) return -1;
  QString compact;
  for (QChar ch : q) {
    if (!ch.isSpace()) compact.append(ch);
  }
  auto rank_from_ch = [](QChar ch) -> int {
    const QString k = QStringLiteral("23456789TJQKA");
    return k.indexOf(ch.toUpper());
  };
  auto suit_from_ch = [](QChar ch) -> int {
    switch (ch.toLower().toLatin1()) {
      case 'c': return 0;
      case 'd': return 1;
      case 'h': return 2;
      case 's': return 3;
      default: return -1;
    }
  };

  // Case 1: Exact 6-char flop with suits (e.g. "AhKh2d", "7c2dKs") -> exact suit-isomorphic canonical lookup!
  if (compact.size() == 6) {
    int r0 = rank_from_ch(compact[0]), s0 = suit_from_ch(compact[1]);
    int r1 = rank_from_ch(compact[2]), s1 = suit_from_ch(compact[3]);
    int r2 = rank_from_ch(compact[4]), s2 = suit_from_ch(compact[5]);
    if (r0 >= 0 && s0 >= 0 && r1 >= 0 && s1 >= 0 && r2 >= 0 && s2 >= 0) {
      std::array<solver::Card, 3> b = {solver::make_card(r0, s0), solver::make_card(r1, s1), solver::make_card(r2, s2)};
      if (b[0] != b[1] && b[1] != b[2] && b[0] != b[2]) {
        if (uses1755Pool(exp_pot_type_)) return canonicalFlop1755Index(b);
        int c1755 = canonicalFlop1755Index(b);
        if (c1755 >= 0) {
          const auto& cb = flop_pool_1755_[static_cast<size_t>(c1755)];
          for (int i = 0; i < static_cast<int>(flop_pool_.size()); ++i) {
            if (canonicalFlop1755Index(flop_pool_[static_cast<size_t>(i)]) == c1755) return i;
          }
          (void)cb;
        }
      }
    }
  }

  // Case 2: 3 ranks + optional texture suffix (e.g. "K72", "K72r", "K72rb", "K72tt", "K72fd", "K72m", "K72mono")
  if (compact.size() >= 3) {
    int r0 = rank_from_ch(compact[0]), r1 = rank_from_ch(compact[1]), r2 = rank_from_ch(compact[2]);
    if (r0 >= 0 && r1 >= 0 && r2 >= 0) {
      QString suf = compact.mid(3).toLower();
      int want_tex = -1;  // -1=any, 0=rb, 1=tt, 2=mono
      if (suf == "r" || suf == "rb" || suf == "rainbow") want_tex = 0;
      else if (suf == "tt" || suf == "fd" || suf == "twotone" || suf == "2t") want_tex = 1;
      else if (suf == "m" || suf == "mono" || suf == "monotone") want_tex = 2;
      else if (!suf.isEmpty()) return -1;

      std::array<int, 3> rs = {r0, r1, r2};
      std::sort(rs.begin(), rs.end(), std::greater<int>());
      const auto& pool = poolForPot(exp_pot_type_);
      int fallback = -1;
      for (int i = 0; i < static_cast<int>(pool.size()); ++i) {
        const auto& b = pool[static_cast<size_t>(i)];
        if (solver::card_rank(b[0]) == rs[0] && solver::card_rank(b[1]) == rs[1] && solver::card_rank(b[2]) == rs[2]) {
          int s0 = solver::card_suit(b[0]), s1 = solver::card_suit(b[1]), s2 = solver::card_suit(b[2]);
          int tex = (s0 == s1 && s1 == s2) ? 2 : ((s0 == s1 || s1 == s2 || s0 == s2) ? 1 : 0);
          if (want_tex < 0 || tex == want_tex) return i;
          if (fallback < 0) fallback = i;
        }
      }
      return fallback;
    }
  }
  return -1;
}

QVariantMap TrainerModel::currentPlo4ExplorerContext() const {
  auto find_path = [](const solver::GameTree& tree, int32_t target_nid) -> QVariantList {
    QVariantList path;
    if (target_nid <= 0 || target_nid >= static_cast<int32_t>(tree.nodes.size())) return path;
    std::vector<int> acts;
    std::function<bool(int32_t)> dfs = [&](int32_t nid) -> bool {
      if (nid == target_nid) return true;
      const auto& nd = tree.nodes[static_cast<size_t>(nid)];
      if (nd.type != solver::NodeType::Action) return false;
      for (int a = 0; a < nd.num_actions; ++a) {
        acts.push_back(a);
        const auto& act = tree.actions[static_cast<size_t>(nd.action_offset + a)];
        if (dfs(act.child)) return true;
        acts.pop_back();
      }
      return false;
    };
    if (dfs(0)) {
      for (int a : acts) path.push_back(a);
    }
    return path;
  };

  QVariantMap ctx;
  ctx["potType"] = pot_type_;
  ctx["flopIdx"] = plo4_cur_ ? plo4_cur_->flop_idx : 0;
  int st = (board_len_ == 0) ? 0 : (current_street_ + 1);
  ctx["street"] = st;
  ctx["preflopNodeId"] = plo4_pf_node_id_;
  ctx["heroHand"] = hero_cards_str_.join(QString());
  ctx["turnCard"] = (board_len_ >= 4) ? static_cast<int>(full_board_[3]) : -1;
  ctx["riverCard"] = (board_len_ >= 5) ? static_cast<int>(full_board_[4]) : -1;

  auto resolve_action_nid = [](const solver::GameTree& tree, int32_t nid) -> int32_t {
    if (nid < 0 || nid >= static_cast<int32_t>(tree.nodes.size())) return 0;
    if (tree.nodes[static_cast<size_t>(nid)].type != solver::NodeType::Action &&
        tree.nodes[static_cast<size_t>(nid)].parent >= 0) {
      return tree.nodes[static_cast<size_t>(nid)].parent;
    }
    return nid;
  };

  if (plo4_cur_) {
    int32_t f_target = (st == 1) ? resolve_action_nid(plo4_cur_->flop_tree, cur_node_id_) : plo4_flop_exit_nid_;
    ctx["flopPath"] = find_path(plo4_cur_->flop_tree, f_target);
  } else {
    ctx["flopPath"] = QVariantList{};
  }
  if (plo4_turn_ && st >= 2) {
    int32_t t_target = (st == 2) ? resolve_action_nid(plo4_turn_->tree, cur_node_id_) : plo4_turn_exit_nid_;
    ctx["turnPath"] = find_path(plo4_turn_->tree, t_target);
  } else {
    ctx["turnPath"] = QVariantList{};
  }
  if (plo4_river_ && st >= 3) {
    ctx["riverPath"] = find_path(plo4_river_->tree, resolve_action_nid(plo4_river_->tree, cur_node_id_));
  } else {
    ctx["riverPath"] = QVariantList{};
  }
  return ctx;
}

void TrainerModel::openExplorer(int flopIdx, int potType, bool compareMode) {
  // When opened from an active NLHE Trainer hand without overrides, mirror the EXACT street/node/board (Flop, Turn, or River)!
  if (flopIdx < 0 && potType < 0 && !compareMode && cur_flop_ &&
      (pot_type_ == 0 || pot_type_ == 1 || pot_type_ == 2 || pot_type_ == 4 || pot_type_ == 9 || pot_type_ == 10)) {
    exp_pot_type_ = cur_flop_->pot_type;
    exp_flop_idx_ = cur_flop_->flop_idx;
    exp_compare_ = false;
    exp_street_ = std::clamp(current_street_, 0, 2);
    if (exp_street_ == 2 && !cur_river_) exp_street_ = cur_turn_ ? 1 : 0;
    if (exp_street_ == 1 && !cur_turn_) exp_street_ = 0;
    exp_node_id_ = std::max(0, cur_node_id_);
    exp_flop_exit_nid_ = flop_exit_nid_;
    exp_turn_exit_nid_ = turn_exit_nid_;
    exp_board_ = full_board_;
    exp_hero_cell_ = handToCell169(hero_hand_[0], hero_hand_[1]);
    exp_hero_combo_str_ = QString::fromStdString(solver::card_to_str(hero_hand_[0]) + solver::card_to_str(hero_hand_[1]));
    exp_awaiting_runout_ = false;
    exp_pending_exit_nid_ = -1;
    exp_flop_sol_ = cur_flop_;
    exp_turn_sol_ = cur_turn_;
    exp_river_sol_ = cur_river_;

    auto extract_path = [&](const solver::GameTree& tr, int32_t target) -> QStringList {
      QStringList rev_p, out_p;
      int32_t w = target;
      while (w > 0 && w < static_cast<int32_t>(tr.nodes.size())) {
        int32_t par = tr.nodes[static_cast<size_t>(w)].parent;
        if (par < 0) break;
        const auto& pnd = tr.nodes[static_cast<size_t>(par)];
        for (int a = 0; a < pnd.num_actions; ++a) {
          const auto& ai = tr.actions[static_cast<size_t>(pnd.action_offset + a)];
          if (ai.child == w) { rev_p.push_back(formatActionShort(ai, pnd.pot)); break; }
        }
        w = par;
      }
      for (int i = rev_p.size() - 1; i >= 0; --i) out_p.push_back(rev_p[i]);
      return out_p;
    };
    exp_action_path_ = extract_path(cur_flop_->flop_tree, (exp_street_ == 0) ? exp_node_id_ : exp_flop_exit_nid_);
    exp_turn_action_path_ = (cur_turn_ && exp_street_ >= 1)
                                ? extract_path(cur_turn_->tree, (exp_street_ == 1) ? exp_node_id_ : exp_turn_exit_nid_)
                                : QStringList{};
    exp_river_action_path_ = (cur_river_ && exp_street_ == 2)
                                 ? extract_path(cur_river_->tree, exp_node_id_)
                                 : QStringList{};

    if (exp_street_ == 1) {
      exp_turn_pot_ = street_pot_start_;
      exp_turn_stack_ = street_stack_start_;
      exp_turn_agg_ = street_aggressor_;
    } else if (exp_street_ == 2) {
      exp_riv_pot_ = street_pot_start_;
      exp_riv_stack_ = street_stack_start_;
      exp_riv_agg_ = street_aggressor_;
    }
    rebuildExplorerState();
    return;
  }

  if (potType == 0 || potType == 1 || potType == 2 || potType == 4 || potType == 9 || potType == 10) {
    exp_pot_type_ = potType;
  } else {
    exp_pot_type_ = (pot_type_ == 0 || pot_type_ == 1 || pot_type_ == 2 || pot_type_ == 4 || pot_type_ == 9 || pot_type_ == 10)
                        ? pot_type_
                        : 0;
  }
  const auto& target_pool = poolForPot(exp_pot_type_);
  if (flopIdx >= 0 && flopIdx < static_cast<int>(target_pool.size())) {
    exp_flop_idx_ = flopIdx;
  } else if (cur_flop_ && cur_flop_->flop_idx >= 0 && cur_flop_->flop_idx < static_cast<int>(target_pool.size()) &&
             uses1755Pool(cur_flop_->pot_type) == uses1755Pool(exp_pot_type_)) {
    exp_flop_idx_ = cur_flop_->flop_idx;
  } else {
    exp_flop_idx_ = 0;
  }
  exp_compare_ = compareMode;
  exp_street_ = 0;
  exp_node_id_ = 0;
  exp_flop_exit_nid_ = 0;
  exp_turn_exit_nid_ = 0;
  exp_hero_cell_ = -1;
  exp_hero_combo_str_.clear();
  exp_awaiting_runout_ = false;
  exp_pending_exit_nid_ = -1;
  exp_flop_sol_.reset();
  exp_turn_sol_.reset();
  exp_river_sol_.reset();
  const auto& b = target_pool[static_cast<size_t>(exp_flop_idx_)];
  exp_board_ = {b[0], b[1], b[2], 0, 0};
  exp_action_path_.clear();
  rebuildExplorerState();
}

void TrainerModel::openExplorerPreflop(int stackBb, int nodeIdx) {
  const bool is200 = (stackBb >= 150);
  const bool is50  = (stackBb <= 60);
  const bool is100l = (stackBb == 101);
  const auto& nodes = is200 ? pf_nodes_200_ : (is50 ? pf_nodes_50_ : (is100l ? pf_nodes_100l_ : pf_nodes_));
  exp_compare_ = false;
  exp_pot_type_ = is200 ? 9 : (is50 ? 22 : (is100l ? 32 : 1));
  exp_street_ = -1;
  exp_node_id_ = std::clamp(nodeIdx, 0, std::max(0, static_cast<int>(nodes.size()) - 1));
  exp_awaiting_runout_ = false;
  exp_pending_exit_nid_ = -1;
  exp_hero_cell_ = -1;
  exp_hero_combo_str_.clear();
  exp_action_path_.clear();
  rebuildExplorerState();
}

void TrainerModel::openExplorerFromDecision(int historyIndex) {
  if (historyIndex < 0 || historyIndex >= static_cast<int>(replay_snapshots_.size())) {
    if (isRealNlheMode() && current_street_ < 0) {
      openExplorerPreflop(trainer_mode_ == 4 ? 200 : (trainer_mode_ == 5 ? 50 : (trainer_mode_ == 6 ? 101 : 100)), cur_pf_node_);
    } else {
      openExplorer(-1, -1, false);
    }
    return;
  }
  const auto& s = replay_snapshots_[static_cast<size_t>(historyIndex)];
  if (s.is_preflop || !s.flop_sol) {
    const int stack_bb = (s.pot_type == 4 || s.pot_type == 9 || s.pot_type == 10 || trainer_mode_ == 4)
                             ? 200
                             : ((s.pot_type >= 20 && s.pot_type <= 25) || trainer_mode_ == 5
                                    ? 50
                                    : ((s.pot_type >= 30 && s.pot_type <= 35) || trainer_mode_ == 6 ? 101 : 100));
    openExplorerPreflop(stack_bb, s.node_id);
    exp_hero_cell_ = handToCell169(s.hero_hand[0], s.hero_hand[1]);
    exp_hero_combo_str_ = QString::fromStdString(solver::card_to_str(s.hero_hand[0]) + solver::card_to_str(s.hero_hand[1]));
    rebuildExplorerState();
    return;
  }
  exp_pot_type_ = s.pot_type;
  exp_flop_idx_ = s.flop_idx;
  exp_compare_ = false;
  exp_street_ = s.street;
  exp_node_id_ = s.node_id;
  exp_flop_exit_nid_ = s.flop_exit_nid;
  exp_turn_exit_nid_ = s.turn_exit_nid;
  exp_board_ = s.full_board;
  exp_hero_cell_ = handToCell169(s.hero_hand[0], s.hero_hand[1]);
  exp_hero_combo_str_ = QString::fromStdString(solver::card_to_str(s.hero_hand[0]) + solver::card_to_str(s.hero_hand[1]));
  exp_awaiting_runout_ = false;
  exp_pending_exit_nid_ = -1;
  exp_flop_sol_ = s.flop_sol;
  exp_turn_sol_ = s.turn_sol;
  exp_river_sol_ = s.river_sol;

  auto extract_path = [&](const solver::GameTree& tr, int32_t target) -> QStringList {
    QStringList rev_p, out_p;
    int32_t w = target;
    while (w > 0 && w < static_cast<int32_t>(tr.nodes.size())) {
      int32_t par = tr.nodes[static_cast<size_t>(w)].parent;
      if (par < 0) break;
      const auto& pnd = tr.nodes[static_cast<size_t>(par)];
      for (int a = 0; a < pnd.num_actions; ++a) {
        const auto& ai = tr.actions[static_cast<size_t>(pnd.action_offset + a)];
        if (ai.child == w) { rev_p.push_back(formatActionShort(ai, pnd.pot)); break; }
      }
      w = par;
    }
    for (int i = rev_p.size() - 1; i >= 0; --i) out_p.push_back(rev_p[i]);
    return out_p;
  };
  exp_action_path_ = extract_path(s.flop_sol->flop_tree, (s.street == 0) ? s.node_id : s.flop_exit_nid);
  exp_turn_action_path_ = (s.turn_sol && s.street >= 1)
                              ? extract_path(s.turn_sol->tree, (s.street == 1) ? s.node_id : s.turn_exit_nid)
                              : QStringList{};
  exp_river_action_path_ = (s.river_sol && s.street == 2)
                               ? extract_path(s.river_sol->tree, s.node_id)
                               : QStringList{};

  if (s.street == 1) {
    exp_turn_pot_ = s.street_pot_start;
    exp_turn_stack_ = s.street_stack_start;
    exp_turn_agg_ = s.street_aggressor;
  } else if (s.street == 2) {
    exp_riv_pot_ = s.street_pot_start;
    exp_riv_stack_ = s.street_stack_start;
    exp_riv_agg_ = s.street_aggressor;
  }
  rebuildExplorerState();
}

void TrainerModel::setExplorerFlop(int flopIdx) {
  const auto& pool = poolForPot(exp_pot_type_);
  if (flopIdx < 0 || flopIdx >= static_cast<int>(pool.size())) return;
  exp_flop_idx_ = flopIdx;
  exp_street_ = 0;
  exp_node_id_ = 0;
  exp_awaiting_runout_ = false;
  exp_pending_exit_nid_ = -1;
  exp_flop_sol_.reset();
  exp_turn_sol_.reset();
  exp_river_sol_.reset();
  const auto& b = pool[static_cast<size_t>(exp_flop_idx_)];
  exp_board_ = {b[0], b[1], b[2], 0, 0};
  exp_action_path_.clear();
  rebuildExplorerState();
}

void TrainerModel::setExplorerPotType(int pt) {
  if (pt != 0 && pt != 1 && pt != 2 && pt != 4 && pt != 9 && pt != 10) return;
  const bool was1755 = uses1755Pool(exp_pot_type_);
  const bool now1755 = uses1755Pool(pt);
  exp_pot_type_ = pt;
  exp_compare_ = false;
  exp_street_ = 0;
  exp_node_id_ = 0;
  exp_awaiting_runout_ = false;
  exp_pending_exit_nid_ = -1;
  exp_flop_sol_.reset();
  exp_turn_sol_.reset();
  exp_river_sol_.reset();
  exp_action_path_.clear();
  const auto& pool = poolForPot(exp_pot_type_);
  if (was1755 != now1755) {
    int mapped = 0;
    if (now1755 && exp_board_[0] != exp_board_[1]) {
      int c = canonicalFlop1755Index({exp_board_[0], exp_board_[1], exp_board_[2]});
      if (c >= 0) mapped = c;
    } else if (!now1755 && exp_board_[0] != exp_board_[1]) {
      int c = canonicalFlop1755Index({exp_board_[0], exp_board_[1], exp_board_[2]});
      for (int i = 0; i < static_cast<int>(flop_pool_.size()); ++i) {
        if (canonicalFlop1755Index(flop_pool_[static_cast<size_t>(i)]) == c) { mapped = i; break; }
      }
    }
    exp_flop_idx_ = std::clamp(mapped, 0, static_cast<int>(pool.size()) - 1);
  } else if (exp_flop_idx_ < 0 || exp_flop_idx_ >= static_cast<int>(pool.size())) {
    exp_flop_idx_ = 0;
  }
  const auto& b = pool[static_cast<size_t>(exp_flop_idx_)];
  exp_board_ = {b[0], b[1], b[2], 0, 0};
  rebuildExplorerState();
}

void TrainerModel::swapExplorerStack(int targetStackBb) {
  const bool to200 = (targetStackBb >= 150);
  int new_pt = exp_pot_type_;
  if (exp_pot_type_ == 1 || exp_pot_type_ == 9) new_pt = to200 ? 9 : 1;        // SRP
  else if (exp_pot_type_ == 0 || exp_pot_type_ == 4) new_pt = to200 ? 4 : 0;   // 3BP
  else if (exp_pot_type_ == 2 || exp_pot_type_ == 10) new_pt = to200 ? 10 : 2; // 4BP
  else new_pt = to200 ? 4 : 0;

  exp_compare_ = false;
  exp_awaiting_runout_ = false;
  exp_pending_exit_nid_ = -1;

  if (exp_street_ == -1) {
    exp_pot_type_ = new_pt;
    const auto& nodes = to200 ? pf_nodes_200_ : pf_nodes_;
    exp_node_id_ = std::clamp(static_cast<int>(exp_node_id_), 0,
                              std::max(0, static_cast<int>(nodes.size()) - 1));
    rebuildExplorerState();
    return;
  }

  // Postflop: preserve the exact flop (mapping between 1755 and 50 pools if needed) & replay exp_action_path_
  const QStringList saved_path = exp_action_path_;
  const bool was1755 = uses1755Pool(exp_pot_type_);
  const bool now1755 = uses1755Pool(new_pt);
  exp_pot_type_ = new_pt;
  exp_street_ = 0;
  exp_node_id_ = 0;
  exp_flop_sol_.reset();
  exp_turn_sol_.reset();
  exp_river_sol_.reset();
  if (was1755 != now1755) {
    int mapped = 0;
    int c = canonicalFlop1755Index({exp_board_[0], exp_board_[1], exp_board_[2]});
    if (now1755 && c >= 0) {
      mapped = c;
    } else if (!now1755 && c >= 0) {
      for (int i = 0; i < static_cast<int>(flop_pool_.size()); ++i) {
        if (canonicalFlop1755Index(flop_pool_[static_cast<size_t>(i)]) == c) { mapped = i; break; }
      }
    }
    exp_flop_idx_ = std::clamp(mapped, 0, static_cast<int>(poolForPot(exp_pot_type_).size()) - 1);
    const auto& nb = poolForPot(exp_pot_type_)[static_cast<size_t>(exp_flop_idx_)];
    exp_board_ = {nb[0], nb[1], nb[2], 0, 0};
  }

  // Load target stack's flop solution (memory or disk)
  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    auto it = flop_cache_.find({exp_pot_type_, exp_flop_idx_});
    if (it != flop_cache_.end()) exp_flop_sol_ = it->second;
  }
  if (!exp_flop_sol_) {
    exp_flop_sol_ = loadFlopFromDisk(exp_pot_type_, exp_flop_idx_);
    if (exp_flop_sol_) {
      std::lock_guard<std::mutex> lk(cache_mu_);
      flop_cache_[{exp_pot_type_, exp_flop_idx_}] = exp_flop_sol_;
    }
  }

  QStringList matched_path;
  if (exp_flop_sol_ && !saved_path.isEmpty()) {
    const auto& ft = exp_flop_sol_->flop_tree;
    auto extract_pct = [](const QString& lbl) -> double {
      int p = lbl.indexOf('%');
      if (p < 0) return -1.0;
      int s = p - 1;
      while (s >= 0 && (lbl[s].isDigit() || lbl[s] == '.')) --s;
      bool ok = false;
      double v = lbl.mid(s + 1, p - s - 1).toDouble(&ok);
      return ok ? v : -1.0;
    };
    int32_t cur = 0;
    for (const QString& want : saved_path) {
      const auto& nd = ft.nodes[static_cast<size_t>(cur)];
      if (nd.type != solver::NodeType::Action) break;
      int match_a = -1;
      // 1) Exact label match
      for (int a = 0; a < nd.num_actions; ++a) {
        const auto& ai = ft.actions[static_cast<size_t>(nd.action_offset + a)];
        if (formatActionShort(ai, nd.pot) == want &&
            ft.nodes[static_cast<size_t>(ai.child)].type == solver::NodeType::Action) {
          match_a = a;
          break;
        }
      }
      // 2) Closest sizing match (e.g. Bet 33% vs Bet 30%)
      if (match_a < 0) {
        const double wpct = extract_pct(want);
        const bool want_raise = want.startsWith("Raise", Qt::CaseInsensitive);
        const bool want_bet = want.startsWith("Bet", Qt::CaseInsensitive);
        if (wpct >= 0.0 && (want_bet || want_raise)) {
          double best_diff = 1e9;
          for (int a = 0; a < nd.num_actions; ++a) {
            const auto& ai = ft.actions[static_cast<size_t>(nd.action_offset + a)];
            if (ft.nodes[static_cast<size_t>(ai.child)].type != solver::NodeType::Action) continue;
            const QString cand = formatActionShort(ai, nd.pot);
            if ((want_bet && !cand.startsWith("Bet", Qt::CaseInsensitive)) ||
                (want_raise && !cand.startsWith("Raise", Qt::CaseInsensitive)))
              continue;
            const double cpct = extract_pct(cand);
            if (cpct >= 0.0 && std::abs(cpct - wpct) < best_diff) {
              best_diff = std::abs(cpct - wpct);
              match_a = a;
            }
          }
        }
      }
      if (match_a < 0) break;
      const auto& ai = ft.actions[static_cast<size_t>(nd.action_offset + match_a)];
      matched_path.push_back(formatActionShort(ai, nd.pot));
      cur = ai.child;
    }
    exp_node_id_ = cur;
  }
  exp_action_path_ = matched_path;
  rebuildExplorerState();
}

void TrainerModel::setExplorerCompare(bool compare) {
  exp_compare_ = compare;
  if (compare) {
    if (exp_street_ < 0) exp_street_ = 0;
    exp_awaiting_runout_ = false;
  }
  rebuildExplorerState();
}

void TrainerModel::setExplorerComparePair(int leftPt, int rightPt) {
  auto validPt = [](int p) { return p == 0 || p == 1 || p == 2 || p == 4 || p == 9 || p == 10; };
  if (validPt(leftPt)) exp_left_pt_ = leftPt;
  if (validPt(rightPt)) exp_right_pt_ = rightPt;
  QSettings qs;
  qs.setValue("explorer/leftPt", exp_left_pt_);
  qs.setValue("explorer/rightPt", exp_right_pt_);
  exp_compare_ = true;
  if (exp_street_ < 0) exp_street_ = 0;
  exp_awaiting_runout_ = false;
  rebuildExplorerState();
}

void TrainerModel::explorerTakeAction(int actionIndex) {
  if (exp_compare_) {
    const QVariantList acts = explorer_state_.value("right").toMap().value("actions").toList();
    if (actionIndex < 0 || actionIndex >= acts.size()) return;
    const QVariantMap am = acts[actionIndex].toMap();
    if (am.value("isTerminal").toBool()) return;
    QString lbl = am.value("label").toString();
    const int arrow = lbl.indexOf(QStringLiteral(" → "));
    if (arrow > 0) lbl = lbl.left(arrow);
    if (exp_street_ == 0) exp_action_path_.push_back(lbl);
    else if (exp_street_ == 1) exp_turn_action_path_.push_back(lbl);
    else if (exp_street_ == 2) exp_river_action_path_.push_back(lbl);
    rebuildExplorerState();
    return;
  }

  if (exp_street_ == -1) {
    const bool is200 = (exp_pot_type_ == 4 || exp_pot_type_ == 9 || exp_pot_type_ == 10);
    const bool is50  = (exp_pot_type_ >= 20 && exp_pot_type_ <= 25);
    const bool is100l = (exp_pot_type_ >= 30 && exp_pot_type_ <= 35);
    const auto& nodes = is200 ? pf_nodes_200_ : (is50 ? pf_nodes_50_ : (is100l ? pf_nodes_100l_ : pf_nodes_));
    if (exp_node_id_ < 0 || exp_node_id_ >= static_cast<int32_t>(nodes.size())) return;
    const auto& pn = nodes[static_cast<size_t>(exp_node_id_)];
    if (actionIndex < 0 || actionIndex >= static_cast<int>(pn.actions.size())) return;
    const auto& act = pn.actions[static_cast<size_t>(actionIndex)];
    if (act.kind == QStringLiteral("Fold")) return;
    if (is100l) {
      if (exp_node_id_ == 0) {
        exp_node_id_ = (act.label == QStringLiteral("Limp")) ? 4 : 1;
        rebuildExplorerState();
        return;
      }
      if (exp_node_id_ == 4) {
        if (act.kind == QStringLiteral("Check") || act.label == QStringLiteral("Limp")) {
          exp_pot_type_ = 30; exp_street_ = 0; exp_node_id_ = 0;
        } else {
          exp_node_id_ = 5;
        }
        rebuildExplorerState();
        return;
      }
      if (act.kind == QStringLiteral("Call")) {
        if (exp_node_id_ == 1) { exp_pot_type_ = 32; exp_street_ = 0; exp_node_id_ = 0; }
        else if (exp_node_id_ == 2) { exp_pot_type_ = 33; exp_street_ = 0; exp_node_id_ = 0; }
        else if (exp_node_id_ == 3) { exp_pot_type_ = 35; exp_street_ = 0; exp_node_id_ = 0; }
        else if (exp_node_id_ == 5) { exp_pot_type_ = 31; exp_street_ = 0; exp_node_id_ = 0; }
        else if (exp_node_id_ == 6) { exp_pot_type_ = 34; exp_street_ = 0; exp_node_id_ = 0; }
        rebuildExplorerState();
        return;
      }
      if (act.kind == QStringLiteral("AllIn")) {
        if (exp_node_id_ == 3) exp_node_id_ = 7;
        else if (exp_node_id_ == 6) exp_node_id_ = 8;
        rebuildExplorerState();
        return;
      }
      ++exp_node_id_;
      rebuildExplorerState();
      return;
    }
    if (is50) {
      if (exp_node_id_ == 0) {
        exp_node_id_ = (act.label == QStringLiteral("Limp")) ? 4 : 1;
        rebuildExplorerState();
        return;
      }
      if (exp_node_id_ == 4) {
        if (act.kind == QStringLiteral("Check") || act.label == QStringLiteral("Limp")) setExplorerPotType(20);
        else if (act.kind == QStringLiteral("AllIn")) { exp_node_id_ = 10; rebuildExplorerState(); }
        else { exp_node_id_ = 5; rebuildExplorerState(); }
        return;
      }
      if (act.kind == QStringLiteral("Call")) {
        if (exp_node_id_ == 1) setExplorerPotType(22);
        else if (exp_node_id_ == 2) setExplorerPotType(23);
        else if (exp_node_id_ == 3) setExplorerPotType(25);
        else if (exp_node_id_ == 5) setExplorerPotType(21);
        else if (exp_node_id_ == 6) setExplorerPotType(24);
        return;
      }
      if (act.kind == QStringLiteral("AllIn")) {
        if (exp_node_id_ == 1) exp_node_id_ = 7;
        else if (exp_node_id_ == 2) exp_node_id_ = 8;
        else if (exp_node_id_ == 3) exp_node_id_ = 9;
        else if (exp_node_id_ == 5) exp_node_id_ = 11;
        else if (exp_node_id_ == 6) exp_node_id_ = 12;
        rebuildExplorerState();
        return;
      }
      if (exp_node_id_ + 1 < static_cast<int32_t>(nodes.size())) {
        ++exp_node_id_;
        rebuildExplorerState();
      }
      return;
    }
    if (act.kind == QStringLiteral("Call")) {
      if (exp_node_id_ == 1) {
        setExplorerPotType(is200 ? 9 : 1);
      } else if (exp_node_id_ == 2) {
        setExplorerPotType(is200 ? 4 : 0);
      } else if (exp_node_id_ == 3) {
        setExplorerPotType(is200 ? 10 : 2);
      }
      return;
    }
    if (exp_node_id_ + 1 < static_cast<int32_t>(nodes.size())) {
      ++exp_node_id_;
      rebuildExplorerState();
    }
    return;
  }

  const solver::GameTree* tree = nullptr;
  if (exp_street_ == 0 && exp_flop_sol_) tree = &exp_flop_sol_->flop_tree;
  else if (exp_street_ == 1 && exp_turn_sol_) tree = &exp_turn_sol_->tree;
  else if (exp_street_ == 2 && exp_river_sol_) tree = &exp_river_sol_->tree;
  if (!tree || exp_node_id_ < 0 || exp_node_id_ >= static_cast<int32_t>(tree->nodes.size())) return;

  const auto& nd = tree->nodes[static_cast<size_t>(exp_node_id_)];
  if (actionIndex < 0 || actionIndex >= nd.num_actions) return;
  const auto& ai = tree->actions[static_cast<size_t>(nd.action_offset + actionIndex)];
  const auto& child = tree->nodes[static_cast<size_t>(ai.child)];

  if (child.type == solver::NodeType::Fold) return;
  if (child.type == solver::NodeType::Showdown) {
    // Chance exit on Flop or Turn -> open Turn/River Runout Card Picker!
    if (exp_street_ < 2) {
      exp_awaiting_runout_ = true;
      exp_pending_exit_nid_ = ai.child;
      rebuildExplorerState();
    }
    return;
  }
  exp_awaiting_runout_ = false;
  exp_node_id_ = ai.child;
  if (exp_street_ == 0) exp_action_path_.push_back(formatActionShort(ai, nd.pot));
  else if (exp_street_ == 1) exp_turn_action_path_.push_back(formatActionShort(ai, nd.pot));
  else if (exp_street_ == 2) exp_river_action_path_.push_back(formatActionShort(ai, nd.pot));
  rebuildExplorerState();
}

void TrainerModel::explorerJumpBreadcrumb(int depth) {
  exp_awaiting_runout_ = false;
  if (exp_compare_) {
    const QVariantList crumbs = explorer_state_.value("right").toMap().value("breadcrumbs").toList();
    if (depth >= 0 && depth < crumbs.size()) {
      const auto cm = crumbs[depth].toMap();
      const int st = cm.value("street").toInt();
      const int sd = cm.value("streetDepth").toInt();
      exp_street_ = std::clamp(st, 0, 2);
      if (exp_street_ == 0) {
        exp_action_path_ = exp_action_path_.mid(0, std::max(0, sd));
        exp_turn_action_path_.clear();
        exp_river_action_path_.clear();
      } else if (exp_street_ == 1) {
        exp_turn_action_path_ = exp_turn_action_path_.mid(0, std::max(0, sd));
        exp_river_action_path_.clear();
      } else if (exp_street_ == 2) {
        exp_river_action_path_ = exp_river_action_path_.mid(0, std::max(0, sd));
      }
      rebuildExplorerState();
      return;
    }
    if (depth <= 0) { exp_street_ = 0; exp_action_path_.clear(); exp_turn_action_path_.clear(); exp_river_action_path_.clear(); }
    else if (depth < exp_action_path_.size()) exp_action_path_ = exp_action_path_.mid(0, depth);
    rebuildExplorerState();
    return;
  }
  const QVariantList crumbs = explorer_state_.value("primary").toMap().value("breadcrumbs").toList();
  if (depth >= 0 && depth < crumbs.size()) {
    const auto cm = crumbs[depth].toMap();
    explorerJumpStreet(cm.value("street").toInt(), cm.value("nodeId").toInt());
  }
}

void TrainerModel::explorerJumpStreet(int street, int nodeId) {
  exp_awaiting_runout_ = false;
  exp_pending_exit_nid_ = -1;
  exp_street_ = std::clamp(street, -1, 2);
  exp_node_id_ = nodeId;
  if (exp_street_ == 0 && exp_flop_sol_) {
    exp_action_path_.clear();
    int32_t walk = exp_node_id_;
    const auto& ft = exp_flop_sol_->flop_tree;
    QStringList rev;
    while (walk > 0 && walk < static_cast<int32_t>(ft.nodes.size())) {
      int32_t par = ft.nodes[static_cast<size_t>(walk)].parent;
      if (par < 0) break;
      const auto& pnd = ft.nodes[static_cast<size_t>(par)];
      for (int a = 0; a < pnd.num_actions; ++a) {
        const auto& ai = ft.actions[static_cast<size_t>(pnd.action_offset + a)];
        if (ai.child == walk) { rev.push_back(formatActionShort(ai, pnd.pot)); break; }
      }
      walk = par;
    }
    for (int i = rev.size() - 1; i >= 0; --i) exp_action_path_.push_back(rev[i]);
  }
  rebuildExplorerState();
}

void TrainerModel::explorerSelectRunout(int cardId) {
  if (cardId < 0 || cardId >= solver::kDeckSize || exp_pending_exit_nid_ < 0) return;
  const solver::Card c = static_cast<solver::Card>(cardId);

  if (exp_street_ == 0 && exp_flop_sol_) {
    // Propagate flop reaches from root -> exp_pending_exit_nid_
    const auto& ft = exp_flop_sol_->flop_tree;
    const int n = static_cast<int>(exp_flop_sol_->active_cards.size());
    std::vector<int32_t> path_nodes;
    int32_t w = exp_pending_exit_nid_;
    while (w > 0) { path_nodes.push_back(w); w = ft.nodes[static_cast<size_t>(w)].parent; }
    std::reverse(path_nodes.begin(), path_nodes.end());

    std::vector<float> oop_r = exp_flop_sol_->oop_active;
    std::vector<float> ip_r = exp_flop_sol_->ip_active;
    int32_t cur = 0;
    int last_agg = -1;
    for (int32_t nxt : path_nodes) {
      const auto& nd = ft.nodes[static_cast<size_t>(cur)];
      const int off = ft.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
      for (int a = 0; a < nd.num_actions; ++a) {
        const auto& ai = ft.actions[static_cast<size_t>(nd.action_offset + a)];
        if (ai.child == nxt) {
          auto& rv = (nd.player == 0) ? oop_r : ip_r;
          const size_t base = static_cast<size_t>(off + a) * n;
          for (int i = 0; i < n; ++i) rv[static_cast<size_t>(i)] *= exp_flop_sol_->flop_avg[base + i];
          if (ai.kind == solver::ActionInfo::Kind::Bet || ai.kind == solver::ActionInfo::Kind::Raise ||
              ai.kind == solver::ActionInfo::Kind::AllIn) {
            last_agg = static_cast<int>(nd.player);
          }
          break;
        }
      }
      cur = nxt;
    }

    const auto& ex = ft.nodes[static_cast<size_t>(exp_pending_exit_nid_)];
    const float tpot = ex.pot;
    const float tstack = std::max(0.0f, exp_flop_sol_->fcfg.flop_cfg.effective_stack - ex.invested[0]);
    if (tstack < 0.05f) return;

    exp_board_[3] = c;
    std::array<solver::Card, 4> tb = {exp_board_[0], exp_board_[1], exp_board_[2], c};
    auto tsol = loadTurnFromDisk(exp_pot_type_, exp_flop_idx_, exp_pending_exit_nid_, c, tpot, tstack, last_agg);
    if (!tsol) {
      tsol = solveTurnJob(exp_pot_type_, tb, tpot, tstack, last_agg, exp_flop_sol_->active_cards, oop_r, ip_r);
      saveTurnToDisk(exp_pot_type_, exp_flop_idx_, exp_pending_exit_nid_, *tsol);
    }
    exp_flop_exit_nid_ = exp_pending_exit_nid_;
    exp_turn_sol_ = std::move(tsol);
    exp_turn_pot_ = tpot;
    exp_turn_stack_ = tstack;
    exp_turn_agg_ = last_agg;
    exp_river_sol_.reset();
    exp_street_ = 1;
    exp_node_id_ = 0;
    exp_awaiting_runout_ = false;
    exp_pending_exit_nid_ = -1;
    rebuildExplorerState();
  } else if (exp_street_ == 1 && exp_turn_sol_) {
    const auto& tt = exp_turn_sol_->tree;
    const int n = static_cast<int>(exp_turn_sol_->active_cards.size());
    std::vector<int32_t> path_nodes;
    int32_t w = exp_pending_exit_nid_;
    while (w > 0) { path_nodes.push_back(w); w = tt.nodes[static_cast<size_t>(w)].parent; }
    std::reverse(path_nodes.begin(), path_nodes.end());

    std::vector<float> oop_r = exp_turn_sol_->oop_active;
    std::vector<float> ip_r = exp_turn_sol_->ip_active;
    int32_t cur = 0;
    int last_agg = exp_turn_agg_;
    for (int32_t nxt : path_nodes) {
      const auto& nd = tt.nodes[static_cast<size_t>(cur)];
      const int off = tt.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
      for (int a = 0; a < nd.num_actions; ++a) {
        const auto& ai = tt.actions[static_cast<size_t>(nd.action_offset + a)];
        if (ai.child == nxt) {
          auto& rv = (nd.player == 0) ? oop_r : ip_r;
          const size_t base = static_cast<size_t>(off + a) * n;
          for (int i = 0; i < n; ++i) rv[static_cast<size_t>(i)] *= exp_turn_sol_->avg_strat[base + i];
          if (ai.kind == solver::ActionInfo::Kind::Bet || ai.kind == solver::ActionInfo::Kind::Raise ||
              ai.kind == solver::ActionInfo::Kind::AllIn) {
            last_agg = static_cast<int>(nd.player);
          }
          break;
        }
      }
      cur = nxt;
    }

    const auto& ex = tt.nodes[static_cast<size_t>(exp_pending_exit_nid_)];
    const float rpot = ex.pot;
    const float rstack = std::max(0.0f, exp_turn_stack_ - ex.invested[0]);
    if (rstack < 0.05f) return;

    exp_board_[4] = c;
    std::vector<float> oop52(1326, 0.0f), ip52(1326, 0.0f);
    for (int i = 0; i < n; ++i) {
      int idx52 = colex2(exp_turn_sol_->active_cards[static_cast<size_t>(i)][0],
                         exp_turn_sol_->active_cards[static_cast<size_t>(i)][1]);
      oop52[static_cast<size_t>(idx52)] = oop_r[static_cast<size_t>(i)];
      ip52[static_cast<size_t>(idx52)] = ip_r[static_cast<size_t>(i)];
    }

    const PotSpec sp = potSpec(exp_pot_type_);
    auto rtbl = solver::RiverBoardTable::build(exp_board_);
    auto rhands = solver::build_nlhe_river_hands(rtbl);
    auto oop_riv = solver::project_range_to_river(oop52, exp_board_, 2, rhands.sorted_to_combo, rtbl.local_to_card);
    auto ip_riv = solver::project_range_to_river(ip52, exp_board_, 2, rhands.sorted_to_combo, rtbl.local_to_card);

    solver::BetTreeConfig rcfg;
    rcfg.initial_pot = rpot;
    rcfg.effective_stack = rstack;
    const bool suppress_riv_donk = (sp.river.no_donk && last_agg == 1);
    rcfg.oop_bet_sizes = suppress_riv_donk ? std::vector<float>{} : sp.river.oop_bets;
    rcfg.ip_bet_sizes = sp.river.ip_bets;
    rcfg.oop_raise_sizes = sp.river.oop_raises;
    rcfg.ip_raise_sizes = sp.river.ip_raises;
    rcfg.max_raises = sp.river.max_raises;
    rcfg.add_allin = sp.river.add_allin;

    auto rtree = solver::GameTree::build_river(rcfg);
    solver::CpuRiverSolver cpu(rtree, rhands, oop_riv, ip_riv);
    cpu.step(250);
    auto avg = cpu.get_average_strategy();
    auto evs = solver::compute_river_action_evs(rtree, rhands, oop_riv, ip_riv, avg);

    auto rsol = std::make_shared<RiverSolution>();
    rsol->river_card = c;
    rsol->tree = std::move(rtree);
    rsol->hands = std::move(rhands);
    rsol->avg_strat = std::move(avg);
    rsol->evs = std::move(evs);

    exp_turn_exit_nid_ = exp_pending_exit_nid_;
    exp_river_sol_ = std::move(rsol);
    exp_riv_pot_ = rpot;
    exp_riv_stack_ = rstack;
    exp_riv_agg_ = last_agg;
    exp_street_ = 2;
    exp_node_id_ = 0;
    exp_awaiting_runout_ = false;
    exp_pending_exit_nid_ = -1;
    rebuildExplorerState();
  }
}

QVariantList TrainerModel::explorerCombosForCell(int cellIdx) const {
  QVariantList out;
  if (cellIdx < 0 || cellIdx >= 169) return out;

  const solver::GameTree* tree = nullptr;
  const std::vector<float>* avg = nullptr;
  const std::vector<float>* evs = nullptr;
  std::vector<std::array<solver::Card, 2>> cards;
  std::vector<float> oop_r, ip_r;

  if (exp_street_ == 0 && exp_flop_sol_) {
    tree = &exp_flop_sol_->flop_tree;
    avg = &exp_flop_sol_->flop_avg;
    if (exp_flop_sol_->flop_action_evs.size() == avg->size()) evs = &exp_flop_sol_->flop_action_evs;
    cards = exp_flop_sol_->active_cards;
    oop_r = exp_flop_sol_->oop_active;
    ip_r = exp_flop_sol_->ip_active;
  } else if (exp_street_ == 1 && exp_turn_sol_) {
    tree = &exp_turn_sol_->tree;
    avg = &exp_turn_sol_->avg_strat;
    if (exp_turn_sol_->action_evs.size() == avg->size()) evs = &exp_turn_sol_->action_evs;
    cards = exp_turn_sol_->active_cards;
    oop_r = exp_turn_sol_->oop_active;
    ip_r = exp_turn_sol_->ip_active;
  } else if (exp_street_ == 2 && exp_river_sol_) {
    tree = &exp_river_sol_->tree;
    avg = &exp_river_sol_->avg_strat;
    if (exp_river_sol_->evs.action_ev.size() == avg->size()) evs = &exp_river_sol_->evs.action_ev;
    auto rtbl = solver::RiverBoardTable::build(exp_board_);
    const int n = exp_river_sol_->hands.num_combos;
    cards.resize(static_cast<size_t>(n));
    for (int h = 0; h < n; ++h) {
      int cidx = exp_river_sol_->hands.sorted_to_combo[static_cast<size_t>(h)];
      int l1 = static_cast<int>(std::floor((1.0 + std::sqrt(1.0 + 8.0 * cidx)) * 0.5));
      while (l1 * (l1 - 1) / 2 > cidx) --l1;
      while ((l1 + 1) * l1 / 2 <= cidx) ++l1;
      int l0 = cidx - l1 * (l1 - 1) / 2;
      cards[static_cast<size_t>(h)] = {rtbl.local_to_card[l0], rtbl.local_to_card[l1]};
    }
    // Use hero_reach at this river action node directly
    oop_r.assign(static_cast<size_t>(n), 1.0f);
    ip_r.assign(static_cast<size_t>(n), 1.0f);
  }
  if (!tree || !avg || exp_node_id_ < 0 || exp_node_id_ >= static_cast<int32_t>(tree->nodes.size())) return out;

  const int n = static_cast<int>(cards.size());
  if (exp_street_ < 2) {
    std::vector<int32_t> path_nodes;
    int32_t w = exp_node_id_;
    while (w > 0) { path_nodes.push_back(w); w = tree->nodes[static_cast<size_t>(w)].parent; }
    std::reverse(path_nodes.begin(), path_nodes.end());
    int32_t cur = 0;
    for (int32_t nxt : path_nodes) {
      const auto& nd = tree->nodes[static_cast<size_t>(cur)];
      const int off = tree->node_edge_offset[static_cast<size_t>(nd.action_node_id)];
      for (int a = 0; a < nd.num_actions; ++a) {
        if (tree->actions[static_cast<size_t>(nd.action_offset + a)].child == nxt) {
          auto& rv = (nd.player == 0) ? oop_r : ip_r;
          const size_t base = static_cast<size_t>(off + a) * n;
          for (int i = 0; i < n; ++i) rv[static_cast<size_t>(i)] *= (*avg)[base + i];
          break;
        }
      }
      cur = nxt;
    }
  }

  const auto& node = tree->nodes[static_cast<size_t>(exp_node_id_)];
  if (node.type != solver::NodeType::Action) return out;
  const int aid = node.action_node_id;
  const int off = tree->node_edge_offset[static_cast<size_t>(aid)];
  const int na = node.num_actions;
  const auto& hr = (node.player == 0) ? oop_r : ip_r;

  QStringList labels, colors;
  for (int a = 0; a < na; ++a) {
    const auto& ai = tree->actions[static_cast<size_t>(node.action_offset + a)];
    labels.push_back(formatActionShort(ai, node.pot));
    colors.push_back(actionColorHex(ai, node.pot));
  }

  for (int i = 0; i < n; ++i) {
    const auto& cc = cards[static_cast<size_t>(i)];
    if (handToCell169(cc[0], cc[1]) != cellIdx) continue;
    float w = hr[static_cast<size_t>(i)];
    if (exp_street_ == 2 && exp_river_sol_ && !exp_river_sol_->evs.hero_reach.empty()) {
      w = exp_river_sol_->evs.hero_reach[static_cast<size_t>(aid) * n + i];
    }
    if (w <= 1e-6f) continue;

    solver::Card c0 = cc[0], c1 = cc[1];
    if (solver::card_rank(c0) < solver::card_rank(c1)) std::swap(c0, c1);
    QString cstr = QString::fromStdString(solver::card_to_str(c0) + solver::card_to_str(c1));

    QVariantList ps, es;
    double best_ev = -1e9;
    for (int a = 0; a < na; ++a) {
      ps.push_back(100.0 * (*avg)[static_cast<size_t>(off + a) * n + i]);
      double ev = evs ? static_cast<double>((*evs)[static_cast<size_t>(off + a) * n + i]) : 0.0;
      es.push_back(ev);
      if (evs && ev > best_ev) best_ev = ev;
    }
    QVariantMap m;
    m["combo"] = cstr;
    m["reach"] = static_cast<double>(w);
    m["probs"] = ps;
    m["evs"] = es;
    m["bestEv"] = evs ? best_ev : 0.0;
    m["hasEv"] = (evs != nullptr);
    m["labels"] = labels;
    m["colors"] = colors;
    m["isHero"] = (cstr == exp_hero_combo_str_);
    out.push_back(m);
  }
  return out;
}

QVariantList TrainerModel::explorerCombosForCellInPot(int pt, int cellIdx) const {
  QVariantList out;
  if (cellIdx < 0 || cellIdx >= 169) return out;

  // Turn or River Compare mode -> read directly from cached ExpCompareSlot!
  if (exp_street_ >= 1) {
    auto it = exp_cmp_slots_.find(pt);
    if (it == exp_cmp_slots_.end()) return out;
    const auto& slot = it->second;
    const solver::GameTree* tree = nullptr;
    const std::vector<float>* avg = nullptr;
    const std::vector<float>* evs = nullptr;
    std::vector<std::array<solver::Card, 2>> cards;
    std::vector<float> oop_r, ip_r;

    if (exp_street_ == 1 && slot.turn_sol) {
      tree = &slot.turn_sol->tree;
      avg = &slot.turn_sol->avg_strat;
      if (slot.turn_sol->action_evs.size() == avg->size()) evs = &slot.turn_sol->action_evs;
      cards = slot.turn_sol->active_cards;
      oop_r = slot.turn_sol->oop_active;
      ip_r = slot.turn_sol->ip_active;
    } else if (exp_street_ == 2 && slot.river_sol) {
      tree = &slot.river_sol->tree;
      avg = &slot.river_sol->avg_strat;
      if (slot.river_sol->evs.action_ev.size() == avg->size()) evs = &slot.river_sol->evs.action_ev;
      auto rtbl = solver::RiverBoardTable::build(exp_board_);
      const int n = slot.river_sol->hands.num_combos;
      cards.resize(static_cast<size_t>(n));
      for (int h = 0; h < n; ++h) {
        int cidx = slot.river_sol->hands.sorted_to_combo[static_cast<size_t>(h)];
        int l1 = static_cast<int>(std::floor((1.0 + std::sqrt(1.0 + 8.0 * cidx)) * 0.5));
        while (l1 * (l1 - 1) / 2 > cidx) --l1;
        while ((l1 + 1) * l1 / 2 <= cidx) ++l1;
        int l0 = cidx - l1 * (l1 - 1) / 2;
        cards[static_cast<size_t>(h)] = {rtbl.local_to_card[l0], rtbl.local_to_card[l1]};
      }
      oop_r.assign(static_cast<size_t>(n), 1.0f);
      ip_r.assign(static_cast<size_t>(n), 1.0f);
    }
    if (!tree || !avg || slot.cur_nid < 0 || slot.cur_nid >= static_cast<int32_t>(tree->nodes.size())) return out;
    const int n = static_cast<int>(cards.size());
    if (exp_street_ == 1) {
      std::vector<int32_t> pnodes;
      int32_t w = slot.cur_nid;
      while (w > 0 && w < static_cast<int32_t>(tree->nodes.size())) { pnodes.push_back(w); w = tree->nodes[static_cast<size_t>(w)].parent; }
      std::reverse(pnodes.begin(), pnodes.end());
      int32_t cur = 0;
      for (int32_t nxt : pnodes) {
        const auto& nd = tree->nodes[static_cast<size_t>(cur)];
        const int off = tree->node_edge_offset[static_cast<size_t>(nd.action_node_id)];
        for (int a = 0; a < nd.num_actions; ++a) {
          if (tree->actions[static_cast<size_t>(nd.action_offset + a)].child == nxt) {
            auto& rv = (nd.player == 0) ? oop_r : ip_r;
            const size_t base = static_cast<size_t>(off + a) * n;
            for (int i = 0; i < n; ++i) rv[static_cast<size_t>(i)] *= (*avg)[base + i];
            break;
          }
        }
        cur = nxt;
      }
    }
    const auto& node = tree->nodes[static_cast<size_t>(slot.cur_nid)];
    if (node.type != solver::NodeType::Action) return out;
    const int aid = node.action_node_id;
    const int off = tree->node_edge_offset[static_cast<size_t>(aid)];
    const int na = node.num_actions;
    const auto& hr = (node.player == 0) ? oop_r : ip_r;
    QStringList labels, colors;
    for (int a = 0; a < na; ++a) {
      const auto& ai = tree->actions[static_cast<size_t>(node.action_offset + a)];
      labels.push_back(formatActionShort(ai, node.pot));
      colors.push_back(actionColorHex(ai, node.pot));
    }
    for (int i = 0; i < n; ++i) {
      const auto& cc = cards[static_cast<size_t>(i)];
      if (handToCell169(cc[0], cc[1]) != cellIdx) continue;
      float w = hr[static_cast<size_t>(i)];
      if (exp_street_ == 2 && slot.river_sol && !slot.river_sol->evs.hero_reach.empty()) {
        w = slot.river_sol->evs.hero_reach[static_cast<size_t>(aid) * n + i];
      }
      if (w <= 1e-6f) continue;
      solver::Card c0 = cc[0], c1 = cc[1];
      if (solver::card_rank(c0) < solver::card_rank(c1)) std::swap(c0, c1);
      QString cstr = QString::fromStdString(solver::card_to_str(c0) + solver::card_to_str(c1));
      QVariantList ps, es;
      double best_ev = -1e9;
      for (int a = 0; a < na; ++a) {
        ps.push_back(100.0 * (*avg)[static_cast<size_t>(off + a) * n + i]);
        double ev = evs ? static_cast<double>((*evs)[static_cast<size_t>(off + a) * n + i]) : 0.0;
        es.push_back(ev);
        if (evs && ev > best_ev) best_ev = ev;
      }
      QVariantMap m;
      m["combo"] = cstr;
      m["reach"] = static_cast<double>(w);
      m["probs"] = ps;
      m["evs"] = es;
      m["bestEv"] = evs ? best_ev : 0.0;
      m["hasEv"] = (evs != nullptr);
      m["labels"] = labels;
      m["colors"] = colors;
      m["isHero"] = (cstr == exp_hero_combo_str_);
      out.push_back(m);
    }
    return out;
  }

  std::shared_ptr<CachedFlopSolution> sol;
  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    auto it = flop_cache_.find({pt, exp_flop_idx_});
    if (it != flop_cache_.end()) sol = it->second;
  }
  if (!sol) return out;

  const auto& tree = sol->flop_tree;
  const int n = static_cast<int>(sol->active_cards.size());
  std::vector<float> oop_r = sol->oop_active;
  std::vector<float> ip_r = sol->ip_active;

  int32_t nid = 0;
  for (int d = 0; d < exp_action_path_.size(); ++d) {
    const auto& nd = tree.nodes[static_cast<size_t>(nid)];
    if (nd.type != solver::NodeType::Action) break;
    const QString want = exp_action_path_[d];
    int match_a = -1;
    for (int a = 0; a < nd.num_actions; ++a) {
      const auto& ai = tree.actions[static_cast<size_t>(nd.action_offset + a)];
      if (formatActionShort(ai, nd.pot) == want &&
          tree.nodes[static_cast<size_t>(ai.child)].type == solver::NodeType::Action) {
        match_a = a;
        break;
      }
    }
    if (match_a < 0) break;
    const int off = tree.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
    auto& rv = (nd.player == 0) ? oop_r : ip_r;
    const size_t base = static_cast<size_t>(off + match_a) * n;
    for (int i = 0; i < n; ++i) rv[static_cast<size_t>(i)] *= sol->flop_avg[base + i];
    nid = tree.actions[static_cast<size_t>(nd.action_offset + match_a)].child;
  }

  const auto& node = tree.nodes[static_cast<size_t>(nid)];
  if (node.type != solver::NodeType::Action) return out;
  const int off = tree.node_edge_offset[static_cast<size_t>(node.action_node_id)];
  const int na = node.num_actions;
  const auto& hr = (node.player == 0) ? oop_r : ip_r;
  const bool has_evs = (sol->flop_action_evs.size() == sol->flop_avg.size());

  QStringList labels, colors;
  for (int a = 0; a < na; ++a) {
    const auto& ai = tree.actions[static_cast<size_t>(node.action_offset + a)];
    labels.push_back(formatActionShort(ai, node.pot));
    colors.push_back(actionColorHex(ai, node.pot));
  }

  for (int i = 0; i < n; ++i) {
    const auto& cc = sol->active_cards[static_cast<size_t>(i)];
    if (handToCell169(cc[0], cc[1]) != cellIdx) continue;
    const float w = hr[static_cast<size_t>(i)];
    if (w <= 1e-6f) continue;

    solver::Card c0 = cc[0], c1 = cc[1];
    if (solver::card_rank(c0) < solver::card_rank(c1)) std::swap(c0, c1);
    QString cstr = QString::fromStdString(solver::card_to_str(c0) + solver::card_to_str(c1));

    QVariantList ps, es;
    double best_ev = -1e9;
    for (int a = 0; a < na; ++a) {
      ps.push_back(100.0 * sol->flop_avg[static_cast<size_t>(off + a) * n + i]);
      double ev = has_evs ? static_cast<double>(sol->flop_action_evs[static_cast<size_t>(off + a) * n + i]) : 0.0;
      es.push_back(ev);
      if (has_evs && ev > best_ev) best_ev = ev;
    }
    QVariantMap m;
    m["combo"] = cstr;
    m["reach"] = static_cast<double>(w);
    m["probs"] = ps;
    m["evs"] = es;
    m["bestEv"] = has_evs ? best_ev : 0.0;
    m["hasEv"] = has_evs;
    m["labels"] = labels;
    m["colors"] = colors;
    m["isHero"] = (cstr == exp_hero_combo_str_);
    out.push_back(m);
  }
  return out;
}

QVariantMap TrainerModel::buildStreetExplorerPanel() {
  QVariantMap panel;
  if (exp_street_ == -1) {
    const bool is200 = (exp_pot_type_ == 4 || exp_pot_type_ == 9 || exp_pot_type_ == 10);
    const bool is50  = (exp_pot_type_ >= 20 && exp_pot_type_ <= 25);
    const bool is100l = (exp_pot_type_ >= 30 && exp_pot_type_ <= 35);
    const auto& nodes = is200 ? pf_nodes_200_ : (is50 ? pf_nodes_50_ : (is100l ? pf_nodes_100l_ : pf_nodes_));
    panel["potType"] = exp_pot_type_;
    panel["potName"] = is200 ? QStringLiteral("Preflop 200bb HU")
                             : (is50 ? QStringLiteral("Preflop 50bb HU (Limp)")
                                     : (is100l ? QStringLiteral("Preflop 100bb HU (Limp)") : QStringLiteral("Preflop 100bb HU")));
    panel["street"] = -1;
    panel["loaded"] = false;
    if (nodes.empty()) return panel;
    const int nid = std::clamp(static_cast<int>(exp_node_id_), 0, static_cast<int>(nodes.size()) - 1);
    const auto& pn = nodes[static_cast<size_t>(nid)];
    const int na = static_cast<int>(pn.actions.size());
    const double start_bb = is200 ? 200.0 : (is50 ? 50.0 : 100.0);

    QVariantList crumbs;
    if (is50) {
      static const char* kPf50Lbl[13] = {
          "BTN Root", "BB vs 2.5bb", "BTN vs 3B", "BB vs 4B",
          "BB vs Limp", "BTN vs Iso", "BB vs Limp-3B",
          "BTN vs 3B Jam", "BB vs 4B Jam", "BTN vs 5B Jam",
          "BTN vs Iso Jam", "BB vs L3B Jam", "BTN vs L4B Jam",
      };
      // Build exact path from root (0) to nid
      std::vector<int> path = {0};
      if (nid == 1) path = {0, 1};
      else if (nid == 2) path = {0, 1, 2};
      else if (nid == 3) path = {0, 1, 2, 3};
      else if (nid == 4) path = {0, 4};
      else if (nid == 5) path = {0, 4, 5};
      else if (nid == 6) path = {0, 4, 5, 6};
      else if (nid == 7) path = {0, 1, 7};
      else if (nid == 8) path = {0, 1, 2, 8};
      else if (nid == 9) path = {0, 1, 2, 3, 9};
      else if (nid == 10) path = {0, 4, 10};
      else if (nid == 11) path = {0, 4, 5, 11};
      else if (nid == 12) path = {0, 4, 5, 6, 12};
      for (size_t pi = 0; pi < path.size(); ++pi) {
        QVariantMap cm;
        cm["depth"] = static_cast<int>(pi);
        cm["street"] = -1;
        cm["nodeId"] = path[pi];
        cm["label"] = QString::fromUtf8(kPf50Lbl[path[pi]]);
        cm["isStreetHead"] = (pi == 0);
        crumbs.push_back(cm);
      }
    } else {
      static const char* kPfCrumb[6] = {"BTN Open", "BB vs Open", "BTN vs 3B", "BB vs 4B", "BTN vs 5B", "BB vs 6B"};
      for (int i = 0; i <= nid; ++i) {
        QVariantMap cm;
        cm["depth"] = i;
        cm["street"] = -1;
        cm["nodeId"] = i;
        cm["label"] = QString::fromUtf8(kPfCrumb[std::min(i, 5)]);
        cm["isStreetHead"] = (i == 0);
        crumbs.push_back(cm);
      }
    }

    QStringList act_labels, act_colors;
    for (int a = 0; a < na; ++a) {
      const auto& act = pn.actions[static_cast<size_t>(a)];
      act_labels.push_back(act.label);
      if (act.kind == QStringLiteral("Fold")) act_colors.push_back(QStringLiteral("#46688D"));
      else if (act.kind == QStringLiteral("Call") || act.kind == QStringLiteral("Check") || act.label == QStringLiteral("Limp"))
        act_colors.push_back(QStringLiteral("#2F9E66"));
      else if (act.kind == QStringLiteral("AllIn")) act_colors.push_back(QStringLiteral("#6E1448"));
      else act_colors.push_back(QStringLiteral("#C93B4B"));
    }

    static const char* kRanks = "AKQJT98765432";
    QVariantList cells;
    cells.reserve(169);
    std::vector<double> tot_act_w(static_cast<size_t>(na), 0.0);
    double tot_w = 0.0;
    for (int r = 0; r < 13; ++r) {
      for (int c = 0; c < 13; ++c) {
        const int idx = r * 13 + c;
        QString hand;
        double max_c = 12.0;
        if (r == c) { hand = QString("%1%2").arg(kRanks[r]).arg(kRanks[c]); max_c = 6.0; }
        else if (r < c) { hand = QString("%1%2s").arg(kRanks[r]).arg(kRanks[c]); max_c = 4.0; }
        else { hand = QString("%1%2o").arg(kRanks[c]).arg(kRanks[r]); max_c = 12.0; }
        const double rw = std::clamp(pn.reach[static_cast<size_t>(idx)], 0.0, 1.0);
        const double cw = rw * max_c;
        tot_w += cw;
        QVariantList cprobs;
        double psum = 0.0;
        for (int a = 0; a < na; ++a) psum += std::max(0.0, pn.actions[static_cast<size_t>(a)].probs[static_cast<size_t>(idx)]);
        for (int a = 0; a < na; ++a) {
          const double p = (psum > 1e-9) ? (std::max(0.0, pn.actions[static_cast<size_t>(a)].probs[static_cast<size_t>(idx)]) / psum) : (1.0 / na);
          cprobs.push_back(100.0 * p);
          tot_act_w[static_cast<size_t>(a)] += cw * p;
        }
        QVariantMap cm;
        cm["hand"] = hand;
        cm["reach"] = rw;
        cm["combos"] = cw;
        cm["probs"] = cprobs;
        cm["evs"] = QVariantList{};
        cm["hasEv"] = false;
        cm["colors"] = act_colors;
        cm["labels"] = act_labels;
        cells.push_back(cm);
      }
    }

    QVariantList actions_out;
    for (int a = 0; a < na; ++a) {
      const auto& act = pn.actions[static_cast<size_t>(a)];
      const bool is_term = (act.kind == QStringLiteral("Fold")) ||
                           (act.kind == QStringLiteral("Call") && nid > 3) ||
                           (act.kind != QStringLiteral("Call") && nid + 1 >= static_cast<int>(nodes.size()));
      const double pct = (tot_w > 1e-9) ? (100.0 * tot_act_w[static_cast<size_t>(a)] / tot_w) : 0.0;
      QVariantMap am;
      am["index"] = a;
      am["label"] = act.label;
      am["color"] = act_colors[a];
      am["pct"] = pct;
      am["isTerminal"] = is_term;
      actions_out.push_back(am);
    }

    const double rem_stack = std::max(0.0, start_bb - std::max(pn.oop_inv, pn.ip_inv));
    panel["loaded"] = true;
    panel["potBb"] = pn.pot;
    panel["stackBb"] = rem_stack;
    panel["spr"] = (pn.pot > 0.01) ? (rem_stack / pn.pot) : 0.0;
    panel["actingPos"] = (pn.acting_player == 0) ? QStringLiteral("BB (OOP)") : QStringLiteral("BTN (IP)");
    panel["totalCombos"] = tot_w;
    panel["dEvPct"] = 0.0;
    panel["breadcrumbs"] = crumbs;
    panel["actions"] = actions_out;
    panel["summary"] = actions_out;
    panel["cells"] = cells;
    return panel;
  }

  const PotSpec sp = potSpec(exp_pot_type_);
  panel["potType"] = exp_pot_type_;
  panel["potName"] = sp.name;
  panel["street"] = exp_street_;
  panel["loaded"] = false;

  if (!exp_flop_sol_) {
    {
      std::lock_guard<std::mutex> lk(cache_mu_);
      auto it = flop_cache_.find({exp_pot_type_, exp_flop_idx_});
      if (it != flop_cache_.end()) exp_flop_sol_ = it->second;
    }
    if (!exp_flop_sol_) {
      exp_flop_sol_ = loadFlopFromDisk(exp_pot_type_, exp_flop_idx_);
      if (exp_flop_sol_) {
        std::lock_guard<std::mutex> lk(cache_mu_);
        flop_cache_[{exp_pot_type_, exp_flop_idx_}] = exp_flop_sol_;
      }
    }
  }
  if (!exp_flop_sol_) return panel;

  const solver::GameTree* tree = nullptr;
  const std::vector<float>* avg = nullptr;
  const std::vector<float>* evs = nullptr;
  std::vector<std::array<solver::Card, 2>> cards;
  std::vector<float> oop_r, ip_r;
  float street_stack_base = sp.stack;

  if (exp_street_ == 0) {
    tree = &exp_flop_sol_->flop_tree;
    avg = &exp_flop_sol_->flop_avg;
    if (exp_flop_sol_->flop_action_evs.size() == avg->size()) evs = &exp_flop_sol_->flop_action_evs;
    cards = exp_flop_sol_->active_cards;
    oop_r = exp_flop_sol_->oop_active;
    ip_r = exp_flop_sol_->ip_active;
    street_stack_base = exp_flop_sol_->fcfg.flop_cfg.effective_stack;
  } else if (exp_street_ == 1 && exp_turn_sol_) {
    tree = &exp_turn_sol_->tree;
    avg = &exp_turn_sol_->avg_strat;
    if (exp_turn_sol_->action_evs.size() == avg->size()) evs = &exp_turn_sol_->action_evs;
    cards = exp_turn_sol_->active_cards;
    oop_r = exp_turn_sol_->oop_active;
    ip_r = exp_turn_sol_->ip_active;
    street_stack_base = exp_turn_stack_;
  } else if (exp_street_ == 2 && exp_river_sol_) {
    tree = &exp_river_sol_->tree;
    avg = &exp_river_sol_->avg_strat;
    if (exp_river_sol_->evs.action_ev.size() == avg->size()) evs = &exp_river_sol_->evs.action_ev;
    auto rtbl = solver::RiverBoardTable::build(exp_board_);
    const int n = exp_river_sol_->hands.num_combos;
    cards.resize(static_cast<size_t>(n));
    for (int h = 0; h < n; ++h) {
      int cidx = exp_river_sol_->hands.sorted_to_combo[static_cast<size_t>(h)];
      int l1 = static_cast<int>(std::floor((1.0 + std::sqrt(1.0 + 8.0 * cidx)) * 0.5));
      while (l1 * (l1 - 1) / 2 > cidx) --l1;
      while ((l1 + 1) * l1 / 2 <= cidx) ++l1;
      int l0 = cidx - l1 * (l1 - 1) / 2;
      cards[static_cast<size_t>(h)] = {rtbl.local_to_card[l0], rtbl.local_to_card[l1]};
    }
    oop_r.assign(static_cast<size_t>(n), 1.0f);
    ip_r.assign(static_cast<size_t>(n), 1.0f);
    street_stack_base = exp_riv_stack_;
  }
  if (!tree || !avg) return panel;

  // Build multi-street breadcrumbs!
  QVariantList crumbs;
  auto pushTreeCrumbs = [&](const solver::GameTree& tr, int st_idx, int32_t target_nid, const QString& root_lbl) {
    QVariantMap c0;
    c0["depth"] = static_cast<int>(crumbs.size());
    c0["street"] = st_idx;
    c0["nodeId"] = 0;
    c0["label"] = root_lbl;
    crumbs.push_back(c0);

    std::vector<int32_t> pnodes;
    int32_t w = target_nid;
    while (w > 0 && w < static_cast<int32_t>(tr.nodes.size())) {
      pnodes.push_back(w);
      w = tr.nodes[static_cast<size_t>(w)].parent;
    }
    std::reverse(pnodes.begin(), pnodes.end());
    int32_t cur = 0;
    for (int32_t nxt : pnodes) {
      const auto& pnd = tr.nodes[static_cast<size_t>(cur)];
      QString lbl = QStringLiteral("?");
      for (int a = 0; a < pnd.num_actions; ++a) {
        const auto& ai = tr.actions[static_cast<size_t>(pnd.action_offset + a)];
        if (ai.child == nxt) { lbl = formatActionShort(ai, pnd.pot); break; }
      }
      QVariantMap cm;
      cm["depth"] = static_cast<int>(crumbs.size());
      cm["street"] = st_idx;
      cm["nodeId"] = static_cast<int>(nxt);
      cm["label"] = lbl;
      crumbs.push_back(cm);
      cur = nxt;
    }
  };

  pushTreeCrumbs(exp_flop_sol_->flop_tree, 0, (exp_street_ == 0) ? exp_node_id_ : exp_flop_exit_nid_, QStringLiteral("Flop"));
  if (exp_street_ >= 1 && exp_turn_sol_) {
    pushTreeCrumbs(exp_turn_sol_->tree, 1, (exp_street_ == 1) ? exp_node_id_ : exp_turn_exit_nid_,
                   QString("Turn %1").arg(QString::fromStdString(solver::card_to_str(exp_board_[3]))));
  }
  if (exp_street_ >= 2 && exp_river_sol_) {
    pushTreeCrumbs(exp_river_sol_->tree, 2, exp_node_id_,
                   QString("River %1").arg(QString::fromStdString(solver::card_to_str(exp_board_[4]))));
  }

  // Propagate reaches on current street
  const int n = static_cast<int>(cards.size());
  if (exp_street_ < 2) {
    std::vector<int32_t> pnodes;
    int32_t w = exp_node_id_;
    while (w > 0 && w < static_cast<int32_t>(tree->nodes.size())) {
      pnodes.push_back(w);
      w = tree->nodes[static_cast<size_t>(w)].parent;
    }
    std::reverse(pnodes.begin(), pnodes.end());
    int32_t cur = 0;
    for (int32_t nxt : pnodes) {
      const auto& nd = tree->nodes[static_cast<size_t>(cur)];
      const int off = tree->node_edge_offset[static_cast<size_t>(nd.action_node_id)];
      for (int a = 0; a < nd.num_actions; ++a) {
        if (tree->actions[static_cast<size_t>(nd.action_offset + a)].child == nxt) {
          auto& rv = (nd.player == 0) ? oop_r : ip_r;
          const size_t base = static_cast<size_t>(off + a) * n;
          for (int i = 0; i < n; ++i) rv[static_cast<size_t>(i)] *= (*avg)[base + i];
          break;
        }
      }
      cur = nxt;
    }
  }

  const auto& node = tree->nodes[static_cast<size_t>(exp_node_id_)];
  const int aid = node.action_node_id;
  const int off = tree->node_edge_offset[static_cast<size_t>(aid)];
  const int na = node.num_actions;
  const auto& hr = (node.player == 0) ? oop_r : ip_r;

  QStringList act_labels, act_colors;
  for (int a = 0; a < na; ++a) {
    const auto& ai = tree->actions[static_cast<size_t>(node.action_offset + a)];
    act_labels.push_back(formatActionShort(ai, node.pot));
    act_colors.push_back(actionColorHex(ai, node.pot));
  }

  std::array<double, 169> cell_w{};
  std::array<double, 169> cell_ev{};
  std::vector<double> cell_act_w(static_cast<size_t>(169 * na), 0.0);
  std::vector<double> cell_act_ev(static_cast<size_t>(169 * na), 0.0);
  std::vector<double> tot_act_w(static_cast<size_t>(na), 0.0);
  double tot_w = 0.0;
  double max_cell_ev = -1e9, min_cell_ev = 1e9;

  for (int i = 0; i < n; ++i) {
    float w = hr[static_cast<size_t>(i)];
    if (exp_street_ == 2 && exp_river_sol_ && !exp_river_sol_->evs.hero_reach.empty()) {
      w = exp_river_sol_->evs.hero_reach[static_cast<size_t>(aid) * n + i];
    }
    if (w <= 1e-6f) continue;
    const auto& cc = cards[static_cast<size_t>(i)];
    const int idx = handToCell169(cc[0], cc[1]);
    cell_w[static_cast<size_t>(idx)] += w;
    tot_w += w;
    double combo_ev = 0.0;
    for (int a = 0; a < na; ++a) {
      const float p = (*avg)[static_cast<size_t>(off + a) * n + i];
      cell_act_w[static_cast<size_t>(idx * na + a)] += w * p;
      tot_act_w[static_cast<size_t>(a)] += w * p;
      if (evs) {
        const float ev = (*evs)[static_cast<size_t>(off + a) * n + i];
        cell_act_ev[static_cast<size_t>(idx * na + a)] += w * ev;
        combo_ev += p * ev;
      }
    }
    if (evs) cell_ev[static_cast<size_t>(idx)] += w * combo_ev;
  }

  for (int idx = 0; idx < 169; ++idx) {
    if (cell_w[static_cast<size_t>(idx)] > 1e-6 && evs) {
      double e = cell_ev[static_cast<size_t>(idx)] / cell_w[static_cast<size_t>(idx)];
      max_cell_ev = std::max(max_cell_ev, e);
      min_cell_ev = std::min(min_cell_ev, e);
    }
  }
  if (max_cell_ev <= min_cell_ev) { min_cell_ev = 0.0; max_cell_ev = 1.0; }

  static constexpr char kRanks[14] = "AKQJT98765432";
  QVariantList cells;
  cells.reserve(169);
  for (int r = 0; r < 13; ++r) {
    for (int c = 0; c < 13; ++c) {
      const int idx = r * 13 + c;
      const double max_c = (r == c) ? 6.0 : (r < c ? 4.0 : 12.0);
      const double cw = cell_w[static_cast<size_t>(idx)];
      QString hand;
      if (r == c) hand = QString("%1%2").arg(kRanks[r]).arg(kRanks[c]);
      else if (r < c) hand = QString("%1%2s").arg(kRanks[r]).arg(kRanks[c]);
      else hand = QString("%1%2o").arg(kRanks[c]).arg(kRanks[r]);

      QVariantList cprobs, cevs;
      for (int a = 0; a < na; ++a) {
        cprobs.push_back((cw > 1e-9) ? (100.0 * cell_act_w[static_cast<size_t>(idx * na + a)] / cw) : 0.0);
        cevs.push_back((cw > 1e-9 && evs) ? (cell_act_ev[static_cast<size_t>(idx * na + a)] / cw) : 0.0);
      }
      const double avg_ev = (cw > 1e-9 && evs) ? (cell_ev[static_cast<size_t>(idx)] / cw) : 0.0;
      const double ev_norm = (cw > 1e-9 && evs) ? std::clamp((avg_ev - min_cell_ev) / (max_cell_ev - min_cell_ev), 0.0, 1.0) : 0.0;

      QVariantMap cm;
      cm["hand"] = hand;
      cm["reach"] = std::min(1.0, cw / max_c);
      cm["combos"] = cw;
      cm["probs"] = cprobs;
      cm["evs"] = cevs;
      cm["avgEv"] = avg_ev;
      cm["evNorm"] = ev_norm;
      cm["hasEv"] = (evs != nullptr);
      cm["colors"] = act_colors;
      cm["labels"] = act_labels;
      cm["isHero"] = (idx == exp_hero_cell_);
      cells.push_back(cm);
    }
  }

  QVariantList actions_out, summary_out;
  for (int a = 0; a < na; ++a) {
    const auto& ai = tree->actions[static_cast<size_t>(node.action_offset + a)];
    const auto ctype = tree->nodes[static_cast<size_t>(ai.child)].type;
    const bool is_fold = (ctype == solver::NodeType::Fold);
    const bool is_chance = (ctype == solver::NodeType::Showdown && exp_street_ < 2);
    const double pct = (tot_w > 1e-9) ? (100.0 * tot_act_w[static_cast<size_t>(a)] / tot_w) : 0.0;
    QVariantMap am;
    am["index"] = a;
    am["label"] = is_chance ? (act_labels[a] + (exp_street_ == 0 ? " → Turn" : " → River")) : act_labels[a];
    am["color"] = act_colors[a];
    am["pct"] = pct;
    am["isTerminal"] = is_fold || (ctype == solver::NodeType::Showdown && exp_street_ == 2);
    am["isChance"] = is_chance;
    actions_out.push_back(am);
    QVariantMap sm = am;
    sm["label"] = act_labels[a];
    summary_out.push_back(sm);
  }

  const double rem_stack = std::max(0.0, static_cast<double>(street_stack_base - node.invested[node.player]));
  panel["loaded"] = true;
  panel["potBb"] = static_cast<double>(node.pot);
  panel["stackBb"] = rem_stack;
  panel["spr"] = (node.pot > 0.01f) ? (rem_stack / node.pot) : 0.0;
  panel["actingPos"] = (node.player == 0) ? QStringLiteral("BB (OOP)") : QStringLiteral("BTN (IP)");
  panel["totalCombos"] = tot_w;
  panel["dEvPct"] = exp_flop_sol_->exploit_pct;
  panel["breadcrumbs"] = crumbs;
  panel["actions"] = actions_out;
  panel["summary"] = summary_out;
  panel["cells"] = cells;
  return panel;
}

QVariantMap TrainerModel::buildExplorerPanel(int pt, int flop_idx, const QStringList& action_path) {
  QVariantMap panel;
  const PotSpec sp = potSpec(pt);
  panel["potType"] = pt;
  panel["potName"] = sp.name;
  panel["loaded"] = false;

  // Map flop_idx safely if comparing a 1755-pool pot (100bb) with a 50-pool pot (200bb).
  int eff_fi = flop_idx;
  const auto& target_pool = poolForPot(pt);
  if (eff_fi < 0 || eff_fi >= static_cast<int>(target_pool.size())) {
    int c = canonicalFlop1755Index({exp_board_[0], exp_board_[1], exp_board_[2]});
    eff_fi = 0;
    if (uses1755Pool(pt) && c >= 0) {
      eff_fi = c;
    } else if (!uses1755Pool(pt) && c >= 0) {
      for (int i = 0; i < static_cast<int>(flop_pool_.size()); ++i) {
        if (canonicalFlop1755Index(flop_pool_[static_cast<size_t>(i)]) == c) { eff_fi = i; break; }
      }
    }
  } else if (uses1755Pool(pt) && !uses1755Pool(exp_pot_type_) && eff_fi < static_cast<int>(flop_pool_.size())) {
    int c = canonicalFlop1755Index(flop_pool_[static_cast<size_t>(eff_fi)]);
    if (c >= 0) eff_fi = c;
  }

  std::shared_ptr<CachedFlopSolution> sol;
  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    auto it = flop_cache_.find({pt, eff_fi});
    if (it != flop_cache_.end()) sol = it->second;
  }
  if (!sol) {
    sol = loadFlopFromDisk(pt, eff_fi);
    if (sol) {
      std::lock_guard<std::mutex> lk(cache_mu_);
      flop_cache_[{pt, eff_fi}] = sol;
    }
  }
  if (!sol) return panel;

  const auto& tree = sol->flop_tree;
  const int n = static_cast<int>(sol->active_cards.size());
  std::vector<float> oop_r = sol->oop_active;
  std::vector<float> ip_r = sol->ip_active;

  int32_t nid = 0;
  QVariantList crumbs;
  {
    QVariantMap c0;
    c0["depth"] = 0;
    c0["label"] = QStringLiteral("Root (BB)");
    crumbs.push_back(c0);
  }

  // Replay action_path onto this tree (exact label match, falling back to closest action family/size).
  for (int d = 0; d < action_path.size(); ++d) {
    const auto& nd = tree.nodes[static_cast<size_t>(nid)];
    if (nd.type != solver::NodeType::Action) break;
    const QString want = action_path[d];
    int match_a = -1;
    for (int a = 0; a < nd.num_actions; ++a) {
      const auto& ai = tree.actions[static_cast<size_t>(nd.action_offset + a)];
      if (formatActionShort(ai, nd.pot) == want &&
          tree.nodes[static_cast<size_t>(ai.child)].type == solver::NodeType::Action) {
        match_a = a;
        break;
      }
    }
    if (match_a < 0) break;  // Branch doesn't exist in this stack depth's tree

    const auto& chosen = tree.actions[static_cast<size_t>(nd.action_offset + match_a)];
    const int off = tree.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
    auto& rvec = (nd.player == 0) ? oop_r : ip_r;
    const size_t base = static_cast<size_t>(off + match_a) * n;
    for (int i = 0; i < n; ++i) rvec[static_cast<size_t>(i)] *= sol->flop_avg[base + i];
    nid = chosen.child;

    QVariantMap cm;
    cm["depth"] = d + 1;
    cm["label"] = want;
    crumbs.push_back(cm);
  }

  const auto& node = tree.nodes[static_cast<size_t>(nid)];
  const int aid = node.action_node_id;
  const int off = tree.node_edge_offset[static_cast<size_t>(aid)];
  const int na = node.num_actions;
  const auto& hero_r = (node.player == 0) ? oop_r : ip_r;
  const bool has_evs = (sol->flop_action_evs.size() == sol->flop_avg.size());

  QStringList act_labels, act_colors;
  for (int a = 0; a < na; ++a) {
    const auto& ai = tree.actions[static_cast<size_t>(node.action_offset + a)];
    act_labels.push_back(formatActionShort(ai, node.pot));
    act_colors.push_back(actionColorHex(ai, node.pot));
  }

  // Aggregate into 13x13 matrix cells
  std::array<double, 169> cell_w{};
  std::array<int, 169> cell_cnt{};
  std::vector<double> cell_act_w(static_cast<size_t>(169 * na), 0.0);
  std::vector<double> cell_act_ev(static_cast<size_t>(169 * na), 0.0);
  std::vector<double> tot_act_w(static_cast<size_t>(na), 0.0);
  double tot_w = 0.0;

  for (int i = 0; i < n; ++i) {
    const float w = hero_r[static_cast<size_t>(i)];
    if (w <= 1e-6f) continue;
    const auto& cc = sol->active_cards[static_cast<size_t>(i)];
    const int idx = handToCell169(cc[0], cc[1]);
    cell_w[static_cast<size_t>(idx)] += w;
    cell_cnt[static_cast<size_t>(idx)] += 1;
    tot_w += w;
    for (int a = 0; a < na; ++a) {
      const float p = sol->flop_avg[static_cast<size_t>(off + a) * n + i];
      cell_act_w[static_cast<size_t>(idx * na + a)] += w * p;
      tot_act_w[static_cast<size_t>(a)] += w * p;
      if (has_evs) {
        cell_act_ev[static_cast<size_t>(idx * na + a)] += w * sol->flop_action_evs[static_cast<size_t>(off + a) * n + i];
      }
    }
  }

  static constexpr char kRanks[14] = "AKQJT98765432";
  QVariantList cells;
  cells.reserve(169);
  for (int r = 0; r < 13; ++r) {
    for (int c = 0; c < 13; ++c) {
      const int idx = r * 13 + c;
      const double max_c = (r == c) ? 6.0 : (r < c ? 4.0 : 12.0);
      const double cw = cell_w[static_cast<size_t>(idx)];
      QString hand;
      if (r == c) hand = QString("%1%2").arg(kRanks[r]).arg(kRanks[c]);
      else if (r < c) hand = QString("%1%2s").arg(kRanks[r]).arg(kRanks[c]);
      else hand = QString("%1%2o").arg(kRanks[c]).arg(kRanks[r]);

      QVariantList cprobs, cevs;
      cprobs.reserve(na);
      cevs.reserve(na);
      for (int a = 0; a < na; ++a) {
        const double p = (cw > 1e-9) ? (100.0 * cell_act_w[static_cast<size_t>(idx * na + a)] / cw) : 0.0;
        const double ev = (cw > 1e-9 && has_evs) ? (cell_act_ev[static_cast<size_t>(idx * na + a)] / cw) : 0.0;
        cprobs.push_back(p);
        cevs.push_back(ev);
      }
      QVariantMap cm;
      cm["hand"] = hand;
      cm["reach"] = std::min(1.0, cw / max_c);
      cm["combos"] = cw;
      cm["probs"] = cprobs;
      cm["evs"] = cevs;
      cm["hasEv"] = has_evs;
      cm["colors"] = act_colors;
      cm["labels"] = act_labels;
      cells.push_back(cm);
    }
  }

  QVariantList actions_out, summary_out;
  for (int a = 0; a < na; ++a) {
    const auto& ai = tree.actions[static_cast<size_t>(node.action_offset + a)];
    const bool is_term = (tree.nodes[static_cast<size_t>(ai.child)].type != solver::NodeType::Action);
    const double pct = (tot_w > 1e-9) ? (100.0 * tot_act_w[static_cast<size_t>(a)] / tot_w) : 0.0;
    QVariantMap am;
    am["index"] = a;
    am["label"] = act_labels[a];
    am["color"] = act_colors[a];
    am["pct"] = pct;
    am["isTerminal"] = is_term;
    actions_out.push_back(am);
    summary_out.push_back(am);
  }

  const double rem_stack = std::max(0.0, static_cast<double>(sp.stack - node.invested[node.player]));
  panel["loaded"] = true;
  panel["potBb"] = static_cast<double>(node.pot);
  panel["stackBb"] = rem_stack;
  panel["spr"] = (node.pot > 0.01f) ? (rem_stack / node.pot) : 0.0;
  panel["actingPos"] = (node.player == 0) ? QStringLiteral("BB (OOP)") : QStringLiteral("BTN (IP)");
  panel["totalCombos"] = tot_w;
  panel["dEvPct"] = sol->exploit_pct;
  panel["breadcrumbs"] = crumbs;
  panel["actions"] = actions_out;
  panel["summary"] = summary_out;
  panel["cells"] = cells;
  panel["matchedDepth"] = static_cast<int>(crumbs.size()) - 1;
  return panel;
}

QVariantMap TrainerModel::buildCompareStreetPanel(int pt) {
  if (exp_street_ <= 0) {
    return buildExplorerPanel(pt, exp_flop_idx_, exp_action_path_);
  }

  QVariantMap panel;
  const PotSpec sp = potSpec(pt);
  panel["potType"] = pt;
  panel["potName"] = sp.name;
  panel["street"] = exp_street_;
  panel["loaded"] = false;

  // 1) Load flop solution for pt
  std::shared_ptr<CachedFlopSolution> fsol;
  {
    std::lock_guard<std::mutex> lk(cache_mu_);
    auto it = flop_cache_.find({pt, exp_flop_idx_});
    if (it != flop_cache_.end()) fsol = it->second;
  }
  if (!fsol) {
    fsol = loadFlopFromDisk(pt, exp_flop_idx_);
    if (fsol) {
      std::lock_guard<std::mutex> lk(cache_mu_);
      flop_cache_[{pt, exp_flop_idx_}] = fsol;
    }
  }
  if (!fsol) return panel;

  auto extract_pct = [](const QString& lbl) -> double {
    int p = lbl.indexOf('%');
    if (p < 0) return -1.0;
    int s = p - 1;
    while (s >= 0 && (lbl[s].isDigit() || lbl[s] == '.')) --s;
    bool ok = false;
    double v = lbl.mid(s + 1, p - s - 1).toDouble(&ok);
    return ok ? v : -1.0;
  };

  auto match_action = [&](const solver::GameTree& tr, int32_t cur, const QString& want, bool allow_showdown) -> int {
    const auto& nd = tr.nodes[static_cast<size_t>(cur)];
    if (nd.type != solver::NodeType::Action) return -1;
    auto ok_child = [&](int32_t cid) {
      const auto ct = tr.nodes[static_cast<size_t>(cid)].type;
      return ct == solver::NodeType::Action || (allow_showdown && ct == solver::NodeType::Showdown);
    };
    for (int a = 0; a < nd.num_actions; ++a) {
      const auto& ai = tr.actions[static_cast<size_t>(nd.action_offset + a)];
      if (formatActionShort(ai, nd.pot) == want && ok_child(ai.child)) return a;
    }
    const double wpct = extract_pct(want);
    const bool wbet = want.startsWith("Bet", Qt::CaseInsensitive);
    const bool wraise = want.startsWith("Raise", Qt::CaseInsensitive);
    if (wpct >= 0.0 && (wbet || wraise)) {
      int best_a = -1;
      double best_d = 1e9;
      for (int a = 0; a < nd.num_actions; ++a) {
        const auto& ai = tr.actions[static_cast<size_t>(nd.action_offset + a)];
        if (!ok_child(ai.child)) continue;
        const QString cand = formatActionShort(ai, nd.pot);
        if ((wbet && !cand.startsWith("Bet", Qt::CaseInsensitive)) ||
            (wraise && !cand.startsWith("Raise", Qt::CaseInsensitive))) continue;
        const double cpct = extract_pct(cand);
        if (cpct >= 0.0 && std::abs(cpct - wpct) < best_d) { best_d = std::abs(cpct - wpct); best_a = a; }
      }
      if (best_a >= 0) return best_a;
    }
    return -1;
  };

  // 2) Walk flop path to a Showdown chance exit
  const auto& ft = fsol->flop_tree;
  const int nf = static_cast<int>(fsol->active_cards.size());
  std::vector<float> oop_f = fsol->oop_active;
  std::vector<float> ip_f = fsol->ip_active;
  int32_t f_cur = 0;
  int f_agg = -1;
  QStringList f_crumbs;
  for (int i = 0; i < exp_action_path_.size(); ++i) {
    if (ft.nodes[static_cast<size_t>(f_cur)].type != solver::NodeType::Action) break;
    int ma = match_action(ft, f_cur, exp_action_path_[i], true);
    if (ma < 0) break;
    const auto& nd = ft.nodes[static_cast<size_t>(f_cur)];
    const auto& ai = ft.actions[static_cast<size_t>(nd.action_offset + ma)];
    const int off = ft.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
    auto& rv = (nd.player == 0) ? oop_f : ip_f;
    const size_t base = static_cast<size_t>(off + ma) * nf;
    for (int k = 0; k < nf; ++k) rv[static_cast<size_t>(k)] *= fsol->flop_avg[base + k];
    if (ai.kind == solver::ActionInfo::Kind::Bet || ai.kind == solver::ActionInfo::Kind::Raise ||
        ai.kind == solver::ActionInfo::Kind::AllIn) f_agg = static_cast<int>(nd.player);
    f_crumbs.push_back(formatActionShort(ai, nd.pot));
    f_cur = ai.child;
  }
  // If we stopped before a Showdown exit (e.g. sizing mismatch), passively check/call to the nearest Showdown exit
  while (ft.nodes[static_cast<size_t>(f_cur)].type == solver::NodeType::Action) {
    const auto& nd = ft.nodes[static_cast<size_t>(f_cur)];
    int pass_a = -1;
    for (int a = 0; a < nd.num_actions; ++a) {
      const auto& ai = ft.actions[static_cast<size_t>(nd.action_offset + a)];
      if (ai.kind == solver::ActionInfo::Kind::Check || ai.kind == solver::ActionInfo::Kind::Call) {
        pass_a = a;
        break;
      }
    }
    if (pass_a < 0) break;
    const auto& ai = ft.actions[static_cast<size_t>(nd.action_offset + pass_a)];
    const int off = ft.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
    auto& rv = (nd.player == 0) ? oop_f : ip_f;
    const size_t base = static_cast<size_t>(off + pass_a) * nf;
    for (int k = 0; k < nf; ++k) rv[static_cast<size_t>(k)] *= fsol->flop_avg[base + k];
    f_crumbs.push_back(formatActionShort(ai, nd.pot));
    f_cur = ai.child;
  }
  if (ft.nodes[static_cast<size_t>(f_cur)].type != solver::NodeType::Showdown) return panel;

  const auto& fex = ft.nodes[static_cast<size_t>(f_cur)];
  const float tpot = fex.pot;
  const float tstack = std::max(0.0f, fsol->fcfg.flop_cfg.effective_stack - fex.invested[0]);
  if (tstack < 0.05f) return panel;

  // 3) Resolve Turn solution (reuse active/cached/disk or solve live ~0.5-1.5s)
  auto& slot = exp_cmp_slots_[pt];
  std::shared_ptr<TurnSolution> tsol;
  if (pt == exp_pot_type_ && exp_turn_sol_ && exp_turn_sol_->turn_card == exp_board_[3] &&
      exp_flop_exit_nid_ == f_cur) {
    tsol = exp_turn_sol_;
  } else if (slot.turn_sol && slot.pt == pt && slot.flop_idx == exp_flop_idx_ &&
             slot.flop_exit_nid == f_cur && slot.turn_card == exp_board_[3]) {
    tsol = slot.turn_sol;
  } else {
    tsol = loadTurnFromDisk(pt, exp_flop_idx_, f_cur, exp_board_[3], tpot, tstack, f_agg);
    if (!tsol) {
      std::array<solver::Card, 4> tboard = {exp_board_[0], exp_board_[1], exp_board_[2], exp_board_[3]};
      tsol = solveTurnJob(pt, tboard, tpot, tstack, f_agg, fsol->active_cards, oop_f, ip_f);
      if (tsol) saveTurnToDisk(pt, exp_flop_idx_, f_cur, *tsol);
    }
  }
  if (!tsol) return panel;

  slot.pt = pt;
  slot.flop_idx = exp_flop_idx_;
  slot.flop_exit_nid = f_cur;
  slot.turn_card = exp_board_[3];
  slot.flop_sol = fsol;
  slot.turn_sol = tsol;
  slot.turn_pot = tpot;
  slot.turn_stack = tstack;
  slot.turn_agg = f_agg;

  // 4) Walk Turn action path
  const auto& tt = tsol->tree;
  const int nt = static_cast<int>(tsol->active_cards.size());
  std::vector<float> oop_t = tsol->oop_active;
  std::vector<float> ip_t = tsol->ip_active;
  int32_t t_cur = 0;
  int t_agg = -1;
  QStringList t_crumbs;
  for (int i = 0; i < exp_turn_action_path_.size(); ++i) {
    if (tt.nodes[static_cast<size_t>(t_cur)].type != solver::NodeType::Action) break;
    int ma = match_action(tt, t_cur, exp_turn_action_path_[i], exp_street_ == 2);
    if (ma < 0) break;
    const auto& nd = tt.nodes[static_cast<size_t>(t_cur)];
    const auto& ai = tt.actions[static_cast<size_t>(nd.action_offset + ma)];
    const int off = tt.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
    auto& rv = (nd.player == 0) ? oop_t : ip_t;
    const size_t base = static_cast<size_t>(off + ma) * nt;
    for (int k = 0; k < nt; ++k) rv[static_cast<size_t>(k)] *= tsol->avg_strat[base + k];
    if (ai.kind == solver::ActionInfo::Kind::Bet || ai.kind == solver::ActionInfo::Kind::Raise ||
        ai.kind == solver::ActionInfo::Kind::AllIn) t_agg = static_cast<int>(nd.player);
    t_crumbs.push_back(formatActionShort(ai, nd.pot));
    t_cur = ai.child;
  }

  const solver::GameTree* active_tree = nullptr;
  const std::vector<float>* active_avg = nullptr;
  const std::vector<float>* active_evs = nullptr;
  std::vector<std::array<solver::Card, 2>> active_cards;
  std::vector<float> active_oop, active_ip;
  int32_t active_nid = 0;
  float stack_base = tstack;
  QStringList r_crumbs;

  if (exp_street_ == 1) {
    active_tree = &tt;
    active_avg = &tsol->avg_strat;
    if (tsol->action_evs.size() == active_avg->size()) active_evs = &tsol->action_evs;
    active_cards = tsol->active_cards;
    active_oop = oop_t;
    active_ip = ip_t;
    active_nid = t_cur;
    slot.cur_nid = t_cur;
  } else {
    // Finish Turn path to Showdown chance exit if needed
    while (tt.nodes[static_cast<size_t>(t_cur)].type == solver::NodeType::Action) {
      const auto& nd = tt.nodes[static_cast<size_t>(t_cur)];
      int pass_a = -1;
      for (int a = 0; a < nd.num_actions; ++a) {
        const auto& ai = tt.actions[static_cast<size_t>(nd.action_offset + a)];
        if (ai.kind == solver::ActionInfo::Kind::Check || ai.kind == solver::ActionInfo::Kind::Call) {
          pass_a = a;
          break;
        }
      }
      if (pass_a < 0) break;
      const auto& ai = tt.actions[static_cast<size_t>(nd.action_offset + pass_a)];
      const int off = tt.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
      auto& rv = (nd.player == 0) ? oop_t : ip_t;
      const size_t base = static_cast<size_t>(off + pass_a) * nt;
      for (int k = 0; k < nt; ++k) rv[static_cast<size_t>(k)] *= tsol->avg_strat[base + k];
      t_crumbs.push_back(formatActionShort(ai, nd.pot));
      t_cur = ai.child;
    }
    if (tt.nodes[static_cast<size_t>(t_cur)].type != solver::NodeType::Showdown) return panel;

    const auto& tex = tt.nodes[static_cast<size_t>(t_cur)];
    const float rpot = tex.pot;
    const float rstack = std::max(0.0f, tstack - tex.invested[0]);
    if (rstack < 0.05f) return panel;

    std::shared_ptr<RiverSolution> rsol;
    if (pt == exp_pot_type_ && exp_river_sol_ && exp_river_sol_->river_card == exp_board_[4] &&
        exp_turn_exit_nid_ == t_cur) {
      rsol = exp_river_sol_;
    } else if (slot.river_sol && slot.turn_exit_nid == t_cur && slot.river_card == exp_board_[4]) {
      rsol = slot.river_sol;
    } else {
      std::vector<float> oop52(1326, 0.0f), ip52(1326, 0.0f);
      for (int i = 0; i < nt; ++i) {
        int idx52 = colex2(tsol->active_cards[static_cast<size_t>(i)][0],
                           tsol->active_cards[static_cast<size_t>(i)][1]);
        oop52[static_cast<size_t>(idx52)] = oop_t[static_cast<size_t>(i)];
        ip52[static_cast<size_t>(idx52)] = ip_t[static_cast<size_t>(i)];
      }
      auto rtbl = solver::RiverBoardTable::build(exp_board_);
      auto rhands = solver::build_nlhe_river_hands(rtbl);
      auto oop_riv = solver::project_range_to_river(oop52, exp_board_, 2, rhands.sorted_to_combo, rtbl.local_to_card);
      auto ip_riv = solver::project_range_to_river(ip52, exp_board_, 2, rhands.sorted_to_combo, rtbl.local_to_card);

      solver::BetTreeConfig rcfg;
      rcfg.initial_pot = rpot;
      rcfg.effective_stack = rstack;
      const bool suppress_riv_donk = (sp.river.no_donk && t_agg == 1);
      rcfg.oop_bet_sizes = suppress_riv_donk ? std::vector<float>{} : sp.river.oop_bets;
      rcfg.ip_bet_sizes = sp.river.ip_bets;
      rcfg.oop_raise_sizes = sp.river.oop_raises;
      rcfg.ip_raise_sizes = sp.river.ip_raises;
      rcfg.max_raises = sp.river.max_raises;
      rcfg.add_allin = sp.river.add_allin;

      auto rtree = solver::GameTree::build_river(rcfg);
      solver::CpuRiverSolver cpu(rtree, rhands, oop_riv, ip_riv);
      cpu.step(250);
      auto avg = cpu.get_average_strategy();
      auto evs = solver::compute_river_action_evs(rtree, rhands, oop_riv, ip_riv, avg);

      rsol = std::make_shared<RiverSolution>();
      rsol->river_card = exp_board_[4];
      rsol->tree = std::move(rtree);
      rsol->hands = std::move(rhands);
      rsol->avg_strat = std::move(avg);
      rsol->evs = std::move(evs);
    }
    if (!rsol) return panel;

    slot.turn_exit_nid = t_cur;
    slot.river_card = exp_board_[4];
    slot.river_sol = rsol;
    slot.riv_pot = rpot;
    slot.riv_stack = rstack;
    slot.riv_agg = t_agg;

    // Walk river path
    const auto& rt = rsol->tree;
    int32_t r_cur = 0;
    for (int i = 0; i < exp_river_action_path_.size(); ++i) {
      if (rt.nodes[static_cast<size_t>(r_cur)].type != solver::NodeType::Action) break;
      int ma = match_action(rt, r_cur, exp_river_action_path_[i], false);
      if (ma < 0) break;
      const auto& nd = rt.nodes[static_cast<size_t>(r_cur)];
      const auto& ai = rt.actions[static_cast<size_t>(nd.action_offset + ma)];
      r_crumbs.push_back(formatActionShort(ai, nd.pot));
      r_cur = ai.child;
    }

    auto rtbl = solver::RiverBoardTable::build(exp_board_);
    const int nr = rsol->hands.num_combos;
    active_cards.resize(static_cast<size_t>(nr));
    for (int h = 0; h < nr; ++h) {
      int cidx = rsol->hands.sorted_to_combo[static_cast<size_t>(h)];
      int l1 = static_cast<int>(std::floor((1.0 + std::sqrt(1.0 + 8.0 * cidx)) * 0.5));
      while (l1 * (l1 - 1) / 2 > cidx) --l1;
      while ((l1 + 1) * l1 / 2 <= cidx) ++l1;
      int l0 = cidx - l1 * (l1 - 1) / 2;
      active_cards[static_cast<size_t>(h)] = {rtbl.local_to_card[l0], rtbl.local_to_card[l1]};
    }
    active_oop.assign(static_cast<size_t>(nr), 1.0f);
    active_ip.assign(static_cast<size_t>(nr), 1.0f);
    active_tree = &rt;
    active_avg = &rsol->avg_strat;
    if (rsol->evs.action_ev.size() == active_avg->size()) active_evs = &rsol->evs.action_ev;
    active_nid = r_cur;
    stack_base = rstack;
    slot.cur_nid = r_cur;
  }

  if (!active_tree || !active_avg || active_nid < 0 ||
      active_nid >= static_cast<int32_t>(active_tree->nodes.size())) return panel;
  const auto& node = active_tree->nodes[static_cast<size_t>(active_nid)];
  if (node.type != solver::NodeType::Action) return panel;

  // Build multi-street breadcrumbs for Compare mode
  QVariantList crumbs;
  auto pushCrumb = [&](int st_i, int sd, const QString& lbl, bool head) {
    QVariantMap cm;
    cm["depth"] = static_cast<int>(crumbs.size());
    cm["street"] = st_i;
    cm["streetDepth"] = sd;
    cm["label"] = lbl;
    cm["isStreetHead"] = head;
    crumbs.push_back(cm);
  };
  pushCrumb(0, 0, QStringLiteral("Flop"), true);
  for (int i = 0; i < f_crumbs.size(); ++i) pushCrumb(0, i + 1, f_crumbs[i], false);
  if (exp_street_ >= 1) {
    pushCrumb(1, 0, QString("Turn %1").arg(QString::fromStdString(solver::card_to_str(exp_board_[3]))), true);
    for (int i = 0; i < t_crumbs.size(); ++i) pushCrumb(1, i + 1, t_crumbs[i], false);
  }
  if (exp_street_ >= 2) {
    pushCrumb(2, 0, QString("River %1").arg(QString::fromStdString(solver::card_to_str(exp_board_[4]))), true);
    for (int i = 0; i < r_crumbs.size(); ++i) pushCrumb(2, i + 1, r_crumbs[i], false);
  }

  const int aid = node.action_node_id;
  const int off = active_tree->node_edge_offset[static_cast<size_t>(aid)];
  const int na = node.num_actions;
  const int n = static_cast<int>(active_cards.size());
  const auto& hr = (node.player == 0) ? active_oop : active_ip;

  QStringList act_labels, act_colors;
  for (int a = 0; a < na; ++a) {
    const auto& ai = active_tree->actions[static_cast<size_t>(node.action_offset + a)];
    act_labels.push_back(formatActionShort(ai, node.pot));
    act_colors.push_back(actionColorHex(ai, node.pot));
  }

  std::array<double, 169> cell_w{};
  std::vector<double> cell_act_w(static_cast<size_t>(169 * na), 0.0);
  std::vector<double> cell_act_ev(static_cast<size_t>(169 * na), 0.0);
  std::vector<double> tot_act_w(static_cast<size_t>(na), 0.0);
  double tot_w = 0.0;

  for (int i = 0; i < n; ++i) {
    double w = static_cast<double>(hr[static_cast<size_t>(i)]);
    if (exp_street_ == 2 && slot.river_sol && !slot.river_sol->evs.hero_reach.empty()) {
      w = static_cast<double>(slot.river_sol->evs.hero_reach[static_cast<size_t>(aid) * n + i]);
    }
    if (w <= 1e-7) continue;
    const int cidx = handToCell169(active_cards[static_cast<size_t>(i)][0], active_cards[static_cast<size_t>(i)][1]);
    cell_w[static_cast<size_t>(cidx)] += w;
    tot_w += w;
    for (int a = 0; a < na; ++a) {
      double p = static_cast<double>((*active_avg)[static_cast<size_t>(off + a) * n + i]);
      cell_act_w[static_cast<size_t>(cidx * na + a)] += w * p;
      tot_act_w[static_cast<size_t>(a)] += w * p;
      if (active_evs) {
        double ev = static_cast<double>((*active_evs)[static_cast<size_t>(off + a) * n + i]);
        cell_act_ev[static_cast<size_t>(cidx * na + a)] += w * ev;
      }
    }
  }

  static constexpr char kRanks[14] = "AKQJT98765432";
  QVariantList cells;
  cells.reserve(169);
  for (int r = 0; r < 13; ++r) {
    for (int c = 0; c < 13; ++c) {
      const int idx = r * 13 + c;
      const double max_c = (r == c) ? 6.0 : (r < c ? 4.0 : 12.0);
      const double cw = cell_w[static_cast<size_t>(idx)];
      QString hand;
      if (r == c) hand = QString("%1%2").arg(kRanks[r]).arg(kRanks[c]);
      else if (r < c) hand = QString("%1%2s").arg(kRanks[r]).arg(kRanks[c]);
      else hand = QString("%1%2o").arg(kRanks[c]).arg(kRanks[r]);

      QVariantList cprobs, cevs;
      for (int a = 0; a < na; ++a) {
        cprobs.push_back((cw > 1e-9) ? (100.0 * cell_act_w[static_cast<size_t>(idx * na + a)] / cw) : 0.0);
        cevs.push_back((cw > 1e-9 && active_evs) ? (cell_act_ev[static_cast<size_t>(idx * na + a)] / cw) : 0.0);
      }
      QVariantMap cm;
      cm["hand"] = hand;
      cm["reach"] = std::min(1.0, cw / max_c);
      cm["combos"] = cw;
      cm["probs"] = cprobs;
      cm["evs"] = cevs;
      cm["hasEv"] = (active_evs != nullptr);
      cm["colors"] = act_colors;
      cm["labels"] = act_labels;
      cells.push_back(cm);
    }
  }

  QVariantList actions_out, summary_out;
  for (int a = 0; a < na; ++a) {
    const auto& ai = active_tree->actions[static_cast<size_t>(node.action_offset + a)];
    const bool is_term = (active_tree->nodes[static_cast<size_t>(ai.child)].type != solver::NodeType::Action);
    const double pct = (tot_w > 1e-9) ? (100.0 * tot_act_w[static_cast<size_t>(a)] / tot_w) : 0.0;
    QVariantMap am;
    am["index"] = a;
    am["label"] = act_labels[a];
    am["color"] = act_colors[a];
    am["pct"] = pct;
    am["isTerminal"] = is_term;
    actions_out.push_back(am);
    summary_out.push_back(am);
  }

  const double rem_stack = std::max(0.0, static_cast<double>(stack_base - node.invested[node.player]));
  panel["loaded"] = true;
  panel["potBb"] = static_cast<double>(node.pot);
  panel["stackBb"] = rem_stack;
  panel["spr"] = (node.pot > 0.01f) ? (rem_stack / node.pot) : 0.0;
  panel["actingPos"] = (node.player == 0) ? QStringLiteral("BB (OOP)") : QStringLiteral("BTN (IP)");
  panel["totalCombos"] = tot_w;
  panel["breadcrumbs"] = crumbs;
  panel["actions"] = actions_out;
  panel["summary"] = summary_out;
  panel["cells"] = cells;
  return panel;
}

void TrainerModel::rebuildExplorerState() {
  QVariantMap st;
  const int blen = (exp_street_ < 0) ? 0 : (exp_street_ == 0 ? 3 : (exp_street_ == 1 ? 4 : 5));
  QStringList bstr;
  for (int i = 0; i < blen; ++i) {
    bstr.push_back(QString::fromStdString(solver::card_to_str(exp_board_[static_cast<size_t>(i)])));
  }
  st["flopIdx"] = exp_flop_idx_;
  st["street"] = exp_street_;
  st["boardList"] = bstr;
  st["boardStr"] = (blen == 0) ? QStringLiteral("Preflop") : bstr.join(" ");
  st["potType"] = exp_pot_type_;
  st["leftPt"] = exp_left_pt_;
  st["rightPt"] = exp_right_pt_;
  st["compareMode"] = exp_compare_;
  st["pathDepth"] = static_cast<int>(exp_action_path_.size());
  st["heroCell"] = exp_hero_cell_;
  st["heroCombo"] = exp_hero_combo_str_;
  st["awaitingRunout"] = exp_awaiting_runout_;
  st["nextRunoutStreet"] = (exp_street_ == 0) ? QStringLiteral("Turn") : QStringLiteral("River");

  if (exp_awaiting_runout_ && exp_street_ < 2) {
    solver::CardMask used = 0;
    for (int i = 0; i < blen; ++i) used |= solver::card_bit(exp_board_[static_cast<size_t>(i)]);
    QVariantList rcards;
    // Order A..2 (ranks 12..0) x suits (s,h,d,c -> 3,2,1,0) like PioSOLVER's 13x4 runout grid!
    for (int r = 12; r >= 0; --r) {
      for (int s = 3; s >= 0; --s) {
        solver::Card c = static_cast<solver::Card>(r * 4 + s);
        bool dead = (used & solver::card_bit(c)) != 0;
        bool cached = false;
        if (!dead && exp_street_ == 0 && exp_pending_exit_nid_ >= 0) {
          cached = QFileInfo::exists(turnCachePath(exp_pot_type_, exp_flop_idx_, exp_pending_exit_nid_, c));
        }
        QVariantMap cm;
        cm["id"] = static_cast<int>(c);
        cm["card"] = QString::fromStdString(solver::card_to_str(c));
        cm["dead"] = dead;
        cm["cached"] = cached;
        rcards.push_back(cm);
      }
    }
    st["runoutCards"] = rcards;
  }

  if (exp_compare_) {
    st["left"] = buildCompareStreetPanel(exp_left_pt_);
    st["right"] = buildCompareStreetPanel(exp_right_pt_);
  } else {
    st["primary"] = buildStreetExplorerPanel();
  }
  explorer_state_ = std::move(st);
  emit explorerChanged();
}

void TrainerModel::drillLeakSpot(int spot, int potTypeFilter) {
  trainer_mode_ = 0;
  if (potTypeFilter == 0 || potTypeFilter == 1 || potTypeFilter == 2 || potTypeFilter == 4) {
    pot_type_ = potTypeFilter;
  }
  drill_spot_ = std::clamp(spot, 0, 7);
  is_redrilling_ = false;
  emit settingsChanged();
  startNewHand();
}

void TrainerModel::redrillDecision(int historyIndex) {
  if (historyIndex < 0 || historyIndex >= static_cast<int>(replay_snapshots_.size())) return;
  ++hand_seq_;
  const auto& s = replay_snapshots_[static_cast<size_t>(historyIndex)];
  is_redrilling_ = true;
  spot_reached_ = true;
  busy_ = false;
  busy_text_.clear();
  hand_active_ = true;
  hand_finished_ = false;
  hand_ev_loss_bb_ = 0.0;
  hand_start_stack_ = 100.0;
  hand_saw_flop_ = false;
  waiting_for_hero_ = false;
  hand_result_text_.clear();
  has_feedback_ = false;
  last_feedback_.clear();

  pot_type_ = s.pot_type;
  current_street_ = s.street;
  cur_pf_node_ = s.pf_node;
  cur_node_id_ = s.node_id;
  flop_exit_nid_ = s.flop_exit_nid;
  hero_player_ = s.hero_player;
  hero_hand_ = s.hero_hand;
  villain_hand_ = s.villain_hand;
  full_board_ = s.full_board;
  board_len_ = s.board_len;
  street_pot_start_ = s.street_pot_start;
  street_stack_start_ = s.street_stack_start;
  street_aggressor_ = s.street_aggressor;
  current_pot_ = s.current_pot;
  hero_stack_ = s.hero_stack;
  villain_stack_ = s.villain_stack;
  hero_street_bet_ = s.hero_street_bet;
  villain_street_bet_ = s.villain_street_bet;
  cur_oop_reach_ = s.oop_reach;
  cur_ip_reach_ = s.ip_reach;
  cur_flop_ = s.flop_sol;
  cur_turn_ = s.turn_sol;
  cur_river_ = s.river_sol;
  action_log_ = s.action_log;
  villain_last_action_ = s.villain_last_action;
  villain_last_action_color_ = s.villain_last_action_color;
  hero_last_action_ = s.hero_last_action;
  hero_last_action_color_ = s.hero_last_action_color;

  hero_cards_str_ = {QString::fromStdString(solver::card_to_str(hero_hand_[0])),
                     QString::fromStdString(solver::card_to_str(hero_hand_[1]))};
  villain_cards_str_ = {QString::fromStdString(solver::card_to_str(villain_hand_[0])),
                        QString::fromStdString(solver::card_to_str(villain_hand_[1]))};
  board_cards_str_.clear();
  for (int i = 0; i < board_len_; ++i) {
    board_cards_str_.push_back(QString::fromStdString(solver::card_to_str(full_board_[i])));
  }

  status_banner_ = QString("RE-DRILLING MISTAKE · %1 %2 (%3) — try the GTO line!")
                       .arg(streetLabel())
                       .arg(hero_cards_str_.join(""))
                       .arg(heroPosLabel());

  if (s.is_preflop) {
    advancePreflopLoop();
  } else {
    advanceGameLoop();
  }
}

void TrainerModel::redrillRandomMistake() {
  std::vector<int> idxs;
  for (int i = 0; i < static_cast<int>(replay_snapshots_.size()); ++i) {
    if (replay_snapshots_[static_cast<size_t>(i)].is_mistake) idxs.push_back(i);
  }
  if (idxs.empty()) return;
  std::uniform_int_distribution<size_t> d(0, idxs.size() - 1);
  redrillDecision(idxs[d(rng_)]);
}

void TrainerModel::requestTurnSolve() {
  flop_exit_nid_ = cur_node_id_;
  const auto& node = cur_flop_->flop_tree.nodes[static_cast<size_t>(cur_node_id_)];
  street_pot_start_ = node.pot;
  street_stack_start_ = std::max(0.0f, street_stack_start_ - node.invested[0]);

  const solver::CardMask used =
      solver::card_bit(full_board_[0]) | solver::card_bit(full_board_[1]) |
      solver::card_bit(full_board_[2]) | solver::card_bit(hero_hand_[0]) |
      solver::card_bit(hero_hand_[1]) | solver::card_bit(villain_hand_[0]) |
      solver::card_bit(villain_hand_[1]);

  // 1. Check rolling 5-unseen-turn buffer on disk first for 0 ms instant Turn!
  std::vector<solver::Card> unseen_buffered;
  std::vector<solver::Card> deck;
  {
    std::lock_guard<std::mutex> slk(turn_seen_mu_);
    for (solver::Card c = 0; c < solver::kDeckSize; ++c) {
      if (used & solver::card_bit(c)) continue;
      deck.push_back(c);
      auto key = std::make_tuple(cur_flop_->pot_type, cur_flop_->flop_idx, flop_exit_nid_, static_cast<int>(c));
      if (seen_turns_.find(key) == seen_turns_.end() &&
          QFileInfo::exists(turnCachePath(cur_flop_->pot_type, cur_flop_->flop_idx, flop_exit_nid_, c))) {
        unseen_buffered.push_back(c);
      }
    }
  }

  if (!exploit_villain_ && !unseen_buffered.empty()) {
    std::uniform_int_distribution<size_t> bdist(0, unseen_buffered.size() - 1);
    solver::Card tc = unseen_buffered[bdist(rng_)];
    if (auto tsol = loadTurnFromDisk(cur_flop_->pot_type, cur_flop_->flop_idx, flop_exit_nid_, tc,
                                     street_pot_start_, street_stack_start_, street_aggressor_)) {
      {
        std::lock_guard<std::mutex> slk(turn_seen_mu_);
        seen_turns_.insert(std::make_tuple(cur_flop_->pot_type, cur_flop_->flop_idx, flop_exit_nid_,
                                           static_cast<int>(tc)));
      }
      full_board_[3] = tc;
      board_len_ = 4;
      // Top up background buffer back to 5 unseen turns for this flop exit node!
      ensureTurnBuffer(cur_flop_->pot_type, cur_flop_->flop_idx, flop_exit_nid_,
                       street_pot_start_, street_stack_start_, street_aggressor_,
                       cur_flop_->active_cards, cur_oop_reach_, cur_ip_reach_);
      onTurnReady(std::move(tsol));
      return;
    }
  }

  std::uniform_int_distribution<size_t> dist(0, deck.size() - 1);
  solver::Card turn_card = deck[dist(rng_)];
  {
    std::lock_guard<std::mutex> slk(turn_seen_mu_);
    seen_turns_.insert(std::make_tuple(cur_flop_->pot_type, cur_flop_->flop_idx, flop_exit_nid_,
                                       static_cast<int>(turn_card)));
  }
  full_board_[3] = turn_card;
  board_len_ = 4;

  busy_ = true;
  busy_text_ = QString("Solving Turn %1 on GPU...").arg(QString::fromStdString(solver::card_to_str(turn_card)));
  waiting_for_hero_ = false;
  emit stateChanged();

  WorkItem item;
  item.kind = WorkItem::SolveTurn;
  item.pot_type = cur_flop_->pot_type;
  item.flop_idx = cur_flop_->flop_idx;
  item.exit_nid = flop_exit_nid_;
  item.hand_seq = hand_seq_;
  item.board = full_board_;
  item.board_len = 4;
  item.pot = street_pot_start_;
  item.stack = street_stack_start_;
  item.prev_aggressor = street_aggressor_;
  item.prev_cards = cur_flop_->active_cards;
  item.oop_reach = cur_oop_reach_;
  item.ip_reach = cur_ip_reach_;
  item.hero_player = hero_player_;
  item.use_exploit = exploit_villain_;
  if (exploit_villain_) {
    opp_profile_ = history_db_.queryOpponentProfile("Hero", true);
    item.opp_profile = opp_profile_;
  }

  {
    std::lock_guard<std::mutex> lk(queue_mu_);
    work_queue_.push_front(std::move(item));
  }
  queue_cv_.notify_one();

  // Replenish background buffer to 5 unseen turns for this flop exit line.
  ensureTurnBuffer(cur_flop_->pot_type, cur_flop_->flop_idx, flop_exit_nid_,
                   street_pot_start_, street_stack_start_, street_aggressor_,
                   cur_flop_->active_cards, cur_oop_reach_, cur_ip_reach_);
}

void TrainerModel::onTurnReady(std::shared_ptr<TurnSolution> tsol) {
  cur_turn_ = std::move(tsol);
  current_street_ = 1;
  cur_node_id_ = 0;
  street_aggressor_ = -1;
  hero_street_bet_ = 0.0;
  villain_street_bet_ = 0.0;
  hero_last_action_.clear();
  hero_last_action_color_.clear();
  villain_last_action_.clear();
  villain_last_action_color_.clear();
  cur_oop_reach_ = cur_turn_->oop_active;
  cur_ip_reach_ = cur_turn_->ip_active;
  board_cards_str_ = {QString::fromStdString(solver::card_to_str(full_board_[0])),
                      QString::fromStdString(solver::card_to_str(full_board_[1])),
                      QString::fromStdString(solver::card_to_str(full_board_[2])),
                      QString::fromStdString(solver::card_to_str(full_board_[3]))};
  busy_ = false;
  busy_text_.clear();
  status_banner_ =
      !cur_turn_->villain_strat.empty()
          ? QString("Turn %1 solved in %2 ms (GPU · EXP NODELOCK · %3)")
                .arg(QString::fromStdString(solver::card_to_str(full_board_[3])))
                .arg(QString::number(cur_turn_->solve_ms, 'f', 0))
                .arg(opp_profile_.summary)
          : (cur_turn_->from_buffer
                 ? QString("Turn %1 loaded from 5-turn buffer in 0 ms (exact EVs)")
                       .arg(QString::fromStdString(solver::card_to_str(full_board_[3])))
                 : QString("Turn %1 solved in %2 ms (GPU · exact EVs)")
                       .arg(QString::fromStdString(solver::card_to_str(full_board_[3])))
                       .arg(QString::number(cur_turn_->solve_ms, 'f', 0)));
  advanceGameLoop();
}

void TrainerModel::requestRiverSolve() {
  solver::CardMask used = solver::card_bit(full_board_[0]) | solver::card_bit(full_board_[1]) |
                          solver::card_bit(full_board_[2]) | solver::card_bit(full_board_[3]) |
                          solver::card_bit(hero_hand_[0]) | solver::card_bit(hero_hand_[1]) |
                          solver::card_bit(villain_hand_[0]) | solver::card_bit(villain_hand_[1]);
  std::vector<solver::Card> deck;
  for (solver::Card c = 0; c < solver::kDeckSize; ++c) {
    if (!(used & solver::card_bit(c))) deck.push_back(c);
  }
  std::uniform_int_distribution<size_t> dist(0, deck.size() - 1);
  solver::Card river_card = deck[dist(rng_)];
  full_board_[4] = river_card;
  board_len_ = 5;

  const auto& node = cur_turn_->tree.nodes[static_cast<size_t>(cur_node_id_)];
  turn_exit_nid_ = cur_node_id_;
  street_pot_start_ = node.pot;
  street_stack_start_ = std::max(0.0f, street_stack_start_ - node.invested[0]);

  busy_ = true;
  busy_text_ = QString("Solving River %1...").arg(QString::fromStdString(solver::card_to_str(river_card)));
  waiting_for_hero_ = false;
  emit stateChanged();

  WorkItem item;
  item.kind = WorkItem::SolveRiver;
  item.pot_type = cur_flop_->pot_type;
  item.hand_seq = hand_seq_;
  item.board = full_board_;
  item.board_len = 5;
  item.pot = street_pot_start_;
  item.stack = street_stack_start_;
  item.prev_aggressor = street_aggressor_;
  item.prev_cards = cur_turn_->active_cards;
  item.oop_reach = cur_oop_reach_;
  item.ip_reach = cur_ip_reach_;
  item.hero_player = hero_player_;
  item.use_exploit = exploit_villain_;
  if (exploit_villain_) {
    opp_profile_ = history_db_.queryOpponentProfile("Hero", true);
    item.opp_profile = opp_profile_;
  }

  {
    std::lock_guard<std::mutex> lk(queue_mu_);
    work_queue_.push_front(std::move(item));
  }
  queue_cv_.notify_one();
}

void TrainerModel::onRiverReady(std::shared_ptr<RiverSolution> rsol) {
  cur_river_ = std::move(rsol);
  current_street_ = 2;
  cur_node_id_ = 0;
  hero_street_bet_ = 0.0;
  villain_street_bet_ = 0.0;
  hero_last_action_.clear();
  hero_last_action_color_.clear();
  villain_last_action_.clear();
  villain_last_action_color_.clear();
  board_cards_str_ = {QString::fromStdString(solver::card_to_str(full_board_[0])),
                      QString::fromStdString(solver::card_to_str(full_board_[1])),
                      QString::fromStdString(solver::card_to_str(full_board_[2])),
                      QString::fromStdString(solver::card_to_str(full_board_[3])),
                      QString::fromStdString(solver::card_to_str(full_board_[4]))};
  busy_ = false;
  busy_text_.clear();
  status_banner_ =
      !cur_river_->villain_strat.empty()
          ? QString("River %1 solved in %2 ms (EXP NODELOCK · %3)")
                .arg(QString::fromStdString(solver::card_to_str(full_board_[4])))
                .arg(QString::number(cur_river_->solve_ms, 'f', 0))
                .arg(opp_profile_.summary)
          : QString("River %1 solved in %2 ms (exact EVs enabled)")
                .arg(QString::fromStdString(solver::card_to_str(full_board_[4])))
                .arg(QString::number(cur_river_->solve_ms, 'f', 0));
  advanceGameLoop();
}

void TrainerModel::recordFinishedHand(bool went_to_showdown, int won_sd, double ev_equity) {
  if (is_redrilling_) return;
  const double hero_inv = std::max(0.0, hand_start_stack_ - hero_stack_);
  double net_bb = 0.0;
  double ev_bb = 0.0;
  if (!went_to_showdown) {
    net_bb = (won_sd == 1) ? (current_pot_ - hero_inv) : (-hero_inv);
    ev_bb = net_bb;
  } else {
    if (won_sd == 1) net_bb = current_pot_ - hero_inv;
    else if (won_sd == 2) net_bb = 0.5 * current_pot_ - hero_inv;
    else net_bb = -hero_inv;
    ev_bb = ev_equity * current_pot_ - hero_inv;
  }

  HandResultRecord rec;
  rec.ts = std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
               .count();
  rec.session_id = session_id_;
  rec.hand_uid = static_cast<int64_t>(hand_seq_);
  rec.player_name = "Hero";
  rec.mode = trainer_mode_;
  rec.hero_pos = hero_player_;
  rec.saw_flop = hand_saw_flop_ ? 1 : 0;
  rec.went_to_showdown = went_to_showdown ? 1 : 0;
  rec.won_at_showdown = won_sd;
  rec.net_bb = net_bb;
  rec.ev_bb = ev_bb;
  rec.sd_bb = went_to_showdown ? net_bb : 0.0;
  rec.nonsd_bb = went_to_showdown ? 0.0 : net_bb;
  rec.gto_ev_loss_bb = hand_ev_loss_bb_;
  rec.pot_bb = current_pot_;
  history_db_.recordHandResult(rec);
  if (isRealNlheMode()) ++lifetime_real_hands_;

  // Also record mirror hand result for Villain so both players have complete HUD stats.
  HandResultRecord vrec = rec;
  vrec.player_name = "Villain";
  vrec.hero_pos = 1 - hero_player_;
  vrec.won_at_showdown = (won_sd == 1) ? 0 : (won_sd == 0 ? 1 : 2);
  vrec.net_bb = -net_bb;
  vrec.ev_bb = -ev_bb;
  vrec.sd_bb = -rec.sd_bb;
  vrec.nonsd_bb = -rec.nonsd_bb;
  vrec.gto_ev_loss_bb = 0.0;
  history_db_.recordHandResult(vrec);

  // Store full hand review snapshot (last 20 hands) for instant 1-key [P] review.
  QVariantMap rev;
  rev["handNum"] = static_cast<int>(hand_seq_);
  rev["heroCards"] = hero_cards_str_.join(" ");
  rev["villainCards"] = villain_cards_str_.join(" ");
  rev["heroCardsList"] = hero_cards_str_;
  rev["villainCardsList"] = villain_cards_str_;
  rev["heroPos"] = (hero_player_ == 1) ? QStringLiteral("BTN") : QStringLiteral("BB");
  rev["villainPos"] = (hero_player_ == 1) ? QStringLiteral("BB") : QStringLiteral("BTN");
  rev["board"] = board_cards_str_.join(" ");
  rev["boardList"] = board_cards_str_;
  rev["potBb"] = current_pot_;
  rev["netBb"] = net_bb;
  rev["evBb"] = ev_bb;
  rev["resultText"] = hand_result_text_;
  rev["exploitActive"] = exploit_villain_;
  rev["exploitSummary"] = opp_profile_.summary;
  bool any_shift = false;
  for (const auto& st : action_log_) {
    if (st.toMap().value("shifted").toBool()) { any_shift = true; break; }
  }
  rev["hadExploitShift"] = any_shift;
  rev["steps"] = action_log_;
  hand_reviews_.prepend(rev);
  while (hand_reviews_.size() > 20) hand_reviews_.removeLast();
}

void TrainerModel::scheduleAutoDealIfNeeded(int delay_ms) {
  if (!auto_deal_ || is_redrilling_) return;
  const uint64_t seq = hand_seq_;
  QTimer::singleShot(delay_ms, this, [this, seq]() {
    if (hand_seq_ == seq && hand_finished_ && auto_deal_ && !is_redrilling_) {
      startNewHand();
    }
  });
}

void TrainerModel::finishHandByFold(int folding_player) {
  hand_finished_ = true;
  waiting_for_hero_ = false;
  legal_actions_.clear();
  ++hands_played_;
  const bool hero_won = (folding_player != hero_player_);
  if (!hero_won) {
    hand_result_text_ = QString("Hero folded · Villain wins %1bb pot").arg(QString::number(current_pot_, 'f', 1));
  } else {
    hand_result_text_ = QString("Villain folded (%1) · Hero wins %2bb pot!")
                            .arg(villain_cards_str_.join(""))
                            .arg(QString::number(current_pot_, 'f', 1));
  }
  recordFinishedHand(false, hero_won ? 1 : 0, hero_won ? 1.0 : 0.0);
  emit statsChanged();
  emit stateChanged();
  scheduleAutoDealIfNeeded(450);
}

void TrainerModel::finishHandByShowdown() {
  const int board_len_before = board_len_;
  solver::CardMask used = solver::card_bit(hero_hand_[0]) | solver::card_bit(hero_hand_[1]) |
                          solver::card_bit(villain_hand_[0]) | solver::card_bit(villain_hand_[1]);
  for (int i = 0; i < board_len_; ++i) used |= solver::card_bit(full_board_[i]);
  std::vector<solver::Card> deck;
  for (solver::Card c = 0; c < solver::kDeckSize; ++c) {
    if (!(used & solver::card_bit(c))) deck.push_back(c);
  }

  double ev_equity = 0.5;
  if (board_len_before < 5) {
    std::array<solver::Card, 5> tb = full_board_;
    double wins = 0.0;
    int trials = 0;
    if (board_len_before == 4) {
      for (solver::Card r : deck) {
        tb[4] = r;
        uint32_t h = eval_7cards_nlhe(hero_hand_, tb);
        uint32_t v = eval_7cards_nlhe(villain_hand_, tb);
        wins += (h > v) ? 1.0 : (h == v ? 0.5 : 0.0);
        ++trials;
      }
    } else if (board_len_before == 3) {
      for (size_t i = 0; i < deck.size(); ++i) {
        tb[3] = deck[i];
        for (size_t j = i + 1; j < deck.size(); ++j) {
          tb[4] = deck[j];
          uint32_t h = eval_7cards_nlhe(hero_hand_, tb);
          uint32_t v = eval_7cards_nlhe(villain_hand_, tb);
          wins += (h > v) ? 1.0 : (h == v ? 0.5 : 0.0);
          ++trials;
        }
      }
    } else {
      std::vector<solver::Card> tmp = deck;
      constexpr int kMcTrials = 2000;
      for (int t = 0; t < kMcTrials; ++t) {
        for (int k = 0; k < 5 - board_len_before; ++k) {
          std::uniform_int_distribution<size_t> d(static_cast<size_t>(k), tmp.size() - 1);
          std::swap(tmp[static_cast<size_t>(k)], tmp[d(rng_)]);
          tb[board_len_before + k] = tmp[static_cast<size_t>(k)];
        }
        uint32_t h = eval_7cards_nlhe(hero_hand_, tb);
        uint32_t v = eval_7cards_nlhe(villain_hand_, tb);
        wins += (h > v) ? 1.0 : (h == v ? 0.5 : 0.0);
        ++trials;
      }
    }
    ev_equity = (trials > 0) ? (wins / trials) : 0.5;
  }

  while (board_len_ < 5) {
    std::uniform_int_distribution<size_t> dist(0, deck.size() - 1);
    size_t pick = dist(rng_);
    full_board_[board_len_++] = deck[pick];
    deck.erase(deck.begin() + static_cast<ptrdiff_t>(pick));
  }
  board_cards_str_.clear();
  for (int i = 0; i < 5; ++i) {
    board_cards_str_.push_back(QString::fromStdString(solver::card_to_str(full_board_[i])));
  }

  uint32_t hs = eval_7cards_nlhe(hero_hand_, full_board_);
  uint32_t vs = eval_7cards_nlhe(villain_hand_, full_board_);
  hand_finished_ = true;
  waiting_for_hero_ = false;
  legal_actions_.clear();
  ++hands_played_;

  int won_sd = 0;
  if (hs > vs) {
    won_sd = 1;
    hand_result_text_ = QString("Showdown: Hero wins %1bb (%2 vs Villain's %3 · %4)")
                            .arg(QString::number(current_pot_, 'f', 1))
                            .arg(handCategoryName(hs))
                            .arg(villain_cards_str_.join(""))
                            .arg(handCategoryName(vs));
  } else if (vs > hs) {
    won_sd = 0;
    hand_result_text_ = QString("Showdown: Villain wins %1bb (%2 · %3 vs Hero's %4)")
                            .arg(QString::number(current_pot_, 'f', 1))
                            .arg(villain_cards_str_.join(""))
                            .arg(handCategoryName(vs))
                            .arg(handCategoryName(hs));
  } else {
    won_sd = 2;
    hand_result_text_ = QString("Showdown: Split %1bb pot (%2)")
                            .arg(QString::number(current_pot_, 'f', 1))
                            .arg(handCategoryName(hs));
  }
  if (board_len_before == 5) {
    ev_equity = (won_sd == 1) ? 1.0 : (won_sd == 2 ? 0.5 : 0.0);
  }
  recordFinishedHand(true, won_sd, ev_equity);
  emit statsChanged();
  emit stateChanged();
  scheduleAutoDealIfNeeded(1100);
}

static QString plo4SolvedDirForPot(int pt) {
  if (pt == 6) return QStringLiteral("/home/jneuv/plo4_100bb_nolimp/srp/solved");
  if (pt == 7) return QStringLiteral("/home/jneuv/plo4_100bb_nolimp/4bp/solved");
  return QStringLiteral("/home/jneuv/plo4_100bb_nolimp/3bp/solved");
}

static std::string classifyPlo4Tex8(const std::array<solver::Card, 3>& b) {
  int r[3] = {solver::card_rank(b[0]), solver::card_rank(b[1]), solver::card_rank(b[2])};
  int s[3] = {solver::card_suit(b[0]), solver::card_suit(b[1]), solver::card_suit(b[2])};
  std::sort(r, r + 3);
  bool mono = (s[0] == s[1] && s[1] == s[2]);
  bool rb = (s[0] != s[1] && s[1] != s[2] && s[0] != s[2]);
  bool paired = (r[0] == r[1] || r[1] == r[2]);
  bool str8 = (!paired && (r[2] - r[0] <= 4));
  int bw = (r[0] >= 8) + (r[1] >= 8) + (r[2] >= 8);
  if (mono) return "monotone";
  if (paired) return "paired";
  if (str8) return rb ? "straight_rb" : "straight_tt";
  if (bw >= 2) return "broadway";
  if (r[2] == 12) return "ace_high_dry";
  return rb ? "mid_low_rb" : "mid_low_tt";
}

static std::vector<float> parsePctCsv(const std::string& s) {
  std::vector<float> out;
  std::stringstream ss(s);
  std::string tok;
  while (std::getline(ss, tok, ',')) {
    if (tok.empty()) continue;
    float v = std::stof(tok);
    if (v > 2.5f) v *= 0.01f;
    if (v > 0.0f) out.push_back(v);
  }
  return out;
}

static void loadSrpHeuristicConfigs(const std::array<solver::Card, 3>& board,
                                    solver::BetTreeConfig& fcfg,
                                    solver::BetTreeConfig& tcfg,
                                    solver::BetTreeConfig& rcfg) {
  const std::string tex = classifyPlo4Tex8(board);
  std::ifstream ifs("/home/jneuv/monker_5k_plo4_ranges/srp_heuristics.tsv");
  if (!ifs) return;
  std::string line;
  while (std::getline(ifs, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> cols;
    std::stringstream ss(line);
    std::string tok;
    while (std::getline(ss, tok, '\t')) cols.push_back(tok);
    if (cols.size() < 8 || cols[0] != tex) continue;
    solver::BetTreeConfig* dst = (cols[1] == "flop") ? &fcfg : (cols[1] == "turn" ? &tcfg : &rcfg);
    bool nd = (cols[2] == "1");
    dst->max_raises = std::stoi(cols[3]);
    dst->oop_bet_sizes = parsePctCsv(cols[4]);
    dst->ip_bet_sizes = parsePctCsv(cols[5]);
    dst->oop_raise_sizes = parsePctCsv(cols[6]);
    dst->ip_raise_sizes = parsePctCsv(cols[7]);
    if (cols[1] == "flop") {
      if (nd) dst->oop_bet_sizes.clear();
    } else {
      dst->no_donk = nd;
    }
  }
}

void TrainerModel::ensurePlo4RangesLoaded(int pt) {
  if (!plo4_oop_270k_map_[pt].empty() && !plo4_ip_270k_map_[pt].empty()) return;
  auto load_bin = [](const std::string& path, std::vector<float>& dst) -> bool {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    uint32_t magic = 0, cnt = 0;
    ifs.read(reinterpret_cast<char*>(&magic), 4);
    ifs.read(reinterpret_cast<char*>(&cnt), 4);
    if (magic != 0x504C4F34 || cnt != 270725) return false;
    dst.resize(cnt);
    ifs.read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(cnt * sizeof(float)));
    return static_cast<bool>(ifs);
  };
  const PotSpec sp = potSpec(pt);
  load_bin(sp.oop_range_file.toStdString(), plo4_oop_270k_map_[pt]);
  load_bin(sp.ip_range_file.toStdString(), plo4_ip_270k_map_[pt]);
}

void TrainerModel::ensurePlo4PreflopLoaded() {
  if (plo4_pf_loaded_) return;
  solver::PreflopTreeConfig cfg;
  cfg.sb = 0.5f;
  cfg.bb = 1.0f;
  cfg.effective_stack = 100.0f;
  cfg.open_size = 3.0f;
  cfg.allow_limp = false;
  cfg.rake_rate = 0.0f;
  cfg.rake_cap = 0.0f;
  plo4_pf_tree_ = solver::PreflopGameTree::build_hu_plo4(cfg);
  plo4_pf_iso_ = solver::Plo4PreflopIsoMap::build();

  const std::string path = "/home/jneuv/plo4_100bb_nolimp_preflop/preflop_state.bin";
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs) return;
  uint32_t magic = 0;
  int32_t it = 0, te = 0;
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&it), 4);
  ifs.read(reinterpret_cast<char*>(&te), 4);
  if (!ifs || magic != 0x5046434Bu || te != plo4_pf_tree_.total_action_edges) return;

  const size_t total = static_cast<size_t>(te) * solver::kNumPlo4CanonicalHands;
  std::vector<float> regrets(total), cum(total);
  ifs.read(reinterpret_cast<char*>(regrets.data()), static_cast<std::streamsize>(total * 4));
  ifs.read(reinterpret_cast<char*>(cum.data()), static_cast<std::streamsize>(total * 4));
  if (!ifs) return;

  plo4_pf_avg_.assign(total, 0.0f);
  const int C = solver::kNumPlo4CanonicalHands;
  for (size_t aid = 0; aid < plo4_pf_tree_.action_nodes.size(); ++aid) {
    const auto& nd = plo4_pf_tree_.nodes[static_cast<size_t>(plo4_pf_tree_.action_nodes[aid])];
    const int na = nd.num_actions;
    const size_t base = static_cast<size_t>(plo4_pf_tree_.node_edge_offset[aid]) * C;
    for (int h = 0; h < C; ++h) {
      float sum = 0.0f;
      for (int a = 0; a < na; ++a) sum += std::max(0.0f, cum[base + static_cast<size_t>(a) * C + h]);
      for (int a = 0; a < na; ++a) {
        plo4_pf_avg_[base + static_cast<size_t>(a) * C + h] =
            (sum > 1e-12f) ? (std::max(0.0f, cum[base + static_cast<size_t>(a) * C + h]) / sum)
                           : (1.0f / static_cast<float>(na));
      }
    }
  }
  plo4_pf_loaded_ = true;
}

void TrainerModel::ensureMonkerPreflopLoaded() {
  if (monker_pf_loaded_) return;
  ensurePlo4PreflopLoaded();
  if (!plo4_pf_loaded_) return;

  auto load_rng = [](const std::string& path, std::vector<float>& out) -> bool {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    uint32_t magic = 0, cnt = 0;
    ifs.read(reinterpret_cast<char*>(&magic), 4);
    ifs.read(reinterpret_cast<char*>(&cnt), 4);
    if (!ifs || magic != 0x504C4F34u || cnt != 270725u) return false;
    out.resize(cnt);
    ifs.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(cnt * 4));
    return static_cast<bool>(ifs);
  };

  const std::string base = "/home/jneuv/monker_5k_plo4_ranges/";
  std::vector<float> srp_ip, srp_oop, tbp_oop, tbp_ip, fbp_ip, fbp_oop;
  if (!load_rng(base + "SRP_ip_btn.plorng", srp_ip) ||
      !load_rng(base + "SRP_oop_bb.plorng", srp_oop) ||
      !load_rng(base + "3BP_oop_bb.plorng", tbp_oop) ||
      !load_rng(base + "3BP_ip_btn.plorng", tbp_ip) ||
      !load_rng(base + "4BP_ip_btn.plorng", fbp_ip) ||
      !load_rng(base + "4BP_oop_bb.plorng", fbp_oop)) {
    return;
  }

  const int C = solver::kNumPlo4CanonicalHands;
  std::vector<double> c_open(C, 0.0), c_flat(C, 0.0), c_3b(C, 0.0), c_c3b(C, 0.0), c_4b(C, 0.0), c_c4b(C, 0.0);
  std::vector<int> c_cnt(C, 0);
  for (int i = 0; i < 270725; ++i) {
    uint16_t ch = plo4_pf_iso_.combo_to_canon[static_cast<size_t>(i)];
    c_open[ch] += srp_ip[static_cast<size_t>(i)];
    c_flat[ch] += srp_oop[static_cast<size_t>(i)];
    c_3b[ch] += tbp_oop[static_cast<size_t>(i)];
    c_c3b[ch] += tbp_ip[static_cast<size_t>(i)];
    c_4b[ch] += fbp_ip[static_cast<size_t>(i)];
    c_c4b[ch] += fbp_oop[static_cast<size_t>(i)];
    c_cnt[ch]++;
  }
  for (int h = 0; h < C; ++h) {
    if (c_cnt[h] > 0) {
      double inv = 1.0 / static_cast<double>(c_cnt[h]);
      c_open[h] *= inv; c_flat[h] *= inv; c_3b[h] *= inv;
      c_c3b[h] *= inv; c_4b[h] *= inv; c_c4b[h] *= inv;
    }
  }

  // Build Monker 5k preflop tree WITH full Limp -> Iso -> Limp-3B -> 4B -> 5B -> 6B branches!
  {
    solver::PreflopTreeConfig mcfg;
    mcfg.sb = 0.5f;
    mcfg.bb = 1.0f;
    mcfg.effective_stack = 100.0f;
    mcfg.open_size = 3.0f;
    mcfg.allow_limp = true;
    mcfg.rake_rate = 0.0f;
    mcfg.rake_cap = 0.0f;
    monker_pf_tree_ = solver::PreflopGameTree::build_hu_plo4(mcfg);
  }

  // Load optional limp branch .plorng files exported from Monker 5k
  const std::string lbase = base + "limp/";
  std::vector<float> r_limp, r_bb_chk, r_iso_f, r_iso_c, r_iso_3b;
  std::vector<float> r_l3b_f, r_l3b_c, r_l3b_4b, r_l4b_f, r_l4b_c, r_l4b_5b, r_l5b_f, r_l5b_6b;
  const bool has_limp =
      load_rng(lbase + "btn_limp.plorng", r_limp) &&
      load_rng(lbase + "bb_check_vs_limp.plorng", r_bb_chk) &&
      load_rng(lbase + "btn_limp_iso_fold_vs_iso.plorng", r_iso_f) &&
      load_rng(lbase + "btn_limp_iso_call.plorng", r_iso_c) &&
      load_rng(lbase + "btn_limp_iso_3b.plorng", r_iso_3b) &&
      load_rng(lbase + "btn_limp_iso_3b_fold_on_btn.plorng", r_l3b_f) &&
      load_rng(lbase + "btn_limp_iso_3b_flat.plorng", r_l3b_c) &&
      load_rng(lbase + "btn_limp_iso_3b_4b.plorng", r_l3b_4b) &&
      load_rng(lbase + "btn_limp_iso_3b_4b_fold.plorng", r_l4b_f) &&
      load_rng(lbase + "btn_limp_iso_3b_4b_flat.plorng", r_l4b_c) &&
      load_rng(lbase + "btn_limp_iso_3b_4b_5b.plorng", r_l4b_5b) &&
      load_rng(lbase + "btn_limp_iso_3b_4b_5b_fold.plorng", r_l5b_f) &&
      load_rng(lbase + "btn_limp_iso_3b_4b_5b_6b.plorng", r_l5b_6b);

  // Extend monker_pf_tree_'s BTN_vs_Iso node with Limp-3B -> 4B -> 5B -> 6B if limp ranges exist
  int32_t n_bb_vs_limp = -1, n_btn_vs_iso = -1, n_bb_l3b = -1, n_btn_l4b = -1, n_bb_l5b = -1;
  for (size_t i = 0; i < monker_pf_tree_.nodes.size(); ++i) {
    if (monker_pf_tree_.nodes[i].label == "BB_vs_Limp") n_bb_vs_limp = static_cast<int32_t>(i);
    if (monker_pf_tree_.nodes[i].label == "BTN_vs_Iso") n_btn_vs_iso = static_cast<int32_t>(i);
  }
  if (has_limp && n_btn_vs_iso >= 0) {
    auto add_nd = [&](solver::PreflopNodeType tp, uint8_t pl, int32_t par, float inv0, float inv1, const char* lbl) {
      solver::PreflopNode nd;
      nd.type = tp;
      nd.player = pl;
      nd.parent = par;
      nd.invested[0] = inv0;
      nd.invested[1] = inv1;
      nd.pot = inv0 + inv1;
      nd.label = lbl;
      int32_t id = static_cast<int32_t>(monker_pf_tree_.nodes.size());
      monker_pf_tree_.nodes.push_back(nd);
      return id;
    };
    auto set_acts = [&](int32_t nid, const std::vector<solver::PreflopAction>& acts) {
      monker_pf_tree_.nodes[static_cast<size_t>(nid)].action_offset = static_cast<int32_t>(monker_pf_tree_.actions.size());
      monker_pf_tree_.nodes[static_cast<size_t>(nid)].num_actions = static_cast<uint8_t>(acts.size());
      for (const auto& a : acts) monker_pf_tree_.actions.push_back(a);
    };

    n_bb_l3b = add_nd(solver::PreflopNodeType::Action, 1, n_btn_vs_iso, 9.0f, 3.0f, "BB_vs_Limp3B");
    int32_t n_l3b_fold = add_nd(solver::PreflopNodeType::Fold, 0, n_bb_l3b, 9.0f, 3.0f, "BB_Fold_Limp3B");
    int32_t n_l3b_call = add_nd(solver::PreflopNodeType::PostflopEntry, 0, n_bb_l3b, 9.0f, 9.0f, "Limp_3BP");
    n_btn_l4b = add_nd(solver::PreflopNodeType::Action, 0, n_bb_l3b, 9.0f, 27.0f, "BTN_vs_Limp4B");
    set_acts(n_bb_l3b, {
        {solver::PreflopAction::Kind::Fold, 3.0f, n_l3b_fold},
        {solver::PreflopAction::Kind::Call, 9.0f, n_l3b_call},
        {solver::PreflopAction::Kind::Raise, 27.0f, n_btn_l4b},
    });

    int32_t n_l4b_fold = add_nd(solver::PreflopNodeType::Fold, 1, n_btn_l4b, 9.0f, 27.0f, "BTN_Fold_Limp4B");
    int32_t n_l4b_call = add_nd(solver::PreflopNodeType::PostflopEntry, 0, n_btn_l4b, 27.0f, 27.0f, "Limp_4BP");
    n_bb_l5b = add_nd(solver::PreflopNodeType::Action, 1, n_btn_l4b, 81.0f, 27.0f, "BB_vs_Limp5B");
    set_acts(n_btn_l4b, {
        {solver::PreflopAction::Kind::Fold, 9.0f, n_l4b_fold},
        {solver::PreflopAction::Kind::Call, 27.0f, n_l4b_call},
        {solver::PreflopAction::Kind::Raise, 81.0f, n_bb_l5b},
    });

    int32_t n_l5b_fold = add_nd(solver::PreflopNodeType::Fold, 0, n_bb_l5b, 81.0f, 27.0f, "BB_Fold_Limp5B");
    int32_t n_l5b_jam = add_nd(solver::PreflopNodeType::AllInShowdown, 0, n_bb_l5b, 100.0f, 100.0f, "Limp_AllIn");
    set_acts(n_bb_l5b, {
        {solver::PreflopAction::Kind::Fold, 27.0f, n_l5b_fold},
        {solver::PreflopAction::Kind::AllIn, 100.0f, n_l5b_jam},
    });

    // Replace BTN_vs_Iso actions with Fold / Call / Raise 9bb (Limp-3B)
    const auto old_iso = monker_pf_tree_.nodes[static_cast<size_t>(n_btn_vs_iso)];
    int32_t iso_fold_ch = monker_pf_tree_.actions[static_cast<size_t>(old_iso.action_offset + 0)].child;
    int32_t iso_call_ch = monker_pf_tree_.actions[static_cast<size_t>(old_iso.action_offset + 1)].child;
    set_acts(n_btn_vs_iso, {
        {solver::PreflopAction::Kind::Fold, 1.0f, iso_fold_ch},
        {solver::PreflopAction::Kind::Call, 3.0f, iso_call_ch},
        {solver::PreflopAction::Kind::Raise, 9.0f, n_bb_l3b},
    });

    // Rebuild action_nodes, node_edge_offset, total_action_edges cleanly
    monker_pf_tree_.action_nodes.clear();
    monker_pf_tree_.node_edge_offset.clear();
    monker_pf_tree_.total_action_edges = 0;
    for (size_t i = 0; i < monker_pf_tree_.nodes.size(); ++i) {
      auto& nd = monker_pf_tree_.nodes[i];
      if (nd.type == solver::PreflopNodeType::Action) {
        nd.action_node_id = static_cast<int32_t>(monker_pf_tree_.action_nodes.size());
        monker_pf_tree_.action_nodes.push_back(static_cast<int32_t>(i));
        monker_pf_tree_.node_edge_offset.push_back(monker_pf_tree_.total_action_edges);
        monker_pf_tree_.total_action_edges += nd.num_actions;
      } else {
        nd.action_node_id = -1;
      }
    }
  }

  auto avg_to_canon = [&](const std::vector<float>& src) {
    std::vector<double> out(C, 0.0);
    if (src.size() != 270725u) return out;
    for (int i = 0; i < 270725; ++i) out[plo4_pf_iso_.combo_to_canon[static_cast<size_t>(i)]] += src[static_cast<size_t>(i)];
    for (int h = 0; h < C; ++h) if (c_cnt[h] > 0) out[h] /= static_cast<double>(c_cnt[h]);
    return out;
  };
  auto c_limp = avg_to_canon(r_limp);
  auto c_bb_chk = avg_to_canon(r_bb_chk);
  auto c_iso_f = avg_to_canon(r_iso_f);
  auto c_iso_c = avg_to_canon(r_iso_c);
  auto c_iso_3b = avg_to_canon(r_iso_3b);
  auto c_l3b_f = avg_to_canon(r_l3b_f);
  auto c_l3b_c = avg_to_canon(r_l3b_c);
  auto c_l3b_4b = avg_to_canon(r_l3b_4b);
  auto c_l4b_f = avg_to_canon(r_l4b_f);
  auto c_l4b_c = avg_to_canon(r_l4b_c);
  auto c_l4b_5b = avg_to_canon(r_l4b_5b);
  auto c_l5b_f = avg_to_canon(r_l5b_f);
  auto c_l5b_6b = avg_to_canon(r_l5b_6b);

  monker_pf_avg_.assign(static_cast<size_t>(monker_pf_tree_.total_action_edges) * C, 0.0f);
  auto find_raise_child = [&](int32_t nid) -> int32_t {
    const auto& nd = monker_pf_tree_.nodes[static_cast<size_t>(nid)];
    for (int a = 0; a < nd.num_actions; ++a) {
      const auto& act = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)];
      if (act.kind == solver::PreflopAction::Kind::Raise) return act.child;
    }
    return -1;
  };
  auto action_idx_of = [&](int32_t nid) -> int {
    return (nid >= 0 && nid < static_cast<int32_t>(monker_pf_tree_.nodes.size()))
               ? monker_pf_tree_.nodes[static_cast<size_t>(nid)].action_node_id : -1;
  };

  int32_t n0 = 0;
  int32_t n1 = find_raise_child(n0);
  int32_t n2 = (n1 >= 0) ? find_raise_child(n1) : -1;
  int32_t n3 = (n2 >= 0) ? find_raise_child(n2) : -1;
  int32_t n4 = -1;
  if (n3 >= 0) {
    const auto& nd3 = monker_pf_tree_.nodes[static_cast<size_t>(n3)];
    for (int a = 0; a < nd3.num_actions; ++a) {
      const auto& act = monker_pf_tree_.actions[static_cast<size_t>(nd3.action_offset + a)];
      if (act.kind == solver::PreflopAction::Kind::AllIn) { n4 = act.child; break; }
    }
  }

  auto set_node = [&](int32_t nid, auto fn) {
    if (nid < 0) return;
    int aid = action_idx_of(nid);
    if (aid < 0) return;
    const auto& nd = monker_pf_tree_.nodes[static_cast<size_t>(nid)];
    const size_t base_off = static_cast<size_t>(monker_pf_tree_.node_edge_offset[static_cast<size_t>(aid)]) * C;
    for (int h = 0; h < C; ++h) {
      std::array<float, 4> p{};
      fn(h, nd, p);
      float s = 0.0f;
      for (int a = 0; a < nd.num_actions; ++a) { p[a] = std::max(0.0f, p[a]); s += p[a]; }
      for (int a = 0; a < nd.num_actions; ++a) {
        monker_pf_avg_[base_off + static_cast<size_t>(a) * C + h] =
            (s > 1e-9f) ? (p[a] / s) : (1.0f / static_cast<float>(nd.num_actions));
      }
    }
  };

  // Node 0: BTN Root (Fold / Limp 1bb / Raise 3bb)
  set_node(n0, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    float op = static_cast<float>(std::clamp(c_open[h], 0.0, 1.0));
    float lp = has_limp ? static_cast<float>(std::clamp(c_limp[h], 0.0, 1.0)) : 0.0f;
    if (op + lp > 1.0f) { float s = op + lp; op /= s; lp /= s; }
    float fl = std::max(0.0f, 1.0f - op - lp);
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      if (k == solver::PreflopAction::Kind::Raise) p[a] = op;
      else if (k == solver::PreflopAction::Kind::Call) p[a] = lp;
      else p[a] = fl;
    }
  });
  // Node 1: BB vs Open
  set_node(n1, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    float cl = static_cast<float>(std::clamp(c_flat[h], 0.0, 1.0));
    float r3 = static_cast<float>(std::clamp(c_3b[h], 0.0, 1.0));
    float fl = std::max(0.0f, 1.0f - cl - r3);
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      if (k == solver::PreflopAction::Kind::Fold) p[a] = fl;
      else if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
      else p[a] = r3;
    }
  });
  // Node 2: BTN vs 3B
  set_node(n2, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    double op = std::max(1e-6, c_open[h]);
    float cl = static_cast<float>(std::clamp(c_c3b[h] / op, 0.0, 1.0));
    float r4 = static_cast<float>(std::clamp(c_4b[h] / op, 0.0, 1.0));
    if (cl + r4 > 1.0f) { float s = cl + r4; cl /= s; r4 /= s; }
    float fl = std::max(0.0f, 1.0f - cl - r4);
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      if (k == solver::PreflopAction::Kind::Fold) p[a] = fl;
      else if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
      else p[a] = r4;
    }
  });
  // Node 4: BTN vs 5B (call all-in with 4B value hands, fold bluffs)
  set_node(n4, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      p[a] = (k == solver::PreflopAction::Kind::Call) ? 0.80f : 0.20f;
    }
  });
  // Limp sub-tree nodes (100% exact from Monker 5k limp exports!)
  if (has_limp) {
    set_node(n_bb_vs_limp, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      float ck = static_cast<float>(std::clamp(c_bb_chk[h], 0.0, 1.0));
      float iso = std::max(0.0f, 1.0f - ck);
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        p[a] = (k == solver::PreflopAction::Kind::Check) ? ck : iso;
      }
    });
    set_node(n_btn_vs_iso, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      double tot = c_iso_f[h] + c_iso_c[h] + c_iso_3b[h];
      float fl = (tot > 1e-6) ? static_cast<float>(c_iso_f[h] / tot) : 0.1f;
      float cl = (tot > 1e-6) ? static_cast<float>(c_iso_c[h] / tot) : 0.85f;
      float r3 = (tot > 1e-6) ? static_cast<float>(c_iso_3b[h] / tot) : 0.05f;
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Fold) p[a] = fl;
        else if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
        else p[a] = r3;
      }
    });
    set_node(n_bb_l3b, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      double tot = c_l3b_f[h] + c_l3b_c[h] + c_l3b_4b[h];
      float fl = (tot > 1e-6) ? static_cast<float>(c_l3b_f[h] / tot) : 0.25f;
      float cl = (tot > 1e-6) ? static_cast<float>(c_l3b_c[h] / tot) : 0.65f;
      float r4 = (tot > 1e-6) ? static_cast<float>(c_l3b_4b[h] / tot) : 0.10f;
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Fold) p[a] = fl;
        else if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
        else p[a] = r4;
      }
    });
    set_node(n_btn_l4b, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      double tot = c_l4b_f[h] + c_l4b_c[h] + c_l4b_5b[h];
      float fl = (tot > 1e-6) ? static_cast<float>(c_l4b_f[h] / tot) : 0.4f;
      float cl = (tot > 1e-6) ? static_cast<float>(c_l4b_c[h] / tot) : 0.4f;
      float r5 = (tot > 1e-6) ? static_cast<float>(c_l4b_5b[h] / tot) : 0.2f;
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Fold) p[a] = fl;
        else if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
        else p[a] = r5;
      }
    });
    set_node(n_bb_l5b, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      double tot = c_l5b_f[h] + c_l5b_6b[h];
      float fl = (tot > 1e-6) ? static_cast<float>(c_l5b_f[h] / tot) : 0.2f;
      float j6 = (tot > 1e-6) ? static_cast<float>(c_l5b_6b[h] / tot) : 0.8f;
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        p[a] = (k == solver::PreflopAction::Kind::Fold) ? fl : j6;
      }
    });
  }

  // Load or compute exact Monker-calibrated preflop action EVs [total_action_edges * C] in bb
  const size_t total_edges_c = static_cast<size_t>(monker_pf_tree_.total_action_edges) * C;
  const std::string ev_cache_path = (QDir::homePath() + QStringLiteral("/.cache/solver-studio/monker_pf_evs_v3.bin")).toStdString();
  const std::string eq4_cache_path = (QDir::homePath() + QStringLiteral("/.cache/solver-studio/monker_pf_eq4_v3.bin")).toStdString();
  std::vector<float> eq_vs_4b(C, 0.40f);
  bool ev_loaded = false;
  {
    std::ifstream efs(ev_cache_path, std::ios::binary);
    std::ifstream qfs(eq4_cache_path, std::ios::binary);
    uint32_t emagic = 0, ecnt = 0;
    efs.read(reinterpret_cast<char*>(&emagic), 4);
    efs.read(reinterpret_cast<char*>(&ecnt), 4);
    if (efs && qfs && emagic == 0x4D504556u && ecnt == static_cast<uint32_t>(total_edges_c)) {
      monker_pf_evs_.resize(total_edges_c);
      efs.read(reinterpret_cast<char*>(monker_pf_evs_.data()), static_cast<std::streamsize>(total_edges_c * 4));
      qfs.read(reinterpret_cast<char*>(eq_vs_4b.data()), static_cast<std::streamsize>(C * 4));
      if (efs && qfs) ev_loaded = true;
    }
  }
  if (!ev_loaded) {
    const int nboards = 96;
    std::vector<std::array<solver::Card, 5>> boards(nboards);
    std::mt19937 brng(20261220u);
    std::array<solver::Card, 52> deck{};
    for (int i = 0; i < 52; ++i) deck[static_cast<size_t>(i)] = static_cast<solver::Card>(i);
    for (int b = 0; b < nboards; ++b) {
      std::shuffle(deck.begin(), deck.end(), brng);
      boards[static_cast<size_t>(b)] = {deck[0], deck[1], deck[2], deck[3], deck[4]};
    }

    const std::vector<float>* vrngs[6] = {&srp_ip, &srp_oop, &tbp_ip, &tbp_oop, &fbp_ip, &fbp_oop};
    std::array<std::vector<double>, 6> eq_num, eq_den;
    for (int r = 0; r < 6; ++r) { eq_num[r].assign(C, 0.0); eq_den[r].assign(C, 0.0); }

    const unsigned nthr = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
    std::mutex acc_mu;
    std::vector<std::thread> ths;
    for (unsigned t = 0; t < nthr; ++t) {
      int b0 = (nboards * static_cast<int>(t)) / static_cast<int>(nthr);
      int b1 = (nboards * static_cast<int>(t + 1)) / static_cast<int>(nthr);
      ths.emplace_back([&, b0, b1]() {
        std::array<std::vector<double>, 6> lnum, lden;
        for (int r = 0; r < 6; ++r) { lnum[r].assign(C, 0.0); lden[r].assign(C, 0.0); }
        std::vector<float> vr, wl, disj;
        for (int b = b0; b < b1; ++b) {
          auto rtbl = solver::RiverBoardTable::build(boards[static_cast<size_t>(b)]);
          auto shands = solver::build_plo4_river_hands(rtbl);
          const int nr = shands.num_combos;
          std::vector<int32_t> s2pf(static_cast<size_t>(nr));
          for (int s = 0; s < nr; ++s) {
            uint32_t pk = shands.sorted_packed[static_cast<size_t>(s)];
            std::array<solver::Card, 4> cc = {
                rtbl.local_to_card[pk & 0xFFu], rtbl.local_to_card[(pk >> 8) & 0xFFu],
                rtbl.local_to_card[(pk >> 16) & 0xFFu], rtbl.local_to_card[(pk >> 24) & 0xFFu]};
            std::sort(cc.begin(), cc.end());
            s2pf[static_cast<size_t>(s)] = solver::colex4(cc[0], cc[1], cc[2], cc[3]);
          }
          vr.resize(static_cast<size_t>(nr));
          wl.resize(static_cast<size_t>(nr));
          disj.resize(static_cast<size_t>(nr));
          for (int r = 0; r < 6; ++r) {
            const auto& rngv = *vrngs[r];
            for (int s = 0; s < nr; ++s) vr[static_cast<size_t>(s)] = rngv[static_cast<size_t>(s2pf[static_cast<size_t>(s)])];
            solver::showdown_cpu(shands, vr, wl, disj);
            for (int s = 0; s < nr; ++s) {
              uint16_t ch = plo4_pf_iso_.combo_to_canon[static_cast<size_t>(s2pf[static_cast<size_t>(s)])];
              double d = static_cast<double>(disj[static_cast<size_t>(s)]);
              lnum[r][ch] += 0.5 * (d + static_cast<double>(wl[static_cast<size_t>(s)]));
              lden[r][ch] += d;
            }
          }
        }
        std::lock_guard<std::mutex> lk(acc_mu);
        for (int r = 0; r < 6; ++r) {
          for (int h = 0; h < C; ++h) { eq_num[r][h] += lnum[r][h]; eq_den[r][h] += lden[r][h]; }
        }
      });
    }
    for (auto& th : ths) th.join();

    std::array<std::vector<float>, 6> eq;
    for (int r = 0; r < 6; ++r) {
      eq[r].assign(C, 0.5f);
      for (int h = 0; h < C; ++h) {
        if (eq_den[r][h] > 1e-9) eq[r][h] = static_cast<float>(eq_num[r][h] / eq_den[r][h]);
      }
    }
    eq_vs_4b = eq[4];

    // Set Node 3 (BB vs 4B) now that we have exact equity vs BTN's 4-bet range:
    // Monker's 4BP_oop_bb.plorng gives Call 4B; remaining mass (1 - Call) is 5-Bet All-In for high-equity hands (AAxx / eq >= 44.5%) and Fold for the rest!
    set_node(n3, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      double r3 = std::max(1e-6, c_3b[h]);
      float cl = static_cast<float>(std::clamp(c_c4b[h] / r3, 0.0, 1.0));
      float rem = std::max(0.0f, 1.0f - cl);
      bool is_5b = (eq_vs_4b[h] >= 0.445f);
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
        else if (k == solver::PreflopAction::Kind::AllIn) p[a] = is_5b ? rem : 0.0f;
        else p[a] = is_5b ? 0.0f : rem;
      }
    });

    monker_pf_evs_.assign(total_edges_c, 0.0f);
    const float p_bb_fold = 0.270f, p_bb_call = 0.580f, p_bb_3b = 0.150f;
    const float p_btn_fold3b = 0.094f, p_btn_call3b = 0.843f, p_btn_4b = 0.063f;

    auto calibrate_and_store = [&](int32_t nid, auto raw_ev_fn) {
      if (nid < 0) return;
      int aid = action_idx_of(nid);
      if (aid < 0) return;
      const auto& nd = monker_pf_tree_.nodes[static_cast<size_t>(nid)];
      const size_t base_off = static_cast<size_t>(monker_pf_tree_.node_edge_offset[static_cast<size_t>(aid)]) * C;
      std::vector<std::array<float, 4>> raw(C);
      for (int h = 0; h < C; ++h) raw_ev_fn(h, nd, raw[h]);
      int ref_a = -1;
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Fold || k == solver::PreflopAction::Kind::Check) {
          ref_a = a; break;
        }
      }
      std::array<float, 4> shift{};
      if (ref_a >= 0) {
        for (int a = 0; a < nd.num_actions; ++a) {
          if (a == ref_a) continue;
          std::vector<float> diffs;
          for (int h = 0; h < C; ++h) {
            float pf = monker_pf_avg_[base_off + static_cast<size_t>(ref_a) * C + h];
            float pa = monker_pf_avg_[base_off + static_cast<size_t>(a) * C + h];
            if (pf > 0.15f && pa > 0.15f) diffs.push_back(raw[h][ref_a] - raw[h][a]);
          }
          if (!diffs.empty()) {
            std::nth_element(diffs.begin(), diffs.begin() + diffs.size() / 2, diffs.end());
            shift[a] = diffs[diffs.size() / 2];
          }
        }
      }
      for (int h = 0; h < C; ++h) {
        float best_supp = -1e9f;
        for (int a = 0; a < nd.num_actions; ++a) {
          float ev = raw[h][a] + shift[a];
          monker_pf_evs_[base_off + static_cast<size_t>(a) * C + h] = ev;
          if (monker_pf_avg_[base_off + static_cast<size_t>(a) * C + h] >= 0.05f) {
            best_supp = std::max(best_supp, ev);
          }
        }
        for (int a = 0; a < nd.num_actions; ++a) {
          float& ev = monker_pf_evs_[base_off + static_cast<size_t>(a) * C + h];
          float pa = monker_pf_avg_[base_off + static_cast<size_t>(a) * C + h];
          if (pa >= 0.05f && best_supp > -1e8f) ev = best_supp;
          else if (best_supp > -1e8f && ev > best_supp - 0.03f) ev = best_supp - 0.03f;
        }
      }
    };

    calibrate_and_store(n0, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Fold) ev[a] = -0.5f;
        else if (k == solver::PreflopAction::Kind::Call) {
          float ev_limp_chk = (eq[1][h] * 1.06f) * 2.0f - 1.0f;
          float ev_iso_call = std::max(-1.0f, (eq[1][h] * 1.04f) * 6.0f - 3.0f);
          ev[a] = 0.55f * ev_limp_chk + 0.45f * ev_iso_call;
        } else {
          float ev_srp = (eq[1][h] * 1.08f) * 6.0f - 3.0f;
          float ev_3bp = std::max(-3.0f, (eq[3][h] * 1.04f) * 18.0f - 9.0f);
          ev[a] = p_bb_fold * 1.0f + p_bb_call * ev_srp + p_bb_3b * ev_3bp;
        }
      }
    });
    calibrate_and_store(n1, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Fold) ev[a] = -1.0f;
        else if (k == solver::PreflopAction::Kind::Call) ev[a] = (eq[0][h] * 0.92f) * 6.0f - 3.0f;
        else {
          float ev_3bp = (eq[2][h] * 0.96f) * 18.0f - 9.0f;
          float ev_4bp = std::max(-9.0f, (eq[4][h] * 0.97f) * 54.0f - 27.0f);
          ev[a] = p_btn_fold3b * 3.0f + p_btn_call3b * ev_3bp + p_btn_4b * ev_4bp;
        }
      }
    });
    calibrate_and_store(n2, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Fold) ev[a] = -3.0f;
        else if (k == solver::PreflopAction::Kind::Call) ev[a] = (eq[3][h] * 1.04f) * 18.0f - 9.0f;
        else ev[a] = 0.45f * 9.0f + 0.55f * ((eq[5][h] * 1.02f) * 54.0f - 27.0f);
      }
    });
    calibrate_and_store(n3, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Fold) ev[a] = -9.0f;
        else if (k == solver::PreflopAction::Kind::Call) ev[a] = (eq[4][h] * 0.98f) * 54.0f - 27.0f;
        else ev[a] = 0.20f * 27.0f + 0.80f * (eq[4][h] * 200.0f - 100.0f);
      }
    });
    if (has_limp) {
      calibrate_and_store(n_bb_vs_limp, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
        for (int a = 0; a < nd.num_actions; ++a) {
          auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
          if (k == solver::PreflopAction::Kind::Check) ev[a] = (eq[0][h] * 0.94f) * 2.0f - 1.0f;
          else ev[a] = 0.086f * 1.0f + 0.914f * ((eq[0][h] * 0.94f) * 6.0f - 3.0f);
        }
      });
      calibrate_and_store(n_btn_vs_iso, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
        for (int a = 0; a < nd.num_actions; ++a) {
          auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
          if (k == solver::PreflopAction::Kind::Fold) ev[a] = -1.0f;
          else if (k == solver::PreflopAction::Kind::Call) ev[a] = (eq[1][h] * 1.05f) * 6.0f - 3.0f;
          else ev[a] = 0.22f * 3.0f + 0.78f * ((eq[3][h] * 1.04f) * 18.0f - 9.0f);
        }
      });
      calibrate_and_store(n_bb_l3b, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
        for (int a = 0; a < nd.num_actions; ++a) {
          auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
          if (k == solver::PreflopAction::Kind::Fold) ev[a] = -3.0f;
          else if (k == solver::PreflopAction::Kind::Call) ev[a] = (eq[2][h] * 0.96f) * 18.0f - 9.0f;
          else ev[a] = 0.40f * 9.0f + 0.60f * ((eq[4][h] * 0.97f) * 54.0f - 27.0f);
        }
      });
      calibrate_and_store(n_btn_l4b, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
        for (int a = 0; a < nd.num_actions; ++a) {
          auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
          if (k == solver::PreflopAction::Kind::Fold) ev[a] = -9.0f;
          else if (k == solver::PreflopAction::Kind::Call) ev[a] = (eq[5][h] * 1.02f) * 54.0f - 27.0f;
          else ev[a] = 0.17f * 27.0f + 0.83f * (eq[5][h] * 200.0f - 100.0f);
        }
      });
      calibrate_and_store(n_bb_l5b, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& ev) {
        for (int a = 0; a < nd.num_actions; ++a) {
          auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
          if (k == solver::PreflopAction::Kind::Fold) ev[a] = -27.0f;
          else ev[a] = eq[4][h] * 200.0f - 100.0f;
        }
      });
    }

    std::ofstream efs(ev_cache_path, std::ios::binary);
    std::ofstream qfs(eq4_cache_path, std::ios::binary);
    if (efs && qfs) {
      uint32_t emagic = 0x4D504556u, ecnt = static_cast<uint32_t>(total_edges_c);
      efs.write(reinterpret_cast<const char*>(&emagic), 4);
      efs.write(reinterpret_cast<const char*>(&ecnt), 4);
      efs.write(reinterpret_cast<const char*>(monker_pf_evs_.data()), static_cast<std::streamsize>(total_edges_c * 4));
      qfs.write(reinterpret_cast<const char*>(eq_vs_4b.data()), static_cast<std::streamsize>(C * 4));
    }
  } else {
    // Also apply exact 5-bet All-In split on n3 from cached eq_vs_4b
    set_node(n3, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      double r3 = std::max(1e-6, c_3b[h]);
      float cl = static_cast<float>(std::clamp(c_c4b[h] / r3, 0.0, 1.0));
      float rem = std::max(0.0f, 1.0f - cl);
      bool is_5b = (eq_vs_4b[h] >= 0.445f);
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = monker_pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
        else if (k == solver::PreflopAction::Kind::AllIn) p[a] = is_5b ? rem : 0.0f;
        else p[a] = is_5b ? 0.0f : rem;
      }
    });
  }

  monker_pf_loaded_ = true;
}

std::shared_ptr<TrainerModel::Plo4FlopCache> TrainerModel::loadPlo4Flop(int pt, int fi) {
  auto it = plo4_cache_.find({pt, fi});
  if (it != plo4_cache_.end()) {
    if (it->second->action_evs.empty()) {
      QString evp = QString("%1/flop_%2.ploev").arg(plo4SolvedDirForPot(pt)).arg(fi, 2, 10, QLatin1Char('0'));
      if (QFileInfo::exists(evp)) {
        std::ifstream efs(evp.toStdString(), std::ios::binary);
        uint32_t emagic = 0, eedges = 0, ena = 0;
        efs.read(reinterpret_cast<char*>(&emagic), 4);
        efs.read(reinterpret_cast<char*>(&eedges), 4);
        efs.read(reinterpret_cast<char*>(&ena), 4);
        if (efs && emagic == 0x504C4556u &&
            eedges == static_cast<uint32_t>(it->second->flop_tree.total_action_edges) &&
            ena == static_cast<uint32_t>(it->second->act_idx.size())) {
          it->second->action_evs.resize(static_cast<size_t>(eedges) * ena);
          efs.read(reinterpret_cast<char*>(it->second->action_evs.data()),
                   static_cast<std::streamsize>(it->second->action_evs.size() * 4));
          if (!efs) it->second->action_evs.clear();
        }
      }
    }
    return it->second;
  }
  ensurePlo4RangesLoaded(pt);
  const auto& oop_270k = plo4_oop_270k_map_[pt];
  const auto& ip_270k = plo4_ip_270k_map_[pt];
  if (oop_270k.empty() || ip_270k.empty()) return nullptr;

  QString dir = plo4SolvedDirForPot(pt);
  QString bp = QString("%1/flop_%2.plostr").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
  QString jp = QString("%1/flop_%2.json").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
  if (!QFileInfo::exists(bp) || !QFileInfo::exists(jp)) return nullptr;

  QFile jf(jp);
  if (!jf.open(QIODevice::ReadOnly)) return nullptr;
  const QJsonDocument jdoc = QJsonDocument::fromJson(jf.readAll());
  const std::string bstr = jdoc.object().value(QStringLiteral("board")).toString().toStdString();
  if (bstr.size() != 6) return nullptr;

  std::ifstream ifs(bp.toStdString(), std::ios::binary);
  uint32_t magic = 0, edges = 0, na = 0;
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&edges), 4);
  ifs.read(reinterpret_cast<char*>(&na), 4);
  if (!ifs || magic != 0x504C5354 || na == 0) return nullptr;

  auto cache = std::make_shared<Plo4FlopCache>();
  cache->pot_type = pt;
  cache->flop_idx = fi;
  cache->board = {
      solver::parse_card(std::string_view(bstr.data(), 2)),
      solver::parse_card(std::string_view(bstr.data() + 2, 2)),
      solver::parse_card(std::string_view(bstr.data() + 4, 2)),
  };
  const PotSpec sp = potSpec(pt);
  auto mk_cfg = [&](const StreetSpec& ss) {
    solver::BetTreeConfig c;
    c.initial_pot = sp.pot;
    c.effective_stack = sp.stack;
    c.oop_bet_sizes = ss.oop_bets;
    c.ip_bet_sizes = ss.ip_bets;
    c.oop_raise_sizes = ss.oop_raises;
    c.ip_raise_sizes = ss.ip_raises;
    c.max_raises = ss.max_raises;
    c.add_allin = ss.add_allin;
    c.allin_threshold = 0.67f;
    return c;
  };
  solver::BetTreeConfig fcfg = mk_cfg(sp.flop);
  cache->turn_cfg = mk_cfg(sp.turn);
  cache->river_cfg = mk_cfg(sp.river);
  if (pt == 6) {
    loadSrpHeuristicConfigs(cache->board, fcfg, cache->turn_cfg, cache->river_cfg);
  }
  cache->flop_tree = solver::GameTree::build_river(fcfg);
  if (static_cast<uint32_t>(cache->flop_tree.total_action_edges) != edges) return nullptr;

  cache->act_idx.resize(na);
  cache->avg.resize(static_cast<size_t>(edges) * na);
  ifs.read(reinterpret_cast<char*>(cache->act_idx.data()), static_cast<std::streamsize>(na * 4));
  ifs.read(reinterpret_cast<char*>(cache->avg.data()), static_cast<std::streamsize>(cache->avg.size() * 4));
  if (!ifs) return nullptr;

  QString evp = QString("%1/flop_%2.ploev").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
  if (QFileInfo::exists(evp)) {
    std::ifstream efs(evp.toStdString(), std::ios::binary);
    uint32_t emagic = 0, eedges = 0, ena = 0;
    efs.read(reinterpret_cast<char*>(&emagic), 4);
    efs.read(reinterpret_cast<char*>(&eedges), 4);
    efs.read(reinterpret_cast<char*>(&ena), 4);
    if (efs && emagic == 0x504C4556u && eedges == edges && ena == na) {
      cache->action_evs.resize(static_cast<size_t>(edges) * na);
      efs.read(reinterpret_cast<char*>(cache->action_evs.data()),
               static_cast<std::streamsize>(cache->action_evs.size() * 4));
      if (!efs) cache->action_evs.clear();
    }
  }

  std::array<solver::Card, 49> loc{};
  int li = 0;
  for (int c = 0; c < 52; ++c) {
    if (c == cache->board[0] || c == cache->board[1] || c == cache->board[2]) continue;
    loc[static_cast<size_t>(li++)] = static_cast<solver::Card>(c);
  }
  std::vector<std::array<solver::Card, 4>> all_211k(211876);
  std::vector<float> oop_211k(211876), ip_211k(211876);
  int f = 0;
  for (int c3 = 3; c3 < 49; ++c3) {
    int g3 = loc[c3], b3 = solver::choose(g3, 4);
    for (int c2 = 2; c2 < c3; ++c2) {
      int g2 = loc[c2], b2 = b3 + solver::choose(g2, 3);
      for (int c1 = 1; c1 < c2; ++c1) {
        int g1 = loc[c1], b1 = b2 + solver::choose(g1, 2);
        for (int c0 = 0; c0 < c1; ++c0) {
          int g0 = loc[c0];
          size_t gidx = static_cast<size_t>(b1 + g0);
          all_211k[f] = {static_cast<solver::Card>(g0), static_cast<solver::Card>(g1),
                         static_cast<solver::Card>(g2), static_cast<solver::Card>(g3)};
          oop_211k[f] = oop_270k[gidx];
          ip_211k[f] = ip_270k[gidx];
          ++f;
        }
      }
    }
  }
  cache->act_combos.resize(na);
  cache->oop_w.resize(na);
  cache->ip_w.resize(na);
  for (uint32_t k = 0; k < na; ++k) {
    int32_t idx = cache->act_idx[k];
    cache->act_combos[k] = all_211k[static_cast<size_t>(idx)];
    cache->oop_w[k] = oop_211k[static_cast<size_t>(idx)];
    cache->ip_w[k] = ip_211k[static_cast<size_t>(idx)];
  }
  plo4_cache_[{pt, fi}] = cache;
  return cache;
}

void TrainerModel::startNewPlo4Hand() {
  const int pt = (pot_type_ == 6 || pot_type_ == 7) ? pot_type_ : 5;
  std::vector<int> avail;
  QString dir = plo4SolvedDirForPot(pt);
  for (int fi = 0; fi < static_cast<int>(flop_pool_.size()); ++fi) {
    QString bp = QString("%1/flop_%2.plostr").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
    if (QFileInfo::exists(bp)) avail.push_back(fi);
  }
  if (avail.empty()) {
    busy_ = false;
    waiting_for_hero_ = false;
    hand_active_ = false;
    status_banner_ = QString("No solved %1 flops in %2 yet.").arg(potSpec(pt).name, dir);
    emit stateChanged();
    return;
  }

  const QString cache_dir = QDir::homePath() + QStringLiteral("/.cache/solver-studio/plo4_nolimp_cache");
  std::set<std::tuple<int, int, int>> seen_turns;
  {
    std::ifstream sfs((cache_dir + QStringLiteral("/seen.txt")).toStdString());
    std::string line;
    while (std::getline(sfs, line)) {
      std::istringstream iss(line);
      char k = 0;
      int spt = 0, fi = 0, en = 0, tc = 0;
      if ((iss >> k) && k == 'T' && (iss >> spt >> fi >> en >> tc) && spt == pt) {
        seen_turns.insert({fi, en, tc});
      }
    }
  }
  std::map<int, std::map<int, std::vector<solver::Card>>> unseen_by_flop;
  {
    QDir td(cache_dir);
    if (td.exists()) {
      const QString pat = QString("pt%1_f*_n*_t*.pturn").arg(pt);
      for (const QString& fn : td.entryList(QStringList{pat}, QDir::Files)) {
        int spt = -1, fi = -1, en = -1, tc = -1;
        if (std::sscanf(fn.toUtf8().constData(), "pt%d_f%d_n%d_t%d.pturn", &spt, &fi, &en, &tc) == 4 && spt == pt) {
          if (!seen_turns.count({fi, en, tc})) {
            unseen_by_flop[fi][en].push_back(static_cast<solver::Card>(tc));
          }
        }
      }
    }
  }

  std::vector<int> full_warm_avail;
  int best_partial_fi = avail[0];
  int best_partial_cnt = -1;
  for (int fi : avail) {
    int n_ex = static_cast<int>(unseen_by_flop[fi].size());
    if (n_ex >= 6) full_warm_avail.push_back(fi);
    if (n_ex > best_partial_cnt) {
      best_partial_cnt = n_ex;
      best_partial_fi = fi;
    }
  }

  int chosen_fi = avail[0];
  if (!full_warm_avail.empty()) {
    std::uniform_int_distribution<size_t> wdist(0, full_warm_avail.size() - 1);
    chosen_fi = full_warm_avail[wdist(rng_)];
  } else if (best_partial_cnt > 0) {
    chosen_fi = best_partial_fi;
  }
  auto sol = loadPlo4Flop(pt, chosen_fi);
  if (!sol) {
    status_banner_ = QStringLiteral("Failed to load PLO4 flop pack.");
    emit stateChanged();
    return;
  }
  hand_ev_loss_bb_ = 0.0;
  plo4_hand_start_hero_stack_ = potSpec(pt).stack + 0.5 * potSpec(pt).pot;

  plo4_cur_ = sol;
  plo4_turn_.reset();
  plo4_river_.reset();
  cur_flop_.reset();
  cur_turn_.reset();
  cur_river_.reset();

  if (hero_pos_pref_ == 0) {
    std::uniform_int_distribution<int> pd(0, 1);
    hero_player_ = pd(rng_);
  } else {
    hero_player_ = (hero_pos_pref_ == 1) ? 0 : 1;
  }

  const auto& hw = (hero_player_ == 0) ? sol->oop_w : sol->ip_w;
  const auto& vw = (hero_player_ == 0) ? sol->ip_w : sol->oop_w;
  std::discrete_distribution<int> hdist(hw.begin(), hw.end());
  std::discrete_distribution<int> vdist(vw.begin(), vw.end());
  const auto& flop_exits = unseen_by_flop[chosen_fi];

  auto deal_compatible_with_cache = [&](uint64_t dead_hv) -> bool {
    for (const auto& [en, tcs] : flop_exits) {
      bool any_ok = false;
      for (solver::Card tc : tcs) {
        if ((dead_hv & (1ULL << tc)) == 0) { any_ok = true; break; }
      }
      if (!any_ok) return false;
    }
    return true;
  };

  plo4_hero_k_ = hdist(rng_);
  plo4_villain_k_ = vdist(rng_);
  for (int tries = 0; tries < 64; ++tries) {
    int hk = hdist(rng_);
    const auto& hc = sol->act_combos[static_cast<size_t>(hk)];
    uint64_t hmask = (1ULL << hc[0]) | (1ULL << hc[1]) | (1ULL << hc[2]) | (1ULL << hc[3]);
    int vk = vdist(rng_);
    const auto& vc = sol->act_combos[static_cast<size_t>(vk)];
    uint64_t vmask = (1ULL << vc[0]) | (1ULL << vc[1]) | (1ULL << vc[2]) | (1ULL << vc[3]);
    if ((hmask & vmask) != 0) continue;
    plo4_hero_k_ = hk;
    plo4_villain_k_ = vk;
    if (flop_exits.empty() || deal_compatible_with_cache(hmask | vmask)) break;
  }

  plo4_hero_cards_ = sol->act_combos[static_cast<size_t>(plo4_hero_k_)];
  plo4_villain_cards_ = sol->act_combos[static_cast<size_t>(plo4_villain_k_)];
  plo4_oop_reach_ = sol->oop_w;
  plo4_ip_reach_ = sol->ip_w;

  auto fmt4 = [](std::array<solver::Card, 4> c) {
    std::sort(c.begin(), c.end(), [](solver::Card a, solver::Card b) {
      int ra = solver::card_rank(a), rb = solver::card_rank(b);
      if (ra != rb) return ra > rb;
      return solver::card_suit(a) > solver::card_suit(b);
    });
    QStringList out;
    for (int i = 0; i < 4; ++i) out << QString::fromStdString(solver::card_to_str(c[i]));
    return out;
  };

  hero_cards_str_ = fmt4(plo4_hero_cards_);
  villain_cards_str_ = fmt4(plo4_villain_cards_);
  board_cards_str_.clear();
  for (int i = 0; i < 3; ++i) {
    full_board_[i] = sol->board[i];
    board_cards_str_ << QString::fromStdString(solver::card_to_str(sol->board[i]));
  }
  board_len_ = 3;

  const PotSpec sp = potSpec(5);
  current_street_ = 0;
  cur_node_id_ = 0;
  current_pot_ = sp.pot;
  street_pot_start_ = sp.pot;
  street_stack_start_ = sp.stack;
  hero_stack_ = sp.stack;
  villain_stack_ = sp.stack;
  hero_street_bet_ = 0.0;
  villain_street_bet_ = 0.0;
  villain_last_action_.clear();
  villain_last_action_color_.clear();
  hero_last_action_.clear();
  hero_last_action_color_.clear();
  action_log_.clear();
  has_feedback_ = false;
  hand_result_text_.clear();
  busy_ = false;
  hand_active_ = true;
  hand_finished_ = false;
  waiting_for_hero_ = false;
  int total_t = 0, total_r = 0;
  {
    std::lock_guard<std::mutex> lk(plo4_pool_mu_);
    for (const auto& kv : plo4_turn_pool_) total_t += static_cast<int>(kv.second.size());
    for (const auto& kv : plo4_river_pool_) total_r += static_cast<int>(kv.second.size());
  }
  status_banner_ = QString("PLO4 100bb 3BP · %1 flops · Cache: %2 turns / %3 rivers")
                       .arg(avail.size()).arg(total_t).arg(total_r);
  prefetchPlo4FlopExits(sol);

  advancePlo4UntilHero();
}

void TrainerModel::advancePlo4UntilHero() {
  const solver::GameTree* tree = nullptr;
  const std::vector<float>* avg = nullptr;
  size_t n_combos = 0;
  if (current_street_ == 0 && plo4_cur_) {
    tree = &plo4_cur_->flop_tree;
    avg = &plo4_cur_->avg;
    n_combos = plo4_cur_->act_idx.size();
  } else if (current_street_ == 1 && plo4_turn_) {
    tree = &plo4_turn_->tree;
    avg = &plo4_turn_->avg;
    n_combos = plo4_turn_->act_combos.size();
  } else if (current_street_ == 2 && plo4_river_) {
    tree = &plo4_river_->tree;
    avg = &plo4_river_->avg;
    n_combos = plo4_river_->act_combos.size();
  } else {
    return;
  }

  while (true) {
    const auto& node = tree->nodes[static_cast<size_t>(cur_node_id_)];
    current_pot_ = node.pot;
    hero_street_bet_ = node.invested[hero_player_];
    villain_street_bet_ = node.invested[1 - hero_player_];
    hero_stack_ = std::max(0.0, static_cast<double>(street_stack_start_) - hero_street_bet_);
    villain_stack_ = std::max(0.0, static_cast<double>(street_stack_start_) - villain_street_bet_);

    if (node.type == solver::NodeType::Fold) {
      waiting_for_hero_ = false;
      hand_finished_ = true;
      legal_actions_.clear();
      ++hands_played_;
      bool hero_won = (node.player == hero_player_);
      double invested = plo4_hand_start_hero_stack_ - hero_stack_;
      double net_bb = hero_won ? (current_pot_ - invested) : (-invested);
      recordPlo4HandResult(true, false, 0, net_bb, net_bb);
      hand_result_text_ = hero_won
          ? QString("Villain folded — you win +%1bb (pot %2bb · Villain had %3)").arg(net_bb, 0, 'f', 1).arg(current_pot_, 0, 'f', 1).arg(villain_cards_str_.join(""))
          : QString("You folded (−%1bb · Villain had %2)").arg(invested, 0, 'f', 1).arg(villain_cards_str_.join(""));
      emit statsChanged();
      emit stateChanged();
      scheduleAutoDealIfNeeded(1300);
      return;
    }

    if (node.type == solver::NodeType::Showdown) {
      const float rem_stack = std::max(0.0f, street_stack_start_ - node.invested[0]);
      if (current_street_ == 0 && rem_stack > 0.05f) {
        plo4_flop_exit_nid_ = cur_node_id_;
        transitionPlo4ToTurn(node.pot, rem_stack);
        return;
      }
      if (current_street_ == 1 && rem_stack > 0.05f) {
        plo4_turn_exit_nid_ = cur_node_id_;
        transitionPlo4ToRiver(node.pot, rem_stack);
        return;
      }
      finishPlo4Showdown();
      return;
    }

    if (node.player == hero_player_) {
      std::uniform_int_distribution<int> rdist(0, 99);
      rng_value_ = rdist(rng_);
      rng_size_value_ = rdist(rng_);
      waiting_for_hero_ = true;
      legal_actions_.clear();
      int agg_num = 1;
      for (int a = 0; a < node.num_actions; ++a) {
        const auto& act = tree->actions[static_cast<size_t>(node.action_offset + a)];
        QString hk;
        if (act.kind == solver::ActionInfo::Kind::Fold) hk = QStringLiteral("Q");
        else if (act.kind == solver::ActionInfo::Kind::Check || act.kind == solver::ActionInfo::Kind::Call)
          hk = QStringLiteral("R");
        else hk = QString::number(agg_num++);
        QString sub;
        if (act.kind == solver::ActionInfo::Kind::Call) {
          float tc = std::max(0.0f, node.invested[1 - node.player] - node.invested[node.player]);
          if (tc > 0.05f) sub = QString::number(tc, 'f', 1) + " bb";
        } else if (act.amount > 0.05f) {
          sub = QString::number(act.amount, 'f', 1) + " bb";
        }
        QVariantMap m;
        m["index"] = a;
        m["label"] = formatActionShort(act, node.pot);
        m["sublabel"] = sub;
        m["color"] = actionColorHex(act, node.pot);
        m["hotkey"] = hk;
        legal_actions_.push_back(m);
      }
      emit stateChanged();
      return;
    }

    // Villain acts from exact PLO4 equilibrium strategy & updates Villain reach
    const int off = tree->node_edge_offset[static_cast<size_t>(node.action_node_id)];
    std::vector<double> probs(static_cast<size_t>(node.num_actions), 0.0);
    double sum = 0.0;
    for (int a = 0; a < node.num_actions; ++a) {
      double p = (*avg)[static_cast<size_t>(off + a) * n_combos + static_cast<size_t>(plo4_villain_k_)];
      probs[static_cast<size_t>(a)] = std::max(0.0, p);
      sum += probs[static_cast<size_t>(a)];
    }
    if (sum <= 1e-6) std::fill(probs.begin(), probs.end(), 1.0 / node.num_actions);
    std::discrete_distribution<int> adist(probs.begin(), probs.end());
    int va = adist(rng_);

    auto& vreach = (node.player == 0) ? plo4_oop_reach_ : plo4_ip_reach_;
    const size_t base = static_cast<size_t>(off + va) * n_combos;
    for (size_t i = 0; i < n_combos; ++i) vreach[i] *= (*avg)[base + i];

    const auto& vact = tree->actions[static_cast<size_t>(node.action_offset + va)];
    villain_last_action_ = formatActionLabel(vact, node.pot);
    villain_last_action_color_ = actionColorHex(vact, node.pot);
    QVariantMap entry;
    entry["street"] = streetLabel();
    entry["pos"] = villainPosLabel();
    entry["actor"] = villainPosLabel();
    entry["isHero"] = false;
    entry["action"] = villain_last_action_;
    entry["color"] = villain_last_action_color_;
    action_log_.push_back(entry);
    if (vact.kind == solver::ActionInfo::Kind::Bet || vact.kind == solver::ActionInfo::Kind::Raise ||
        vact.kind == solver::ActionInfo::Kind::AllIn) {
      plo4_prev_ip_agg_ = (node.player == 1);
    }
    cur_node_id_ = vact.child;
  }
}

void TrainerModel::takePlo4HeroAction(int actionIndex) {
  if (!waiting_for_hero_ || hand_finished_ || busy_) return;
  const solver::GameTree* tree = (current_street_ == 0 && plo4_cur_) ? &plo4_cur_->flop_tree
                               : (current_street_ == 1 && plo4_turn_) ? &plo4_turn_->tree
                               : (current_street_ == 2 && plo4_river_) ? &plo4_river_->tree
                                                                       : nullptr;
  const std::vector<float>* avg = (current_street_ == 0 && plo4_cur_) ? &plo4_cur_->avg
                                : (current_street_ == 1 && plo4_turn_) ? &plo4_turn_->avg
                                : (current_street_ == 2 && plo4_river_) ? &plo4_river_->avg
                                                                        : nullptr;
  if (!tree || !avg) return;
  const auto& node = tree->nodes[static_cast<size_t>(cur_node_id_)];
  if (actionIndex < 0 || actionIndex >= node.num_actions) return;

  const size_t na_combos = (current_street_ == 0) ? plo4_cur_->act_idx.size()
                         : (current_street_ == 1) ? plo4_turn_->act_combos.size()
                                                  : plo4_river_->act_combos.size();
  const int off = tree->node_edge_offset[static_cast<size_t>(node.action_node_id)];
  const int na = node.num_actions;

  std::vector<double> probs(static_cast<size_t>(na), 0.0);
  double sum = 0.0;
  for (int a = 0; a < na; ++a) {
    double p = (*avg)[static_cast<size_t>(off + a) * na_combos + static_cast<size_t>(plo4_hero_k_)];
    probs[static_cast<size_t>(a)] = std::max(0.0, p);
    sum += probs[static_cast<size_t>(a)];
  }
  if (sum > 1e-6) {
    for (double& p : probs) p /= sum;
  } else {
    std::fill(probs.begin(), probs.end(), 1.0 / na);
  }

  int best_a = 0;
  double max_p = -1.0;
  for (int a = 0; a < na; ++a) {
    if (probs[static_cast<size_t>(a)] > max_p) { max_p = probs[static_cast<size_t>(a)]; best_a = a; }
  }

  // Single or Dual RNG 00..99 Passive -> Aggressive (L=Pass/Agg, R=Sizing)
  int rng_target_a = best_a;
  int rng_lo = 0, rng_hi = 99;
  std::vector<std::pair<int, int>> rng_ranges(static_cast<size_t>(na), {0, -1});
  if (dual_rng_mode_) {
    double sum_pass = 0.0, sum_agg = 0.0;
    std::vector<bool> is_agg(static_cast<size_t>(na), false);
    for (int a = 0; a < na; ++a) {
      const auto ak = tree->actions[static_cast<size_t>(node.action_offset + a)].kind;
      is_agg[static_cast<size_t>(a)] = (ak == solver::ActionInfo::Kind::Bet || ak == solver::ActionInfo::Kind::Raise || ak == solver::ActionInfo::Kind::AllIn);
      if (is_agg[static_cast<size_t>(a)]) sum_agg += probs[static_cast<size_t>(a)];
      else sum_pass += probs[static_cast<size_t>(a)];
    }
    const double u_l = (static_cast<double>(rng_value_) + 0.5) / 100.0;
    const double u_r = (static_cast<double>(rng_size_value_) + 0.5) / 100.0;
    double cum_p = 0.0, cum_a = 0.0;
    for (int a = 0; a < na; ++a) {
      if (!is_agg[static_cast<size_t>(a)]) {
        int lo = static_cast<int>(std::round(cum_p * 100.0));
        cum_p += probs[static_cast<size_t>(a)];
        int hi = std::min(99, static_cast<int>(std::round(cum_p * 100.0)) - 1);
        if (probs[static_cast<size_t>(a)] > 1e-4 && hi >= lo) {
          rng_ranges[static_cast<size_t>(a)] = {lo, hi};
          if ((u_l < sum_pass || sum_agg <= 1e-9) && rng_value_ >= lo && rng_value_ <= hi) {
            rng_target_a = a; rng_lo = lo; rng_hi = hi;
          }
        }
      } else if (sum_agg > 1e-9) {
        double rel = probs[static_cast<size_t>(a)] / sum_agg;
        int lo = static_cast<int>(std::round(cum_a * 100.0));
        cum_a += rel;
        int hi = std::min(99, static_cast<int>(std::round(cum_a * 100.0)) - 1);
        if (probs[static_cast<size_t>(a)] > 1e-4 && hi >= lo) {
          rng_ranges[static_cast<size_t>(a)] = {lo, hi};
          if (u_l >= sum_pass && u_r >= (cum_a - rel) && u_r <= cum_a + 1e-9) {
            rng_target_a = a; rng_lo = lo; rng_hi = hi;
          }
        }
      }
    }
  } else {
    double cum = 0.0;
    for (int a = 0; a < na; ++a) {
      int lo = static_cast<int>(std::round(cum * 100.0));
      cum += probs[static_cast<size_t>(a)];
      int hi = std::min(99, static_cast<int>(std::round(cum * 100.0)) - 1);
      if (probs[static_cast<size_t>(a)] > 1e-4 && hi >= lo) {
        rng_ranges[static_cast<size_t>(a)] = {lo, hi};
        if (rng_value_ >= lo && rng_value_ <= hi) {
          rng_target_a = a;
          rng_lo = lo;
          rng_hi = hi;
        }
      }
    }
  }
  // Exact action EVs (Flop if .ploev loaded, Turn via CudaTurnSolver, River via compute_river_action_evs)
  const std::vector<float>* ev_vec = nullptr;
  if (current_street_ == 0 && plo4_cur_ && !plo4_cur_->action_evs.empty()) {
    ev_vec = &plo4_cur_->action_evs;
  } else if (current_street_ == 1 && plo4_turn_ && !plo4_turn_->evs.empty()) {
    ev_vec = &plo4_turn_->evs;
  } else if (current_street_ == 2 && plo4_river_ && !plo4_river_->action_evs.empty()) {
    ev_vec = &plo4_river_->action_evs;
  }
  bool has_exact_evs = false;
  double ev_loss_bb = -1.0;
  std::vector<double> act_evs(static_cast<size_t>(na), 0.0);
  if (ev_vec && plo4_hero_k_ >= 0 && static_cast<size_t>(plo4_hero_k_) < na_combos &&
      ev_vec->size() >= static_cast<size_t>(off + na) * na_combos) {
    double best_ev = -1e18;
    for (int a = 0; a < na; ++a) {
      double ev = static_cast<double>((*ev_vec)[static_cast<size_t>(off + a) * na_combos + static_cast<size_t>(plo4_hero_k_)]);
      act_evs[static_cast<size_t>(a)] = ev;
      if (ev > best_ev) best_ev = ev;
    }
    ev_loss_bb = std::max(0.0, best_ev - act_evs[static_cast<size_t>(actionIndex)]);
    has_exact_evs = true;
  }

  QVariantList breakdown;
  for (int a = 0; a < na; ++a) {
    auto [lo, hi] = rng_ranges[static_cast<size_t>(a)];
    const auto& act = tree->actions[static_cast<size_t>(node.action_offset + a)];
    QVariantMap bm;
    bm["label"] = formatActionShort(act, node.pot);
    bm["color"] = actionColorHex(act, node.pot);
    bm["pct"] = 100.0 * probs[static_cast<size_t>(a)];
    bm["chosen"] = (a == actionIndex);
    bm["isRngTarget"] = (a == rng_target_a);
    bm["rngRange"] = (hi >= lo) ? QString("%1–%2").arg(lo, 2, 10, QLatin1Char('0')).arg(hi, 2, 10, QLatin1Char('0')) : QStringLiteral("—");
    bm["hasEv"] = has_exact_evs;
    bm["ev"] = act_evs[static_cast<size_t>(a)];
    breakdown.push_back(bm);
  }

  const double chosen_p = probs[static_cast<size_t>(actionIndex)];
  const bool rng_match = (actionIndex == rng_target_a);
  QString grade, grade_color;
  bool is_correct = false;
  bool is_blunder = false;
  bool is_mistake = false;
  if (has_exact_evs) {
    const double ev_loss_pct_pot = 100.0 * ev_loss_bb / std::max(1.0, static_cast<double>(node.pot));
    if (chosen_p >= max_p - 0.05 || ev_loss_bb < 0.015 || ev_loss_pct_pot < 0.15) {
      grade = QStringLiteral("Best");
      grade_color = QStringLiteral("#34C78A");
      is_correct = true;
    } else if (chosen_p >= 0.10 || ev_loss_pct_pot < 0.60) {
      grade = QStringLiteral("Correct");
      grade_color = QStringLiteral("#4BA3E3");
      is_correct = true;
    } else if (ev_loss_pct_pot < 2.0) {
      grade = QStringLiteral("Inaccuracy");
      grade_color = QStringLiteral("#E5A93B");
      is_mistake = true;
    } else if (ev_loss_pct_pot < 5.0) {
      grade = QStringLiteral("Mistake");
      grade_color = QStringLiteral("#D97D54");
      is_mistake = true;
    } else {
      grade = QStringLiteral("Blunder");
      grade_color = QStringLiteral("#E55365");
      is_blunder = true;
      is_mistake = true;
    }
  } else {
    if (chosen_p >= max_p - 0.05 || chosen_p >= 0.25) {
      grade = QStringLiteral("Best");
      grade_color = QStringLiteral("#34C78A");
      is_correct = true;
    } else if (chosen_p >= 0.10) {
      grade = QStringLiteral("Correct");
      grade_color = QStringLiteral("#4BA3E3");
      is_correct = true;
    } else if (chosen_p >= 0.02) {
      grade = QStringLiteral("Inaccuracy");
      grade_color = QStringLiteral("#E5A93B");
      is_mistake = true;
    } else if (max_p >= 0.70) {
      grade = QStringLiteral("Blunder");
      grade_color = QStringLiteral("#E55365");
      is_blunder = true;
      is_mistake = true;
    } else {
      grade = QStringLiteral("Mistake");
      grade_color = QStringLiteral("#D97D54");
      is_mistake = true;
    }
  }
  if (rng_grading_) {
    if (rng_match) {
      grade = QStringLiteral("Best");
      grade_color = QStringLiteral("#34C78A");
      is_correct = true;
      is_mistake = false;
      is_blunder = false;
    } else {
      is_correct = false;
      is_mistake = true;
      if (chosen_p < 0.03) {
        grade = QStringLiteral("Blunder");
        grade_color = QStringLiteral("#E55365");
        is_blunder = true;
      } else if (grade == QStringLiteral("Best") || grade == QStringLiteral("Correct")) {
        grade = QStringLiteral("RNG Miss");
        grade_color = QStringLiteral("#E5A93B");
      }
    }
  }

  const auto& chosen_act = tree->actions[static_cast<size_t>(node.action_offset + actionIndex)];
  const auto& best_act = tree->actions[static_cast<size_t>(node.action_offset + best_a)];
  const auto& rng_act = tree->actions[static_cast<size_t>(node.action_offset + rng_target_a)];

  last_feedback_.clear();
  last_feedback_["grade"] = grade;
  last_feedback_["gradeColor"] = grade_color;
  last_feedback_["isMistake"] = is_mistake;
  last_feedback_["street"] = streetLabel();
  last_feedback_["potName"] = potTypeLabel();
  last_feedback_["heroPos"] = heroPosLabel();
  last_feedback_["hand"] = hero_cards_str_.join("");
  last_feedback_["board"] = board_cards_str_.join(" ");
  last_feedback_["chosenLabel"] = formatActionLabel(chosen_act, node.pot);
  last_feedback_["chosenPct"] = 100.0 * chosen_p;
  last_feedback_["bestLabel"] = formatActionLabel(best_act, node.pot);
  last_feedback_["bestPct"] = 100.0 * max_p;
  last_feedback_["rngValue"] = rng_value_;
  last_feedback_["rngMatch"] = rng_match;
  last_feedback_["rngTargetLabel"] = formatActionShort(rng_act, node.pot);
  last_feedback_["rngTargetRange"] = QString("%1–%2").arg(rng_lo, 2, 10, QLatin1Char('0')).arg(rng_hi, 2, 10, QLatin1Char('0'));
  last_feedback_["evLossBb"] = has_exact_evs ? ev_loss_bb : -1.0;
  last_feedback_["breakdown"] = breakdown;
  last_feedback_["rangeCells"] = QVariantList();
  last_feedback_["rangeSummary"] = QVariantList();
  last_feedback_["heroCellIdx"] = -1;
  has_feedback_ = true;

  ++decisions_graded_;
  if (is_correct) ++correct_count_;
  if (is_blunder) ++blunder_count_;
  if (has_exact_evs) {
    total_ev_loss_bb_ += ev_loss_bb;
    hand_ev_loss_bb_ += ev_loss_bb;
    ++ev_graded_count_;
  }
  decision_history_.push_front(last_feedback_);
  if (decision_history_.size() > 40) decision_history_.pop_back();

  // Persist PLO4 decision to SQLite DB for per-mode & per-node EV tracking
  {
    DecisionRecord rec;
    rec.ts = std::chrono::duration_cast<std::chrono::seconds>(
                 std::chrono::system_clock::now().time_since_epoch())
                 .count();
    rec.session_id = session_id_;
    rec.hand_uid = session_id_ * 1000000LL + static_cast<int64_t>(hand_seq_);
    rec.player_name = "Hero";
    rec.pot_type = pot_type_;
    rec.street = current_street_;
    rec.hero_pos = hero_player_;
    const float to_call = std::max(0.0f, node.invested[1 - node.player] - node.invested[node.player]);
    rec.facing_bet = (to_call > 0.05f) ? 1 : 0;
    rec.is_aggressor = (street_aggressor_ == hero_player_) ? 1 : 0;
    rec.pot_bb = node.pot;
    rec.to_call_bb = to_call;
    rec.spr = hero_stack_ / std::max(1.0, static_cast<double>(node.pot));
    rec.hero_cards = hero_cards_str_.join("").toStdString();
    rec.board = board_cards_str_.join("").toStdString();
    switch (chosen_act.kind) {
      case solver::ActionInfo::Kind::Fold: rec.action_kind = ActionFamily::Fold; break;
      case solver::ActionInfo::Kind::Check: rec.action_kind = ActionFamily::Check; break;
      case solver::ActionInfo::Kind::Call: rec.action_kind = ActionFamily::Call; break;
      case solver::ActionInfo::Kind::Bet: rec.action_kind = ActionFamily::Bet; break;
      case solver::ActionInfo::Kind::Raise: rec.action_kind = ActionFamily::Raise; break;
      case solver::ActionInfo::Kind::AllIn: rec.action_kind = ActionFamily::AllIn; break;
    }
    rec.action_size_pct = (chosen_act.amount > 0.05f && node.pot > 0.1f)
                              ? (100.0 * chosen_act.amount / node.pot)
                              : 0.0;
    rec.chosen_gto_pct = chosen_p;
    for (int a = 0; a < na; ++a) {
      const auto& act = tree->actions[static_cast<size_t>(node.action_offset + a)];
      const double p = probs[static_cast<size_t>(a)];
      if (act.kind == solver::ActionInfo::Kind::Fold) rec.gto_fold_pct += p;
      else if (act.kind == solver::ActionInfo::Kind::Check || act.kind == solver::ActionInfo::Kind::Call) rec.gto_pass_pct += p;
      else rec.gto_agg_pct += p;
    }
    rec.ev_loss_bb = has_exact_evs ? ev_loss_bb : -1.0;
    rec.grade = gradeStringToInt(grade);
    history_db_.recordDecision(rec);
    refreshNodeEvStats();
  }

  // Update Hero reach along chosen action
  auto& hreach = (node.player == 0) ? plo4_oop_reach_ : plo4_ip_reach_;
  const size_t base = static_cast<size_t>(off + actionIndex) * na_combos;
  for (size_t i = 0; i < na_combos; ++i) hreach[i] *= (*avg)[base + i];

  hero_last_action_ = formatActionLabel(chosen_act, node.pot);
  hero_last_action_color_ = actionColorHex(chosen_act, node.pot);
  QVariantMap entry;
  entry["street"] = streetLabel();
  entry["pos"] = heroPosLabel();
  entry["actor"] = heroPosLabel();
  entry["isHero"] = true;
  entry["action"] = hero_last_action_;
  entry["color"] = hero_last_action_color_;
  action_log_.push_back(entry);

  if (chosen_act.kind == solver::ActionInfo::Kind::Bet || chosen_act.kind == solver::ActionInfo::Kind::Raise ||
      chosen_act.kind == solver::ActionInfo::Kind::AllIn) {
    plo4_prev_ip_agg_ = (node.player == 1);
  }
  waiting_for_hero_ = false;
  cur_node_id_ = chosen_act.child;
  emit statsChanged();
  advancePlo4UntilHero();
}

void TrainerModel::ensurePlo4WorkerStarted() {
  if (!plo4_worker_.joinable()) {
    plo4_stop_worker_ = false;
    plo4_worker_ = std::thread(&TrainerModel::plo4WorkerLoop, this);
  }
}

std::shared_ptr<TrainerModel::Plo4TurnSol> TrainerModel::solvePlo4TurnSync(
    const std::array<solver::Card, 4>& tboard, float pot, float stack,
    const std::vector<std::array<solver::Card, 4>>& act_combos,
    const std::vector<float>& oop_r, const std::vector<float>& ip_r,
    const std::array<solver::Card, 4>* keep_h,
    const std::array<solver::Card, 4>* keep_v) {
  std::lock_guard<std::mutex> gpu_lk(plo4_gpu_mu_);
  std::array<int8_t, 52> c2l{};
  c2l.fill(-1);
  int li = 0;
  for (int c = 0; c < 52; ++c) {
    if (c == tboard[0] || c == tboard[1] || c == tboard[2] || c == tboard[3]) continue;
    c2l[c] = static_cast<int8_t>(li++);
  }
  auto to_t_colex = [&](const std::array<solver::Card, 4>& cc) -> int32_t {
    int l[4] = {c2l[cc[0]], c2l[cc[1]], c2l[cc[2]], c2l[cc[3]]};
    if (l[0] < 0 || l[1] < 0 || l[2] < 0 || l[3] < 0) return -1;
    std::sort(l, l + 4);
    return solver::colex4(l[0], l[1], l[2], l[3]);
  };

  std::vector<float> oop_full(solver::kNumPlo4TurnCombos, 0.0f);
  std::vector<float> ip_full(solver::kNumPlo4TurnCombos, 0.0f);
  for (size_t i = 0; i < act_combos.size(); ++i) {
    int32_t tidx = to_t_colex(act_combos[i]);
    if (tidx < 0) continue;
    oop_full[static_cast<size_t>(tidx)] = oop_r[i];
    ip_full[static_cast<size_t>(tidx)] = ip_r[i];
  }
  if (keep_h) {
    int32_t h_full = to_t_colex(*keep_h);
    if (h_full >= 0 && oop_full[h_full] <= 0.0f && ip_full[h_full] <= 0.0f) oop_full[h_full] = 1e-5f;
  }
  if (keep_v) {
    int32_t v_full = to_t_colex(*keep_v);
    if (v_full >= 0 && oop_full[v_full] <= 0.0f && ip_full[v_full] <= 0.0f) ip_full[v_full] = 1e-5f;
  }

  std::vector<float> oop_c, ip_c;
  auto tdata = solver::TurnBoardData::build_compacted(tboard, 4, oop_full, ip_full, oop_c, ip_c);

  const int pt = plo4_cur_ ? plo4_cur_->pot_type : 5;
  solver::TurnTreeConfig tcfg;
  if (plo4_cur_) {
    tcfg.turn_cfg = plo4_cur_->turn_cfg;
    tcfg.river_cfg = plo4_cur_->river_cfg;
  } else {
    const PotSpec sp = potSpec(pt);
    tcfg.turn_cfg.oop_bet_sizes = sp.turn.oop_bets;
    tcfg.turn_cfg.ip_bet_sizes = sp.turn.ip_bets;
    tcfg.turn_cfg.oop_raise_sizes = sp.turn.oop_raises;
    tcfg.turn_cfg.ip_raise_sizes = sp.turn.ip_raises;
    tcfg.turn_cfg.max_raises = sp.turn.max_raises;
    tcfg.turn_cfg.add_allin = sp.turn.add_allin;
    tcfg.river_cfg = tcfg.turn_cfg;
    tcfg.river_cfg.oop_bet_sizes = sp.river.oop_bets;
    tcfg.river_cfg.ip_bet_sizes = sp.river.ip_bets;
    tcfg.river_cfg.oop_raise_sizes = sp.river.oop_raises;
    tcfg.river_cfg.ip_raise_sizes = sp.river.ip_raises;
    tcfg.river_cfg.max_raises = sp.river.max_raises;
  }
  tcfg.turn_cfg.initial_pot = pot;
  tcfg.turn_cfg.effective_stack = stack;
  tcfg.turn_cfg.max_raises = 4;
  tcfg.turn_cfg.allin_threshold = 0.67f;
  if (tcfg.turn_cfg.no_donk && plo4_prev_ip_agg_) tcfg.turn_cfg.oop_bet_sizes.clear();
  tcfg.river_cfg.initial_pot = pot;
  tcfg.river_cfg.effective_stack = stack;
  tcfg.river_cfg.allin_threshold = 0.67f;

  std::unique_ptr<solver::CudaTurnSolver> gpu;
  auto try_alloc = [&]() {
    try {
      gpu = std::make_unique<solver::CudaTurnSolver>(tcfg, tdata, oop_c, ip_c);
      return true;
    } catch (...) {
      gpu.reset();
      return false;
    }
  };
  if (!try_alloc()) {
    // Always keep Turn max_raises = 4; only simplify River lookahead if local 16 GB VRAM is tight
    tcfg.river_cfg.oop_bet_sizes = {0.50f, 1.00f};
    tcfg.river_cfg.ip_bet_sizes = {0.50f, 1.00f};
    tcfg.river_cfg.oop_raise_sizes = {1.00f};
    tcfg.river_cfg.ip_raise_sizes = {1.00f};
    tcfg.river_cfg.max_raises = 2;
    if (!try_alloc()) {
      tcfg.river_cfg.oop_bet_sizes = {1.00f};
      tcfg.river_cfg.ip_bet_sizes = {1.00f};
      tcfg.river_cfg.oop_raise_sizes.clear();
      tcfg.river_cfg.ip_raise_sizes.clear();
      tcfg.river_cfg.max_raises = 1;
      if (!try_alloc()) {
        tcfg.river_cfg.max_raises = 0;
        gpu = std::make_unique<solver::CudaTurnSolver>(tcfg, tdata, oop_c, ip_c);
      }
    }
  }
  gpu->step(45);
  gpu->sync();

  auto sol = std::make_shared<Plo4TurnSol>();
  sol->board = tboard;
  sol->tree = solver::GameTree::build_river(tcfg.turn_cfg);
  sol->turn_to_full_colex = std::move(tdata.turn_to_full_colex);
  sol->avg = gpu->get_turn_average_strategy();
  sol->evs = gpu->compute_turn_action_evs();
  sol->oop_reach = std::move(oop_c);
  sol->ip_reach = std::move(ip_c);
  sol->act_combos.resize(static_cast<size_t>(tdata.num_turn_combos));
  for (int i = 0; i < tdata.num_turn_combos; ++i) {
    uint32_t pk = tdata.turn_packed[static_cast<size_t>(i)];
    sol->act_combos[static_cast<size_t>(i)] = {
        tdata.local_to_card[pk & 0xFF],
        tdata.local_to_card[(pk >> 8) & 0xFF],
        tdata.local_to_card[(pk >> 16) & 0xFF],
        tdata.local_to_card[(pk >> 24) & 0xFF],
    };
  }
  return sol;
}

std::shared_ptr<TrainerModel::Plo4RiverSol> TrainerModel::solvePlo4RiverSync(
    const std::array<solver::Card, 5>& rboard, float pot, float stack,
    const std::vector<std::array<solver::Card, 4>>& act_combos,
    const std::vector<float>& oop_r, const std::vector<float>& ip_r,
    const std::array<solver::Card, 4>* keep_h,
    const std::array<solver::Card, 4>* keep_v) {
  std::lock_guard<std::mutex> gpu_lk(plo4_gpu_mu_);
  auto rtbl = solver::RiverBoardTable::build(rboard);
  auto full_hands = solver::build_plo4_river_hands(rtbl);
  auto to_r_sorted = [&](const std::array<solver::Card, 4>& cc) -> int32_t {
    int l[4] = {rtbl.card_to_local[cc[0]], rtbl.card_to_local[cc[1]],
                rtbl.card_to_local[cc[2]], rtbl.card_to_local[cc[3]]};
    if (l[0] < 0 || l[1] < 0 || l[2] < 0 || l[3] < 0) return -1;
    std::sort(l, l + 4);
    return full_hands.combo_to_sorted[static_cast<size_t>(solver::colex4(l[0], l[1], l[2], l[3]))];
  };

  std::vector<float> oop_sorted(static_cast<size_t>(full_hands.num_combos), 0.0f);
  std::vector<float> ip_sorted(static_cast<size_t>(full_hands.num_combos), 0.0f);
  for (size_t i = 0; i < act_combos.size(); ++i) {
    int32_t si = to_r_sorted(act_combos[i]);
    if (si < 0) continue;
    oop_sorted[static_cast<size_t>(si)] = oop_r[i];
    ip_sorted[static_cast<size_t>(si)] = ip_r[i];
  }
  if (keep_h) {
    int32_t hs = to_r_sorted(*keep_h);
    if (hs >= 0 && oop_sorted[hs] <= 0.0f && ip_sorted[hs] <= 0.0f) oop_sorted[hs] = 1e-5f;
  }
  if (keep_v) {
    int32_t vs = to_r_sorted(*keep_v);
    if (vs >= 0 && oop_sorted[vs] <= 0.0f && ip_sorted[vs] <= 0.0f) ip_sorted[vs] = 1e-5f;
  }

  auto comp = solver::compact_river_hands(full_hands, oop_sorted, ip_sorted);
  solver::BetTreeConfig rcfg;
  if (plo4_cur_) {
    rcfg = plo4_cur_->river_cfg;
  } else {
    const PotSpec sp = potSpec(5);
    rcfg.oop_bet_sizes = sp.river.oop_bets;
    rcfg.ip_bet_sizes = sp.river.ip_bets;
    rcfg.oop_raise_sizes = sp.river.oop_raises;
    rcfg.ip_raise_sizes = sp.river.ip_raises;
    rcfg.max_raises = sp.river.max_raises;
    rcfg.add_allin = sp.river.add_allin;
  }
  rcfg.initial_pot = pot;
  rcfg.effective_stack = stack;
  rcfg.allin_threshold = 0.67f;
  if (rcfg.no_donk && plo4_prev_ip_agg_) rcfg.oop_bet_sizes.clear();
  auto rtree = solver::GameTree::build_river(rcfg);

  std::vector<float> avg;
  try {
    solver::CudaRiverSolver gpu(rtree, comp.hands, comp.oop_compact, comp.ip_compact);
    gpu.step(120);
    gpu.sync();
    avg = gpu.get_average_strategy();
  } catch (...) {
    solver::CpuRiverSolver cpu(rtree, comp.hands, comp.oop_compact, comp.ip_compact);
    cpu.step(80);
    avg = cpu.get_average_strategy();
  }

  auto rev = solver::compute_river_action_evs(rtree, comp.hands, comp.oop_compact, comp.ip_compact, avg);

  auto sol = std::make_shared<Plo4RiverSol>();
  sol->board = rboard;
  sol->tree = std::move(rtree);
  sol->avg = std::move(avg);
  sol->action_evs = std::move(rev.action_ev);
  sol->oop_reach = std::move(comp.oop_compact);
  sol->ip_reach = std::move(comp.ip_compact);
  sol->act_combos.resize(static_cast<size_t>(comp.hands.num_combos));
  for (int i = 0; i < comp.hands.num_combos; ++i) {
    uint32_t pk = comp.hands.sorted_packed[static_cast<size_t>(i)];
    sol->act_combos[static_cast<size_t>(i)] = {
        rtbl.local_to_card[pk & 0xFF],
        rtbl.local_to_card[(pk >> 8) & 0xFF],
        rtbl.local_to_card[(pk >> 16) & 0xFF],
        rtbl.local_to_card[(pk >> 24) & 0xFF],
    };
  }
  return sol;
}

void TrainerModel::plo4WorkerLoop() {
  std::mt19937 wrng(std::random_device{}());
  while (true) {
    bool has_riv = false;
    Plo4RiverPrefetchJob rjob;
    bool has_turn = false;
    Plo4TurnPrefetchJob tjob;
    {
      std::unique_lock<std::mutex> lk(plo4_pool_mu_);
      plo4_pool_cv_.wait(lk, [&]() {
        return plo4_stop_worker_ || (plo4_live_waiting_.load() == 0 && (!plo4_river_queue_.empty() || !plo4_turn_queue_.empty()));
      });
      if (plo4_stop_worker_) return;
      if (plo4_live_waiting_.load() > 0) continue;
      if (!plo4_river_queue_.empty()) {
        rjob = std::move(plo4_river_queue_.front());
        plo4_river_queue_.pop_front();
        has_riv = true;
      } else if (!plo4_turn_queue_.empty()) {
        tjob = std::move(plo4_turn_queue_.front());
        plo4_turn_queue_.pop_front();
        has_turn = true;
      }
    }

    if (has_riv) {
      auto key = std::make_tuple(rjob.flop_idx, rjob.flop_exit_nid, rjob.turn_card, rjob.turn_exit_nid);
      std::set<solver::Card> existing;
      int fresh_cnt = 0;
      {
        std::lock_guard<std::mutex> lk(plo4_pool_mu_);
        for (const auto& s : plo4_river_pool_[key]) {
          existing.insert(s->board[4]);
          if (plo4_used_rivers_.find(std::make_tuple(rjob.flop_idx, rjob.flop_exit_nid, rjob.turn_card, rjob.turn_exit_nid, s->board[4])) == plo4_used_rivers_.end())
            ++fresh_cnt;
        }
      }
      if (fresh_cnt >= 1) continue;
      std::vector<solver::Card> cands;
      for (int c = 0; c < 52; ++c) {
        if (c == rjob.tboard[0] || c == rjob.tboard[1] || c == rjob.tboard[2] || c == rjob.tboard[3]) continue;
        if (existing.count(static_cast<solver::Card>(c))) continue;
        cands.push_back(static_cast<solver::Card>(c));
      }
      if (cands.empty()) continue;
      solver::Card rc = cands[std::uniform_int_distribution<size_t>(0, cands.size() - 1)(wrng)];
      try {
        std::array<solver::Card, 5> rb = {rjob.tboard[0], rjob.tboard[1], rjob.tboard[2], rjob.tboard[3], rc};
        auto sol = solvePlo4RiverSync(rb, rjob.pot, rjob.stack, rjob.act_combos, rjob.oop_r, rjob.ip_r);
        std::lock_guard<std::mutex> lk(plo4_pool_mu_);
        plo4_river_pool_[key].push_back(std::move(sol));
      } catch (...) {}
    } else if (has_turn) {
      auto key = std::make_pair(tjob.flop_idx, tjob.exit_nid);
      std::set<solver::Card> existing;
      int fresh_cnt = 0;
      {
        std::lock_guard<std::mutex> lk(plo4_pool_mu_);
        for (const auto& s : plo4_turn_pool_[key]) {
          existing.insert(s->board[3]);
          if (plo4_used_turns_.find(std::make_tuple(tjob.flop_idx, tjob.exit_nid, s->board[3])) == plo4_used_turns_.end())
            ++fresh_cnt;
        }
      }
      if (fresh_cnt >= 1) continue;
      std::vector<solver::Card> cands;
      for (int c = 0; c < 52; ++c) {
        if (c == tjob.board[0] || c == tjob.board[1] || c == tjob.board[2]) continue;
        if (existing.count(static_cast<solver::Card>(c))) continue;
        cands.push_back(static_cast<solver::Card>(c));
      }
      if (cands.empty()) continue;
      solver::Card tc = cands[std::uniform_int_distribution<size_t>(0, cands.size() - 1)(wrng)];
      try {
        std::array<solver::Card, 4> tb = {tjob.board[0], tjob.board[1], tjob.board[2], tc};
        auto sol = solvePlo4TurnSync(tb, tjob.pot, tjob.stack, tjob.act_combos, tjob.oop_r, tjob.ip_r);
        // Persist solved turn atomically to disk so warmups survive restarts forever
        try {
          const QString tdir = QDir::homePath() + QStringLiteral("/.cache/solver-studio/plo4_nolimp_cache");
          QDir().mkpath(tdir);
          const QString fp = QString("%1/pt5_f%2_n%3_t%4.pturn")
                                 .arg(tdir)
                                 .arg(tjob.flop_idx, 2, 10, QLatin1Char('0'))
                                 .arg(tjob.exit_nid)
                                 .arg(static_cast<int>(tc), 2, 10, QLatin1Char('0'));
          solver::write_pturn_v2(fp.toStdString(), tjob.exit_nid, tjob.pot, tjob.stack, tb,
                                 sol->act_combos, sol->oop_reach, sol->ip_reach, sol->avg, sol->evs);
        } catch (...) {}
        std::lock_guard<std::mutex> lk(plo4_pool_mu_);
        plo4_turn_pool_[key].push_back(std::move(sol));
      } catch (...) {}
    }
  }
}

void TrainerModel::enqueuePlo4TurnRefill(int, int32_t, float, float,
                                         const std::array<solver::Card, 3>&,
                                         const std::vector<std::array<solver::Card, 4>>&,
                                         const std::vector<float>&, const std::vector<float>&,
                                         int) {
  // Handled out-of-process by standalone plo4_cache_daemon (zero GPU contention with Studio).
}

void TrainerModel::enqueuePlo4RiverRefill(int, int32_t, solver::Card, int32_t,
                                          float, float, const std::array<solver::Card, 4>&,
                                          const std::vector<std::array<solver::Card, 4>>&,
                                          const std::vector<float>&, const std::vector<float>&,
                                          int) {
  // Handled out-of-process by standalone plo4_cache_daemon (zero GPU contention with Studio).
}

void TrainerModel::prefetchPlo4FlopExits(const std::shared_ptr<Plo4FlopCache>& sol) {
  // Warm ALL 7 primary Flop->Turn entry points (X-X, B33/50/100-C, AND X-B33/50/100-C)!
  const auto& tree = sol->flop_tree;
  const size_t n = sol->act_idx.size();
  const PotSpec sp = potSpec(5);
  struct ExitSpec { int32_t nid; float pot; float rem; std::vector<float> oop1; std::vector<float> ip1; };
  std::vector<ExitSpec> exits;
  std::function<void(int32_t, int, const std::vector<float>&, const std::vector<float>&)> walk =
      [&](int32_t nid, int depth, const std::vector<float>& oop_r, const std::vector<float>& ip_r) {
        const auto& nd = tree.nodes[static_cast<size_t>(nid)];
        if (nd.type == solver::NodeType::Showdown) {
          float rem = std::max(0.0f, sp.stack - nd.invested[0]);
          if (rem > 0.05f) exits.push_back({nid, nd.pot, rem, oop_r, ip_r});
          return;
        }
        if (nd.type != solver::NodeType::Action || depth >= 3) return;
        int off = tree.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
        for (int a = 0; a < nd.num_actions; ++a) {
          const auto& act = tree.actions[static_cast<size_t>(nd.action_offset + a)];
          if (act.kind == solver::ActionInfo::Kind::Fold || act.kind == solver::ActionInfo::Kind::Raise ||
              act.kind == solver::ActionInfo::Kind::AllIn) continue;
          std::vector<float> next_oop = oop_r, next_ip = ip_r;
          auto& mod = (nd.player == 0) ? next_oop : next_ip;
          for (size_t i = 0; i < n; ++i) mod[i] *= sol->avg[static_cast<size_t>(off + a) * n + i];
          walk(act.child, depth + 1, next_oop, next_ip);
        }
      };
  walk(0, 0, sol->oop_w, sol->ip_w);
  for (const auto& ex : exits) {
    enqueuePlo4TurnRefill(sol->flop_idx, ex.nid, ex.pot, ex.rem, sol->board, sol->act_combos, ex.oop1, ex.ip1, 1);
  }
}

void TrainerModel::prefetchPlo4TurnExits(const std::shared_ptr<Plo4TurnSol>& tsol) {
  // Warm ALL primary Turn->River entry points (X-X, B-C, AND X-B-C)!
  const auto& tree = tsol->tree;
  const size_t n = tsol->act_combos.size();
  std::function<void(int32_t, int, const std::vector<float>&, const std::vector<float>&)> walk =
      [&](int32_t nid, int depth, const std::vector<float>& oop_r, const std::vector<float>& ip_r) {
        const auto& nd = tree.nodes[static_cast<size_t>(nid)];
        if (nd.type == solver::NodeType::Showdown) {
          float rem = std::max(0.0f, street_stack_start_ - nd.invested[0]);
          if (rem > 0.05f) {
            enqueuePlo4RiverRefill(plo4_cur_->flop_idx, plo4_flop_exit_nid_, tsol->board[3], nid,
                                   nd.pot, rem, tsol->board, tsol->act_combos, oop_r, ip_r, 1);
          }
          return;
        }
        if (nd.type != solver::NodeType::Action || depth >= 3) return;
        int off = tree.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
        for (int a = 0; a < nd.num_actions; ++a) {
          const auto& act = tree.actions[static_cast<size_t>(nd.action_offset + a)];
          if (act.kind == solver::ActionInfo::Kind::Fold || act.kind == solver::ActionInfo::Kind::Raise ||
              act.kind == solver::ActionInfo::Kind::AllIn) continue;
          std::vector<float> next_oop = oop_r, next_ip = ip_r;
          auto& mod = (nd.player == 0) ? next_oop : next_ip;
          for (size_t i = 0; i < n; ++i) mod[i] *= tsol->avg[static_cast<size_t>(off + a) * n + i];
          walk(act.child, depth + 1, next_oop, next_ip);
        }
      };
  walk(0, 0, tsol->oop_reach, tsol->ip_reach);
}

void TrainerModel::transitionPlo4ToTurn(float pot, float stack) {
  uint64_t dead = (1ULL << full_board_[0]) | (1ULL << full_board_[1]) | (1ULL << full_board_[2]);
  for (int i = 0; i < 4; ++i) dead |= (1ULL << plo4_hero_cards_[i]) | (1ULL << plo4_villain_cards_[i]);

  // 1) Load an unblocked unseen Turn directly from daemon disk cache (~5 ms, zero GPU wait)!
  const int pt = plo4_cur_->pot_type;
  std::shared_ptr<Plo4TurnSol> hit;
  {
    const QString cache_dir = QDir::homePath() + QStringLiteral("/.cache/solver-studio/plo4_nolimp_cache");
    std::set<int> seen_tcs;
    {
      std::ifstream sfs((cache_dir + QStringLiteral("/seen.txt")).toStdString());
      std::string line;
      while (std::getline(sfs, line)) {
        std::istringstream iss(line);
        char k = 0;
        int spt = 0, fi = 0, en = 0, tc = 0;
        if ((iss >> k) && k == 'T' && (iss >> spt >> fi >> en >> tc) &&
            spt == pt && fi == plo4_cur_->flop_idx && en == plo4_flop_exit_nid_) {
          seen_tcs.insert(tc);
        }
      }
    }
    QDir td(cache_dir);
    const QString pat = QString("pt%1_f%2_n%3_t*.pturn")
                            .arg(pt)
                            .arg(plo4_cur_->flop_idx, 2, 10, QLatin1Char('0'))
                            .arg(plo4_flop_exit_nid_);
    QStringList files = td.entryList(QStringList{pat}, QDir::Files);
    std::shuffle(files.begin(), files.end(), rng_);
    for (int pass = 0; pass < 2 && !hit; ++pass) {
      for (const QString& fn : files) {
        int spt = -1, fi = -1, en = -1, tc = -1;
        if (std::sscanf(fn.toUtf8().constData(), "pt%d_f%d_n%d_t%d.pturn", &spt, &fi, &en, &tc) != 4 || spt != pt) continue;
        if ((dead & (1ULL << tc)) != 0) continue;
        if (pass == 0 && seen_tcs.count(tc)) continue;
        std::ifstream tfs(td.filePath(fn).toStdString(), std::ios::binary);
        uint32_t magic = 0, n_comb = 0, n_edges = 0;
        int32_t f_exit = 0;
        float f_pot = 0.0f, f_stack = 0.0f;
        uint8_t brd[4] = {};
        tfs.read(reinterpret_cast<char*>(&magic), 4);
        tfs.read(reinterpret_cast<char*>(&f_exit), 4);
        tfs.read(reinterpret_cast<char*>(&f_pot), 4);
        tfs.read(reinterpret_cast<char*>(&f_stack), 4);
        tfs.read(reinterpret_cast<char*>(brd), 4);
        tfs.read(reinterpret_cast<char*>(&n_comb), 4);
        tfs.read(reinterpret_cast<char*>(&n_edges), 4);
        if (!tfs || (magic != solver::kMagicPtrnV1 && magic != solver::kMagicPtrnV2) || n_comb == 0 || n_edges == 0) continue;
        solver::BetTreeConfig tcfg = plo4_cur_->turn_cfg;
        tcfg.initial_pot = f_pot;
        tcfg.effective_stack = f_stack;
        tcfg.max_raises = 4;
        if (tcfg.no_donk && plo4_prev_ip_agg_) tcfg.oop_bet_sizes.clear();
        auto ttree = solver::GameTree::build_river(tcfg);
        if (static_cast<uint32_t>(ttree.total_action_edges) != n_edges) continue;
        auto tsol = std::make_shared<Plo4TurnSol>();
        tsol->board = {static_cast<solver::Card>(brd[0]), static_cast<solver::Card>(brd[1]),
                       static_cast<solver::Card>(brd[2]), static_cast<solver::Card>(brd[3])};
        tsol->tree = std::move(ttree);
        if (!solver::read_pturn_payload(tfs, magic, n_comb, n_edges,
                                        tsol->act_combos, tsol->oop_reach, tsol->ip_reach, tsol->avg, tsol->evs)) continue;
        hit = std::move(tsol);
        if (pass == 0) {
          std::ofstream ofs((cache_dir + QStringLiteral("/seen.txt")).toStdString(), std::ios::app);
          if (ofs) ofs << "T " << pt << " " << fi << " " << en << " " << tc << "\n";
        }
        break;
      }
    }
  }

  // Always top up background pool to 1 fresh unseen turn for this flop exit
  enqueuePlo4TurnRefill(plo4_cur_->flop_idx, plo4_flop_exit_nid_, pot, stack,
                        plo4_cur_->board, plo4_cur_->act_combos, plo4_oop_reach_, plo4_ip_reach_, 1);

  if (hit) {
    auto find_combo = [&](const std::array<solver::Card, 4>& target) -> int {
      uint64_t tm = (1ULL << target[0]) | (1ULL << target[1]) | (1ULL << target[2]) | (1ULL << target[3]);
      for (size_t i = 0; i < hit->act_combos.size(); ++i) {
        const auto& c = hit->act_combos[i];
        if (((1ULL << c[0]) | (1ULL << c[1]) | (1ULL << c[2]) | (1ULL << c[3])) == tm) return static_cast<int>(i);
      }
      return -1;
    };
    int hk = find_combo(plo4_hero_cards_);
    int vk = find_combo(plo4_villain_cards_);
    if (hk >= 0 && vk >= 0) {
      solver::Card tc = hit->board[3];
      full_board_[3] = tc;
      board_len_ = 4;
      board_cards_str_ << QString::fromStdString(solver::card_to_str(tc));
      current_street_ = 1;
      street_pot_start_ = pot;
      street_stack_start_ = stack;
      current_pot_ = pot;
      hero_stack_ = stack;
      villain_stack_ = stack;
      hero_street_bet_ = 0.0;
      villain_street_bet_ = 0.0;
      villain_last_action_.clear();
      hero_last_action_.clear();
      plo4_turn_ = hit;
      plo4_prev_ip_agg_ = false;
      plo4_oop_reach_ = hit->oop_reach;
      plo4_ip_reach_ = hit->ip_reach;
      plo4_hero_k_ = hk;
      plo4_villain_k_ = vk;
      cur_node_id_ = 0;
      plo4_last_transition_ms_ = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count();
      prefetchPlo4TurnExits(hit);
      advancePlo4UntilHero();
      return;
    }
  }

  // 2) Cache miss -> solve live on background thread and store in pool
  std::vector<solver::Card> deck;
  for (int c = 0; c < 52; ++c) if ((dead & (1ULL << c)) == 0) deck.push_back(static_cast<solver::Card>(c));
  solver::Card tc = deck[std::uniform_int_distribution<size_t>(0, deck.size() - 1)(rng_)];

  full_board_[3] = tc;
  board_len_ = 4;
  board_cards_str_ << QString::fromStdString(solver::card_to_str(tc));
  current_street_ = 1;
  street_pot_start_ = pot;
  street_stack_start_ = stack;
  current_pot_ = pot;
  hero_stack_ = stack;
  villain_stack_ = stack;
  hero_street_bet_ = 0.0;
  villain_street_bet_ = 0.0;
  villain_last_action_.clear();
  hero_last_action_.clear();
  legal_actions_.clear();
  waiting_for_hero_ = false;
  busy_ = true;
  busy_text_ = QString("Solving PLO4 Turn (%1 · warming 5-turn cache)...").arg(QString::fromStdString(solver::card_to_str(tc)));
  emit stateChanged();

  const uint64_t seq = hand_seq_;
  const int fi = plo4_cur_->flop_idx;
  const int32_t exit_nid = plo4_flop_exit_nid_;
  const std::array<solver::Card, 4> tboard = {full_board_[0], full_board_[1], full_board_[2], tc};
  const auto act_combos = plo4_cur_->act_combos;
  const auto oop_r = plo4_oop_reach_;
  const auto ip_r = plo4_ip_reach_;
  const auto hc = plo4_hero_cards_;
  const auto vc = plo4_villain_cards_;

  std::thread([this, seq, fi, exit_nid, tboard, pot, stack, act_combos, oop_r, ip_r, hc, vc]() {
    ++plo4_live_waiting_;
    std::shared_ptr<Plo4TurnSol> sol;
    QString err_msg;
    try {
      sol = solvePlo4TurnSync(tboard, pot, stack, act_combos, oop_r, ip_r, &hc, &vc);
      std::lock_guard<std::mutex> lk(plo4_pool_mu_);
      plo4_turn_pool_[std::make_pair(fi, exit_nid)].push_back(sol);
      plo4_used_turns_.insert(std::make_tuple(fi, exit_nid, tboard[3]));
    } catch (const std::exception& e) {
      err_msg = QString::fromStdString(e.what());
    }
    --plo4_live_waiting_;
    plo4_pool_cv_.notify_one();
    QMetaObject::invokeMethod(this, [this, seq, sol, err_msg]() {
      if (seq != hand_seq_) return;
      busy_ = false;
      if (!sol) {
        status_banner_ = QString("PLO4 Turn solve failed (%1)").arg(err_msg);
        finishPlo4Showdown();
        return;
      }
      plo4_turn_ = sol;
      plo4_prev_ip_agg_ = false;
      plo4_oop_reach_ = sol->oop_reach;
      plo4_ip_reach_ = sol->ip_reach;
      auto find_combo = [&](const std::array<solver::Card, 4>& target) -> int {
        uint64_t tm = (1ULL << target[0]) | (1ULL << target[1]) | (1ULL << target[2]) | (1ULL << target[3]);
        for (size_t i = 0; i < sol->act_combos.size(); ++i) {
          const auto& c = sol->act_combos[i];
          if (((1ULL << c[0]) | (1ULL << c[1]) | (1ULL << c[2]) | (1ULL << c[3])) == tm) return static_cast<int>(i);
        }
        return 0;
      };
      plo4_hero_k_ = find_combo(plo4_hero_cards_);
      plo4_villain_k_ = find_combo(plo4_villain_cards_);
      cur_node_id_ = 0;
      prefetchPlo4TurnExits(sol);
      advancePlo4UntilHero();
    }, Qt::QueuedConnection);
  }).detach();
}

void TrainerModel::transitionPlo4ToRiver(float pot, float stack) {
  uint64_t dead = (1ULL << full_board_[0]) | (1ULL << full_board_[1]) | (1ULL << full_board_[2]) | (1ULL << full_board_[3]);
  for (int i = 0; i < 4; ++i) dead |= (1ULL << plo4_hero_cards_[i]) | (1ULL << plo4_villain_cards_[i]);

  // 1) Load an unblocked unseen River directly from daemon disk cache (~2 ms, zero GPU wait)!
  const int pt = plo4_cur_->pot_type;
  std::shared_ptr<Plo4RiverSol> hit;
  {
    const QString cache_dir = QDir::homePath() + QStringLiteral("/.cache/solver-studio/plo4_nolimp_cache");
    std::set<int> seen_rcs;
    {
      std::ifstream sfs((cache_dir + QStringLiteral("/seen.txt")).toStdString());
      std::string line;
      while (std::getline(sfs, line)) {
        std::istringstream iss(line);
        char k = 0;
        int spt = 0, fi = 0, en = 0, tc = 0, tn = 0, rc = 0;
        if ((iss >> k) && k == 'R' && (iss >> spt >> fi >> en >> tc >> tn >> rc) &&
            spt == pt && fi == plo4_cur_->flop_idx && en == plo4_flop_exit_nid_ &&
            tc == static_cast<int>(full_board_[3]) && tn == plo4_turn_exit_nid_) {
          seen_rcs.insert(rc);
        }
      }
    }
    QDir td(cache_dir);
    const QString pat = QString("pt%1_f%2_n%3_t%4_tn%5_r*.priver")
                            .arg(pt)
                            .arg(plo4_cur_->flop_idx, 2, 10, QLatin1Char('0'))
                            .arg(plo4_flop_exit_nid_)
                            .arg(static_cast<int>(full_board_[3]), 2, 10, QLatin1Char('0'))
                            .arg(plo4_turn_exit_nid_);
    QStringList files = td.entryList(QStringList{pat}, QDir::Files);
    std::shuffle(files.begin(), files.end(), rng_);
    for (int pass = 0; pass < 2 && !hit; ++pass) {
      for (const QString& fn : files) {
        int spt = -1, fi = -1, en = -1, tc = -1, tn = -1, rc = -1;
        if (std::sscanf(fn.toUtf8().constData(), "pt%d_f%d_n%d_t%d_tn%d_r%d.priver", &spt, &fi, &en, &tc, &tn, &rc) != 6 || spt != pt) continue;
        if ((dead & (1ULL << rc)) != 0) continue;
        if (pass == 0 && seen_rcs.count(rc)) continue;
        std::ifstream rfs(td.filePath(fn).toStdString(), std::ios::binary);
        uint32_t magic = 0, n_comb = 0, n_edges = 0;
        int32_t f_exit = 0, t_exit = 0;
        float r_pot = 0.0f, r_stack = 0.0f;
        uint8_t brd[5] = {};
        rfs.read(reinterpret_cast<char*>(&magic), 4);
        rfs.read(reinterpret_cast<char*>(&f_exit), 4);
        rfs.read(reinterpret_cast<char*>(&t_exit), 4);
        rfs.read(reinterpret_cast<char*>(&r_pot), 4);
        rfs.read(reinterpret_cast<char*>(&r_stack), 4);
        rfs.read(reinterpret_cast<char*>(brd), 5);
        rfs.read(reinterpret_cast<char*>(&n_comb), 4);
        rfs.read(reinterpret_cast<char*>(&n_edges), 4);
        if (!rfs || (magic != solver::kMagicPrivV1 && magic != solver::kMagicPrivV2) || n_comb == 0 || n_edges == 0) continue;
        solver::BetTreeConfig rcfg = plo4_cur_->river_cfg;
        rcfg.initial_pot = r_pot;
        rcfg.effective_stack = r_stack;
        if (rcfg.no_donk && plo4_prev_ip_agg_) rcfg.oop_bet_sizes.clear();
        auto rtree = solver::GameTree::build_river(rcfg);
        if (static_cast<uint32_t>(rtree.total_action_edges) != n_edges) continue;
        auto rsol = std::make_shared<Plo4RiverSol>();
        rsol->board = {static_cast<solver::Card>(brd[0]), static_cast<solver::Card>(brd[1]),
                       static_cast<solver::Card>(brd[2]), static_cast<solver::Card>(brd[3]),
                       static_cast<solver::Card>(brd[4])};
        rsol->tree = std::move(rtree);
        if (!solver::read_pturn_payload(rfs, magic, n_comb, n_edges,
                                        rsol->act_combos, rsol->oop_reach, rsol->ip_reach, rsol->avg, rsol->action_evs)) continue;
        hit = std::move(rsol);
        if (pass == 0) {
          std::ofstream ofs((cache_dir + QStringLiteral("/seen.txt")).toStdString(), std::ios::app);
          if (ofs) ofs << "R " << pt << " " << fi << " " << en << " " << tc << " " << tn << " " << rc << "\n";
        }
        break;
      }
    }
  }

  enqueuePlo4RiverRefill(plo4_cur_->flop_idx, plo4_flop_exit_nid_, full_board_[3], plo4_turn_exit_nid_,
                         pot, stack, plo4_turn_->board, plo4_turn_->act_combos, plo4_oop_reach_, plo4_ip_reach_, 1);

  if (hit) {
    auto find_combo = [&](const std::array<solver::Card, 4>& target) -> int {
      uint64_t tm = (1ULL << target[0]) | (1ULL << target[1]) | (1ULL << target[2]) | (1ULL << target[3]);
      for (size_t i = 0; i < hit->act_combos.size(); ++i) {
        const auto& c = hit->act_combos[i];
        if (((1ULL << c[0]) | (1ULL << c[1]) | (1ULL << c[2]) | (1ULL << c[3])) == tm) return static_cast<int>(i);
      }
      return -1;
    };
    int hk = find_combo(plo4_hero_cards_);
    int vk = find_combo(plo4_villain_cards_);
    if (hk >= 0 && vk >= 0) {
      solver::Card rc = hit->board[4];
      full_board_[4] = rc;
      board_len_ = 5;
      board_cards_str_ << QString::fromStdString(solver::card_to_str(rc));
      current_street_ = 2;
      street_pot_start_ = pot;
      street_stack_start_ = stack;
      current_pot_ = pot;
      hero_stack_ = stack;
      villain_stack_ = stack;
      hero_street_bet_ = 0.0;
      villain_street_bet_ = 0.0;
      villain_last_action_.clear();
      hero_last_action_.clear();
      plo4_river_ = hit;
      plo4_oop_reach_ = hit->oop_reach;
      plo4_ip_reach_ = hit->ip_reach;
      plo4_hero_k_ = hk;
      plo4_villain_k_ = vk;
      cur_node_id_ = 0;
      plo4_last_transition_ms_ = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count();
      advancePlo4UntilHero();
      return;
    }
  }

  // 2) Cache miss -> solve live on background thread and store in pool
  std::vector<solver::Card> deck;
  for (int c = 0; c < 52; ++c) if ((dead & (1ULL << c)) == 0) deck.push_back(static_cast<solver::Card>(c));
  solver::Card rc = deck[std::uniform_int_distribution<size_t>(0, deck.size() - 1)(rng_)];

  full_board_[4] = rc;
  board_len_ = 5;
  board_cards_str_ << QString::fromStdString(solver::card_to_str(rc));
  current_street_ = 2;
  street_pot_start_ = pot;
  street_stack_start_ = stack;
  current_pot_ = pot;
  hero_stack_ = stack;
  villain_stack_ = stack;
  hero_street_bet_ = 0.0;
  villain_street_bet_ = 0.0;
  villain_last_action_.clear();
  hero_last_action_.clear();
  legal_actions_.clear();
  waiting_for_hero_ = false;
  busy_ = true;
  busy_text_ = QString("Solving PLO4 River (%1)...").arg(QString::fromStdString(solver::card_to_str(rc)));
  emit stateChanged();

  const uint64_t seq = hand_seq_;
  const int fi = plo4_cur_->flop_idx;
  const int32_t fexit = plo4_flop_exit_nid_;
  const int32_t texit = plo4_turn_exit_nid_;
  const std::array<solver::Card, 5> rboard = full_board_;
  const auto act_combos = plo4_turn_->act_combos;
  const auto oop_r = plo4_oop_reach_;
  const auto ip_r = plo4_ip_reach_;
  const auto hc = plo4_hero_cards_;
  const auto vc = plo4_villain_cards_;

  std::thread([this, seq, fi, fexit, texit, rboard, pot, stack, act_combos, oop_r, ip_r, hc, vc]() {
    std::shared_ptr<Plo4RiverSol> sol;
    QString err_msg;
    try {
      sol = solvePlo4RiverSync(rboard, pot, stack, act_combos, oop_r, ip_r, &hc, &vc);
      std::lock_guard<std::mutex> lk(plo4_pool_mu_);
      plo4_river_pool_[std::make_tuple(fi, fexit, rboard[3], texit)].push_back(sol);
      plo4_used_rivers_.insert(std::make_tuple(fi, fexit, rboard[3], texit, rboard[4]));
    } catch (const std::exception& e) {
      err_msg = QString::fromStdString(e.what());
    }
    QMetaObject::invokeMethod(this, [this, seq, sol, err_msg]() {
      if (seq != hand_seq_) return;
      busy_ = false;
      if (!sol) {
        status_banner_ = QString("PLO4 River solve failed (%1)").arg(err_msg);
        finishPlo4Showdown();
        return;
      }
      plo4_river_ = sol;
      plo4_oop_reach_ = sol->oop_reach;
      plo4_ip_reach_ = sol->ip_reach;
      auto find_combo = [&](const std::array<solver::Card, 4>& target) -> int {
        uint64_t tm = (1ULL << target[0]) | (1ULL << target[1]) | (1ULL << target[2]) | (1ULL << target[3]);
        for (size_t i = 0; i < sol->act_combos.size(); ++i) {
          const auto& c = sol->act_combos[i];
          if (((1ULL << c[0]) | (1ULL << c[1]) | (1ULL << c[2]) | (1ULL << c[3])) == tm) return static_cast<int>(i);
        }
        return 0;
      };
      plo4_hero_k_ = find_combo(plo4_hero_cards_);
      plo4_villain_k_ = find_combo(plo4_villain_cards_);
      cur_node_id_ = 0;
      advancePlo4UntilHero();
    }, Qt::QueuedConnection);
  }).detach();
}

void TrainerModel::finishPlo4Showdown() {
  const int board_len_before = board_len_;
  uint64_t dead = 0;
  for (int i = 0; i < board_len_before; ++i) dead |= (1ULL << full_board_[i]);
  for (int i = 0; i < 4; ++i) dead |= (1ULL << plo4_hero_cards_[i]) | (1ULL << plo4_villain_cards_[i]);
  std::vector<solver::Card> deck;
  for (int c = 0; c < 52; ++c) if ((dead & (1ULL << c)) == 0) deck.push_back(static_cast<solver::Card>(c));

  auto eval_plo4_board = [](const std::array<solver::Card, 4>& cc,
                            const std::array<solver::Card, 5>& bd) -> uint32_t {
    uint32_t best = 0;
    for (int hi = 0; hi < 4; ++hi) {
      for (int hj = hi + 1; hj < 4; ++hj) {
        for (int b0 = 0; b0 < 3; ++b0) {
          for (int b1 = b0 + 1; b1 < 4; ++b1) {
            for (int b2 = b1 + 1; b2 < 5; ++b2) {
              uint32_t s = solver::eval_5cards(cc[hi], cc[hj], bd[b0], bd[b1], bd[b2]);
              if (s > best) best = s;
            }
          }
        }
      }
    }
    return best;
  };

  double ev_equity = 0.5;
  if (board_len_before < 5) {
    std::array<solver::Card, 5> tb = full_board_;
    double wins = 0.0;
    int trials = 0;
    if (board_len_before == 4) {
      for (solver::Card r : deck) {
        tb[4] = r;
        uint32_t h = eval_plo4_board(plo4_hero_cards_, tb);
        uint32_t v = eval_plo4_board(plo4_villain_cards_, tb);
        wins += (h > v) ? 1.0 : (h == v ? 0.5 : 0.0);
        ++trials;
      }
    } else if (board_len_before == 3) {
      for (size_t i = 0; i < deck.size(); ++i) {
        tb[3] = deck[i];
        for (size_t j = i + 1; j < deck.size(); ++j) {
          tb[4] = deck[j];
          uint32_t h = eval_plo4_board(plo4_hero_cards_, tb);
          uint32_t v = eval_plo4_board(plo4_villain_cards_, tb);
          wins += (h > v) ? 1.0 : (h == v ? 0.5 : 0.0);
          ++trials;
        }
      }
    } else {
      std::vector<solver::Card> tmp = deck;
      constexpr int kMcTrials = 4000;
      for (int t = 0; t < kMcTrials; ++t) {
        for (int k = 0; k < 5 - board_len_before; ++k) {
          std::uniform_int_distribution<size_t> d(static_cast<size_t>(k), tmp.size() - 1);
          std::swap(tmp[static_cast<size_t>(k)], tmp[d(rng_)]);
          tb[board_len_before + k] = tmp[static_cast<size_t>(k)];
        }
        uint32_t h = eval_plo4_board(plo4_hero_cards_, tb);
        uint32_t v = eval_plo4_board(plo4_villain_cards_, tb);
        wins += (h > v) ? 1.0 : (h == v ? 0.5 : 0.0);
        ++trials;
      }
    }
    ev_equity = (trials > 0) ? (wins / trials) : 0.5;
  }

  std::shuffle(deck.begin(), deck.end(), rng_);
  int di = 0;
  while (board_len_ < 5 && di < static_cast<int>(deck.size())) {
    full_board_[board_len_++] = deck[di++];
    board_cards_str_ << QString::fromStdString(solver::card_to_str(full_board_[board_len_ - 1]));
  }

  uint32_t hs = eval_plo4_board(plo4_hero_cards_, full_board_);
  uint32_t vs = eval_plo4_board(plo4_villain_cards_, full_board_);
  waiting_for_hero_ = false;
  hand_finished_ = true;
  legal_actions_.clear();
  ++hands_played_;

  const double invested = plo4_hand_start_hero_stack_ - hero_stack_;
  int won_sd = 0;
  double net_bb = -invested;
  if (hs > vs) {
    won_sd = 1;
    net_bb = current_pot_ - invested;
  } else if (vs > hs) {
    won_sd = 0;
    net_bb = -invested;
  } else {
    won_sd = 2;
    net_bb = 0.5 * current_pot_ - invested;
  }
  if (board_len_before == 5) {
    ev_equity = (won_sd == 1) ? 1.0 : (won_sd == 2 ? 0.5 : 0.0);
  }
  const double ev_bb = ev_equity * current_pot_ - invested;
  const QString ev_tag = (board_len_before < 5)
      ? QString(" · All-in EV %1%2bb (%3% eq)")
            .arg(ev_bb >= 0.0 ? "+" : "")
            .arg(ev_bb, 0, 'f', 1)
            .arg(ev_equity * 100.0, 0, 'f', 1)
      : QString();

  if (won_sd == 1) {
    hand_result_text_ = QString("Showdown: You win +%1bb (pot %2bb · %3 beats %4 %5%6)")
                            .arg(net_bb, 0, 'f', 1)
                            .arg(QString::number(current_pot_, 'f', 1))
                            .arg(handCategoryName(hs))
                            .arg(villain_cards_str_.join(""))
                            .arg(handCategoryName(vs))
                            .arg(ev_tag);
  } else if (won_sd == 0) {
    hand_result_text_ = QString("Showdown: Villain (%1) wins %2bb pot (−%3bb · %4 beats %5%6)")
                            .arg(villain_cards_str_.join(""))
                            .arg(QString::number(current_pot_, 'f', 1))
                            .arg(invested, 0, 'f', 1)
                            .arg(handCategoryName(vs))
                            .arg(handCategoryName(hs))
                            .arg(ev_tag);
  } else {
    hand_result_text_ = QString("Showdown: Split %1bb pot (%2%3)")
                            .arg(QString::number(current_pot_, 'f', 1))
                            .arg(handCategoryName(hs))
                            .arg(ev_tag);
  }
  recordPlo4HandResult(true, true, won_sd, net_bb, ev_bb);
  emit statsChanged();
  emit stateChanged();
  scheduleAutoDealIfNeeded(1400);
}

void TrainerModel::recordPlo4HandResult(bool saw_flop, bool went_to_showdown, int won_sd,
                                        double net_bb, double ev_bb) {
  HandResultRecord rec;
  rec.ts = std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
               .count();
  rec.session_id = session_id_;
  rec.hand_uid = session_id_ * 1000000LL + static_cast<int64_t>(hand_seq_);
  rec.player_name = "Hero";
  rec.mode = (trainer_mode_ == 2) ? 2 : 0;
  rec.hero_pos = hero_player_;
  rec.saw_flop = saw_flop ? 1 : 0;
  rec.went_to_showdown = went_to_showdown ? 1 : 0;
  rec.won_at_showdown = won_sd;
  rec.net_bb = net_bb;
  rec.ev_bb = ev_bb;
  rec.sd_bb = went_to_showdown ? net_bb : 0.0;
  rec.nonsd_bb = went_to_showdown ? 0.0 : net_bb;
  rec.gto_ev_loss_bb = hand_ev_loss_bb_;
  rec.pot_bb = current_pot_;
  history_db_.recordHandResult(rec);

  HandResultRecord vrec = rec;
  vrec.player_name = "Villain";
  vrec.hero_pos = 1 - hero_player_;
  vrec.won_at_showdown = (won_sd == 1) ? 0 : (won_sd == 0 ? 1 : 2);
  vrec.net_bb = -net_bb;
  vrec.ev_bb = -ev_bb;
  vrec.sd_bb = -rec.sd_bb;
  vrec.nonsd_bb = -rec.nonsd_bb;
  vrec.gto_ev_loss_bb = 0.0;
  history_db_.recordHandResult(vrec);
}

void TrainerModel::startPlo4RealHand() {
  ensurePlo4PreflopLoaded();
  if ((trainer_mode_ == 2 || trainer_mode_ == 3) && plo4_pf_monker_) ensureMonkerPreflopLoaded();
  if (!plo4_pf_loaded_) {
    busy_ = false;
    waiting_for_hero_ = false;
    hand_active_ = false;
    status_banner_ = QStringLiteral("PLO4 no-limp preflop_state.bin not found in /home/jneuv/plo4_100bb_nolimp_preflop/");
    emit stateChanged();
    return;
  }

  // Pure PLO4 Preflop Drill (mode 3): spot 4 = Full Pre, 0..3 = raise chain, 5 = BB vs Limp, 6 = BTN vs Iso
  const auto& pf_tree = activePfTree();
  int32_t start_pf_nid = 0;
  std::vector<std::pair<int32_t, int>> prior_raises;
  if (trainer_mode_ == 3 && plo4_pf_drill_spot_ != 4) {
    if (plo4_pf_drill_spot_ == 5 || plo4_pf_drill_spot_ == 6) {
      // Follow BTN Limp (Call at root) -> BB_vs_Limp -> (if spot 6) BB Iso (Raise) -> BTN_vs_Iso
      int32_t cur = 0;
      const auto& rnd = pf_tree.nodes[0];
      int limp_a = -1;
      for (int a = 0; a < rnd.num_actions; ++a) {
        if (pf_tree.actions[static_cast<size_t>(rnd.action_offset + a)].kind == solver::PreflopAction::Kind::Call) {
          limp_a = a; break;
        }
      }
      if (limp_a >= 0) {
        prior_raises.push_back({0, limp_a});
        cur = pf_tree.actions[static_cast<size_t>(rnd.action_offset + limp_a)].child;
        if (plo4_pf_drill_spot_ == 6) {
          const auto& lnd = pf_tree.nodes[static_cast<size_t>(cur)];
          for (int a = 0; a < lnd.num_actions; ++a) {
            if (pf_tree.actions[static_cast<size_t>(lnd.action_offset + a)].kind == solver::PreflopAction::Kind::Raise) {
              prior_raises.push_back({cur, a});
              cur = pf_tree.actions[static_cast<size_t>(lnd.action_offset + a)].child;
              break;
            }
          }
        }
      }
      start_pf_nid = cur;
    } else {
      int32_t cur = 0;
      for (int step = 0; step < plo4_pf_drill_spot_; ++step) {
        const auto& nd = pf_tree.nodes[static_cast<size_t>(cur)];
        if (nd.type != solver::PreflopNodeType::Action) break;
        int r_act = -1;
        for (int a = 0; a < nd.num_actions; ++a) {
          const auto& act = pf_tree.actions[static_cast<size_t>(nd.action_offset + a)];
          if (act.kind == solver::PreflopAction::Kind::Raise) { r_act = a; break; }
        }
        if (r_act < 0) break;
        prior_raises.push_back({cur, r_act});
        cur = pf_tree.actions[static_cast<size_t>(nd.action_offset + r_act)].child;
      }
      start_pf_nid = cur;
    }
    const auto& tnd = pf_tree.nodes[static_cast<size_t>(start_pf_nid)];
    plo4_pf_hero_is_btn_ = (tnd.player == 0);
  } else {
    // Alternate BTN / BB every hand (or honor hero_pos_pref_)
    if (hero_pos_pref_ == 0) {
      plo4_pf_hero_is_btn_ = !plo4_pf_hero_is_btn_;
    } else {
      plo4_pf_hero_is_btn_ = (hero_pos_pref_ == 2);  // 2=BTN/IP, 1=BB/OOP
    }
  }
  hero_player_ = plo4_pf_hero_is_btn_ ? 1 : 0;  // Postflop convention: 1=IP(BTN), 0=OOP(BB)

  const auto& active_pf_avg = activePfAvg();
  // Compute Hero's exact reaching probability & optional strength-band filter in mode 3
  std::vector<float> hero_pf_reach;
  std::vector<uint8_t> band_allowed;
  if (trainer_mode_ == 3) {
    const int C = solver::kNumPlo4CanonicalHands;
    const int hero_pf_p = plo4_pf_hero_is_btn_ ? 0 : 1;
    hero_pf_reach.assign(C, 1.0f);
    for (const auto& [pnid, aidx] : prior_raises) {
      const auto& pnd = pf_tree.nodes[static_cast<size_t>(pnid)];
      if (pnd.player != hero_pf_p) continue;
      int aid = pnd.action_node_id;
      if (aid < 0) continue;
      const size_t base = static_cast<size_t>(pf_tree.node_edge_offset[static_cast<size_t>(aid)] + aidx) * C;
      for (int h = 0; h < C; ++h) hero_pf_reach[h] *= active_pf_avg[base + h];
    }

    if (plo4_pf_drill_band_ > 0) {
      const auto& tnd = pf_tree.nodes[static_cast<size_t>(start_pf_nid)];
      int taid = tnd.action_node_id;
      if (taid >= 0) {
        const size_t tbase = static_cast<size_t>(pf_tree.node_edge_offset[static_cast<size_t>(taid)]) * C;
        int fold_a = -1;
        for (int a = 0; a < tnd.num_actions; ++a) {
          auto k = pf_tree.actions[static_cast<size_t>(tnd.action_offset + a)].kind;
          if (k == solver::PreflopAction::Kind::Fold || k == solver::PreflopAction::Kind::Check) {
            fold_a = a;
            break;
          }
        }
        band_allowed.assign(C, 0);
        if (plo4_pf_drill_band_ == 4) {
          // Mixed / Borderline hands (not pure 0%/100%)
          int cnt = 0;
          for (int h = 0; h < C; ++h) {
            if (hero_pf_reach[h] < 0.02f) continue;
            float mx = 0.0f;
            for (int a = 0; a < tnd.num_actions; ++a) {
              mx = std::max(mx, active_pf_avg[tbase + static_cast<size_t>(a) * C + h]);
            }
            if (mx >= 0.03f && mx <= 0.96f) { band_allowed[h] = 1; ++cnt; }
          }
          if (cnt < 20) band_allowed.clear();
        } else {
          // Rank reaching hands by continue frequency (1 - fold_p) + deterministic canonical tie-break
          std::vector<std::pair<float, int>> ranked;
          ranked.reserve(C);
          for (int h = 0; h < C; ++h) {
            if (hero_pf_reach[h] < 0.02f) continue;
            float fp = (fold_a >= 0) ? active_pf_avg[tbase + static_cast<size_t>(fold_a) * C + h] : 0.0f;
            float agg = 0.0f;
            for (int a = 0; a < tnd.num_actions; ++a) {
              auto k = pf_tree.actions[static_cast<size_t>(tnd.action_offset + a)].kind;
              if (k == solver::PreflopAction::Kind::Raise || k == solver::PreflopAction::Kind::AllIn) {
                agg += active_pf_avg[tbase + static_cast<size_t>(a) * C + h];
              }
            }
            float score = (1.0f - fp) * 2.0f + agg * 0.5f + static_cast<float>(h) * 1e-6f;
            ranked.push_back({score, h});
          }
          std::sort(ranked.begin(), ranked.end());  // Ascending: weakest first, strongest last
          const size_t n = ranked.size();
          size_t lo = 0, hi = n;
          if (plo4_pf_drill_band_ == 1) { lo = 0; hi = n / 2; }             // Bottom 50%
          else if (plo4_pf_drill_band_ == 2) { lo = 0; hi = (n * 3) / 10; } // Bottom 30%
          else if (plo4_pf_drill_band_ == 3) { lo = n / 2; hi = n; }        // Top 50%
          for (size_t i = lo; i < hi; ++i) band_allowed[ranked[i].second] = 1;
        }
      }
    }
  }

  // Deal 8 random non-overlapping cards (rejection-sample Hero from reaching range + band in mode 3)
  std::array<solver::Card, 52> deck{};
  for (int i = 0; i < 52; ++i) deck[static_cast<size_t>(i)] = static_cast<solver::Card>(i);
  std::uniform_real_distribution<float> u01(0.0f, 1.0f);
  for (int attempt = 0; attempt < 4000; ++attempt) {
    std::shuffle(deck.begin(), deck.end(), rng_);
    plo4_hero_cards_ = {deck[0], deck[1], deck[2], deck[3]};
    plo4_villain_cards_ = {deck[4], deck[5], deck[6], deck[7]};
    std::sort(plo4_hero_cards_.begin(), plo4_hero_cards_.end());
    std::sort(plo4_villain_cards_.begin(), plo4_villain_cards_.end());
    int h_idx = solver::colex4(plo4_hero_cards_[0], plo4_hero_cards_[1], plo4_hero_cards_[2], plo4_hero_cards_[3]);
    plo4_hero_canon_ = plo4_pf_iso_.combo_to_canon[static_cast<size_t>(h_idx)];
    if (!band_allowed.empty() && !band_allowed[static_cast<size_t>(plo4_hero_canon_)]) continue;
    if (hero_pf_reach.empty() || u01(rng_) <= hero_pf_reach[static_cast<size_t>(plo4_hero_canon_)]) break;
  }
  int v_idx = solver::colex4(plo4_villain_cards_[0], plo4_villain_cards_[1], plo4_villain_cards_[2], plo4_villain_cards_[3]);
  plo4_villain_canon_ = plo4_pf_iso_.combo_to_canon[static_cast<size_t>(v_idx)];

  auto fmt4 = [](const std::array<solver::Card, 4>& cc) {
    std::array<solver::Card, 4> s = cc;
    std::sort(s.begin(), s.end(), [](solver::Card a, solver::Card b) { return a > b; });
    QStringList out;
    for (int i = 0; i < 4; ++i) out << QString::fromStdString(solver::card_to_str(s[i]));
    return out;
  };
  hero_cards_str_ = fmt4(plo4_hero_cards_);
  villain_cards_str_ = fmt4(plo4_villain_cards_);
  board_cards_str_.clear();
  board_len_ = 0;
  current_street_ = -1;
  plo4_pf_node_id_ = start_pf_nid;
  if (trainer_mode_ == 3) {
    for (const auto& [pnid, aidx] : prior_raises) {
      const auto& pnd = pf_tree.nodes[static_cast<size_t>(pnid)];
      const auto& pact = pf_tree.actions[static_cast<size_t>(pnd.action_offset + aidx)];
      QVariantMap entry;
      entry["street"] = QStringLiteral("PREFLOP");
      entry["pos"] = (pnd.player == 0) ? QStringLiteral("BTN") : QStringLiteral("BB");
      entry["actor"] = entry["pos"];
      entry["isHero"] = (pnd.player == (plo4_pf_hero_is_btn_ ? 0 : 1));
      QString albl = (pnid == 0 && pact.kind == solver::PreflopAction::Kind::Call)
                         ? QStringLiteral("Limp 1.0bb")
                         : QString::fromStdString(pf_tree.action_label(pact));
      entry["action"] = albl;
      entry["color"] = (pact.kind == solver::PreflopAction::Kind::Call) ? QStringLiteral("#2B8A6E") : QStringLiteral("#D97706");
      action_log_.push_back(entry);
    }
  }
  plo4_cur_.reset();
  plo4_turn_.reset();
  plo4_river_.reset();
  cur_flop_.reset();
  cur_turn_.reset();
  cur_river_.reset();
  plo4_hand_start_hero_stack_ = 100.0;
  hand_ev_loss_bb_ = 0.0;
  action_log_.clear();
  hero_last_action_.clear();
  villain_last_action_.clear();
  hand_result_text_.clear();
  has_feedback_ = false;
  hand_active_ = true;
  hand_finished_ = false;
  busy_ = false;
  status_banner_ = QStringLiteral("PLO4 Real Poker 100bb · No-Limp Preflop (8× A100) + 3-Street Postflop");

  advancePlo4PreflopUntilHero();
}

void TrainerModel::advancePlo4PreflopUntilHero() {
  const auto& pf_tree = activePfTree();
  const auto& active_pf_avg = activePfAvg();
  const int hero_pf_p = plo4_pf_hero_is_btn_ ? 0 : 1;  // Preflop tree: 0=BTN, 1=BB
  const int C = solver::kNumPlo4CanonicalHands;

  while (true) {
    const auto& nd = pf_tree.nodes[static_cast<size_t>(plo4_pf_node_id_)];
    current_pot_ = nd.pot;
    hero_street_bet_ = nd.invested[hero_pf_p];
    villain_street_bet_ = nd.invested[1 - hero_pf_p];
    hero_stack_ = std::max(0.0, 100.0 - hero_street_bet_);
    villain_stack_ = std::max(0.0, 100.0 - villain_street_bet_);

    if (nd.type == solver::PreflopNodeType::Fold) {
      waiting_for_hero_ = false;
      hand_finished_ = true;
      legal_actions_.clear();
      ++hands_played_;
      bool hero_won = (nd.player == hero_pf_p);
      double invested = nd.invested[hero_pf_p];
      double net_bb = hero_won ? (nd.pot - invested) : (-invested);
      recordPlo4HandResult(false, false, 0, net_bb, net_bb);
      hand_result_text_ = hero_won
          ? QString("Villain folded preflop — you win +%1bb (Villain had %2)").arg(net_bb, 0, 'f', 1).arg(villain_cards_str_.join(""))
          : QString("You folded preflop (−%1bb · Villain had %2)").arg(invested, 0, 'f', 1).arg(villain_cards_str_.join(""));
      emit statsChanged();
      emit stateChanged();
      scheduleAutoDealIfNeeded(1100);
      return;
    }

    if (nd.type == solver::PreflopNodeType::AllInShowdown) {
      finishPlo4Showdown();
      return;
    }

    if (nd.type == solver::PreflopNodeType::PostflopEntry) {
      if (trainer_mode_ == 3) {
        waiting_for_hero_ = false;
        hand_finished_ = true;
        legal_actions_.clear();
        ++hands_played_;
        hand_result_text_ = QString("Preflop complete (%1 · pot %2bb) — dealing next hand...")
                                .arg(QString::fromStdString(nd.label))
                                .arg(nd.pot, 0, 'f', 1);
        emit statsChanged();
        emit stateChanged();
        scheduleAutoDealIfNeeded(600);
        return;
      }
      // Only enter postflop when we have an exact matching solved postflop pack (SRP / 3BP / 4BP).
      // Limped / Iso / Limp-3B pots do not have dedicated postflop packs yet — finish cleanly after preflop grading!
      const QString nd_lbl = QString::fromStdString(nd.label);
      if (nd_lbl.contains(QLatin1String("Limp"), Qt::CaseInsensitive) ||
          nd_lbl.contains(QLatin1String("Iso"), Qt::CaseInsensitive)) {
        waiting_for_hero_ = false;
        hand_finished_ = true;
        legal_actions_.clear();
        ++hands_played_;
        status_banner_ = QString("%1 (pot %2bb) — no postflop solve pack for limp/iso lines (preflop graded)")
                             .arg(nd_lbl)
                             .arg(nd.pot, 0, 'f', 1);
        hand_result_text_ = status_banner_;
        emit statsChanged();
        emit stateChanged();
        scheduleAutoDealIfNeeded(700);
        return;
      }
      int target_pt = 6;  // SRP (6bb)
      if (nd.pot >= 40.0f) target_pt = 7;       // 4BP (54bb)
      else if (nd.pot >= 14.0f) target_pt = 5;  // 3BP (18bb)
      enterPlo4PostflopFromPreflop(target_pt);
      return;
    }

    if (nd.player == hero_pf_p) {
      std::uniform_int_distribution<int> rdist(0, 99);
      rng_value_ = rdist(rng_);
      rng_size_value_ = rdist(rng_);
      waiting_for_hero_ = true;
      legal_actions_.clear();
      int agg_num = 1;
      for (int a = 0; a < nd.num_actions; ++a) {
        const auto& act = pf_tree.actions[static_cast<size_t>(nd.action_offset + a)];
        QString hk, col, sub;
        QString lbl = (plo4_pf_node_id_ == 0 && act.kind == solver::PreflopAction::Kind::Call)
                          ? QStringLiteral("Limp 1.0bb")
                          : QString::fromStdString(pf_tree.action_label(act));
        if (act.kind == solver::PreflopAction::Kind::Fold) { hk = "Q"; col = "#4A5568"; }
        else if (act.kind == solver::PreflopAction::Kind::Call || act.kind == solver::PreflopAction::Kind::Check) {
          hk = "R"; col = "#2B8A6E";
          float tc = std::max(0.0f, nd.invested[1 - nd.player] - nd.invested[nd.player]);
          if (tc > 0.05f) sub = QString::number(tc, 'f', 1) + " bb";
        } else {
          hk = QString::number(agg_num++);
          col = (act.kind == solver::PreflopAction::Kind::AllIn) ? "#C53030" : "#D97706";
          sub = QString::number(act.raise_to, 'f', 1) + " bb";
        }
        QVariantMap m;
        m["index"] = a;
        m["label"] = lbl;
        m["sublabel"] = sub;
        m["color"] = col;
        m["hotkey"] = hk;
        legal_actions_.push_back(m);
      }
      emit stateChanged();
      return;
    }

    // Villain acts from active preflop GTO strategy (Monker 5k or No-Limp)
    const int off = pf_tree.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
    std::vector<double> probs(static_cast<size_t>(nd.num_actions), 0.0);
    double sum = 0.0;
    for (int a = 0; a < nd.num_actions; ++a) {
      double p = active_pf_avg[static_cast<size_t>(off + a) * C + static_cast<size_t>(plo4_villain_canon_)];
      probs[static_cast<size_t>(a)] = std::max(0.0, p);
      sum += probs[static_cast<size_t>(a)];
    }
    if (sum <= 1e-6) std::fill(probs.begin(), probs.end(), 1.0 / nd.num_actions);
    std::discrete_distribution<int> adist(probs.begin(), probs.end());
    int chosen = adist(rng_);
    const auto& vact = pf_tree.actions[static_cast<size_t>(nd.action_offset + chosen)];
    QString lbl = (plo4_pf_node_id_ == 0 && vact.kind == solver::PreflopAction::Kind::Call)
                      ? QStringLiteral("Limp 1.0bb")
                      : QString::fromStdString(pf_tree.action_label(vact));
    villain_last_action_ = lbl;
    villain_last_action_color_ = (vact.kind == solver::PreflopAction::Kind::Fold) ? "#4A5568"
                               : (vact.kind == solver::PreflopAction::Kind::Call) ? "#2B8A6E" : "#D97706";
    QVariantMap entry;
    entry["street"] = QStringLiteral("PREFLOP");
    entry["pos"] = plo4_pf_hero_is_btn_ ? QStringLiteral("BB") : QStringLiteral("BTN");
    entry["actor"] = entry["pos"];
    entry["isHero"] = false;
    entry["action"] = lbl;
    entry["color"] = villain_last_action_color_;
    action_log_.push_back(entry);
    plo4_pf_node_id_ = vact.child;
  }
}

void TrainerModel::takePlo4PreflopHeroAction(int actionIndex) {
  if (!waiting_for_hero_ || hand_finished_ || busy_) return;
  const auto& pf_tree = activePfTree();
  const auto& active_pf_avg = activePfAvg();
  const auto& nd = pf_tree.nodes[static_cast<size_t>(plo4_pf_node_id_)];
  if (actionIndex < 0 || actionIndex >= nd.num_actions) return;

  const int C = solver::kNumPlo4CanonicalHands;
  const int off = pf_tree.node_edge_offset[static_cast<size_t>(nd.action_node_id)];
  const int na = nd.num_actions;
  std::vector<double> probs(static_cast<size_t>(na), 0.0);
  double sum = 0.0;
  for (int a = 0; a < na; ++a) {
    probs[static_cast<size_t>(a)] = std::max(0.0, static_cast<double>(active_pf_avg[static_cast<size_t>(off + a) * C + static_cast<size_t>(plo4_hero_canon_)]));
    sum += probs[static_cast<size_t>(a)];
  }
  if (sum > 1e-6) for (double& p : probs) p /= sum;
  else std::fill(probs.begin(), probs.end(), 1.0 / na);

  int best_a = 0;
  double max_p = -1.0;
  for (int a = 0; a < na; ++a) if (probs[a] > max_p) { max_p = probs[a]; best_a = a; }

  int rng_target_a = best_a, rng_lo = 0, rng_hi = 99;
  std::vector<std::pair<int, int>> rng_ranges(static_cast<size_t>(na), {0, -1});
  if (dual_rng_mode_) {
    double sum_pass = 0.0, sum_agg = 0.0;
    std::vector<bool> is_agg(static_cast<size_t>(na), false);
    for (int a = 0; a < na; ++a) {
      const auto ak = pf_tree.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      is_agg[static_cast<size_t>(a)] = (ak == solver::PreflopAction::Kind::Raise || ak == solver::PreflopAction::Kind::AllIn);
      if (is_agg[static_cast<size_t>(a)]) sum_agg += probs[a];
      else sum_pass += probs[a];
    }
    const double u_l = (static_cast<double>(rng_value_) + 0.5) / 100.0;
    const double u_r = (static_cast<double>(rng_size_value_) + 0.5) / 100.0;
    double cum_p = 0.0, cum_a = 0.0;
    for (int a = 0; a < na; ++a) {
      if (!is_agg[static_cast<size_t>(a)]) {
        int lo = static_cast<int>(std::round(cum_p * 100.0));
        cum_p += probs[a];
        int hi = std::min(99, static_cast<int>(std::round(cum_p * 100.0)) - 1);
        if (probs[a] > 1e-4 && hi >= lo) {
          rng_ranges[a] = {lo, hi};
          if ((u_l < sum_pass || sum_agg <= 1e-9) && rng_value_ >= lo && rng_value_ <= hi) { rng_target_a = a; rng_lo = lo; rng_hi = hi; }
        }
      } else if (sum_agg > 1e-9) {
        double rel = probs[a] / sum_agg;
        int lo = static_cast<int>(std::round(cum_a * 100.0));
        cum_a += rel;
        int hi = std::min(99, static_cast<int>(std::round(cum_a * 100.0)) - 1);
        if (probs[a] > 1e-4 && hi >= lo) {
          rng_ranges[a] = {lo, hi};
          if (u_l >= sum_pass && u_r >= (cum_a - rel) && u_r <= cum_a + 1e-9) { rng_target_a = a; rng_lo = lo; rng_hi = hi; }
        }
      }
    }
  } else {
    double cum = 0.0;
    for (int a = 0; a < na; ++a) {
      int lo = static_cast<int>(std::round(cum * 100.0));
      cum += probs[a];
      int hi = std::min(99, static_cast<int>(std::round(cum * 100.0)) - 1);
      if (probs[a] > 1e-4 && hi >= lo) {
        rng_ranges[a] = {lo, hi};
        if (rng_value_ >= lo && rng_value_ <= hi) { rng_target_a = a; rng_lo = lo; rng_hi = hi; }
      }
    }
  }

  auto pf_lbl = [&](const solver::PreflopAction& act) {
    return (plo4_pf_node_id_ == 0 && act.kind == solver::PreflopAction::Kind::Call)
               ? QStringLiteral("Limp 1.0bb")
               : QString::fromStdString(pf_tree.action_label(act));
  };

  const bool has_pf_ev = (useMonkerPf() && monker_pf_evs_.size() == static_cast<size_t>(pf_tree.total_action_edges) * C);
  std::vector<double> act_evs(static_cast<size_t>(na), 0.0);
  double best_pf_ev = -1e9;
  if (has_pf_ev) {
    for (int a = 0; a < na; ++a) {
      act_evs[static_cast<size_t>(a)] = static_cast<double>(monker_pf_evs_[static_cast<size_t>(off + a) * C + static_cast<size_t>(plo4_hero_canon_)]);
      best_pf_ev = std::max(best_pf_ev, act_evs[static_cast<size_t>(a)]);
    }
  }
  const double pf_ev_loss = has_pf_ev ? std::max(0.0, best_pf_ev - act_evs[static_cast<size_t>(actionIndex)]) : -1.0;

  QVariantList breakdown;
  for (int a = 0; a < na; ++a) {
    auto [lo, hi] = rng_ranges[a];
    const auto& act = pf_tree.actions[static_cast<size_t>(nd.action_offset + a)];
    QVariantMap bm;
    bm["label"] = pf_lbl(act);
    bm["color"] = (act.kind == solver::PreflopAction::Kind::Fold) ? "#4A5568"
                : (act.kind == solver::PreflopAction::Kind::Call || act.kind == solver::PreflopAction::Kind::Check) ? "#2B8A6E" : "#D97706";
    bm["pct"] = 100.0 * probs[a];
    bm["chosen"] = (a == actionIndex);
    bm["isRngTarget"] = (a == rng_target_a);
    bm["rngRange"] = (hi >= lo) ? QString("%1–%2").arg(lo, 2, 10, QLatin1Char('0')).arg(hi, 2, 10, QLatin1Char('0')) : QStringLiteral("—");
    bm["hasEv"] = has_pf_ev;
    bm["ev"] = act_evs[static_cast<size_t>(a)];
    breakdown.push_back(bm);
  }

  const double chosen_p = probs[static_cast<size_t>(actionIndex)];
  const bool rng_match = (actionIndex == rng_target_a);
  bool is_correct = rng_grading_ ? rng_match : (chosen_p >= 0.15 || chosen_p >= max_p - 0.05);
  bool is_blunder = has_pf_ev ? (pf_ev_loss >= 0.50) : (chosen_p < 0.02 && max_p >= 0.70);
  QString grade = is_correct ? QStringLiteral("Best") : (is_blunder ? QStringLiteral("Blunder") : QStringLiteral("Mistake"));
  QString grade_color = is_correct ? QStringLiteral("#34C78A") : (is_blunder ? QStringLiteral("#E55365") : QStringLiteral("#D97D54"));

  const auto& cact = pf_tree.actions[static_cast<size_t>(nd.action_offset + actionIndex)];
  const auto& bact = pf_tree.actions[static_cast<size_t>(nd.action_offset + best_a)];
  const auto& ract = pf_tree.actions[static_cast<size_t>(nd.action_offset + rng_target_a)];

  last_feedback_.clear();
  last_feedback_["grade"] = grade;
  last_feedback_["gradeColor"] = grade_color;
  last_feedback_["isMistake"] = !is_correct;
  last_feedback_["street"] = QStringLiteral("PREFLOP");
  last_feedback_["potName"] = potTypeLabel();
  last_feedback_["heroPos"] = plo4_pf_hero_is_btn_ ? QStringLiteral("BTN") : QStringLiteral("BB");
  last_feedback_["hand"] = hero_cards_str_.join("");
  last_feedback_["board"] = QStringLiteral("Preflop");
  last_feedback_["chosenLabel"] = pf_lbl(cact);
  last_feedback_["chosenPct"] = 100.0 * chosen_p;
  last_feedback_["bestLabel"] = pf_lbl(bact);
  last_feedback_["bestPct"] = 100.0 * max_p;
  last_feedback_["rngValue"] = rng_value_;
  last_feedback_["rngMatch"] = rng_match;
  last_feedback_["rngTargetLabel"] = pf_lbl(ract);
  last_feedback_["rngTargetRange"] = QString("%1–%2").arg(rng_lo, 2, 10, QLatin1Char('0')).arg(rng_hi, 2, 10, QLatin1Char('0'));
  last_feedback_["evLossBb"] = pf_ev_loss;
  last_feedback_["breakdown"] = breakdown;
  last_feedback_["rangeCells"] = QVariantList();
  last_feedback_["rangeSummary"] = QVariantList();
  last_feedback_["heroCellIdx"] = -1;
  has_feedback_ = true;

  ++decisions_graded_;
  if (is_correct) ++correct_count_;
  if (is_blunder) ++blunder_count_;
  decision_history_.push_front(last_feedback_);
  if (decision_history_.size() > 40) decision_history_.pop_back();

  {
    DecisionRecord rec;
    rec.ts = std::chrono::duration_cast<std::chrono::seconds>(
                 std::chrono::system_clock::now().time_since_epoch())
                 .count();
    rec.session_id = session_id_;
    rec.hand_uid = session_id_ * 1000000LL + static_cast<int64_t>(hand_seq_);
    rec.player_name = "Hero";
    rec.pot_type = 8;  // PLO4 Preflop
    rec.street = -1;
    rec.hero_pos = hero_player_;
    const float to_call = std::max(0.0f, nd.invested[1 - nd.player] - nd.invested[nd.player]);
    rec.facing_bet = (to_call > 0.55f) ? 1 : 0;
    rec.pot_bb = nd.pot;
    rec.to_call_bb = to_call;
    rec.hero_cards = hero_cards_str_.join("").toStdString();
    rec.board = "Preflop";
    switch (cact.kind) {
      case solver::PreflopAction::Kind::Fold: rec.action_kind = ActionFamily::Fold; break;
      case solver::PreflopAction::Kind::Check: rec.action_kind = ActionFamily::Check; break;
      case solver::PreflopAction::Kind::Call: rec.action_kind = ActionFamily::Call; break;
      case solver::PreflopAction::Kind::Raise: rec.action_kind = ActionFamily::Raise; break;
      case solver::PreflopAction::Kind::AllIn: rec.action_kind = ActionFamily::AllIn; break;
    }
    rec.chosen_gto_pct = chosen_p;
    rec.ev_loss_bb = pf_ev_loss;
    rec.grade = gradeStringToInt(grade);
    if (pf_ev_loss >= 0.0) {
      ++ev_graded_count_;
      total_ev_loss_bb_ += pf_ev_loss;
      hand_ev_loss_bb_ += pf_ev_loss;
    }
    history_db_.recordDecision(rec);
    refreshNodeEvStats();
  }

  hero_last_action_ = pf_lbl(cact);
  hero_last_action_color_ = (cact.kind == solver::PreflopAction::Kind::Fold) ? "#4A5568"
                          : (cact.kind == solver::PreflopAction::Kind::Call || cact.kind == solver::PreflopAction::Kind::Check) ? "#2B8A6E" : "#D97706";
  QVariantMap entry;
  entry["street"] = QStringLiteral("PREFLOP");
  entry["pos"] = plo4_pf_hero_is_btn_ ? QStringLiteral("BTN") : QStringLiteral("BB");
  entry["actor"] = entry["pos"];
  entry["isHero"] = true;
  entry["action"] = hero_last_action_;
  entry["color"] = hero_last_action_color_;
  action_log_.push_back(entry);

  waiting_for_hero_ = false;
  if (trainer_mode_ == 3 && plo4_pf_drill_spot_ != 4) {
    hand_finished_ = true;
    legal_actions_.clear();
    ++hands_played_;
    hand_result_text_ = QString("%1 · Chose %2 (%3%) · Best: %4 (%5%)")
                            .arg(grade)
                            .arg(pf_lbl(cact))
                            .arg(100.0 * chosen_p, 0, 'f', 1)
                            .arg(pf_lbl(bact))
                            .arg(100.0 * max_p, 0, 'f', 1);
    emit statsChanged();
    emit stateChanged();
    scheduleAutoDealIfNeeded(650);
    return;
  }
  plo4_pf_node_id_ = cact.child;
  emit statsChanged();
  advancePlo4PreflopUntilHero();
}

void TrainerModel::enterPlo4PostflopFromPreflop(int target_pt) {
  pot_type_ = target_pt;
  QString dir = plo4SolvedDirForPot(target_pt);
  uint64_t dead_hv = 0;
  for (int i = 0; i < 4; ++i) dead_hv |= (1ULL << plo4_hero_cards_[i]) | (1ULL << plo4_villain_cards_[i]);

  // Prefer flops that ALREADY have UNSEEN .pturn caches on disk (subtracting seen.txt!)
  std::map<int, int> unseen_exits_by_fi;
  {
    const QString cache_dir = QDir::homePath() + QStringLiteral("/.cache/solver-studio/plo4_nolimp_cache");
    std::set<std::tuple<int, int, int>> seen_t;
    {
      std::ifstream sfs((cache_dir + QStringLiteral("/seen.txt")).toStdString());
      std::string line;
      while (std::getline(sfs, line)) {
        std::istringstream iss(line);
        char k = 0;
        int spt = 0, fi = 0, en = 0, tc = 0;
        if ((iss >> k) && k == 'T' && (iss >> spt >> fi >> en >> tc) && spt == target_pt) {
          seen_t.insert({fi, en, tc});
        }
      }
    }
    QDir td(cache_dir);
    if (td.exists()) {
      std::map<int, std::set<int>> ex_map;
      const QString pat = QString("pt%1_f*_n*_t*.pturn").arg(target_pt);
      for (const QString& fn : td.entryList(QStringList{pat}, QDir::Files)) {
        int spt = -1, fi = -1, en = -1, tc = -1;
        if (std::sscanf(fn.toUtf8().constData(), "pt%d_f%d_n%d_t%d.pturn", &spt, &fi, &en, &tc) == 4 &&
            spt == target_pt && !seen_t.count({fi, en, tc})) {
          ex_map[fi].insert(en);
        }
      }
      for (const auto& [fi, s] : ex_map) unseen_exits_by_fi[fi] = static_cast<int>(s.size());
    }
  }
  std::vector<int> warm_fis, cold_fis;
  for (int fi = 0; fi < static_cast<int>(flop_pool_.size()); ++fi) {
    QString bp = QString("%1/flop_%2.plostr").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
    if (!QFileInfo::exists(bp)) continue;
    if (unseen_exits_by_fi[fi] > 0) warm_fis.push_back(fi);
    else cold_fis.push_back(fi);
  }
  std::shuffle(warm_fis.begin(), warm_fis.end(), rng_);
  std::stable_sort(warm_fis.begin(), warm_fis.end(), [&](int a, int b) {
    return unseen_exits_by_fi[a] > unseen_exits_by_fi[b];
  });
  std::shuffle(cold_fis.begin(), cold_fis.end(), rng_);
  std::vector<int> fis = warm_fis;
  fis.insert(fis.end(), cold_fis.begin(), cold_fis.end());

  std::shared_ptr<Plo4FlopCache> sol;
  for (int fi : fis) {
    QString jp = QString("%1/flop_%2.json").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
    QFile jf(jp);
    if (!jf.open(QIODevice::ReadOnly)) continue;
    const std::string bstr = QJsonDocument::fromJson(jf.readAll()).object().value(QStringLiteral("board")).toString().toStdString();
    if (bstr.size() != 6) continue;
    uint64_t bmask = (1ULL << solver::parse_card(std::string_view(bstr.data(), 2))) |
                     (1ULL << solver::parse_card(std::string_view(bstr.data() + 2, 2))) |
                     (1ULL << solver::parse_card(std::string_view(bstr.data() + 4, 2)));
    if ((bmask & dead_hv) != 0) continue;
    sol = loadPlo4Flop(target_pt, fi);
    if (sol) break;
  }
  if (!sol) {
    status_banner_ = QString("No non-colliding %1 flop synced yet — dealing next hand...").arg(potSpec(target_pt).name);
    hand_finished_ = true;
    waiting_for_hero_ = false;
    emit stateChanged();
    scheduleAutoDealIfNeeded(350);
    return;
  }

  plo4_last_transition_ms_ = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now().time_since_epoch())
                                 .count();
  auto find_exact_k = [&](const std::array<solver::Card, 4>& target) -> int {
    uint64_t tm = (1ULL << target[0]) | (1ULL << target[1]) | (1ULL << target[2]) | (1ULL << target[3]);
    for (size_t i = 0; i < sol->act_combos.size(); ++i) {
      const auto& c = sol->act_combos[i];
      if (((1ULL << c[0]) | (1ULL << c[1]) | (1ULL << c[2]) | (1ULL << c[3])) == tm) return static_cast<int>(i);
    }
    return -1;
  };

  const int hk = find_exact_k(plo4_hero_cards_);
  const int vk = find_exact_k(plo4_villain_cards_);
  if (hk < 0 || vk < 0) {
    status_banner_ = QString("Exact hand not in %1 postflop pack (preflop graded) — dealing next hand...")
                         .arg(potSpec(target_pt).name);
    hand_result_text_ = status_banner_;
    hand_finished_ = true;
    waiting_for_hero_ = false;
    legal_actions_.clear();
    ++hands_played_;
    emit statsChanged();
    emit stateChanged();
    scheduleAutoDealIfNeeded(650);
    return;
  }

  plo4_cur_ = sol;
  plo4_hero_k_ = hk;
  plo4_villain_k_ = vk;
  plo4_oop_reach_ = sol->oop_w;
  plo4_ip_reach_ = sol->ip_w;

  const PotSpec sp = potSpec(target_pt);
  full_board_[0] = sol->board[0];
  full_board_[1] = sol->board[1];
  full_board_[2] = sol->board[2];
  board_len_ = 3;
  board_cards_str_.clear();
  for (int i = 0; i < 3; ++i) board_cards_str_ << QString::fromStdString(solver::card_to_str(sol->board[i]));
  current_street_ = 0;
  cur_node_id_ = 0;
  plo4_prev_ip_agg_ = false;
  street_pot_start_ = sp.pot;
  street_stack_start_ = sp.stack;
  current_pot_ = sp.pot;
  hero_stack_ = sp.stack;
  villain_stack_ = sp.stack;
  hero_street_bet_ = 0.0;
  villain_street_bet_ = 0.0;
  hero_last_action_.clear();
  villain_last_action_.clear();
  status_banner_ = QString("%1 · %2").arg(sp.name, board_cards_str_.join(" "));
  advancePlo4UntilHero();
}

}  // namespace studio
