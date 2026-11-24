#pragma once

#include <QQuickItem>

namespace studio {

// Interactive GPU-rendered 13x13 range matrix for the PioSOLVER-style Range Selector dialog.
// Supports smooth left-click-and-drag weight painting and right-click-and-drag erasing.
class RangePickerItem : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QObject* editor READ editor WRITE setEditor NOTIFY editorChanged)
  Q_PROPERTY(bool readOnly READ readOnly WRITE setReadOnly NOTIFY readOnlyChanged)

 public:
  explicit RangePickerItem(QQuickItem* parent = nullptr);

  QObject* editor() const noexcept { return editor_; }
  void setEditor(QObject* ed);

  bool readOnly() const noexcept { return read_only_; }
  void setReadOnly(bool ro);

 signals:
  void editorChanged();
  void readOnlyChanged();

 protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void hoverMoveEvent(QHoverEvent* event) override;
  void hoverLeaveEvent(QHoverEvent* event) override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

 private:
  bool hitTest(qreal x, qreal y, int& row, int& col) const;
  void paintAt(qreal x, qreal y);

  QObject* editor_ = nullptr;
  bool read_only_ = false;
  bool dirty_ = true;
  bool dragging_ = false;
  double drag_weight_ = 1.0;
  int hovered_row_ = -1;
  int hovered_col_ = -1;
};

}  // namespace studio
