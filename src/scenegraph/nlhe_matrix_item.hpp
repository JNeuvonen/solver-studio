#pragma once

#include <QQuickItem>
#include <memory>

#include "core/solve_snapshot.hpp"

namespace studio {

// Custom GPU-accelerated 13x13 NLHE Hand Matrix (AA..22) rendered via QSGGeometryNode.
// Supports PioSOLVER-style Strategy bars, Weight-proportional height, and EV heatmap modes.
class NlheMatrixItem : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QObject* controller READ controller WRITE setController NOTIFY controllerChanged)
  Q_PROPERTY(int displayMode READ displayMode WRITE setDisplayMode NOTIFY displayModeChanged)
  Q_PROPERTY(int selectedRow READ selectedRow NOTIFY selectionChanged)
  Q_PROPERTY(int selectedCol READ selectedCol NOTIFY selectionChanged)
  Q_PROPERTY(int hoveredRow READ hoveredRow NOTIFY hoverChanged)
  Q_PROPERTY(int hoveredCol READ hoveredCol NOTIFY hoverChanged)

 public:
  // displayMode: 0 = Strategy (full height), 1 = Strategy (height scaled by range weight), 2 = EV Heatmap
  explicit NlheMatrixItem(QQuickItem* parent = nullptr);

  QObject* controller() const noexcept { return controller_; }
  void setController(QObject* ctrl);

  int displayMode() const noexcept { return display_mode_; }
  void setDisplayMode(int mode);

  int selectedRow() const noexcept { return selected_row_; }
  int selectedCol() const noexcept { return selected_col_; }
  int hoveredRow() const noexcept { return hovered_row_; }
  int hoveredCol() const noexcept { return hovered_col_; }

  void setNodeView(std::shared_ptr<const NodeViewData> view);

 signals:
  void controllerChanged();
  void displayModeChanged();
  void selectionChanged();
  void hoverChanged();

 protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void mousePressEvent(QMouseEvent* event) override;
  void hoverMoveEvent(QHoverEvent* event) override;
  void hoverLeaveEvent(QHoverEvent* event) override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

 private:
  bool hitTestCell(qreal x, qreal y, int& row_out, int& col_out) const;

  QObject* controller_ = nullptr;
  std::shared_ptr<const NodeViewData> view_;
  bool dirty_ = true;
  int display_mode_ = 0;
  int selected_row_ = -1;
  int selected_col_ = -1;
  int hovered_row_ = -1;
  int hovered_col_ = -1;
};

}  // namespace studio
