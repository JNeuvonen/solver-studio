#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "solver_engine/cards.hpp"
#include "solver_engine/game_tree.hpp"
#include "solver_engine/preflop_solver.hpp"
#include "solver_engine/semantic_query.hpp"

namespace studio {

struct Plo4ComboDisplayRow {
  QString hand_str;
  QStringList cards_list;
  double weight = 0.0;
  int combo_count = 1;
  int num_actions = 0;
  std::array<float, 8> freqs{};
  std::array<float, 8> evs{};
  float best_ev = 0.0f;
  float ev_diff = 0.0f;
  uint8_t made_bucket = 0;
  uint8_t draw_bucket = 0;
  uint8_t blockers = 0;
  bool is_hero_hand = false;
};

class Plo4ComboTableModel : public QAbstractListModel {
  Q_OBJECT
 public:
  enum Roles {
    HandRole = Qt::UserRole + 1,
    CardsListRole,
    WeightRole,
    ComboCountRole,
    FreqsRole,
    BestEvRole,
    EvDiffRole,
    MadeCatRole,
    DrawCatRole,
    BlockersRole,
    IsHeroHandRole,
  };

  explicit Plo4ComboTableModel(QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  void setRows(std::vector<Plo4ComboDisplayRow> rows, QStringList actionLabels,
               QStringList actionColors, bool hasEvs);

 private:
  std::vector<Plo4ComboDisplayRow> rows_;
  QStringList action_labels_;
  QStringList action_colors_;
  bool has_evs_ = false;
};

class Plo4ExplorerModel : public QObject {
  Q_OBJECT

  Q_PROPERTY(int packType READ packType WRITE setPackType NOTIFY stateChanged)
  Q_PROPERTY(int flopIndex READ flopIndex WRITE setFlopIndex NOTIFY stateChanged)
  Q_PROPERTY(QString flopFilter READ flopFilter WRITE setFlopFilter NOTIFY flopListChanged)
  Q_PROPERTY(QVariantList flopList READ flopList NOTIFY flopListChanged)

  Q_PROPERTY(int street READ street NOTIFY stateChanged)
  Q_PROPERTY(QStringList boardCards READ boardCards NOTIFY stateChanged)
  Q_PROPERTY(QString actingPlayer READ actingPlayer NOTIFY stateChanged)
  Q_PROPERTY(double potBb READ potBb NOTIFY stateChanged)
  Q_PROPERTY(double effStackBb READ effStackBb NOTIFY stateChanged)
  Q_PROPERTY(double spr READ spr NOTIFY stateChanged)
  Q_PROPERTY(bool hasEvs READ hasEvs NOTIFY stateChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)

  Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY stateChanged)
  Q_PROPERTY(QVariantList childActions READ childActions NOTIFY stateChanged)
  Q_PROPERTY(QVariantList filteredActions READ filteredActions NOTIFY filterChanged)
  Q_PROPERTY(bool atStreetExit READ atStreetExit NOTIFY stateChanged)
  Q_PROPERTY(QVariantList runoutCards READ runoutCards NOTIFY stateChanged)
  Q_PROPERTY(int pendingUncachedCard READ pendingUncachedCard NOTIFY stateChanged)
  Q_PROPERTY(QString pendingUncachedLabel READ pendingUncachedLabel NOTIFY stateChanged)

  Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterChanged)
  Q_PROPERTY(bool collapsed READ collapsed WRITE setCollapsed NOTIFY filterChanged)
  Q_PROPERTY(int selectedMade READ selectedMade WRITE setSelectedMade NOTIFY filterChanged)
  Q_PROPERTY(int selectedDraw READ selectedDraw WRITE setSelectedDraw NOTIFY filterChanged)
  Q_PROPERTY(int selectedBlocker READ selectedBlocker WRITE setSelectedBlocker NOTIFY filterChanged)
  Q_PROPERTY(int sortMode READ sortMode WRITE setSortMode NOTIFY filterChanged)
  Q_PROPERTY(QString highlightHand READ highlightHand WRITE setHighlightHand NOTIFY filterChanged)

  Q_PROPERTY(double totalCombos READ totalCombos NOTIFY filterChanged)
  Q_PROPERTY(double filteredCombos READ filteredCombos NOTIFY filterChanged)
  Q_PROPERTY(double filteredPct READ filteredPct NOTIFY filterChanged)
  Q_PROPERTY(double filteredAvgEv READ filteredAvgEv NOTIFY filterChanged)

  Q_PROPERTY(QVariantList madeRows READ madeRows NOTIFY filterChanged)
  Q_PROPERTY(QVariantList drawRows READ drawRows NOTIFY filterChanged)
  Q_PROPERTY(QVariantList blockerRows READ blockerRows NOTIFY filterChanged)
  Q_PROPERTY(QVariantMap heroHandSummary READ heroHandSummary NOTIFY filterChanged)

  Q_PROPERTY(QObject* comboTableModel READ comboTableModel CONSTANT)

 public:
  explicit Plo4ExplorerModel(QObject* parent = nullptr);
  ~Plo4ExplorerModel() override = default;

  int packType() const noexcept { return pack_type_; }
  void setPackType(int pt);
  int flopIndex() const noexcept { return flop_index_; }
  void setFlopIndex(int fi);
  QString flopFilter() const { return flop_filter_; }
  void setFlopFilter(const QString& f);
  QVariantList flopList() const { return filtered_flop_list_; }

  int street() const noexcept { return street_; }
  QStringList boardCards() const { return board_cards_; }
  QString actingPlayer() const { return acting_player_; }
  double potBb() const noexcept { return pot_bb_; }
  double effStackBb() const noexcept { return eff_stack_bb_; }
  double spr() const noexcept { return pot_bb_ > 0.01 ? (eff_stack_bb_ / pot_bb_) : 0.0; }
  bool hasEvs() const noexcept { return has_evs_; }
  bool busy() const noexcept { return busy_; }
  QString statusText() const { return status_text_; }

  QVariantList breadcrumbs() const { return breadcrumbs_; }
  QVariantList childActions() const { return child_actions_; }
  QVariantList filteredActions() const { return filtered_actions_; }
  bool atStreetExit() const noexcept { return at_street_exit_; }
  QVariantList runoutCards() const { return runout_cards_; }
  int pendingUncachedCard() const noexcept { return pending_uncached_card_; }
  QString pendingUncachedLabel() const { return pending_uncached_label_; }

  QString searchQuery() const { return search_query_; }
  void setSearchQuery(const QString& q);
  bool collapsed() const noexcept { return collapsed_; }
  void setCollapsed(bool c);
  int selectedMade() const noexcept { return selected_made_; }
  void setSelectedMade(int m);
  int selectedDraw() const noexcept { return selected_draw_; }
  void setSelectedDraw(int d);
  int selectedBlocker() const noexcept { return selected_blocker_; }
  void setSelectedBlocker(int b);
  int sortMode() const noexcept { return sort_mode_; }
  void setSortMode(int s);
  QString highlightHand() const { return highlight_hand_; }
  void setHighlightHand(const QString& h);

  double totalCombos() const noexcept { return total_combos_; }
  double filteredCombos() const noexcept { return filtered_combos_; }
  double filteredPct() const noexcept { return total_combos_ > 1e-9 ? (100.0 * filtered_combos_ / total_combos_) : 0.0; }
  double filteredAvgEv() const noexcept { return filtered_avg_ev_; }

  QVariantList madeRows() const { return made_rows_; }
  QVariantList drawRows() const { return draw_rows_; }
  QVariantList blockerRows() const { return blocker_rows_; }
  QVariantMap heroHandSummary() const { return hero_hand_summary_; }

  QObject* comboTableModel() { return &combo_model_; }

  Q_INVOKABLE void refreshFlopList();
  Q_INVOKABLE void ensureLoaded();
  Q_INVOKABLE void takeAction(int actionIndex);
  Q_INVOKABLE void jumpToBreadcrumb(int crumbIndex);
  Q_INVOKABLE void selectRunoutCard(int cardIdx);
  Q_INVOKABLE void solvePendingRunout();
  Q_INVOKABLE void clearFilters();
  Q_INVOKABLE void applyQuickPreset(const QString& expr);

  // Jump directly from Trainer / Hand Review to an exact PLO4 node
  Q_INVOKABLE void openFromTrainer(int trainerPotType, int flopIdx, int targetStreet,
                                   const QVariantList& flopActionIndices,
                                   int turnCard, const QVariantList& turnActionIndices,
                                   int riverCard, const QVariantList& riverActionIndices,
                                   const QString& heroHandStr,
                                   int preflopNodeId = -1);

 signals:
  void stateChanged();
  void flopListChanged();
  void filterChanged();
  void busyChanged();

 private:
  struct FlopMeta {
    int index = 0;
    std::array<solver::Card, 3> board{};
    QString board_str;
    QStringList board_cards;
    QString texture;
    bool has_ev = false;
    int cached_turns = 0;
  };

  struct LoadedFlop {
    int pack_type = 2;  // 1=SRP, 2=3BP, 3=4BP
    int flop_idx = 0;
    std::array<solver::Card, 3> board{};
    solver::GameTree tree;
    solver::BetTreeConfig turn_cfg;
    solver::BetTreeConfig river_cfg;
    std::vector<float> avg;
    std::vector<float> evs;
    std::vector<float> oop_w;
    std::vector<float> ip_w;
    std::vector<std::array<solver::Card, 4>> act_combos;
    std::vector<uint8_t> made;
    std::vector<uint8_t> draw;
    std::vector<uint8_t> blockers;
  };

  struct LoadedTurn {
    int flop_idx = 0;
    int32_t flop_exit_nid = 0;
    std::array<solver::Card, 4> board{};
    solver::GameTree tree;
    std::vector<std::array<solver::Card, 4>> act_combos;
    std::vector<float> avg;
    std::vector<float> evs;
    std::vector<float> oop_reach;
    std::vector<float> ip_reach;
    std::vector<uint8_t> made;
    std::vector<uint8_t> draw;
    std::vector<uint8_t> blockers;
  };

  struct LoadedRiver {
    int flop_idx = 0;
    int32_t flop_exit_nid = 0;
    solver::Card turn_card = 0;
    int32_t turn_exit_nid = 0;
    std::array<solver::Card, 5> board{};
    solver::GameTree tree;
    std::vector<std::array<solver::Card, 4>> act_combos;
    std::vector<float> avg;
    std::vector<float> evs;
    std::vector<float> oop_reach;
    std::vector<float> ip_reach;
    std::vector<uint8_t> made;
    std::vector<uint8_t> draw;
    std::vector<uint8_t> blockers;
  };

  struct BreadcrumbItem {
    int street = 0;       // 0=Pre, 1=Flop, 2=Turn, 3=River
    int32_t node_id = 0;
    QString label;
    double pot = 0.0;
  };

  // Current node extracted combo vectors (for fast re-filtering without reloading)
  struct NodeComboData {
    std::array<solver::Card, 4> cards{};
    uint64_t mask = 0;
    float weight = 0.0f;
    std::array<float, 8> freqs{};
    std::array<float, 8> evs{};
    float best_ev = 0.0f;
    float ev_diff = 0.0f;
    uint8_t made_bucket = 0;
    uint8_t draw_bucket = 0;
    uint8_t blockers = 0;
    uint8_t pf_class_flags = 0;  // For preflop quick buckets
  };

  bool ensurePreflopLoaded();
  bool loadFlop(int packType, int fi);
  bool loadCachedTurn(int32_t flopExitNid, solver::Card turnCard);
  bool loadCachedRiver(int32_t turnExitNid, solver::Card riverCard);
  void computeNodeState();
  void rebuildFilteredView();
  void rebuildRunoutGrid();
  void applyFlopFilter();

  static void classifyPostflopCombos(const solver::Card* board, int boardLen,
                                     const std::vector<std::array<solver::Card, 4>>& combos,
                                     std::vector<uint8_t>& made,
                                     std::vector<uint8_t>& draw,
                                     std::vector<uint8_t>& blockers);

  int pack_type_ = 2;  // default 3BP (0=Pre, 1=SRP, 2=3BP, 3=4BP)
  int flop_index_ = 0;
  QString flop_filter_;
  std::vector<FlopMeta> all_flops_;
  QVariantList filtered_flop_list_;

  // Preflop state (loaded once)
  bool pf_loaded_ = false;
  solver::PreflopGameTree pf_tree_;
  std::vector<float> pf_avg_;
  std::vector<std::array<solver::Card, 4>> pf_canon_cards_;

  // Loaded postflop street data
  std::shared_ptr<LoadedFlop> cur_flop_;
  std::shared_ptr<LoadedTurn> cur_turn_;
  std::shared_ptr<LoadedRiver> cur_river_;

  // Active navigation
  int street_ = 1;  // 0=Pre, 1=Flop, 2=Turn, 3=River
  int32_t pf_node_id_ = 0;
  int32_t flop_node_id_ = 0;
  int32_t flop_exit_nid_ = -1;
  int32_t turn_node_id_ = 0;
  int32_t turn_exit_nid_ = -1;
  int32_t river_node_id_ = 0;
  solver::Card turn_card_ = 255;
  solver::Card river_card_ = 255;
  bool turn_ip_was_agg_ = false;
  bool river_ip_was_agg_ = false;

  std::vector<BreadcrumbItem> crumb_stack_;
  QVariantList breadcrumbs_;
  QVariantList child_actions_;
  QVariantList filtered_actions_;
  QStringList cur_action_labels_;
  QStringList cur_action_colors_;
  int cur_num_actions_ = 0;

  bool at_street_exit_ = false;
  QVariantList runout_cards_;
  int pending_uncached_card_ = -1;
  QString pending_uncached_label_;

  QStringList board_cards_;
  QString acting_player_;
  double pot_bb_ = 0.0;
  double eff_stack_bb_ = 0.0;
  bool has_evs_ = false;
  bool busy_ = false;
  QString status_text_;

  // Filters & sorting
  QString search_query_;
  bool collapsed_ = false;
  int selected_made_ = -1;
  int selected_draw_ = -1;
  int selected_blocker_ = 0;
  int sort_mode_ = -2;  // -2=Weight, -1=EV, 0..N-1=Action freq
  QString highlight_hand_;
  uint64_t highlight_mask_ = 0;

  double total_combos_ = 0.0;
  double filtered_combos_ = 0.0;
  double filtered_avg_ev_ = 0.0;

  QVariantList made_rows_;
  QVariantList draw_rows_;
  QVariantList blocker_rows_;
  QVariantMap hero_hand_summary_;

  std::vector<NodeComboData> node_combos_;
  Plo4ComboTableModel combo_model_;
  std::atomic<uint64_t> solve_gen_{0};
};

}  // namespace studio
