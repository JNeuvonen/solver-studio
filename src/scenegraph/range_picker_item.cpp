#include "scenegraph/range_picker_item.hpp"

#include <QHoverEvent>
#include <QMouseEvent>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>
#include <algorithm>
#include <vector>

#include "models/range_editor.hpp"

namespace studio {

namespace {

constexpr float kGap = 2.0f;

struct Quad {
  float x0, y0, x1, y1;
  uint8_t r, g, b, a;
};

}  // namespace

RangePickerItem::RangePickerItem(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
  setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
  setAcceptHoverEvents(true);
  setClip(true);
}

void RangePickerItem::setEditor(QObject* ed) {
  if (editor_ == ed) return;
  if (auto* old_ed = qobject_cast<RangeEditor*>(editor_)) {
    disconnect(old_ed, nullptr, this, nullptr);
  }
  editor_ = ed;
  if (auto* new_ed = qobject_cast<RangeEditor*>(editor_)) {
    connect(new_ed, &RangeEditor::weightsChanged, this, [this]() {
      dirty_ = true;
      update();
    });
  }
  dirty_ = true;
  emit editorChanged();
  update();
}

void RangePickerItem::setReadOnly(bool ro) {
  if (read_only_ == ro) return;
  read_only_ = ro;
  setAcceptedMouseButtons(ro ? Qt::NoButton : (Qt::LeftButton | Qt::RightButton));
  setAcceptHoverEvents(!ro);
  emit readOnlyChanged();
}

void RangePickerItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
  QQuickItem::geometryChange(newGeometry, oldGeometry);
  if (newGeometry.size() != oldGeometry.size()) {
    dirty_ = true;
    update();
  }
}

bool RangePickerItem::hitTest(qreal x, qreal y, int& row, int& col) const {
  const qreal w = width();
  const qreal h = height();
  if (w <= 1.0 || h <= 1.0 || x < 0 || y < 0 || x >= w || y >= h) return false;
  col = std::clamp(static_cast<int>((x / w) * 13.0), 0, 12);
  row = std::clamp(static_cast<int>((y / h) * 13.0), 0, 12);
  return true;
}

void RangePickerItem::paintAt(qreal x, qreal y) {
  auto* ed = qobject_cast<RangeEditor*>(editor_);
  if (!ed) return;
  int r = -1, c = -1;
  if (!hitTest(x, y, r, c)) return;
  ed->setCellWeight(r, c, drag_weight_);
}

void RangePickerItem::mousePressEvent(QMouseEvent* event) {
  auto* ed = qobject_cast<RangeEditor*>(editor_);
  if (!ed) return;
  int r = -1, c = -1;
  if (!hitTest(event->position().x(), event->position().y(), r, c)) return;

  dragging_ = true;
  if (event->button() == Qt::RightButton) {
    drag_weight_ = 0.0;
  } else {
    // Pio-style toggle: if cell already has the exact brush weight, clicking toggles it off.
    const float cur = ed->weights()[static_cast<size_t>(r * 13 + c)];
    const double bw = ed->brushWeight();
    drag_weight_ = (std::abs(cur - bw) < 0.01 && bw > 0.0) ? 0.0 : bw;
  }
  ed->setCellWeight(r, c, drag_weight_);
}

void RangePickerItem::mouseMoveEvent(QMouseEvent* event) {
  if (!dragging_) return;
  paintAt(event->position().x(), event->position().y());
}

void RangePickerItem::mouseReleaseEvent(QMouseEvent*) { dragging_ = false; }

void RangePickerItem::hoverMoveEvent(QHoverEvent* event) {
  int r = -1, c = -1;
  if (!hitTest(event->position().x(), event->position().y(), r, c)) return;
  if (r == hovered_row_ && c == hovered_col_) return;
  hovered_row_ = r;
  hovered_col_ = c;
  dirty_ = true;
  update();
}

void RangePickerItem::hoverLeaveEvent(QHoverEvent*) {
  hovered_row_ = -1;
  hovered_col_ = -1;
  dirty_ = true;
  update();
}

QSGNode* RangePickerItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
  auto* node = static_cast<QSGGeometryNode*>(oldNode);
  if (!node) {
    node = new QSGGeometryNode();
    auto* geom = new QSGGeometry(
        QSGGeometry::defaultAttributes_ColoredPoint2D(), 0, 0, QSGGeometry::UnsignedIntType);
    geom->setDrawingMode(QSGGeometry::DrawTriangles);
    node->setGeometry(geom);
    node->setFlag(QSGNode::OwnsGeometry);
    auto* mat = new QSGVertexColorMaterial();
    node->setMaterial(mat);
    node->setFlag(QSGNode::OwnsMaterial);
  }

  if (!dirty_) return node;
  dirty_ = false;

  const float w = static_cast<float>(width());
  const float h = static_cast<float>(height());
  const float cw = w / 13.0f;
  const float ch = h / 13.0f;

  auto* ed = qobject_cast<RangeEditor*>(editor_);

  std::vector<Quad> quads;
  quads.reserve(169 * 3);

  for (int r = 0; r < 13; ++r) {
    const float y0 = r * ch + kGap * 0.5f;
    const float y1 = (r + 1) * ch - kGap * 0.5f;
    for (int c = 0; c < 13; ++c) {
      const float x0 = c * cw + kGap * 0.5f;
      const float x1 = (c + 1) * cw - kGap * 0.5f;

      if (r == hovered_row_ && c == hovered_col_) {
        quads.push_back({x0 - 1.0f, y0 - 1.0f, x1 + 1.0f, y1 + 1.0f, 180, 195, 220, 180});
      }

      // Clean tonal cell base: slightly brighter diagonal for pocket pairs
      if (r == c) {
        quads.push_back({x0, y0, x1, y1, 26, 32, 46, 255});
      } else if (c > r) {
        quads.push_back({x0, y0, x1, y1, 20, 25, 36, 255});
      } else {
        quads.push_back({x0, y0, x1, y1, 16, 20, 29, 255});
      }

      if (!ed) continue;
      const float wt = ed->weights()[static_cast<size_t>(r * 13 + c)];
      if (wt <= 1e-4f) continue;

      // Crisp proportional bottom-up fill with clear visual distinction for pairs / suited / offsuit
      const float fill_h = (y1 - y0) * std::clamp(wt, 0.0f, 1.0f);
      const float fy0 = y1 - fill_h;
      const uint8_t cr = (r == c) ? 99 : (c > r ? 56 : 71);
      const uint8_t cg = (r == c) ? 102 : (c > r ? 152 : 124);
      const uint8_t cb = (r == c) ? 241 : (c > r ? 228 : 196);
      quads.push_back({x0, fy0, x1, y1, cr, cg, cb, 225});
    }
  }

  auto* geom = node->geometry();
  const int qn = static_cast<int>(quads.size());
  geom->allocate(qn * 4, qn * 6);
  auto* verts = geom->vertexDataAsColoredPoint2D();
  auto* idx = geom->indexDataAsUInt();

  for (int i = 0; i < qn; ++i) {
    const auto& q = quads[static_cast<size_t>(i)];
    const int vb = i * 4;
    verts[vb + 0].set(q.x0, q.y0, q.r, q.g, q.b, q.a);
    verts[vb + 1].set(q.x1, q.y0, q.r, q.g, q.b, q.a);
    verts[vb + 2].set(q.x1, q.y1, q.r, q.g, q.b, q.a);
    verts[vb + 3].set(q.x0, q.y1, q.r, q.g, q.b, q.a);

    const int ib = i * 6;
    idx[ib + 0] = static_cast<quint32>(vb + 0);
    idx[ib + 1] = static_cast<quint32>(vb + 1);
    idx[ib + 2] = static_cast<quint32>(vb + 2);
    idx[ib + 3] = static_cast<quint32>(vb + 0);
    idx[ib + 4] = static_cast<quint32>(vb + 2);
    idx[ib + 5] = static_cast<quint32>(vb + 3);
  }

  node->markDirty(QSGNode::DirtyGeometry);
  return node;
}

}  // namespace studio
