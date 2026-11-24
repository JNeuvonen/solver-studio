#include "models/range_presets.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QVariantMap>

namespace studio {

namespace {

// Exact operator PioSOLVER HU 100bb preflop solve (hu100_pio_v1):
// SB/BTN opens 2.3bb, BB 3-bets to 10bb (280.2 combos, 21.13%), BTN calls (380.4 combos).
constexpr const char* kHunl3bpOopPio =
    "AA,AKo,AKs,AQo:0.75,AQs,AJo:0.75,AJs,ATo:0.5,ATs,A9o:0.2,A9s,A8o:0.2,A8s:0.5,A7o:0.2,"
    "A7s:0.15,A6o:0.2,A6s:0.15,A5s:0.5,A4s:0.5,A3s:0.5,A2s:0.5,KK,KQo:0.75,KQs,KJo:0.3,KJs,"
    "KTs:0.75,K9o:0.2,K9s:0.75,K8o:0.2,K8s:0.2,K7o:0.2,K7s:0.2,K6o:0.2,K6s:0.2,K5o:0.2,K5s:0.2,"
    "K4o:0.2,K4s:0.2,K3o:0.2,K3s:0.2,K2s:0.2,QQ,QJs,QTs:0.75,Q9o:0.2,Q9s:0.2,Q8o:0.2,Q8s:0.2,"
    "Q7o:0.2,Q7s:0.2,Q6o:0.2,Q6s:0.2,Q5o:0.2,Q5s:0.2,Q4s:0.2,Q3s:0.2,Q2s:0.2,JJ,JTs:0.75,"
    "J9o:0.2,J9s:0.2,J8o:0.2,J8s:0.2,J7s:0.2,J6s:0.2,J5s:0.2,TT,T9o:0.2,T9s:0.5,T8o:0.2,"
    "T8s:0.2,T7o:0.2,T7s:0.2,T6s:0.2,T5s:0.2,T4s:0.2,T3s:0.1,T2s:0.1,99,98o:0.2,98s:0.75,"
    "97o:0.2,97s:0.5,96o:0.2,96s:0.2,95s:0.2,94s:0.2,93s:0.2,88,87o:0.2,87s:0.75,86o:0.2,"
    "86s:0.2,85s:0.2,84s:0.2,77,76o:0.2,76s:0.5,75s:0.2,74s:0.2,73s:0.2,66,65o:0.2,65s:0.5,"
    "64s:0.2,63s:0.2,62s:0.2,55:0.5,54s:0.75,53s:0.2,52s:0.2,43s:0.2,42s:0.2,32s:0.2";

constexpr const char* kHunl3bpIpPio =
    "AQo:0.69,AQs:0.78,AJo,AJs:0.92,ATo:0.76,ATs,A9o:0.7,A9s,A8o:0.51,A8s,A7o:0.07,A7s,"
    "A6o:0.05,A6s,A5o:0.2,A5s,A4o:0.05,A4s,A3o:0.03,A3s,A2s,KQo,KQs,KJo:0.96,KJs,KTo:0.79,KTs,"
    "K9o:0.26,K9s,K8o:0.06,K8s,K7s,K6s:0.96,K5s,K4s:0.89,K3s:0.84,K2s:0.85,QJo:0.79,QJs,"
    "QTo:0.66,QTs,Q9o:0.14,Q9s,Q8s,Q7s:0.95,Q6s:0.93,Q5s:0.64,Q4s:0.37,Q3s:0.57,Q2s:0.54,"
    "JJ:0.07,JTo:0.74,JTs,J9o:0.09,J9s,J8o:0.03,J8s,J7s:0.81,J6s:0.5,J5s:0.2,J4s:0.09,J3s:0.1,"
    "J2s:0.09,TT:0.4,T9o:0.56,T9s,T8o:0.06,T8s,T7s,T6s:0.77,T5s:0.05,T4s:0.04,T2s:0.04,"
    "99:0.74,98o:0.23,98s,97s,96s:0.91,95s:0.07,88:0.91,87o:0.03,87s,86s,85s:0.74,84s:0.04,"
    "77:0.96,76s,75s:0.96,74s:0.5,73s:0.02,66,65s,64s:0.95,63s:0.37,55,54s,53s,52s:0.11,44,"
    "43s:0.9,42s:0.07,33,32s:0.06,22";

constexpr const char* kHunlSrpIpBtnOpen =
    "22+,A2s+,K2s+,Q2s+,J2s+,T2s+,92s+,82s+,72s+,62s+,52s+,42s+,32s,"
    "A2o+,K2o+,Q2o+,J4o+,T6o+,96o+,86o+,75o+,64o+,53o+,43o";

constexpr const char* kHunlSrpOopBbCall =
    "99:0.5,88:0.75,77-22,A9s-A6s:0.8,A5s-A2s:0.4,AJo:0.7,ATo-A2o,"
    "KTs:0.6,K9s:0.75,K8s-K2s,KQo:0.6,KJo-K2o,"
    "QJs:0.5,QTs:0.7,Q9s:0.8,Q8s-Q2s,QJo-Q2o,"
    "JTs:0.5,J9s:0.8,J8s-J2s,JTo-J4o,"
    "T9s:0.6,T8s-T2s,T9o-T5o,98s:0.6,97s-92s,98o-95o,"
    "87s:0.6,86s-82s,87o-85o,76s:0.6,75s-72s,76o-74o,"
    "65s:0.6,64s-62s,65o-63o,54s:0.7,53s-52s,54o-53o,43s,42s,32s,43o";

constexpr const char* k6Max3bpOopBb =
    "AA-TT,99:0.5,AK,AQs,AQo:0.75,AJs,ATs,A5s-A4s,KQs,KJs,KTs:0.5,KQo:0.5,QJs,QTs:0.5,JTs,T9s:0.5,98s:0.5";

constexpr const char* k6Max3bpIpBtn =
    "QQ:0.5,JJ-66,55:0.5,AQs,AQo:0.75,AJs,ATs,A9s:0.5,A5s:0.5,AJo:0.5,"
    "KQs,KJs,KTs,K9s:0.5,KQo,QJs,QTs,JTs,T9s,98s,87s,76s:0.5";

constexpr const char* k6MaxSrpIpCo =
    "AA-22,AKs-A2s,KQs-K5s,QJs-Q7s,JTs-J8s,T9s-T8s,98s-97s,87s,76s,65s,54s,"
    "AKo-A9o,KQo-KTo,QJo-QTo,JTo";

constexpr const char* k6MaxSrpOopBb =
    "TT-22,AJs-A2s,KQs-K2s,QJs-Q2s,JTs-J5s,T9s-T6s,98s-96s,87s-85s,76s-74s,65s-64s,54s-53s,43s,"
    "AQo:0.5,AJo-A7o,A5o,KQo-K9o,QJo-Q9o,JTo-J9o,T9o,98o";

constexpr const char* k6Max4bpOop =
    "AA-JJ,TT:0.5,AK,AQs,A5s-A4s:0.5,KQs:0.5,KJs:0.25";

constexpr const char* k6Max4bpIp =
    "QQ-99,AKs:0.5,AKo:0.5,AQs,AJs,ATs:0.5,KQs,KJs:0.5,QJs:0.5,JTs:0.5";

}  // namespace

RangePresetLibrary::RangePresetLibrary() {
  loadBuiltins();
  loadCustomFromDisk();
}

void RangePresetLibrary::loadBuiltins() {
  spots_ = {
      // PLO4-First Default Example Spot: BTN vs BB, 100bb SRP, 5% rake / 3bb cap
      {"plo4_srp_btn_bb", "PLO4 100bb", "PLO4 100bb · SRP (BTN vs BB)", true,
       "BB Defend", "BTN Open",
       "AA, KK, QQ, JJ, TT, KQJT$ds, QJT9$ds, JT98$ds, A**$ds",
       "AA, KK, QQ, JJ, KQJT, QJT9, AK**$ds, A**$ds",
       6.5, 96.5, "KsJd7c4h2s"},
      {"plo4_3bp_btn_bb", "PLO4 100bb", "PLO4 100bb · 3BP (BB vs BTN)", true,
       "BB 3-Bet", "BTN Call", "AA, KK, QQ, KQJT$ds, A**$ds",
       "AA, KK, JJ, QJT9, AK**, A**$ds", 20.0, 90.0, "AsKdTh7c2s"},
      {"plo4_4bp", "PLO4 100bb", "PLO4 100bb · 4BP (Low SPR)", true,
       "OOP 4-Bet", "IP Call", "AA, KK$ds, KQJT$ds",
       "AA, KK, QQ$ds, KQJT$ds, QJT9$ds", 48.0, 76.0, "AhKh9h5c3d"},
      {"hunl_3bp_pio", "HUNL 100bb", "HUNL 100bb · 3BP (BB vs BTN, Pio v1)", false,
       "BB 3-Bet (280c)", "BTN Call (380c)", kHunl3bpOopPio, kHunl3bpIpPio, 20.0, 90.0, "Th8h4c2sQd"},
      {"hunl_srp", "HUNL 100bb", "HUNL 100bb · SRP (BB vs BTN)", false,
       "BB Call", "BTN Open", kHunlSrpOopBbCall, kHunlSrpIpBtnOpen, 5.0, 97.5, "Ks7d2c9h4s"},
      {"6max_3bp_btn_bb", "6-Max 100bb", "6-Max 100bb · 3BP (BB vs BTN)", false,
       "BB 3-Bet", "BTN Call", k6Max3bpOopBb, k6Max3bpIpBtn, 22.0, 89.0, "KsQd7s4c2d"},
      {"6max_srp_co_bb", "6-Max 100bb", "6-Max 100bb · SRP (BB vs CO)", false,
       "BB Call", "CO Open", k6MaxSrpOopBb, k6MaxSrpIpCo, 5.5, 97.5, "Jh8s4d2c9h"},
      {"6max_4bp_btn_bb", "6-Max 100bb", "6-Max 100bb · 4BP (BTN vs BB)", false,
       "BB 4-Bet", "BTN Call", k6Max4bpOop, k6Max4bpIp, 48.0, 76.0, "AsKd9s6s2h"},
  };

  individuals_ = {
      {"HUNL 100bb", "BB 3-Bet vs BTN (Pio v1)", kHunl3bpOopPio, false},
      {"HUNL 100bb", "BTN Call vs 3-Bet (Pio v1)", kHunl3bpIpPio, false},
      {"HUNL 100bb", "BTN Open 2.3bb (82%)", kHunlSrpIpBtnOpen, false},
      {"HUNL 100bb", "BB Call vs BTN Open", kHunlSrpOopBbCall, false},
      {"6-Max 100bb", "BB 3-Bet vs BTN", k6Max3bpOopBb, false},
      {"6-Max 100bb", "BTN Call vs BB 3-Bet", k6Max3bpIpBtn, false},
      {"6-Max 100bb", "CO Open (27%)", k6MaxSrpIpCo, false},
      {"6-Max 100bb", "BB Call vs CO Open", k6MaxSrpOopBb, false},
      {"6-Max 100bb", "BB 4-Bet Range", k6Max4bpOop, false},
      {"6-Max 100bb", "BTN Call 4-Bet", k6Max4bpIp, false},
      // PLO4 individual presets
      {"PLO4 100bb", "BTN Open (Tight-Balanced)", "AA, KK, QQ, JJ, KQJT, QJT9, AK**$ds, A**$ds", true},
      {"PLO4 100bb", "BB Defend vs BTN", "AA, KK, QQ, JJ, TT, KQJT$ds, QJT9$ds, JT98$ds, A**$ds", true},
      {"PLO4 100bb", "BB 3-Bet vs BTN", "AA, KK, QQ, KQJT$ds, A**$ds", true},
      {"PLO4 100bb", "BTN Call vs 3-Bet", "AA, KK, JJ, QJT9, AK**, A**$ds", true},
      {"PLO4 100bb", "4-Bet Polarized", "AA, KK$ds, KQJT$ds", true},
  };
}

QString RangePresetLibrary::customFilePath() {
  QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
  QDir().mkpath(dir);
  return dir + "/custom_ranges.json";
}

void RangePresetLibrary::loadCustomFromDisk() {
  QFile f(customFilePath());
  if (!f.open(QIODevice::ReadOnly)) return;
  QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
  if (!doc.isArray()) return;
  for (const auto& val : doc.array()) {
    QJsonObject obj = val.toObject();
    QString name = obj.value("name").toString().trimmed();
    QString rng = obj.value("range").toString().trimmed();
    bool plo = obj.value("is_plo4").toBool(false);
    if (!name.isEmpty() && !rng.isEmpty()) {
      individuals_.push_back({"Custom", name, rng, plo});
    }
  }
}

void RangePresetLibrary::persistCustomToDisk() const {
  QJsonArray arr;
  for (const auto& p : individuals_) {
    if (p.category != "Custom") continue;
    QJsonObject obj;
    obj["name"] = p.name;
    obj["range"] = p.range_str;
    obj["is_plo4"] = p.is_plo4;
    arr.append(obj);
  }
  QFile f(customFilePath());
  if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
  }
}

void RangePresetLibrary::saveCustomRange(const QString& name, const QString& range_str,
                                         bool is_plo4) {
  QString clean_name = name.trimmed();
  if (clean_name.isEmpty() || range_str.trimmed().isEmpty()) return;
  for (auto& p : individuals_) {
    if (p.category == "Custom" && p.name == clean_name && p.is_plo4 == is_plo4) {
      p.range_str = range_str;
      persistCustomToDisk();
      return;
    }
  }
  individuals_.push_back({"Custom", clean_name, range_str, is_plo4});
  persistCustomToDisk();
}

QVariantList RangePresetLibrary::spotPresetsForGame(bool is_plo4) const {
  QVariantList out;
  for (const auto& s : spots_) {
    if (s.is_plo4 != is_plo4) continue;
    QVariantMap m;
    m["id"] = s.id;
    m["category"] = s.category;
    m["name"] = s.name;
    m["oopLabel"] = s.oop_label;
    m["ipLabel"] = s.ip_label;
    out.push_back(m);
  }
  return out;
}

QVariantList RangePresetLibrary::individualPresetsForGame(bool is_plo4) const {
  QVariantList out;
  for (const auto& p : individuals_) {
    if (p.is_plo4 != is_plo4) continue;
    QVariantMap m;
    m["category"] = p.category;
    m["name"] = p.name;
    m["range"] = p.range_str;
    out.push_back(m);
  }
  return out;
}

const SpotRangePreset* RangePresetLibrary::findSpotPreset(const QString& id) const {
  for (const auto& s : spots_) {
    if (s.id == id) return &s;
  }
  return nullptr;
}

}  // namespace studio
