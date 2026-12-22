#include "models/plo4_explorer_model.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>
#include <unordered_map>

#include "solver_engine/hand_eval.hpp"
#include "solver_engine/plo4_cache_io.hpp"
#include "solver_engine/range_parser.hpp"
#include "solver_engine/river_solver.hpp"
#include "solver_engine/turn_solver.hpp"

namespace studio {

namespace {

constexpr const char* kRankChars = "23456789TJQKA";
constexpr const char* kSuitChars = "cdhs";
constexpr const char* kSuitSyms[4] = {"♣", "♦", "♥", "♠"};

QString formatPlo4HandPretty(const std::array<solver::Card, 4>& cc) {
  std::array<solver::Card, 4> s = cc;
  std::sort(s.begin(), s.end(), [](solver::Card a, solver::Card b) {
    int ra = solver::card_rank(a), rb = solver::card_rank(b);
    if (ra != rb) return ra > rb;
    return solver::card_suit(a) > solver::card_suit(b);
  });
  QString out;
  for (int i = 0; i < 4; ++i) {
    if (i > 0) out += QLatin1Char(' ');
    out += QLatin1Char(kRankChars[solver::card_rank(s[i])]);
    out += QString::fromUtf8(kSuitSyms[solver::card_suit(s[i])]);
  }
  return out;
}

QStringList formatPlo4CardsList(const std::array<solver::Card, 4>& cc) {
  std::array<solver::Card, 4> s = cc;
  std::sort(s.begin(), s.end(), [](solver::Card a, solver::Card b) {
    int ra = solver::card_rank(a), rb = solver::card_rank(b);
    if (ra != rb) return ra > rb;
    return solver::card_suit(a) > solver::card_suit(b);
  });
  QStringList out;
  out.reserve(4);
  for (int i = 0; i < 4; ++i) {
    out << QString::fromStdString(solver::card_to_str(s[i]));
  }
  return out;
}

QString actionColorForKind(solver::ActionInfo::Kind kind, float frac) {
  switch (kind) {
    case solver::ActionInfo::Kind::Fold: return QStringLiteral("#4B5563");
    case solver::ActionInfo::Kind::Check: return QStringLiteral("#10B981");
    case solver::ActionInfo::Kind::Call: return QStringLiteral("#22C55E");
    case solver::ActionInfo::Kind::AllIn: return QStringLiteral("#9333EA");
    case solver::ActionInfo::Kind::Bet:
      if (frac <= 0.40f) return QStringLiteral("#3B82F6");
      if (frac <= 0.65f) return QStringLiteral("#F59E0B");
      return QStringLiteral("#EF4444");
    case solver::ActionInfo::Kind::Raise:
      if (frac <= 0.60f) return QStringLiteral("#F97316");
      return QStringLiteral("#DC2626");
  }
  return QStringLiteral("#6B7280");
}

QString pfActionColor(solver::PreflopAction::Kind kind) {
  switch (kind) {
    case solver::PreflopAction::Kind::Fold: return QStringLiteral("#4B5563");
    case solver::PreflopAction::Kind::Check: return QStringLiteral("#10B981");
    case solver::PreflopAction::Kind::Call: return QStringLiteral("#22C55E");
    case solver::PreflopAction::Kind::Raise: return QStringLiteral("#F59E0B");
    case solver::PreflopAction::Kind::AllIn: return QStringLiteral("#DC2626");
  }
  return QStringLiteral("#6B7280");
}

QString pfActionLabel(const solver::PreflopAction& pa) {
  switch (pa.kind) {
    case solver::PreflopAction::Kind::Fold: return QStringLiteral("Fold");
    case solver::PreflopAction::Kind::Check: return QStringLiteral("Check");
    case solver::PreflopAction::Kind::Call: return QStringLiteral("Call");
    case solver::PreflopAction::Kind::Raise:
      return QString("Raise %1bb").arg(QString::number(pa.raise_to, 'f', 1));
    case solver::PreflopAction::Kind::AllIn: return QStringLiteral("All-In");
  }
  return QStringLiteral("Act");
}

QString actionLabelForInfo(const solver::ActionInfo& ai, float pot) {
  switch (ai.kind) {
    case solver::ActionInfo::Kind::Fold: return QStringLiteral("Fold");
    case solver::ActionInfo::Kind::Check: return QStringLiteral("Check");
    case solver::ActionInfo::Kind::Call: return QStringLiteral("Call");
    case solver::ActionInfo::Kind::AllIn: return QStringLiteral("All-In");
    case solver::ActionInfo::Kind::Bet: {
      int pct = (pot > 0.01f) ? static_cast<int>(std::round(100.0f * ai.amount / pot)) : 0;
      return QString("Bet %1%").arg(pct);
    }
    case solver::ActionInfo::Kind::Raise:
      return QString("Raise %1bb").arg(QString::number(ai.amount, 'f', 1));
  }
  return QStringLiteral("Act");
}

int trainerPtFromPack(int packType) {
  if (packType == 1) return 6;  // SRP
  if (packType == 3) return 7;  // 4BP
  return 5;                     // 3BP
}

int packFromTrainerPt(int pt) {
  if (pt == 6) return 1;
  if (pt == 7) return 3;
  return 2;
}

QString solvedDirForPack(int packType) {
  if (packType == 1) return QStringLiteral("/home/jneuv/plo4_100bb_nolimp/srp/solved");
  if (packType == 3) return QStringLiteral("/home/jneuv/plo4_100bb_nolimp/4bp/solved");
  return QStringLiteral("/home/jneuv/plo4_100bb_nolimp/3bp/solved");
}

QString cacheDirPath() {
  return QDir::homePath() + QStringLiteral("/.cache/solver-studio/plo4_nolimp_cache");
}

std::string classifyTex8(const std::array<solver::Card, 3>& b) {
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

std::vector<float> parsePctCsv(const std::string& s) {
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

void loadPackTreeConfigs(int packType, const std::array<solver::Card, 3>& board,
                         solver::BetTreeConfig& fcfg, solver::BetTreeConfig& tcfg,
                         solver::BetTreeConfig& rcfg) {
  if (packType == 1) {  // SRP
    fcfg.initial_pot = 6.0f;
    fcfg.effective_stack = 97.0f;
    fcfg.oop_bet_sizes = {};
    fcfg.ip_bet_sizes = {0.33f, 0.50f, 1.0f};
    fcfg.oop_raise_sizes = {0.50f, 1.0f};
    fcfg.ip_raise_sizes = {0.50f, 1.0f};
    fcfg.max_raises = 3;
    fcfg.add_allin = false;
    fcfg.allin_threshold = 0.67f;

    tcfg = fcfg;
    tcfg.oop_bet_sizes = {0.33f, 0.50f, 1.0f};
    tcfg.max_raises = 4;
    tcfg.no_donk = true;

    rcfg = tcfg;
    rcfg.max_raises = 3;

    const std::string tex = classifyTex8(board);
    std::ifstream ifs("/home/jneuv/monker_5k_plo4_ranges/srp_heuristics.tsv");
    if (ifs) {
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
    tcfg.max_raises = 4;
  } else if (packType == 3) {  // 4BP
    fcfg.initial_pot = 54.0f;
    fcfg.effective_stack = 73.0f;
    fcfg.oop_bet_sizes = {0.33f, 0.50f, 1.0f};
    fcfg.ip_bet_sizes = {0.33f, 0.50f, 1.0f};
    fcfg.oop_raise_sizes = {0.50f, 1.0f};
    fcfg.ip_raise_sizes = {0.50f, 1.0f};
    fcfg.max_raises = 3;
    fcfg.add_allin = false;
    fcfg.allin_threshold = 0.67f;
    tcfg = fcfg;
    tcfg.max_raises = 4;
    rcfg = fcfg;
    rcfg.oop_bet_sizes = {0.33f, 0.50f, 1.0f};
    rcfg.ip_bet_sizes = {0.50f, 1.0f};
    rcfg.oop_raise_sizes = {1.0f};
    rcfg.ip_raise_sizes = {1.0f};
  } else {  // 3BP
    fcfg.initial_pot = 18.0f;
    fcfg.effective_stack = 91.0f;
    fcfg.oop_bet_sizes = {0.33f, 0.50f, 1.0f};
    fcfg.ip_bet_sizes = {0.33f, 0.50f, 1.0f};
    fcfg.oop_raise_sizes = {0.41f, 1.0f};
    fcfg.ip_raise_sizes = {0.41f, 1.0f};
    fcfg.max_raises = 3;
    fcfg.add_allin = false;
    fcfg.allin_threshold = 0.67f;
    tcfg = fcfg;
    tcfg.max_raises = 4;
    rcfg = fcfg;
    rcfg.oop_bet_sizes = {0.33f, 0.50f, 1.0f};
    rcfg.ip_bet_sizes = {0.50f, 1.0f};
    rcfg.oop_raise_sizes = {1.0f};
    rcfg.ip_raise_sizes = {1.0f};
  }
}

bool loadPackRanges270k(int packType, std::vector<float>& oop, std::vector<float>& ip) {
  std::string oop_path, ip_path;
  const std::string base = "/home/jneuv/plo4_100bb_nolimp_preflop/ranges_pruned/";
  if (packType == 1) {
    oop_path = base + "SRP_oop_bb.plorng";
    ip_path = base + "SRP_ip_btn.plorng";
  } else if (packType == 3) {
    oop_path = base + "4BP_oop_bb.plorng";
    ip_path = base + "4BP_ip_btn.plorng";
  } else {
    oop_path = base + "3BP_oop_bb.plorng";
    ip_path = base + "3BP_ip_btn.plorng";
  }
  auto load_one = [](const std::string& p, std::vector<float>& dst) -> bool {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return false;
    uint32_t magic = 0, cnt = 0;
    ifs.read(reinterpret_cast<char*>(&magic), 4);
    ifs.read(reinterpret_cast<char*>(&cnt), 4);
    if (!ifs || magic != 0x504C4F34u || cnt != 270725u) return false;
    dst.resize(cnt);
    ifs.read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(cnt * 4));
    return static_cast<bool>(ifs);
  };
  return load_one(oop_path, oop) && load_one(ip_path, ip);
}

uint64_t parseHeroHandMask(const QString& s) {
  QString clean;
  for (QChar ch : s) {
    if (!ch.isSpace()) clean += ch;
  }
  if (clean.size() != 8) return 0;
  uint64_t m = 0;
  for (int i = 0; i < 4; ++i) {
    std::string tok = clean.mid(i * 2, 2).toStdString();
    solver::Card c = solver::parse_card(tok);
    if (c >= 52) return 0;
    m |= (1ULL << c);
  }
  return m;
}

uint8_t computePreflopClassFlags(const std::array<solver::Card, 4>& cc) {
  int r[4] = {solver::card_rank(cc[0]), solver::card_rank(cc[1]),
              solver::card_rank(cc[2]), solver::card_rank(cc[3])};
  int s[4] = {solver::card_suit(cc[0]), solver::card_suit(cc[1]),
              solver::card_suit(cc[2]), solver::card_suit(cc[3])};
  std::sort(r, r + 4);
  int sc[4] = {};
  for (int i = 0; i < 4; ++i) sc[s[i]]++;
  int pairs_s = 0;
  for (int i = 0; i < 4; ++i) if (sc[i] >= 2) pairs_s++;
  bool ds = (pairs_s == 2);
  bool rb = (sc[0] == 1 && sc[1] == 1 && sc[2] == 1 && sc[3] == 1);
  bool ss = (!ds && !rb);

  bool has_aa = (r[2] == 12 && r[3] == 12);
  bool has_kk = ((r[2] == 11 && r[3] == 11) || (r[1] == 11 && r[2] == 11));
  bool has_pair = (r[0] == r[1] || r[1] == r[2] || r[2] == r[3]);
  bool rundown = (!has_pair && (r[3] - r[0] <= 5));
  bool broadway = (r[0] >= 8);
  bool suited_ace = false;
  for (int i = 0; i < 4; ++i) {
    if (solver::card_rank(cc[i]) == 12 && sc[solver::card_suit(cc[i])] >= 2) suited_ace = true;
  }

  uint8_t f = 0;
  if (has_aa) f |= (1u << 0);
  if (has_kk) f |= (1u << 1);
  if (has_pair && !has_aa && !has_kk) f |= (1u << 2);
  if (ds) f |= (1u << 3);
  if (ss) f |= (1u << 4);
  if (rb) f |= (1u << 5);
  if (rundown) f |= (1u << 6);
  if (broadway || suited_ace) f |= (1u << 7);
  return f;
}

const char* preflopClassName(int idx) {
  static constexpr const char* kNames[8] = {
      "AAxx", "KKxx", "QQ-22 Pairs", "Double-Suited",
      "Single-Suited", "Rainbow", "Rundowns", "Broadways / Suited A",
  };
  return (idx >= 0 && idx < 8) ? kNames[idx] : "All";
}

QString blockerNamesFromMask(uint8_t b) {
  if (b == 0) return QString();
  QStringList parts;
  if (b & solver::kBlockNutFlush) parts << QStringLiteral("NF-Blk");
  if (b & solver::kBlock2ndFlush) parts << QStringLiteral("2F-Blk");
  if (b & solver::kBlockTopSet) parts << QStringLiteral("Top-Blk");
  if (b & solver::kBlockNutStraight) parts << QStringLiteral("Str-Blk");
  return parts.join(QStringLiteral(" · "));
}

uint32_t evalPlo4Best5(const std::array<solver::Card, 4>& cc, const solver::Card* bd, int blen) {
  uint32_t best = 0;
  for (int hi = 0; hi < 4; ++hi) {
    for (int hj = hi + 1; hj < 4; ++hj) {
      for (int b0 = 0; b0 < blen - 2; ++b0) {
        for (int b1 = b0 + 1; b1 < blen - 1; ++b1) {
          for (int b2 = b1 + 1; b2 < blen; ++b2) {
            uint32_t s = solver::eval_5cards(cc[hi], cc[hj], bd[b0], bd[b1], bd[b2]);
            if (s > best) best = s;
          }
        }
      }
    }
  }
  return best;
}

// Compute straight draw outs on a 3- or 4-card board using exactly 2 hole cards + 3 board cards
int countPlo4StraightOuts(const std::array<solver::Card, 4>& cc, const solver::Card* bd, int blen) {
  uint16_t bmask = 0;
  for (int i = 0; i < blen; ++i) {
    int r = solver::card_rank(bd[i]);
    bmask |= static_cast<uint16_t>(1u << (r + 1));
    if (r == 12) bmask |= 1u;  // Ace-low
  }
  // Precompute all 2-card hole rank bitmasks
  uint16_t hpairs[6];
  int np = 0;
  for (int i = 0; i < 4; ++i) {
    for (int j = i + 1; j < 4; ++j) {
      int r0 = solver::card_rank(cc[i]), r1 = solver::card_rank(cc[j]);
      if (r0 == r1) continue;
      uint16_t m = static_cast<uint16_t>((1u << (r0 + 1)) | (1u << (r1 + 1)));
      if (r0 == 12 || r1 == 12) m |= 1u;
      hpairs[np++] = m;
    }
  }
  int outs = 0;
  for (int cand = 0; cand < 13; ++cand) {
    uint16_t cb = static_cast<uint16_t>(1u << (cand + 1));
    if (cand == 12) cb |= 1u;
    if ((bmask & cb) != 0) continue;  // Rank already on board
    uint16_t nb = static_cast<uint16_t>(bmask | cb);
    bool makes = false;
    for (int p = 0; p < np && !makes; ++p) {
      for (int low = 0; low <= 9; ++low) {
        uint16_t w = static_cast<uint16_t>(0x1Fu << low);
        uint16_t hm = static_cast<uint16_t>(hpairs[p] & w);
        if (__builtin_popcount(hm) != 2) continue;
        uint16_t need = static_cast<uint16_t>(w ^ hm);
        if ((nb & need) == need) {
          makes = true;
          break;
        }
      }
    }
    if (makes) outs += 4;  // ~4 cards of this rank (subtracting blockers approx)
  }
  return outs;
}

}  // namespace

// =============================================================================
// Plo4ComboTableModel
// =============================================================================

Plo4ComboTableModel::Plo4ComboTableModel(QObject* parent) : QAbstractListModel(parent) {}

int Plo4ComboTableModel::rowCount(const QModelIndex& parent) const {
  if (parent.isValid()) return 0;
  return static_cast<int>(rows_.size());
}

QHash<int, QByteArray> Plo4ComboTableModel::roleNames() const {
  return {
      {HandRole, "handStr"},
      {CardsListRole, "cardsList"},
      {WeightRole, "weight"},
      {ComboCountRole, "comboCount"},
      {FreqsRole, "freqs"},
      {BestEvRole, "bestEv"},
      {EvDiffRole, "evDiff"},
      {MadeCatRole, "madeCat"},
      {DrawCatRole, "drawCat"},
      {BlockersRole, "blockers"},
      {IsHeroHandRole, "isHeroHand"},
  };
}

QVariant Plo4ComboTableModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(rows_.size())) {
    return {};
  }
  const auto& r = rows_[static_cast<size_t>(index.row())];
  switch (role) {
    case HandRole: return r.hand_str;
    case CardsListRole: return r.cards_list;
    case WeightRole: return r.weight;
    case ComboCountRole: return r.combo_count;
    case BestEvRole: return static_cast<double>(r.best_ev);
    case EvDiffRole: return static_cast<double>(r.ev_diff);
    case MadeCatRole: return QString::fromUtf8(solver::made_bucket_name(static_cast<solver::MadeBucket>(r.made_bucket)));
    case DrawCatRole: return QString::fromUtf8(solver::draw_bucket_name(static_cast<solver::DrawBucket>(r.draw_bucket)));
    case BlockersRole: return blockerNamesFromMask(r.blockers);
    case IsHeroHandRole: return r.is_hero_hand;
    case FreqsRole: {
      QVariantList fl;
      fl.reserve(r.num_actions);
      for (int a = 0; a < r.num_actions; ++a) {
        QVariantMap m;
        m["pct"] = static_cast<double>(r.freqs[a] * 100.0f);
        m["ev"] = static_cast<double>(r.evs[a]);
        m["hasEv"] = has_evs_;
        m["label"] = (a < action_labels_.size()) ? action_labels_[a] : QString();
        m["color"] = (a < action_colors_.size()) ? action_colors_[a] : QStringLiteral("#6B7280");
        fl.push_back(m);
      }
      return fl;
    }
    default: return {};
  }
}

void Plo4ComboTableModel::setRows(std::vector<Plo4ComboDisplayRow> rows, QStringList actionLabels,
                                  QStringList actionColors, bool hasEvs) {
  beginResetModel();
  rows_ = std::move(rows);
  action_labels_ = std::move(actionLabels);
  action_colors_ = std::move(actionColors);
  has_evs_ = hasEvs;
  endResetModel();
}

// =============================================================================
// Plo4ExplorerModel
// =============================================================================

Plo4ExplorerModel::Plo4ExplorerModel(QObject* parent) : QObject(parent) {
  refreshFlopList();
}

void Plo4ExplorerModel::ensureLoaded() {
  if (pack_type_ == 0) {
    if (!pf_loaded_ || node_combos_.empty()) {
      setPackType(0);
    }
    return;
  }
  if (!cur_flop_ || cur_flop_->pack_type != pack_type_ || node_combos_.empty()) {
    refreshFlopList();
    if (!all_flops_.empty()) {
      flop_index_ = all_flops_.front().index;
      loadFlop(pack_type_, flop_index_);
    }
  }
}

void Plo4ExplorerModel::setPackType(int pt) {
  if (pt < 0 || pt > 3) return;
  if (pack_type_ == pt && ((pt == 0 && pf_loaded_) || (pt > 0 && cur_flop_ && cur_flop_->pack_type == pt))) {
    return;
  }
  pack_type_ = pt;
  cur_turn_.reset();
  cur_river_.reset();
  flop_exit_nid_ = -1;
  turn_exit_nid_ = -1;
  turn_card_ = 255;
  river_card_ = 255;
  pending_uncached_card_ = -1;
  pending_uncached_label_.clear();
  clearFilters();

  if (pack_type_ == 0) {
    street_ = 0;
    pf_node_id_ = 0;
    crumb_stack_.clear();
    crumb_stack_.push_back({0, 0, QStringLiteral("Preflop Root"), 1.5});
    if (ensurePreflopLoaded()) {
      computeNodeState();
    } else {
      status_text_ = QStringLiteral("Preflop state not found at /home/jneuv/plo4_100bb_nolimp_preflop/preflop_state.bin");
      emit stateChanged();
    }
    return;
  }

  refreshFlopList();
  if (!all_flops_.empty()) {
    flop_index_ = all_flops_.front().index;
    loadFlop(pack_type_, flop_index_);
  } else {
    cur_flop_.reset();
    node_combos_.clear();
    status_text_ = QStringLiteral("No solved flops synced yet for this pack.");
    rebuildFilteredView();
    emit stateChanged();
  }
}

void Plo4ExplorerModel::setFlopIndex(int fi) {
  if (pack_type_ == 0) return;
  if (cur_flop_ && cur_flop_->pack_type == pack_type_ && cur_flop_->flop_idx == fi && street_ == 1 && flop_node_id_ == 0) {
    return;
  }
  flop_index_ = fi;
  loadFlop(pack_type_, fi);
}

void Plo4ExplorerModel::setFlopFilter(const QString& f) {
  if (flop_filter_ == f) return;
  flop_filter_ = f;
  applyFlopFilter();
}

void Plo4ExplorerModel::refreshFlopList() {
  all_flops_.clear();
  if (pack_type_ == 0) {
    filtered_flop_list_.clear();
    emit flopListChanged();
    return;
  }
  const QString dir = solvedDirForPack(pack_type_);
  const QString cdir = cacheDirPath();
  const int tpt = trainerPtFromPack(pack_type_);

  // Count cached turns per flop
  std::unordered_map<int, int> cached_turn_cnt;
  QDir cd(cdir);
  for (const QString& fn : cd.entryList(QStringList{QString("pt%1_f*.pturn").arg(tpt)}, QDir::Files)) {
    int spt = 0, fi = -1;
    if (std::sscanf(fn.toUtf8().constData(), "pt%d_f%d_", &spt, &fi) == 2 && spt == tpt) {
      cached_turn_cnt[fi]++;
    }
  }

  for (int fi = 0; fi < 50; ++fi) {
    QString bp = QString("%1/flop_%2.plostr").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
    QString jp = QString("%1/flop_%2.json").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
    if (!QFileInfo::exists(bp) || !QFileInfo::exists(jp)) continue;
    QFile jf(jp);
    if (!jf.open(QIODevice::ReadOnly)) continue;
    const QJsonDocument jdoc = QJsonDocument::fromJson(jf.readAll());
    const std::string bstr = jdoc.object().value(QStringLiteral("board")).toString().toStdString();
    if (bstr.size() != 6) continue;
    FlopMeta fm;
    fm.index = fi;
    fm.board = {
        solver::parse_card(std::string_view(bstr.data(), 2)),
        solver::parse_card(std::string_view(bstr.data() + 2, 2)),
        solver::parse_card(std::string_view(bstr.data() + 4, 2)),
    };
    fm.board_str = QString::fromStdString(bstr);
    fm.board_cards = {
        QString::fromStdString(bstr.substr(0, 2)),
        QString::fromStdString(bstr.substr(2, 2)),
        QString::fromStdString(bstr.substr(4, 2)),
    };
    fm.texture = QString::fromStdString(classifyTex8(fm.board));
    fm.has_ev = QFileInfo::exists(QString("%1/flop_%2.ploev").arg(dir).arg(fi, 2, 10, QLatin1Char('0')));
    fm.cached_turns = cached_turn_cnt[fi];
    all_flops_.push_back(std::move(fm));
  }
  applyFlopFilter();
}

void Plo4ExplorerModel::applyFlopFilter() {
  filtered_flop_list_.clear();
  const QString q = flop_filter_.trimmed().toLower();
  for (const auto& fm : all_flops_) {
    if (!q.isEmpty()) {
      bool match = fm.board_str.toLower().contains(q) ||
                   fm.texture.toLower().contains(q) ||
                   QString::number(fm.index).contains(q);
      if (!match) continue;
    }
    QVariantMap m;
    m["index"] = fm.index;
    m["boardStr"] = fm.board_str;
    m["boardCards"] = fm.board_cards;
    m["texture"] = fm.texture;
    m["hasEv"] = fm.has_ev;
    m["cachedTurns"] = fm.cached_turns;
    filtered_flop_list_.push_back(m);
  }
  emit flopListChanged();
}

bool Plo4ExplorerModel::ensurePreflopLoaded() {
  if (pf_loaded_) return true;
  solver::PreflopTreeConfig cfg;
  cfg.sb = 0.5f;
  cfg.bb = 1.0f;
  cfg.effective_stack = 100.0f;
  cfg.open_size = 3.0f;
  cfg.allow_limp = false;
  cfg.rake_rate = 0.0f;
  cfg.rake_cap = 0.0f;
  pf_tree_ = solver::PreflopGameTree::build_hu_plo4(cfg);

  const std::string path = "/home/jneuv/plo4_100bb_nolimp_preflop/preflop_state.bin";
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs) return false;
  uint32_t magic = 0;
  int32_t it = 0, te = 0;
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&it), 4);
  ifs.read(reinterpret_cast<char*>(&te), 4);
  if (!ifs || magic != 0x5046434Bu || te != pf_tree_.total_action_edges) return false;

  const size_t total = static_cast<size_t>(te) * solver::kNumPlo4CanonicalHands;
  std::vector<float> regrets(total), cum(total);
  ifs.read(reinterpret_cast<char*>(regrets.data()), static_cast<std::streamsize>(total * 4));
  ifs.read(reinterpret_cast<char*>(cum.data()), static_cast<std::streamsize>(total * 4));
  if (!ifs) return false;

  pf_avg_.assign(total, 0.0f);
  const int C = solver::kNumPlo4CanonicalHands;
  for (size_t aid = 0; aid < pf_tree_.action_nodes.size(); ++aid) {
    const auto& nd = pf_tree_.nodes[static_cast<size_t>(pf_tree_.action_nodes[aid])];
    const int na = nd.num_actions;
    const size_t base = static_cast<size_t>(pf_tree_.node_edge_offset[aid]) * C;
    for (int h = 0; h < C; ++h) {
      float sum = 0.0f;
      for (int a = 0; a < na; ++a) sum += std::max(0.0f, cum[base + static_cast<size_t>(a) * C + h]);
      for (int a = 0; a < na; ++a) {
        pf_avg_[base + static_cast<size_t>(a) * C + h] =
            (sum > 1e-12f) ? (std::max(0.0f, cum[base + static_cast<size_t>(a) * C + h]) / sum)
                           : (1.0f / static_cast<float>(na));
      }
    }
  }

  // Extract one representative 4-card hand for each canonical index
  auto iso = solver::Plo4PreflopIsoMap::build();
  pf_canon_cards_.assign(C, {0, 1, 2, 3});
  std::vector<uint8_t> seen(C, 0);
  int idx = 0;
  for (int c3 = 3; c3 < 52; ++c3) {
    for (int c2 = 2; c2 < c3; ++c2) {
      for (int c1 = 1; c1 < c2; ++c1) {
        for (int c0 = 0; c0 < c1; ++c0) {
          uint16_t ch = iso.combo_to_canon[static_cast<size_t>(idx++)];
          if (!seen[ch]) {
            seen[ch] = 1;
            pf_canon_cards_[ch] = {static_cast<solver::Card>(c0), static_cast<solver::Card>(c1),
                                   static_cast<solver::Card>(c2), static_cast<solver::Card>(c3)};
          }
        }
      }
    }
  }
  pf_loaded_ = true;
  return true;
}

void Plo4ExplorerModel::classifyPostflopCombos(const solver::Card* board, int boardLen,
                                               const std::vector<std::array<solver::Card, 4>>& combos,
                                               std::vector<uint8_t>& made,
                                               std::vector<uint8_t>& draw,
                                               std::vector<uint8_t>& blockers) {
  const size_t N = combos.size();
  made.assign(N, static_cast<uint8_t>(solver::MadeBucket::HighCard));
  draw.assign(N, static_cast<uint8_t>(solver::DrawBucket::NoDraw));
  blockers.assign(N, 0);
  if (N == 0 || boardLen < 3) return;

  int b_suit_cnt[4] = {};
  int b_rank_cnt[13] = {};
  int top_board_rank = -1;
  uint64_t board_mask = 0;
  for (int i = 0; i < boardLen; ++i) {
    int r = solver::card_rank(board[i]);
    int s = solver::card_suit(board[i]);
    b_suit_cnt[s]++;
    b_rank_cnt[r]++;
    if (r > top_board_rank) top_board_rank = r;
    board_mask |= (1ULL << board[i]);
  }

  // Determine flush suit (if >=2 on flop/turn or >=3 on river) and highest missing suited card
  int flush_suit = -1;
  int max_sc = 0;
  for (int s = 0; s < 4; ++s) {
    if (b_suit_cnt[s] > max_sc) {
      max_sc = b_suit_cnt[s];
      flush_suit = s;
    }
  }
  int nut_flush_rank = -1, second_flush_rank = -1;
  if (flush_suit >= 0 && max_sc >= 2) {
    for (int r = 12; r >= 0; --r) {
      solver::Card c = solver::make_card(r, flush_suit);
      if ((board_mask & (1ULL << c)) == 0) {
        if (nut_flush_rank < 0) nut_flush_rank = r;
        else if (second_flush_rank < 0) { second_flush_rank = r; break; }
      }
    }
  }

  const unsigned nthreads = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
  std::vector<std::thread> threads;
  threads.reserve(nthreads);
  for (unsigned t = 0; t < nthreads; ++t) {
    size_t beg = (N * t) / nthreads;
    size_t end = (N * (t + 1)) / nthreads;
    threads.emplace_back([&, beg, end]() {
      for (size_t i = beg; i < end; ++i) {
        const auto& cc = combos[i];
        uint32_t score = evalPlo4Best5(cc, board, boardLen);
        int cat = static_cast<int>(score >> 20);  // 0=HC, 1=1P, 2=2P, 3=Trips, 4=Str, 5=Fl, 6=FH, 7=Quads, 8=SF

        solver::MadeBucket mb = solver::MadeBucket::HighCard;
        switch (cat) {
          case 8: mb = solver::MadeBucket::StraightFlush; break;
          case 7: mb = solver::MadeBucket::Quads; break;
          case 6: mb = solver::MadeBucket::FullHouse; break;
          case 5: mb = solver::MadeBucket::Flush; break;
          case 4: mb = solver::MadeBucket::Straight; break;
          case 3: mb = solver::MadeBucket::Set; break;
          case 2: mb = solver::MadeBucket::TwoPair; break;
          case 1: {
            int pr = static_cast<int>((score >> 16) & 0xF);
            // Check if pocket pair above top board rank (Overpair) vs Top Pair vs Low/Mid Pair
            int hr_cnt = 0;
            for (int k = 0; k < 4; ++k) if (solver::card_rank(cc[k]) == pr) hr_cnt++;
            if (hr_cnt >= 2 && pr > top_board_rank) mb = solver::MadeBucket::Overpair;
            else if (pr >= top_board_rank) mb = solver::MadeBucket::TopPair;
            else mb = solver::MadeBucket::LowPair;
            break;
          }
          default: mb = solver::MadeBucket::HighCard; break;
        }
        made[i] = static_cast<uint8_t>(mb);

        // Blockers
        uint8_t blk = 0;
        int h_suit_cnt[4] = {};
        int h_suit_maxr[4] = {-1, -1, -1, -1};
        for (int k = 0; k < 4; ++k) {
          int r = solver::card_rank(cc[k]);
          int s = solver::card_suit(cc[k]);
          h_suit_cnt[s]++;
          if (r > h_suit_maxr[s]) h_suit_maxr[s] = r;
          if (r == top_board_rank) blk |= solver::kBlockTopSet;
          if (flush_suit >= 0 && max_sc >= 2 && s == flush_suit) {
            if (r == nut_flush_rank) blk |= solver::kBlockNutFlush;
            else if (r == second_flush_rank) blk |= solver::kBlock2ndFlush;
          }
        }
        // Straight blocker heuristic: holds top rank of any board straight window
        if (top_board_rank >= 3 && cat < 4) {
          for (int k = 0; k < 4; ++k) {
            int r = solver::card_rank(cc[k]);
            if (r == top_board_rank + 1 || r == top_board_rank + 2) {
              blk |= solver::kBlockNutStraight;
              break;
            }
          }
        }
        blockers[i] = blk;

        // Draws (Flop & Turn only)
        solver::DrawBucket db = solver::DrawBucket::NoDraw;
        if (boardLen < 5) {
          bool has_nfd = false, has_fd = false, has_bdfd = false;
          for (int s = 0; s < 4; ++s) {
            if (b_suit_cnt[s] == 2 && h_suit_cnt[s] >= 2) {
              has_fd = true;
              int nf = -1;
              for (int r = 12; r >= 0; --r) {
                if ((board_mask & (1ULL << solver::make_card(r, s))) == 0) { nf = r; break; }
              }
              if (h_suit_maxr[s] == nf) has_nfd = true;
            } else if (boardLen == 3 && b_suit_cnt[s] == 1 && h_suit_cnt[s] >= 2) {
              has_bdfd = true;
            }
          }
          if (has_nfd) {
            db = solver::DrawBucket::NutFD;
          } else if (has_fd) {
            db = solver::DrawBucket::NonNutFD;
          } else if (cat < 4) {
            int souts = countPlo4StraightOuts(cc, board, boardLen);
            if (souts >= 12) db = solver::DrawBucket::MonsterWrap13;
            else if (souts >= 8) db = solver::DrawBucket::OESD_Wrap8;
            else if (souts >= 4) db = solver::DrawBucket::Gutshot;
            else if (has_bdfd) db = solver::DrawBucket::BackdoorFD;
          } else if (has_bdfd) {
            db = solver::DrawBucket::BackdoorFD;
          }
        }
        draw[i] = static_cast<uint8_t>(db);
      }
    });
  }
  for (auto& th : threads) th.join();
}

bool Plo4ExplorerModel::loadFlop(int packType, int fi) {
  std::vector<float> oop_270k, ip_270k;
  if (!loadPackRanges270k(packType, oop_270k, ip_270k)) {
    status_text_ = QStringLiteral("Missing pruned no-limp ranges in /home/jneuv/plo4_100bb_nolimp_preflop/ranges_pruned/");
    emit stateChanged();
    return false;
  }
  const QString dir = solvedDirForPack(packType);
  const QString bp = QString("%1/flop_%2.plostr").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
  const QString jp = QString("%1/flop_%2.json").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
  if (!QFileInfo::exists(bp) || !QFileInfo::exists(jp)) {
    status_text_ = QString("Flop %1 not synced yet.").arg(fi);
    emit stateChanged();
    return false;
  }

  QFile jf(jp);
  if (!jf.open(QIODevice::ReadOnly)) return false;
  const QJsonDocument jdoc = QJsonDocument::fromJson(jf.readAll());
  const std::string bstr = jdoc.object().value(QStringLiteral("board")).toString().toStdString();
  if (bstr.size() != 6) return false;

  std::ifstream ifs(bp.toStdString(), std::ios::binary);
  uint32_t magic = 0, edges = 0, na = 0;
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&edges), 4);
  ifs.read(reinterpret_cast<char*>(&na), 4);
  if (!ifs || magic != 0x504C5354u || na == 0) return false;

  auto fl = std::make_shared<LoadedFlop>();
  fl->pack_type = packType;
  fl->flop_idx = fi;
  fl->board = {
      solver::parse_card(std::string_view(bstr.data(), 2)),
      solver::parse_card(std::string_view(bstr.data() + 2, 2)),
      solver::parse_card(std::string_view(bstr.data() + 4, 2)),
  };
  solver::BetTreeConfig fcfg;
  loadPackTreeConfigs(packType, fl->board, fcfg, fl->turn_cfg, fl->river_cfg);
  fl->tree = solver::GameTree::build_river(fcfg);
  if (static_cast<uint32_t>(fl->tree.total_action_edges) != edges) {
    status_text_ = QString("Tree edge mismatch for flop %1 (%2 vs %3)")
                       .arg(fi).arg(fl->tree.total_action_edges).arg(edges);
    emit stateChanged();
    return false;
  }

  std::vector<int32_t> act_idx(na);
  fl->avg.resize(static_cast<size_t>(edges) * na);
  ifs.read(reinterpret_cast<char*>(act_idx.data()), static_cast<std::streamsize>(na * 4));
  ifs.read(reinterpret_cast<char*>(fl->avg.data()), static_cast<std::streamsize>(fl->avg.size() * 4));
  if (!ifs) return false;

  QString evp = QString("%1/flop_%2.ploev").arg(dir).arg(fi, 2, 10, QLatin1Char('0'));
  if (QFileInfo::exists(evp)) {
    std::ifstream efs(evp.toStdString(), std::ios::binary);
    uint32_t emagic = 0, eedges = 0, ena = 0;
    efs.read(reinterpret_cast<char*>(&emagic), 4);
    efs.read(reinterpret_cast<char*>(&eedges), 4);
    efs.read(reinterpret_cast<char*>(&ena), 4);
    if (efs && emagic == 0x504C4556u && eedges == edges && ena == na) {
      fl->evs.resize(static_cast<size_t>(edges) * na);
      efs.read(reinterpret_cast<char*>(fl->evs.data()), static_cast<std::streamsize>(fl->evs.size() * 4));
      if (!efs) fl->evs.clear();
    }
  }

  std::array<solver::Card, 49> loc{};
  int li = 0;
  for (int c = 0; c < 52; ++c) {
    if (c == fl->board[0] || c == fl->board[1] || c == fl->board[2]) continue;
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
  fl->act_combos.resize(na);
  fl->oop_w.resize(na);
  fl->ip_w.resize(na);
  for (uint32_t k = 0; k < na; ++k) {
    size_t idx = static_cast<size_t>(act_idx[k]);
    fl->act_combos[k] = all_211k[idx];
    fl->oop_w[k] = oop_211k[idx];
    fl->ip_w[k] = ip_211k[idx];
  }
  classifyPostflopCombos(fl->board.data(), 3, fl->act_combos, fl->made, fl->draw, fl->blockers);

  cur_flop_ = std::move(fl);
  cur_turn_.reset();
  cur_river_.reset();
  street_ = 1;
  flop_node_id_ = 0;
  flop_exit_nid_ = -1;
  turn_exit_nid_ = -1;
  turn_card_ = 255;
  river_card_ = 255;
  pending_uncached_card_ = -1;
  pending_uncached_label_.clear();
  crumb_stack_.clear();
  crumb_stack_.push_back({1, 0, QString("Flop %1").arg(QString::fromStdString(bstr)),
                          static_cast<double>(cur_flop_->tree.nodes[0].pot)});
  computeNodeState();
  return true;
}

bool Plo4ExplorerModel::loadCachedTurn(int32_t flopExitNid, solver::Card turnCard) {
  if (!cur_flop_) return false;
  const int tpt = trainerPtFromPack(cur_flop_->pack_type);
  const QString fp = QString("%1/pt%2_f%3_n%4_t%5.pturn")
                         .arg(cacheDirPath())
                         .arg(tpt)
                         .arg(cur_flop_->flop_idx, 2, 10, QLatin1Char('0'))
                         .arg(flopExitNid)
                         .arg(static_cast<int>(turnCard), 2, 10, QLatin1Char('0'));
  if (!QFileInfo::exists(fp)) return false;

  std::ifstream ifs(fp.toStdString(), std::ios::binary);
  uint32_t magic = 0, n_comb = 0, n_edges = 0;
  int32_t f_exit = 0;
  float t_pot = 0.0f, t_stack = 0.0f;
  uint8_t brd[4] = {};
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&f_exit), 4);
  ifs.read(reinterpret_cast<char*>(&t_pot), 4);
  ifs.read(reinterpret_cast<char*>(&t_stack), 4);
  ifs.read(reinterpret_cast<char*>(brd), 4);
  ifs.read(reinterpret_cast<char*>(&n_comb), 4);
  ifs.read(reinterpret_cast<char*>(&n_edges), 4);
  if (!ifs || (magic != solver::kMagicPtrnV1 && magic != solver::kMagicPtrnV2) || n_comb == 0 || n_edges == 0) return false;

  solver::BetTreeConfig tcfg = cur_flop_->turn_cfg;
  tcfg.initial_pot = t_pot;
  tcfg.effective_stack = t_stack;
  tcfg.max_raises = 4;
  if (tcfg.no_donk && turn_ip_was_agg_) tcfg.oop_bet_sizes.clear();
  auto ttree = solver::GameTree::build_river(tcfg);
  if (static_cast<uint32_t>(ttree.total_action_edges) != n_edges) {
    // Try opposite no_donk flag in case cache was solved with opposite aggressor flag
    tcfg = cur_flop_->turn_cfg;
    tcfg.initial_pot = t_pot;
    tcfg.effective_stack = t_stack;
    tcfg.max_raises = 4;
    if (!(tcfg.no_donk && turn_ip_was_agg_)) tcfg.oop_bet_sizes.clear();
    ttree = solver::GameTree::build_river(tcfg);
    if (static_cast<uint32_t>(ttree.total_action_edges) != n_edges) return false;
  }

  auto ts = std::make_shared<LoadedTurn>();
  ts->flop_idx = cur_flop_->flop_idx;
  ts->flop_exit_nid = flopExitNid;
  ts->board = {static_cast<solver::Card>(brd[0]), static_cast<solver::Card>(brd[1]),
               static_cast<solver::Card>(brd[2]), static_cast<solver::Card>(brd[3])};
  ts->tree = std::move(ttree);
  if (!solver::read_pturn_payload(ifs, magic, n_comb, n_edges,
                                  ts->act_combos, ts->oop_reach, ts->ip_reach, ts->avg, ts->evs)) return false;

  classifyPostflopCombos(ts->board.data(), 4, ts->act_combos, ts->made, ts->draw, ts->blockers);
  cur_turn_ = std::move(ts);
  cur_river_.reset();
  street_ = 2;
  turn_card_ = turnCard;
  turn_node_id_ = 0;
  turn_exit_nid_ = -1;
  river_card_ = 255;
  pending_uncached_card_ = -1;
  pending_uncached_label_.clear();
  crumb_stack_.push_back({2, 0, QString("Turn %1").arg(QString::fromStdString(solver::card_to_str(turnCard))),
                          static_cast<double>(cur_turn_->tree.nodes[0].pot)});
  computeNodeState();
  return true;
}

bool Plo4ExplorerModel::loadCachedRiver(int32_t turnExitNid, solver::Card riverCard) {
  if (!cur_flop_ || !cur_turn_) return false;
  const int tpt = trainerPtFromPack(cur_flop_->pack_type);
  const QString fp = QString("%1/pt%2_f%3_n%4_t%5_tn%6_r%7.priver")
                         .arg(cacheDirPath())
                         .arg(tpt)
                         .arg(cur_flop_->flop_idx, 2, 10, QLatin1Char('0'))
                         .arg(flop_exit_nid_)
                         .arg(static_cast<int>(turn_card_), 2, 10, QLatin1Char('0'))
                         .arg(turnExitNid)
                         .arg(static_cast<int>(riverCard), 2, 10, QLatin1Char('0'));
  if (!QFileInfo::exists(fp)) return false;

  std::ifstream ifs(fp.toStdString(), std::ios::binary);
  uint32_t magic = 0, n_comb = 0, n_edges = 0;
  int32_t f_exit = 0, t_exit = 0;
  float r_pot = 0.0f, r_stack = 0.0f;
  uint8_t brd[5] = {};
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&f_exit), 4);
  ifs.read(reinterpret_cast<char*>(&t_exit), 4);
  ifs.read(reinterpret_cast<char*>(&r_pot), 4);
  ifs.read(reinterpret_cast<char*>(&r_stack), 4);
  ifs.read(reinterpret_cast<char*>(brd), 5);
  ifs.read(reinterpret_cast<char*>(&n_comb), 4);
  ifs.read(reinterpret_cast<char*>(&n_edges), 4);
  if (!ifs || (magic != solver::kMagicPrivV1 && magic != solver::kMagicPrivV2) || n_comb == 0 || n_edges == 0) return false;

  solver::BetTreeConfig rcfg = cur_flop_->river_cfg;
  rcfg.initial_pot = r_pot;
  rcfg.effective_stack = r_stack;
  if (rcfg.no_donk && river_ip_was_agg_) rcfg.oop_bet_sizes.clear();
  auto rtree = solver::GameTree::build_river(rcfg);
  if (static_cast<uint32_t>(rtree.total_action_edges) != n_edges) {
    rcfg = cur_flop_->river_cfg;
    rcfg.initial_pot = r_pot;
    rcfg.effective_stack = r_stack;
    if (!(rcfg.no_donk && river_ip_was_agg_)) rcfg.oop_bet_sizes.clear();
    rtree = solver::GameTree::build_river(rcfg);
    if (static_cast<uint32_t>(rtree.total_action_edges) != n_edges) return false;
  }

  auto rs = std::make_shared<LoadedRiver>();
  rs->flop_idx = cur_flop_->flop_idx;
  rs->flop_exit_nid = flop_exit_nid_;
  rs->turn_card = turn_card_;
  rs->turn_exit_nid = turnExitNid;
  rs->board = {static_cast<solver::Card>(brd[0]), static_cast<solver::Card>(brd[1]),
               static_cast<solver::Card>(brd[2]), static_cast<solver::Card>(brd[3]),
               static_cast<solver::Card>(brd[4])};
  rs->tree = std::move(rtree);
  if (!solver::read_pturn_payload(ifs, magic, n_comb, n_edges,
                                  rs->act_combos, rs->oop_reach, rs->ip_reach, rs->avg, rs->evs)) return false;

  classifyPostflopCombos(rs->board.data(), 5, rs->act_combos, rs->made, rs->draw, rs->blockers);
  cur_river_ = std::move(rs);
  street_ = 3;
  river_card_ = riverCard;
  river_node_id_ = 0;
  pending_uncached_card_ = -1;
  pending_uncached_label_.clear();
  crumb_stack_.push_back({3, 0, QString("River %1").arg(QString::fromStdString(solver::card_to_str(riverCard))),
                          static_cast<double>(cur_river_->tree.nodes[0].pot)});
  computeNodeState();
  return true;
}

void Plo4ExplorerModel::computeNodeState() {
  node_combos_.clear();
  child_actions_.clear();
  cur_action_labels_.clear();
  cur_action_colors_.clear();
  cur_num_actions_ = 0;
  at_street_exit_ = false;
  runout_cards_.clear();
  has_evs_ = false;

  // Rebuild breadcrumbs QVariantList
  breadcrumbs_.clear();
  for (size_t i = 0; i < crumb_stack_.size(); ++i) {
    QVariantMap cm;
    cm["index"] = static_cast<int>(i);
    cm["street"] = crumb_stack_[i].street;
    cm["nodeId"] = crumb_stack_[i].node_id;
    cm["label"] = crumb_stack_[i].label;
    cm["pot"] = crumb_stack_[i].pot;
    cm["active"] = (i + 1 == crumb_stack_.size());
    breadcrumbs_.push_back(cm);
  }

  // Board cards
  board_cards_.clear();
  if (street_ >= 1 && cur_flop_) {
    for (int i = 0; i < 3; ++i) board_cards_ << QString::fromStdString(solver::card_to_str(cur_flop_->board[i]));
  }
  if (street_ >= 2 && turn_card_ < 52) {
    board_cards_ << QString::fromStdString(solver::card_to_str(turn_card_));
  }
  if (street_ >= 3 && river_card_ < 52) {
    board_cards_ << QString::fromStdString(solver::card_to_str(river_card_));
  }

  if (street_ == 0) {
    if (!pf_loaded_) { emit stateChanged(); return; }
    const auto& nd = pf_tree_.nodes[static_cast<size_t>(pf_node_id_)];
    pot_bb_ = nd.pot;
    eff_stack_bb_ = std::max(0.0, 100.0 - static_cast<double>(std::max(nd.invested[0], nd.invested[1])));
    if (nd.type != solver::PreflopNodeType::Action) {
      acting_player_ = QStringLiteral("Terminal");
      status_text_ = QStringLiteral("Preflop terminal node — click a breadcrumb to step back.");
      rebuildFilteredView();
      emit stateChanged();
      return;
    }
    acting_player_ = (nd.player == 0) ? QStringLiteral("BTN (SB)") : QStringLiteral("BB");

    // Propagate reach weights from root along crumb_stack_
    const int C = solver::kNumPlo4CanonicalHands;
    std::vector<float> r0(C, 1.0f), r1(C, 1.0f);
    for (size_t ci = 0; ci + 1 < crumb_stack_.size(); ++ci) {
      int32_t pnid = crumb_stack_[ci].node_id;
      int32_t cnid = crumb_stack_[ci + 1].node_id;
      const auto& pnd = pf_tree_.nodes[static_cast<size_t>(pnid)];
      int aidx = -1;
      for (int a = 0; a < pnd.num_actions; ++a) {
        if (pf_tree_.actions[static_cast<size_t>(pnd.action_offset + a)].child == cnid) { aidx = a; break; }
      }
      if (aidx < 0) break;
      int aid = -1;
      for (size_t j = 0; j < pf_tree_.action_nodes.size(); ++j) {
        if (pf_tree_.action_nodes[j] == pnid) { aid = static_cast<int>(j); break; }
      }
      if (aid < 0) break;
      const size_t base = static_cast<size_t>(pf_tree_.node_edge_offset[aid] + aidx) * C;
      auto& rr = (pnd.player == 0) ? r0 : r1;
      for (int h = 0; h < C; ++h) rr[h] *= pf_avg_[base + h];
    }

    int aid = -1;
    for (size_t j = 0; j < pf_tree_.action_nodes.size(); ++j) {
      if (pf_tree_.action_nodes[j] == pf_node_id_) { aid = static_cast<int>(j); break; }
    }
    if (aid < 0) { emit stateChanged(); return; }

    cur_num_actions_ = nd.num_actions;
    const size_t base = static_cast<size_t>(pf_tree_.node_edge_offset[aid]) * C;
    const auto& hero_r = (nd.player == 0) ? r0 : r1;

    std::array<double, 8> agg_freq{};
    double wsum = 0.0;
    node_combos_.reserve(C);
    for (int h = 0; h < C; ++h) {
      float w = hero_r[h];
      if (w < 1e-5f) continue;
      NodeComboData d;
      d.cards = pf_canon_cards_[h];
      d.mask = (1ULL << d.cards[0]) | (1ULL << d.cards[1]) | (1ULL << d.cards[2]) | (1ULL << d.cards[3]);
      d.weight = w;
      d.pf_class_flags = computePreflopClassFlags(d.cards);
      for (int a = 0; a < cur_num_actions_; ++a) {
        float p = pf_avg_[base + static_cast<size_t>(a) * C + h];
        d.freqs[a] = p;
        agg_freq[a] += static_cast<double>(w) * p;
      }
      wsum += w;
      node_combos_.push_back(d);
    }

    for (int a = 0; a < cur_num_actions_; ++a) {
      const auto& pa = pf_tree_.actions[static_cast<size_t>(nd.action_offset + a)];
      QString lbl = pfActionLabel(pa);
      QString col = pfActionColor(pa.kind);
      cur_action_labels_ << lbl;
      cur_action_colors_ << col;
      QVariantMap am;
      am["index"] = a;
      am["label"] = lbl;
      am["color"] = col;
      am["freqPct"] = (wsum > 1e-9) ? (100.0 * agg_freq[a] / wsum) : 0.0;
      am["evBb"] = 0.0;
      am["hasEv"] = false;
      am["isTerminal"] = (pf_tree_.nodes[static_cast<size_t>(pa.child)].type != solver::PreflopNodeType::Action);
      child_actions_.push_back(am);
    }
    status_text_ = QString("Preflop · %1 · %2 canonical hands in range")
                       .arg(acting_player_).arg(node_combos_.size());
    rebuildFilteredView();
    emit stateChanged();
    return;
  }

  // Postflop (Flop=1, Turn=2, River=3)
  const solver::GameTree* tree = nullptr;
  const std::vector<std::array<solver::Card, 4>>* combos = nullptr;
  const std::vector<float>* avg = nullptr;
  const std::vector<float>* evs = nullptr;
  const std::vector<float>* init_oop = nullptr;
  const std::vector<float>* init_ip = nullptr;
  const std::vector<uint8_t>* made = nullptr;
  const std::vector<uint8_t>* draw = nullptr;
  const std::vector<uint8_t>* blk = nullptr;
  int32_t cur_nid = 0;

  if (street_ == 1 && cur_flop_) {
    tree = &cur_flop_->tree;
    combos = &cur_flop_->act_combos;
    avg = &cur_flop_->avg;
    evs = &cur_flop_->evs;
    init_oop = &cur_flop_->oop_w;
    init_ip = &cur_flop_->ip_w;
    made = &cur_flop_->made;
    draw = &cur_flop_->draw;
    blk = &cur_flop_->blockers;
    cur_nid = flop_node_id_;
  } else if (street_ == 2 && cur_turn_) {
    tree = &cur_turn_->tree;
    combos = &cur_turn_->act_combos;
    avg = &cur_turn_->avg;
    evs = &cur_turn_->evs;
    init_oop = &cur_turn_->oop_reach;
    init_ip = &cur_turn_->ip_reach;
    made = &cur_turn_->made;
    draw = &cur_turn_->draw;
    blk = &cur_turn_->blockers;
    cur_nid = turn_node_id_;
  } else if (street_ == 3 && cur_river_) {
    tree = &cur_river_->tree;
    combos = &cur_river_->act_combos;
    avg = &cur_river_->avg;
    evs = &cur_river_->evs;
    init_oop = &cur_river_->oop_reach;
    init_ip = &cur_river_->ip_reach;
    made = &cur_river_->made;
    draw = &cur_river_->draw;
    blk = &cur_river_->blockers;
    cur_nid = river_node_id_;
  } else {
    emit stateChanged();
    return;
  }

  const auto& nd = tree->nodes[static_cast<size_t>(cur_nid)];
  pot_bb_ = nd.pot;
  eff_stack_bb_ = std::max(0.0, static_cast<double>(tree->config.effective_stack - std::max(nd.invested[0], nd.invested[1])));

  // Propagate reach weights along current street's breadcrumbs
  const size_t N = combos->size();
  std::vector<float> r0 = *init_oop;
  std::vector<float> r1 = *init_ip;

  size_t street_start = 0;
  for (size_t i = 0; i < crumb_stack_.size(); ++i) {
    if (crumb_stack_[i].street == street_) { street_start = i; break; }
  }
  for (size_t ci = street_start; ci + 1 < crumb_stack_.size(); ++ci) {
    int32_t pnid = crumb_stack_[ci].node_id;
    int32_t cnid = crumb_stack_[ci + 1].node_id;
    const auto& pnd = tree->nodes[static_cast<size_t>(pnid)];
    int aidx = -1;
    for (int a = 0; a < pnd.num_actions; ++a) {
      if (tree->actions[static_cast<size_t>(pnd.action_offset + a)].child == cnid) { aidx = a; break; }
    }
    if (aidx < 0) break;
    int aid = pnd.action_node_id;
    if (aid < 0) break;
    const size_t base = static_cast<size_t>(tree->node_edge_offset[static_cast<size_t>(aid)] + aidx) * N;
    auto& rr = (pnd.player == 0) ? r0 : r1;
    for (size_t k = 0; k < N; ++k) rr[k] *= (*avg)[base + k];
  }

  if (nd.type != solver::NodeType::Action) {
    acting_player_ = (nd.type == solver::NodeType::Showdown && street_ < 3 && eff_stack_bb_ > 0.05)
                         ? QStringLiteral("Next Street")
                         : QStringLiteral("Terminal");
    if (nd.type == solver::NodeType::Showdown && street_ < 3 && eff_stack_bb_ > 0.05) {
      at_street_exit_ = true;
      if (street_ == 1) flop_exit_nid_ = cur_nid;
      else if (street_ == 2) turn_exit_nid_ = cur_nid;
      rebuildRunoutGrid();
      status_text_ = (street_ == 1)
                         ? QString("Flop exit — pick a green Turn card (showing OOP vs IP reaching ranges)")
                         : QString("Turn exit — pick a green River card (showing OOP vs IP reaching ranges)");
    } else {
      status_text_ = QStringLiteral("Terminal node — click any breadcrumb above to inspect earlier actions.");
    }
    // Show OOP vs IP reaching ranges even at street exit / terminal
    cur_num_actions_ = 2;
    cur_action_labels_ = {QStringLiteral("OOP Reach"), QStringLiteral("IP Reach")};
    cur_action_colors_ = {QStringLiteral("#8B5CF6"), QStringLiteral("#38BDF8")};
    node_combos_.reserve(N / 2);
    for (size_t k = 0; k < N; ++k) {
      float w = r0[k] + r1[k];
      if (w < 1e-4f) continue;
      NodeComboData d;
      d.cards = (*combos)[k];
      d.mask = (1ULL << d.cards[0]) | (1ULL << d.cards[1]) | (1ULL << d.cards[2]) | (1ULL << d.cards[3]);
      d.weight = w;
      d.made_bucket = (*made)[k];
      d.draw_bucket = (*draw)[k];
      d.blockers = (*blk)[k];
      d.freqs[0] = r0[k] / w;
      d.freqs[1] = r1[k] / w;
      node_combos_.push_back(d);
    }
    rebuildFilteredView();
    emit stateChanged();
    return;
  }

  acting_player_ = (nd.player == 0) ? QStringLiteral("BB (OOP)") : QStringLiteral("BTN (IP)");
  has_evs_ = !evs->empty();

  const int aid = nd.action_node_id;
  if (aid < 0) { emit stateChanged(); return; }
  const int32_t edge_off = tree->node_edge_offset[static_cast<size_t>(aid)];
  cur_num_actions_ = nd.num_actions;

  const auto& hero_r = (nd.player == 0) ? r0 : r1;
  std::array<double, 8> agg_freq{};
  std::array<double, 8> agg_ev{};
  double wsum = 0.0;

  node_combos_.reserve(N / 2);
  for (size_t k = 0; k < N; ++k) {
    float w = hero_r[k];
    if (w < 1e-4f) continue;
    NodeComboData d;
    d.cards = (*combos)[k];
    d.mask = (1ULL << d.cards[0]) | (1ULL << d.cards[1]) | (1ULL << d.cards[2]) | (1ULL << d.cards[3]);
    d.weight = w;
    d.made_bucket = (*made)[k];
    d.draw_bucket = (*draw)[k];
    d.blockers = (*blk)[k];
    float best_e = -1e9f, second_e = -1e9f;
    for (int a = 0; a < cur_num_actions_; ++a) {
      const size_t eidx = static_cast<size_t>(edge_off + a) * N + k;
      float p = (*avg)[eidx];
      d.freqs[a] = p;
      agg_freq[a] += static_cast<double>(w) * p;
      if (has_evs_) {
        float ev = (*evs)[eidx];
        d.evs[a] = ev;
        agg_ev[a] += static_cast<double>(w) * ev;
        if (ev > best_e) { second_e = best_e; best_e = ev; }
        else if (ev > second_e) { second_e = ev; }
      }
    }
    d.best_ev = has_evs_ ? best_e : 0.0f;
    d.ev_diff = (has_evs_ && cur_num_actions_ >= 2 && second_e > -1e8f) ? (best_e - second_e) : 0.0f;
    wsum += w;
    node_combos_.push_back(d);
  }

  for (int a = 0; a < cur_num_actions_; ++a) {
    const auto& ai = tree->actions[static_cast<size_t>(nd.action_offset + a)];
    float frac = (nd.pot > 0.01f) ? (ai.amount / nd.pot) : 0.0f;
    QString lbl = actionLabelForInfo(ai, nd.pot);
    QString col = actionColorForKind(ai.kind, frac);
    cur_action_labels_ << lbl;
    cur_action_colors_ << col;
    QVariantMap am;
    am["index"] = a;
    am["label"] = lbl;
    am["color"] = col;
    am["freqPct"] = (wsum > 1e-9) ? (100.0 * agg_freq[a] / wsum) : 0.0;
    am["evBb"] = (has_evs_ && wsum > 1e-9) ? (agg_ev[a] / wsum) : 0.0;
    am["hasEv"] = has_evs_;
    am["isTerminal"] = (tree->nodes[static_cast<size_t>(ai.child)].type != solver::NodeType::Action);
    child_actions_.push_back(am);
  }

  status_text_ = QString("%1 · %2 active combos · %3")
                     .arg(acting_player_)
                     .arg(node_combos_.size())
                     .arg(has_evs_ ? QStringLiteral("Exact EVs loaded") : QStringLiteral("Strategy only"));
  rebuildFilteredView();
  emit stateChanged();
}

void Plo4ExplorerModel::rebuildRunoutGrid() {
  runout_cards_.clear();
  if (!cur_flop_) return;
  uint64_t dead = (1ULL << cur_flop_->board[0]) | (1ULL << cur_flop_->board[1]) | (1ULL << cur_flop_->board[2]);
  if (street_ == 2 && turn_card_ < 52) dead |= (1ULL << turn_card_);

  const QString cdir = cacheDirPath();
  const int tpt = trainerPtFromPack(cur_flop_->pack_type);

  for (int s = 3; s >= 0; --s) {
    for (int r = 12; r >= 0; --r) {
      solver::Card c = solver::make_card(r, s);
      bool is_dead = (dead & (1ULL << c)) != 0;
      bool is_cached = false;
      if (!is_dead) {
        if (street_ == 1) {
          QString fp = QString("%1/pt%2_f%3_n%4_t%5.pturn")
                           .arg(cdir).arg(tpt)
                           .arg(cur_flop_->flop_idx, 2, 10, QLatin1Char('0'))
                           .arg(flop_exit_nid_)
                           .arg(static_cast<int>(c), 2, 10, QLatin1Char('0'));
          is_cached = QFileInfo::exists(fp);
        } else if (street_ == 2) {
          QString fp = QString("%1/pt%2_f%3_n%4_t%5_tn%6_r%7.priver")
                           .arg(cdir).arg(tpt)
                           .arg(cur_flop_->flop_idx, 2, 10, QLatin1Char('0'))
                           .arg(flop_exit_nid_)
                           .arg(static_cast<int>(turn_card_), 2, 10, QLatin1Char('0'))
                           .arg(turn_exit_nid_)
                           .arg(static_cast<int>(c), 2, 10, QLatin1Char('0'));
          is_cached = QFileInfo::exists(fp);
        }
      }
      QVariantMap cm;
      cm["cardIdx"] = static_cast<int>(c);
      cm["cardStr"] = QString::fromStdString(solver::card_to_str(c));
      cm["rank"] = QString(QLatin1Char(kRankChars[r]));
      cm["suit"] = s;
      cm["dead"] = is_dead;
      cm["cached"] = is_cached;
      cm["selected"] = (pending_uncached_card_ == static_cast<int>(c));
      runout_cards_.push_back(cm);
    }
  }
}

void Plo4ExplorerModel::takeAction(int actionIndex) {
  if (street_ == 0) {
    if (!pf_loaded_) return;
    const auto& nd = pf_tree_.nodes[static_cast<size_t>(pf_node_id_)];
    if (actionIndex < 0 || actionIndex >= nd.num_actions) return;
    const auto& pa = pf_tree_.actions[static_cast<size_t>(nd.action_offset + actionIndex)];
    int32_t next_nid = pa.child;
    QString lbl = QString("%1 %2")
                      .arg(nd.player == 0 ? "BTN" : "BB")
                      .arg(pfActionLabel(pa));
    pf_node_id_ = next_nid;
    crumb_stack_.push_back({0, next_nid, lbl, static_cast<double>(pf_tree_.nodes[static_cast<size_t>(next_nid)].pot)});
    computeNodeState();
    return;
  }

  const solver::GameTree* tree = (street_ == 1 && cur_flop_) ? &cur_flop_->tree
                               : (street_ == 2 && cur_turn_) ? &cur_turn_->tree
                               : (street_ == 3 && cur_river_) ? &cur_river_->tree
                                                              : nullptr;
  if (!tree) return;
  int32_t& cur_nid = (street_ == 1) ? flop_node_id_ : (street_ == 2 ? turn_node_id_ : river_node_id_);
  const auto& nd = tree->nodes[static_cast<size_t>(cur_nid)];
  if (nd.type != solver::NodeType::Action || actionIndex < 0 || actionIndex >= nd.num_actions) return;

  const auto& ai = tree->actions[static_cast<size_t>(nd.action_offset + actionIndex)];
  if (ai.kind == solver::ActionInfo::Kind::Bet || ai.kind == solver::ActionInfo::Kind::Raise ||
      ai.kind == solver::ActionInfo::Kind::AllIn) {
    if (street_ == 1) turn_ip_was_agg_ = (nd.player == 1);
    else if (street_ == 2) river_ip_was_agg_ = (nd.player == 1);
  }
  int32_t next_nid = ai.child;
  QString lbl = QString("%1 %2").arg(nd.player == 0 ? "OOP" : "IP").arg(actionLabelForInfo(ai, nd.pot));
  cur_nid = next_nid;
  crumb_stack_.push_back({street_, next_nid, lbl, static_cast<double>(tree->nodes[static_cast<size_t>(next_nid)].pot)});
  computeNodeState();
}

void Plo4ExplorerModel::jumpToBreadcrumb(int crumbIndex) {
  if (crumbIndex < 0 || crumbIndex >= static_cast<int>(crumb_stack_.size())) return;
  crumb_stack_.resize(static_cast<size_t>(crumbIndex + 1));
  const auto& top = crumb_stack_.back();
  street_ = top.street;
  pending_uncached_card_ = -1;
  pending_uncached_label_.clear();
  if (street_ == 0) {
    pf_node_id_ = top.node_id;
  } else if (street_ == 1) {
    flop_node_id_ = top.node_id;
    cur_turn_.reset();
    cur_river_.reset();
    turn_card_ = 255;
    river_card_ = 255;
    // Recompute turn_ip_was_agg_ along flop path
    turn_ip_was_agg_ = false;
    if (cur_flop_) {
      for (size_t i = 0; i + 1 < crumb_stack_.size(); ++i) {
        const auto& pnd = cur_flop_->tree.nodes[static_cast<size_t>(crumb_stack_[i].node_id)];
        for (int a = 0; a < pnd.num_actions; ++a) {
          const auto& act = cur_flop_->tree.actions[static_cast<size_t>(pnd.action_offset + a)];
          if (act.child == crumb_stack_[i + 1].node_id) {
            auto k = act.kind;
            if (k == solver::ActionInfo::Kind::Bet || k == solver::ActionInfo::Kind::Raise ||
                k == solver::ActionInfo::Kind::AllIn) {
              turn_ip_was_agg_ = (pnd.player == 1);
            }
            break;
          }
        }
      }
    }
  } else if (street_ == 2) {
    turn_node_id_ = top.node_id;
    cur_river_.reset();
    river_card_ = 255;
  } else if (street_ == 3) {
    river_node_id_ = top.node_id;
  }
  computeNodeState();
}

void Plo4ExplorerModel::selectRunoutCard(int cardIdx) {
  if (cardIdx < 0 || cardIdx >= 52 || !at_street_exit_) return;
  solver::Card c = static_cast<solver::Card>(cardIdx);
  if (street_ == 1) {
    if (loadCachedTurn(flop_exit_nid_, c)) return;
    pending_uncached_card_ = cardIdx;
    pending_uncached_label_ = QString("Solve Turn %1 on GPU (~8s)")
                                  .arg(QString::fromStdString(solver::card_to_str(c)));
    rebuildRunoutGrid();
    emit stateChanged();
  } else if (street_ == 2) {
    if (loadCachedRiver(turn_exit_nid_, c)) return;
    pending_uncached_card_ = cardIdx;
    pending_uncached_label_ = QString("Solve River %1 on GPU (~1s)")
                                  .arg(QString::fromStdString(solver::card_to_str(c)));
    rebuildRunoutGrid();
    emit stateChanged();
  }
}

void Plo4ExplorerModel::solvePendingRunout() {
  if (busy_ || pending_uncached_card_ < 0 || !cur_flop_) return;
  const solver::Card card = static_cast<solver::Card>(pending_uncached_card_);
  const uint64_t gen = ++solve_gen_;
  busy_ = true;
  emit busyChanged();

  if (street_ == 1) {
    // Propagate flop reaches to flop_exit_nid_
    auto fl = cur_flop_;
    const int32_t exit_nid = flop_exit_nid_;
    const bool ip_agg = turn_ip_was_agg_;
    const auto crumbs = crumb_stack_;
    status_text_ = QString("Solving Turn %1 on GPU...").arg(QString::fromStdString(solver::card_to_str(card)));
    emit stateChanged();

    std::thread([this, gen, fl, exit_nid, ip_agg, crumbs, card]() {
      const size_t N = fl->act_combos.size();
      std::vector<float> r0 = fl->oop_w, r1 = fl->ip_w;
      for (size_t ci = 0; ci + 1 < crumbs.size(); ++ci) {
        int32_t pnid = crumbs[ci].node_id, cnid = crumbs[ci + 1].node_id;
        const auto& pnd = fl->tree.nodes[static_cast<size_t>(pnid)];
        int aidx = -1;
        for (int a = 0; a < pnd.num_actions; ++a) if (fl->tree.actions[static_cast<size_t>(pnd.action_offset + a)].child == cnid) { aidx = a; break; }
        if (aidx < 0) break;
        int aid = pnd.action_node_id;
        const size_t base = static_cast<size_t>(fl->tree.node_edge_offset[static_cast<size_t>(aid)] + aidx) * N;
        auto& rr = (pnd.player == 0) ? r0 : r1;
        for (size_t k = 0; k < N; ++k) rr[k] *= fl->avg[base + k];
      }
      const auto& end_nd = fl->tree.nodes[static_cast<size_t>(exit_nid)];
      const float pot = end_nd.pot;
      const float stack = std::max(0.0f, fl->tree.config.effective_stack - std::max(end_nd.invested[0], end_nd.invested[1]));
      std::array<solver::Card, 4> tboard = {fl->board[0], fl->board[1], fl->board[2], card};

      // Build 270k ranges for TurnBoardData::build_compacted
      std::vector<float> oop270(270725, 0.0f), ip270(270725, 0.0f);
      for (size_t k = 0; k < N; ++k) {
        const auto& cc = fl->act_combos[k];
        if (cc[0] == card || cc[1] == card || cc[2] == card || cc[3] == card) continue;
        size_t gi = static_cast<size_t>(solver::choose(cc[3], 4) + solver::choose(cc[2], 3) +
                                        solver::choose(cc[1], 2) + cc[0]);
        oop270[gi] = r0[k];
        ip270[gi] = r1[k];
      }

      bool ok = false;
      try {
        solver::TurnTreeConfig tcfg;
        tcfg.turn_cfg = fl->turn_cfg;
        tcfg.turn_cfg.initial_pot = pot;
        tcfg.turn_cfg.effective_stack = stack;
        tcfg.turn_cfg.max_raises = 4;
        if (tcfg.turn_cfg.no_donk && ip_agg) tcfg.turn_cfg.oop_bet_sizes.clear();
        tcfg.river_cfg = fl->river_cfg;
        tcfg.river_cfg.add_allin = true;
        tcfg.river_cfg.allin_threshold = 0.67f;

        std::array<solver::Card, 48> tloc{};
        int tli = 0;
        for (int c = 0; c < 52; ++c) {
          if (c == tboard[0] || c == tboard[1] || c == tboard[2] || c == tboard[3]) continue;
          tloc[static_cast<size_t>(tli++)] = static_cast<solver::Card>(c);
        }
        auto oop_t = solver::project_range_to_turn(oop270, tboard, 4, tloc);
        auto ip_t = solver::project_range_to_turn(ip270, tboard, 4, tloc);
        std::vector<float> oop_c, ip_c;
        auto bd = solver::TurnBoardData::build_compacted(tboard, 4, oop_t, ip_t, oop_c, ip_c);
        std::vector<std::array<solver::Card, 4>> act_c(static_cast<size_t>(bd.num_turn_combos));
        for (int i = 0; i < bd.num_turn_combos; ++i) {
          uint32_t pk = bd.turn_packed[static_cast<size_t>(i)];
          act_c[static_cast<size_t>(i)] = {
              bd.local_to_card[pk & 0xFFu],
              bd.local_to_card[(pk >> 8) & 0xFFu],
              bd.local_to_card[(pk >> 16) & 0xFFu],
              bd.local_to_card[(pk >> 24) & 0xFFu],
          };
        }
        auto ttree = solver::GameTree::build_river(tcfg.turn_cfg);
        solver::CudaTurnSolver solver_gpu(tcfg, bd, oop_c, ip_c);
        solver_gpu.step(35);
        solver_gpu.sync();
        auto avg_t = solver_gpu.get_turn_average_strategy();
        auto evs_t = solver_gpu.compute_turn_action_evs();

        const QString cdir = cacheDirPath();
        QDir().mkpath(cdir);
        const int tpt = trainerPtFromPack(fl->pack_type);
        const QString fp = QString("%1/pt%2_f%3_n%4_t%5.pturn")
                               .arg(cdir).arg(tpt)
                               .arg(fl->flop_idx, 2, 10, QLatin1Char('0'))
                               .arg(exit_nid)
                               .arg(static_cast<int>(card), 2, 10, QLatin1Char('0'));
        ok = solver::write_pturn_v2(fp.toStdString(), exit_nid, pot, stack, tboard,
                                    act_c, oop_c, ip_c, avg_t, evs_t);
      } catch (...) {}

      QMetaObject::invokeMethod(this, [this, gen, ok, exit_nid, card]() {
        if (gen != solve_gen_.load()) return;
        busy_ = false;
        emit busyChanged();
        if (ok) loadCachedTurn(exit_nid, card);
        else { status_text_ = QStringLiteral("GPU Turn solve failed."); emit stateChanged(); }
      }, Qt::QueuedConnection);
    }).detach();
  } else if (street_ == 2 && cur_turn_) {
    auto fl = cur_flop_;
    auto ts = cur_turn_;
    const int32_t f_exit = flop_exit_nid_;
    const int32_t t_exit = turn_exit_nid_;
    const solver::Card tc = turn_card_;
    const bool ip_agg = river_ip_was_agg_;
    const auto crumbs = crumb_stack_;
    status_text_ = QString("Solving River %1 on GPU...").arg(QString::fromStdString(solver::card_to_str(card)));
    emit stateChanged();

    std::thread([this, gen, fl, ts, f_exit, t_exit, tc, ip_agg, crumbs, card]() {
      const size_t N = ts->act_combos.size();
      std::vector<float> r0 = ts->oop_reach, r1 = ts->ip_reach;
      size_t st = 0;
      for (size_t i = 0; i < crumbs.size(); ++i) if (crumbs[i].street == 2) { st = i; break; }
      for (size_t ci = st; ci + 1 < crumbs.size(); ++ci) {
        int32_t pnid = crumbs[ci].node_id, cnid = crumbs[ci + 1].node_id;
        const auto& pnd = ts->tree.nodes[static_cast<size_t>(pnid)];
        int aidx = -1;
        for (int a = 0; a < pnd.num_actions; ++a) if (ts->tree.actions[static_cast<size_t>(pnd.action_offset + a)].child == cnid) { aidx = a; break; }
        if (aidx < 0) break;
        int aid = pnd.action_node_id;
        const size_t base = static_cast<size_t>(ts->tree.node_edge_offset[static_cast<size_t>(aid)] + aidx) * N;
        auto& rr = (pnd.player == 0) ? r0 : r1;
        for (size_t k = 0; k < N; ++k) rr[k] *= ts->avg[base + k];
      }
      const auto& end_nd = ts->tree.nodes[static_cast<size_t>(t_exit)];
      const float pot = end_nd.pot;
      const float stack = std::max(0.0f, ts->tree.config.effective_stack - std::max(end_nd.invested[0], end_nd.invested[1]));
      std::array<solver::Card, 5> rboard = {ts->board[0], ts->board[1], ts->board[2], ts->board[3], card};

      std::vector<float> oop270(270725, 0.0f), ip270(270725, 0.0f);
      for (size_t k = 0; k < N; ++k) {
        const auto& cc = ts->act_combos[k];
        if (cc[0] == card || cc[1] == card || cc[2] == card || cc[3] == card) continue;
        size_t gi = static_cast<size_t>(solver::choose(cc[3], 4) + solver::choose(cc[2], 3) +
                                        solver::choose(cc[1], 2) + cc[0]);
        oop270[gi] = r0[k];
        ip270[gi] = r1[k];
      }

      bool ok = false;
      try {
        solver::BetTreeConfig rcfg = fl->river_cfg;
        rcfg.initial_pot = pot;
        rcfg.effective_stack = stack;
        if (rcfg.no_donk && ip_agg) rcfg.oop_bet_sizes.clear();
        auto rtbl = solver::RiverBoardTable::build(rboard);
        auto shands = solver::build_plo4_river_hands(rtbl);
        auto oop_s = solver::project_range_to_river(oop270, rboard, 4, shands.sorted_to_combo, rtbl.local_to_card);
        auto ip_s = solver::project_range_to_river(ip270, rboard, 4, shands.sorted_to_combo, rtbl.local_to_card);
        auto rtree = solver::GameTree::build_river(rcfg);
        solver::CudaRiverSolver rsol(rtree, shands, oop_s, ip_s);
        rsol.step(80);
        rsol.sync();
        auto avg_r = rsol.get_average_strategy();
        auto ev_res = solver::compute_river_action_evs(rtree, shands, oop_s, ip_s, avg_r);
        const auto& evs_r = ev_res.action_ev;

        // Compact active combos (>0 reach) for .priver
        std::vector<int32_t> keep;
        for (int i = 0; i < shands.num_combos; ++i) {
          if (oop_s[i] > 1e-6f || ip_s[i] > 1e-6f) keep.push_back(i);
        }
        const uint32_t n_comb = static_cast<uint32_t>(keep.size());
        const uint32_t n_edges = static_cast<uint32_t>(rtree.total_action_edges);
        std::vector<std::array<solver::Card, 4>> act_c(n_comb);
        std::vector<float> oop_c(n_comb), ip_c(n_comb);
        std::vector<float> avg_c(static_cast<size_t>(n_edges) * n_comb);
        std::vector<float> evs_c(static_cast<size_t>(n_edges) * n_comb);
        for (uint32_t j = 0; j < n_comb; ++j) {
          int si = keep[j];
          oop_c[j] = oop_s[si];
          ip_c[j] = ip_s[si];
          uint32_t pk = shands.sorted_packed[si];
          act_c[j] = {
              rtbl.local_to_card[pk & 0xFFu],
              rtbl.local_to_card[(pk >> 8) & 0xFFu],
              rtbl.local_to_card[(pk >> 16) & 0xFFu],
              rtbl.local_to_card[(pk >> 24) & 0xFFu],
          };
        }
        for (uint32_t e = 0; e < n_edges; ++e) {
          const size_t sb = static_cast<size_t>(e) * shands.num_combos;
          const size_t db = static_cast<size_t>(e) * n_comb;
          for (uint32_t j = 0; j < n_comb; ++j) {
            avg_c[db + j] = avg_r[sb + keep[j]];
            evs_c[db + j] = evs_r[sb + keep[j]];
          }
        }

        const QString cdir = cacheDirPath();
        QDir().mkpath(cdir);
        const int tpt = trainerPtFromPack(fl->pack_type);
        const QString fp = QString("%1/pt%2_f%3_n%4_t%5_tn%6_r%7.priver")
                               .arg(cdir).arg(tpt)
                               .arg(fl->flop_idx, 2, 10, QLatin1Char('0'))
                               .arg(f_exit)
                               .arg(static_cast<int>(tc), 2, 10, QLatin1Char('0'))
                               .arg(t_exit)
                               .arg(static_cast<int>(card), 2, 10, QLatin1Char('0'));
        ok = solver::write_priver_v2(fp.toStdString(), f_exit, t_exit, pot, stack, rboard,
                                     act_c, oop_c, ip_c, avg_c, evs_c);
      } catch (...) {}

      QMetaObject::invokeMethod(this, [this, gen, ok, t_exit, card]() {
        if (gen != solve_gen_.load()) return;
        busy_ = false;
        emit busyChanged();
        if (ok) loadCachedRiver(t_exit, card);
        else { status_text_ = QStringLiteral("GPU River solve failed."); emit stateChanged(); }
      }, Qt::QueuedConnection);
    }).detach();
  }
}

void Plo4ExplorerModel::setSearchQuery(const QString& q) {
  if (search_query_ == q) return;
  search_query_ = q;
  rebuildFilteredView();
}

void Plo4ExplorerModel::setCollapsed(bool c) {
  if (collapsed_ == c) return;
  collapsed_ = c;
  rebuildFilteredView();
}

void Plo4ExplorerModel::setSelectedMade(int m) {
  selected_made_ = (selected_made_ == m) ? -1 : m;
  rebuildFilteredView();
}

void Plo4ExplorerModel::setSelectedDraw(int d) {
  selected_draw_ = (selected_draw_ == d) ? -1 : d;
  rebuildFilteredView();
}

void Plo4ExplorerModel::setSelectedBlocker(int b) {
  selected_blocker_ = (selected_blocker_ == b) ? 0 : b;
  rebuildFilteredView();
}

void Plo4ExplorerModel::setSortMode(int s) {
  if (sort_mode_ == s) return;
  sort_mode_ = s;
  rebuildFilteredView();
}

void Plo4ExplorerModel::setHighlightHand(const QString& h) {
  if (highlight_hand_ == h) return;
  highlight_hand_ = h;
  highlight_mask_ = parseHeroHandMask(h);
  rebuildFilteredView();
}

void Plo4ExplorerModel::clearFilters() {
  search_query_.clear();
  selected_made_ = -1;
  selected_draw_ = -1;
  selected_blocker_ = 0;
  rebuildFilteredView();
}

void Plo4ExplorerModel::applyQuickPreset(const QString& expr) {
  search_query_ = expr;
  selected_made_ = -1;
  selected_draw_ = -1;
  selected_blocker_ = 0;
  rebuildFilteredView();
}

void Plo4ExplorerModel::rebuildFilteredView() {
  made_rows_.clear();
  draw_rows_.clear();
  blocker_rows_.clear();
  filtered_actions_.clear();
  hero_hand_summary_.clear();
  total_combos_ = 0.0;
  filtered_combos_ = 0.0;
  filtered_avg_ev_ = 0.0;

  if (node_combos_.empty() || cur_num_actions_ <= 0) {
    combo_model_.setRows({}, cur_action_labels_, cur_action_colors_, has_evs_);
    emit filterChanged();
    return;
  }

  // Full Monker / PPT PLO4 Syntax Engine + board-relative semantic tags:
  //   OR:  ',' or '|'     AND:  space, '&', or ':'     NOT:  '!' prefix
  //   Monker suited groups:  (AK), (AK)(QJ), (AKQ), (A*)
  //   Rank ranges:           JJ+, TT-66, AT+, 9876+, [A-T], [AKQ]
  //   Macros:                $B(T-A) $M(7-T) $Z(2-6) $W(A2345) $H(8-A) $L(2-7) $F(JQK) $N(A)
  //                          $R(rundown) $0g $1g $2g $ds $ss $rb $m $np $op $2p $3k
  //   Postflop suit counts:  s, ss, sss, h, hh, d, dd, c, cc (plus exact cards As, Ks, Ts, J442)
  //   Board tags:            :set :2p :tp :ovp :lp :str :fl :fh :quads :sf :air
  //                          :nfd :fd :bdfd :wrap :oesd :gs :bnf :b2f :bts :bns
  struct MonkerSlot {
    uint16_t rmask = 0x1FFF;  // 13-bit rank mask (0=2..12=A)
    uint8_t smask = 0x0F;     // 4-bit suit mask (0=c,1=d,2=h,3=s)
    int8_t sgroup = -1;       // >=0: cards sharing same sgroup must share exact same suit!
  };
  struct MonkerPattern {
    std::array<MonkerSlot, 4> cards{};
    int n_groups = 0;  // distinct parenthesized suit groups (groups must have distinct suits!)
  };
  struct Term {
    bool negate = false;
    QString tag;  // Board-relative or structural tag
    int req_suit = -1;
    int req_suit_cnt = 0;
    std::vector<MonkerPattern> patterns;  // OR of 4-card patterns (for JJ+, TT-66, 9876+, etc.)
    std::vector<float> range_270k;        // Fallback PPT parser
  };
  struct Clause {
    std::vector<Term> terms;
  };

  auto rank_bit = [](QChar ch) -> int {
    switch (ch.toUpper().unicode()) {
      case '2': return 0; case '3': return 1; case '4': return 2; case '5': return 3;
      case '6': return 4; case '7': return 5; case '8': return 6; case '9': return 7;
      case 'T': return 8; case 'J': return 9; case 'Q': return 10; case 'K': return 11;
      case 'A': return 12; default: return -1;
    }
  };
  auto suit_idx = [](QChar ch) -> int {
    switch (ch.toLower().unicode()) {
      case 'c': return 0; case 'd': return 1; case 'h': return 2; case 's': return 3;
      default: return -1;
    }
  };
  auto macro_rmask = [](const QString& m) -> uint16_t {
    if (m == "b") return 0x1F00;  // T-A
    if (m == "m") return 0x01E0;  // 7-T
    if (m == "z") return 0x001F;  // 2-6
    if (m == "w") return 0x100F;  // A,2,3,4,5
    if (m == "h") return 0x1FC0;  // 8-A
    if (m == "l") return 0x003F;  // 2-7
    if (m == "f") return 0x0E00;  // J,Q,K
    if (m == "n") return 0x1000;  // A
    return 0;
  };

  // Parse a single Monker hand pattern (supports (AK), (AK)(QJ), [A-T], $B, exact suits As, *, x)
  auto parse_single_pattern = [&](const QString& raw, MonkerPattern& out) -> bool {
    out = MonkerPattern{};
    int si = 0, cur_grp = -1, next_grp = 0;
    int i = 0;
    const int n = raw.size();
    while (i < n && si < 4) {
      QChar ch = raw[i];
      if (ch == '(') {
        if (cur_grp >= 0) return false;
        cur_grp = next_grp++;
        ++i;
        continue;
      }
      if (ch == ')') {
        if (cur_grp < 0) return false;
        cur_grp = -1;
        ++i;
        continue;
      }
      MonkerSlot sl;
      sl.sgroup = static_cast<int8_t>(cur_grp);
      if (ch == '*' || ch == 'x' || ch == 'X') {
        sl.rmask = 0x1FFF;
        ++i;
        if (i < n && suit_idx(raw[i]) >= 0 && raw[i].isLower()) {
          sl.smask = static_cast<uint8_t>(1u << suit_idx(raw[i]));
          ++i;
        }
      } else if (ch == '$') {
        if (i + 1 >= n) return false;
        QString mk = raw.mid(i + 1, 1).toLower();
        uint16_t mm = macro_rmask(mk);
        if (mm == 0) return false;
        sl.rmask = mm;
        i += 2;
        if (i < n && suit_idx(raw[i]) >= 0 && raw[i].isLower()) {
          sl.smask = static_cast<uint8_t>(1u << suit_idx(raw[i]));
          ++i;
        }
      } else if (ch == '[') {
        int close = raw.indexOf(']', i);
        if (close < 0) return false;
        QString ins = raw.mid(i + 1, close - i - 1);
        sl.rmask = 0;
        if (ins.size() == 3 && ins[1] == '-') {
          int r1 = rank_bit(ins[0]), r2 = rank_bit(ins[2]);
          if (r1 < 0 || r2 < 0) return false;
          if (r1 > r2) std::swap(r1, r2);
          for (int r = r1; r <= r2; ++r) sl.rmask |= static_cast<uint16_t>(1u << r);
        } else {
          for (QChar ic : ins) {
            int r = rank_bit(ic);
            if (r < 0) return false;
            sl.rmask |= static_cast<uint16_t>(1u << r);
          }
        }
        i = close + 1;
        if (i < n && suit_idx(raw[i]) >= 0 && raw[i].isLower()) {
          sl.smask = static_cast<uint8_t>(1u << suit_idx(raw[i]));
          ++i;
        }
      } else {
        int r = rank_bit(ch);
        if (r < 0) return false;
        sl.rmask = static_cast<uint16_t>(1u << r);
        ++i;
        if (i < n && suit_idx(raw[i]) >= 0 && raw[i].isLower()) {
          sl.smask = static_cast<uint8_t>(1u << suit_idx(raw[i]));
          ++i;
        }
      }
      out.cards[static_cast<size_t>(si++)] = sl;
    }
    if (cur_grp >= 0 && i < n && raw[i] == ')') { cur_grp = -1; ++i; }
    if (i != n || cur_grp >= 0 || si == 0) return false;
    out.n_groups = next_grp;
    return true;
  };

  // Match a 4-card combo against a MonkerPattern (exact backtracking over 24 permutations + suit groups!)
  auto match_monker_pattern = [](const MonkerPattern& pat, const int ranks[4], const int suits[4]) -> bool {
    static constexpr int kPerms[24][4] = {
        {0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 2, 3, 1}, {0, 3, 1, 2}, {0, 3, 2, 1},
        {1, 0, 2, 3}, {1, 0, 3, 2}, {1, 2, 0, 3}, {1, 2, 3, 0}, {1, 3, 0, 2}, {1, 3, 2, 0},
        {2, 0, 1, 3}, {2, 0, 3, 1}, {2, 1, 0, 3}, {2, 1, 3, 0}, {2, 3, 0, 1}, {2, 3, 1, 0},
        {3, 0, 1, 2}, {3, 0, 2, 1}, {3, 1, 0, 2}, {3, 1, 2, 0}, {3, 2, 0, 1}, {3, 2, 1, 0},
    };
    for (const auto& p : kPerms) {
      bool ok = true;
      int grp_suit[4] = {-1, -1, -1, -1};
      for (int k = 0; k < 4; ++k) {
        const auto& sl = pat.cards[static_cast<size_t>(k)];
        const int rk = ranks[p[k]], su = suits[p[k]];
        if (!((sl.rmask >> rk) & 1) || !((sl.smask >> su) & 1)) { ok = false; break; }
        if (sl.sgroup >= 0) {
          if (grp_suit[sl.sgroup] < 0) grp_suit[sl.sgroup] = su;
          else if (grp_suit[sl.sgroup] != su) { ok = false; break; }
        }
      }
      if (!ok) continue;
      // Distinct parenthesized suit groups like (AK)(QJ) must use distinct suits!
      if (pat.n_groups >= 2) {
        for (int g0 = 0; g0 < pat.n_groups && ok; ++g0)
          for (int g1 = g0 + 1; g1 < pat.n_groups; ++g1)
            if (grp_suit[g0] >= 0 && grp_suit[g0] == grp_suit[g1]) { ok = false; break; }
      }
      if (ok) return true;
    }
    return false;
  };

  std::vector<Clause> clauses;
  const QString qtrim = search_query_.trimmed();
  if (!qtrim.isEmpty()) {
    // Split OR clauses on ',' or '|'
    QString norm_or = qtrim;
    norm_or.replace(QLatin1Char('|'), QLatin1Char(','));
    for (const QString& raw_clause : norm_or.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
      Clause cl;
      // Tokenize AND terms on '&' or whitespace (preserving ':tag' tokens intact)
      QString cstr = raw_clause;
      cstr.replace(QLatin1Char('&'), QLatin1Char(' '));
      QStringList raw_tokens = cstr.split(QLatin1Char(' '), Qt::SkipEmptyParts);
      // Expand inline ':tag' or ':' AND separator (e.g. "JT98:ds", "AA:KK", "AA$ds", "AA:!rb")
      static const QStringList kBoardTags = {
          ":fd", ":nfd", ":bdfd", ":wrap", ":oesd", ":gs",
          ":set", ":2p", ":tp", ":ovp", ":lp", ":str", ":fl", ":fh", ":quads", ":sf", ":air",
          ":bnf", ":b2f", ":bts", ":bns",
          ":aa", ":kk", ":ds", ":ss", ":rb", ":rundown", ":bw",
          ":mono", ":pair", ":op", ":np", ":3k", ":trips", ":0g", ":1g", ":2g",
      };
      QStringList tokens;
      for (const QString& rt : raw_tokens) {
        if (rt.startsWith(QLatin1Char(':')) || rt.startsWith(QStringLiteral("!:"))) {
          tokens.push_back(rt);
        } else if (rt.contains(QLatin1Char(':'))) {
          auto parts = rt.split(QLatin1Char(':'), Qt::SkipEmptyParts);
          for (int pi = 0; pi < parts.size(); ++pi) {
            if (pi == 0) {
              tokens.push_back(parts[pi]);
            } else {
              const QString cand = QStringLiteral(":") + parts[pi].toLower();
              if (kBoardTags.contains(cand)) {
                tokens.push_back(QStringLiteral(":") + parts[pi]);
              } else if (parts[pi].startsWith(QLatin1Char('!')) &&
                         kBoardTags.contains(QStringLiteral(":") + parts[pi].mid(1).toLower())) {
                tokens.push_back(QStringLiteral("!:") + parts[pi].mid(1));
              } else {
                tokens.push_back(parts[pi]);
              }
            }
          }
        } else {
          tokens.push_back(rt);
        }
      }

      for (QString t : tokens) {
        t = t.trimmed();
        if (t.isEmpty()) continue;
        Term tm;
        if (t.startsWith(QLatin1Char('!'))) {
          tm.negate = true;
          t = t.mid(1).trimmed();
        }
        if (t.isEmpty()) continue;
        const QString tl = t.toLower();

        if (kBoardTags.contains(tl)) {
          tm.tag = tl;
        } else if (tl == "ds" || tl == "$ds") {
          tm.tag = QStringLiteral(":ds");
        } else if (tl == "$ss" || (tl == "ss" && street_ == 0)) {
          tm.tag = QStringLiteral(":ss");
        } else if (tl == "rb" || tl == "$rb" || tl == "rr" || tl == "$rr") {
          tm.tag = QStringLiteral(":rb");
        } else if (tl == "mono" || tl == "$m" || tl == "$mono") {
          tm.tag = QStringLiteral(":mono");
        } else if (tl == "np" || tl == "$np" || tl == "unpaired") {
          tm.tag = QStringLiteral(":np");
        } else if (tl == "op" || tl == "$op" || tl == "pair") {
          tm.tag = QStringLiteral(":op");
        } else if (tl == "2p" || tl == "$2p" || tl == "2pair") {
          tm.tag = QStringLiteral(":2p_pf");
        } else if (tl == "3k" || tl == "$3k" || tl == "trips") {
          tm.tag = QStringLiteral(":3k");
        } else if (tl == "$r" || tl == "rundown") {
          tm.tag = QStringLiteral(":rundown");
        } else if (tl == "$0g" || tl == "0g") {
          tm.tag = QStringLiteral(":0g");
        } else if (tl == "$1g" || tl == "1g") {
          tm.tag = QStringLiteral(":1g");
        } else if (tl == "$2g" || tl == "2g") {
          tm.tag = QStringLiteral(":2g");
        } else if ((tl == "s" || tl == "ss" || tl == "sss" || tl == "ssss" ||
                    tl == "h" || tl == "hh" || tl == "hhh" || tl == "hhhh" ||
                    tl == "d" || tl == "dd" || tl == "ddd" || tl == "dddd" ||
                    tl == "c" || tl == "cc" || tl == "ccc" || tl == "cccc") &&
                   (tl.size() == 1 || tl[0] == tl[1])) {
          // Bare postflop suit count filter: e.g. "s" (>=1 spade), "ss" (>=2 spades = flush/FD), "hh", "dd", "cc"
          tm.req_suit = suit_idx(tl[0]);
          tm.req_suit_cnt = tl.size();
        } else {
          // Handle Monker rank ranges: JJ+, TT-66, AT+, 9876+
          bool expanded = false;
          if (t.endsWith(QLatin1Char('+')) && t.size() >= 3) {
            QString base = t.left(t.size() - 1);
            if (base.size() == 2 && rank_bit(base[0]) >= 0 && rank_bit(base[0]) == rank_bit(base[1])) {
              // Pair+: JJ+ -> JJ, QQ, KK, AA
              int r0 = rank_bit(base[0]);
              for (int r = r0; r <= 12; ++r) {
                MonkerPattern mp;
                mp.cards[0].rmask = static_cast<uint16_t>(1u << r);
                mp.cards[1].rmask = static_cast<uint16_t>(1u << r);
                tm.patterns.push_back(mp);
              }
              expanded = true;
            } else if (base.size() == 2 && rank_bit(base[0]) > rank_bit(base[1]) && rank_bit(base[1]) >= 0) {
              // High+kicker+: AT+ -> AT, AJ, AQ, AK
              int hi = rank_bit(base[0]), lo = rank_bit(base[1]);
              for (int r = lo; r < hi; ++r) {
                MonkerPattern mp;
                mp.cards[0].rmask = static_cast<uint16_t>(1u << hi);
                mp.cards[1].rmask = static_cast<uint16_t>(1u << r);
                tm.patterns.push_back(mp);
              }
              expanded = true;
            } else if (base.size() == 4 && rank_bit(base[0]) >= 0 && rank_bit(base[1]) >= 0 &&
                       rank_bit(base[2]) >= 0 && rank_bit(base[3]) >= 0) {
              // 4-card rundown+: 9876+ -> shift all 4 ranks up until top hits A
              int rs[4] = {rank_bit(base[0]), rank_bit(base[1]), rank_bit(base[2]), rank_bit(base[3])};
              int max_r = std::max({rs[0], rs[1], rs[2], rs[3]});
              for (int sh = 0; max_r + sh <= 12; ++sh) {
                MonkerPattern mp;
                for (int k = 0; k < 4; ++k) mp.cards[static_cast<size_t>(k)].rmask = static_cast<uint16_t>(1u << (rs[k] + sh));
                tm.patterns.push_back(mp);
              }
              expanded = true;
            }
          } else if (t.size() == 5 && t[2] == QLatin1Char('-') &&
                     rank_bit(t[0]) >= 0 && rank_bit(t[0]) == rank_bit(t[1]) &&
                     rank_bit(t[3]) >= 0 && rank_bit(t[3]) == rank_bit(t[4])) {
            // Pair range: TT-66
            int r1 = rank_bit(t[0]), r2 = rank_bit(t[3]);
            if (r1 > r2) std::swap(r1, r2);
            for (int r = r1; r <= r2; ++r) {
              MonkerPattern mp;
              mp.cards[0].rmask = static_cast<uint16_t>(1u << r);
              mp.cards[1].rmask = static_cast<uint16_t>(1u << r);
              tm.patterns.push_back(mp);
            }
            expanded = true;
          }

          if (!expanded) {
            // Support trailing $ds/$ss/$rb/$np/$op/$2p/$3k or ds/rb attached directly (e.g. "JT98ds", "AA$ds")
            QString pat_s = t;
            QString extra_tag;
            static const std::pair<const char*, const char*> kDollarSuffixes[] = {
                {"$ds", ":ds"}, {"$ss", ":ss"}, {"$rb", ":rb"}, {"$rr", ":rb"},
                {"$np", ":np"}, {"$op", ":op"}, {"$2p", ":2p_pf"}, {"$3k", ":3k"},
                {"$0g", ":0g"}, {"$1g", ":1g"}, {"$2g", ":2g"},
            };
            for (const auto& [suf, tg] : kDollarSuffixes) {
              const QString qs = QString::fromLatin1(suf);
              if (pat_s.endsWith(qs, Qt::CaseInsensitive) && pat_s.size() > qs.size()) {
                pat_s = pat_s.left(pat_s.size() - qs.size());
                extra_tag = QString::fromLatin1(tg);
                break;
              }
            }
            if (extra_tag.isEmpty() && !pat_s.contains(QLatin1Char('$'))) {
              if (pat_s.endsWith(QStringLiteral("ds"), Qt::CaseInsensitive) && pat_s.size() >= 4) {
                pat_s = pat_s.left(pat_s.size() - 2);
                extra_tag = QStringLiteral(":ds");
              } else if (pat_s.endsWith(QStringLiteral("rb"), Qt::CaseInsensitive) && pat_s.size() >= 4) {
                pat_s = pat_s.left(pat_s.size() - 2);
                extra_tag = QStringLiteral(":rb");
              }
            }
            MonkerPattern mp;
            if (parse_single_pattern(pat_s, mp)) {
              tm.patterns.push_back(mp);
              if (!extra_tag.isEmpty()) {
                Term extra;
                extra.tag = extra_tag;
                cl.terms.push_back(std::move(extra));
              }
            } else {
              // Fallback to solver::parse_plo4_range for any exotic PPT expression
              try {
                tm.range_270k = solver::parse_plo4_range(t.toStdString());
              } catch (...) {
                tm.range_270k.clear();
              }
            }
          }
        }
        cl.terms.push_back(std::move(tm));
      }
      if (!cl.terms.empty()) clauses.push_back(std::move(cl));
    }
  }

  auto matches_query = [&](const NodeComboData& d) -> bool {
    if (clauses.empty()) return true;
    int ranks[4], suits[4];
    int scnt[4] = {0, 0, 0, 0};
    int rcnt[13] = {};
    for (int k = 0; k < 4; ++k) {
      ranks[k] = solver::card_rank(d.cards[k]);
      suits[k] = solver::card_suit(d.cards[k]);
      scnt[suits[k]]++;
      rcnt[ranks[k]]++;
    }
    int max_r_mult = 0, pair_r_cnt = 0;
    for (int r = 0; r < 13; ++r) {
      if (rcnt[r] > max_r_mult) max_r_mult = rcnt[r];
      if (rcnt[r] == 2) ++pair_r_cnt;
    }
    int s_ranks[4] = {ranks[0], ranks[1], ranks[2], ranks[3]};
    std::sort(s_ranks, s_ranks + 4);
    int span = (max_r_mult == 1) ? (s_ranks[3] - s_ranks[0]) : 99;

    std::array<solver::Card, 4> sc = d.cards;
    std::sort(sc.begin(), sc.end());
    size_t gidx = static_cast<size_t>(solver::choose(sc[3], 4) + solver::choose(sc[2], 3) +
                                      solver::choose(sc[1], 2) + sc[0]);
    for (const auto& cl : clauses) {
      bool all_ok = true;
      for (const auto& tm : cl.terms) {
        bool hit = false;
        if (tm.req_suit >= 0) {
          hit = (scnt[tm.req_suit] >= tm.req_suit_cnt);
        } else if (!tm.patterns.empty()) {
          for (const auto& mp : tm.patterns) {
            if (match_monker_pattern(mp, ranks, suits)) { hit = true; break; }
          }
        } else if (!tm.tag.isEmpty()) {
          const auto mb = static_cast<solver::MadeBucket>(d.made_bucket);
          const auto db = static_cast<solver::DrawBucket>(d.draw_bucket);
          if (tm.tag == ":nfd") hit = (db == solver::DrawBucket::NutFD);
          else if (tm.tag == ":fd") hit = (db == solver::DrawBucket::NutFD || db == solver::DrawBucket::NonNutFD);
          else if (tm.tag == ":bdfd") hit = (db == solver::DrawBucket::BackdoorFD);
          else if (tm.tag == ":wrap") hit = (db == solver::DrawBucket::MonsterWrap13 || db == solver::DrawBucket::OESD_Wrap8);
          else if (tm.tag == ":oesd") hit = (db == solver::DrawBucket::OESD_Wrap8);
          else if (tm.tag == ":gs") hit = (db == solver::DrawBucket::Gutshot);
          else if (tm.tag == ":sf") hit = (mb == solver::MadeBucket::StraightFlush);
          else if (tm.tag == ":quads") hit = (mb == solver::MadeBucket::Quads);
          else if (tm.tag == ":fh") hit = (mb == solver::MadeBucket::FullHouse);
          else if (tm.tag == ":fl") hit = (mb == solver::MadeBucket::Flush);
          else if (tm.tag == ":str") hit = (mb == solver::MadeBucket::Straight);
          else if (tm.tag == ":set") hit = (mb == solver::MadeBucket::Set);
          else if (tm.tag == ":2p") hit = (mb == solver::MadeBucket::TwoPair);
          else if (tm.tag == ":ovp") hit = (mb == solver::MadeBucket::Overpair);
          else if (tm.tag == ":tp") hit = (mb == solver::MadeBucket::TopPair);
          else if (tm.tag == ":lp") hit = (mb == solver::MadeBucket::LowPair);
          else if (tm.tag == ":air") hit = (mb == solver::MadeBucket::HighCard);
          else if (tm.tag == ":bnf") hit = (d.blockers & solver::kBlockNutFlush) != 0;
          else if (tm.tag == ":b2f") hit = (d.blockers & solver::kBlock2ndFlush) != 0;
          else if (tm.tag == ":bts") hit = (d.blockers & solver::kBlockTopSet) != 0;
          else if (tm.tag == ":bns") hit = (d.blockers & solver::kBlockNutStraight) != 0;
          else if (tm.tag == ":mono") hit = (scnt[0] == 4 || scnt[1] == 4 || scnt[2] == 4 || scnt[3] == 4);
          else if (tm.tag == ":np") hit = (max_r_mult == 1);
          else if (tm.tag == ":op" || tm.tag == ":pair") hit = (max_r_mult == 2 && pair_r_cnt == 1);
          else if (tm.tag == ":2p_pf") hit = (pair_r_cnt == 2);
          else if (tm.tag == ":3k" || tm.tag == ":trips") hit = (max_r_mult >= 3);
          else if (tm.tag == ":0g") hit = (span == 3);
          else if (tm.tag == ":1g") hit = (span <= 4);
          else if (tm.tag == ":2g") hit = (span <= 5);
          else {
            uint8_t pf = (street_ == 0) ? d.pf_class_flags : computePreflopClassFlags(d.cards);
            if (tm.tag == ":aa") hit = (pf & (1u << 0)) != 0;
            else if (tm.tag == ":kk") hit = (pf & (1u << 1)) != 0;
            else if (tm.tag == ":ds") hit = (pf & (1u << 3)) != 0;
            else if (tm.tag == ":ss") hit = (pf & (1u << 4)) != 0;
            else if (tm.tag == ":rb") hit = (pf & (1u << 5)) != 0;
            else if (tm.tag == ":rundown") hit = (pf & (1u << 6)) != 0;
            else if (tm.tag == ":bw") hit = (pf & (1u << 7)) != 0;
          }
        } else if (gidx < tm.range_270k.size()) {
          hit = (tm.range_270k[gidx] > 0.0f);
        }
        if (tm.negate) hit = !hit;
        if (!hit) { all_ok = false; break; }
      }
      if (all_ok) return true;
    }
    return false;
  };

  struct BucketAgg {
    double w = 0.0;
    double ev_sum = 0.0;
    std::array<double, 8> af{};
  };
  std::array<BucketAgg, 12> made_agg{};
  std::array<BucketAgg, 7> draw_agg{};
  std::array<BucketAgg, 4> blk_agg{};
  std::array<BucketAgg, 8> pf_agg{};

  std::array<double, 8> filt_freq{};
  std::array<double, 8> filt_ev{};
  double filt_best_ev_sum = 0.0;

  std::vector<const NodeComboData*> matched;
  matched.reserve(node_combos_.size());

  for (const auto& d : node_combos_) {
    const double w = static_cast<double>(d.weight);
    total_combos_ += w;

    // Hero hand summary
    if (highlight_mask_ != 0 && d.mask == highlight_mask_) {
      hero_hand_summary_["handStr"] = formatPlo4HandPretty(d.cards);
      hero_hand_summary_["cardsList"] = formatPlo4CardsList(d.cards);
      hero_hand_summary_["weight"] = w;
      hero_hand_summary_["bestEv"] = static_cast<double>(d.best_ev);
      hero_hand_summary_["madeCat"] = QString::fromUtf8(solver::made_bucket_name(static_cast<solver::MadeBucket>(d.made_bucket)));
      hero_hand_summary_["drawCat"] = QString::fromUtf8(solver::draw_bucket_name(static_cast<solver::DrawBucket>(d.draw_bucket)));
      QVariantList hf;
      for (int a = 0; a < cur_num_actions_; ++a) {
        QVariantMap am;
        am["label"] = cur_action_labels_[a];
        am["color"] = cur_action_colors_[a];
        am["pct"] = static_cast<double>(d.freqs[a] * 100.0f);
        am["ev"] = static_cast<double>(d.evs[a]);
        hf.push_back(am);
      }
      hero_hand_summary_["freqs"] = hf;
    }

    const bool q_ok = matches_query(d);
    if (!q_ok) continue;

    // Accumulate category breakdowns over query-matched range
    if (street_ == 0) {
      for (int c = 0; c < 8; ++c) {
        if (d.pf_class_flags & (1u << c)) {
          pf_agg[c].w += w;
          for (int a = 0; a < cur_num_actions_; ++a) pf_agg[c].af[a] += w * d.freqs[a];
        }
      }
    } else {
      if (d.made_bucket < 12) {
        auto& b = made_agg[d.made_bucket];
        b.w += w;
        b.ev_sum += w * d.best_ev;
        for (int a = 0; a < cur_num_actions_; ++a) b.af[a] += w * d.freqs[a];
      }
      if (d.draw_bucket < 7) {
        auto& b = draw_agg[d.draw_bucket];
        b.w += w;
        b.ev_sum += w * d.best_ev;
        for (int a = 0; a < cur_num_actions_; ++a) b.af[a] += w * d.freqs[a];
      }
      for (int bi = 0; bi < 4; ++bi) {
        if (d.blockers & (1u << bi)) {
          auto& b = blk_agg[bi];
          b.w += w;
          b.ev_sum += w * d.best_ev;
          for (int a = 0; a < cur_num_actions_; ++a) b.af[a] += w * d.freqs[a];
        }
      }
    }

    // Apply clicked category/draw/blocker filters
    if (street_ == 0) {
      if (selected_made_ >= 0 && selected_made_ < 8 && !(d.pf_class_flags & (1u << selected_made_))) continue;
    } else {
      if (selected_made_ >= 0 && d.made_bucket != static_cast<uint8_t>(selected_made_)) continue;
      if (selected_draw_ >= 0 && d.draw_bucket != static_cast<uint8_t>(selected_draw_)) continue;
      if (selected_blocker_ != 0 && (d.blockers & static_cast<uint8_t>(selected_blocker_)) == 0) continue;
    }

    filtered_combos_ += w;
    filt_best_ev_sum += w * d.best_ev;
    for (int a = 0; a < cur_num_actions_; ++a) {
      filt_freq[a] += w * d.freqs[a];
      filt_ev[a] += w * d.evs[a];
    }
    matched.push_back(&d);
  }

  filtered_avg_ev_ = (has_evs_ && filtered_combos_ > 1e-9) ? (filt_best_ev_sum / filtered_combos_) : 0.0;

  for (int a = 0; a < cur_num_actions_; ++a) {
    QVariantMap am;
    am["label"] = cur_action_labels_[a];
    am["color"] = cur_action_colors_[a];
    am["freqPct"] = (filtered_combos_ > 1e-9) ? (100.0 * filt_freq[a] / filtered_combos_) : 0.0;
    am["evBb"] = (has_evs_ && filtered_combos_ > 1e-9) ? (filt_ev[a] / filtered_combos_) : 0.0;
    filtered_actions_.push_back(am);
  }

  auto make_cat_row = [&](int id, const QString& name, const BucketAgg& agg, bool selected) {
    QVariantMap m;
    m["id"] = id;
    m["name"] = name;
    m["combos"] = agg.w;
    m["pct"] = (total_combos_ > 1e-9) ? (100.0 * agg.w / total_combos_) : 0.0;
    m["avgEv"] = (has_evs_ && agg.w > 1e-9) ? (agg.ev_sum / agg.w) : 0.0;
    m["hasEv"] = has_evs_;
    m["selected"] = selected;
    QVariantList fl;
    for (int a = 0; a < cur_num_actions_; ++a) {
      QVariantMap fm;
      fm["pct"] = (agg.w > 1e-9) ? (100.0 * agg.af[a] / agg.w) : 0.0;
      fm["color"] = cur_action_colors_[a];
      fl.push_back(fm);
    }
    m["freqs"] = fl;
    return m;
  };

  if (street_ == 0) {
    for (int c = 0; c < 8; ++c) {
      if (pf_agg[c].w > 1e-6) {
        made_rows_.push_back(make_cat_row(c, QString::fromUtf8(preflopClassName(c)), pf_agg[c], selected_made_ == c));
      }
    }
  } else {
    for (int b = 10; b >= 0; --b) {
      if (made_agg[b].w > 1e-6) {
        made_rows_.push_back(make_cat_row(b, QString::fromUtf8(solver::made_bucket_name(static_cast<solver::MadeBucket>(b))),
                                          made_agg[b], selected_made_ == b));
      }
    }
    if (street_ < 3) {
      for (int b = 6; b >= 0; --b) {
        if (draw_agg[b].w > 1e-6) {
          draw_rows_.push_back(make_cat_row(b, QString::fromUtf8(solver::draw_bucket_name(static_cast<solver::DrawBucket>(b))),
                                            draw_agg[b], selected_draw_ == b));
        }
      }
    }
    static constexpr const char* kBlkNames[4] = {
        "Nut Flush Blocker", "2nd Flush Blocker", "Top Board Blocker", "Straight Blocker",
    };
    for (int bi = 0; bi < 4; ++bi) {
      int flag = 1 << bi;
      if (blk_agg[bi].w > 1e-6) {
        blocker_rows_.push_back(make_cat_row(flag, QString::fromUtf8(kBlkNames[bi]), blk_agg[bi], selected_blocker_ == flag));
      }
    }
  }

  // Build display rows (optionally collapsed by rank+suit pattern)
  std::vector<Plo4ComboDisplayRow> rows;
  if (collapsed_ && street_ > 0) {
    struct GroupAcc {
      Plo4ComboDisplayRow rep;
      double w_sum = 0.0;
      double ev_best_sum = 0.0;
      double ev_diff_sum = 0.0;
      std::array<double, 8> f_sum{};
      std::array<double, 8> e_sum{};
      int cnt = 0;
    };
    std::unordered_map<uint64_t, GroupAcc> groups;
    groups.reserve(matched.size() / 4 + 16);

    for (const auto* d : matched) {
      std::array<solver::Card, 4> sc = d->cards;
      std::sort(sc.begin(), sc.end(), [](solver::Card a, solver::Card b) {
        int ra = solver::card_rank(a), rb = solver::card_rank(b);
        if (ra != rb) return ra > rb;
        return solver::card_suit(a) > solver::card_suit(b);
      });
      // Group key: 4 ranks + made_bucket + draw_bucket + blockers
      uint64_t key = (static_cast<uint64_t>(solver::card_rank(sc[0])) << 0) |
                     (static_cast<uint64_t>(solver::card_rank(sc[1])) << 4) |
                     (static_cast<uint64_t>(solver::card_rank(sc[2])) << 8) |
                     (static_cast<uint64_t>(solver::card_rank(sc[3])) << 12) |
                     (static_cast<uint64_t>(d->made_bucket) << 16) |
                     (static_cast<uint64_t>(d->draw_bucket) << 20) |
                     (static_cast<uint64_t>(d->blockers) << 24);
      auto& g = groups[key];
      if (g.cnt == 0) {
        QString rstr;
        for (int i = 0; i < 4; ++i) rstr += QLatin1Char(kRankChars[solver::card_rank(sc[i])]);
        g.rep.hand_str = rstr;
        g.rep.cards_list = formatPlo4CardsList(sc);
        g.rep.num_actions = cur_num_actions_;
        g.rep.made_bucket = d->made_bucket;
        g.rep.draw_bucket = d->draw_bucket;
        g.rep.blockers = d->blockers;
      }
      if (highlight_mask_ != 0 && d->mask == highlight_mask_) g.rep.is_hero_hand = true;
      g.cnt++;
      g.w_sum += d->weight;
      g.ev_best_sum += d->weight * d->best_ev;
      g.ev_diff_sum += d->weight * d->ev_diff;
      for (int a = 0; a < cur_num_actions_; ++a) {
        g.f_sum[a] += d->weight * d->freqs[a];
        g.e_sum[a] += d->weight * d->evs[a];
      }
    }
    rows.reserve(groups.size());
    for (auto& [k, g] : groups) {
      g.rep.weight = g.w_sum;
      g.rep.combo_count = g.cnt;
      g.rep.best_ev = (g.w_sum > 1e-9) ? static_cast<float>(g.ev_best_sum / g.w_sum) : 0.0f;
      g.rep.ev_diff = (g.w_sum > 1e-9) ? static_cast<float>(g.ev_diff_sum / g.w_sum) : 0.0f;
      for (int a = 0; a < cur_num_actions_; ++a) {
        g.rep.freqs[a] = (g.w_sum > 1e-9) ? static_cast<float>(g.f_sum[a] / g.w_sum) : 0.0f;
        g.rep.evs[a] = (g.w_sum > 1e-9) ? static_cast<float>(g.e_sum[a] / g.w_sum) : 0.0f;
      }
      rows.push_back(std::move(g.rep));
    }
  } else {
    rows.reserve(matched.size());
    for (const auto* d : matched) {
      Plo4ComboDisplayRow r;
      r.hand_str = formatPlo4HandPretty(d->cards);
      r.cards_list = formatPlo4CardsList(d->cards);
      r.weight = d->weight;
      r.combo_count = 1;
      r.num_actions = cur_num_actions_;
      r.freqs = d->freqs;
      r.evs = d->evs;
      r.best_ev = d->best_ev;
      r.ev_diff = d->ev_diff;
      r.made_bucket = d->made_bucket;
      r.draw_bucket = d->draw_bucket;
      r.blockers = d->blockers;
      r.is_hero_hand = (highlight_mask_ != 0 && d->mask == highlight_mask_);
      rows.push_back(std::move(r));
    }
  }

  // Sort rows (Hero hand always pinned to top if present!)
  const int sm = sort_mode_;
  std::sort(rows.begin(), rows.end(), [sm](const Plo4ComboDisplayRow& a, const Plo4ComboDisplayRow& b) {
    if (a.is_hero_hand != b.is_hero_hand) return a.is_hero_hand > b.is_hero_hand;
    if (sm == -2) return a.weight > b.weight;
    if (sm == -1) return a.best_ev > b.best_ev;
    if (sm >= 0 && sm < 8) {
      if (std::abs(a.freqs[sm] - b.freqs[sm]) > 1e-4f) return a.freqs[sm] > b.freqs[sm];
      return a.weight > b.weight;
    }
    return a.weight > b.weight;
  });

  combo_model_.setRows(std::move(rows), cur_action_labels_, cur_action_colors_, has_evs_);
  emit filterChanged();
}

void Plo4ExplorerModel::openFromTrainer(int trainerPotType, int flopIdx, int targetStreet,
                                        const QVariantList& flopActionIndices,
                                        int turnCard, const QVariantList& turnActionIndices,
                                        int riverCard, const QVariantList& riverActionIndices,
                                        const QString& heroHandStr,
                                        int preflopNodeId) {
  highlight_hand_ = heroHandStr;
  highlight_mask_ = parseHeroHandMask(heroHandStr);
  search_query_.clear();
  selected_made_ = -1;
  selected_draw_ = -1;
  selected_blocker_ = 0;

  if (targetStreet == 0) {
    setPackType(0);
    if (pf_loaded_ && preflopNodeId >= 0 && preflopNodeId < static_cast<int>(pf_tree_.nodes.size())) {
      pf_node_id_ = preflopNodeId;
      crumb_stack_.clear();
      crumb_stack_.push_back({0, preflopNodeId, QStringLiteral("Preflop Node"),
                              static_cast<double>(pf_tree_.nodes[static_cast<size_t>(preflopNodeId)].pot)});
      computeNodeState();
    }
    return;
  }

  const int pt = packFromTrainerPt(trainerPotType);
  pack_type_ = pt;
  refreshFlopList();
  flop_index_ = flopIdx;
  if (!loadFlop(pt, flopIdx)) return;

  for (const QVariant& av : flopActionIndices) {
    takeAction(av.toInt());
  }
  if (targetStreet >= 2 && turnCard >= 0 && turnCard < 52 && at_street_exit_) {
    if (loadCachedTurn(flop_exit_nid_, static_cast<solver::Card>(turnCard))) {
      for (const QVariant& av : turnActionIndices) {
        takeAction(av.toInt());
      }
      if (targetStreet >= 3 && riverCard >= 0 && riverCard < 52 && at_street_exit_) {
        if (loadCachedRiver(turn_exit_nid_, static_cast<solver::Card>(riverCard))) {
          for (const QVariant& av : riverActionIndices) {
            takeAction(av.toInt());
          }
        }
      }
    }
  }
}

}  // namespace studio
