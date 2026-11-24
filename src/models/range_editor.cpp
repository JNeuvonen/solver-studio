#include "models/range_editor.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "solver_engine/cards.hpp"
#include "solver_engine/range_parser.hpp"

namespace studio {

RangeEditor::RangeEditor(QObject* parent) : QObject(parent) {
  weights_.fill(0.0f);
  recomputeSummary();
}

void RangeEditor::setBrushWeight(double w) {
  w = std::clamp(w, 0.0, 1.0);
  if (std::abs(brush_weight_ - w) < 1e-6) return;
  brush_weight_ = w;
  emit brushWeightChanged();
}

QString RangeEditor::handLabel(int row, int col) {
  static constexpr char kRanks[] = "AKQJT98765432";
  if (row == col) return QString(kRanks[row]) + QString(kRanks[col]);
  if (col > row) return QString(kRanks[row]) + QString(kRanks[col]) + "s";
  return QString(kRanks[col]) + QString(kRanks[row]) + "o";
}

double RangeEditor::combosForCell(int row, int col) noexcept {
  if (row == col) return 6.0;
  return (col > row) ? 4.0 : 12.0;
}

QVariantList RangeEditor::cellWeights() const {
  QVariantList out;
  out.reserve(169);
  for (float w : weights_) out.push_back(static_cast<double>(w));
  return out;
}

void RangeEditor::openFor(const QString& role, const QString& initialRange) {
  target_role_ = role;
  emit openedChanged();
  applyFromText(initialRange);
}

void RangeEditor::applyFromText(const QString& text) {
  std::vector<float> full_52 = solver::parse_nlhe_range(text.toStdString());
  std::array<double, 169> sum{};
  std::array<int, 169> cnt{};

  for (int c1 = 1; c1 < 52; ++c1) {
    for (int c0 = 0; c0 < c1; ++c0) {
      const int32_t idx = solver::colex2(c0, c1);
      const int r0 = 12 - solver::card_rank(static_cast<solver::Card>(c0));
      const int r1 = 12 - solver::card_rank(static_cast<solver::Card>(c1));
      const bool suited = (solver::card_suit(static_cast<solver::Card>(c0)) ==
                           solver::card_suit(static_cast<solver::Card>(c1)));
      const int hi = std::min(r0, r1);
      const int lo = std::max(r0, r1);
      const int row = suited ? hi : lo;
      const int col = suited ? lo : hi;
      const int cell = row * 13 + col;
      sum[static_cast<size_t>(cell)] += full_52[static_cast<size_t>(idx)];
      cnt[static_cast<size_t>(cell)] += 1;
    }
  }

  for (int i = 0; i < 169; ++i) {
    weights_[static_cast<size_t>(i)] =
        cnt[static_cast<size_t>(i)] > 0
            ? static_cast<float>(sum[static_cast<size_t>(i)] / cnt[static_cast<size_t>(i)])
            : 0.0f;
  }
  recomputeSummary();
}

void RangeEditor::setCellWeight(int row, int col, double weight) {
  if (row < 0 || row >= 13 || col < 0 || col >= 13) return;
  const float w = static_cast<float>(std::clamp(weight, 0.0, 1.0));
  const size_t idx = static_cast<size_t>(row * 13 + col);
  if (std::abs(weights_[idx] - w) < 1e-4f) return;
  weights_[idx] = w;
  recomputeSummary();
}

void RangeEditor::clearAll() {
  weights_.fill(0.0f);
  recomputeSummary();
}

void RangeEditor::selectAll() {
  weights_.fill(static_cast<float>(brush_weight_ > 0.0 ? brush_weight_ : 1.0));
  recomputeSummary();
}

void RangeEditor::invertWeights() {
  for (float& w : weights_) w = std::clamp(1.0f - w, 0.0f, 1.0f);
  recomputeSummary();
}

void RangeEditor::loadQuickRange(const QString& presetName) {
  if (presetName == "btn_open") {
    applyFromText("AA-22, AKs-A2s, KQs-K2s, QJs-Q5s, JTs-J7s, T9s-T7s, 98s-96s, 87s-86s, 76s-75s, 65s, 54s, AKo-A7o, A5o, KQo-K9o, QJo-Q9o, JTo-J9o, T9o");
  } else if (presetName == "co_open") {
    applyFromText("AA-22, AKs-A2s, KQs-K5s, QJs-Q7s, JTs-J8s, T9s-T8s, 98s-97s, 87s, 76s, 65s, 54s, AKo-A9o, KQo-KTo, QJo-QTo, JTo");
  } else if (presetName == "utg_open") {
    applyFromText("AA-55, AKs-A9s, A5s-A4s, KQs-KTs, QJs-QTs, JTs, T9s, 98s:0.5, 87s:0.5, AKo-AJo, KQo");
  } else if (presetName == "bb_vs_btn") {
    applyFromText("QQ-22, AQs-A2s, KQs-K2s, QJs-Q2s, JTs-J4s, T9s-T6s, 98s-96s, 87s-85s, 76s-74s, 65s-64s, 54s-53s, 43s, AQo-A5o, KQo-K7o, QJo-Q8o, JTo-J8o, T9o-T8o, 98o, 87o");
  } else if (presetName == "3bet_linear") {
    applyFromText("AA-88, AKs-ATs, A5s-A4s:0.5, KQs-KTs, QJs-QTs, JTs, T9s:0.5, AKo-AJo, KQo");
  } else if (presetName == "3bet_polar") {
    applyFromText("AA-JJ, AKs-AQs, A5s-A2s, KQs, K6s-K4s:0.5, 76s:0.5, 65s:0.5, 54s:0.5, AKo-AQo");
  }
}

void RangeEditor::recomputeSummary() {
  double combos = 0.0;
  std::ostringstream oss;
  bool first = true;

  for (int r = 0; r < 13; ++r) {
    for (int c = 0; c < 13; ++c) {
      const float w = weights_[static_cast<size_t>(r * 13 + c)];
      if (w <= 1e-4f) continue;
      combos += combosForCell(r, c) * static_cast<double>(w);
      if (!first) oss << ", ";
      first = false;
      oss << handLabel(r, c).toStdString();
      if (w < 0.995f) {
        oss << ":";
        oss.precision(2);
        oss << std::fixed << w;
      }
    }
  }

  total_combos_ = combos;
  range_string_ = QString::fromStdString(oss.str());
  emit weightsChanged();
}

}  // namespace studio
