#pragma once

#include <QString>
#include <QVariantList>
#include <vector>

namespace studio {

struct IndividualRangePreset {
  QString category;   // e.g. "HUNL 100bb", "6-Max 100bb", "Custom"
  QString name;       // e.g. "BB 3-Bet vs BTN (Pio v1)"
  QString range_str;
  bool is_plo4 = false;
};

struct SpotRangePreset {
  QString id;
  QString category;   // e.g. "HUNL 100bb", "6-Max 100bb", "PLO4 100bb"
  QString name;       // e.g. "HUNL 100bb · 3BP (BB vs BTN, Pio v1)"
  bool is_plo4 = false;
  QString oop_label;
  QString ip_label;
  QString oop_range;
  QString ip_range;
  double pot = 20.0;
  double stack = 90.0;
  QString board_river;
};

class RangePresetLibrary {
 public:
  RangePresetLibrary();

  QVariantList spotPresetsForGame(bool is_plo4) const;
  QVariantList individualPresetsForGame(bool is_plo4) const;

  const SpotRangePreset* findSpotPreset(const QString& id) const;
  void saveCustomRange(const QString& name, const QString& range_str, bool is_plo4);

 private:
  void loadBuiltins();
  void loadCustomFromDisk();
  void persistCustomToDisk() const;
  static QString customFilePath();

  std::vector<SpotRangePreset> spots_;
  std::vector<IndividualRangePreset> individuals_;
};

}  // namespace studio
