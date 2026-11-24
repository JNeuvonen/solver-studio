#include "core/solver_worker.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "solver_engine/cards.hpp"
#include "solver_engine/flop_solver.hpp"
#include "solver_engine/range_parser.hpp"
#include "solver_engine/river_solver.hpp"
#include "solver_engine/turn_solver.hpp"

namespace studio {

namespace {

bool parse_board_n(const std::string& s, int expected_cards, std::vector<solver::Card>& out,
                   std::string& err) {
  std::string clean;
  clean.reserve(s.size());
  for (char c : s) {
    if (c != ' ' && c != ',' && c != '-') clean.push_back(c);
  }
  if (static_cast<int>(clean.size()) != expected_cards * 2) {
    err = "Expected " + std::to_string(expected_cards) + " board cards for " +
          (expected_cards == 3 ? "Flop" : (expected_cards == 4 ? "Turn" : "River")) + ".";
    return false;
  }
  out.resize(static_cast<size_t>(expected_cards));
  uint64_t seen = 0;
  for (int i = 0; i < expected_cards; ++i) {
    std::string tok = clean.substr(static_cast<size_t>(i * 2), 2);
    solver::Card c = 255;
    try {
      c = solver::parse_card(tok);
    } catch (...) {
      err = "Invalid card: " + tok;
      return false;
    }
    uint64_t bit = uint64_t{1} << c;
    if (seen & bit) {
      err = "Duplicate card on board: " + tok;
      return false;
    }
    seen |= bit;
    out[static_cast<size_t>(i)] = c;
  }
  return true;
}

// Forward-propagates hero reaches across every Action node in a street GameTree.
std::vector<float> compute_hero_reaches(const solver::GameTree& tree, int n,
                                        std::span<const float> oop_init,
                                        std::span<const float> ip_init,
                                        std::span<const float> avg_strat) {
  const size_t num_anodes = tree.action_nodes.size();
  std::vector<float> hero_reach(num_anodes * static_cast<size_t>(n), 0.0f);

  std::vector<std::vector<float>> node_r0(tree.nodes.size());
  std::vector<std::vector<float>> node_r1(tree.nodes.size());
  node_r0[0].assign(oop_init.begin(), oop_init.end());
  node_r1[0].assign(ip_init.begin(), ip_init.end());

  for (size_t nid = 0; nid < tree.nodes.size(); ++nid) {
    const auto& node = tree.nodes[nid];
    if (node.type != solver::NodeType::Action) continue;
    const int32_t aid = node.action_node_id;
    const auto& actor_r = (node.player == 0) ? node_r0[nid] : node_r1[nid];
    std::copy(actor_r.begin(), actor_r.end(),
              hero_reach.begin() + static_cast<size_t>(aid) * static_cast<size_t>(n));

    const int32_t edge_off = tree.node_edge_offset[static_cast<size_t>(aid)];
    for (int a = 0; a < node.num_actions; ++a) {
      const int32_t child = tree.actions[static_cast<size_t>(node.action_offset + a)].child;
      if (child < 0 || tree.nodes[static_cast<size_t>(child)].type != solver::NodeType::Action)
        continue;
      const float* sp = avg_strat.data() + static_cast<size_t>(edge_off + a) * static_cast<size_t>(n);
      node_r0[static_cast<size_t>(child)] = node_r0[nid];
      node_r1[static_cast<size_t>(child)] = node_r1[nid];
      auto& dst = (node.player == 0) ? node_r0[static_cast<size_t>(child)]
                                     : node_r1[static_cast<size_t>(child)];
      for (int i = 0; i < n; ++i) dst[static_cast<size_t>(i)] *= sp[i];
    }
  }
  return hero_reach;
}

solver::BetTreeConfig make_bet_cfg(float pot, float stack, const std::vector<float>& oop_bets,
                                   const std::vector<float>& ip_bets,
                                   const std::vector<float>& raises, const SolveRequest& req) {
  solver::BetTreeConfig cfg;
  cfg.initial_pot = pot;
  cfg.effective_stack = stack;
  cfg.oop_bet_sizes = oop_bets.empty() ? std::vector<float>{0.5f, 1.0f} : oop_bets;
  cfg.ip_bet_sizes = ip_bets.empty() ? std::vector<float>{0.5f, 1.0f} : ip_bets;
  cfg.oop_raise_sizes = raises;
  cfg.ip_raise_sizes = raises;
  cfg.allin_threshold = req.allin_threshold;
  cfg.add_allin = req.add_allin;
  cfg.max_raises = req.max_raises;
  cfg.rake_rate = req.rake_rate;
  cfg.rake_cap = req.rake_cap;
  return cfg;
}

// Fast flop made-hand classifier for PLO4/NLHE (so PLO4 Flop Browser has clean Made Hand categories).
solver::SemanticTable classify_flop_hands(const std::array<solver::Card, 3>& board, int k,
                                          const std::vector<uint32_t>& combo_cards) {
  solver::SemanticTable sem;
  sem.k = k;
  sem.num_combos = static_cast<int>(combo_cards.size());
  sem.made.assign(combo_cards.size(), solver::MadeBucket::HighCard);
  sem.draw.assign(combo_cards.size(), solver::DrawBucket::NoDraw);
  sem.blockers.assign(combo_cards.size(), solver::kBlockNone);

  std::array<int, 3> br = {solver::card_rank(board[0]), solver::card_rank(board[1]),
                           solver::card_rank(board[2])};
  std::array<int, 3> bs = {solver::card_suit(board[0]), solver::card_suit(board[1]),
                           solver::card_suit(board[2])};
  std::sort(br.begin(), br.end(), std::greater<int>());
  const int top_r = br[0];
  const bool board_mono = (bs[0] == bs[1] && bs[1] == bs[2]);
  const int mono_suit = board_mono ? bs[0] : -1;

  for (size_t i = 0; i < combo_cards.size(); ++i) {
    uint32_t pk = combo_cards[i];
    std::array<int, 4> hr{};
    std::array<int, 4> hs{};
    for (int j = 0; j < k; ++j) {
      solver::Card c = static_cast<solver::Card>((pk >> (j * 8)) & 0xFF);
      hr[static_cast<size_t>(j)] = solver::card_rank(c);
      hs[static_cast<size_t>(j)] = solver::card_suit(c);
    }

    int board_matches = 0;
    bool has_top_match = false;
    bool has_set = false;
    bool has_overpair = false;
    bool has_flush = false;
    int suit_cnt[4] = {0, 0, 0, 0};
    bool has_ace_of_suit[4] = {false, false, false, false};
    for (int j = 0; j < k; ++j) {
      suit_cnt[hs[static_cast<size_t>(j)]]++;
      if (hr[static_cast<size_t>(j)] == 12) has_ace_of_suit[hs[static_cast<size_t>(j)]] = true;
    }
    if (board_mono && suit_cnt[mono_suit] >= 2) has_flush = true;

    // Detect two-tone flop flush draws (Nut FD vs Non-Nut FD)
    int bsuit_cnt[4] = {0, 0, 0, 0};
    for (int b = 0; b < 3; ++b) bsuit_cnt[bs[static_cast<size_t>(b)]]++;
    int fd_suit = -1;
    for (int s = 0; s < 4; ++s) {
      if (bsuit_cnt[s] == 2) fd_suit = s;
    }
    if (fd_suit >= 0 && suit_cnt[fd_suit] >= 2) {
      // Check if Ace of fd_suit is on board (then King is nut FD)
      bool ace_on_board = false;
      bool king_in_hand = false;
      for (int b = 0; b < 3; ++b) {
        if (solver::card_suit(board[static_cast<size_t>(b)]) == fd_suit &&
            solver::card_rank(board[static_cast<size_t>(b)]) == 12) {
          ace_on_board = true;
        }
      }
      for (int j = 0; j < k; ++j) {
        if (hs[static_cast<size_t>(j)] == fd_suit && hr[static_cast<size_t>(j)] == 11) {
          king_in_hand = true;
        }
      }
      bool is_nut_fd = has_ace_of_suit[fd_suit] || (ace_on_board && king_in_hand);
      sem.draw[i] = is_nut_fd ? solver::DrawBucket::NutFD : solver::DrawBucket::NonNutFD;
    } else if (k == 4) {
      // Quick wrap/OESD heuristic on flop for PLO4
      uint16_t rmask = 0;
      for (int b = 0; b < 3; ++b) rmask |= uint16_t{1} << br[static_cast<size_t>(b)];
      for (int j = 0; j < 4; ++j) rmask |= uint16_t{1} << hr[static_cast<size_t>(j)];
      int max_run = 0, cur_run = 0;
      for (int r = 0; r < 13; ++r) {
        if (rmask & (uint16_t{1} << r)) {
          ++cur_run;
          max_run = std::max(max_run, cur_run);
        } else {
          cur_run = 0;
        }
      }
      if (max_run >= 4) sem.draw[i] = solver::DrawBucket::OESD_Wrap8;
    }

    for (int j = 0; j < k; ++j) {
      for (int b = 0; b < 3; ++b) {
        if (hr[static_cast<size_t>(j)] == br[static_cast<size_t>(b)]) {
          ++board_matches;
          if (br[static_cast<size_t>(b)] == top_r) has_top_match = true;
        }
      }
      for (int j2 = j + 1; j2 < k; ++j2) {
        if (hr[static_cast<size_t>(j)] == hr[static_cast<size_t>(j2)]) {
          int pr = hr[static_cast<size_t>(j)];
          if (pr == br[0] || pr == br[1] || pr == br[2]) has_set = true;
          else if (pr > top_r) has_overpair = true;
        }
      }
    }

    if (has_flush) sem.made[i] = solver::MadeBucket::Flush;
    else if (has_set) sem.made[i] = solver::MadeBucket::Set;
    else if (board_matches >= 2) sem.made[i] = solver::MadeBucket::TwoPair;
    else if (has_overpair) sem.made[i] = solver::MadeBucket::Overpair;
    else if (has_top_match) sem.made[i] = solver::MadeBucket::TopPair;
    else if (board_matches == 1) sem.made[i] = solver::MadeBucket::LowPair;
    else sem.made[i] = solver::MadeBucket::HighCard;
  }
  return sem;
}

}  // namespace

SolverWorker::SolverWorker(QObject* parent) : QObject(parent) {}

void SolverWorker::runSolve(const SolveRequest& req) {
  cancel_requested_.store(false, std::memory_order_relaxed);
  const uint64_t gen = ++generation_;
  auto t0 = std::chrono::steady_clock::now();

  const int expected_cards = (req.start_street == 0) ? 3 : (req.start_street == 1 ? 4 : 5);
  std::vector<solver::Card> board_vec;
  std::string err;
  if (!parse_board_n(req.board_str, expected_cards, board_vec, err)) {
    emit solveFailed(QString::fromStdString(err));
    return;
  }

  std::vector<float> oop_52;
  std::vector<float> ip_52;
  try {
    oop_52 = req.is_plo4 ? solver::parse_plo4_range(req.oop_range_str)
                         : solver::parse_nlhe_range(req.oop_range_str);
    ip_52 = req.is_plo4 ? solver::parse_plo4_range(req.ip_range_str)
                        : solver::parse_nlhe_range(req.ip_range_str);
  } catch (const std::exception& e) {
    emit solveFailed(QString("Range syntax error: %1").arg(e.what()));
    return;
  }

  const int k = req.is_plo4 ? 4 : 2;

  // ===========================================================================
  // STREET 0: FLOP (3 cards) — GPU Exact 3-Street NLHE or Depth-2 PLO4
  // ===========================================================================
  if (req.start_street == 0) {
#ifndef SOLVER_HAS_CUDA
    emit solveFailed("Flop solving requires CUDA GPU backend.");
    return;
#else
    std::array<solver::Card, 3> flop_board = {board_vec[0], board_vec[1], board_vec[2]};
    solver::CardMask fm = solver::card_bit(flop_board[0]) | solver::card_bit(flop_board[1]) |
                          solver::card_bit(flop_board[2]);
    std::array<solver::Card, solver::kFlopRemaining> floc_to_card{};
    int fl = 0;
    for (solver::Card c = 0; c < solver::kDeckSize; ++c) {
      if (!(fm & solver::card_bit(c))) floc_to_card[static_cast<size_t>(fl++)] = c;
    }

    const int full_n = req.is_plo4 ? solver::kNumPlo4FlopCombos : solver::kNumNlheFlopCombos;
    std::vector<float> oop_flop_full(static_cast<size_t>(full_n), 0.0f);
    std::vector<float> ip_flop_full(static_cast<size_t>(full_n), 0.0f);
    std::vector<uint32_t> active_cards;
    std::vector<float> oop_active;
    std::vector<float> ip_active;

    if (!req.is_plo4) {
      for (int c1 = 1; c1 < 49; ++c1) {
        for (int c0 = 0; c0 < c1; ++c0) {
          int32_t fi = solver::colex2(c0, c1);
          solver::Card g0 = floc_to_card[static_cast<size_t>(c0)];
          solver::Card g1 = floc_to_card[static_cast<size_t>(c1)];
          int32_t gi = solver::colex2(g0, g1);
          float wo = oop_52[static_cast<size_t>(gi)];
          float wi = ip_52[static_cast<size_t>(gi)];
          oop_flop_full[static_cast<size_t>(fi)] = wo;
          ip_flop_full[static_cast<size_t>(fi)] = wi;
          if (wo > 0.0f || wi > 0.0f) {
            active_cards.push_back(static_cast<uint32_t>(g0) | (static_cast<uint32_t>(g1) << 8));
            oop_active.push_back(wo);
            ip_active.push_back(wi);
          }
        }
      }
    } else {
      for (int c3 = 3; c3 < 49; ++c3) {
        solver::Card g3 = floc_to_card[static_cast<size_t>(c3)];
        for (int c2 = 2; c2 < c3; ++c2) {
          solver::Card g2 = floc_to_card[static_cast<size_t>(c2)];
          for (int c1 = 1; c1 < c2; ++c1) {
            solver::Card g1 = floc_to_card[static_cast<size_t>(c1)];
            for (int c0 = 0; c0 < c1; ++c0) {
              solver::Card g0 = floc_to_card[static_cast<size_t>(c0)];
              int32_t fi = solver::colex4(c0, c1, c2, c3);
              int32_t gi = solver::colex4(g0, g1, g2, g3);
              float wo = oop_52[static_cast<size_t>(gi)];
              float wi = ip_52[static_cast<size_t>(gi)];
              oop_flop_full[static_cast<size_t>(fi)] = wo;
              ip_flop_full[static_cast<size_t>(fi)] = wi;
              if (wo > 0.0f || wi > 0.0f) {
                active_cards.push_back(static_cast<uint32_t>(g0) |
                                       (static_cast<uint32_t>(g1) << 8) |
                                       (static_cast<uint32_t>(g2) << 16) |
                                       (static_cast<uint32_t>(g3) << 24));
                oop_active.push_back(wo);
                ip_active.push_back(wi);
              }
            }
          }
        }
      }
    }

    if (active_cards.empty()) {
      emit solveFailed("Empty active range on this flop.");
      return;
    }

    solver::FlopTreeConfig fcfg;
    fcfg.flop_cfg = make_bet_cfg(req.pot, req.stack, req.oop_flop_bets, req.ip_flop_bets,
                                 req.flop_raises, req);
    fcfg.turn_cfg = make_bet_cfg(req.pot, req.stack, req.oop_turn_bets, req.ip_turn_bets,
                                 req.turn_raises, req);
    fcfg.river_cfg = make_bet_cfg(req.pot, req.stack, req.oop_bet_sizes, req.ip_bet_sizes,
                                  req.raise_sizes, req);
    // Keep multi-street tree memory bounded for interactive Flop solves.
    fcfg.flop_cfg.max_raises = std::min(fcfg.flop_cfg.max_raises, 2);
    fcfg.turn_cfg.max_raises = 1;
    fcfg.river_cfg.max_raises = 1;
    fcfg.turn_cfg.add_allin = false;
    fcfg.river_cfg.add_allin = false;
    if (fcfg.turn_cfg.oop_bet_sizes.size() > 1) fcfg.turn_cfg.oop_bet_sizes.resize(1);
    if (fcfg.turn_cfg.ip_bet_sizes.size() > 1) fcfg.turn_cfg.ip_bet_sizes.resize(1);
    if (fcfg.river_cfg.oop_bet_sizes.size() > 1) fcfg.river_cfg.oop_bet_sizes.resize(1);
    if (fcfg.river_cfg.ip_bet_sizes.size() > 1) fcfg.river_cfg.ip_bet_sizes.resize(1);

    solver::GameTree flop_tree = solver::GameTree::build_river(fcfg.flop_cfg);
    solver::SemanticTable sem = classify_flop_hands(flop_board, k, active_cards);

    try {
    if (!req.is_plo4) {
      solver::CudaNlheFlopSolver gpu(fcfg, flop_board, oop_flop_full, ip_flop_full);
      const int max_it = std::min(req.target_iterations, 200);
      const int chunk = std::max(25, max_it / 4);
      int done = 0;
      while (done < max_it && !cancel_requested_.load(std::memory_order_relaxed)) {
        int step_n = std::min(chunk, max_it - done);
        gpu.step(step_n);
        gpu.sync();
        done += step_n;

        auto avg = gpu.get_flop_average_strategy();
        auto exp = gpu.compute_exploitability();
        bool is_last = (done >= max_it || exp.exploitability_pct <= req.target_exploitability_pct);

        auto snap = std::make_shared<SolveSnapshot>();
        snap->generation = gen;
        snap->is_plo4 = false;
        snap->start_street = 0;
        snap->k = 2;
        snap->converged = is_last;
        snap->has_exact_combo_evs = false;
        snap->iteration = done;
        snap->target_iterations = max_it;
        snap->elapsed_ms = std::chrono::duration<double, std::milli>(
                               std::chrono::steady_clock::now() - t0)
                               .count();
        snap->exploitability_pct = exp.exploitability_pct;
        snap->oop_ev = exp.oop_br_ev;
        snap->ip_ev = exp.ip_br_ev;
        snap->vram_bytes = gpu.vram_bytes();
        snap->active_combos = static_cast<int>(active_cards.size());
        snap->total_combos = full_n;
        snap->canonical_runouts = gpu.num_canonical_turns();
        snap->board_str = req.board_str;
        snap->tree = flop_tree;
        snap->combo_cards = active_cards;
        snap->semantic = sem;
        snap->avg_strategy = avg;
        snap->hero_reach =
            compute_hero_reaches(flop_tree, snap->active_combos, oop_active, ip_active, avg);
        snap->node_ev.assign(flop_tree.action_nodes.size() * static_cast<size_t>(snap->active_combos),
                             0.0f);
        snap->action_ev.assign(
            static_cast<size_t>(flop_tree.total_action_edges) * static_cast<size_t>(snap->active_combos),
            0.0f);
        emit snapshotReady(std::move(snap));
        if (is_last) break;
      }
    } else {
      solver::CudaPlo4Depth2FlopSolver gpu(fcfg.flop_cfg, fcfg.turn_cfg, flop_board, oop_flop_full,
                                           ip_flop_full);
      const int max_it = std::min(req.target_iterations, 150);
      const int chunk = std::max(25, max_it / 3);
      int done = 0;
      while (done < max_it && !cancel_requested_.load(std::memory_order_relaxed)) {
        int step_n = std::min(chunk, max_it - done);
        gpu.step(step_n);
        gpu.sync();
        done += step_n;

        auto avg = gpu.get_flop_average_strategy();
        bool is_last = (done >= max_it);

        auto snap = std::make_shared<SolveSnapshot>();
        snap->generation = gen;
        snap->is_plo4 = true;
        snap->start_street = 0;
        snap->k = 4;
        snap->converged = is_last;
        snap->has_exact_combo_evs = false;
        snap->iteration = done;
        snap->target_iterations = max_it;
        snap->elapsed_ms = std::chrono::duration<double, std::milli>(
                               std::chrono::steady_clock::now() - t0)
                               .count();
        snap->exploitability_pct = 0.0;
        snap->vram_bytes = gpu.vram_bytes();
        snap->active_combos = static_cast<int>(active_cards.size());
        snap->total_combos = full_n;
        snap->canonical_runouts = gpu.num_canonical_turns();
        snap->board_str = req.board_str;
        snap->tree = flop_tree;
        snap->combo_cards = active_cards;
        snap->semantic = sem;
        snap->avg_strategy = avg;
        snap->hero_reach =
            compute_hero_reaches(flop_tree, snap->active_combos, oop_active, ip_active, avg);
        snap->node_ev.assign(flop_tree.action_nodes.size() * static_cast<size_t>(snap->active_combos),
                             0.0f);
        snap->action_ev.assign(
            static_cast<size_t>(flop_tree.total_action_edges) * static_cast<size_t>(snap->active_combos),
            0.0f);
        emit snapshotReady(std::move(snap));
        if (is_last) break;
      }
    }
    } catch (const std::exception& e) {
      emit solveFailed(QString("Flop GPU solve error: %1").arg(e.what()));
    }
    return;
#endif
  }

  // ===========================================================================
  // STREET 1: TURN (4 cards) — GPU Exact Turn + 48 Rivers (NLHE & PLO4)
  // ===========================================================================
  if (req.start_street == 1) {
#ifndef SOLVER_HAS_CUDA
    emit solveFailed("Turn solving requires CUDA GPU backend.");
    return;
#else
    std::array<solver::Card, 4> turn_board = {board_vec[0], board_vec[1], board_vec[2],
                                              board_vec[3]};
    auto bd_full = solver::TurnBoardData::build(turn_board, k);
    auto oop_t_full = solver::project_range_to_turn(oop_52, turn_board, k, bd_full.local_to_card);
    auto ip_t_full = solver::project_range_to_turn(ip_52, turn_board, k, bd_full.local_to_card);
    std::vector<float> oop_t, ip_t;
    auto bd = solver::TurnBoardData::build_compacted(turn_board, k, oop_t_full, ip_t_full, oop_t,
                                                     ip_t);
    if (bd.num_turn_combos == 0) {
      emit solveFailed("Empty active range on this turn.");
      return;
    }

    std::vector<uint32_t> active_cards(static_cast<size_t>(bd.num_turn_combos), 0);
    for (int i = 0; i < bd.num_turn_combos; ++i) {
      uint32_t lpk = bd.turn_packed[static_cast<size_t>(i)];
      uint32_t gpk = 0;
      for (int j = 0; j < k; ++j) {
        uint8_t lc = (lpk >> (j * 8)) & 0xFF;
        gpk |= static_cast<uint32_t>(bd.local_to_card[lc]) << (j * 8);
      }
      active_cards[static_cast<size_t>(i)] = gpk;
    }

    solver::TurnTreeConfig tcfg;
    tcfg.turn_cfg = make_bet_cfg(req.pot, req.stack, req.oop_turn_bets, req.ip_turn_bets,
                                 req.turn_raises, req);
    tcfg.river_cfg = make_bet_cfg(req.pot, req.stack, req.oop_bet_sizes, req.ip_bet_sizes,
                                  req.raise_sizes, req);
    if (tcfg.river_cfg.oop_bet_sizes.size() > 2) tcfg.river_cfg.oop_bet_sizes.resize(2);
    if (tcfg.river_cfg.ip_bet_sizes.size() > 2) tcfg.river_cfg.ip_bet_sizes.resize(2);

    solver::GameTree turn_tree = solver::GameTree::build_river(tcfg.turn_cfg);
    solver::SemanticTable sem =
        solver::SemanticTable::build_turn(turn_board, k, bd.local_to_card, bd.turn_packed);

    try {
    solver::CudaTurnSolver gpu(tcfg, bd, oop_t, ip_t);
    const int max_it = std::min(req.target_iterations, 200);
    const int chunk = std::max(25, max_it / 4);
    int done = 0;
    while (done < max_it && !cancel_requested_.load(std::memory_order_relaxed)) {
      int step_n = std::min(chunk, max_it - done);
      gpu.step(step_n);
      gpu.sync();
      done += step_n;

      auto avg = gpu.get_turn_average_strategy();
      auto exp = gpu.compute_exploitability();
      bool is_last = (done >= max_it || exp.exploitability_pct <= req.target_exploitability_pct);

      auto snap = std::make_shared<SolveSnapshot>();
      snap->generation = gen;
      snap->is_plo4 = req.is_plo4;
      snap->start_street = 1;
      snap->k = k;
      snap->converged = is_last;
      snap->has_exact_combo_evs = false;
      snap->iteration = done;
      snap->target_iterations = max_it;
      snap->elapsed_ms = std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - t0)
                             .count();
      snap->exploitability_pct = exp.exploitability_pct;
      snap->oop_ev = exp.oop_br_ev;
      snap->ip_ev = exp.ip_br_ev;
      snap->vram_bytes = gpu.vram_bytes();
      snap->active_combos = bd.num_turn_combos;
      snap->total_combos = bd_full.num_turn_combos;
      snap->canonical_runouts = gpu.num_canonical_rivers();
      snap->board_str = req.board_str;
      snap->tree = turn_tree;
      snap->combo_cards = active_cards;
      snap->semantic = sem;
      snap->avg_strategy = avg;
      snap->hero_reach = compute_hero_reaches(turn_tree, bd.num_turn_combos, oop_t, ip_t, avg);
      snap->node_ev.assign(turn_tree.action_nodes.size() * static_cast<size_t>(bd.num_turn_combos),
                           0.0f);
      snap->action_ev.assign(
          static_cast<size_t>(turn_tree.total_action_edges) * static_cast<size_t>(bd.num_turn_combos),
          0.0f);
      emit snapshotReady(std::move(snap));
      if (is_last) break;
    }
    } catch (const std::exception& e) {
      emit solveFailed(QString("Turn GPU solve error: %1").arg(e.what()));
    }
    return;
#endif
  }

  // ===========================================================================
  // STREET 2: RIVER (5 cards) — Exact CPU (NLHE) / GPU (PLO4)
  // ===========================================================================
  std::array<solver::Card, 5> board = {board_vec[0], board_vec[1], board_vec[2], board_vec[3],
                                       board_vec[4]};
  solver::RiverBoardTable board_table = solver::RiverBoardTable::build(board);
  solver::SortedRiverHands full_hands =
      req.is_plo4 ? solver::build_plo4_river_hands(board_table)
                  : solver::build_nlhe_river_hands(board_table);

  std::vector<float> oop_full = solver::project_range_to_river(
      oop_52, board, k, full_hands.sorted_to_combo, board_table.local_to_card);
  std::vector<float> ip_full = solver::project_range_to_river(
      ip_52, board, k, full_hands.sorted_to_combo, board_table.local_to_card);

  solver::CompactedRiverSpot compacted =
      solver::compact_river_hands(full_hands, oop_full, ip_full);
  const solver::SortedRiverHands& active_hands = compacted.hands;
  const std::vector<float>& oop_active = compacted.oop_compact;
  const std::vector<float>& ip_active = compacted.ip_compact;

  if (active_hands.num_combos == 0) {
    emit solveFailed("Empty active range on this river.");
    return;
  }

  std::vector<uint32_t> active_cards(static_cast<size_t>(active_hands.num_combos), 0);
  for (int i = 0; i < active_hands.num_combos; ++i) {
    uint32_t lpk = active_hands.sorted_packed[static_cast<size_t>(i)];
    uint32_t gpk = 0;
    for (int j = 0; j < k; ++j) {
      uint8_t lc = (lpk >> (j * 8)) & 0xFF;
      gpk |= static_cast<uint32_t>(board_table.local_to_card[lc]) << (j * 8);
    }
    active_cards[static_cast<size_t>(i)] = gpk;
  }

  solver::BetTreeConfig cfg = make_bet_cfg(req.pot, req.stack, req.oop_bet_sizes, req.ip_bet_sizes,
                                           req.raise_sizes, req);
  solver::GameTree tree = solver::GameTree::build_river(cfg);
  solver::SemanticTable sem = solver::SemanticTable::build_river(board_table, active_hands);

  // Optional River Node-Lock on a selected Made-Hand category or NLHE 13x13 cell.
  bool has_lock = (req.lock_action_node_id >= 0 &&
                   req.lock_action_node_id < static_cast<int32_t>(tree.action_nodes.size()) &&
                   req.lock_action_index >= 0);
  solver::NodeLock lock;
  if (has_lock) {
    const int32_t tnode = tree.action_nodes[static_cast<size_t>(req.lock_action_node_id)];
    const int na = tree.nodes[static_cast<size_t>(tnode)].num_actions;
    if (req.lock_action_index < na) {
      lock.action_node_id = req.lock_action_node_id;
      lock.is_locked.assign(static_cast<size_t>(active_hands.num_combos), 0);
      lock.fixed_strat.assign(static_cast<size_t>(na) * static_cast<size_t>(active_hands.num_combos),
                              0.0f);
      int locked_cnt = 0;
      for (int c = 0; c < active_hands.num_combos; ++c) {
        bool match = false;
        if (req.lock_made_bucket >= 0) {
          match = (static_cast<int>(sem.made[static_cast<size_t>(c)]) == req.lock_made_bucket);
        } else if (!req.is_plo4 && req.lock_nlhe_row >= 0 && req.lock_nlhe_col >= 0) {
          uint32_t pk = active_cards[static_cast<size_t>(c)];
          solver::Card c0 = static_cast<solver::Card>(pk & 0xFF);
          solver::Card c1 = static_cast<solver::Card>((pk >> 8) & 0xFF);
          int r0 = 12 - solver::card_rank(c0);
          int r1 = 12 - solver::card_rank(c1);
          bool suited = (solver::card_suit(c0) == solver::card_suit(c1));
          int hi = std::min(r0, r1);
          int lo = std::max(r0, r1);
          int row = suited ? hi : lo;
          int col = suited ? lo : hi;
          match = (row == req.lock_nlhe_row && col == req.lock_nlhe_col);
        }
        if (match) {
          lock.is_locked[static_cast<size_t>(c)] = 1;
          lock.fixed_strat[static_cast<size_t>(req.lock_action_index) *
                               static_cast<size_t>(active_hands.num_combos) +
                           static_cast<size_t>(c)] = 1.0f;
          ++locked_cnt;
        }
      }
      if (locked_cnt == 0) has_lock = false;
    } else {
      has_lock = false;
    }
  }

  auto emit_snapshot = [&](const std::vector<float>& avg_strat, int iter, bool converged,
                           size_t vram_bytes) {
    auto snap = std::make_shared<SolveSnapshot>();
    snap->generation = gen;
    snap->is_plo4 = req.is_plo4;
    snap->start_street = 2;
    snap->k = k;
    snap->converged = converged;
    snap->has_exact_combo_evs = true;
    snap->is_node_locked = has_lock;
    snap->iteration = iter;
    snap->target_iterations = req.target_iterations;
    snap->elapsed_ms = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - t0)
                           .count();
    snap->vram_bytes = vram_bytes;
    snap->active_combos = active_hands.num_combos;
    snap->total_combos = full_hands.num_combos;
    snap->board_str = req.board_str;
    snap->tree = tree;
    snap->river_board_table = board_table;
    snap->river_hands = active_hands;
    snap->combo_cards = active_cards;
    snap->semantic = sem;
    snap->avg_strategy = avg_strat;

    solver::ExploitabilityResult exp =
        solver::compute_river_exploitability(tree, active_hands, oop_active, ip_active, avg_strat);
    solver::RiverActionEvResult evs =
        solver::compute_river_action_evs(tree, active_hands, oop_active, ip_active, avg_strat);

    // For raked games, BR_OOP + BR_IP < pot because the house collects rake at showdown.
    // Compute exact current OOP strategy EV from root node_ev to keep exploitability >= 0.
    if (req.rake_rate > 1e-6f && !evs.node_ev.empty()) {
      double oop_reach_sum = 0.0;
      double oop_ev_sum = 0.0;
      for (int i = 0; i < active_hands.num_combos; ++i) {
        oop_reach_sum += oop_active[static_cast<size_t>(i)];
        oop_ev_sum += static_cast<double>(oop_active[static_cast<size_t>(i)]) *
                      static_cast<double>(evs.node_ev[static_cast<size_t>(i)]);
      }
      const double cur_oop_ev = oop_reach_sum > 1e-12 ? (oop_ev_sum / oop_reach_sum) : 0.0;
      // Approximate symmetric Nash gap using BR_OOP - cur_oop_ev when raked.
      const double gap = std::max(0.0, exp.oop_br_ev - cur_oop_ev);
      snap->exploitability_pct = (req.pot > 1e-6f) ? (100.0 * gap / static_cast<double>(req.pot)) : 0.0;
    } else {
      snap->exploitability_pct = std::max(0.0, exp.exploitability_pct);
    }
    snap->oop_ev = exp.oop_br_ev;
    snap->ip_ev = exp.ip_br_ev;

    snap->action_ev = std::move(evs.action_ev);
    snap->node_ev = std::move(evs.node_ev);
    snap->hero_reach = std::move(evs.hero_reach);

    const double ret_exp = snap->exploitability_pct;
    emit snapshotReady(std::move(snap));
    return ret_exp;
  };

#ifdef SOLVER_HAS_CUDA
  if (req.is_plo4 && active_hands.num_combos > 2000) {
    solver::CudaRiverSolver gpu_solver(tree, active_hands, oop_active, ip_active);
    if (has_lock) gpu_solver.set_node_lock(lock);
    const int chunk = std::max(50, req.target_iterations / 4);
    int done = 0;
    while (done < req.target_iterations && !cancel_requested_.load(std::memory_order_relaxed)) {
      const int step_n = std::min(chunk, req.target_iterations - done);
      gpu_solver.step(step_n);
      gpu_solver.sync();
      done += step_n;

      auto avg = gpu_solver.get_average_strategy();
      bool is_last = (done >= req.target_iterations);
      double exp_pct = emit_snapshot(avg, done, is_last, gpu_solver.vram_bytes());
      if (!has_lock && req.rake_rate <= 1e-6f && exp_pct <= req.target_exploitability_pct) {
        if (!is_last) emit_snapshot(avg, done, true, gpu_solver.vram_bytes());
        break;
      }
    }
    return;
  }
#endif

  solver::CpuRiverSolver cpu_solver(tree, active_hands, oop_active, ip_active);
  if (has_lock) cpu_solver.set_node_lock(lock);
  const int chunk = std::max(100, req.target_iterations / 2);
  int done = 0;
  while (done < req.target_iterations && !cancel_requested_.load(std::memory_order_relaxed)) {
    const int step_n = std::min(chunk, req.target_iterations - done);
    cpu_solver.step(step_n);
    done += step_n;

    auto avg = cpu_solver.get_average_strategy();
    bool is_last = (done >= req.target_iterations);
    double exp_pct = emit_snapshot(avg, done, is_last, 0);
    if (!has_lock && req.rake_rate <= 1e-6f && exp_pct <= req.target_exploitability_pct) {
      if (!is_last) emit_snapshot(avg, done, true, 0);
      break;
    }
  }
}

}  // namespace studio
