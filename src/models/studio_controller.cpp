#include "models/studio_controller.hpp"

#include <QColor>
#include <QTime>
#include <algorithm>
#include <cmath>
#include <limits>

#include "solver_engine/range_parser.hpp"

namespace studio {

StudioController::StudioController(QObject* parent) : QObject(parent) {
  qRegisterMetaType<SolveRequest>("studio::SolveRequest");
  qRegisterMetaType<std::shared_ptr<const SolveSnapshot>>(
      "std::shared_ptr<const studio::SolveSnapshot>");

  worker_ = new SolverWorker();
  worker_->moveToThread(&worker_thread_);
  connect(&worker_thread_, &QThread::finished, worker_, &QObject::deleteLater);
  connect(this, &StudioController::dispatchSolve, worker_, &SolverWorker::runSolve,
          Qt::QueuedConnection);
  connect(worker_, &SolverWorker::snapshotReady, this, &StudioController::onSnapshotReady,
          Qt::QueuedConnection);
  connect(worker_, &SolverWorker::solveFailed, this, &StudioController::onSolveFailed,
          Qt::QueuedConnection);
  worker_thread_.start();

  appendLog("Solver Studio initialized (CUDA RTX 5070 Ti + C++23 engine ready).");
  estimateTree();
}

StudioController::~StudioController() {
  if (worker_) worker_->requestCancel();
  worker_thread_.quit();
  worker_thread_.wait();
}

void StudioController::appendLog(const QString& msg) {
  QString ts = QTime::currentTime().toString("HH:mm:ss");
  solver_log_.push_back(QString("[%1] %2").arg(ts, msg));
  if (solver_log_.size() > 200) solver_log_.removeFirst();
  emit logChanged();
}

void StudioController::clearLog() {
  solver_log_.clear();
  emit logChanged();
}

void StudioController::createNewTree(bool isPlo4, int street, const QString& templateName) {
  stopSolve();
  is_plo4_ = isPlo4;
  start_street_ = std::clamp(street, 0, 2);
  snapshot_.reset();
  node_view_.reset();
  tree_path_.assign(1, 0);
  selected_made_ = -1;
  selected_nlhe_row_ = -1;
  selected_nlhe_col_ = -1;
  blocker_mask_ = 0;
  search_query_.clear();
  error_text_.clear();

  if (isPlo4) {
    if (templateName == "empty") {
      board_str_ = "";
      oop_range_str_ = "AA, KK, QQ";
      ip_range_str_ = "AA, KK, JJ";
      pot_ = 100.0;
      stack_ = 100.0;
    } else {
      const QString pid = (templateName == "srp") ? "plo4_srp_co_bb" : "plo4_3bp_btn_bb";
      if (const auto* sp = preset_library_.findSpotPreset(pid)) {
        oop_range_str_ = sp->oop_range;
        ip_range_str_ = sp->ip_range;
        pot_ = sp->pot;
        stack_ = sp->stack;
        board_str_ = sp->board_river.left((start_street_ == 0) ? 6 : (start_street_ == 1 ? 8 : 10));
      }
    }
    max_iterations_ = 250;
  } else {
    if (templateName == "empty") {
      board_str_ = "";
      oop_range_str_ = "AA-TT, AKs, AKo";
      ip_range_str_ = "AA-TT, AKs, AKo";
      pot_ = 100.0;
      stack_ = 100.0;
    } else {
      const QString pid = (templateName == "srp") ? "hunl_srp" : "hunl_3bp_pio";
      if (const auto* sp = preset_library_.findSpotPreset(pid)) {
        oop_range_str_ = sp->oop_range;
        ip_range_str_ = sp->ip_range;
        pot_ = sp->pot;
        stack_ = sp->stack;
        board_str_ = sp->board_river.left((start_street_ == 0) ? 6 : (start_street_ == 1 ? 8 : 10));
      }
    }
    max_iterations_ = 400;
  }

  tree_created_ = true;
  active_mode_ = 0;
  emit treeCreatedChanged();
  emit activeModeChanged();
  emit presetsChanged();
  emit configChanged();
  emit solveStateChanged();
  emit filterStateChanged();
  estimateTree();
  appendLog(QString("Created new %1 tree (%2).")
                .arg(is_plo4_ ? "PLO4" : "NLHE",
                     start_street_ == 0 ? "Flop" : (start_street_ == 1 ? "Turn" : "River")));
}

void StudioController::applySpotPreset(const QString& presetId) {
  const auto* sp = preset_library_.findSpotPreset(presetId);
  if (!sp || sp->is_plo4 != is_plo4_) return;
  oop_range_str_ = sp->oop_range;
  ip_range_str_ = sp->ip_range;
  pot_ = sp->pot;
  stack_ = sp->stack;
  emit configChanged();
  estimateTree();
  appendLog(QString("Loaded spot preset: %1 (Pot %2, Stack %3)")
                .arg(sp->name)
                .arg(pot_, 0, 'f', 1)
                .arg(stack_, 0, 'f', 1));
}

void StudioController::saveCustomRangePreset(const QString& name) {
  preset_library_.saveCustomRange(name, range_editor_.rangeString(), is_plo4_);
  emit presetsChanged();
  appendLog(QString("Saved custom range preset: %1").arg(name.trimmed()));
}

void StudioController::returnToLauncher() {
  stopSolve();
  tree_created_ = false;
  active_mode_ = 0;
  emit treeCreatedChanged();
  emit activeModeChanged();
}

void StudioController::setNavSection(int s) {
  s = std::clamp(s, 0, 4);
  if (nav_section_ == s) return;
  nav_section_ = s;
  emit navSectionChanged();
}

bool StudioController::hasBetChip(int street, bool isIp, int pct) const {
  const QString& s = (street == 0) ? (isIp ? ip_flop_bets_ : oop_flop_bets_)
                   : (street == 1) ? (isIp ? ip_turn_bets_ : oop_turn_bets_)
                                   : (isIp ? ip_river_bets_ : oop_river_bets_);
  for (float v : parseSizingList(s)) {
    if (std::abs(static_cast<int>(std::round(v * 100.0f)) - pct) <= 1) return true;
  }
  return false;
}

QVariantList StudioController::betChipsFor(int street, bool isIp) const {
  const QString& s = (street == 0) ? (isIp ? ip_flop_bets_ : oop_flop_bets_)
                   : (street == 1) ? (isIp ? ip_turn_bets_ : oop_turn_bets_)
                                   : (isIp ? ip_river_bets_ : oop_river_bets_);
  QVariantList out;
  for (float v : parseSizingList(s)) {
    out.push_back(static_cast<int>(std::round(v * 100.0f)));
  }
  return out;
}

void StudioController::addBetChip(int street, bool isIp, double pct) {
  int p = static_cast<int>(std::round(pct));
  if (p < 1 || p > 1000) return;
  QString& target = (street == 0) ? (isIp ? ip_flop_bets_ : oop_flop_bets_)
                  : (street == 1) ? (isIp ? ip_turn_bets_ : oop_turn_bets_)
                                  : (isIp ? ip_river_bets_ : oop_river_bets_);
  std::vector<int> vals;
  bool exists = false;
  for (float v : parseSizingList(target)) {
    int cur = static_cast<int>(std::round(v * 100.0f));
    if (cur == p) exists = true;
    vals.push_back(cur);
  }
  if (!exists) vals.push_back(p);
  std::sort(vals.begin(), vals.end());
  QStringList parts;
  for (int v : vals) parts.push_back(QString::number(v));
  target = parts.join(", ");
  emit configChanged();
  estimateTree();
}

void StudioController::removeBetChip(int street, bool isIp, int pct) {
  QString& target = (street == 0) ? (isIp ? ip_flop_bets_ : oop_flop_bets_)
                  : (street == 1) ? (isIp ? ip_turn_bets_ : oop_turn_bets_)
                                  : (isIp ? ip_river_bets_ : oop_river_bets_);
  std::vector<int> vals;
  for (float v : parseSizingList(target)) {
    int cur = static_cast<int>(std::round(v * 100.0f));
    if (cur != pct) vals.push_back(cur);
  }
  if (vals.empty()) return;  // Keep at least one sizing active
  QStringList parts;
  for (int v : vals) parts.push_back(QString::number(v));
  target = parts.join(", ");
  emit configChanged();
  estimateTree();
}

QVariantList StudioController::raiseChipsFor(int street) const {
  const QString& s = (street == 0) ? flop_raises_ : (street == 1 ? turn_raises_ : oop_raises_);
  QVariantList out;
  for (float v : parseSizingList(s)) {
    out.push_back(static_cast<int>(std::round(v * 100.0f)));
  }
  return out;
}

void StudioController::addRaiseChip(int street, double pct) {
  int p = static_cast<int>(std::round(pct));
  if (p < 1 || p > 1000) return;
  QString& target = (street == 0) ? flop_raises_ : (street == 1 ? turn_raises_ : oop_raises_);
  std::vector<int> vals;
  bool exists = false;
  for (float v : parseSizingList(target)) {
    int cur = static_cast<int>(std::round(v * 100.0f));
    if (cur == p) exists = true;
    vals.push_back(cur);
  }
  if (!exists) vals.push_back(p);
  std::sort(vals.begin(), vals.end());
  QStringList parts;
  for (int v : vals) parts.push_back(QString::number(v));
  target = parts.join(", ");
  if (street == 2) ip_raises_ = target;
  emit configChanged();
  estimateTree();
}

void StudioController::removeRaiseChip(int street, int pct) {
  QString& target = (street == 0) ? flop_raises_ : (street == 1 ? turn_raises_ : oop_raises_);
  std::vector<int> vals;
  for (float v : parseSizingList(target)) {
    int cur = static_cast<int>(std::round(v * 100.0f));
    if (cur != pct) vals.push_back(cur);
  }
  QStringList parts;
  for (int v : vals) parts.push_back(QString::number(v));
  target = parts.join(", ");
  if (street == 2) ip_raises_ = target;
  emit configChanged();
  estimateTree();
}

void StudioController::toggleBetChip(int street, bool isIp, int pct) {
  QString& target = (street == 0) ? (isIp ? ip_flop_bets_ : oop_flop_bets_)
                  : (street == 1) ? (isIp ? ip_turn_bets_ : oop_turn_bets_)
                                  : (isIp ? ip_river_bets_ : oop_river_bets_);
  std::vector<int> vals;
  bool found = false;
  for (float v : parseSizingList(target)) {
    int p = static_cast<int>(std::round(v * 100.0f));
    if (std::abs(p - pct) <= 1) {
      found = true;
    } else {
      vals.push_back(p);
    }
  }
  if (!found) vals.push_back(pct);
  if (vals.empty()) vals.push_back(pct);  // Keep at least one sizing active
  std::sort(vals.begin(), vals.end());
  QStringList parts;
  for (int p : vals) parts.push_back(QString::number(p));
  target = parts.join(", ");
  emit configChanged();
  estimateTree();
}

void StudioController::setActiveMode(int mode) {
  if (active_mode_ == mode) return;
  active_mode_ = mode;
  emit activeModeChanged();
}

void StudioController::setStartStreet(int s) {
  s = std::clamp(s, 0, 2);
  if (start_street_ == s) return;
  start_street_ = s;
  const int max_chars = (start_street_ == 0) ? 6 : (start_street_ == 1 ? 8 : 10);
  if (board_str_.size() > max_chars) board_str_ = board_str_.left(max_chars);
  emit configChanged();
  estimateTree();
}

void StudioController::setBoardStr(const QString& s) {
  if (board_str_ == s) return;
  board_str_ = s;
  emit configChanged();
  estimateTree();
}

void StudioController::setOopRangeStr(const QString& s) {
  if (oop_range_str_ == s) return;
  oop_range_str_ = s;
  emit configChanged();
}

void StudioController::setIpRangeStr(const QString& s) {
  if (ip_range_str_ == s) return;
  ip_range_str_ = s;
  emit configChanged();
}

void StudioController::setPot(double v) {
  if (std::abs(pot_ - v) < 1e-6) return;
  pot_ = v;
  emit configChanged();
  estimateTree();
}

void StudioController::setStack(double v) {
  if (std::abs(stack_ - v) < 1e-6) return;
  stack_ = v;
  emit configChanged();
  estimateTree();
}

void StudioController::setAllinThresholdPct(double v) {
  if (std::abs(allin_threshold_pct_ - v) < 1e-6) return;
  allin_threshold_pct_ = std::clamp(v, 10.0, 100.0);
  emit configChanged();
}

void StudioController::setAddAllin(bool v) {
  if (add_allin_ == v) return;
  add_allin_ = v;
  emit configChanged();
}

void StudioController::setMaxRaises(int v) {
  v = std::clamp(v, 1, 6);
  if (max_raises_ == v) return;
  max_raises_ = v;
  emit configChanged();
}

void StudioController::setRakePct(double v) {
  if (std::abs(rake_pct_ - v) < 1e-6) return;
  rake_pct_ = std::clamp(v, 0.0, 20.0);
  emit configChanged();
}

void StudioController::setRakeCap(double v) {
  if (std::abs(rake_cap_ - v) < 1e-6) return;
  rake_cap_ = std::max(0.0, v);
  emit configChanged();
}

void StudioController::setOopFlopBets(const QString& s) {
  if (oop_flop_bets_ == s) return;
  oop_flop_bets_ = s;
  emit configChanged();
}
void StudioController::setOopTurnBets(const QString& s) {
  if (oop_turn_bets_ == s) return;
  oop_turn_bets_ = s;
  emit configChanged();
}
void StudioController::setOopRiverBets(const QString& s) {
  if (oop_river_bets_ == s) return;
  oop_river_bets_ = s;
  emit configChanged();
}
void StudioController::setFlopRaises(const QString& s) {
  if (flop_raises_ == s) return;
  flop_raises_ = s;
  emit configChanged();
}
void StudioController::setTurnRaises(const QString& s) {
  if (turn_raises_ == s) return;
  turn_raises_ = s;
  emit configChanged();
}
void StudioController::setOopRaises(const QString& s) {
  if (oop_raises_ == s) return;
  oop_raises_ = s;
  emit configChanged();
}
void StudioController::setIpFlopBets(const QString& s) {
  if (ip_flop_bets_ == s) return;
  ip_flop_bets_ = s;
  emit configChanged();
}
void StudioController::setIpTurnBets(const QString& s) {
  if (ip_turn_bets_ == s) return;
  ip_turn_bets_ = s;
  emit configChanged();
}
void StudioController::setIpRiverBets(const QString& s) {
  if (ip_river_bets_ == s) return;
  ip_river_bets_ = s;
  emit configChanged();
}
void StudioController::setIpRaises(const QString& s) {
  if (ip_raises_ == s) return;
  ip_raises_ = s;
  emit configChanged();
}

void StudioController::setTargetAccuracyPct(double v) {
  if (std::abs(target_accuracy_pct_ - v) < 1e-6) return;
  target_accuracy_pct_ = std::clamp(v, 0.005, 5.0);
  emit configChanged();
}

void StudioController::setMaxIterations(int v) {
  v = std::clamp(v, 20, 5000);
  if (max_iterations_ == v) return;
  max_iterations_ = v;
  emit configChanged();
}

QStringList StudioController::boardCards() const {
  QString clean = board_str_;
  clean.remove(' ');
  clean.remove(',');
  clean.remove('-');
  QStringList out;
  for (int i = 0; i + 1 < clean.size() && out.size() < 5; i += 2) {
    out.push_back(clean.mid(i, 2));
  }
  return out;
}

void StudioController::toggleBoardCard(const QString& cardToken) {
  QStringList cards = boardCards();
  const int max_cards = (start_street_ == 0) ? 3 : (start_street_ == 1 ? 4 : 5);
  int idx = cards.indexOf(cardToken);
  if (idx >= 0) {
    cards.removeAt(idx);
  } else if (cards.size() < max_cards) {
    cards.push_back(cardToken);
  }
  board_str_ = cards.join("");
  emit configChanged();
  estimateTree();
}

void StudioController::clearBoard() {
  board_str_.clear();
  emit configChanged();
  estimateTree();
}

std::vector<float> StudioController::parseSizingList(const QString& s) {
  std::vector<float> out;
  for (const QString& part : s.split(',', Qt::SkipEmptyParts)) {
    bool ok = false;
    double val = part.trimmed().toDouble(&ok);
    if (ok && val > 0.0) {
      out.push_back(static_cast<float>(val > 5.0 ? val / 100.0 : val));
    }
  }
  return out;
}

QString StudioController::nlheCellLabel(int row, int col) {
  static constexpr char kRanks[] = "AKQJT98765432";
  if (row < 0 || row >= 13 || col < 0 || col >= 13) return {};
  if (row == col) return QString(kRanks[row]) + QString(kRanks[col]);
  if (col > row) return QString(kRanks[row]) + QString(kRanks[col]) + "s";
  return QString(kRanks[col]) + QString(kRanks[row]) + "o";
}

void StudioController::openRangeEditor(const QString& role) {
  range_editor_.openFor(role, role == "IP" ? ip_range_str_ : oop_range_str_);
  emit rangeDialogRequested();
}

void StudioController::commitRangeEditor() {
  if (range_editor_.targetRole() == "IP") {
    ip_range_str_ = range_editor_.rangeString();
  } else {
    oop_range_str_ = range_editor_.rangeString();
  }
  emit configChanged();
  estimateTree();
}

void StudioController::estimateTree() {
  solver::BetTreeConfig cfg;
  cfg.initial_pot = static_cast<float>(pot_);
  cfg.effective_stack = static_cast<float>(stack_);
  cfg.oop_bet_sizes = parseSizingList(oop_river_bets_);
  if (cfg.oop_bet_sizes.empty()) cfg.oop_bet_sizes = {0.5f, 1.0f};
  cfg.ip_bet_sizes = parseSizingList(ip_river_bets_);
  if (cfg.ip_bet_sizes.empty()) cfg.ip_bet_sizes = {0.5f, 1.0f};
  cfg.oop_raise_sizes = parseSizingList(oop_raises_);
  if (cfg.oop_raise_sizes.empty()) cfg.oop_raise_sizes = {0.75f};
  cfg.ip_raise_sizes = parseSizingList(ip_raises_);
  if (cfg.ip_raise_sizes.empty()) cfg.ip_raise_sizes = {0.75f};
  cfg.allin_threshold = static_cast<float>(allin_threshold_pct_ / 100.0);
  cfg.add_allin = add_allin_;
  cfg.max_raises = max_raises_;
  cfg.rake_rate = static_cast<float>(rake_pct_ / 100.0);
  cfg.rake_cap = static_cast<float>(rake_cap_);

  solver::GameTree tree = solver::GameTree::build_river(cfg);
  est_action_nodes_ = static_cast<int>(tree.action_nodes.size());
  est_terminal_nodes_ =
      static_cast<int>(tree.showdown_nodes.size() + tree.fold_nodes.size());

  std::vector<float> oop_52;
  std::vector<float> ip_52;
  try {
    oop_52 = is_plo4_ ? solver::parse_plo4_range(oop_range_str_.toStdString())
                      : solver::parse_nlhe_range(oop_range_str_.toStdString());
    ip_52 = is_plo4_ ? solver::parse_plo4_range(ip_range_str_.toStdString())
                     : solver::parse_nlhe_range(ip_range_str_.toStdString());
    if (!error_text_.isEmpty()) {
      error_text_.clear();
      emit solveStateChanged();
    }
  } catch (const std::exception& e) {
    est_oop_combos_ = 0;
    est_ip_combos_ = 0;
    est_active_combos_ = 0;
    est_memory_mb_ = 0.0;
    est_summary_ = "Invalid range syntax";
    error_text_ = QString("Range syntax error: %1").arg(e.what());
    emit estimateChanged();
    emit solveStateChanged();
    return;
  }

  int oop_cnt = 0, ip_cnt = 0, union_cnt = 0;
  const size_t total_sz = oop_52.size();
  for (size_t i = 0; i < total_sz; ++i) {
    bool ho = oop_52[i] > 1e-6f;
    bool hi = ip_52[i] > 1e-6f;
    if (ho) ++oop_cnt;
    if (hi) ++ip_cnt;
    if (ho || hi) ++union_cnt;
  }

  // Approximate board card removal factor (47/52)^k when board is filled
  const double card_factor = is_plo4_ ? 0.658 : 0.815;
  est_oop_combos_ = static_cast<int>(std::round(oop_cnt * card_factor));
  est_ip_combos_ = static_cast<int>(std::round(ip_cnt * card_factor));
  est_active_combos_ = static_cast<int>(std::round(union_cnt * card_factor));

  // BF16 regrets + FP32 cum_strat + reach/cfv scratch (~8 bytes per edge * combo)
  const double bytes = static_cast<double>(tree.total_action_edges) *
                       static_cast<double>(std::max(1, est_active_combos_)) * 10.0;
  est_memory_mb_ = bytes / (1024.0 * 1024.0);
  est_summary_ = QString("%1 action nodes · %2 terminal · ~%3 MB")
                     .arg(est_action_nodes_)
                     .arg(est_terminal_nodes_)
                     .arg(est_memory_mb_, 0, 'f', 1);

  if (!is_plo4_) {
    oop_preview_editor_.applyFromText(oop_range_str_);
    ip_preview_editor_.applyFromText(ip_range_str_);
  }
  emit estimateChanged();
}

void StudioController::loadPreset(const QString& presetName, bool autoSolve) {
  if (presetName == "plo4_3bp") {
    is_plo4_ = true;
    start_street_ = 2;
    board_str_ = "AsKdTh7c2s";
    oop_range_str_ = "AA, KK, QQ, KQJT$ds, A**$ds";
    ip_range_str_ = "AA, KK, JJ, QJT9, AK**, A**$ds";
    pot_ = 100.0;
    stack_ = 150.0;
    oop_river_bets_ = "33, 75, 100";
    ip_river_bets_ = "33, 75, 100";
    oop_raises_ = "75";
    ip_raises_ = "75";
    max_iterations_ = 250;
  } else if (presetName == "nlhe_srp") {
    is_plo4_ = false;
    start_street_ = 2;
    board_str_ = "Jh8s4d2c9h";
    oop_range_str_ = "JJ-22, AJs-A2s, KQs-K9s, QJs-Q9s, JTs-J9s, T9s, 98s, 87s, 76s, AJo-ATo, KQo-KJo, QJo";
    ip_range_str_ = "AA-22, AKs-A2s, KQs-K7s, QJs-Q8s, JTs-J8s, T9s-T8s, 98s, 87s, 76s, AKo-ATo, KQo-KTo, QJo";
    pot_ = 55.0;
    stack_ = 175.0;
    oop_river_bets_ = "33, 75, 125";
    ip_river_bets_ = "33, 75, 125";
    oop_raises_ = "75";
    ip_raises_ = "75";
    max_iterations_ = 400;
  } else {
    is_plo4_ = false;
    start_street_ = 2;
    board_str_ = "KsQd7s4c2d";
    oop_range_str_ = "AA-77, AKs-ATs, KQs-KTs, QJs-QTs, JTs, T9s, AKo-AJo, KQo";
    ip_range_str_ = "QQ-66, AQs-A9s, KQs-KTs, QJs-QTs, JTs, T9s, 98s, 87s, AQo-AJo, KQo";
    pot_ = 80.0;
    stack_ = 140.0;
    oop_river_bets_ = "33, 75, 100";
    ip_river_bets_ = "33, 75, 100";
    oop_raises_ = "75";
    ip_raises_ = "75";
    max_iterations_ = 400;
  }
  tree_path_.assign(1, 0);
  selected_made_ = -1;
  selected_nlhe_row_ = -1;
  selected_nlhe_col_ = -1;
  blocker_mask_ = 0;
  search_query_.clear();
  tree_created_ = true;
  emit treeCreatedChanged();
  emit configChanged();
  emit filterStateChanged();
  estimateTree();
  appendLog(QString("Loaded preset: %1 (%2, board %3)")
                .arg(presetName, is_plo4_ ? "PLO4" : "NLHE", board_str_));
  if (autoSolve) startSolve();
}

void StudioController::startSolve() {
  if (worker_) worker_->requestCancel();
  error_text_.clear();
  convergence_points_.clear();
  solving_ = true;
  emit solveStateChanged();

  estimateTree();
  appendLog(QString("Building %1 tree on %2 (Pot %3, Stack %4)...")
                .arg(is_plo4_ ? "PLO4" : "NLHE", board_str_)
                .arg(pot_, 0, 'f', 0)
                .arg(stack_, 0, 'f', 0));

  SolveRequest req;
  req.is_plo4 = is_plo4_;
  req.start_street = start_street_;
  req.board_str = board_str_.toStdString();
  req.oop_range_str = oop_range_str_.toStdString();
  req.ip_range_str = ip_range_str_.toStdString();
  req.pot = static_cast<float>(pot_);
  req.stack = static_cast<float>(stack_);
  req.oop_flop_bets = parseSizingList(oop_flop_bets_);
  req.oop_turn_bets = parseSizingList(oop_turn_bets_);
  req.oop_bet_sizes = parseSizingList(oop_river_bets_);
  req.ip_flop_bets = parseSizingList(ip_flop_bets_);
  req.ip_turn_bets = parseSizingList(ip_turn_bets_);
  req.ip_bet_sizes = parseSizingList(ip_river_bets_);
  req.flop_raises = parseSizingList(flop_raises_);
  req.turn_raises = parseSizingList(turn_raises_);
  req.raise_sizes = parseSizingList(oop_raises_);
  req.allin_threshold = static_cast<float>(allin_threshold_pct_ / 100.0);
  req.add_allin = add_allin_;
  req.max_raises = max_raises_;
  req.rake_rate = static_cast<float>(rake_pct_ / 100.0);
  req.rake_cap = static_cast<float>(rake_cap_);
  req.target_iterations = max_iterations_;
  req.target_exploitability_pct = static_cast<float>(target_accuracy_pct_);
  emit dispatchSolve(req);
}

void StudioController::stopSolve() {
  if (worker_) worker_->requestCancel();
  if (solving_) {
    solving_ = false;
    appendLog("Solve stopped by user.");
    emit solveStateChanged();
  }
}

void StudioController::onSnapshotReady(std::shared_ptr<const SolveSnapshot> snap) {
  snapshot_ = std::move(snap);
  solving_ = !snapshot_->converged;
  error_text_.clear();
  if (tree_path_.empty() ||
      tree_path_.back() >= static_cast<int32_t>(snapshot_->tree.nodes.size()) ||
      snapshot_->tree.nodes[static_cast<size_t>(tree_path_.back())].type !=
          solver::NodeType::Action) {
    tree_path_.assign(1, 0);
  }
  if (snapshot_->iteration > 0 && snapshot_->exploitability_pct > 0.0) {
    convergence_points_.push_back({snapshot_->iteration, snapshot_->exploitability_pct});
  }
  appendLog(QString("Iter %1 | dEV: %2% pot | OOP EV: %3 | IP EV: %4 | %5 ms%6")
                .arg(snapshot_->iteration)
                .arg(snapshot_->exploitability_pct, 0, 'f', 4)
                .arg(snapshot_->oop_ev, 0, 'f', 2)
                .arg(snapshot_->ip_ev, 0, 'f', 2)
                .arg(snapshot_->elapsed_ms, 0, 'f', 0)
                .arg(snapshot_->converged ? "  [DONE]" : ""));
  emit solveStateChanged();
  rebuildNodeView();
}

void StudioController::onSolveFailed(const QString& err) {
  solving_ = false;
  error_text_ = err;
  appendLog("ERROR: " + err);
  emit solveStateChanged();
}

void StudioController::navigateToAction(int actionIndex) {
  if (!snapshot_ || !node_view_) return;
  if (actionIndex < 0 || actionIndex >= static_cast<int>(node_view_->actions.size())) return;
  int32_t child = node_view_->actions[static_cast<size_t>(actionIndex)].child_node_id;
  if (child < 0 || child >= static_cast<int32_t>(snapshot_->tree.nodes.size())) return;
  if (snapshot_->tree.nodes[static_cast<size_t>(child)].type != solver::NodeType::Action) return;
  tree_path_.push_back(child);
  rebuildNodeView();
}

void StudioController::navigateToBreadcrumb(int depth) {
  if (depth < 0 || depth >= static_cast<int>(tree_path_.size())) return;
  tree_path_.resize(static_cast<size_t>(depth + 1));
  rebuildNodeView();
}

void StudioController::selectMadeCategory(int madeBucket) {
  selected_made_ = (selected_made_ == madeBucket) ? -1 : madeBucket;
  selected_nlhe_row_ = -1;
  selected_nlhe_col_ = -1;
  applyComboFilter();
}

void StudioController::selectNlheCell(int row, int col) {
  selected_nlhe_row_ = row;
  selected_nlhe_col_ = col;
  selected_made_ = -1;
  applyComboFilter();
}

void StudioController::toggleBlockerFlag(int flagBit) {
  blocker_mask_ ^= flagBit;
  applyComboFilter();
}

void StudioController::setSearchQuery(const QString& q) {
  if (search_query_ == q) return;
  search_query_ = q;
  applyComboFilter();
}

void StudioController::setSortMode(int m) {
  if (sort_mode_ == m) return;
  sort_mode_ = m;
  applyComboFilter();
}

void StudioController::clearFilters() {
  selected_made_ = -1;
  selected_nlhe_row_ = -1;
  selected_nlhe_col_ = -1;
  blocker_mask_ = 0;
  search_query_.clear();
  applyComboFilter();
}

QString StudioController::activeFilterSummary() const {
  QStringList parts;
  if (selected_nlhe_row_ >= 0 && selected_nlhe_col_ >= 0) {
    parts.push_back(nlheCellLabel(selected_nlhe_row_, selected_nlhe_col_));
  }
  if (selected_made_ >= 0) {
    parts.push_back(QString::fromLatin1(
        solver::made_bucket_name(static_cast<solver::MadeBucket>(selected_made_))));
  }
  if (blocker_mask_ & solver::kBlockNutFlush) parts.push_back("Blocks Nut Flush");
  if (blocker_mask_ & solver::kBlockTopSet) parts.push_back("Blocks Top Set");
  if (blocker_mask_ & solver::kBlockNutStraight) parts.push_back("Blocks Nut Straight");
  if (!search_query_.trimmed().isEmpty()) parts.push_back("\"" + search_query_.trimmed() + "\"");
  return parts.isEmpty() ? "All Hands in Range" : parts.join(" · ");
}

void StudioController::setHoveredNlheCell(int row, int col) {
  QVariantMap info;
  if (node_view_ && row >= 0 && row < 13 && col >= 0 && col < 13) {
    const auto& cell = node_view_->nlhe_grid[static_cast<size_t>(row)][static_cast<size_t>(col)];
    info["valid"] = (cell.combo_count > 0);
    info["label"] = nlheCellLabel(row, col);
    info["combos"] = cell.reach_sum;
    info["ev"] = static_cast<double>(cell.avg_ev);
    QVariantList acts;
    for (int a = 0; a < node_view_->num_actions; ++a) {
      QVariantMap am;
      am["label"] = QString::fromStdString(node_view_->actions[static_cast<size_t>(a)].label);
      am["freq"] = static_cast<double>(cell.action_freq[static_cast<size_t>(a)]);
      const auto& rgb = node_view_->actions[static_cast<size_t>(a)].rgb;
      am["color"] = QColor(rgb[0], rgb[1], rgb[2]).name();
      acts.push_back(am);
    }
    info["actions"] = acts;
  } else {
    info["valid"] = false;
  }
  hovered_cell_info_ = info;
  emit hoverInfoChanged();
}

void StudioController::selectCombo(int sortedIdx) {
  QVariantMap out;
  if (!snapshot_ || !node_view_ || sortedIdx < 0 || sortedIdx >= snapshot_->active_combos) {
    selected_combo_detail_ = out;
    emit selectedComboChanged();
    return;
  }

  const auto& snap = *snapshot_;
  const int n = snap.active_combos;
  const int anode = node_view_->action_node_id;
  const int na = node_view_->num_actions;
  const int32_t edge_off = snap.tree.node_edge_offset[static_cast<size_t>(anode)];

  const int k = snap.k;
  const uint32_t packed = snap.combo_cards[static_cast<size_t>(sortedIdx)];
  std::array<solver::Card, 4> cards{};
  for (int i = 0; i < k; ++i) {
    cards[static_cast<size_t>(i)] = static_cast<solver::Card>((packed >> (i * 8)) & 0xFF);
  }
  std::sort(cards.begin(), cards.begin() + k, [](solver::Card a, solver::Card b) {
    if (solver::card_rank(a) != solver::card_rank(b))
      return solver::card_rank(a) > solver::card_rank(b);
    return solver::card_suit(a) > solver::card_suit(b);
  });
  QStringList card_strs;
  for (int i = 0; i < k; ++i) {
    card_strs.push_back(QString::fromStdString(solver::card_to_str(cards[static_cast<size_t>(i)])));
  }

  out["valid"] = true;
  out["cards"] = card_strs;
  out["made"] = QString::fromLatin1(
      solver::made_bucket_name(snap.semantic.made[static_cast<size_t>(sortedIdx)]));
  out["weight"] = static_cast<double>(snap.hero_reach[static_cast<size_t>(anode) * n + sortedIdx]);
  out["ev"] = static_cast<double>(snap.node_ev[static_cast<size_t>(anode) * n + sortedIdx]);

  QVariantList acts;
  for (int a = 0; a < na; ++a) {
    QVariantMap am;
    am["label"] = QString::fromStdString(node_view_->actions[static_cast<size_t>(a)].label);
    am["freq"] =
        static_cast<double>(snap.avg_strategy[static_cast<size_t>(edge_off + a) * n + sortedIdx]);
    am["ev"] =
        static_cast<double>(snap.action_ev[static_cast<size_t>(edge_off + a) * n + sortedIdx]);
    const auto& rgb = node_view_->actions[static_cast<size_t>(a)].rgb;
    am["color"] = QColor(rgb[0], rgb[1], rgb[2]).name();
    acts.push_back(am);
  }
  out["actions"] = acts;
  selected_combo_detail_ = out;
  emit selectedComboChanged();
}

void StudioController::applyComboFilter() {
  combo_table_model_.setFilter(selected_made_, selected_nlhe_row_, selected_nlhe_col_,
                               static_cast<uint8_t>(blocker_mask_), search_query_, sort_mode_);
  emit filterStateChanged();
  if (combo_table_model_.rowCount() > 0) {
    selectCombo(combo_table_model_.sortedIdxAt(0));
  }
}

void StudioController::rebuildNodeView() {
  if (!snapshot_) return;

  const auto& snap = *snapshot_;
  const int32_t tnode_id = tree_path_.empty() ? 0 : tree_path_.back();
  const auto& tnode = snap.tree.nodes[static_cast<size_t>(tnode_id)];
  if (tnode.type != solver::NodeType::Action) return;

  const int32_t anode_id = tnode.action_node_id;
  const int na = tnode.num_actions;
  const int n = snap.active_combos;
  const int32_t edge_off = snap.tree.node_edge_offset[static_cast<size_t>(anode_id)];

  const float* strat_ptr =
      snap.avg_strategy.data() + static_cast<size_t>(edge_off) * static_cast<size_t>(n);
  const float* aev_ptr =
      snap.action_ev.data() + static_cast<size_t>(edge_off) * static_cast<size_t>(n);
  const float* ev_ptr =
      snap.node_ev.data() + static_cast<size_t>(anode_id) * static_cast<size_t>(n);
  const float* reach_ptr =
      snap.hero_reach.data() + static_cast<size_t>(anode_id) * static_cast<size_t>(n);

  auto view = std::make_shared<NodeViewData>();
  view->tree_node_id = tnode_id;
  view->action_node_id = anode_id;
  view->acting_player = tnode.player;
  view->pot = tnode.pot;
  view->eff_stack = std::max(0.0f, snap.tree.config.effective_stack - tnode.invested[tnode.player]);
  view->num_actions = na;
  view->snapshot = snapshot_;

  double total_reach = 0.0;
  float min_ev = std::numeric_limits<float>::max();
  float max_ev = std::numeric_limits<float>::lowest();
  for (int i = 0; i < n; ++i) {
    if (reach_ptr[i] > 1e-6f) {
      total_reach += reach_ptr[i];
      min_ev = std::min(min_ev, ev_ptr[i]);
      max_ev = std::max(max_ev, ev_ptr[i]);
    }
  }
  view->total_reach = total_reach;
  view->min_ev = (total_reach > 0.0) ? min_ev : 0.0f;
  view->max_ev = (total_reach > 0.0) ? max_ev : tnode.pot;

  view->actions.resize(static_cast<size_t>(na));
  int bet_idx = 0;
  QVariantList q_actions;
  for (int a = 0; a < na; ++a) {
    const auto& ainfo = snap.tree.actions[static_cast<size_t>(tnode.action_offset + a)];
    auto rgb = action_color_rgb(ainfo.kind, bet_idx);
    if (ainfo.kind == solver::ActionInfo::Kind::Bet ||
        ainfo.kind == solver::ActionInfo::Kind::Raise) {
      ++bet_idx;
    }

    double fsum = 0.0;
    double evsum = 0.0;
    for (int i = 0; i < n; ++i) {
      const double w = static_cast<double>(reach_ptr[i]) *
                       static_cast<double>(strat_ptr[static_cast<size_t>(a) * n + i]);
      fsum += w;
      evsum += w * static_cast<double>(aev_ptr[static_cast<size_t>(a) * n + i]);
    }

    ActionSummary sum;
    sum.label = snap.tree.action_label(ainfo);
    sum.kind = ainfo.kind;
    sum.amount = ainfo.amount;
    sum.child_node_id = ainfo.child;
    sum.weighted_combos = fsum;
    sum.range_freq = total_reach > 1e-12 ? static_cast<float>(fsum / total_reach) : 0.0f;
    sum.avg_ev = fsum > 1e-12 ? static_cast<float>(evsum / fsum) : 0.0f;
    sum.rgb = rgb;
    view->actions[static_cast<size_t>(a)] = sum;

    QVariantMap m;
    m["label"] = QString::fromStdString(sum.label);
    m["freq"] = static_cast<double>(sum.range_freq);
    m["combos"] = sum.weighted_combos;
    m["ev"] = static_cast<double>(sum.avg_ev);
    m["color"] = QColor(rgb[0], rgb[1], rgb[2]).name();
    m["isTerminal"] =
        (ainfo.child < 0 ||
         snap.tree.nodes[static_cast<size_t>(ainfo.child)].type != solver::NodeType::Action);
    q_actions.push_back(m);
  }
  current_actions_ = q_actions;

  if (!snap.is_plo4) {
    for (int r = 0; r < 13; ++r) {
      for (int c = 0; c < 13; ++c) {
        view->nlhe_grid[r][c].max_possible_combos = (r == c) ? 6.0 : (c > r ? 4.0 : 12.0);
      }
    }
    std::array<std::array<double, 13>, 13> ev_acc{};
    std::array<std::array<std::array<double, 8>, 13>, 13> freq_acc{};
    for (int i = 0; i < n; ++i) {
      const double w = reach_ptr[i];
      if (w <= 1e-6) continue;
      const uint32_t packed = snap.combo_cards[static_cast<size_t>(i)];
      solver::Card c0 = static_cast<solver::Card>(packed & 0xFF);
      solver::Card c1 = static_cast<solver::Card>((packed >> 8) & 0xFF);
      int r0 = 12 - solver::card_rank(c0);
      int r1 = 12 - solver::card_rank(c1);
      bool suited = (solver::card_suit(c0) == solver::card_suit(c1));
      int hi = std::min(r0, r1);
      int lo = std::max(r0, r1);
      int row = suited ? hi : lo;
      int col = suited ? lo : hi;

      auto& cell = view->nlhe_grid[row][col];
      cell.combo_count += 1;
      cell.reach_sum += w;
      ev_acc[row][col] += w * ev_ptr[i];
      for (int a = 0; a < na; ++a) {
        freq_acc[row][col][a] += w * strat_ptr[static_cast<size_t>(a) * n + i];
      }
    }
    for (int r = 0; r < 13; ++r) {
      for (int c = 0; c < 13; ++c) {
        auto& cell = view->nlhe_grid[r][c];
        if (cell.reach_sum > 1e-9) {
          cell.avg_ev = static_cast<float>(ev_acc[r][c] / cell.reach_sum);
          for (int a = 0; a < na; ++a) {
            cell.action_freq[a] = static_cast<float>(freq_acc[r][c][a] / cell.reach_sum);
          }
        }
      }
    }
  }

  constexpr int kNumMade = static_cast<int>(solver::MadeBucket::kCount);
  std::array<int, kNumMade> cat_count{};
  std::array<double, kNumMade> cat_reach{};
  std::array<double, kNumMade> cat_ev{};
  std::array<std::array<double, 8>, kNumMade> cat_freq{};

  for (int i = 0; i < n; ++i) {
    const double w = reach_ptr[i];
    if (w <= 1e-6) continue;
    int m = static_cast<int>(snap.semantic.made[static_cast<size_t>(i)]);
    cat_count[m] += 1;
    cat_reach[m] += w;
    cat_ev[m] += w * ev_ptr[i];
    for (int a = 0; a < na; ++a) {
      cat_freq[m][a] += w * strat_ptr[static_cast<size_t>(a) * n + i];
    }
  }

  QVariantList q_cats;
  for (int m = kNumMade - 1; m >= 0; --m) {
    if (cat_count[m] == 0 || cat_reach[m] <= 1e-6) continue;
    CategoryRow row;
    row.made_bucket = m;
    row.name = solver::made_bucket_name(static_cast<solver::MadeBucket>(m));
    row.combo_count = cat_count[m];
    row.reach_sum = cat_reach[m];
    row.range_share = total_reach > 1e-9 ? (cat_reach[m] / total_reach) : 0.0;
    row.avg_ev = static_cast<float>(cat_ev[m] / cat_reach[m]);

    QVariantList freqs;
    QVariantList colors;
    for (int a = 0; a < na; ++a) {
      row.action_freq[a] = static_cast<float>(cat_freq[m][a] / cat_reach[m]);
      freqs.push_back(static_cast<double>(row.action_freq[a]));
      const auto& rgb = view->actions[static_cast<size_t>(a)].rgb;
      colors.push_back(QColor(rgb[0], rgb[1], rgb[2]).name());
    }
    view->categories.push_back(row);

    QVariantMap cm;
    cm["madeBucket"] = m;
    cm["name"] = QString::fromStdString(row.name);
    cm["combos"] = row.reach_sum;
    cm["rangeShare"] = row.range_share;
    cm["ev"] = static_cast<double>(row.avg_ev);
    cm["freqs"] = freqs;
    cm["colors"] = colors;
    q_cats.push_back(cm);
  }
  category_rows_ = q_cats;

  QVariantList crumbs;
  for (size_t d = 0; d < tree_path_.size(); ++d) {
    QVariantMap cm;
    if (d == 0) {
      cm["label"] = (snap.start_street == 0) ? "Flop Root"
                  : (snap.start_street == 1 ? "Turn Root" : "River Root");
      cm["actor"] = "OOP";
    } else {
      const int32_t parent_id = tree_path_[d - 1];
      const int32_t cur_id = tree_path_[d];
      const auto& pnode = snap.tree.nodes[static_cast<size_t>(parent_id)];
      QString lbl = "Action";
      for (int a = 0; a < pnode.num_actions; ++a) {
        const auto& ai = snap.tree.actions[static_cast<size_t>(pnode.action_offset + a)];
        if (ai.child == cur_id) {
          lbl = QString::fromStdString(snap.tree.action_label(ai));
          break;
        }
      }
      cm["label"] = lbl;
      cm["actor"] = (pnode.player == 0) ? "OOP" : "IP";
    }
    cm["depth"] = static_cast<int>(d);
    crumbs.push_back(cm);
  }
  breadcrumbs_ = crumbs;

  node_view_ = std::move(view);
  combo_table_model_.setNodeView(node_view_);
  applyComboFilter();
  emit nodeViewChanged();
}

}  // namespace studio
