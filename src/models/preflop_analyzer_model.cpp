#include "models/preflop_analyzer_model.hpp"
#include "models/monker_plo4_filter.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

#include "solver_engine/cards.hpp"

namespace studio {

namespace {

const std::array<QString, 11> kCatNames = {
    "All Hands",        "AAxx (Aces)",      "KKxx (Kings)",     "QQ–JJ Pairs",
    "TT–22 Pairs",      "Double-Paired",    "Broadway",         "Rundowns (0–1 gap)",
    "A-High Suited",    "Trips / Quads",    "Other / Disconn.",
};

int classify_plo4_preflop(const int r[4], const int suit_cnt[4], const int rank_cnt[13]) {
  int max_rc = 0, pair_cnt = 0;
  for (int rk = 0; rk < 13; ++rk) {
    if (rank_cnt[rk] > max_rc) max_rc = rank_cnt[rk];
    if (rank_cnt[rk] == 2) ++pair_cnt;
  }
  if (max_rc >= 3) return 9;          // Trips / Quads
  if (rank_cnt[12] == 2) return 1;    // AAxx
  if (rank_cnt[11] == 2) return 2;    // KKxx
  if (pair_cnt == 2) return 5;        // Double-Paired (non-AA/KK)
  if (rank_cnt[10] == 2 || rank_cnt[9] == 2) return 3;  // QQ-JJ
  if (pair_cnt == 1) return 4;        // TT-22

  // Unpaired 4-card hands (r is sorted descending: r[0] > r[1] > r[2] > r[3]).
  if (r[3] >= 8) return 6;            // Broadway (all >= T)
  if (r[0] - r[3] <= 4) return 7;     // Rundowns (0-gap or 1-gap)
  // A-high suited (Ace shares suit with at least one other card)
  if (r[0] == 12) {
    for (int su = 0; su < 4; ++su) {
      if (suit_cnt[su] >= 2) return 8;
    }
  }
  return 10;
}

}  // namespace

PreflopHandListModel::PreflopHandListModel(QObject* parent) : QAbstractListModel(parent) {}

int PreflopHandListModel::rowCount(const QModelIndex& parent) const {
  if (parent.isValid()) return 0;
  return static_cast<int>(rows_.size());
}

QVariant PreflopHandListModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(rows_.size())) {
    return {};
  }
  const auto& r = rows_[static_cast<size_t>(index.row())];
  switch (role) {
    case HandTextRole: return r.hand_text;
    case SuitTagRole: return r.suit_tag;
    case CategoryRole: return r.category;
    case CombosRole: return r.mult;
    case ReachPctRole: return r.reach_pct;
    case CardsRole: return r.cards;
    case ActionLabelsRole: return action_labels_;
    case ActionColorsRole: return action_colors_;
    case ActionProbsRole: {
      QVariantList list;
      list.reserve(static_cast<int>(r.probs.size()));
      for (double p : r.probs) list.push_back(p);
      return list;
    }
    default: return {};
  }
}

QHash<int, QByteArray> PreflopHandListModel::roleNames() const {
  return {
      {HandTextRole, "handText"},
      {SuitTagRole, "suitTag"},
      {CategoryRole, "category"},
      {CombosRole, "combos"},
      {ReachPctRole, "reachPct"},
      {ActionProbsRole, "actionProbs"},
      {ActionLabelsRole, "actionLabels"},
      {ActionColorsRole, "actionColors"},
      {CardsRole, "cards"},
  };
}

void PreflopHandListModel::setRows(std::vector<Row> rows, QStringList action_labels,
                                   QStringList action_colors) {
  beginResetModel();
  rows_ = std::move(rows);
  action_labels_ = std::move(action_labels);
  action_colors_ = std::move(action_colors);
  endResetModel();
}

PreflopAnalyzerModel::PreflopAnalyzerModel(QObject* parent) : QObject(parent) {
  rescanLibrary();
  // Auto-load the first NLHE Heads-Up sim (100bb) by default.
  for (const auto& s : library_sims_) {
    if (s.format == selected_format_) {
      selectSim(s.load_path);
      return;
    }
  }
  if (!library_sims_.empty()) {
    selected_format_ = library_sims_.front().format;
    selectSim(library_sims_.front().load_path);
  }
}

void PreflopAnalyzerModel::rescanLibrary() {
  library_sims_.clear();
  QDir home(QDir::homePath());
  const QStringList dirs = home.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);

  auto read_json_iter = [](const QString& json_path) -> int {
    QFile f(json_path);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    QJsonDocument doc = QJsonDocument::fromJson(f.read(256));
    if (doc.isObject()) return doc.object().value("outer_iter").toInt();
    // Fallback quick parse of "outer_iter": N
    QByteArray head = f.read(128);
    f.seek(0);
    head = f.read(128);
    int idx = head.indexOf("outer_iter");
    if (idx >= 0) {
      int col = head.indexOf(':', idx);
      if (col >= 0) {
        QByteArray num;
        for (int i = col + 1; i < head.size(); ++i) {
          char ch = head[i];
          if (ch >= '0' && ch <= '9') num.append(ch);
          else if (!num.isEmpty()) break;
        }
        return num.toInt();
      }
    }
    return 0;
  };

  for (const QString& dname : dirs) {
    const QString full_dir = home.filePath(dname);
    const QString json_p = full_dir + QStringLiteral("/all_ranges.json");
    const QString bin_p = full_dir + QStringLiteral("/preflop_state.bin");

    if (dname.startsWith(QStringLiteral("hunl_")) && QFileInfo::exists(json_p)) {
      // Skip early 25f/49f/r3b9/v2/v3 scratch test dirs from primary stack tabs.
      if (dname.contains("_25f") || dname.contains("_49f") || dname.contains("r3b9") ||
          dname.contains("pio_match") || dname.contains("_v2_") || dname.contains("_v3_")) {
        continue;
      }
      LibrarySim sim;
      sim.format = QStringLiteral("NLHE Heads-Up");
      sim.dir_path = full_dir;
      sim.load_path = json_p;

      int stack_bb = 100;
      if (dname.contains("200bb")) stack_bb = 200;
      else if (dname.contains("150bb")) stack_bb = 150;
      else if (dname.contains("50bb")) stack_bb = 50;

      const bool is_ante = dname.contains("ante");
      const bool has_5b = dname.contains("_5b");
      const bool is_limp = dname.contains("limp");
      if (is_limp) {
        sim.label = QString("%1bb · Limp").arg(stack_bb);
        sim.sort_key = stack_bb * 10 + 2;
      } else if (is_ante) {
        sim.label = QString("%1bb · 0.25 Ante").arg(stack_bb);
        sim.sort_key = stack_bb * 10 + 1;
      } else if (has_5b) {
        sim.label = QString("%1bb · Deep").arg(stack_bb);
        sim.sort_key = stack_bb * 10;
      } else {
        sim.label = QString("%1bb").arg(stack_bb);
        sim.sort_key = stack_bb * 10;
      }

      int it = read_json_iter(json_p);
      QString flops_tag = dname.contains("1755f") ? "1755f"
                        : (dname.contains("184f") ? "184f" : (dname.contains("74f") ? "74f" : ""));
      sim.sublabel = flops_tag.isEmpty() ? QString("iter %1").arg(it)
                                         : QString("%1 · iter %2").arg(flops_tag).arg(it);
      library_sims_.push_back(std::move(sim));
    } else if (dname.startsWith(QStringLiteral("mtt_")) && QFileInfo::exists(json_p)) {
      LibrarySim sim;
      sim.format = QStringLiteral("NLHE 8-Max MTT");
      sim.dir_path = full_dir;
      sim.load_path = json_p;
      int stack_bb = 25;
      if (dname.contains("50bb")) stack_bb = 50;
      else if (dname.contains("40bb")) stack_bb = 40;
      else if (dname.contains("30bb")) stack_bb = 30;
      else if (dname.contains("25bb")) stack_bb = 25;
      else if (dname.contains("20bb")) stack_bb = 20;
      else if (dname.contains("15bb")) stack_bb = 15;
      const bool exact_b = dname.contains("exact") || dname.contains("bunch");
      sim.label = exact_b ? QString("%1bb · 8-Max Bunched").arg(stack_bb)
                          : QString("%1bb · 8-Max MTT").arg(stack_bb);
      sim.sort_key = stack_bb * 10 + (exact_b ? 0 : 1);
      int it = read_json_iter(json_p);
      sim.sublabel = QString("BBA · iter %1").arg(it);
      library_sims_.push_back(std::move(sim));
    } else if (dname.startsWith(QStringLiteral("plo4_")) && QFileInfo::exists(bin_p)) {
      LibrarySim sim;
      sim.format = QStringLiteral("PLO4 Heads-Up");
      sim.dir_path = full_dir;
      sim.load_path = bin_p;
      if (dname.contains("74f")) {
        sim.label = QStringLiteral("100bb · 74f Rakeless");
        sim.sort_key = 10;
      } else if (dname.contains("100f")) {
        sim.label = QStringLiteral("100bb · 100f Cloud");
        sim.sort_key = 20;
      } else if (dname.contains("nolimp")) {
        sim.label = QStringLiteral("100bb · 49f No-Limp");
        sim.sort_key = 30;
      } else if (dname.contains("d3")) {
        sim.label = QStringLiteral("100bb · 49f Depth-3");
        sim.sort_key = 40;
      } else {
        sim.label = dname;
        sim.sort_key = 50;
      }
      sim.sublabel = QStringLiteral("PLO4");
      library_sims_.push_back(std::move(sim));
    }
  }

  // Register Monker 5k PLO4 Heads-Up ranges as the primary default PLO4 Heads-Up sim
  {
    const QString monker_dir = home.filePath(QStringLiteral("monker_5k_plo4_ranges"));
    if (QFileInfo::exists(QDir(monker_dir).filePath(QStringLiteral("SRP_ip_btn.plorng")))) {
      LibrarySim sim;
      sim.format = QStringLiteral("PLO4 Heads-Up");
      sim.dir_path = monker_dir;
      sim.load_path = monker_dir;
      sim.label = QStringLiteral("100bb · Monker 5k");
      const bool has_limp = QFileInfo::exists(QDir(monker_dir).filePath(QStringLiteral("limp/btn_limp.plorng")));
      sim.sublabel = has_limp ? QStringLiteral("Limp + 3B/4B/5B") : QStringLiteral("Monker 5k");
      sim.sort_key = 1;
      library_sims_.push_back(std::move(sim));
    }
  }

  std::sort(library_sims_.begin(), library_sims_.end(), [](const LibrarySim& a, const LibrarySim& b) {
    if (a.format != b.format) return a.format < b.format;
    if (a.sort_key != b.sort_key) return a.sort_key < b.sort_key;
    return a.label < b.label;
  });

  library_formats_.clear();
  for (const auto& s : library_sims_) {
    if (!library_formats_.contains(s.format)) library_formats_.push_back(s.format);
  }
  if (!library_formats_.isEmpty() && !library_formats_.contains(selected_format_)) {
    selected_format_ = library_formats_.first();
  }
  emit libraryChanged();
}

QVariantList PreflopAnalyzerModel::librarySims() const {
  QVariantList out;
  for (const auto& s : library_sims_) {
    if (s.format != selected_format_) continue;
    QVariantMap m;
    m["format"] = s.format;
    m["label"] = s.label;
    m["sublabel"] = s.sublabel;
    m["dirPath"] = s.dir_path;
    m["loadPath"] = s.load_path;
    m["active"] = (s.dir_path == active_sim_dir_);
    out.push_back(m);
  }
  return out;
}

void PreflopAnalyzerModel::setSelectedFormat(const QString& fmt) {
  if (fmt == selected_format_) return;
  selected_format_ = fmt;
  emit libraryChanged();
  // Auto-select the first sim in the newly chosen format if active sim isn't in it.
  bool already_in_fmt = false;
  for (const auto& s : library_sims_) {
    if (s.format == selected_format_ && s.dir_path == active_sim_dir_) {
      already_in_fmt = true;
      break;
    }
  }
  if (!already_in_fmt) {
    for (const auto& s : library_sims_) {
      if (s.format == selected_format_) {
        selectSim(s.load_path);
        break;
      }
    }
  }
}

void PreflopAnalyzerModel::selectSim(const QString& path) {
  const int prev_node = selected_node_;
  if (loadCheckpoint(path)) {
    const int max_n = is_nlhe_ ? static_cast<int>(nlhe_nodes_.size())
                               : static_cast<int>(tree_.action_nodes.size());
    if (prev_node > 0 && prev_node < max_n) {
      setSelectedNodeIndex(prev_node);
    }
  }
}

void PreflopAnalyzerModel::ensureIsoBuilt() {
  if (iso_built_) return;
  iso_ = solver::Plo4PreflopIsoMap::build();
  const int C = solver::kNumPlo4CanonicalHands;
  meta_.resize(static_cast<size_t>(C));

  static constexpr char kRankCh[14] = "23456789TJQKA";
  for (int c = 0; c < C; ++c) {
    uint32_t pk = iso_.canon_rep_cards[static_cast<size_t>(c)];
    std::array<solver::Card, 4> cs = {
        static_cast<solver::Card>(pk & 0xFF),
        static_cast<solver::Card>((pk >> 8) & 0xFF),
        static_cast<solver::Card>((pk >> 16) & 0xFF),
        static_cast<solver::Card>((pk >> 24) & 0xFF),
    };
    std::sort(cs.begin(), cs.end(), [](solver::Card a, solver::Card b) {
      if (solver::card_rank(a) != solver::card_rank(b))
        return solver::card_rank(a) > solver::card_rank(b);
      return solver::card_suit(a) > solver::card_suit(b);
    });

    int r[4], suit_cnt[4] = {0, 0, 0, 0}, rank_cnt[13] = {0};
    QStringList card_list;
    QString rk_str;
    QString full_str;
    for (int i = 0; i < 4; ++i) {
      r[i] = solver::card_rank(cs[i]);
      int su = solver::card_suit(cs[i]);
      suit_cnt[su]++;
      rank_cnt[r[i]]++;
      QString cs_str = QString::fromStdString(solver::card_to_str(cs[i]));
      card_list.push_back(cs_str);
      rk_str.append(kRankCh[r[i]]);
      full_str.append(cs_str);
    }

    int suit_pairs = 0, max_sc = 0;
    for (int su = 0; su < 4; ++su) {
      if (suit_cnt[su] == 2) ++suit_pairs;
      if (suit_cnt[su] > max_sc) max_sc = suit_cnt[su];
    }

    auto& m = meta_[static_cast<size_t>(c)];
    m.hand_text = full_str;
    m.rank_key = rk_str;
    m.cards = card_list;
    m.raw_cards = {cs[0], cs[1], cs[2], cs[3]};
    m.mult = iso_.canon_mult[static_cast<size_t>(c)];
    m.rank_score = (r[0] << 12) | (r[1] << 8) | (r[2] << 4) | r[3];

    if (suit_pairs == 2) {
      m.suit_tag = QStringLiteral("ds");
      m.suit_bucket = 1;
    } else if (max_sc == 2) {
      m.suit_tag = QStringLiteral("ss");
      m.suit_bucket = 2;
    } else if (max_sc >= 3) {
      m.suit_tag = (max_sc == 4) ? QStringLiteral("4s") : QStringLiteral("3s");
      m.suit_bucket = 3;
    } else {
      m.suit_tag = QStringLiteral("r");
      m.suit_bucket = 4;
    }
    m.cat_bucket = classify_plo4_preflop(r, suit_cnt, rank_cnt);
  }
  iso_built_ = true;
}

QString PreflopAnalyzerModel::actionColor(solver::PreflopAction::Kind kind) {
  switch (kind) {
    case solver::PreflopAction::Kind::Fold: return QStringLiteral("#4A6FA5");
    case solver::PreflopAction::Kind::Check:
    case solver::PreflopAction::Kind::Call: return QStringLiteral("#34C78A");
    case solver::PreflopAction::Kind::Raise: return QStringLiteral("#E06C4C");
    case solver::PreflopAction::Kind::AllIn: return QStringLiteral("#D93F58");
  }
  return QStringLiteral("#9299A8");
}

QString PreflopAnalyzerModel::actionColorFromKind(const QString& kind) {
  if (kind == QLatin1String("Fold")) return QStringLiteral("#4A6FA5");
  if (kind == QLatin1String("Check") || kind == QLatin1String("Call")) return QStringLiteral("#34C78A");
  if (kind == QLatin1String("Raise")) return QStringLiteral("#E06C4C");
  if (kind == QLatin1String("AllIn")) return QStringLiteral("#B83280");
  return QStringLiteral("#9299A8");
}

bool PreflopAnalyzerModel::loadNlheJson(const QString& json_path) {
  QFile f(json_path);
  if (!f.open(QIODevice::ReadOnly)) {
    status_text_ = QStringLiteral("Could not open NLHE ranges file: ") + json_path;
    emit dataChanged();
    return false;
  }

  QJsonParseError err{};
  const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
  if (err.error != QJsonParseError::NoError || !doc.isObject()) {
    status_text_ = QStringLiteral("Invalid NLHE JSON: ") + err.errorString();
    emit dataChanged();
    return false;
  }

  const QJsonObject root = doc.object();
  const QJsonArray nodes_arr = root.value(QStringLiteral("nodes")).toArray();
  if (nodes_arr.isEmpty()) {
    status_text_ = QStringLiteral("NLHE JSON contains no decision nodes.");
    emit dataChanged();
    return false;
  }

  std::vector<NlheNodeData> parsed;
  parsed.reserve(static_cast<size_t>(nodes_arr.size()));

  for (const QJsonValue& nv : nodes_arr) {
    const QJsonObject no = nv.toObject();
    NlheNodeData nd;
    nd.title = no.value(QStringLiteral("title")).toString();
    nd.subtitle = no.value(QStringLiteral("subtitle")).toString();

    // Parse "BTN_Root (BTN)" -> raw_key="BTN_Root", clean_label="BTN Root", player="BTN"
    const int paren = nd.title.indexOf(QLatin1Char('('));
    if (paren > 0 && nd.title.endsWith(QLatin1Char(')'))) {
      nd.raw_key = nd.title.left(paren).trimmed();
      nd.clean_label = nd.raw_key;
      nd.clean_label.replace(QLatin1Char('_'), QLatin1Char(' '));
      nd.player = nd.title.mid(paren + 1, nd.title.size() - paren - 2).trimmed();
    } else {
      nd.raw_key = nd.title.trimmed();
      nd.clean_label = nd.raw_key;
      nd.clean_label.replace(QLatin1Char('_'), QLatin1Char(' '));
      nd.player = nd.title.startsWith(QLatin1String("BB")) ? QStringLiteral("BB") : QStringLiteral("BTN");
    }

    // Format human-readable MTT multiway spot labels & badges when applicable
    const QString raw = nd.clean_label;
    if (raw.endsWith(QLatin1String(" Open"))) {
      nd.clean_label = QStringLiteral("Unopened (RFI)");
      nd.spot_badge = QStringLiteral("RFI");
    } else {
      const QStringList parts = raw.split(QLatin1Char(' '), Qt::SkipEmptyParts);
      if (parts.size() >= 2 && parts.last() == nd.player) {
        QStringList desc;
        bool has_limp = false;
        int callers = 0;
        for (int i = 0; i < parts.size() - 1; ++i) {
          const QString& tok = parts[i];
          if (tok.endsWith(QLatin1Char('R'))) {
            desc.push_back(tok.left(tok.size() - 1) + QStringLiteral(" Open"));
          } else if (tok.endsWith(QLatin1Char('L'))) {
            desc.push_back(tok.left(tok.size() - 1) + QStringLiteral(" Limp"));
            has_limp = true;
          } else if (tok.endsWith(QLatin1Char('C'))) {
            desc.push_back(tok.left(tok.size() - 1) + QStringLiteral(" Call"));
            ++callers;
          } else if (tok.endsWith(QLatin1Char('3'))) {
            desc.push_back(tok.left(tok.size() - 1) + QStringLiteral(" 3-Bet"));
          } else if (tok.endsWith(QLatin1Char('J'))) {
            desc.push_back(tok.left(tok.size() - 1) + QStringLiteral(" Jam"));
          } else {
            desc.push_back(tok);
          }
        }
        nd.clean_label = QStringLiteral("vs ") + desc.join(QStringLiteral(" + "));
        nd.spot_badge = (callers >= 1 || parts.size() >= 3) ? QStringLiteral("3-Way")
                      : (has_limp ? QStringLiteral("vs Limp") : QStringLiteral("2-Way"));
      }
    }

    nd.reach.fill(1.0);
    const QJsonArray r_arr = no.value(QStringLiteral("reach")).toArray();
    if (r_arr.size() == 169) {
      for (int i = 0; i < 169; ++i) nd.reach[static_cast<size_t>(i)] = r_arr[i].toDouble();
    }

    const QJsonArray a_arr = no.value(QStringLiteral("actions")).toArray();
    const QJsonArray ch_arr = no.value(QStringLiteral("children")).toArray();
    for (int ai = 0; ai < a_arr.size(); ++ai) {
      const QJsonObject ao = a_arr[ai].toObject();
      NlheActionData ad;
      ad.kind = ao.value(QStringLiteral("kind")).toString();
      ad.label = ao.value(QStringLiteral("label")).toString();
      if (ai < ch_arr.size()) {
        ad.child_index = ch_arr[ai].toInt(-1);
      } else if (ao.contains(QStringLiteral("child"))) {
        ad.child_index = ao.value(QStringLiteral("child")).toInt(-1);
      }
      if (ad.label == QLatin1String("Limp")) {
        ad.color = QStringLiteral("#2BA876");
      } else if (ad.label.startsWith(QLatin1String("3B"))) {
        ad.color = QStringLiteral("#E5484D");
      } else {
        ad.color = actionColorFromKind(ad.kind);
      }
      ad.probs.fill(0.0);
      ad.cur_probs.fill(0.0);
      const QJsonArray p_arr = ao.value(QStringLiteral("probs")).toArray();
      if (p_arr.size() == 169) {
        for (int i = 0; i < 169; ++i) {
          ad.probs[static_cast<size_t>(i)] = p_arr[i].toDouble();
          ad.cur_probs[static_cast<size_t>(i)] = ad.probs[static_cast<size_t>(i)];
        }
      }
      nd.actions.push_back(std::move(ad));
    }
    nd.cur_reach = nd.reach;
    if (!nd.actions.empty()) {
      parsed.push_back(std::move(nd));
    }
  }

  if (parsed.empty()) {
    status_text_ = QStringLiteral("NLHE JSON had no valid action nodes.");
    emit dataChanged();
    return false;
  }

  // Try to load current-iteration strategy from sibling preflop_state.bin ("PFS2").
  bool has_cur = false;
  int total_edges = 0;
  for (const auto& nd : parsed) total_edges += static_cast<int>(nd.actions.size());
  const QString bin_path = QFileInfo(json_path).dir().filePath(QStringLiteral("preflop_state.bin"));
  if (QFileInfo::exists(bin_path)) {
    std::ifstream bfs(bin_path.toStdString(), std::ios::binary);
    uint32_t magic = 0, ver = 0;
    uint64_t thash = 0;
    int32_t s_iter = 0, s_e = 0, s_c = 0;
    bfs.read(reinterpret_cast<char*>(&magic), 4);
    bfs.read(reinterpret_cast<char*>(&ver), 4);
    bfs.read(reinterpret_cast<char*>(&thash), 8);
    bfs.read(reinterpret_cast<char*>(&s_iter), 4);
    bfs.read(reinterpret_cast<char*>(&s_e), 4);
    bfs.read(reinterpret_cast<char*>(&s_c), 4);
    if (bfs && magic == 0x50465332u && ver == 1 && s_e == total_edges && s_c == 169) {
      std::vector<float> reg(static_cast<size_t>(s_e) * 169);
      bfs.read(reinterpret_cast<char*>(reg.data()), static_cast<std::streamsize>(reg.size() * 4));
      if (bfs) {
        int off = 0;
        for (auto& nd : parsed) {
          const int na = static_cast<int>(nd.actions.size());
          const double inv_a = 1.0 / static_cast<double>(na);
          for (int c = 0; c < 169; ++c) {
            double sum_r = 0.0;
            for (int a = 0; a < na; ++a) {
              float r = reg[static_cast<size_t>(off + a) * 169 + c];
              if (r > 0.0f) sum_r += r;
            }
            for (int a = 0; a < na; ++a) {
              float r = reg[static_cast<size_t>(off + a) * 169 + c];
              nd.actions[static_cast<size_t>(a)].cur_probs[static_cast<size_t>(c)] =
                  (sum_r > 1e-20) ? (std::max(0.0, static_cast<double>(r)) / sum_r) : inv_a;
            }
          }
          off += na;
        }
        // Propagate current-iteration reaches down the linear HU preflop raise chain.
        std::array<double, 169> r_btn, r_bb;
        r_btn.fill(1.0);
        r_bb.fill(1.0);
        for (auto& nd : parsed) {
          const bool is_btn = (nd.player == QLatin1String("BTN"));
          nd.cur_reach = is_btn ? r_btn : r_bb;
          const auto& agg = nd.actions.back().cur_probs;
          if (is_btn) {
            for (int c = 0; c < 169; ++c) r_btn[static_cast<size_t>(c)] *= agg[static_cast<size_t>(c)];
          } else {
            for (int c = 0; c < 169; ++c) r_bb[static_cast<size_t>(c)] *= agg[static_cast<size_t>(c)];
          }
        }
        has_cur = true;
      }
    }
  }

  nlhe_nodes_ = std::move(parsed);
  is_nlhe_ = true;
  QStringList uniq_seats;
  for (const auto& nd : nlhe_nodes_) {
    if (!uniq_seats.contains(nd.player)) uniq_seats.push_back(nd.player);
  }
  is_multiway_ = (uniq_seats.size() > 2);
  inferNlheTreeLinks();
  tree_path_.clear();
  nlhe_has_current_ = has_cur;
  loaded_ = true;
  file_path_ = json_path;
  active_sim_dir_ = QFileInfo(json_path).absolutePath();
  selected_format_ = is_multiway_ ? QStringLiteral("NLHE 8-Max MTT") : QStringLiteral("NLHE Heads-Up");
  iter_ = root.value(QStringLiteral("outer_iter")).toInt();
  selected_node_ = 0;
  selected_mtt_seat_ = nlhe_nodes_.empty() ? QString() : nlhe_nodes_.front().player;
  selected_cat_ = 0;
  selected_suit_ = 0;
  search_query_.clear();
  status_text_ = is_multiway_
                     ? QString("Loaded 8-Max MTT · Iter %1 · %2 spots · 169 hands")
                           .arg(iter_)
                           .arg(nlhe_nodes_.size())
                     : QString("Loaded HU NLHE · Iter %1 · %2 decision nodes · 169 hands")
                           .arg(iter_)
                           .arg(nlhe_nodes_.size());

  emit dataChanged();
  emit libraryChanged();
  rebuildView();
  return true;
}

bool PreflopAnalyzerModel::loadCheckpoint(const QString& raw_path) {
  QString path = raw_path.trimmed();
  if (path.startsWith(QStringLiteral("~/"))) {
    path = QDir::homePath() + path.mid(1);
  }
  const QFileInfo fi(path);
  if (fi.isDir()) {
    const QString monker_srp = QDir(fi.absoluteFilePath()).filePath(QStringLiteral("SRP_ip_btn.plorng"));
    if (QFileInfo::exists(monker_srp)) {
      return loadMonkerPlo4Dir(fi.absoluteFilePath());
    }
    const QString nlhe_json = QDir(fi.absoluteFilePath()).filePath(QStringLiteral("all_ranges.json"));
    if (QFileInfo::exists(nlhe_json)) {
      return loadNlheJson(nlhe_json);
    }
    const QString bin_path = QDir(fi.absoluteFilePath()).filePath(QStringLiteral("preflop_state.bin"));
    if (QFileInfo::exists(bin_path)) {
      path = bin_path;
    } else {
      status_text_ = QStringLiteral("No all_ranges.json or preflop_state.bin in: ") + path;
      emit dataChanged();
      return false;
    }
  } else if (path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
    return loadNlheJson(fi.absoluteFilePath());
  }

  // If this .bin sits next to an NLHE all_ranges.json, check if it's PLO4 first; if not, load the JSON.
  const QString sibling_json = QFileInfo(path).dir().filePath(QStringLiteral("all_ranges.json"));

  std::ifstream ifs(path.toStdString(), std::ios::binary);
  if (!ifs) {
    status_text_ = QStringLiteral("Could not open file: ") + path;
    emit dataChanged();
    return false;
  }

  uint32_t magic = 0;
  int32_t it = 0, te = 0;
  ifs.read(reinterpret_cast<char*>(&magic), 4);
  ifs.read(reinterpret_cast<char*>(&it), 4);
  ifs.read(reinterpret_cast<char*>(&te), 4);
  if (!ifs || magic != 0x5046434B) {
    if (QFileInfo::exists(sibling_json)) {
      return loadNlheJson(sibling_json);
    }
    status_text_ = QStringLiteral("Invalid preflop checkpoint header (expected PFCK).");
    emit dataChanged();
    return false;
  }

  // Auto-detect whether this checkpoint used --no-limp or allow_limp = true.
  solver::PreflopTreeConfig cfg_nolimp;
  cfg_nolimp.allow_limp = false;
  cfg_nolimp.rake_rate = 0.0f;
  cfg_nolimp.rake_cap = 0.0f;
  auto t_nolimp = solver::PreflopGameTree::build_hu_plo4(cfg_nolimp);

  solver::PreflopTreeConfig cfg_limp = cfg_nolimp;
  cfg_limp.allow_limp = true;
  auto t_limp = solver::PreflopGameTree::build_hu_plo4(cfg_limp);

  if (te == t_nolimp.total_action_edges) {
    tree_ = std::move(t_nolimp);
  } else if (te == t_limp.total_action_edges) {
    tree_ = std::move(t_limp);
  } else {
    if (QFileInfo::exists(sibling_json)) {
      return loadNlheJson(sibling_json);
    }
    status_text_ = QString("Unsupported tree edge count (%1).").arg(te);
    emit dataChanged();
    return false;
  }

  ensureIsoBuilt();
  const int C = solver::kNumPlo4CanonicalHands;
  regrets_.resize(static_cast<size_t>(te) * C);
  std::vector<float> cum(static_cast<size_t>(te) * C);
  ifs.read(reinterpret_cast<char*>(regrets_.data()),
           static_cast<std::streamsize>(regrets_.size() * sizeof(float)));
  ifs.read(reinterpret_cast<char*>(cum.data()),
           static_cast<std::streamsize>(cum.size() * sizeof(float)));
  if (!ifs) {
    if (QFileInfo::exists(sibling_json)) {
      return loadNlheJson(sibling_json);
    }
    status_text_ = QStringLiteral("Truncated checkpoint file.");
    emit dataChanged();
    return false;
  }

  is_nlhe_ = false;
  nlhe_nodes_.clear();
  nlhe_matrix_cells_.clear();

  avg_strat_.assign(static_cast<size_t>(te) * C, 0.0f);
  cur_strat_.assign(static_cast<size_t>(te) * C, 0.0f);

  for (size_t aid = 0; aid < tree_.action_nodes.size(); ++aid) {
    int na = tree_.nodes[static_cast<size_t>(tree_.action_nodes[aid])].num_actions;
    int off = tree_.node_edge_offset[aid];
    float inv_a = 1.0f / static_cast<float>(na);
    for (int c = 0; c < C; ++c) {
      float sum_c = 0.0f, sum_r = 0.0f;
      for (int a = 0; a < na; ++a) {
        size_t idx = static_cast<size_t>(off + a) * C + c;
        sum_c += cum[idx];
        if (regrets_[idx] > 0.0f) sum_r += regrets_[idx];
      }
      for (int a = 0; a < na; ++a) {
        size_t idx = static_cast<size_t>(off + a) * C + c;
        avg_strat_[idx] = (sum_c > 1e-20f) ? (cum[idx] / sum_c) : inv_a;
        cur_strat_[idx] = (sum_r > 1e-20f) ? (std::max(0.0f, regrets_[idx]) / sum_r) : inv_a;
      }
    }
  }

  // Forward-propagate average strategy reaches to every node.
  const int N = static_cast<int>(tree_.nodes.size());
  node_reach_0_.assign(static_cast<size_t>(N), std::vector<float>(C, 0.0f));
  node_reach_1_.assign(static_cast<size_t>(N), std::vector<float>(C, 0.0f));
  std::fill(node_reach_0_[0].begin(), node_reach_0_[0].end(), 1.0f);
  std::fill(node_reach_1_[0].begin(), node_reach_1_[0].end(), 1.0f);

  for (size_t aid = 0; aid < tree_.action_nodes.size(); ++aid) {
    int32_t nid = tree_.action_nodes[aid];
    const auto& node = tree_.nodes[static_cast<size_t>(nid)];
    int off = tree_.node_edge_offset[aid];
    for (int a = 0; a < node.num_actions; ++a) {
      int32_t ch = tree_.actions[static_cast<size_t>(node.action_offset + a)].child;
      const float* sp = &avg_strat_[static_cast<size_t>(off + a) * C];
      for (int c = 0; c < C; ++c) {
        node_reach_0_[static_cast<size_t>(ch)][c] =
            node_reach_0_[static_cast<size_t>(nid)][c] * ((node.player == 0) ? sp[c] : 1.0f);
        node_reach_1_[static_cast<size_t>(ch)][c] =
            node_reach_1_[static_cast<size_t>(nid)][c] * ((node.player == 1) ? sp[c] : 1.0f);
      }
    }
  }

  loaded_ = true;
  is_nlhe_ = false;
  is_multiway_ = false;
  tree_path_.clear();
  file_path_ = path;
  active_sim_dir_ = QFileInfo(path).absolutePath();
  selected_format_ = QStringLiteral("PLO4 Heads-Up");
  iter_ = it;
  selected_node_ = 0;
  status_text_ = QString("Loaded HU PLO4 · Iter %1 · %2 decision nodes · 16,432 canonical hands")
                     .arg(iter_)
                     .arg(tree_.action_nodes.size());

  emit dataChanged();
  emit libraryChanged();
  rebuildView();
  return true;
}

bool PreflopAnalyzerModel::loadMonkerPlo4Dir(const QString& dir_path) {
  auto load_rng = [](const std::string& p, std::vector<float>& out) -> bool {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return false;
    uint32_t magic = 0, cnt = 0;
    ifs.read(reinterpret_cast<char*>(&magic), 4);
    ifs.read(reinterpret_cast<char*>(&cnt), 4);
    if (!ifs || magic != 0x504C4F34u || cnt != 270725u) return false;
    out.resize(cnt);
    ifs.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(cnt * 4));
    return static_cast<bool>(ifs);
  };

  const std::string base = (dir_path.endsWith('/') ? dir_path : (dir_path + '/')).toStdString();
  std::vector<float> srp_ip, srp_oop, tbp_oop, tbp_ip, fbp_ip, fbp_oop;
  if (!load_rng(base + "SRP_ip_btn.plorng", srp_ip) ||
      !load_rng(base + "SRP_oop_bb.plorng", srp_oop) ||
      !load_rng(base + "3BP_oop_bb.plorng", tbp_oop) ||
      !load_rng(base + "3BP_ip_btn.plorng", tbp_ip) ||
      !load_rng(base + "4BP_ip_btn.plorng", fbp_ip) ||
      !load_rng(base + "4BP_oop_bb.plorng", fbp_oop)) {
    status_text_ = QStringLiteral("Missing Monker 5k .plorng files in: ") + dir_path;
    emit dataChanged();
    return false;
  }

  ensureIsoBuilt();
  const int C = solver::kNumPlo4CanonicalHands;

  std::vector<int> c_cnt(C, 0);
  for (int i = 0; i < 270725; ++i) c_cnt[iso_.combo_to_canon[static_cast<size_t>(i)]]++;
  auto avg_to_canon = [&](const std::vector<float>& src) {
    std::vector<double> out(C, 0.0);
    if (src.size() != 270725u) return out;
    for (int i = 0; i < 270725; ++i) out[iso_.combo_to_canon[static_cast<size_t>(i)]] += src[static_cast<size_t>(i)];
    for (int h = 0; h < C; ++h) if (c_cnt[h] > 0) out[h] /= static_cast<double>(c_cnt[h]);
    return out;
  };

  auto c_open = avg_to_canon(srp_ip);
  auto c_flat = avg_to_canon(srp_oop);
  auto c_3b = avg_to_canon(tbp_oop);
  auto c_c3b = avg_to_canon(tbp_ip);
  auto c_4b = avg_to_canon(fbp_ip);
  auto c_c4b = avg_to_canon(fbp_oop);

  solver::PreflopTreeConfig mcfg;
  mcfg.sb = 0.5f;
  mcfg.bb = 1.0f;
  mcfg.effective_stack = 100.0f;
  mcfg.open_size = 3.0f;
  mcfg.allow_limp = true;
  mcfg.rake_rate = 0.0f;
  mcfg.rake_cap = 0.0f;
  tree_ = solver::PreflopGameTree::build_hu_plo4(mcfg);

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

  int32_t n_bb_vs_limp = -1, n_btn_vs_iso = -1, n_bb_l3b = -1, n_btn_l4b = -1, n_bb_l5b = -1;
  for (size_t i = 0; i < tree_.nodes.size(); ++i) {
    if (tree_.nodes[i].label == "BB_vs_Limp") n_bb_vs_limp = static_cast<int32_t>(i);
    if (tree_.nodes[i].label == "BTN_vs_Iso") n_btn_vs_iso = static_cast<int32_t>(i);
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
      int32_t id = static_cast<int32_t>(tree_.nodes.size());
      tree_.nodes.push_back(nd);
      return id;
    };
    auto set_acts = [&](int32_t nid, const std::vector<solver::PreflopAction>& acts) {
      tree_.nodes[static_cast<size_t>(nid)].action_offset = static_cast<int32_t>(tree_.actions.size());
      tree_.nodes[static_cast<size_t>(nid)].num_actions = static_cast<uint8_t>(acts.size());
      for (const auto& a : acts) tree_.actions.push_back(a);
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

    const auto old_iso = tree_.nodes[static_cast<size_t>(n_btn_vs_iso)];
    int32_t iso_fold_ch = tree_.actions[static_cast<size_t>(old_iso.action_offset + 0)].child;
    int32_t iso_call_ch = tree_.actions[static_cast<size_t>(old_iso.action_offset + 1)].child;
    set_acts(n_btn_vs_iso, {
        {solver::PreflopAction::Kind::Fold, 1.0f, iso_fold_ch},
        {solver::PreflopAction::Kind::Call, 3.0f, iso_call_ch},
        {solver::PreflopAction::Kind::Raise, 9.0f, n_bb_l3b},
    });

    tree_.action_nodes.clear();
    tree_.node_edge_offset.clear();
    tree_.total_action_edges = 0;
    for (size_t i = 0; i < tree_.nodes.size(); ++i) {
      auto& nd = tree_.nodes[i];
      if (nd.type == solver::PreflopNodeType::Action) {
        nd.action_node_id = static_cast<int32_t>(tree_.action_nodes.size());
        tree_.action_nodes.push_back(static_cast<int32_t>(i));
        tree_.node_edge_offset.push_back(tree_.total_action_edges);
        tree_.total_action_edges += nd.num_actions;
      } else {
        nd.action_node_id = -1;
      }
    }
  }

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

  avg_strat_.assign(static_cast<size_t>(tree_.total_action_edges) * C, 0.0f);
  auto find_raise_child = [&](int32_t nid) -> int32_t {
    const auto& nd = tree_.nodes[static_cast<size_t>(nid)];
    for (int a = 0; a < nd.num_actions; ++a) {
      const auto& act = tree_.actions[static_cast<size_t>(nd.action_offset + a)];
      if (act.kind == solver::PreflopAction::Kind::Raise) return act.child;
    }
    return -1;
  };
  auto set_node = [&](int32_t nid, auto fn) {
    if (nid < 0 || nid >= static_cast<int32_t>(tree_.nodes.size())) return;
    int aid = tree_.nodes[static_cast<size_t>(nid)].action_node_id;
    if (aid < 0) return;
    const auto& nd = tree_.nodes[static_cast<size_t>(nid)];
    const size_t base_off = static_cast<size_t>(tree_.node_edge_offset[static_cast<size_t>(aid)]) * C;
    for (int h = 0; h < C; ++h) {
      std::array<float, 4> p{};
      fn(h, nd, p);
      float s = 0.0f;
      for (int a = 0; a < nd.num_actions; ++a) { p[a] = std::max(0.0f, p[a]); s += p[a]; }
      for (int a = 0; a < nd.num_actions; ++a) {
        avg_strat_[base_off + static_cast<size_t>(a) * C + h] =
            (s > 1e-9f) ? (p[a] / s) : (1.0f / static_cast<float>(nd.num_actions));
      }
    }
  };

  int32_t n0 = 0;
  int32_t n1 = find_raise_child(n0);
  int32_t n2 = (n1 >= 0) ? find_raise_child(n1) : -1;
  int32_t n3 = (n2 >= 0) ? find_raise_child(n2) : -1;
  int32_t n4 = -1;
  if (n3 >= 0) {
    const auto& nd3 = tree_.nodes[static_cast<size_t>(n3)];
    for (int a = 0; a < nd3.num_actions; ++a) {
      const auto& act = tree_.actions[static_cast<size_t>(nd3.action_offset + a)];
      if (act.kind == solver::PreflopAction::Kind::AllIn) { n4 = act.child; break; }
    }
  }

  set_node(n0, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    float op = static_cast<float>(std::clamp(c_open[h], 0.0, 1.0));
    float lp = has_limp ? static_cast<float>(std::clamp(c_limp[h], 0.0, 1.0)) : 0.0f;
    if (op + lp > 1.0f) { float s = op + lp; op /= s; lp /= s; }
    float fl = std::max(0.0f, 1.0f - op - lp);
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      if (k == solver::PreflopAction::Kind::Raise) p[a] = op;
      else if (k == solver::PreflopAction::Kind::Call) p[a] = lp;
      else p[a] = fl;
    }
  });
  set_node(n1, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    float cl = static_cast<float>(std::clamp(c_flat[h], 0.0, 1.0));
    float r3 = static_cast<float>(std::clamp(c_3b[h], 0.0, 1.0));
    float fl = std::max(0.0f, 1.0f - cl - r3);
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      if (k == solver::PreflopAction::Kind::Fold) p[a] = fl;
      else if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
      else p[a] = r3;
    }
  });
  set_node(n2, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    double op = std::max(1e-6, c_open[h]);
    float cl = static_cast<float>(std::clamp(c_c3b[h] / op, 0.0, 1.0));
    float r4 = static_cast<float>(std::clamp(c_4b[h] / op, 0.0, 1.0));
    if (cl + r4 > 1.0f) { float s = cl + r4; cl /= s; r4 /= s; }
    float fl = std::max(0.0f, 1.0f - cl - r4);
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      if (k == solver::PreflopAction::Kind::Fold) p[a] = fl;
      else if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
      else p[a] = r4;
    }
  });
  set_node(n3, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    double r3 = std::max(1e-6, c_3b[h]);
    float cl = static_cast<float>(std::clamp(c_c4b[h] / r3, 0.0, 1.0));
    float fl = std::max(0.0f, 1.0f - cl);
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      if (k == solver::PreflopAction::Kind::Call) p[a] = cl;
      else if (k == solver::PreflopAction::Kind::Fold) p[a] = fl;
      else p[a] = 0.0f;
    }
  });
  set_node(n4, [&](int /*h*/, const solver::PreflopNode& nd, std::array<float, 4>& p) {
    for (int a = 0; a < nd.num_actions; ++a) {
      auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
      p[a] = (k == solver::PreflopAction::Kind::Call) ? 0.80f : 0.20f;
    }
  });
  if (has_limp) {
    set_node(n_bb_vs_limp, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      float ck = static_cast<float>(std::clamp(c_bb_chk[h], 0.0, 1.0));
      float iso = std::max(0.0f, 1.0f - ck);
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        p[a] = (k == solver::PreflopAction::Kind::Check) ? ck : iso;
      }
    });
    set_node(n_btn_vs_iso, [&](int h, const solver::PreflopNode& nd, std::array<float, 4>& p) {
      double tot = c_iso_f[h] + c_iso_c[h] + c_iso_3b[h];
      float fl = (tot > 1e-6) ? static_cast<float>(c_iso_f[h] / tot) : 0.1f;
      float cl = (tot > 1e-6) ? static_cast<float>(c_iso_c[h] / tot) : 0.85f;
      float r3 = (tot > 1e-6) ? static_cast<float>(c_iso_3b[h] / tot) : 0.05f;
      for (int a = 0; a < nd.num_actions; ++a) {
        auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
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
        auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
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
        auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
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
        auto k = tree_.actions[static_cast<size_t>(nd.action_offset + a)].kind;
        p[a] = (k == solver::PreflopAction::Kind::Fold) ? fl : j6;
      }
    });
  }

  cur_strat_ = avg_strat_;

  const int N = static_cast<int>(tree_.nodes.size());
  node_reach_0_.assign(static_cast<size_t>(N), std::vector<float>(C, 0.0f));
  node_reach_1_.assign(static_cast<size_t>(N), std::vector<float>(C, 0.0f));
  std::fill(node_reach_0_[0].begin(), node_reach_0_[0].end(), 1.0f);
  std::fill(node_reach_1_[0].begin(), node_reach_1_[0].end(), 1.0f);
  for (size_t aid = 0; aid < tree_.action_nodes.size(); ++aid) {
    int32_t nid = tree_.action_nodes[aid];
    const auto& node = tree_.nodes[static_cast<size_t>(nid)];
    int off = tree_.node_edge_offset[aid];
    for (int a = 0; a < node.num_actions; ++a) {
      int32_t ch = tree_.actions[static_cast<size_t>(node.action_offset + a)].child;
      const float* sp = &avg_strat_[static_cast<size_t>(off + a) * C];
      for (int c = 0; c < C; ++c) {
        node_reach_0_[static_cast<size_t>(ch)][c] =
            node_reach_0_[static_cast<size_t>(nid)][c] * ((node.player == 0) ? sp[c] : 1.0f);
        node_reach_1_[static_cast<size_t>(ch)][c] =
            node_reach_1_[static_cast<size_t>(nid)][c] * ((node.player == 1) ? sp[c] : 1.0f);
      }
    }
  }

  loaded_ = true;
  is_nlhe_ = false;
  is_multiway_ = false;
  nlhe_nodes_.clear();
  nlhe_matrix_cells_.clear();
  tree_path_.clear();
  file_path_ = dir_path;
  active_sim_dir_ = dir_path;
  selected_format_ = QStringLiteral("PLO4 Heads-Up");
  iter_ = 5000;
  selected_node_ = 0;
  status_text_ = QString("Loaded Monker 5k HU PLO4 · %1 decision nodes · 16,432 canonical hands")
                     .arg(tree_.action_nodes.size());

  emit dataChanged();
  emit libraryChanged();
  rebuildView();
  return true;
}

void PreflopAnalyzerModel::inferNlheTreeLinks() {
  // Check if JSON already provided explicit child indices
  bool has_any = false;
  for (const auto& nd : nlhe_nodes_) {
    for (const auto& ad : nd.actions) {
      if (ad.child_index >= 0) { has_any = true; break; }
    }
    if (has_any) break;
  }
  if (has_any) return;

  const int N = static_cast<int>(nlhe_nodes_.size());
  static const QStringList kSeatOrder = {"UTG", "UTG1", "LJ", "HJ", "CO", "BTN", "SB", "BB"};
  auto seat_pos = [&](const QString& s) {
    int idx = kSeatOrder.indexOf(s);
    return (idx >= 0) ? idx : 99;
  };
  auto find_key = [&](const QString& key) -> int {
    for (int i = 0; i < N; ++i) {
      if (nlhe_nodes_[static_cast<size_t>(i)].raw_key == key) return i;
    }
    return -1;
  };

  if (is_multiway_) {
    // 8-Max MTT: link Fold chains, Open/Limp -> responders, Call -> 3-way BB, 3B/AllIn -> responders
    for (int i = 0; i < N; ++i) {
      auto& nd = nlhe_nodes_[static_cast<size_t>(i)];
      const int sp = seat_pos(nd.player);
      const bool is_rfi = nd.raw_key.endsWith(QLatin1String("_Open"));
      const QString hist_prefix = is_rfi ? QString()
                                         : nd.raw_key.left(nd.raw_key.lastIndexOf(QLatin1Char('_')));

      auto find_earliest_with_hist = [&](const QString& target_hist, int after_seat_pos) -> int {
        int best = -1, best_sp = 999;
        for (int j = 0; j < N; ++j) {
          if (j == i) continue;
          const auto& cand = nlhe_nodes_[static_cast<size_t>(j)];
          if (cand.raw_key.endsWith(QLatin1String("_Open"))) continue;
          const int us = cand.raw_key.lastIndexOf(QLatin1Char('_'));
          if (us <= 0) continue;
          if (cand.raw_key.left(us) != target_hist) continue;
          int csp = seat_pos(cand.player);
          if (csp > after_seat_pos && csp < best_sp) {
            best_sp = csp;
            best = j;
          }
        }
        if (best < 0) {
          // Wrap-around (e.g. BB 3-bet -> UTG/BTN facing 3-bet)
          for (int j = 0; j < N; ++j) {
            if (j == i) continue;
            const auto& cand = nlhe_nodes_[static_cast<size_t>(j)];
            const int us = cand.raw_key.lastIndexOf(QLatin1Char('_'));
            if (us > 0 && cand.raw_key.left(us) == target_hist) {
              int csp = seat_pos(cand.player);
              if (csp < best_sp) { best_sp = csp; best = j; }
            }
          }
        }
        return best;
      };

      for (auto& ad : nd.actions) {
        if (ad.kind == QLatin1String("Fold")) {
          if (is_rfi) {
            for (int next_s = sp + 1; next_s < kSeatOrder.size() - 1; ++next_s) {
              int nxt = find_key(kSeatOrder[next_s] + QStringLiteral("_Open"));
              if (nxt >= 0) { ad.child_index = nxt; break; }
            }
          } else {
            ad.child_index = find_earliest_with_hist(hist_prefix, sp);
          }
        } else {
          QString tok;
          if (ad.label == QLatin1String("Limp")) tok = nd.player + QStringLiteral("L");
          else if (ad.label.startsWith(QLatin1String("Raise"))) tok = nd.player + QStringLiteral("R");
          else if (ad.label.startsWith(QLatin1String("Iso"))) tok = nd.player + QStringLiteral("I");
          else if (ad.label == QLatin1String("Call") || ad.label.startsWith(QLatin1String("Call "))) tok = nd.player + QStringLiteral("C");
          else if (ad.label.startsWith(QLatin1String("3B"))) tok = nd.player + QStringLiteral("3");
          else if (ad.kind == QLatin1String("AllIn")) tok = nd.player + QStringLiteral("J");
          if (!tok.isEmpty()) {
            const QString next_hist = hist_prefix.isEmpty() ? tok : (hist_prefix + QStringLiteral("_") + tok);
            ad.child_index = find_earliest_with_hist(next_hist, sp);
          }
        }
      }
    }
  } else {
    // HU NLHE: link BTN_Root -> BB_vs_Open/Limp -> BTN_vs_3B/Iso -> BB_vs_4B -> BTN_vs_5B
    auto find_contains = [&](const QString& player, const QString& sub) -> int {
      for (int i = 0; i < N; ++i) {
        if (nlhe_nodes_[static_cast<size_t>(i)].player == player &&
            nlhe_nodes_[static_cast<size_t>(i)].raw_key.contains(sub, Qt::CaseInsensitive))
          return i;
      }
      return -1;
    };
    for (int i = 0; i < N; ++i) {
      auto& nd = nlhe_nodes_[static_cast<size_t>(i)];
      for (auto& ad : nd.actions) {
        if (nd.raw_key.contains(QLatin1String("Root"), Qt::CaseInsensitive) || i == 0) {
          if (ad.label == QLatin1String("Limp")) ad.child_index = find_contains(QStringLiteral("BB"), QStringLiteral("Limp"));
          else if (ad.kind == QLatin1String("Raise")) ad.child_index = find_contains(QStringLiteral("BB"), QStringLiteral("Open"));
          else if (ad.kind == QLatin1String("AllIn")) ad.child_index = find_contains(QStringLiteral("BB"), QStringLiteral("AllIn"));
        } else if (nd.raw_key.contains(QLatin1String("vs_Limp"), Qt::CaseInsensitive)) {
          if (ad.kind == QLatin1String("Raise")) ad.child_index = find_contains(QStringLiteral("BTN"), QStringLiteral("Iso"));
        } else if (nd.raw_key.contains(QLatin1String("vs_Open"), Qt::CaseInsensitive)) {
          if (ad.kind == QLatin1String("Raise")) ad.child_index = find_contains(QStringLiteral("BTN"), QStringLiteral("3B"));
        } else if (nd.raw_key.contains(QLatin1String("vs_Iso"), Qt::CaseInsensitive)) {
          if (ad.kind == QLatin1String("Raise")) ad.child_index = find_contains(QStringLiteral("BB"), QStringLiteral("Limp3B"));
        } else if (nd.raw_key.contains(QLatin1String("vs_3B"), Qt::CaseInsensitive)) {
          if (ad.kind == QLatin1String("Raise")) ad.child_index = find_contains(QStringLiteral("BB"), QStringLiteral("4B"));
        } else if (nd.raw_key.contains(QLatin1String("vs_4B"), Qt::CaseInsensitive)) {
          if (ad.kind == QLatin1String("Raise")) ad.child_index = find_contains(QStringLiteral("BTN"), QStringLiteral("5B"));
        }
      }
    }
  }
}

void PreflopAnalyzerModel::rebuildBreadcrumbs() {
  tree_breadcrumbs_.clear();
  if (!loaded_) return;
  if (!is_nlhe_) {
    if (tree_.action_nodes.empty()) return;
    for (size_t i = 0; i < tree_path_.size(); ++i) {
      const int aid = tree_path_[i].node_idx;
      const int aidx = tree_path_[i].action_idx;
      if (aid < 0 || aid >= static_cast<int>(tree_.action_nodes.size())) continue;
      const auto& nd = tree_.nodes[static_cast<size_t>(tree_.action_nodes[static_cast<size_t>(aid)])];
      QVariantMap cm;
      cm["crumbIndex"] = static_cast<int>(i);
      cm["nodeIndex"] = aid;
      cm["seat"] = (nd.player == 0) ? QStringLiteral("BTN") : QStringLiteral("BB");
      if (aidx >= 0 && aidx < nd.num_actions) {
        const auto& act = tree_.actions[static_cast<size_t>(nd.action_offset + aidx)];
        cm["actionLabel"] = QString::fromStdString(tree_.action_label(act));
        cm["actionColor"] = actionColor(act.kind);
      } else {
        cm["actionLabel"] = QString::fromStdString(nd.label).replace('_', ' ');
        cm["actionColor"] = QStringLiteral("#4A6FA5");
      }
      cm["isCurrent"] = false;
      tree_breadcrumbs_.push_back(cm);
    }
    const int cur = std::clamp(selected_node_, 0, static_cast<int>(tree_.action_nodes.size()) - 1);
    const auto& cnd = tree_.nodes[static_cast<size_t>(tree_.action_nodes[static_cast<size_t>(cur)])];
    QVariantMap cur_m;
    cur_m["crumbIndex"] = static_cast<int>(tree_path_.size());
    cur_m["nodeIndex"] = cur;
    cur_m["seat"] = (cnd.player == 0) ? QStringLiteral("BTN") : QStringLiteral("BB");
    cur_m["actionLabel"] = QString::fromStdString(cnd.label).replace('_', ' ');
    cur_m["actionColor"] = QStringLiteral("#3B82F6");
    cur_m["isCurrent"] = true;
    tree_breadcrumbs_.push_back(cur_m);
    return;
  }
  if (nlhe_nodes_.empty()) return;

  for (size_t i = 0; i < tree_path_.size(); ++i) {
    const int nidx = tree_path_[i].node_idx;
    const int aidx = tree_path_[i].action_idx;
    if (nidx < 0 || nidx >= static_cast<int>(nlhe_nodes_.size())) continue;
    const auto& nd = nlhe_nodes_[static_cast<size_t>(nidx)];
    QVariantMap cm;
    cm["crumbIndex"] = static_cast<int>(i);
    cm["nodeIndex"] = nidx;
    cm["seat"] = nd.player;
    if (aidx >= 0 && aidx < static_cast<int>(nd.actions.size())) {
      cm["actionLabel"] = nd.actions[static_cast<size_t>(aidx)].label;
      cm["actionColor"] = nd.actions[static_cast<size_t>(aidx)].color;
    } else {
      cm["actionLabel"] = nd.clean_label;
      cm["actionColor"] = QStringLiteral("#4A6FA5");
    }
    cm["isCurrent"] = false;
    tree_breadcrumbs_.push_back(cm);
  }
  const int cur = std::clamp(selected_node_, 0, static_cast<int>(nlhe_nodes_.size()) - 1);
  const auto& cnd = nlhe_nodes_[static_cast<size_t>(cur)];
  QVariantMap cur_m;
  cur_m["crumbIndex"] = static_cast<int>(tree_path_.size());
  cur_m["nodeIndex"] = cur;
  cur_m["seat"] = cnd.player;
  cur_m["actionLabel"] = cnd.clean_label;
  cur_m["actionColor"] = QStringLiteral("#3B82F6");
  cur_m["isCurrent"] = true;
  tree_breadcrumbs_.push_back(cur_m);
}

void PreflopAnalyzerModel::takeTreeAction(int actionIdx) {
  if (!loaded_) return;
  if (!is_nlhe_) {
    if (tree_.action_nodes.empty()) return;
    const int cur = std::clamp(selected_node_, 0, static_cast<int>(tree_.action_nodes.size()) - 1);
    const auto& nd = tree_.nodes[static_cast<size_t>(tree_.action_nodes[static_cast<size_t>(cur)])];
    if (actionIdx < 0 || actionIdx >= nd.num_actions) return;
    const int32_t child_nid = tree_.actions[static_cast<size_t>(nd.action_offset + actionIdx)].child;
    if (child_nid < 0 || child_nid >= static_cast<int32_t>(tree_.nodes.size())) return;
    const int child_aid = tree_.nodes[static_cast<size_t>(child_nid)].action_node_id;
    if (child_aid < 0) return;
    tree_path_.push_back({cur, actionIdx});
    selected_node_ = child_aid;
    rebuildView();
    return;
  }
  if (nlhe_nodes_.empty()) return;
  const int cur = std::clamp(selected_node_, 0, static_cast<int>(nlhe_nodes_.size()) - 1);
  const auto& nd = nlhe_nodes_[static_cast<size_t>(cur)];
  if (actionIdx < 0 || actionIdx >= static_cast<int>(nd.actions.size())) return;
  const int child = nd.actions[static_cast<size_t>(actionIdx)].child_index;
  if (child < 0 || child >= static_cast<int>(nlhe_nodes_.size())) return;
  tree_path_.push_back({cur, actionIdx});
  selected_node_ = child;
  if (is_multiway_) selected_mtt_seat_ = nlhe_nodes_[static_cast<size_t>(child)].player;
  rebuildView();
}

void PreflopAnalyzerModel::jumpToBreadcrumb(int crumbIdx) {
  if (crumbIdx < 0 || crumbIdx > static_cast<int>(tree_path_.size())) return;
  if (crumbIdx == static_cast<int>(tree_path_.size())) return;
  const int target = tree_path_[static_cast<size_t>(crumbIdx)].node_idx;
  tree_path_.resize(static_cast<size_t>(crumbIdx));
  selected_node_ = target;
  if (is_nlhe_ && is_multiway_ && target >= 0 && target < static_cast<int>(nlhe_nodes_.size())) {
    selected_mtt_seat_ = nlhe_nodes_[static_cast<size_t>(target)].player;
  }
  rebuildView();
}

void PreflopAnalyzerModel::stepBack() {
  if (tree_path_.empty()) return;
  jumpToBreadcrumb(static_cast<int>(tree_path_.size()) - 1);
}

void PreflopAnalyzerModel::resetToRoot() {
  tree_path_.clear();
  selected_node_ = 0;
  if (is_nlhe_ && !nlhe_nodes_.empty()) {
    selected_mtt_seat_ = nlhe_nodes_.front().player;
  }
  rebuildView();
}

void PreflopAnalyzerModel::jumpToSeatRfi(const QString& seat) {
  if (!loaded_ || !is_nlhe_ || nlhe_nodes_.empty()) return;
  // Walk fold chain from root (0) to target seat so breadcrumbs show UTG Fold -> ... -> seat!
  tree_path_.clear();
  int cur = 0;
  for (int guard = 0; guard < 10; ++guard) {
    if (cur < 0 || cur >= static_cast<int>(nlhe_nodes_.size())) break;
    if (nlhe_nodes_[static_cast<size_t>(cur)].player == seat) {
      selected_node_ = cur;
      selected_mtt_seat_ = seat;
      rebuildView();
      return;
    }
    int fold_ai = -1;
    for (size_t a = 0; a < nlhe_nodes_[static_cast<size_t>(cur)].actions.size(); ++a) {
      if (nlhe_nodes_[static_cast<size_t>(cur)].actions[a].kind == QLatin1String("Fold")) {
        fold_ai = static_cast<int>(a);
        break;
      }
    }
    if (fold_ai < 0) break;
    int nxt = nlhe_nodes_[static_cast<size_t>(cur)].actions[static_cast<size_t>(fold_ai)].child_index;
    if (nxt < 0) break;
    tree_path_.push_back({cur, fold_ai});
    cur = nxt;
  }
  // Fallback (e.g. BB has no RFI, so jump to first BB spot)
  tree_path_.clear();
  setSelectedMttSeat(seat);
}

void PreflopAnalyzerModel::setSelectedMttSeat(const QString& seat) {
  if (seat == selected_mtt_seat_) return;
  selected_mtt_seat_ = seat;
  // Jump to the first spot belonging to this seat (prefer RFI if available)
  int first_match = -1;
  for (size_t i = 0; i < nlhe_nodes_.size(); ++i) {
    if (nlhe_nodes_[i].player == seat) {
      if (first_match < 0) first_match = static_cast<int>(i);
      if (nlhe_nodes_[i].spot_badge == QLatin1String("RFI")) {
        first_match = static_cast<int>(i);
        break;
      }
    }
  }
  if (first_match >= 0) {
    tree_path_.clear();
    selected_node_ = first_match;
  }
  rebuildView();
}

void PreflopAnalyzerModel::setSelectedNodeIndex(int idx) {
  const int count = is_nlhe_ ? static_cast<int>(nlhe_nodes_.size())
                             : static_cast<int>(tree_.action_nodes.size());
  if (idx < 0 || idx >= count || idx == selected_node_) return;
  tree_path_.clear();
  selected_node_ = idx;
  if (is_nlhe_ && is_multiway_) {
    selected_mtt_seat_ = nlhe_nodes_[static_cast<size_t>(idx)].player;
  }
  rebuildView();
}

void PreflopAnalyzerModel::setShowCurrentStrategy(bool v) {
  if (show_current_ == v) return;
  show_current_ = v;
  rebuildView();
}

void PreflopAnalyzerModel::setSelectedCategory(int cat) {
  if (selected_cat_ == cat) return;
  selected_cat_ = cat;
  rebuildView();
}

void PreflopAnalyzerModel::setSelectedSuitFilter(int sf) {
  if (selected_suit_ == sf) return;
  selected_suit_ = sf;
  rebuildView();
}

void PreflopAnalyzerModel::setSearchQuery(const QString& q) {
  if (search_query_ == q) return;
  search_query_ = q;
  rebuildView();
}

void PreflopAnalyzerModel::setSortMode(int m) {
  if (sort_mode_ == m) return;
  sort_mode_ = m;
  rebuildView();
}

void PreflopAnalyzerModel::resetFilters() {
  selected_cat_ = 0;
  selected_suit_ = 0;
  search_query_.clear();
  sort_mode_ = 0;
  rebuildView();
}

void PreflopAnalyzerModel::rebuildNlheView() {
  if (!loaded_ || nlhe_nodes_.empty()) {
    emit viewChanged();
    return;
  }

  static constexpr char kRanks[14] = "AKQJT98765432";

  decision_nodes_.clear();
  for (size_t i = 0; i < nlhe_nodes_.size(); ++i) {
    QVariantMap m;
    m["index"] = static_cast<int>(i);
    m["label"] = nlhe_nodes_[i].clean_label;
    m["badge"] = nlhe_nodes_[i].spot_badge;
    m["player"] = nlhe_nodes_[i].player;
    m["subtitle"] = nlhe_nodes_[i].subtitle;
    decision_nodes_.push_back(m);
  }

  mtt_seats_.clear();
  seat_nodes_.clear();
  if (is_multiway_) {
    static const QStringList kSeatOrder = {"UTG", "UTG1", "LJ", "HJ", "CO", "BTN", "SB", "BB"};
    if (selected_mtt_seat_.isEmpty() && !nlhe_nodes_.empty()) {
      selected_mtt_seat_ = nlhe_nodes_[static_cast<size_t>(std::clamp(selected_node_, 0, static_cast<int>(nlhe_nodes_.size()) - 1))].player;
    }
    QStringList seats_present;
    for (const QString& s : kSeatOrder) {
      int cnt = 0;
      for (const auto& nd : nlhe_nodes_) if (nd.player == s) ++cnt;
      if (cnt > 0) seats_present.push_back(s);
    }
    for (const auto& nd : nlhe_nodes_) {
      if (!seats_present.contains(nd.player)) seats_present.push_back(nd.player);
    }
    for (const QString& s : seats_present) {
      int cnt = 0;
      for (const auto& nd : nlhe_nodes_) if (nd.player == s) ++cnt;
      QVariantMap sm;
      sm["seat"] = s;
      sm["count"] = cnt;
      sm["active"] = (s == selected_mtt_seat_);
      mtt_seats_.push_back(sm);
    }
    for (size_t i = 0; i < nlhe_nodes_.size(); ++i) {
      if (nlhe_nodes_[i].player != selected_mtt_seat_) continue;
      QVariantMap m;
      m["index"] = static_cast<int>(i);
      m["label"] = nlhe_nodes_[i].clean_label;
      m["badge"] = nlhe_nodes_[i].spot_badge;
      m["player"] = nlhe_nodes_[i].player;
      m["subtitle"] = nlhe_nodes_[i].subtitle;
      seat_nodes_.push_back(m);
    }
  }

  const auto& node = nlhe_nodes_[static_cast<size_t>(selected_node_)];
  const int na = static_cast<int>(node.actions.size());
  const bool use_cur = show_current_ && nlhe_has_current_;
  const auto& active_reach = use_cur ? node.cur_reach : node.reach;
  active_node_title_ = node.clean_label;
  active_player_ = (node.player == QLatin1String("BTN")) ? QStringLiteral("BTN (IP)") : QStringLiteral("BB (OOP)");

  QStringList act_labels, act_colors;
  for (int a = 0; a < na; ++a) {
    act_labels.push_back(node.actions[static_cast<size_t>(a)].label);
    act_colors.push_back(node.actions[static_cast<size_t>(a)].color);
  }

  std::vector<double> tot_act(static_cast<size_t>(na), 0.0);
  double tot_reach_combos = 0.0;
  nlhe_matrix_cells_.clear();
  nlhe_matrix_cells_.reserve(169);

  for (int r = 0; r < 13; ++r) {
    for (int c = 0; c < 13; ++c) {
      const int idx = r * 13 + c;
      const int mult = (r == c) ? 6 : (r < c ? 4 : 12);
      const double rc = std::clamp(active_reach[static_cast<size_t>(idx)], 0.0, 1.0);
      const double w = static_cast<double>(mult) * rc;
      tot_reach_combos += w;

      QString hand;
      if (r == c) {
        hand = QString("%1%2").arg(kRanks[r]).arg(kRanks[c]);
      } else if (r < c) {
        hand = QString("%1%2s").arg(kRanks[r]).arg(kRanks[c]);
      } else {
        hand = QString("%1%2o").arg(kRanks[c]).arg(kRanks[r]);
      }

      QVariantList probs;
      probs.reserve(na);
      for (int a = 0; a < na; ++a) {
        const auto& pa = use_cur ? node.actions[static_cast<size_t>(a)].cur_probs
                                 : node.actions[static_cast<size_t>(a)].probs;
        const double p = pa[static_cast<size_t>(idx)];
        tot_act[static_cast<size_t>(a)] += w * p;
        probs.push_back(100.0 * p);
      }

      QVariantMap cell;
      cell["index"] = idx;
      cell["hand"] = hand;
      cell["combos"] = mult;
      cell["reach"] = rc;
      cell["reachPct"] = 100.0 * rc;
      cell["probs"] = probs;
      cell["colors"] = act_colors;
      cell["labels"] = act_labels;
      nlhe_matrix_cells_.push_back(cell);
    }
  }

  active_reach_pct_ = 100.0 * tot_reach_combos / 1326.0;

  current_actions_.clear();
  for (int a = 0; a < na; ++a) {
    const auto& ad = node.actions[static_cast<size_t>(a)];
    QVariantMap am;
    am["actionIdx"] = a;
    am["label"] = act_labels[a];
    am["kind"] = ad.kind;
    am["color"] = act_colors[a];
    am["pct"] = (tot_reach_combos > 1e-9) ? (100.0 * tot_act[static_cast<size_t>(a)] / tot_reach_combos) : 0.0;
    am["childIndex"] = ad.child_index;
    if (ad.child_index >= 0 && ad.child_index < static_cast<int>(nlhe_nodes_.size())) {
      am["childPlayer"] = nlhe_nodes_[static_cast<size_t>(ad.child_index)].player;
      am["terminalHint"] = QStringLiteral("→ ") + nlhe_nodes_[static_cast<size_t>(ad.child_index)].player;
    } else {
      am["childPlayer"] = QString();
      am["terminalHint"] = (ad.kind == QLatin1String("Fold")) ? QStringLiteral("End")
                         : (ad.kind == QLatin1String("AllIn") ? QStringLiteral("Showdown")
                         : (ad.label == QLatin1String("Check") || ad.label == QLatin1String("Call") ? QStringLiteral("Flop") : QStringLiteral("Leaf")));
    }
    current_actions_.push_back(am);
  }
  rebuildBreadcrumbs();

  category_rows_.clear();

  const QString q = search_query_.trimmed();
  std::vector<PreflopHandListModel::Row> rows;
  rows.reserve(169);

  for (int r = 0; r < 13; ++r) {
    for (int c = 0; c < 13; ++c) {
      const int idx = r * 13 + c;
      const int mult = (r == c) ? 6 : (r < c ? 4 : 12);
      const double rc = std::clamp(active_reach[static_cast<size_t>(idx)], 0.0, 1.0);
      if (rc < 1e-4 && selected_node_ > 0) continue;

      const bool is_pair = (r == c);
      const bool is_suited = (r < c);
      if (selected_suit_ == 1 && !is_pair) continue;
      if (selected_suit_ == 2 && !is_suited) continue;
      if (selected_suit_ == 3 && (is_pair || is_suited)) continue;

      QString hand;
      QStringList cards;
      QString suit_tag;
      QString cat;
      if (is_pair) {
        hand = QString("%1%2").arg(kRanks[r]).arg(kRanks[c]);
        cards = {QString("%1s").arg(kRanks[r]), QString("%1h").arg(kRanks[c])};
        suit_tag = QStringLiteral("pair");
        cat = QStringLiteral("Pocket Pair");
      } else if (is_suited) {
        hand = QString("%1%2s").arg(kRanks[r]).arg(kRanks[c]);
        cards = {QString("%1s").arg(kRanks[r]), QString("%1s").arg(kRanks[c])};
        suit_tag = QStringLiteral("s");
        cat = QStringLiteral("Suited");
      } else {
        hand = QString("%1%2o").arg(kRanks[c]).arg(kRanks[r]);
        cards = {QString("%1s").arg(kRanks[c]), QString("%1h").arg(kRanks[r])};
        suit_tag = QStringLiteral("o");
        cat = QStringLiteral("Offsuit");
      }

      if (!q.isEmpty() && !hand.contains(q, Qt::CaseInsensitive)) continue;

      PreflopHandListModel::Row row;
      row.canon_id = static_cast<uint16_t>(idx);
      row.hand_text = hand;
      row.suit_tag = suit_tag;
      row.category = cat;
      row.cards = cards;
      row.mult = mult;
      row.reach_combos = rc * mult;
      row.reach_pct = 100.0 * rc;
      row.probs.resize(static_cast<size_t>(na));
      for (int a = 0; a < na; ++a) {
        const auto& pa = use_cur ? node.actions[static_cast<size_t>(a)].cur_probs
                                 : node.actions[static_cast<size_t>(a)].probs;
        row.probs[static_cast<size_t>(a)] = 100.0 * pa[static_cast<size_t>(idx)];
      }
      rows.push_back(std::move(row));
    }
  }

  const int agg_idx = na - 1;
  const int call_idx = (na >= 3) ? 1 : -1;
  auto nlhe_rank_score = [](uint16_t idx) {
    const int r = idx / 13;
    const int c = idx % 13;
    const int hi = 12 - std::min(r, c);
    const int lo = 12 - std::max(r, c);
    const int type_bonus = (r == c) ? 2 : (r < c ? 1 : 0);
    return (hi << 8) | (lo << 4) | type_bonus;
  };

  std::sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
    if (sort_mode_ == 0) {
      if (std::abs(a.probs[agg_idx] - b.probs[agg_idx]) > 0.05) return a.probs[agg_idx] > b.probs[agg_idx];
      return nlhe_rank_score(a.canon_id) > nlhe_rank_score(b.canon_id);
    }
    if (sort_mode_ == 1 && call_idx >= 0) {
      if (std::abs(a.probs[call_idx] - b.probs[call_idx]) > 0.05) return a.probs[call_idx] > b.probs[call_idx];
      return nlhe_rank_score(a.canon_id) > nlhe_rank_score(b.canon_id);
    }
    if (sort_mode_ == 2) {
      if (std::abs(a.probs[0] - b.probs[0]) > 0.05) return a.probs[0] > b.probs[0];
      return nlhe_rank_score(a.canon_id) > nlhe_rank_score(b.canon_id);
    }
    if (sort_mode_ == 3) {
      if (std::abs(a.reach_combos - b.reach_combos) > 0.01) return a.reach_combos > b.reach_combos;
      return nlhe_rank_score(a.canon_id) > nlhe_rank_score(b.canon_id);
    }
    return nlhe_rank_score(a.canon_id) > nlhe_rank_score(b.canon_id);
  });

  filtered_hand_count_ = static_cast<int>(rows.size());
  hand_list_.setRows(std::move(rows), act_labels, act_colors);
  emit viewChanged();
}

void PreflopAnalyzerModel::rebuildView() {
  if (is_nlhe_) {
    rebuildNlheView();
    return;
  }
  if (!loaded_ || tree_.action_nodes.empty()) {
    emit viewChanged();
    return;
  }

  const int C = solver::kNumPlo4CanonicalHands;
  const auto& strat = show_current_ ? cur_strat_ : avg_strat_;

  // 1. Decision node selector pills.
  decision_nodes_.clear();
  for (size_t aid = 0; aid < tree_.action_nodes.size(); ++aid) {
    const auto& n = tree_.nodes[static_cast<size_t>(tree_.action_nodes[aid])];
    QVariantMap m;
    m["index"] = static_cast<int>(aid);
    m["label"] = QString::fromStdString(n.label).replace('_', ' ');
    m["player"] = (n.player == 0) ? QStringLiteral("BTN") : QStringLiteral("BB");
    m["pot"] = static_cast<double>(n.pot);
    decision_nodes_.push_back(m);
  }

  const size_t aid = static_cast<size_t>(selected_node_);
  const int32_t nid = tree_.action_nodes[aid];
  const auto& node = tree_.nodes[static_cast<size_t>(nid)];
  const int off = tree_.node_edge_offset[aid];
  const int na = node.num_actions;
  const auto& hero_reach = (node.player == 0) ? node_reach_0_[static_cast<size_t>(nid)]
                                              : node_reach_1_[static_cast<size_t>(nid)];

  active_node_title_ = QString::fromStdString(node.label).replace('_', ' ');
  active_player_ = (node.player == 0) ? QStringLiteral("BTN (IP)") : QStringLiteral("BB (OOP)");

  QStringList act_labels, act_colors;
  for (int a = 0; a < na; ++a) {
    const auto& act = tree_.actions[static_cast<size_t>(node.action_offset + a)];
    act_labels.push_back(QString::fromStdString(tree_.action_label(act)));
    act_colors.push_back(actionColor(act.kind));
  }

  // 2. Aggregate node action frequencies & category breakdown (weighted by hero reach * canon_mult).
  std::vector<double> tot_act(static_cast<size_t>(na), 0.0);
  double tot_reach_combos = 0.0;
  std::array<double, 11> cat_reach{};
  std::array<std::vector<double>, 11> cat_act;
  for (auto& v : cat_act) v.assign(static_cast<size_t>(na), 0.0);

  for (int c = 0; c < C; ++c) {
    const auto& m = meta_[static_cast<size_t>(c)];
    if (selected_suit_ > 0 && m.suit_bucket != selected_suit_) continue;
    double w = static_cast<double>(m.mult) * static_cast<double>(hero_reach[static_cast<size_t>(c)]);
    tot_reach_combos += w;
    cat_reach[0] += w;
    cat_reach[static_cast<size_t>(m.cat_bucket)] += w;
    for (int a = 0; a < na; ++a) {
      double p = static_cast<double>(strat[static_cast<size_t>(off + a) * C + c]);
      tot_act[static_cast<size_t>(a)] += w * p;
      cat_act[0][static_cast<size_t>(a)] += w * p;
      cat_act[static_cast<size_t>(m.cat_bucket)][static_cast<size_t>(a)] += w * p;
    }
  }

  active_reach_pct_ = 100.0 * tot_reach_combos / static_cast<double>(solver::kNumPlo4PreflopCombos);

  current_actions_.clear();
  for (int a = 0; a < na; ++a) {
    const auto& act = tree_.actions[static_cast<size_t>(node.action_offset + a)];
    const int child_aid = (act.child >= 0 && act.child < static_cast<int32_t>(tree_.nodes.size()))
                              ? tree_.nodes[static_cast<size_t>(act.child)].action_node_id
                              : -1;
    QVariantMap am;
    am["actionIdx"] = a;
    am["label"] = act_labels[a];
    am["color"] = act_colors[a];
    am["pct"] = (tot_reach_combos > 1e-9) ? (100.0 * tot_act[static_cast<size_t>(a)] / tot_reach_combos) : 0.0;
    am["childIndex"] = child_aid;
    if (child_aid >= 0) {
      const auto& cnd = tree_.nodes[static_cast<size_t>(act.child)];
      am["terminalHint"] = QStringLiteral("→ ") + ((cnd.player == 0) ? QStringLiteral("BTN") : QStringLiteral("BB"));
    } else if (act.kind == solver::PreflopAction::Kind::Fold) {
      am["terminalHint"] = QStringLiteral("End");
    } else if (act.kind == solver::PreflopAction::Kind::AllIn) {
      am["terminalHint"] = QStringLiteral("Showdown");
    } else {
      am["terminalHint"] = QStringLiteral("Flop");
    }
    current_actions_.push_back(am);
  }
  rebuildBreadcrumbs();

  category_rows_.clear();
  for (int k = 0; k < 11; ++k) {
    if (k > 0 && cat_reach[static_cast<size_t>(k)] < 1e-6) continue;
    QVariantMap cm;
    cm["bucket"] = k;
    cm["label"] = kCatNames[static_cast<size_t>(k)];
    cm["combos"] = cat_reach[static_cast<size_t>(k)];
    cm["sharePct"] = (tot_reach_combos > 1e-9)
                         ? (100.0 * cat_reach[static_cast<size_t>(k)] / tot_reach_combos)
                         : 0.0;
    QVariantList probs;
    for (int a = 0; a < na; ++a) {
      double pct = (cat_reach[static_cast<size_t>(k)] > 1e-9)
                       ? (100.0 * cat_act[static_cast<size_t>(k)][static_cast<size_t>(a)] /
                          cat_reach[static_cast<size_t>(k)])
                       : 0.0;
      probs.push_back(pct);
    }
    cm["probs"] = probs;
    cm["colors"] = act_colors;
    category_rows_.push_back(cm);
  }

  // 3. Build filtered & sorted hand rows for the virtualized ListView using full Monker PLO4 syntax.
  MonkerPlo4Filter monker_filter;
  monker_filter.compile(search_query_, /*isPreflop=*/true);

  std::vector<double> filt_act(static_cast<size_t>(na), 0.0);
  double filt_w = 0.0;

  std::vector<PreflopHandListModel::Row> rows;
  rows.reserve(4096);
  for (int c = 0; c < C; ++c) {
    const auto& m = meta_[static_cast<size_t>(c)];
    if (selected_cat_ > 0 && m.cat_bucket != selected_cat_) continue;
    if (selected_suit_ > 0 && m.suit_bucket != selected_suit_) continue;
    double hr = static_cast<double>(hero_reach[static_cast<size_t>(c)]);
    if (hr < 1e-4 && selected_node_ > 0) continue;  // Hide unreachable 0-weight combos in deep nodes

    if (!monker_filter.empty() && !monker_filter.matches(m.raw_cards)) continue;

    const double w = hr * m.mult;
    filt_w += w;

    PreflopHandListModel::Row row;
    row.canon_id = static_cast<uint16_t>(c);
    row.hand_text = m.hand_text;
    row.suit_tag = m.suit_tag;
    row.category = kCatNames[static_cast<size_t>(m.cat_bucket)];
    row.cards = m.cards;
    row.mult = m.mult;
    row.reach_combos = w;
    row.reach_pct = 100.0 * hr;
    row.probs.resize(static_cast<size_t>(na));
    for (int a = 0; a < na; ++a) {
      const double p = static_cast<double>(strat[static_cast<size_t>(off + a) * C + c]);
      row.probs[static_cast<size_t>(a)] = 100.0 * p;
      filt_act[static_cast<size_t>(a)] += w * p;
    }
    rows.push_back(std::move(row));
  }

  filtered_combos_ = filt_w;
  filtered_pct_ = (tot_reach_combos > 1e-9) ? (100.0 * filt_w / tot_reach_combos) : 0.0;
  filtered_actions_.clear();
  for (int a = 0; a < na; ++a) {
    QVariantMap fa;
    fa["label"] = act_labels[a];
    fa["color"] = act_colors[a];
    fa["pct"] = (filt_w > 1e-9) ? (100.0 * filt_act[static_cast<size_t>(a)] / filt_w) : 0.0;
    filtered_actions_.push_back(fa);
  }

  const int agg_idx = na - 1;               // Highest aggression action (Raise / 3B / 4B / AllIn)
  const int call_idx = (na >= 3) ? 1 : -1;  // Call / Check

  std::sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
    if (sort_mode_ == 0) {
      if (std::abs(a.probs[agg_idx] - b.probs[agg_idx]) > 0.05) return a.probs[agg_idx] > b.probs[agg_idx];
      return meta_[a.canon_id].rank_score > meta_[b.canon_id].rank_score;
    }
    if (sort_mode_ == 1 && call_idx >= 0) {
      if (std::abs(a.probs[call_idx] - b.probs[call_idx]) > 0.05) return a.probs[call_idx] > b.probs[call_idx];
      return meta_[a.canon_id].rank_score > meta_[b.canon_id].rank_score;
    }
    if (sort_mode_ == 2) {
      if (std::abs(a.probs[0] - b.probs[0]) > 0.05) return a.probs[0] > b.probs[0];
      return meta_[a.canon_id].rank_score > meta_[b.canon_id].rank_score;
    }
    if (sort_mode_ == 3) {
      if (std::abs(a.reach_combos - b.reach_combos) > 0.01) return a.reach_combos > b.reach_combos;
      return meta_[a.canon_id].rank_score > meta_[b.canon_id].rank_score;
    }
    return meta_[a.canon_id].rank_score > meta_[b.canon_id].rank_score;
  });

  filtered_hand_count_ = static_cast<int>(rows.size());
  hand_list_.setRows(std::move(rows), act_labels, act_colors);
  emit viewChanged();
}

}  // namespace studio
