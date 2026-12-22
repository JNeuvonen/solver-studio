#include "core/poker_history_db.hpp"

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <sqlite3.h>
#include <unordered_map>

namespace studio {

PokerHistoryDb::~PokerHistoryDb() { close(); }

void PokerHistoryDb::close() {
  if (db_) {
    sqlite3_close(db_);
    db_ = nullptr;
  }
}

bool PokerHistoryDb::open(const QString& db_path) {
  close();
  db_path_ = db_path;
  QDir().mkpath(QFileInfo(db_path).absolutePath());
  if (sqlite3_open(db_path.toStdString().c_str(), &db_) != SQLITE_OK) {
    close();
    return false;
  }

  static const char* kInitSql = R"SQL(
    PRAGMA journal_mode=WAL;
    PRAGMA synchronous=NORMAL;
    PRAGMA temp_store=MEMORY;

    CREATE TABLE IF NOT EXISTS players (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      name TEXT UNIQUE NOT NULL
    );

    CREATE TABLE IF NOT EXISTS decisions (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      ts INTEGER NOT NULL,
      session_id INTEGER NOT NULL,
      hand_uid INTEGER NOT NULL DEFAULT 0,
      player_id INTEGER NOT NULL,
      pot_type INTEGER NOT NULL,
      street INTEGER NOT NULL,
      hero_pos INTEGER NOT NULL,
      facing_bet INTEGER NOT NULL,
      is_aggressor INTEGER NOT NULL,
      pot_bb REAL NOT NULL,
      to_call_bb REAL NOT NULL,
      spr REAL NOT NULL,
      hero_cards TEXT NOT NULL,
      board TEXT NOT NULL,
      hand_bucket INTEGER NOT NULL,
      action_kind INTEGER NOT NULL,
      action_size_pct REAL NOT NULL,
      chosen_gto_pct REAL NOT NULL,
      gto_fold_pct REAL NOT NULL,
      gto_pass_pct REAL NOT NULL,
      gto_agg_pct REAL NOT NULL,
      gto_avg_size_pct REAL NOT NULL,
      ev_loss_bb REAL NOT NULL,
      grade INTEGER NOT NULL
    );

    CREATE INDEX IF NOT EXISTS idx_dec_player_spot
      ON decisions(player_id, pot_type, street, facing_bet, hand_bucket);
    CREATE INDEX IF NOT EXISTS idx_dec_player_ts
      ON decisions(player_id, ts);

    CREATE TABLE IF NOT EXISTS hand_results (
      id INTEGER PRIMARY KEY AUTOINCREMENT,
      ts INTEGER NOT NULL,
      session_id INTEGER NOT NULL,
      hand_uid INTEGER NOT NULL DEFAULT 0,
      player_id INTEGER NOT NULL,
      mode INTEGER NOT NULL,
      hero_pos INTEGER NOT NULL,
      saw_flop INTEGER NOT NULL,
      went_to_showdown INTEGER NOT NULL,
      won_at_showdown INTEGER NOT NULL,
      net_bb REAL NOT NULL,
      ev_bb REAL NOT NULL,
      sd_bb REAL NOT NULL,
      nonsd_bb REAL NOT NULL,
      gto_ev_loss_bb REAL NOT NULL,
      pot_bb REAL NOT NULL
    );

    CREATE INDEX IF NOT EXISTS idx_hr_player_mode_ts
      ON hand_results(player_id, mode, ts);
  )SQL";

  char* err = nullptr;
  if (sqlite3_exec(db_, kInitSql, nullptr, nullptr, &err) != SQLITE_OK) {
    if (err) sqlite3_free(err);
    close();
    return false;
  }
  // Safe additive migration for existing DBs created before hand_uid existed.
  sqlite3_exec(db_, "ALTER TABLE decisions ADD COLUMN hand_uid INTEGER NOT NULL DEFAULT 0;",
               nullptr, nullptr, nullptr);
  ensurePlayer("Hero");
  return true;
}

int64_t PokerHistoryDb::ensurePlayer(const std::string& name) {
  if (!db_) return -1;
  {
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, "INSERT OR IGNORE INTO players(name) VALUES(?1);", -1, &st, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
      sqlite3_step(st);
      sqlite3_finalize(st);
    }
  }
  int64_t pid = -1;
  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, "SELECT id FROM players WHERE name = ?1;", -1, &st, nullptr) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) pid = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
  }
  return pid;
}

int64_t PokerHistoryDb::recordDecision(const DecisionRecord& r) {
  if (!db_) return -1;
  int64_t pid = ensurePlayer(r.player_name);
  if (pid < 0) return -1;

  static const char* kInsertSql = R"SQL(
    INSERT INTO decisions(
      ts, session_id, hand_uid, player_id, pot_type, street, hero_pos, facing_bet, is_aggressor,
      pot_bb, to_call_bb, spr, hero_cards, board, hand_bucket,
      action_kind, action_size_pct, chosen_gto_pct,
      gto_fold_pct, gto_pass_pct, gto_agg_pct, gto_avg_size_pct, ev_loss_bb, grade
    ) VALUES(
      ?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9,
      ?10, ?11, ?12, ?13, ?14, ?15,
      ?16, ?17, ?18,
      ?19, ?20, ?21, ?22, ?23, ?24
    );
  )SQL";

  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, kInsertSql, -1, &st, nullptr) != SQLITE_OK) return -1;

  sqlite3_bind_int64(st, 1, r.ts);
  sqlite3_bind_int64(st, 2, r.session_id);
  sqlite3_bind_int64(st, 3, r.hand_uid);
  sqlite3_bind_int64(st, 4, pid);
  sqlite3_bind_int(st, 5, r.pot_type);
  sqlite3_bind_int(st, 6, r.street);
  sqlite3_bind_int(st, 7, r.hero_pos);
  sqlite3_bind_int(st, 8, r.facing_bet);
  sqlite3_bind_int(st, 9, r.is_aggressor);
  sqlite3_bind_double(st, 10, r.pot_bb);
  sqlite3_bind_double(st, 11, r.to_call_bb);
  sqlite3_bind_double(st, 12, r.spr);
  sqlite3_bind_text(st, 13, r.hero_cards.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 14, r.board.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int(st, 15, static_cast<int>(r.hand_bucket));
  sqlite3_bind_int(st, 16, static_cast<int>(r.action_kind));
  sqlite3_bind_double(st, 17, r.action_size_pct);
  sqlite3_bind_double(st, 18, r.chosen_gto_pct);
  sqlite3_bind_double(st, 19, r.gto_fold_pct);
  sqlite3_bind_double(st, 20, r.gto_pass_pct);
  sqlite3_bind_double(st, 21, r.gto_agg_pct);
  sqlite3_bind_double(st, 22, r.gto_avg_size_pct);
  sqlite3_bind_double(st, 23, r.ev_loss_bb);
  sqlite3_bind_int(st, 24, r.grade);

  bool ok = (sqlite3_step(st) == SQLITE_DONE);
  sqlite3_finalize(st);
  return ok ? sqlite3_last_insert_rowid(db_) : -1;
}

bool PokerHistoryDb::deleteDecision(int64_t row_id) {
  if (!db_ || row_id <= 0) return false;
  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, "DELETE FROM decisions WHERE id = ?1;", -1, &st, nullptr) != SQLITE_OK) {
    return false;
  }
  sqlite3_bind_int64(st, 1, row_id);
  bool ok = (sqlite3_step(st) == SQLITE_DONE);
  sqlite3_finalize(st);
  return ok;
}

int PokerHistoryDb::totalDecisions(const std::string& player_name) const {
  if (!db_) return 0;
  sqlite3_stmt* st = nullptr;
  int cnt = 0;
  const char* sql =
      "SELECT COUNT(*) FROM decisions d JOIN players p ON d.player_id = p.id WHERE p.name = ?1;";
  if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) cnt = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
  }
  return cnt;
}

PlayerStats PokerHistoryDb::queryStats(const std::string& player_name, int64_t since_ts, int pot_type_filter) const {
  PlayerStats s;
  if (!db_) return s;
  std::string sql =
      "SELECT "
      "COUNT(DISTINCT CASE WHEN d.hand_uid > 0 THEN CAST(d.hand_uid AS TEXT) "
      "  ELSE (CAST(d.session_id AS TEXT) || '_' || d.hero_cards || '_' || substr(d.board, 1, 6)) END), "
      "COUNT(*), "
      "SUM(CASE WHEN d.grade <= 1 THEN 1 ELSE 0 END), "
      "SUM(CASE WHEN d.grade = 4 THEN 1 ELSE 0 END), "
      "SUM(CASE WHEN d.ev_loss_bb >= 0 THEN 1 ELSE 0 END), "
      "SUM(CASE WHEN d.ev_loss_bb >= 0 THEN d.ev_loss_bb ELSE 0.0 END) "
      "FROM decisions d JOIN players p ON d.player_id = p.id "
      "WHERE p.name = ?1 AND d.ts >= ?2";
  if (pot_type_filter >= 0) {
    sql += " AND d.pot_type = ?3";
  } else if (pot_type_filter == -2) {
    sql += " AND d.pot_type IN (0, 1, 2, 3)";
  } else if (pot_type_filter == -3) {
    sql += " AND d.pot_type IN (5, 6, 7)";
  } else if (pot_type_filter == -4) {
    sql += " AND d.pot_type IN (4, 9, 10, 11)";
  }
  sql += ";";
  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 2, since_ts);
    if (pot_type_filter >= 0) sqlite3_bind_int(st, 3, pot_type_filter);
    if (sqlite3_step(st) == SQLITE_ROW) {
      s.hands = sqlite3_column_int(st, 0);
      s.decisions = sqlite3_column_int(st, 1);
      s.correct = sqlite3_column_int(st, 2);
      s.blunders = sqlite3_column_int(st, 3);
      s.ev_graded = sqlite3_column_int(st, 4);
      s.total_ev_loss_bb = sqlite3_column_double(st, 5);
    }
    sqlite3_finalize(st);
  }
  return s;
}

std::vector<NodeEvStat> PokerHistoryDb::queryNodeEvStats(
    const std::string& player_name, int64_t since_ts, int pot_type_filter) const {
  std::vector<NodeEvStat> out;
  if (!db_) return out;
  std::string sql =
      "SELECT d.street, d.hero_pos, d.facing_bet, d.is_aggressor, "
      "COUNT(*), "
      "SUM(CASE WHEN d.grade <= 1 THEN 1 ELSE 0 END), "
      "SUM(CASE WHEN d.ev_loss_bb >= 0 THEN 1 ELSE 0 END), "
      "SUM(CASE WHEN d.ev_loss_bb >= 0 THEN d.ev_loss_bb ELSE 0.0 END) "
      "FROM decisions d JOIN players p ON d.player_id = p.id "
      "WHERE p.name = ?1 AND d.ts >= ?2";
  if (pot_type_filter >= 0) {
    sql += " AND d.pot_type = ?3";
  } else if (pot_type_filter == -2) {
    sql += " AND d.pot_type IN (0, 1, 2, 3)";
  } else if (pot_type_filter == -3) {
    sql += " AND d.pot_type IN (5, 6, 7)";
  } else if (pot_type_filter == -4) {
    sql += " AND d.pot_type IN (4, 9, 10, 11)";
  }
  sql += " GROUP BY d.street, d.hero_pos, d.facing_bet, d.is_aggressor "
         "ORDER BY d.street ASC, SUM(CASE WHEN d.ev_loss_bb >= 0 THEN d.ev_loss_bb ELSE 0.0 END) DESC, COUNT(*) DESC;";

  auto format_node_label = [](int street, int pos, int facing, int agg) -> QString {
    const QString st_s = (street < 0) ? QStringLiteral("Pre")
                       : (street == 0) ? QStringLiteral("Flop")
                       : (street == 1) ? QStringLiteral("Turn")
                                       : QStringLiteral("River");
    const QString pos_s = (pos == 0) ? QStringLiteral("OOP") : QStringLiteral("IP");
    if (street < 0) {
      return facing ? QString("%1 %2 vs Raise").arg(st_s, pos_s)
                    : QString("%1 %2 Open").arg(st_s, pos_s);
    }
    if (facing) {
      return agg ? QString("%1 %2 vs Raise").arg(st_s, pos_s)
                 : QString("%1 %2 vs Bet").arg(st_s, pos_s);
    }
    if (street == 0) {
      return (pos == 0) ? QString("%1 OOP Lead/X").arg(st_s)
                        : QString("%1 IP Stab").arg(st_s);
    }
    return agg ? QString("%1 %2 Barrel").arg(st_s, pos_s)
               : QString("%1 %2 Probe").arg(st_s, pos_s);
  };

  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 2, since_ts);
    if (pot_type_filter >= 0) sqlite3_bind_int(st, 3, pot_type_filter);
    while (sqlite3_step(st) == SQLITE_ROW) {
      NodeEvStat ns;
      ns.street = sqlite3_column_int(st, 0);
      ns.hero_pos = sqlite3_column_int(st, 1);
      ns.facing_bet = sqlite3_column_int(st, 2);
      ns.is_aggressor = sqlite3_column_int(st, 3);
      ns.decisions = sqlite3_column_int(st, 4);
      ns.correct = sqlite3_column_int(st, 5);
      ns.ev_graded = sqlite3_column_int(st, 6);
      ns.total_ev_loss_bb = sqlite3_column_double(st, 7);
      ns.avg_ev_loss_bb = (ns.ev_graded > 0) ? (ns.total_ev_loss_bb / ns.ev_graded) : -1.0;
      ns.label = format_node_label(ns.street, ns.hero_pos, ns.facing_bet, ns.is_aggressor);
      out.push_back(std::move(ns));
    }
    sqlite3_finalize(st);
  }
  return out;
}

LeakReport PokerHistoryDb::computeLeakReport(const std::string& player_name, int pot_type_filter) const {
  LeakReport rep;
  if (!db_) return rep;

  const std::string pot_clause =
      (pot_type_filter >= 0) ? (" AND d.pot_type = " + std::to_string(pot_type_filter)) : "";

  // 1. Overall summary stats
  {
    std::string sql =
        "SELECT COUNT(*), "
        "SUM(CASE WHEN d.grade <= 1 THEN 1 ELSE 0 END), "
        "SUM(CASE WHEN d.ev_loss_bb >= 0 THEN 1 ELSE 0 END), "
        "SUM(CASE WHEN d.ev_loss_bb >= 0 THEN d.ev_loss_bb ELSE 0.0 END) "
        "FROM decisions d JOIN players p ON d.player_id = p.id "
        "WHERE p.name = ?1" + pot_clause + ";";
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);
      if (sqlite3_step(st) == SQLITE_ROW) {
        rep.total_decisions = sqlite3_column_int(st, 0);
        int correct = sqlite3_column_int(st, 1);
        rep.ev_graded_decisions = sqlite3_column_int(st, 2);
        rep.total_ev_loss_bb = sqlite3_column_double(st, 3);
        rep.accuracy_pct = (rep.total_decisions > 0) ? (100.0 * correct / rep.total_decisions) : 0.0;
        rep.avg_ev_loss_per_dec =
            (rep.ev_graded_decisions > 0) ? (rep.total_ev_loss_bb / rep.ev_graded_decisions) : 0.0;
      }
      sqlite3_finalize(st);
    }
  }

  // 2. Evaluate exact Poisson-binomial z-scores on 10 high-signal poker leak slices.
  struct SliceSpec {
    const char* id;
    const char* title;
    const char* metric;
    const char* hi_label;
    const char* lo_label;
    const char* where_sql;
    const char* hero_expr;
    const char* gto_col;
    int drill_spot;
  };

  static const SliceSpec kSlices[] = {
      {"flop_vs_bet_fold", "Flop · Facing Bet", "Fold %", "Over-Folding", "Under-Folding",
       "d.street = 0 AND d.facing_bet = 1",
       "CASE WHEN d.action_kind = 0 THEN 1.0 ELSE 0.0 END", "d.gto_fold_pct", 4},
      {"turn_vs_bet_fold", "Turn · Facing Bet", "Fold %", "Over-Folding", "Under-Folding",
       "d.street = 1 AND d.facing_bet = 1",
       "CASE WHEN d.action_kind = 0 THEN 1.0 ELSE 0.0 END", "d.gto_fold_pct", 5},
      {"river_vs_bet_fold", "River · Facing Bet", "Fold %", "Over-Folding", "Over-Calling",
       "d.street = 2 AND d.facing_bet = 1",
       "CASE WHEN d.action_kind = 0 THEN 1.0 ELSE 0.0 END", "d.gto_fold_pct", 6},
      {"flop_cbet_agg", "Flop · Unopened (C-Bet / Lead)", "Bet %", "Over-Betting", "Too Passive",
       "d.street = 0 AND d.facing_bet = 0",
       "CASE WHEN d.action_kind >= 3 THEN 1.0 ELSE 0.0 END", "d.gto_agg_pct", 1},
      {"turn_unopened_agg", "Turn · Unopened (Barrel / Stab)", "Bet %", "Over-Betting", "Too Passive",
       "d.street = 1 AND d.facing_bet = 0",
       "CASE WHEN d.action_kind >= 3 THEN 1.0 ELSE 0.0 END", "d.gto_agg_pct", 2},
      {"river_unopened_agg", "River · Unopened (Value / Bluff)", "Bet %", "Over-Betting", "Too Passive",
       "d.street = 2 AND d.facing_bet = 0",
       "CASE WHEN d.action_kind >= 3 THEN 1.0 ELSE 0.0 END", "d.gto_agg_pct", 3},
      {"oop_xr", "OOP · Facing Bet (Check-Raise)", "Raise %", "Over-Raising", "Under-Raising",
       "d.street >= 0 AND d.hero_pos = 0 AND d.facing_bet = 1",
       "CASE WHEN d.action_kind >= 4 THEN 1.0 ELSE 0.0 END", "d.gto_agg_pct", 7},
      {"river_air_bluff", "River · Air / High Card", "Bluff %", "Over-Bluffing", "Under-Bluffing",
       "d.street = 2 AND d.hand_bucket = 0",
       "CASE WHEN d.action_kind >= 3 THEN 1.0 ELSE 0.0 END", "d.gto_agg_pct", 3},
      {"turn_draw_agg", "Turn · Draws & Air", "Agg %", "Over-Bluffing", "Under-Bluffing",
       "d.street = 1 AND d.hand_bucket <= 1 AND d.facing_bet = 0",
       "CASE WHEN d.action_kind >= 3 THEN 1.0 ELSE 0.0 END", "d.gto_agg_pct", 2},
      {"river_bc_fold", "River · Bluff-Catchers vs Bet", "Fold %", "Over-Folding", "Station / Over-Call",
       "d.street = 2 AND d.facing_bet = 1 AND d.hand_bucket IN (2, 3)",
       "CASE WHEN d.action_kind = 0 THEN 1.0 ELSE 0.0 END", "d.gto_fold_pct", 6},
  };

  for (const auto& s : kSlices) {
    std::string sql =
        "SELECT COUNT(*), "
        "AVG(" + std::string(s.hero_expr) + "), "
        "AVG(" + std::string(s.gto_col) + "), "
        "SUM(" + std::string(s.gto_col) + " * (1.0 - " + std::string(s.gto_col) + ")), "
        "SUM(CASE WHEN d.ev_loss_bb >= 0 THEN d.ev_loss_bb ELSE 0.0 END), "
        "SUM(CASE WHEN d.ev_loss_bb >= 0 THEN 1 ELSE 0 END) "
        "FROM decisions d JOIN players p ON d.player_id = p.id "
        "WHERE p.name = ?1 AND " + std::string(s.where_sql) + pot_clause + ";";

    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) continue;
    sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
      int n = sqlite3_column_int(st, 0);
      if (n >= 3) {
        double p_hero = sqlite3_column_double(st, 1);
        double p_gto = sqlite3_column_double(st, 2);
        double sum_var = sqlite3_column_double(st, 3);
        double ev_tot = sqlite3_column_double(st, 4);
        int ev_n = sqlite3_column_int(st, 5);
        double diff = p_hero - p_gto;
        double se = (sum_var > 1e-6) ? std::sqrt(sum_var) / static_cast<double>(n) : (0.5 / std::sqrt(static_cast<double>(n)));
        double z = (se > 1e-9) ? (diff / se) : 0.0;

        LeakItem it;
        it.id = QString::fromUtf8(s.id);
        it.title = QString::fromUtf8(s.title);
        it.metric_label = QString::fromUtf8(s.metric);
        it.sample_n = n;
        it.hero_pct = 100.0 * p_hero;
        it.gto_pct = 100.0 * p_gto;
        it.diff_pct = 100.0 * diff;
        it.z_score = z;
        it.total_ev_loss_bb = ev_tot;
        it.avg_ev_loss_bb = (ev_n > 0) ? (ev_tot / ev_n) : 0.0;
        it.drill_spot = s.drill_spot;
        it.target_pot_type = pot_type_filter;

        const double az = std::abs(z);
        const bool freq_leak = (std::abs(it.diff_pct) >= 5.0 && az >= 1.0);
        const bool hand_sel_leak = (!freq_leak && ev_n >= 5 && it.avg_ev_loss_bb >= 0.18);

        if (freq_leak) {
          it.diagnosis = (diff > 0.0) ? QString::fromUtf8(s.hi_label) : QString::fromUtf8(s.lo_label);
          it.severity_color = (az >= 2.0 && n >= 20) ? QStringLiteral("#E55365")
                            : (az >= 1.5)            ? QStringLiteral("#E5A93B")
                                                     : QStringLiteral("#4BA3E3");
          if (n < 15) {
            it.confidence = QStringLiteral("Low N");
          } else if (az >= 2.0 && n >= 20) {
            it.confidence = QStringLiteral("Confirmed");
          } else if (az >= 1.5) {
            it.confidence = QStringLiteral("Likely");
          } else {
            it.confidence = QStringLiteral("Early Signal");
          }
        } else if (hand_sel_leak) {
          it.diagnosis = QStringLiteral("Hand Selection");
          it.severity_color = QStringLiteral("#E5A93B");
          it.confidence = (n < 15) ? QStringLiteral("Low N") : QStringLiteral("Freq OK · EV Leak");
        } else {
          it.diagnosis = QStringLiteral("Balanced");
          it.severity_color = QStringLiteral("#34C78A");
          it.confidence = (n < 15) ? QStringLiteral("Low N") : QStringLiteral("On Target");
        }
        rep.items.push_back(std::move(it));
      }
    }
    sqlite3_finalize(st);
  }

  std::sort(rep.items.begin(), rep.items.end(), [](const LeakItem& a, const LeakItem& b) {
    if (std::abs(a.total_ev_loss_bb - b.total_ev_loss_bb) > 0.05) {
      return a.total_ev_loss_bb > b.total_ev_loss_bb;
    }
    return std::abs(a.z_score) > std::abs(b.z_score);
  });
  return rep;
}

int64_t PokerHistoryDb::recordHandResult(const HandResultRecord& r) {
  if (!db_) return -1;
  const int64_t pid = ensurePlayer(r.player_name.empty() ? "Hero" : r.player_name);
  if (pid < 0) return -1;

  static const char* kIns = R"SQL(
    INSERT INTO hand_results(
      ts, session_id, hand_uid, player_id, mode, hero_pos,
      saw_flop, went_to_showdown, won_at_showdown,
      net_bb, ev_bb, sd_bb, nonsd_bb, gto_ev_loss_bb, pot_bb
    ) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15);
  )SQL";

  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, kIns, -1, &st, nullptr) != SQLITE_OK) return -1;
  sqlite3_bind_int64(st, 1, r.ts);
  sqlite3_bind_int64(st, 2, r.session_id);
  sqlite3_bind_int64(st, 3, r.hand_uid);
  sqlite3_bind_int64(st, 4, pid);
  sqlite3_bind_int(st, 5, r.mode);
  sqlite3_bind_int(st, 6, r.hero_pos);
  sqlite3_bind_int(st, 7, r.saw_flop);
  sqlite3_bind_int(st, 8, r.went_to_showdown);
  sqlite3_bind_int(st, 9, r.won_at_showdown);
  sqlite3_bind_double(st, 10, r.net_bb);
  sqlite3_bind_double(st, 11, r.ev_bb);
  sqlite3_bind_double(st, 12, r.sd_bb);
  sqlite3_bind_double(st, 13, r.nonsd_bb);
  sqlite3_bind_double(st, 14, r.gto_ev_loss_bb);
  sqlite3_bind_double(st, 15, r.pot_bb);
  int64_t row_id = -1;
  if (sqlite3_step(st) == SQLITE_DONE) row_id = sqlite3_last_insert_rowid(db_);
  sqlite3_finalize(st);
  return row_id;
}

ResultsSummary PokerHistoryDb::queryResults(const std::string& player_name, int mode_filter) const {
  ResultsSummary out;
  if (!db_) return out;

  const std::string mode_clause =
      (mode_filter >= 0) ? (" AND h.mode = " + std::to_string(mode_filter)) : "";
  const std::string sql =
      "SELECT h.saw_flop, h.went_to_showdown, h.won_at_showdown, "
      "h.net_bb, h.ev_bb, h.sd_bb, h.nonsd_bb, h.gto_ev_loss_bb "
      "FROM hand_results h JOIN players p ON p.id = h.player_id "
      "WHERE p.name = ?1" + mode_clause + " ORDER BY h.id ASC;";

  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) return out;
  sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);

  out.series.push_back(ResultsPoint{0, 0.0, 0.0, 0.0, 0.0, 0.0});
  while (sqlite3_step(st) == SQLITE_ROW) {
    const int saw_flop = sqlite3_column_int(st, 0);
    const int wtsd = sqlite3_column_int(st, 1);
    const int won_sd = sqlite3_column_int(st, 2);
    const double net = sqlite3_column_double(st, 3);
    const double ev = sqlite3_column_double(st, 4);
    const double sd = sqlite3_column_double(st, 5);
    const double nonsd = sqlite3_column_double(st, 6);
    const double gto_loss = sqlite3_column_double(st, 7);

    ++out.hands;
    out.net_bb += net;
    out.ev_bb += ev;
    out.blue_bb += sd;
    out.red_bb += nonsd;
    out.gto_loss_bb += gto_loss;
    if (saw_flop) {
      ++out.saw_flop_n;
      if (wtsd) ++out.wtsd_n;
      if (net > 1e-6) ++out.wwsf_n;
    }
    if (wtsd && won_sd == 1) ++out.wsd_n;
    out.series.push_back(ResultsPoint{
        out.hands, out.net_bb, out.ev_bb, out.blue_bb, out.red_bb, out.gto_loss_bb});
  }
  sqlite3_finalize(st);
  return out;
}

HudStats PokerHistoryDb::queryHudStats(const std::string& player_name, int mode_filter) const {
  HudStats h;
  h.player_name = player_name;
  if (!db_) return h;

  // 1. Hand-level results (winrates, blue/red, WTSD, W$SD, WWSF)
  auto res = queryResults(player_name, mode_filter);
  h.hands = res.hands;
  const double inv100 = (res.hands > 0) ? (100.0 / res.hands) : 0.0;
  h.net_bb100 = res.net_bb * inv100;
  h.ev_bb100 = res.ev_bb * inv100;
  h.blue_bb100 = res.blue_bb * inv100;
  h.red_bb100 = res.red_bb * inv100;
  h.gto_loss_bb100 = res.gto_loss_bb * inv100;
  h.saw_flop_n = res.saw_flop_n;
  h.wtsd_n = res.wtsd_n;
  h.wtsd_pct = (res.saw_flop_n > 0) ? (100.0 * res.wtsd_n / res.saw_flop_n) : 0.0;
  h.wsd_pct = (res.wtsd_n > 0) ? (100.0 * res.wsd_n / res.wtsd_n) : 0.0;
  h.wwsf_pct = (res.saw_flop_n > 0) ? (100.0 * res.wwsf_n / res.saw_flop_n) : 0.0;

  // 2. Decision-level HUD metrics
  auto acc = [](HudMetric& m, bool hit, double gto_p) {
    ++m.opps;
    if (hit) ++m.hits;
    m.gto_pct += gto_p;
  };

  // Track per-hand preflop VPIP / PFR so multi-action preflop hands count once per hand.
  struct PfHandAcc {
    bool vpip = false;
    bool pfr = false;
    double gto_vpip = 0.0;
    double gto_pfr = 0.0;
    bool has_first = false;
  };
  std::unordered_map<int64_t, PfHandAcc> pf_hands;

  int agg_cnt[3] = {0, 0, 0};
  int call_cnt[3] = {0, 0, 0};

  const std::string sql =
      "SELECT d.hand_uid, d.street, d.hero_pos, d.facing_bet, d.is_aggressor, "
      "d.pot_bb, d.action_kind, d.gto_fold_pct, d.gto_pass_pct, d.gto_agg_pct "
      "FROM decisions d JOIN players p ON p.id = d.player_id "
      "WHERE p.name = ?1 ORDER BY d.id ASC;";

  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &st, nullptr) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
      ++h.decisions;
      const int64_t huid = sqlite3_column_int64(st, 0);
      const int street = sqlite3_column_int(st, 1);
      const int pos = sqlite3_column_int(st, 2);        // 0=BB, 1=BTN
      const int facing = sqlite3_column_int(st, 3);
      const int is_agg = sqlite3_column_int(st, 4);
      const double pot_bb = sqlite3_column_double(st, 5);
      const int act = sqlite3_column_int(st, 6);        // 0=Fold,1=Check,2=Call,3=Bet,4=Raise,5=AllIn
      const double gf = sqlite3_column_double(st, 7);
      const double gp = sqlite3_column_double(st, 8);
      const double ga = sqlite3_column_double(st, 9);

      const bool is_fold = (act == 0);
      const bool is_call = (act == 2);
      const bool is_bet_or_raise = (act == 3 || act == 4 || act == 5);

      if (street == -1) {
        auto& pf = pf_hands[huid];
        if (!pf.has_first) {
          pf.has_first = true;
          pf.gto_vpip = gp + ga;
          pf.gto_pfr = ga;
        }
        if (is_call || is_bet_or_raise) pf.vpip = true;
        if (is_bet_or_raise) pf.pfr = true;

        // HU 100bb preflop nodes by pot_bb:
        // BTN_Root: pot=1.5 | BB_vs_Open: pot=3.5 | BTN_vs_3Bet: pot=13.0 | BB_vs_4Bet: pot=35.5
        if (pos == 1 && pot_bb < 2.0) {
          acc(h.rfi_btn, is_bet_or_raise, ga);
        } else if (pos == 0 && pot_bb >= 2.0 && pot_bb < 6.0) {
          acc(h.three_bet, is_bet_or_raise, ga);
        } else if (pos == 1 && pot_bb >= 6.0 && pot_bb < 20.0) {
          acc(h.fold_to_3bet, is_fold, gf);
          acc(h.four_bet, is_bet_or_raise, ga);
        } else if (pos == 0 && pot_bb >= 20.0 && pot_bb < 60.0) {
          acc(h.fold_to_4bet, is_fold, gf);
        }
      } else if (street >= 0 && street <= 2) {
        acc(h.afq[street], is_bet_or_raise, ga);
        if (is_bet_or_raise) ++agg_cnt[street];
        if (is_call) ++call_cnt[street];

        if (!facing) {
          if (is_agg || (street == 0 && pos == 1)) {
            acc(h.cbet[street], is_bet_or_raise, ga);
          } else if (pos == 0 && !is_agg) {
            acc(h.donk[street], is_bet_or_raise, ga);
          }
        } else {
          acc(h.raise_vs_bet[street], is_bet_or_raise, ga);
          if (!is_agg) {
            acc(h.fold_to_cbet[street], is_fold, gf);
          }
          if (pos == 0) {
            acc(h.check_raise[street], is_bet_or_raise, ga);
          }
        }
      }
    }
    sqlite3_finalize(st);
  }

  for (const auto& [uid, pf] : pf_hands) {
    acc(h.vpip, pf.vpip, pf.gto_vpip);
    acc(h.pfr, pf.pfr, pf.gto_pfr);
  }

  auto fin = [](HudMetric& m) {
    if (m.opps > 0) {
      m.pct = 100.0 * m.hits / m.opps;
      m.gto_pct = 100.0 * m.gto_pct / m.opps;
    }
  };
  fin(h.vpip); fin(h.pfr); fin(h.rfi_btn);
  fin(h.three_bet); fin(h.fold_to_3bet); fin(h.four_bet); fin(h.fold_to_4bet);
  int tot_agg = 0, tot_call = 0;
  for (int s = 0; s < 3; ++s) {
    fin(h.cbet[s]); fin(h.fold_to_cbet[s]); fin(h.check_raise[s]);
    fin(h.raise_vs_bet[s]); fin(h.donk[s]); fin(h.afq[s]);
    h.af[s] = (call_cnt[s] > 0) ? (static_cast<double>(agg_cnt[s]) / call_cnt[s]) : static_cast<double>(agg_cnt[s]);
    tot_agg += agg_cnt[s];
    tot_call += call_cnt[s];
  }
  h.total_af = (tot_call > 0) ? (static_cast<double>(tot_agg) / tot_call) : static_cast<double>(tot_agg);
  return h;
}

OpponentProfile PokerHistoryDb::queryOpponentProfile(const std::string& player_name, bool showdown_only) const {
  OpponentProfile prof;
  if (!db_) return prof;

  // Count total showdowns observed for this player.
  {
    sqlite3_stmt* st = nullptr;
    const char* q =
        "SELECT COUNT(*) FROM hand_results h JOIN players p ON p.id = h.player_id "
        "WHERE p.name = ?1 AND h.went_to_showdown = 1;";
    if (sqlite3_prepare_v2(db_, q, -1, &st, nullptr) == SQLITE_OK) {
      sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);
      if (sqlite3_step(st) == SQLITE_ROW) prof.showdown_hands = sqlite3_column_int(st, 0);
      sqlite3_finalize(st);
    }
  }

  struct RawAcc {
    int n = 0;
    double sum_f = 0.0, sum_p = 0.0, sum_a = 0.0;
    double sum_gf = 0.0, sum_gp = 0.0, sum_ga = 0.0;
  };
  RawAcc pub_raw[2][2];
  RawAcc sd_raw[2][2][5];

  // Query Turn (street = 1) and River (street = 2) decisions with showdown flag.
  const char* sql = R"SQL(
    SELECT d.street, d.facing_bet, d.hand_bucket, d.action_kind,
           d.gto_fold_pct, d.gto_pass_pct, d.gto_agg_pct,
           EXISTS(
             SELECT 1 FROM hand_results h
             WHERE h.player_id = d.player_id
               AND h.session_id = d.session_id
               AND h.hand_uid = (d.hand_uid % 1000000)
               AND h.went_to_showdown = 1
           ) AS is_sd
    FROM decisions d
    JOIN players p ON p.id = d.player_id
    WHERE p.name = ?1 AND d.street IN (1, 2);
  )SQL";

  sqlite3_stmt* st = nullptr;
  if (sqlite3_prepare_v2(db_, sql, -1, &st, nullptr) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, player_name.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
      const int street = sqlite3_column_int(st, 0);
      const int si = (street == 1) ? 0 : 1;  // 0=Turn, 1=River
      const int fb = std::clamp(sqlite3_column_int(st, 1), 0, 1);
      const int bk = std::clamp(sqlite3_column_int(st, 2), 0, 4);
      const int act = sqlite3_column_int(st, 3);
      const double gf = sqlite3_column_double(st, 4);
      const double gp = sqlite3_column_double(st, 5);
      const double ga = sqlite3_column_double(st, 6);
      const int is_sd = sqlite3_column_int(st, 7);

      const double f = (act == 0) ? 1.0 : 0.0;
      const double p = (act == 1 || act == 2) ? 1.0 : 0.0;
      const double a = (act >= 3) ? 1.0 : 0.0;

      if (si == 0) ++prof.turn_public_n;
      else ++prof.river_public_n;
      ++pub_raw[si][fb].n;
      pub_raw[si][fb].sum_f += f; pub_raw[si][fb].sum_p += p; pub_raw[si][fb].sum_a += a;
      pub_raw[si][fb].sum_gf += gf; pub_raw[si][fb].sum_gp += gp; pub_raw[si][fb].sum_ga += ga;

      if (!showdown_only || is_sd) {
        if (si == 0) ++prof.turn_showdown_n;
        else ++prof.river_showdown_n;
        ++sd_raw[si][fb][bk].n;
        sd_raw[si][fb][bk].sum_f += f; sd_raw[si][fb][bk].sum_p += p; sd_raw[si][fb][bk].sum_a += a;
        sd_raw[si][fb][bk].sum_gf += gf; sd_raw[si][fb][bk].sum_gp += gp; sd_raw[si][fb][bk].sum_ga += ga;
      }
    }
    sqlite3_finalize(st);
  }

  auto shrink = [](const RawAcc& r, double prior_m) {
    BucketTendency t;
    t.opps = r.n;
    if (r.n > 0) {
      const double denom = static_cast<double>(r.n) + prior_m;
      t.fold_shift = std::clamp((r.sum_f - r.sum_gf) / denom, -0.35, 0.35);
      t.pass_shift = std::clamp((r.sum_p - r.sum_gp) / denom, -0.35, 0.35);
      t.agg_shift = std::clamp((r.sum_a - r.sum_ga) / denom, -0.35, 0.35);
    }
    return t;
  };

  for (int si = 0; si < 2; ++si) {
    for (int fb = 0; fb < 2; ++fb) {
      prof.pub[si][fb] = shrink(pub_raw[si][fb], 25.0);
      double wsum = 0.0, mf = 0.0, mp = 0.0, ma = 0.0;
      for (int bk = 0; bk < 5; ++bk) {
        prof.sd_bucket[si][fb][bk] = shrink(sd_raw[si][fb][bk], 15.0);
        const double w = static_cast<double>(prof.sd_bucket[si][fb][bk].opps);
        wsum += w;
        mf += w * prof.sd_bucket[si][fb][bk].fold_shift;
        mp += w * prof.sd_bucket[si][fb][bk].pass_shift;
        ma += w * prof.sd_bucket[si][fb][bk].agg_shift;
      }
      if (wsum > 0.0) {
        mf /= wsum; mp /= wsum; ma /= wsum;
        for (int bk = 0; bk < 5; ++bk) {
          if (prof.sd_bucket[si][fb][bk].opps > 0) {
            prof.sd_bucket[si][fb][bk].fold_shift = std::clamp(prof.sd_bucket[si][fb][bk].fold_shift - mf, -0.30, 0.30);
            prof.sd_bucket[si][fb][bk].pass_shift = std::clamp(prof.sd_bucket[si][fb][bk].pass_shift - mp, -0.30, 0.30);
            prof.sd_bucket[si][fb][bk].agg_shift = std::clamp(prof.sd_bucket[si][fb][bk].agg_shift - ma, -0.30, 0.30);
          }
        }
      }
    }
  }

  auto fmtPct = [](double v) {
    int p = static_cast<int>(std::round(v * 100.0));
    return (p >= 0 ? QString("+%1%").arg(p) : QString("%1%").arg(p));
  };
  prof.summary = QString("Reads (%1 SD · T:%2 R:%3): Turn bet %4 / fold %5 · Riv bet %6 / fold %7")
                     .arg(prof.showdown_hands)
                     .arg(prof.turn_public_n)
                     .arg(prof.river_public_n)
                     .arg(fmtPct(prof.pub[0][0].agg_shift))
                     .arg(fmtPct(prof.pub[0][1].fold_shift))
                     .arg(fmtPct(prof.pub[1][0].agg_shift))
                     .arg(fmtPct(prof.pub[1][1].fold_shift));
  return prof;
}

}  // namespace studio
