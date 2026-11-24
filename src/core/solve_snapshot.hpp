#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "solver_engine/cards.hpp"
#include "solver_engine/game_tree.hpp"
#include "solver_engine/hand_eval.hpp"
#include "solver_engine/semantic_query.hpp"

namespace studio {

struct SolveRequest {
  bool is_plo4 = false;
  int start_street = 2;  // 0 = Flop (3 cards), 1 = Turn (4 cards), 2 = River (5 cards)
  std::string board_str = "KsQd7s4c2d";
  std::string oop_range_str = "AA-77, AKs-ATs, KQs-KTs, QJs, JTs, AKo-AJo, KQo";
  std::string ip_range_str = "QQ-66, AQs-A9s, KQs-KTs, QJs-QTs, JTs, T9s, 98s, AQo-AJo, KQo";
  float pot = 80.0f;
  float stack = 140.0f;
  std::vector<float> oop_flop_bets = {0.33f, 0.75f};
  std::vector<float> oop_turn_bets = {0.50f, 1.0f};
  std::vector<float> oop_bet_sizes = {0.33f, 0.75f, 1.0f};
  std::vector<float> ip_flop_bets = {0.33f, 0.75f};
  std::vector<float> ip_turn_bets = {0.50f, 1.0f};
  std::vector<float> ip_bet_sizes = {0.33f, 0.75f, 1.0f};
  std::vector<float> flop_raises = {0.75f};
  std::vector<float> turn_raises = {0.75f};
  std::vector<float> raise_sizes = {0.75f};
  float rake_rate = 0.0f;
  float rake_cap = 0.0f;
  float allin_threshold = 0.67f;
  bool add_allin = true;
  int max_raises = 3;
  int target_iterations = 400;
  float target_exploitability_pct = 0.04f;

  // Optional River Node-Lock specification (semantic made-hand bucket or NLHE 13x13 cell).
  int32_t lock_action_node_id = -1;
  int lock_made_bucket = -1;
  int lock_nlhe_row = -1;
  int lock_nlhe_col = -1;
  int lock_action_index = -1;
};

struct ActionSummary {
  std::string label;
  solver::ActionInfo::Kind kind = solver::ActionInfo::Kind::Check;
  float amount = 0.0f;
  int32_t child_node_id = -1;
  float range_freq = 0.0f;
  double weighted_combos = 0.0;
  float avg_ev = 0.0f;
  std::array<uint8_t, 3> rgb{128, 128, 128};
};

// Aggregated cell for the iconic 13x13 NLHE matrix (row 0 = A .. row 12 = 2).
// Upper-right (col > row) = suited, diagonal = pairs, lower-left (col < row) = offsuit.
struct NlheGridCell {
  int combo_count = 0;
  double reach_sum = 0.0;
  double max_possible_combos = 1.0;  // 4 suited, 6 pair, 12 offsuit
  std::array<float, 8> action_freq{};
  float avg_ev = 0.0f;
};

// Aggregated row for the PLO4 / NLHE Made-Hand Category Breakdown (Vision / GTO Wizard style).
struct CategoryRow {
  int made_bucket = 0;
  std::string name;
  int combo_count = 0;
  double reach_sum = 0.0;
  double range_share = 0.0;  // Fraction of total range reach
  std::array<float, 8> action_freq{};
  float avg_ev = 0.0f;
};

// Immutable snapshot handed off from SolverWorker -> UI thread.
struct SolveSnapshot {
  uint64_t generation = 0;
  bool is_plo4 = false;
  int start_street = 2;  // 0 = Flop, 1 = Turn, 2 = River
  int k = 2;             // 2 for NLHE, 4 for PLO4
  bool converged = false;
  bool has_exact_combo_evs = false;
  bool is_node_locked = false;
  int iteration = 0;
  int target_iterations = 0;
  double elapsed_ms = 0.0;
  double exploitability_pct = 0.0;
  double oop_ev = 0.0;
  double ip_ev = 0.0;
  size_t vram_bytes = 0;
  int active_combos = 0;
  int total_combos = 0;
  int canonical_runouts = 0;

  std::string board_str;
  solver::GameTree tree;
  solver::RiverBoardTable river_board_table;
  solver::SortedRiverHands river_hands;
  // Packed actual 52-card IDs: c0 | (c1 << 8) | (c2 << 16) | (c3 << 24) for each active combo.
  std::vector<uint32_t> combo_cards;
  solver::SemanticTable semantic;

  std::vector<float> avg_strategy;  // [total_action_edges * active_combos]
  std::vector<float> action_ev;     // [total_action_edges * active_combos]
  std::vector<float> node_ev;       // [num_action_nodes * active_combos]
  std::vector<float> hero_reach;    // [num_action_nodes * active_combos]
};

// Per-node view derived from SolveSnapshot in < 1 ms.
struct NodeViewData {
  int32_t tree_node_id = 0;
  int32_t action_node_id = 0;
  int acting_player = 0;  // 0 = OOP, 1 = IP
  float pot = 0.0f;
  float eff_stack = 0.0f;
  int num_actions = 0;
  double total_reach = 0.0;
  float min_ev = 0.0f;
  float max_ev = 100.0f;

  std::vector<ActionSummary> actions;
  std::array<std::array<NlheGridCell, 13>, 13> nlhe_grid{};
  std::vector<CategoryRow> categories;

  // Pointer back to parent snapshot so ComboTableModel reads native buffers with zero copy.
  std::shared_ptr<const SolveSnapshot> snapshot;
};

// PioSOLVER / GTO Wizard-inspired unmistakable poker action colors:
// Fold = cool slate-blue, Check/Call = crisp green, Small Bet = light red/coral,
// Medium Bet = warm red, Pot/Large Bet = deep crimson, All-In = dark burgundy/magenta.
inline std::array<uint8_t, 3> action_color_rgb(solver::ActionInfo::Kind kind, int bet_idx) {
  switch (kind) {
    case solver::ActionInfo::Kind::Fold:
      return {74, 108, 148};   // Classic Pio/GTOW slate-blue
    case solver::ActionInfo::Kind::Check:
      return {62, 168, 106};   // Classic GTOW/Pio green
    case solver::ActionInfo::Kind::Call:
      return {62, 168, 106};   // Call = green
    case solver::ActionInfo::Kind::AllIn:
      return {165, 42, 74};    // Deep burgundy all-in
    case solver::ActionInfo::Kind::Bet:
    case solver::ActionInfo::Kind::Raise:
    default: {
      static constexpr std::array<std::array<uint8_t, 3>, 4> kBetPalette = {{
          {232, 128, 92},   // Small bet: coral/orange-red
          {216, 76, 76},    // Medium bet: classic solver red
          {186, 48, 56},    // Pot bet: deep red
          {148, 36, 84},    // Overbet: dark crimson
      }};
      return kBetPalette[static_cast<size_t>(bet_idx) % kBetPalette.size()];
    }
  }
}

}  // namespace studio
