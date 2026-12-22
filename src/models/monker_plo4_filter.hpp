#pragma once

#include <QString>
#include <QStringList>
#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "solver_engine/hand_eval.hpp"
#include "solver_engine/plo4_cache_io.hpp"
#include "solver_engine/range_parser.hpp"
#include "solver_engine/semantic_query.hpp"

namespace studio {

// Full Monker / PPT PLO4 Syntax Engine + optional board-relative semantic tags:
//   OR:  ',' or '|'     AND:  space, '&', or ':'     NOT:  '!' prefix
//   Monker suited groups:  (AK), (AK)(QJ), (AKQ), (A*)
//   Rank ranges:           JJ+, TT-66, AT+, 9876+, [A-T], [AKQ]
//   Macros:                $B(T-A) $M(7-T) $Z(2-6) $W(A2345) $H(8-A) $L(2-7) $F(JQK) $N(A)
//                          $R(rundown) $0g $1g $2g $ds $ss $rb $m $np $op $2p $3k
//   Postflop suit counts:  s, ss, sss, h, hh, d, dd, c, cc (plus exact cards As, Ks, Ts, J442)
//   Board tags:            :set :2p :tp :ovp :lp :str :fl :fh :quads :sf :air
//                          :nfd :fd :bdfd :wrap :oesd :gs :bnf :b2f :bts :bns
class MonkerPlo4Filter {
 public:
  struct BoardContext {
    uint8_t made_bucket = 0;
    uint8_t draw_bucket = 0;
    uint8_t blockers = 0;
    bool has_board = false;
  };

  void compile(const QString& query, bool isPreflop) {
    clauses_.clear();
    const QString qtrim = query.trimmed();
    if (qtrim.isEmpty()) return;

    static const QStringList kKnownTags = {
        ":fd", ":nfd", ":bdfd", ":wrap", ":oesd", ":gs",
        ":set", ":2p", ":tp", ":ovp", ":lp", ":str", ":fl", ":fh", ":quads", ":sf", ":air",
        ":bnf", ":b2f", ":bts", ":bns",
        ":aa", ":kk", ":ds", ":ss", ":rb", ":rundown", ":bw",
        ":mono", ":pair", ":op", ":np", ":3k", ":trips", ":0g", ":1g", ":2g",
    };

    QString norm_or = qtrim;
    norm_or.replace(QLatin1Char('|'), QLatin1Char(','));
    for (const QString& raw_clause : norm_or.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
      Clause cl;
      QString cstr = raw_clause;
      cstr.replace(QLatin1Char('&'), QLatin1Char(' '));
      QStringList raw_tokens = cstr.split(QLatin1Char(' '), Qt::SkipEmptyParts);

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
              if (kKnownTags.contains(cand)) {
                tokens.push_back(QStringLiteral(":") + parts[pi]);
              } else if (parts[pi].startsWith(QLatin1Char('!')) &&
                         kKnownTags.contains(QStringLiteral(":") + parts[pi].mid(1).toLower())) {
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

        if (kKnownTags.contains(tl)) {
          tm.tag = tl;
        } else if (tl == "ds" || tl == "$ds") {
          tm.tag = QStringLiteral(":ds");
        } else if (tl == "$ss" || (tl == "ss" && isPreflop)) {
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
          tm.req_suit = suitBit(tl[0]);
          tm.req_suit_cnt = tl.size();
        } else {
          bool expanded = false;
          if (t.endsWith(QLatin1Char('+')) && t.size() >= 3) {
            QString base = t.left(t.size() - 1);
            if (base.size() == 2 && rankBit(base[0]) >= 0 && rankBit(base[0]) == rankBit(base[1])) {
              int r0 = rankBit(base[0]);
              for (int r = r0; r <= 12; ++r) {
                MonkerPattern mp;
                mp.cards[0].rmask = static_cast<uint16_t>(1u << r);
                mp.cards[1].rmask = static_cast<uint16_t>(1u << r);
                tm.patterns.push_back(mp);
              }
              expanded = true;
            } else if (base.size() == 2 && rankBit(base[0]) > rankBit(base[1]) && rankBit(base[1]) >= 0) {
              int hi = rankBit(base[0]), lo = rankBit(base[1]);
              for (int r = lo; r < hi; ++r) {
                MonkerPattern mp;
                mp.cards[0].rmask = static_cast<uint16_t>(1u << hi);
                mp.cards[1].rmask = static_cast<uint16_t>(1u << r);
                tm.patterns.push_back(mp);
              }
              expanded = true;
            } else if (base.size() == 4 && rankBit(base[0]) >= 0 && rankBit(base[1]) >= 0 &&
                       rankBit(base[2]) >= 0 && rankBit(base[3]) >= 0) {
              int rs[4] = {rankBit(base[0]), rankBit(base[1]), rankBit(base[2]), rankBit(base[3])};
              int max_r = std::max({rs[0], rs[1], rs[2], rs[3]});
              for (int sh = 0; max_r + sh <= 12; ++sh) {
                MonkerPattern mp;
                for (int k = 0; k < 4; ++k) {
                  mp.cards[static_cast<size_t>(k)].rmask = static_cast<uint16_t>(1u << (rs[k] + sh));
                }
                tm.patterns.push_back(mp);
              }
              expanded = true;
            }
          } else if (t.size() == 5 && t[2] == QLatin1Char('-') &&
                     rankBit(t[0]) >= 0 && rankBit(t[0]) == rankBit(t[1]) &&
                     rankBit(t[3]) >= 0 && rankBit(t[3]) == rankBit(t[4])) {
            int r1 = rankBit(t[0]), r2 = rankBit(t[3]);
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
            if (parseSinglePattern(pat_s, mp, isPreflop)) {
              tm.patterns.push_back(mp);
              if (!extra_tag.isEmpty()) {
                Term extra;
                extra.tag = extra_tag;
                cl.terms.push_back(std::move(extra));
              }
            } else {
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
      if (!cl.terms.empty()) clauses_.push_back(std::move(cl));
    }
  }

  bool empty() const noexcept { return clauses_.empty(); }

  bool matches(const std::array<solver::Card, 4>& cards) const {
    return matches(cards, BoardContext{});
  }

  bool matches(const std::array<solver::Card, 4>& cards, BoardContext bc) const {
    if (clauses_.empty()) return true;
    int ranks[4], suits[4];
    int scnt[4] = {0, 0, 0, 0};
    int rcnt[13] = {};
    for (int k = 0; k < 4; ++k) {
      ranks[k] = solver::card_rank(cards[k]);
      suits[k] = solver::card_suit(cards[k]);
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

    int suit_pairs = 0;
    for (int s = 0; s < 4; ++s) if (scnt[s] >= 2) ++suit_pairs;
    const bool is_ds = (suit_pairs == 2);
    const bool is_rb = (scnt[0] == 1 && scnt[1] == 1 && scnt[2] == 1 && scnt[3] == 1);
    const bool is_ss = (!is_ds && !is_rb);
    const bool is_aa = (rcnt[12] >= 2);
    const bool is_kk = (rcnt[11] >= 2);
    const bool is_rundown = (max_r_mult == 1 && span <= 5);
    const bool is_bw = (s_ranks[0] >= 8);

    std::array<solver::Card, 4> sc = cards;
    std::sort(sc.begin(), sc.end());
    const size_t gidx = static_cast<size_t>(solver::choose(sc[3], 4) + solver::choose(sc[2], 3) +
                                            solver::choose(sc[1], 2) + sc[0]);

    for (const auto& cl : clauses_) {
      bool all_ok = true;
      for (const auto& tm : cl.terms) {
        bool hit = false;
        if (tm.req_suit >= 0) {
          hit = (scnt[tm.req_suit] >= tm.req_suit_cnt);
        } else if (!tm.patterns.empty()) {
          for (const auto& mp : tm.patterns) {
            if (matchPattern(mp, ranks, suits)) { hit = true; break; }
          }
        } else if (!tm.tag.isEmpty()) {
          if (tm.tag == ":mono") hit = (scnt[0] == 4 || scnt[1] == 4 || scnt[2] == 4 || scnt[3] == 4);
          else if (tm.tag == ":np") hit = (max_r_mult == 1);
          else if (tm.tag == ":op" || tm.tag == ":pair") hit = (max_r_mult == 2 && pair_r_cnt == 1);
          else if (tm.tag == ":2p_pf") hit = (pair_r_cnt == 2);
          else if (tm.tag == ":3k" || tm.tag == ":trips") hit = (max_r_mult >= 3);
          else if (tm.tag == ":0g") hit = (span == 3);
          else if (tm.tag == ":1g") hit = (span <= 4);
          else if (tm.tag == ":2g") hit = (span <= 5);
          else if (tm.tag == ":aa") hit = is_aa;
          else if (tm.tag == ":kk") hit = is_kk;
          else if (tm.tag == ":ds") hit = is_ds;
          else if (tm.tag == ":ss") hit = is_ss;
          else if (tm.tag == ":rb") hit = is_rb;
          else if (tm.tag == ":rundown") hit = is_rundown;
          else if (tm.tag == ":bw") hit = is_bw;
          else if (bc.has_board) {
            const auto mb = static_cast<solver::MadeBucket>(bc.made_bucket);
            const auto db = static_cast<solver::DrawBucket>(bc.draw_bucket);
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
            else if (tm.tag == ":bnf") hit = (bc.blockers & solver::kBlockNutFlush) != 0;
            else if (tm.tag == ":b2f") hit = (bc.blockers & solver::kBlock2ndFlush) != 0;
            else if (tm.tag == ":bts") hit = (bc.blockers & solver::kBlockTopSet) != 0;
            else if (tm.tag == ":bns") hit = (bc.blockers & solver::kBlockNutStraight) != 0;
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
  }

 private:
  struct MonkerSlot {
    uint16_t rmask = 0x1FFF;
    uint8_t smask = 0x0F;
    int8_t sgroup = -1;
  };
  struct MonkerPattern {
    std::array<MonkerSlot, 4> cards{};
    int n_groups = 0;
  };
  struct Term {
    bool negate = false;
    QString tag;
    int req_suit = -1;
    int req_suit_cnt = 0;
    std::vector<MonkerPattern> patterns;
    std::vector<float> range_270k;
  };
  struct Clause {
    std::vector<Term> terms;
  };

  static int rankBit(QChar ch) {
    switch (ch.toUpper().unicode()) {
      case '2': return 0; case '3': return 1; case '4': return 2; case '5': return 3;
      case '6': return 4; case '7': return 5; case '8': return 6; case '9': return 7;
      case 'T': return 8; case 'J': return 9; case 'Q': return 10; case 'K': return 11;
      case 'A': return 12; default: return -1;
    }
  }
  static int suitBit(QChar ch) {
    switch (ch.toLower().unicode()) {
      case 'c': return 0; case 'd': return 1; case 'h': return 2; case 's': return 3;
      default: return -1;
    }
  }
  static uint16_t macroMask(const QString& m) {
    if (m == "b") return 0x1F00;  // T-A
    if (m == "m") return 0x01E0;  // 7-T
    if (m == "z") return 0x001F;  // 2-6
    if (m == "w") return 0x100F;  // A,2,3,4,5
    if (m == "h") return 0x1FC0;  // 8-A
    if (m == "l") return 0x003F;  // 2-7
    if (m == "f") return 0x0E00;  // J,Q,K
    if (m == "n") return 0x1000;  // A
    return 0;
  }

  static bool parseSinglePattern(const QString& raw, MonkerPattern& out, bool isPreflop) {
    out = MonkerPattern{};
    int si = 0, cur_grp = -1, next_grp = 0;
    int explicit_suit_grp[4] = {-1, -1, -1, -1};
    auto apply_suit = [&](MonkerSlot& sl, int su) {
      if (isPreflop) {
        if (explicit_suit_grp[su] < 0) explicit_suit_grp[su] = next_grp++;
        sl.sgroup = static_cast<int8_t>(explicit_suit_grp[su]);
      } else {
        sl.smask = static_cast<uint8_t>(1u << su);
      }
    };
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
        if (i < n && suitBit(raw[i]) >= 0) {
          apply_suit(sl, suitBit(raw[i]));
          ++i;
        }
      } else if (ch == '$') {
        if (i + 1 >= n) return false;
        uint16_t mm = macroMask(raw.mid(i + 1, 1).toLower());
        if (mm == 0) return false;
        sl.rmask = mm;
        i += 2;
        if (i < n && suitBit(raw[i]) >= 0) {
          apply_suit(sl, suitBit(raw[i]));
          ++i;
        }
      } else if (ch == '[') {
        int close = raw.indexOf(']', i);
        if (close < 0) return false;
        QString ins = raw.mid(i + 1, close - i - 1);
        sl.rmask = 0;
        if (ins.size() == 3 && ins[1] == '-') {
          int r1 = rankBit(ins[0]), r2 = rankBit(ins[2]);
          if (r1 < 0 || r2 < 0) return false;
          if (r1 > r2) std::swap(r1, r2);
          for (int r = r1; r <= r2; ++r) sl.rmask |= static_cast<uint16_t>(1u << r);
        } else {
          for (QChar ic : ins) {
            int r = rankBit(ic);
            if (r < 0) return false;
            sl.rmask |= static_cast<uint16_t>(1u << r);
          }
        }
        i = close + 1;
        if (i < n && suitBit(raw[i]) >= 0) {
          apply_suit(sl, suitBit(raw[i]));
          ++i;
        }
      } else {
        int r = rankBit(ch);
        if (r < 0) return false;
        sl.rmask = static_cast<uint16_t>(1u << r);
        ++i;
        if (i < n && suitBit(raw[i]) >= 0) {
          apply_suit(sl, suitBit(raw[i]));
          ++i;
        }
      }
      out.cards[static_cast<size_t>(si++)] = sl;
    }
    if (cur_grp >= 0 && i < n && raw[i] == ')') { cur_grp = -1; ++i; }
    if (i != n || cur_grp >= 0 || si == 0) return false;
    out.n_groups = next_grp;
    return true;
  }

  static bool matchPattern(const MonkerPattern& pat, const int ranks[4], const int suits[4]) {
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
      if (pat.n_groups >= 2) {
        for (int g0 = 0; g0 < pat.n_groups && ok; ++g0)
          for (int g1 = g0 + 1; g1 < pat.n_groups; ++g1)
            if (grp_suit[g0] >= 0 && grp_suit[g0] == grp_suit[g1]) { ok = false; break; }
      }
      if (ok) return true;
    }
    return false;
  }

  std::vector<Clause> clauses_;
};

}  // namespace studio
