#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <array>

namespace studio {

// C++23 backend for the PioSOLVER-style 13x13 NLHE Range Selector popup.
// Maintains weights [0..1] for all 169 canonical hands, parses NLHE range strings,
// and serializes back to compact Pio syntax (with :weight suffixes for mixed hands).
class RangeEditor : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString targetRole READ targetRole NOTIFY openedChanged)
  Q_PROPERTY(double brushWeight READ brushWeight WRITE setBrushWeight NOTIFY brushWeightChanged)
  Q_PROPERTY(QString rangeString READ rangeString NOTIFY weightsChanged)
  Q_PROPERTY(double totalCombos READ totalCombos NOTIFY weightsChanged)
  Q_PROPERTY(double rangePercent READ rangePercent NOTIFY weightsChanged)
  Q_PROPERTY(QVariantList cellWeights READ cellWeights NOTIFY weightsChanged)

 public:
  explicit RangeEditor(QObject* parent = nullptr);

  QString targetRole() const { return target_role_; }
  double brushWeight() const noexcept { return brush_weight_; }
  void setBrushWeight(double w);

  QString rangeString() const { return range_string_; }
  double totalCombos() const noexcept { return total_combos_; }
  double rangePercent() const noexcept { return (total_combos_ / 1326.0) * 100.0; }
  QVariantList cellWeights() const;

  const std::array<float, 169>& weights() const noexcept { return weights_; }

  Q_INVOKABLE void openFor(const QString& role, const QString& initialRange);
  Q_INVOKABLE void applyFromText(const QString& text);
  Q_INVOKABLE void setCellWeight(int row, int col, double weight);
  Q_INVOKABLE void clearAll();
  Q_INVOKABLE void selectAll();
  Q_INVOKABLE void invertWeights();
  Q_INVOKABLE void loadQuickRange(const QString& presetName);

 signals:
  void openedChanged();
  void brushWeightChanged();
  void weightsChanged();

 private:
  void recomputeSummary();
  static QString handLabel(int row, int col);
  static double combosForCell(int row, int col) noexcept;

  QString target_role_ = "OOP";
  double brush_weight_ = 1.0;
  std::array<float, 169> weights_{};
  double total_combos_ = 0.0;
  QString range_string_;
};

}  // namespace studio
