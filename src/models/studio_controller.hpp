#pragma once

#include <QObject>
#include <QStringList>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>
#include <memory>
#include <vector>

#include "core/solve_snapshot.hpp"
#include "core/solver_worker.hpp"
#include "models/combo_table_model.hpp"
#include "models/hand_history_model.hpp"
#include "models/preflop_analyzer_model.hpp"
#include "models/plo4_explorer_model.hpp"
#include "models/trainer_model.hpp"
#include "models/range_editor.hpp"
#include "models/range_presets.hpp"

namespace studio {

class StudioController : public QObject {
  Q_OBJECT
  // Tab index: 0 = Postflop Tree Building, 1 = Browser
  Q_PROPERTY(bool treeCreated READ treeCreated NOTIFY treeCreatedChanged)
  Q_PROPERTY(int activeMode READ activeMode WRITE setActiveMode NOTIFY activeModeChanged)
  Q_PROPERTY(bool solving READ solving NOTIFY solveStateChanged)

  // Game (locked once tree is created) & Street
  Q_PROPERTY(bool isPlo4 READ isPlo4 NOTIFY configChanged)
  Q_PROPERTY(int startStreet READ startStreet WRITE setStartStreet NOTIFY configChanged)  // 0=Flop, 1=Turn, 2=River

  // Board & Ranges
  Q_PROPERTY(QString boardStr READ boardStr WRITE setBoardStr NOTIFY configChanged)
  Q_PROPERTY(QString oopRangeStr READ oopRangeStr WRITE setOopRangeStr NOTIFY configChanged)
  Q_PROPERTY(QString ipRangeStr READ ipRangeStr WRITE setIpRangeStr NOTIFY configChanged)

  // Pot, Stacks, Rake, All-in
  Q_PROPERTY(double pot READ pot WRITE setPot NOTIFY configChanged)
  Q_PROPERTY(double stack READ stack WRITE setStack NOTIFY configChanged)
  Q_PROPERTY(double allinThresholdPct READ allinThresholdPct WRITE setAllinThresholdPct NOTIFY configChanged)
  Q_PROPERTY(bool addAllin READ addAllin WRITE setAddAllin NOTIFY configChanged)
  Q_PROPERTY(int maxRaises READ maxRaises WRITE setMaxRaises NOTIFY configChanged)
  Q_PROPERTY(double rakePct READ rakePct WRITE setRakePct NOTIFY configChanged)
  Q_PROPERTY(double rakeCap READ rakeCap WRITE setRakeCap NOTIFY configChanged)

  // Street-by-street bet & raise sizings (PioSOLVER style)
  Q_PROPERTY(QString oopFlopBets READ oopFlopBets WRITE setOopFlopBets NOTIFY configChanged)
  Q_PROPERTY(QString oopTurnBets READ oopTurnBets WRITE setOopTurnBets NOTIFY configChanged)
  Q_PROPERTY(QString oopRiverBets READ oopRiverBets WRITE setOopRiverBets NOTIFY configChanged)
  Q_PROPERTY(QString flopRaises READ flopRaises WRITE setFlopRaises NOTIFY configChanged)
  Q_PROPERTY(QString turnRaises READ turnRaises WRITE setTurnRaises NOTIFY configChanged)
  Q_PROPERTY(QString oopRaises READ oopRaises WRITE setOopRaises NOTIFY configChanged)
  Q_PROPERTY(QString ipFlopBets READ ipFlopBets WRITE setIpFlopBets NOTIFY configChanged)
  Q_PROPERTY(QString ipTurnBets READ ipTurnBets WRITE setIpTurnBets NOTIFY configChanged)
  Q_PROPERTY(QString ipRiverBets READ ipRiverBets WRITE setIpRiverBets NOTIFY configChanged)
  Q_PROPERTY(QString ipRaises READ ipRaises WRITE setIpRaises NOTIFY configChanged)

  // Solver stop criteria
  Q_PROPERTY(double targetAccuracyPct READ targetAccuracyPct WRITE setTargetAccuracyPct NOTIFY configChanged)
  Q_PROPERTY(int maxIterations READ maxIterations WRITE setMaxIterations NOTIFY configChanged)

  // Live Tree Estimation (before solving)
  Q_PROPERTY(int estOopCombos READ estOopCombos NOTIFY estimateChanged)
  Q_PROPERTY(int estIpCombos READ estIpCombos NOTIFY estimateChanged)
  Q_PROPERTY(int estActiveCombos READ estActiveCombos NOTIFY estimateChanged)
  Q_PROPERTY(int estActionNodes READ estActionNodes NOTIFY estimateChanged)
  Q_PROPERTY(int estTerminalNodes READ estTerminalNodes NOTIFY estimateChanged)
  Q_PROPERTY(double estMemoryMb READ estMemoryMb NOTIFY estimateChanged)
  Q_PROPERTY(QString estSummary READ estSummary NOTIFY estimateChanged)

  // Solver Telemetry & Console Log
  Q_PROPERTY(QString errorText READ errorText NOTIFY solveStateChanged)
  Q_PROPERTY(double exploitabilityPct READ exploitabilityPct NOTIFY solveStateChanged)
  Q_PROPERTY(double elapsedMs READ elapsedMs NOTIFY solveStateChanged)
  Q_PROPERTY(int iteration READ iteration NOTIFY solveStateChanged)
  Q_PROPERTY(int activeCombos READ activeCombos NOTIFY solveStateChanged)
  Q_PROPERTY(double vramMb READ vramMb NOTIFY solveStateChanged)
  Q_PROPERTY(double oopEv READ oopEv NOTIFY solveStateChanged)
  Q_PROPERTY(double ipEv READ ipEv NOTIFY solveStateChanged)
  Q_PROPERTY(bool hasSolution READ hasSolution NOTIFY solveStateChanged)
  Q_PROPERTY(bool hasExactComboEvs READ hasExactComboEvs NOTIFY solveStateChanged)
  Q_PROPERTY(bool hasExactExploitability READ hasExactExploitability NOTIFY solveStateChanged)
  Q_PROPERTY(bool isNodeLocked READ isNodeLocked NOTIFY solveStateChanged)
  Q_PROPERTY(bool canNodeLock READ canNodeLock NOTIFY solveStateChanged)
  Q_PROPERTY(QString solverLogText READ solverLogText NOTIFY logChanged)

  // Browser state
  Q_PROPERTY(QStringList boardCards READ boardCards NOTIFY configChanged)
  Q_PROPERTY(QVariantList currentActions READ currentActions NOTIFY nodeViewChanged)
  Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY nodeViewChanged)
  Q_PROPERTY(QString actingPlayer READ actingPlayer NOTIFY nodeViewChanged)
  Q_PROPERTY(double nodePot READ nodePot NOTIFY nodeViewChanged)
  Q_PROPERTY(double nodeSpr READ nodeSpr NOTIFY nodeViewChanged)
  Q_PROPERTY(double totalNodeCombos READ totalNodeCombos NOTIFY nodeViewChanged)
  Q_PROPERTY(QVariantList categoryRows READ categoryRows NOTIFY nodeViewChanged)

  // Filters & selection
  Q_PROPERTY(int selectedMadeBucket READ selectedMadeBucket NOTIFY filterStateChanged)
  Q_PROPERTY(int selectedDrawBucket READ selectedDrawBucket NOTIFY filterStateChanged)
  Q_PROPERTY(int selectedNlheRow READ selectedNlheRow NOTIFY filterStateChanged)
  Q_PROPERTY(bool canDrillDownStreet READ canDrillDownStreet NOTIFY solveStateChanged)
  Q_PROPERTY(int selectedNlheCol READ selectedNlheCol NOTIFY filterStateChanged)
  Q_PROPERTY(int blockerMask READ blockerMask NOTIFY filterStateChanged)
  Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterStateChanged)
  Q_PROPERTY(int sortMode READ sortMode WRITE setSortMode NOTIFY filterStateChanged)
  Q_PROPERTY(QString activeFilterSummary READ activeFilterSummary NOTIFY filterStateChanged)
  Q_PROPERTY(QVariantMap hoveredCellInfo READ hoveredCellInfo NOTIFY hoverInfoChanged)
  Q_PROPERTY(QVariantMap selectedComboDetail READ selectedComboDetail NOTIFY selectedComboChanged)
  Q_PROPERTY(QVariantList whyNeighbors READ whyNeighbors NOTIFY selectedComboChanged)
  Q_PROPERTY(QObject* comboTableModel READ comboTableModel CONSTANT)
  Q_PROPERTY(QObject* handHistoryModel READ handHistoryModel CONSTANT)
  Q_PROPERTY(QObject* preflopAnalyzer READ preflopAnalyzer CONSTANT)
  Q_PROPERTY(QObject* plo4Explorer READ plo4Explorer CONSTANT)
  Q_PROPERTY(QObject* trainer READ trainer CONSTANT)
  Q_PROPERTY(QObject* rangeEditor READ rangeEditor CONSTANT)
  Q_PROPERTY(QObject* oopPreviewEditor READ oopPreviewEditor CONSTANT)
  Q_PROPERTY(QObject* ipPreviewEditor READ ipPreviewEditor CONSTANT)
  Q_PROPERTY(QVariantList spotPresets READ spotPresets NOTIFY presetsChanged)
  Q_PROPERTY(QVariantList individualPresets READ individualPresets NOTIFY presetsChanged)
  Q_PROPERTY(QVariantList oopPloStats READ oopPloStats NOTIFY estimateChanged)
  Q_PROPERTY(QVariantList ipPloStats READ ipPloStats NOTIFY estimateChanged)
  Q_PROPERTY(int navSection READ navSection WRITE setNavSection NOTIFY navSectionChanged)
  Q_PROPERTY(int explorerGame READ explorerGame WRITE setExplorerGame NOTIFY explorerContextChanged)
  Q_PROPERTY(bool explorerCanReturn READ explorerCanReturn NOTIFY explorerContextChanged)

 public:
  explicit StudioController(QObject* parent = nullptr);
  ~StudioController() override;

  bool treeCreated() const noexcept { return tree_created_; }
  int activeMode() const noexcept { return active_mode_; }
  void setActiveMode(int mode);
  bool solving() const noexcept { return solving_; }
  bool hasSolution() const noexcept { return snapshot_ != nullptr; }
  bool hasExactComboEvs() const noexcept { return snapshot_ && snapshot_->has_exact_combo_evs; }
  bool hasExactExploitability() const noexcept {
    return snapshot_ && !(snapshot_->is_plo4 && snapshot_->start_street == 0);
  }
  bool isNodeLocked() const noexcept { return snapshot_ && snapshot_->is_node_locked; }
  bool canNodeLock() const noexcept { return snapshot_ && snapshot_->start_street == 2; }

  bool isPlo4() const noexcept { return is_plo4_; }
  int startStreet() const noexcept { return start_street_; }
  void setStartStreet(int s);

  QString boardStr() const { return board_str_; }
  void setBoardStr(const QString& s);
  QString oopRangeStr() const { return oop_range_str_; }
  void setOopRangeStr(const QString& s);
  QString ipRangeStr() const { return ip_range_str_; }
  void setIpRangeStr(const QString& s);

  double pot() const noexcept { return pot_; }
  void setPot(double v);
  double stack() const noexcept { return stack_; }
  void setStack(double v);
  double allinThresholdPct() const noexcept { return allin_threshold_pct_; }
  void setAllinThresholdPct(double v);
  bool addAllin() const noexcept { return add_allin_; }
  void setAddAllin(bool v);
  int maxRaises() const noexcept { return max_raises_; }
  void setMaxRaises(int v);
  double rakePct() const noexcept { return rake_pct_; }
  void setRakePct(double v);
  double rakeCap() const noexcept { return rake_cap_; }
  void setRakeCap(double v);

  QString oopFlopBets() const { return oop_flop_bets_; }
  void setOopFlopBets(const QString& s);
  QString oopTurnBets() const { return oop_turn_bets_; }
  void setOopTurnBets(const QString& s);
  QString oopRiverBets() const { return oop_river_bets_; }
  void setOopRiverBets(const QString& s);
  QString flopRaises() const { return flop_raises_; }
  void setFlopRaises(const QString& s);
  QString turnRaises() const { return turn_raises_; }
  void setTurnRaises(const QString& s);
  QString oopRaises() const { return oop_raises_; }
  void setOopRaises(const QString& s);
  QString ipFlopBets() const { return ip_flop_bets_; }
  void setIpFlopBets(const QString& s);
  QString ipTurnBets() const { return ip_turn_bets_; }
  void setIpTurnBets(const QString& s);
  QString ipRiverBets() const { return ip_river_bets_; }
  void setIpRiverBets(const QString& s);
  QString ipRaises() const { return ip_raises_; }
  void setIpRaises(const QString& s);

  double targetAccuracyPct() const noexcept { return target_accuracy_pct_; }
  void setTargetAccuracyPct(double v);
  int maxIterations() const noexcept { return max_iterations_; }
  void setMaxIterations(int v);

  int estOopCombos() const noexcept { return est_oop_combos_; }
  int estIpCombos() const noexcept { return est_ip_combos_; }
  int estActiveCombos() const noexcept { return est_active_combos_; }
  int estActionNodes() const noexcept { return est_action_nodes_; }
  int estTerminalNodes() const noexcept { return est_terminal_nodes_; }
  double estMemoryMb() const noexcept { return est_memory_mb_; }
  QString estSummary() const { return est_summary_; }

  QString errorText() const { return error_text_; }
  double exploitabilityPct() const noexcept { return snapshot_ ? snapshot_->exploitability_pct : 0.0; }
  double elapsedMs() const noexcept { return snapshot_ ? snapshot_->elapsed_ms : 0.0; }
  int iteration() const noexcept { return snapshot_ ? snapshot_->iteration : 0; }
  int activeCombos() const noexcept { return snapshot_ ? snapshot_->active_combos : 0; }
  double vramMb() const noexcept {
    return snapshot_ ? static_cast<double>(snapshot_->vram_bytes) / (1024.0 * 1024.0) : 0.0;
  }
  double oopEv() const noexcept { return snapshot_ ? snapshot_->oop_ev : 0.0; }
  double ipEv() const noexcept { return snapshot_ ? snapshot_->ip_ev : 0.0; }
  QString solverLogText() const { return solver_log_.join("\n"); }

  QStringList boardCards() const;
  QVariantList currentActions() const { return current_actions_; }
  QVariantList breadcrumbs() const { return breadcrumbs_; }
  QString actingPlayer() const { return (node_view_ && node_view_->acting_player == 1) ? "IP" : "OOP"; }
  double nodePot() const noexcept { return node_view_ ? node_view_->pot : pot_; }
  double nodeSpr() const noexcept {
    return (node_view_ && node_view_->pot > 1e-3f) ? node_view_->eff_stack / node_view_->pot : 0.0;
  }
  double totalNodeCombos() const noexcept { return node_view_ ? node_view_->total_reach : 0.0; }
  QVariantList categoryRows() const { return category_rows_; }

  int selectedMadeBucket() const noexcept { return selected_made_; }
  int selectedDrawBucket() const noexcept { return selected_draw_; }
  int selectedNlheRow() const noexcept { return selected_nlhe_row_; }
  bool canDrillDownStreet() const noexcept { return snapshot_ && snapshot_->start_street < 2; }
  int selectedNlheCol() const noexcept { return selected_nlhe_col_; }
  int blockerMask() const noexcept { return blocker_mask_; }
  QString searchQuery() const { return search_query_; }
  void setSearchQuery(const QString& q);
  int sortMode() const noexcept { return sort_mode_; }
  void setSortMode(int m);
  QString activeFilterSummary() const;
  QVariantMap hoveredCellInfo() const { return hovered_cell_info_; }
  QVariantMap selectedComboDetail() const { return selected_combo_detail_; }
  QVariantList whyNeighbors() const { return why_neighbors_; }
  QObject* comboTableModel() { return &combo_table_model_; }
  QObject* handHistoryModel() { return &hand_history_model_; }
  QObject* preflopAnalyzer() { return &preflop_analyzer_; }
  QObject* plo4Explorer() { return &plo4_explorer_; }
  QObject* trainer() { return &trainer_; }
  Q_INVOKABLE void openTrainer(int pot_type = -1, int mode = -1) {
    if (mode >= 0) trainer_.setTrainerMode(mode);
    if (pot_type >= 0) trainer_.setPotType(pot_type);
    setNavSection(3);
    trainer_.startNewHand();
  }
  Q_INVOKABLE bool openPreflopPath(const QString& path) {
    const bool ok = preflop_analyzer_.loadCheckpoint(path);
    setNavSection(1);
    return ok;
  }
  QObject* rangeEditor() { return &range_editor_; }
  QObject* oopPreviewEditor() { return &oop_preview_editor_; }
  QObject* ipPreviewEditor() { return &ip_preview_editor_; }
  QVariantList spotPresets() const { return preset_library_.spotPresetsForGame(is_plo4_); }
  QVariantList individualPresets() const { return preset_library_.individualPresetsForGame(is_plo4_); }
  QVariantList oopPloStats() const { return oop_plo_stats_; }
  QVariantList ipPloStats() const { return ip_plo_stats_; }
  int navSection() const noexcept { return nav_section_; }
  void setNavSection(int s);

  const std::vector<std::pair<int, double>>& convergencePoints() const noexcept {
    return convergence_points_;
  }
  std::shared_ptr<const NodeViewData> currentNodeView() const { return node_view_; }

  Q_INVOKABLE void createNewTree(bool isPlo4, int street, const QString& templateName);
  Q_INVOKABLE void openHistoricalHandInSolver(int row, int street);
  Q_INVOKABLE void returnToLauncher();
  Q_INVOKABLE void applySpotPreset(const QString& presetId);
  Q_INVOKABLE void applyIndividualRange(bool isIp, const QString& rangeStr);
  Q_INVOKABLE void applyNodeLock(int actionIndex);
  Q_INVOKABLE void clearNodeLock();
  Q_INVOKABLE void saveCustomRangePreset(const QString& name);
  Q_INVOKABLE void openRangeEditor(const QString& role);
  Q_INVOKABLE void toggleBetChip(int street, bool isIp, int pct);
  Q_INVOKABLE bool hasBetChip(int street, bool isIp, int pct) const;
  Q_INVOKABLE QVariantList betChipsFor(int street, bool isIp) const;
  Q_INVOKABLE void addBetChip(int street, bool isIp, double pct);
  Q_INVOKABLE void removeBetChip(int street, bool isIp, int pct);
  Q_INVOKABLE QVariantList raiseChipsFor(int street) const;
  Q_INVOKABLE void addRaiseChip(int street, double pct);
  Q_INVOKABLE void removeRaiseChip(int street, int pct);
  Q_INVOKABLE void commitRangeEditor();
  Q_INVOKABLE void estimateTree();
  Q_INVOKABLE void startSolve();
  Q_INVOKABLE void stopSolve();
  Q_INVOKABLE void clearLog();
  Q_INVOKABLE void toggleBoardCard(const QString& cardToken);
  Q_INVOKABLE void clearBoard();
  Q_INVOKABLE void loadPreset(const QString& presetName, bool autoSolve = false);
  Q_INVOKABLE void navigateToAction(int actionIndex);
  Q_INVOKABLE void navigateToBreadcrumb(int depth);
  Q_INVOKABLE void selectMadeCategory(int madeBucket);
  Q_INVOKABLE void selectDrawCategory(int drawBucket);
  Q_INVOKABLE void drillDownNextStreet(const QString& runoutCard);
  Q_INVOKABLE void selectNlheCell(int row, int col);
  Q_INVOKABLE void setHoveredNlheCell(int row, int col);
  Q_INVOKABLE void toggleBlockerFlag(int flagBit);
  Q_INVOKABLE void clearFilters();
  Q_INVOKABLE void selectCombo(int sortedIdx);
  int explorerGame() const noexcept { return explorer_game_; }
  void setExplorerGame(int g);
  bool explorerCanReturn() const noexcept { return explorer_can_return_; }
  Q_INVOKABLE void openUnifiedExplorer(int game, bool fromTrainer = false);
  Q_INVOKABLE void returnFromExplorer();

 signals:
  void treeCreatedChanged();
  void activeModeChanged();
  void configChanged();
  void estimateChanged();
  void solveStateChanged();
  void logChanged();
  void nodeViewChanged();
  void filterStateChanged();
  void hoverInfoChanged();
  void selectedComboChanged();
  void rangeDialogRequested();
  void presetsChanged();
  void navSectionChanged();
  void explorerContextChanged();
  void dispatchSolve(const studio::SolveRequest& req);

 private slots:
  void onSnapshotReady(std::shared_ptr<const studio::SolveSnapshot> snap);
  void onSolveFailed(const QString& err);

 private:
  void appendLog(const QString& msg);
  void rebuildNodeView();
  void applyComboFilter();
  static std::vector<float> parseSizingList(const QString& s);
  static QString nlheCellLabel(int row, int col);

  QThread worker_thread_;
  SolverWorker* worker_ = nullptr;
  ComboTableModel combo_table_model_;
  HandHistoryModel hand_history_model_;
  PreflopAnalyzerModel preflop_analyzer_;
  Plo4ExplorerModel plo4_explorer_;
  TrainerModel trainer_;
  RangeEditor range_editor_;
  RangeEditor oop_preview_editor_;
  RangeEditor ip_preview_editor_;
  RangePresetLibrary preset_library_;
  std::vector<std::pair<int, double>> convergence_points_;

  int nav_section_ = 0;  // 0=Solver, 1=Library, 2=Hands, 3=Research, 4=Trainer
  bool tree_created_ = false;
  int active_mode_ = 0;  // 0 = Postflop Tree Building, 1 = Browser
  bool solving_ = false;
  bool is_plo4_ = false;
  int start_street_ = 2;  // 0=Flop, 1=Turn, 2=River

  QString board_str_ = "KsQd7s4c2d";
  QString oop_range_str_ = "AA-77, AKs-ATs, KQs-KTs, QJs-QTs, JTs, T9s, AKo-AJo, KQo";
  QString ip_range_str_ = "QQ-66, AQs-A9s, KQs-KTs, QJs-QTs, JTs, T9s, 98s, 87s, AQo-AJo, KQo";
  double pot_ = 80.0;
  double stack_ = 140.0;
  double allin_threshold_pct_ = 67.0;
  bool add_allin_ = true;
  int max_raises_ = 3;
  double rake_pct_ = 0.0;
  double rake_cap_ = 0.0;

  QString oop_flop_bets_ = "33, 75";
  QString oop_turn_bets_ = "50, 100";
  QString oop_river_bets_ = "33, 75, 100";
  QString flop_raises_ = "75";
  QString turn_raises_ = "75";
  QString oop_raises_ = "75";
  QString ip_flop_bets_ = "33, 75";
  QString ip_turn_bets_ = "50, 100";
  QString ip_river_bets_ = "33, 75, 100";
  QString ip_raises_ = "75";

  double target_accuracy_pct_ = 0.04;
  int max_iterations_ = 400;

  int est_oop_combos_ = 0;
  int est_ip_combos_ = 0;
  int est_active_combos_ = 0;
  int est_action_nodes_ = 0;
  int est_terminal_nodes_ = 0;
  double est_memory_mb_ = 0.0;
  QString est_summary_;

  QString error_text_;
  QStringList solver_log_;
  std::shared_ptr<const SolveSnapshot> snapshot_;
  std::shared_ptr<const NodeViewData> node_view_;

  std::vector<int32_t> tree_path_ = {0};
  int selected_made_ = -1;
  int selected_draw_ = -1;
  int selected_nlhe_row_ = -1;
  int selected_nlhe_col_ = -1;
  int blocker_mask_ = 0;
  QString search_query_;
  int sort_mode_ = 0;

  QVariantList current_actions_;
  QVariantList breadcrumbs_;
  QVariantList category_rows_;
  QVariantList oop_plo_stats_;
  QVariantList ip_plo_stats_;
  QVariantMap hovered_cell_info_;
  QVariantMap selected_combo_detail_;
  QVariantList why_neighbors_;
  int explorer_game_ = 0;         // 0=NLHE, 1=PLO4
  bool explorer_can_return_ = false;
};

}  // namespace studio
