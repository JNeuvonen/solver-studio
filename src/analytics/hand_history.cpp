#include "analytics/hand_history.hpp"

#include <QFile>
#include <QRegularExpression>
#include <QTextStream>
#include <algorithm>
#include <cmath>

namespace studio {

namespace {

QStringList extract_bracket_cards(const QString& line) {
  QStringList out;
  int lb = line.lastIndexOf('[');
  int rb = line.lastIndexOf(']');
  if (lb >= 0 && rb > lb) {
    QString inside = line.mid(lb + 1, rb - lb - 1).trimmed();
    for (const QString& tok : inside.split(' ', Qt::SkipEmptyParts)) {
      if (tok.size() == 2) out.push_back(tok);
    }
  }
  return out;
}

double parse_money(const QString& s) {
  QString clean = s;
  clean.remove('$');
  clean.remove(',');
  clean.remove("bb");
  return clean.toDouble();
}

}  // namespace

std::vector<HistoricalHand> parse_hand_history_text(const QString& text) {
  std::vector<HistoricalHand> hands;
  const QStringList lines = text.split('\n');

  static const QRegularExpression re_header(
      R"((PokerStars|GGPoker)\s+Hand\s+#(\w+):\s+([^(]+)\(([^)]+)\)\s*-\s*(.+))");
  static const QRegularExpression re_dealt(R"(Dealt to ([^\[]+)\[([^\]]+)\])");
  static const QRegularExpression re_action(
      R"(^([^:]+):\s+(folds|checks|calls|bets|raises)\s*(?:\$?([0-9.,]+))?(?:\s+to\s+\$?([0-9.,]+))?)");
  static const QRegularExpression re_collected(R"(^(.+?)\s+collected\s+\$?([0-9.,]+))");

  HistoricalHand cur;
  bool in_hand = false;
  QString cur_street = "Preflop";
  double running_pot = 0.0;
  double hero_invested = 0.0;
  double hero_collected = 0.0;
  int preflop_raises = 0;

  auto finalize_hand = [&]() {
    if (!in_hand || cur.hand_id.isEmpty()) return;
    cur.pot_type = (preflop_raises >= 3) ? "4BP" : (preflop_raises == 2 ? "3BP" : "SRP");
    cur.final_pot_bb = running_pot / std::max(0.01, cur.big_blind);
    cur.hero_net_bb = (hero_collected - hero_invested) / std::max(0.01, cur.big_blind);
    if (cur.is_plo4) {
      cur.matched_preset_id = (cur.pot_type == "3BP") ? "plo4_3bp_btn_bb"
                            : (cur.pot_type == "4BP" ? "plo4_4bp" : "plo4_srp_btn_bb");
    } else {
      cur.matched_preset_id = (cur.pot_type == "3BP") ? "hunl_3bp_pio" : "hunl_srp";
    }
    cur.match_quality = "Approximate (Formation Preset)";
    hands.push_back(std::move(cur));
    cur = HistoricalHand{};
    in_hand = false;
  };

  for (const QString& raw_line : lines) {
    const QString line = raw_line.trimmed();
    if (line.isEmpty()) continue;

    auto m_hdr = re_header.match(line);
    if (m_hdr.hasMatch()) {
      finalize_hand();
      in_hand = true;
      cur = HistoricalHand{};
      cur.site = m_hdr.captured(1);
      cur.hand_id = "#" + m_hdr.captured(2);
      QString game_desc = m_hdr.captured(3).trimmed();
      cur.is_plo4 = game_desc.contains("Omaha", Qt::CaseInsensitive);
      QString stakes = m_hdr.captured(4).trimmed();
      cur.timestamp = m_hdr.captured(5).trimmed();

      // Parse big blind from e.g. "$1/$2 USD"
      int slash = stakes.indexOf('/');
      if (slash >= 0) {
        QString bb_part = stakes.mid(slash + 1).split(' ', Qt::SkipEmptyParts).value(0);
        double bb = parse_money(bb_part);
        if (bb > 0.0) cur.big_blind = bb;
      }
      cur.stakes_label = stakes + (cur.is_plo4 ? " PLO4" : " NLHE");
      cur.hero_pos = "BTN";
      cur.villain_pos = "BB";
      cur.eff_stack_bb = 100.0;
      cur_street = "Preflop";
      running_pot = cur.big_blind * 1.5;
      hero_invested = 0.0;
      hero_collected = 0.0;
      preflop_raises = 0;
      continue;
    }

    if (!in_hand) continue;

    if (line.startsWith("*** FLOP ***")) {
      cur_street = "Flop";
      cur.flop_cards = extract_bracket_cards(line);
      cur.flop_pot_bb = running_pot / std::max(0.01, cur.big_blind);
      continue;
    }
    if (line.startsWith("*** TURN ***")) {
      cur_street = "Turn";
      auto cards = extract_bracket_cards(line);
      if (!cards.isEmpty()) cur.turn_card = cards.last();
      continue;
    }
    if (line.startsWith("*** RIVER ***")) {
      cur_street = "River";
      auto cards = extract_bracket_cards(line);
      if (!cards.isEmpty()) cur.river_card = cards.last();
      continue;
    }
    if (line.startsWith("*** SUMMARY ***") || line.startsWith("*** SHOW DOWN ***")) {
      cur_street = "Showdown";
      continue;
    }

    auto m_dealt = re_dealt.match(line);
    if (m_dealt.hasMatch()) {
      cur.hero_name = m_dealt.captured(1).trimmed();
      cur.hero_cards = m_dealt.captured(2).trimmed().split(' ', Qt::SkipEmptyParts);
      continue;
    }

    auto m_col = re_collected.match(line);
    if (m_col.hasMatch() && !cur.hero_name.isEmpty() &&
        m_col.captured(1).trimmed() == cur.hero_name) {
      hero_collected += parse_money(m_col.captured(2));
      continue;
    }

    if (cur_street != "Showdown") {
      auto m_act = re_action.match(line);
      if (m_act.hasMatch()) {
        QString player = m_act.captured(1).trimmed();
        QString verb = m_act.captured(2).trimmed();
        double amt = !m_act.captured(4).isEmpty() ? parse_money(m_act.captured(4))
                                                  : parse_money(m_act.captured(3));
        if (cur_street == "Preflop" && verb == "raises") ++preflop_raises;
        if (verb == "calls" || verb == "bets" || verb == "raises") {
          running_pot += amt;
          if (player == cur.hero_name) hero_invested += amt;
        }
        HandAction ha;
        ha.street = cur_street;
        ha.player = player;
        ha.action = verb;
        ha.amount_bb = amt / std::max(0.01, cur.big_blind);
        ha.pot_after_bb = running_pot / std::max(0.01, cur.big_blind);
        cur.actions.push_back(std::move(ha));
      }
    }
  }

  finalize_hand();
  return hands;
}

std::vector<HistoricalHand> load_hand_history_file(const QString& file_path) {
  QFile f(file_path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
  QTextStream in(&f);
  return parse_hand_history_text(in.readAll());
}

}  // namespace studio
