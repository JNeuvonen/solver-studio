#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <thread>
#include <tuple>
#include <vector>

#include "core/poker_history_db.hpp"
#include "solver_engine/cards.hpp"
#include "solver_engine/flop_solver.hpp"
#include "solver_engine/game_tree.hpp"
#include "solver_engine/preflop_solver.hpp"
#include "solver_engine/river_solver.hpp"
#include "solver_engine/turn_solver.hpp"

namespace studio {

struct CachedFlopSolution {
  int pot_type = 0;   // 0=3BP, 1=SRP, 2=4BP
  int flop_idx = 0;
  std::array<solver::Card, 3> board{};
  solver::FlopTreeConfig fcfg;
  solver::GameTree flop_tree;
  std::vector<std::array<solver::Card, 2>> active_cards;
  std::vector<float> oop_active;
  std::vector<float> ip_active;
  std::vector<float> flop_avg;  // [total_action_edges * active_cards.size()]
  std::vector<float> flop_action_evs;  // Optional (TRF2): [total_action_edges * active_cards.size()]
  double solve_ms = 0.0;
  double exploit_pct = 0.0;
};

class TrainerModel : public QObject {
  Q_OBJECT
  Q_PROPERTY(int trainerMode READ trainerMode WRITE setTrainerMode NOTIFY settingsChanged)
  Q_PROPERTY(int plo4PreflopSpot READ plo4PreflopSpot WRITE setPlo4PreflopSpot NOTIFY settingsChanged)
  Q_PROPERTY(int plo4PreflopBand READ plo4PreflopBand WRITE setPlo4PreflopBand NOTIFY settingsChanged)
  Q_PROPERTY(bool plo4PreflopMonker READ plo4PreflopMonker WRITE setPlo4PreflopMonker NOTIFY settingsChanged)
  Q_PROPERTY(int drillSpot READ drillSpot WRITE setDrillSpot NOTIFY settingsChanged)
  Q_PROPERTY(int potType READ potType WRITE setPotType NOTIFY settingsChanged)
  Q_PROPERTY(int heroPosition READ heroPosition WRITE setHeroPosition NOTIFY settingsChanged)
  Q_PROPERTY(bool cachedOnly READ cachedOnly WRITE setCachedOnly NOTIFY settingsChanged)
  Q_PROPERTY(bool bufferTurns READ bufferTurns WRITE setBufferTurns NOTIFY settingsChanged)
  Q_PROPERTY(bool rngGrading READ rngGrading WRITE setRngGrading NOTIFY settingsChanged)
  Q_PROPERTY(bool dualRngMode READ dualRngMode WRITE setDualRngMode NOTIFY settingsChanged)
  Q_PROPERTY(bool autoDeal READ autoDeal WRITE setAutoDeal NOTIFY settingsChanged)
  Q_PROPERTY(bool exploitVillain READ exploitVillain WRITE setExploitVillain NOTIFY settingsChanged)
  Q_PROPERTY(QString exploitSummary READ exploitSummary NOTIFY settingsChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(QString busyText READ busyText NOTIFY stateChanged)
  Q_PROPERTY(bool handActive READ handActive NOTIFY stateChanged)
  Q_PROPERTY(bool handFinished READ handFinished NOTIFY stateChanged)
  Q_PROPERTY(bool waitingForHero READ waitingForHero NOTIFY stateChanged)
  Q_PROPERTY(QString streetLabel READ streetLabel NOTIFY stateChanged)
  Q_PROPERTY(QString potTypeLabel READ potTypeLabel NOTIFY stateChanged)
  Q_PROPERTY(QString heroPosLabel READ heroPosLabel NOTIFY stateChanged)
  Q_PROPERTY(QString villainPosLabel READ villainPosLabel NOTIFY stateChanged)
  Q_PROPERTY(bool heroIsBtn READ heroIsBtn NOTIFY stateChanged)
  Q_PROPERTY(int rngValue READ rngValue NOTIFY stateChanged)
  Q_PROPERTY(int rngSizeValue READ rngSizeValue NOTIFY stateChanged)
  Q_PROPERTY(double heroStreetBet READ heroStreetBet NOTIFY stateChanged)
  Q_PROPERTY(double villainStreetBet READ villainStreetBet NOTIFY stateChanged)
  Q_PROPERTY(QString villainLastAction READ villainLastAction NOTIFY stateChanged)
  Q_PROPERTY(QString heroLastAction READ heroLastAction NOTIFY stateChanged)
  Q_PROPERTY(QStringList heroCards READ heroCards NOTIFY stateChanged)
  Q_PROPERTY(QStringList villainCards READ villainCards NOTIFY stateChanged)
  Q_PROPERTY(bool revealVillain READ revealVillain NOTIFY stateChanged)
  Q_PROPERTY(QStringList boardCards READ boardCards NOTIFY stateChanged)
  Q_PROPERTY(double currentPot READ currentPot NOTIFY stateChanged)
  Q_PROPERTY(double streetPot READ streetPot NOTIFY stateChanged)
  Q_PROPERTY(double heroStack READ heroStack NOTIFY stateChanged)
  Q_PROPERTY(double villainStack READ villainStack NOTIFY stateChanged)
  Q_PROPERTY(QString villainLastActionColor READ villainLastActionColor NOTIFY stateChanged)
  Q_PROPERTY(QString heroLastActionColor READ heroLastActionColor NOTIFY stateChanged)
  Q_PROPERTY(QVariantList legalActions READ legalActions NOTIFY stateChanged)
  Q_PROPERTY(QVariantList actionLog READ actionLog NOTIFY stateChanged)
  Q_PROPERTY(QVariantMap lastFeedback READ lastFeedback NOTIFY stateChanged)
  Q_PROPERTY(bool hasFeedback READ hasFeedback NOTIFY stateChanged)
  Q_PROPERTY(QString handResultText READ handResultText NOTIFY stateChanged)
  Q_PROPERTY(int handsPlayed READ handsPlayed NOTIFY statsChanged)
  Q_PROPERTY(int decisionsGraded READ decisionsGraded NOTIFY statsChanged)
  Q_PROPERTY(int correctCount READ correctCount NOTIFY statsChanged)
  Q_PROPERTY(int blunderCount READ blunderCount NOTIFY statsChanged)
  Q_PROPERTY(int mistakeCount READ mistakeCount NOTIFY statsChanged)
  Q_PROPERTY(double accuracyPct READ accuracyPct NOTIFY statsChanged)
  Q_PROPERTY(double sessionEvLossBb100 READ sessionEvLossBb100 NOTIFY statsChanged)
  Q_PROPERTY(int evGradedCount READ evGradedCount NOTIFY statsChanged)
  Q_PROPERTY(int cachedFlopCount READ cachedFlopCount NOTIFY statsChanged)
  Q_PROPERTY(int bufferedTurnCount READ bufferedTurnCount NOTIFY statsChanged)
  Q_PROPERTY(int totalFlopPool READ totalFlopPool CONSTANT)
  Q_PROPERTY(bool showLifetimeStats READ showLifetimeStats WRITE setShowLifetimeStats NOTIFY statsChanged)
  Q_PROPERTY(int lifetimeDecisions READ lifetimeDecisions NOTIFY statsChanged)
  Q_PROPERTY(int lifetimeRealHands READ lifetimeRealHands NOTIFY statsChanged)
  Q_PROPERTY(QVariantMap leakReport READ leakReport NOTIFY leakReportChanged)
  Q_PROPERTY(QVariantMap resultsReport READ resultsReport NOTIFY resultsReportChanged)
  Q_PROPERTY(QVariantMap hudStats READ hudStats NOTIFY hudStatsChanged)
  Q_PROPERTY(QVariantMap explorerState READ explorerState NOTIFY explorerChanged)
  Q_PROPERTY(QVariantList handReviews READ handReviews NOTIFY statsChanged)
  Q_PROPERTY(QVariantList decisionHistory READ decisionHistory NOTIFY statsChanged)
  Q_PROPERTY(QVariantList nodeEvStats READ nodeEvStats NOTIFY statsChanged)
  Q_PROPERTY(QString statusBanner READ statusBanner NOTIFY stateChanged)
  Q_PROPERTY(bool isRedrilling READ isRedrilling NOTIFY stateChanged)

 public:
  explicit TrainerModel(QObject* parent = nullptr);
  ~TrainerModel() override;

  int trainerMode() const noexcept { return trainer_mode_; }
  void setTrainerMode(int m);
  int plo4PreflopSpot() const noexcept { return plo4_pf_drill_spot_; }
  void setPlo4PreflopSpot(int s);
  int plo4PreflopBand() const noexcept { return plo4_pf_drill_band_; }
  void setPlo4PreflopBand(int b);
  bool plo4PreflopMonker() const noexcept { return plo4_pf_monker_; }
  void setPlo4PreflopMonker(bool m);

  int drillSpot() const noexcept { return drill_spot_; }
  void setDrillSpot(int s);

  int potType() const noexcept { return pot_type_; }
  void setPotType(int pt);

  int heroPosition() const noexcept { return hero_pos_pref_; }
  void setHeroPosition(int pos);

  bool cachedOnly() const noexcept { return cached_only_; }
  void setCachedOnly(bool v);

  bool bufferTurns() const noexcept { return buffer_turns_; }
  void setBufferTurns(bool v);

  bool rngGrading() const noexcept { return rng_grading_; }
  void setRngGrading(bool v);
  bool dualRngMode() const noexcept { return dual_rng_mode_; }
  void setDualRngMode(bool v);
  bool autoDeal() const noexcept { return auto_deal_; }
  void setAutoDeal(bool v);
  bool exploitVillain() const noexcept { return exploit_villain_; }
  void setExploitVillain(bool v);
  QString exploitSummary() const { return opp_profile_.summary; }

  bool busy() const noexcept { return busy_; }
  QString busyText() const { return busy_text_; }
  bool handActive() const noexcept { return hand_active_; }
  bool handFinished() const noexcept { return hand_finished_; }
  bool waitingForHero() const noexcept { return waiting_for_hero_; }
  QString streetLabel() const;
  QString potTypeLabel() const;
  QString heroPosLabel() const { return (hero_player_ == 1) ? QStringLiteral("BTN (IP)") : QStringLiteral("BB (OOP)"); }
  QString villainPosLabel() const { return (hero_player_ == 1) ? QStringLiteral("BB (OOP)") : QStringLiteral("BTN (IP)"); }
  bool heroIsBtn() const noexcept { return hero_player_ == 1; }
  int rngValue() const noexcept { return rng_value_; }
  int rngSizeValue() const noexcept { return rng_size_value_; }
  double heroStreetBet() const noexcept { return hero_street_bet_; }
  double villainStreetBet() const noexcept { return villain_street_bet_; }
  QString villainLastAction() const { return villain_last_action_; }
  QString heroLastAction() const { return hero_last_action_; }
  QStringList heroCards() const { return hero_cards_str_; }
  QStringList villainCards() const { return villain_cards_str_; }
  bool revealVillain() const noexcept { return hand_finished_; }
  QStringList boardCards() const { return board_cards_str_; }
  double currentPot() const noexcept { return current_pot_; }
  double streetPot() const noexcept { return static_cast<double>(street_pot_start_); }
  double heroStack() const noexcept { return hero_stack_; }
  double villainStack() const noexcept { return villain_stack_; }
  QString villainLastActionColor() const { return villain_last_action_color_; }
  QString heroLastActionColor() const { return hero_last_action_color_; }
  QVariantList legalActions() const { return legal_actions_; }
  QVariantList actionLog() const { return action_log_; }
  QVariantMap lastFeedback() const { return last_feedback_; }
  bool hasFeedback() const noexcept { return has_feedback_; }
  QString handResultText() const { return hand_result_text_; }

  int handsPlayed() const noexcept { return hands_played_; }
  int decisionsGraded() const noexcept { return decisions_graded_; }
  int correctCount() const noexcept { return correct_count_; }
  int blunderCount() const noexcept { return blunder_count_; }
  int mistakeCount() const noexcept;
  double accuracyPct() const noexcept {
    return (decisions_graded_ > 0) ? (100.0 * correct_count_ / decisions_graded_) : 0.0;
  }
  double sessionEvLossBb100() const noexcept {
    const int h = hands_played_ + ((hand_active_ && !hand_finished_) ? 1 : 0);
    return (h > 0 && ev_graded_count_ > 0) ? (100.0 * total_ev_loss_bb_ / h) : 0.0;
  }
  int evGradedCount() const noexcept { return ev_graded_count_; }
  int cachedFlopCount() const;
  int bufferedTurnCount() const;
  int totalFlopPool() const noexcept { return static_cast<int>(poolForPot(pot_type_).size()); }
  bool showLifetimeStats() const noexcept { return show_lifetime_stats_; }
  void setShowLifetimeStats(bool v);
  int lifetimeDecisions() const { return history_db_.totalDecisions("Hero"); }
  int lifetimeRealHands() const noexcept { return lifetime_real_hands_; }
  QVariantMap leakReport() const { return leak_report_; }
  QVariantMap resultsReport() const { return results_report_; }
  QVariantMap hudStats() const { return hud_stats_; }
  QVariantMap explorerState() const { return explorer_state_; }
  QVariantList handReviews() const { return hand_reviews_; }
  QVariantList decisionHistory() const { return decision_history_; }
  QVariantList nodeEvStats() const { return node_ev_stats_; }
  QString statusBanner() const { return status_banner_; }
  bool isRedrilling() const noexcept { return is_redrilling_; }

  Q_INVOKABLE void startNewHand();
  Q_INVOKABLE void takeHeroAction(int actionIndex);
  Q_INVOKABLE void takeHeroHotkey(const QString& key);
  Q_INVOKABLE void rerollRng();
  Q_INVOKABLE void resetSessionStats();
  Q_INVOKABLE void redrillDecision(int historyIndex);
  Q_INVOKABLE void redrillRandomMistake();
  Q_INVOKABLE void undoDecision(int historyIndex = 0);
  Q_INVOKABLE void refreshLeakReport(int potTypeFilter = -1);
  Q_INVOKABLE void refreshResultsReport(int modeFilter = 1);
  Q_INVOKABLE void refreshHudStats(int modeFilter = 1);
  Q_INVOKABLE QVariantList getExplorerFlops() const;
  Q_INVOKABLE int resolveFlopQuery(const QString& query) const;
  Q_INVOKABLE void openExplorer(int flopIdx = -1, int potType = -1, bool compareMode = false);
  Q_INVOKABLE void openExplorerPreflop(int stackBb, int nodeIdx = 0);
  Q_INVOKABLE void openExplorerFromDecision(int historyIndex);
  Q_INVOKABLE QVariantMap currentPlo4ExplorerContext() const;
  Q_INVOKABLE void setExplorerFlop(int flopIdx);
  Q_INVOKABLE void setExplorerPotType(int pt);
  Q_INVOKABLE void swapExplorerStack(int targetStackBb);
  Q_INVOKABLE void setExplorerCompare(bool compare);
  Q_INVOKABLE void setExplorerComparePair(int leftPt, int rightPt);
  Q_INVOKABLE void explorerTakeAction(int actionIndex);
  Q_INVOKABLE void explorerJumpBreadcrumb(int depth);
  Q_INVOKABLE void explorerJumpStreet(int street, int nodeId = 0);
  Q_INVOKABLE void explorerSelectRunout(int cardId);
  Q_INVOKABLE QVariantList explorerCombosForCell(int cellIdx) const;
  Q_INVOKABLE QVariantList explorerCombosForCellInPot(int pt, int cellIdx) const;
  Q_INVOKABLE void drillLeakSpot(int drillSpot, int potTypeFilter = -1);
  int presolvePackSync(int pt, int max_flops = 50);

 signals:
  void settingsChanged();
  void stateChanged();
  void statsChanged();
  void leakReportChanged();
  void resultsReportChanged();
  void hudStatsChanged();
  void explorerChanged();

 private:
  struct StreetSpec {
    std::vector<float> oop_bets;
    std::vector<float> ip_bets;
    std::vector<float> oop_raises;
    std::vector<float> ip_raises;
    int max_raises = 1;
    bool add_allin = true;
    bool no_donk = false;
  };

  struct PotSpec {
    QString name;
    float pot = 21.0f;
    float stack = 89.5f;
    QString oop_range_file;
    QString ip_range_file;
    StreetSpec flop;
    StreetSpec turn;
    StreetSpec river;
  };

  struct TurnSolution {
    solver::Card turn_card = 0;
    solver::GameTree tree;
    std::vector<std::array<solver::Card, 2>> active_cards;
    std::vector<float> oop_active;
    std::vector<float> ip_active;
    std::vector<float> avg_strat;
    std::vector<float> villain_strat;  // Non-empty when experimental nodelock exploit is enabled
    std::vector<float> action_evs;
    double solve_ms = 0.0;
    bool from_buffer = false;
  };

  struct RiverSolution {
    solver::Card river_card = 0;
    solver::GameTree tree;
    solver::SortedRiverHands hands;
    std::vector<float> avg_strat;
    std::vector<float> villain_strat;  // Non-empty when experimental nodelock exploit is enabled
    solver::RiverActionEvResult evs;
    double solve_ms = 0.0;
  };

  struct PreflopAction {
    QString kind;
    QString label;
    std::array<double, 169> probs{};
  };

  struct PreflopNode {
    QString title;
    int acting_player = 1;  // 1=BTN, 0=BB
    double pot = 1.5;
    double oop_inv = 1.0;
    double ip_inv = 0.5;
    std::array<double, 169> reach{};
    std::vector<PreflopAction> actions;
  };

  struct ReplaySnapshot {
    int64_t db_row_id = -1;
    bool is_mistake = false;
    bool is_preflop = false;
    int pot_type = 0;
    int flop_idx = 0;
    int street = 0;
    int pf_node = 0;
    int32_t node_id = 0;
    int32_t flop_exit_nid = 0;
    int32_t turn_exit_nid = 0;
    int hero_player = 1;
    std::array<solver::Card, 2> hero_hand{};
    std::array<solver::Card, 2> villain_hand{};
    std::array<solver::Card, 5> full_board{};
    int board_len = 3;
    float street_pot_start = 21.0f;
    float street_stack_start = 89.5f;
    int street_aggressor = -1;
    double current_pot = 21.0;
    double hero_stack = 89.5;
    double villain_stack = 89.5;
    double hero_street_bet = 0.0;
    double villain_street_bet = 0.0;
    std::vector<float> oop_reach;
    std::vector<float> ip_reach;
    std::shared_ptr<CachedFlopSolution> flop_sol;
    std::shared_ptr<TurnSolution> turn_sol;
    std::shared_ptr<RiverSolution> river_sol;
    QVariantList action_log;
    QString villain_last_action;
    QString villain_last_action_color;
    QString hero_last_action;
    QString hero_last_action_color;
  };

  void buildFlopPool();
  void loadRangePacks();
  void loadPreflopSolution();
  QString diskCacheDir() const;
  QString turnCacheDir() const;
  QString diskCachePath(int pt, int flop_idx) const;
  QString turnCachePath(int pt, int flop_idx, int32_t exit_nid, solver::Card turn_card) const;
  std::shared_ptr<CachedFlopSolution> loadFlopFromDisk(int pt, int flop_idx);
  void saveFlopToDisk(const CachedFlopSolution& sol) const;
  std::shared_ptr<TurnSolution> loadTurnFromDisk(int pt, int flop_idx, int32_t exit_nid,
                                                 solver::Card turn_card, float pot, float stack,
                                                 int prev_aggressor) const;
  void saveTurnToDisk(int pt, int flop_idx, int32_t exit_nid, const TurnSolution& tsol) const;
  std::shared_ptr<TurnSolution> solveTurnJob(int pt, const std::array<solver::Card, 4>& tboard,
                                             float pot, float stack, int prev_aggressor,
                                             const std::vector<std::array<solver::Card, 2>>& prev_cards,
                                             const std::vector<float>& oop_reach,
                                             const std::vector<float>& ip_reach,
                                             bool use_exploit = false, int hero_player = 1,
                                             const OpponentProfile* opp_profile = nullptr) const;
  void ensureTurnBuffer(int pt, int flop_idx, int32_t exit_nid, float pot, float stack,
                        int prev_aggressor,
                        const std::vector<std::array<solver::Card, 2>>& prev_cards,
                        const std::vector<float>& oop_reach,
                        const std::vector<float>& ip_reach);
  PotSpec potSpec(int pt) const;
  std::shared_ptr<CachedFlopSolution> solveFlopSync(int pt, int flop_idx);
  void workerLoop();
  void enqueuePrefetch(int pt, int flop_idx);
  void onFlopReady(std::shared_ptr<CachedFlopSolution> sol);
  void onTurnReady(std::shared_ptr<TurnSolution> tsol);
  void onRiverReady(std::shared_ptr<RiverSolution> rsol);

  void startPreflopHand();
  void advancePreflopLoop();
  void takePreflopHeroAction(int actionIndex);
  void applyPreflopAction(int actionIndex, bool is_hero);
  void transitionPreflopToPostflop(int target_pt);

  void beginHandWithFlop(std::shared_ptr<CachedFlopSolution> sol, bool keep_existing_cards = false);
  void advanceGameLoop();
  bool isAtTargetDrillSpot(const solver::TreeNode& node) const;
  void applyAction(int action_idx, bool is_hero);
  void finishHandByFold(int folding_player);
  void finishHandByShowdown();
  void recordFinishedHand(bool went_to_showdown, int won_sd, double ev_equity);
  void scheduleAutoDealIfNeeded(int delay_ms = 600);
  void requestTurnSolve();
  void requestRiverSolve();
  void refreshLegalActions();
  int findActiveComboIndex(const std::vector<std::array<solver::Card, 2>>& cards,
                           const std::array<solver::Card, 2>& target) const;
  static int handToCell169(solver::Card c0, solver::Card c1) noexcept;
  static QString formatActionLabel(const solver::ActionInfo& act, float pot);
  static QString formatActionShort(const solver::ActionInfo& act, float pot);
  static QString actionColorHex(const solver::ActionInfo& act, float pot);
  int nextShuffledFlop(int pt, solver::CardMask forbidden = 0);

  int trainer_mode_ = 0;   // 0=Drill Mode, 1=Real Poker 100bb, 2=PLO4 Real 100bb, 3=PLO4 Preflop, 4=Real Poker 200bb
  int drill_spot_ = 0;     // 0=Full, 1=Flop, 2=Turn, 3=River, 4=Facing CBet, 5=Facing Turn Bet, 6=Facing River Bet, 7=River x/r
  int pot_type_ = 0;       // Default: 3BP
  int hero_pos_pref_ = 0;  // 0=Random, 1=BTN(IP), 2=BB(OOP)
  bool cached_only_ = true;
  bool buffer_turns_ = true;
  bool rng_grading_ = true;
  bool dual_rng_mode_ = false;
  bool auto_deal_ = true;
  bool exploit_villain_ = false;
  OpponentProfile opp_profile_;
  bool is_redrilling_ = false;
  double hand_ev_loss_bb_ = 0.0;
  double hand_start_stack_ = 100.0;
  bool hand_saw_flop_ = false;
  int lifetime_real_hands_ = 0;
  bool spot_reached_ = true;
  int spot_retry_count_ = 0;

  std::vector<PreflopNode> pf_nodes_;
  bool pf_loaded_ = false;
  std::vector<PreflopNode> pf_nodes_200_;
  bool pf_loaded_200_ = false;
  std::vector<PreflopNode> pf_nodes_50_;
  bool pf_loaded_50_ = false;
  std::vector<PreflopNode> pf_nodes_100l_;
  bool pf_loaded_100l_ = false;
  int cur_pf_node_ = 0;

  bool isRealNlheMode() const noexcept { return trainer_mode_ == 1 || trainer_mode_ == 4 || trainer_mode_ == 5 || trainer_mode_ == 6; }
  const std::vector<PreflopNode>& activeNlhePfNodes() const noexcept {
    if (trainer_mode_ == 4) return pf_nodes_200_;
    if (trainer_mode_ == 5) return pf_nodes_50_;
    if (trainer_mode_ == 6) return pf_nodes_100l_;
    return pf_nodes_;
  }
  bool activeNlhePfLoaded() const noexcept {
    if (trainer_mode_ == 4) return pf_loaded_200_;
    if (trainer_mode_ == 5) return pf_loaded_50_;
    if (trainer_mode_ == 6) return pf_loaded_100l_;
    return pf_loaded_;
  }
  double nlheStartStack() const noexcept {
    if (trainer_mode_ == 4) return 200.0;
    if (trainer_mode_ == 5) return 50.0;
    return 100.0;
  }

  bool has_1755_pack_ = false;
  std::vector<std::array<solver::Card, 3>> flop_pool_;
  std::vector<std::array<solver::Card, 3>> flop_pool_1755_;
  bool uses1755Pool(int pt) const noexcept { return has_1755_pack_ && (pt == 0 || pt == 1 || pt == 2); }
  const std::vector<std::array<solver::Card, 3>>& poolForPot(int pt) const noexcept {
    return uses1755Pool(pt) ? flop_pool_1755_ : flop_pool_;
  }
  int canonicalFlop1755Index(const std::array<solver::Card, 3>& b) const noexcept;
  std::array<std::vector<float>, 36> oop_ranges_1326_;
  std::array<std::vector<float>, 36> ip_ranges_1326_;
  bool ranges_loaded_ = false;

  // Background GPU/CPU solver thread + flop cache
  mutable std::mutex cache_mu_;
  std::map<std::pair<int, int>, std::shared_ptr<CachedFlopSolution>> flop_cache_;
  mutable std::mutex turn_seen_mu_;
  std::set<std::tuple<int, int, int32_t, int>> seen_turns_;
  std::set<std::tuple<int, int, int32_t, int>> queued_turns_;

  std::mutex queue_mu_;
  std::condition_variable queue_cv_;
  bool stop_worker_ = false;
  struct WorkItem {
    enum Kind { SolveFlop, PrefetchFlop, SolveTurn, PrefetchTurn, SolveRiver } kind = PrefetchFlop;
    int pot_type = 0;
    int flop_idx = 0;
    int32_t exit_nid = 0;
    uint64_t hand_seq = 0;
    // Turn / River job payload
    std::array<solver::Card, 5> board{};
    int board_len = 3;
    float pot = 0.0f;
    float stack = 0.0f;
    int prev_aggressor = -1;  // -1=none/chk-chk, 0=OOP, 1=IP
    std::vector<std::array<solver::Card, 2>> prev_cards;
    std::vector<float> oop_reach;
    std::vector<float> ip_reach;
    int hero_player = 1;
    bool use_exploit = false;
    OpponentProfile opp_profile;
  };
  std::deque<WorkItem> work_queue_;
  std::thread worker_;

  std::mt19937_64 rng_;
  std::array<std::vector<int>, 36> flop_bags_;
  uint64_t hand_seq_ = 0;

  // Active hand state
  bool busy_ = false;
  QString busy_text_;
  bool hand_active_ = false;
  bool hand_finished_ = false;
  bool waiting_for_hero_ = false;
  int current_street_ = 0;  // 0=Flop, 1=Turn, 2=River
  int hero_player_ = 1;     // 0=OOP(BB), 1=IP(BTN)
  std::array<solver::Card, 2> hero_hand_{};
  std::array<solver::Card, 2> villain_hand_{};
  std::array<solver::Card, 5> full_board_{};
  int board_len_ = 0;

  std::shared_ptr<CachedFlopSolution> cur_flop_;
  std::shared_ptr<TurnSolution> cur_turn_;
  std::shared_ptr<RiverSolution> cur_river_;

  struct Plo4FlopCache {
    int pot_type = 5;
    int flop_idx = 0;
    std::array<solver::Card, 3> board{};
    solver::GameTree flop_tree;
    solver::BetTreeConfig turn_cfg;
    solver::BetTreeConfig river_cfg;
    std::vector<int32_t> act_idx;
    std::vector<float> avg;
    std::vector<float> action_evs;
    std::vector<float> oop_w;
    std::vector<float> ip_w;
    std::vector<std::array<solver::Card, 4>> act_combos;
  };
  struct Plo4TurnSol {
    std::array<solver::Card, 4> board{};
    solver::GameTree tree;
    std::vector<int32_t> turn_to_full_colex;
    std::vector<std::array<solver::Card, 4>> act_combos;
    std::vector<float> avg;
    std::vector<float> evs;
    std::vector<float> oop_reach;
    std::vector<float> ip_reach;
  };
  struct Plo4RiverSol {
    std::array<solver::Card, 5> board{};
    solver::GameTree tree;
    std::vector<int32_t> compact_to_colex;
    std::vector<std::array<solver::Card, 4>> act_combos;
    std::vector<float> avg;
    std::vector<float> action_evs;
    std::vector<float> oop_reach;
    std::vector<float> ip_reach;
  };
  std::map<int, std::vector<float>> plo4_oop_270k_map_;
  std::map<int, std::vector<float>> plo4_ip_270k_map_;
  std::map<std::pair<int, int>, std::shared_ptr<Plo4FlopCache>> plo4_cache_;
  std::shared_ptr<Plo4FlopCache> plo4_cur_;
  std::shared_ptr<Plo4TurnSol> plo4_turn_;
  std::shared_ptr<Plo4RiverSol> plo4_river_;
  // PLO4 Real Poker 100bb Preflop state (from 8x A100 no-limp solve)
  bool plo4_pf_loaded_ = false;
  bool monker_pf_loaded_ = false;
  solver::PreflopGameTree plo4_pf_tree_;
  solver::PreflopGameTree monker_pf_tree_;
  solver::Plo4PreflopIsoMap plo4_pf_iso_;
  std::vector<float> plo4_pf_avg_;
  std::vector<float> monker_pf_avg_;
  std::vector<float> monker_pf_evs_;
  bool useMonkerPf() const noexcept {
    return (trainer_mode_ == 2 || trainer_mode_ == 3) && plo4_pf_monker_ && monker_pf_loaded_;
  }
  const solver::PreflopGameTree& activePfTree() const noexcept {
    return useMonkerPf() ? monker_pf_tree_ : plo4_pf_tree_;
  }
  const std::vector<float>& activePfAvg() const noexcept {
    return useMonkerPf() ? monker_pf_avg_ : plo4_pf_avg_;
  }
  int32_t plo4_pf_node_id_ = 0;
  int plo4_hero_canon_ = 0;
  int plo4_villain_canon_ = 0;
  int plo4_pf_drill_spot_ = 4;  // 0=BTN Open, 1=BB vs Open, 2=BTN vs 3B, 3=BB vs 4B, 4=Full Pre (BTN+BB)
  int plo4_pf_drill_band_ = 0;  // 0=All 100%, 1=Bottom 50%, 2=Bottom 30%, 3=Top 50%, 4=Mixed/Borderline
  bool plo4_pf_monker_ = true;  // true=Monker 5k (1,755 flops), false=Our No-Limp sim
  bool plo4_pf_hero_is_btn_ = true;
  bool plo4_prev_ip_agg_ = false;
  double plo4_hand_start_hero_stack_ = 100.0;
  int64_t plo4_last_transition_ms_ = 0;
  std::array<solver::Card, 4> plo4_hero_cards_{};
  std::array<solver::Card, 4> plo4_villain_cards_{};
  std::vector<float> plo4_oop_reach_;
  std::vector<float> plo4_ip_reach_;
  int plo4_hero_k_ = -1;
  int plo4_villain_k_ = -1;
  int32_t plo4_flop_exit_nid_ = 0;
  int32_t plo4_turn_exit_nid_ = 0;

  // Rolling per-node PLO4 Turn & River cache (target: 5 fresh unused runouts per node)
  struct Plo4TurnPrefetchJob {
    int flop_idx = 0;
    int32_t exit_nid = 0;
    float pot = 0.0f;
    float stack = 0.0f;
    std::array<solver::Card, 3> board{};
    std::vector<std::array<solver::Card, 4>> act_combos;
    std::vector<float> oop_r;
    std::vector<float> ip_r;
  };
  struct Plo4RiverPrefetchJob {
    int flop_idx = 0;
    int32_t flop_exit_nid = 0;
    solver::Card turn_card = 0;
    int32_t turn_exit_nid = 0;
    float pot = 0.0f;
    float stack = 0.0f;
    std::array<solver::Card, 4> tboard{};
    std::vector<std::array<solver::Card, 4>> act_combos;
    std::vector<float> oop_r;
    std::vector<float> ip_r;
  };
  std::mutex plo4_pool_mu_;
  std::mutex plo4_gpu_mu_;
  std::atomic<int> plo4_live_waiting_{0};
  std::condition_variable plo4_pool_cv_;
  bool plo4_stop_worker_ = false;
  std::thread plo4_worker_;
  std::map<std::pair<int, int32_t>, std::vector<std::shared_ptr<Plo4TurnSol>>> plo4_turn_pool_;
  std::set<std::tuple<int, int32_t, solver::Card>> plo4_used_turns_;
  std::map<std::tuple<int, int32_t, solver::Card, int32_t>, std::vector<std::shared_ptr<Plo4RiverSol>>> plo4_river_pool_;
  std::set<std::tuple<int, int32_t, solver::Card, int32_t, solver::Card>> plo4_used_rivers_;
  std::deque<Plo4TurnPrefetchJob> plo4_turn_queue_;
  std::deque<Plo4RiverPrefetchJob> plo4_river_queue_;
  void ensurePlo4WorkerStarted();
  void plo4WorkerLoop();
  std::shared_ptr<Plo4TurnSol> solvePlo4TurnSync(
      const std::array<solver::Card, 4>& tboard, float pot, float stack,
      const std::vector<std::array<solver::Card, 4>>& act_combos,
      const std::vector<float>& oop_r, const std::vector<float>& ip_r,
      const std::array<solver::Card, 4>* keep_h = nullptr,
      const std::array<solver::Card, 4>* keep_v = nullptr);
  std::shared_ptr<Plo4RiverSol> solvePlo4RiverSync(
      const std::array<solver::Card, 5>& rboard, float pot, float stack,
      const std::vector<std::array<solver::Card, 4>>& act_combos,
      const std::vector<float>& oop_r, const std::vector<float>& ip_r,
      const std::array<solver::Card, 4>* keep_h = nullptr,
      const std::array<solver::Card, 4>* keep_v = nullptr);
  void enqueuePlo4TurnRefill(int fi, int32_t exit_nid, float pot, float stack,
                             const std::array<solver::Card, 3>& board,
                             const std::vector<std::array<solver::Card, 4>>& act_combos,
                             const std::vector<float>& oop_r, const std::vector<float>& ip_r,
                             int target_fresh = 5);
  void enqueuePlo4RiverRefill(int fi, int32_t flop_exit_nid, solver::Card tc, int32_t turn_exit_nid,
                              float pot, float stack, const std::array<solver::Card, 4>& tboard,
                              const std::vector<std::array<solver::Card, 4>>& act_combos,
                              const std::vector<float>& oop_r, const std::vector<float>& ip_r,
                              int target_fresh = 5);
  void prefetchPlo4FlopExits(const std::shared_ptr<Plo4FlopCache>& sol);
  void prefetchPlo4TurnExits(const std::shared_ptr<Plo4TurnSol>& tsol);
  void ensurePlo4RangesLoaded(int pt);
  void ensurePlo4PreflopLoaded();
  void ensureMonkerPreflopLoaded();
  std::shared_ptr<Plo4FlopCache> loadPlo4Flop(int pt, int fi);
  void startNewPlo4Hand();
  void startPlo4RealHand();
  void advancePlo4PreflopUntilHero();
  void takePlo4PreflopHeroAction(int actionIndex);
  void enterPlo4PostflopFromPreflop(int target_pt);
  void recordPlo4HandResult(bool saw_flop, bool went_to_showdown, int won_sd, double net_bb, double ev_bb);
  void advancePlo4UntilHero();
  void takePlo4HeroAction(int actionIndex);
  void transitionPlo4ToTurn(float pot, float stack);
  void transitionPlo4ToRiver(float pot, float stack);
  void finishPlo4Showdown();

  int32_t cur_node_id_ = 0;
  int32_t flop_exit_nid_ = 0;
  int32_t turn_exit_nid_ = 0;
  int street_aggressor_ = -1;  // -1=none, 0=OOP, 1=IP
  float street_pot_start_ = 21.0f;
  float street_stack_start_ = 89.5f;
  std::vector<float> cur_oop_reach_;
  std::vector<float> cur_ip_reach_;

  QStringList hero_cards_str_;
  QStringList villain_cards_str_;
  QStringList board_cards_str_;
  double current_pot_ = 21.0;
  double hero_stack_ = 89.5;
  double villain_stack_ = 89.5;
  double hero_street_bet_ = 0.0;
  double villain_street_bet_ = 0.0;
  int rng_value_ = 50;
  int rng_size_value_ = 50;
  QString villain_last_action_;
  QString villain_last_action_color_;
  QString hero_last_action_;
  QString hero_last_action_color_;
  QVariantList legal_actions_;
  QVariantList action_log_;
  QVariantMap last_feedback_;
  bool has_feedback_ = false;
  QString hand_result_text_;
  QString status_banner_;

  // Session stats
  int hands_played_ = 0;
  int decisions_graded_ = 0;
  int correct_count_ = 0;
  int blunder_count_ = 0;
  double total_ev_loss_bb_ = 0.0;
  int ev_graded_count_ = 0;
  QVariantList decision_history_;
  QVariantList node_ev_stats_;
  std::deque<ReplaySnapshot> replay_snapshots_;

  void loadStatsFromDb();
  void refreshNodeEvStats();

  PokerHistoryDb history_db_;
  int64_t session_id_ = 0;
  int64_t session_stats_since_ts_ = 0;
  bool show_lifetime_stats_ = true;
  QVariantMap leak_report_;
  QVariantMap results_report_;
  void rebuildExplorerState();
  QVariantMap buildExplorerPanel(int pt, int flop_idx, const QStringList& action_path);
  QVariantMap buildStreetExplorerPanel();

  QVariantMap hud_stats_;
  QVariantMap explorer_state_;
  int exp_flop_idx_ = 0;
  int exp_pot_type_ = 0;
  int exp_left_pt_ = 0;
  int exp_right_pt_ = 4;
  bool exp_compare_ = false;
  int exp_street_ = 0;
  int32_t exp_node_id_ = 0;
  int32_t exp_flop_exit_nid_ = 0;
  int32_t exp_turn_exit_nid_ = 0;
  std::array<solver::Card, 5> exp_board_{};
  int exp_hero_cell_ = -1;
  QString exp_hero_combo_str_;
  bool exp_awaiting_runout_ = false;
  int32_t exp_pending_exit_nid_ = -1;
  std::shared_ptr<CachedFlopSolution> exp_flop_sol_;
  std::shared_ptr<TurnSolution> exp_turn_sol_;
  std::shared_ptr<RiverSolution> exp_river_sol_;
  float exp_turn_pot_ = 0.0f;
  float exp_turn_stack_ = 0.0f;
  int exp_turn_agg_ = -1;
  float exp_riv_pot_ = 0.0f;
  float exp_riv_stack_ = 0.0f;
  int exp_riv_agg_ = -1;
  QStringList exp_action_path_;
  QStringList exp_turn_action_path_;
  QStringList exp_river_action_path_;

  struct ExpCompareSlot {
    int pt = -1;
    int flop_idx = -1;
    int32_t flop_exit_nid = -1;
    int32_t turn_exit_nid = -1;
    solver::Card turn_card = 0;
    solver::Card river_card = 0;
    std::shared_ptr<CachedFlopSolution> flop_sol;
    std::shared_ptr<TurnSolution> turn_sol;
    std::shared_ptr<RiverSolution> river_sol;
    float turn_pot = 0.0f;
    float turn_stack = 0.0f;
    int turn_agg = -1;
    float riv_pot = 0.0f;
    float riv_stack = 0.0f;
    int riv_agg = -1;
    int32_t cur_nid = 0;
  };
  mutable std::map<int, ExpCompareSlot> exp_cmp_slots_;
  QVariantMap buildCompareStreetPanel(int pt);

  QVariantList hand_reviews_;
};

}  // namespace studio
