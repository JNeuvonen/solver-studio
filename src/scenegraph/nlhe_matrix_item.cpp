#include "scenegraph/nlhe_matrix_item.hpp"

#include <QHoverEvent>
#include <QMouseEvent>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>
#include <algorithm>
#include <cmath>
#include <vector>

#include "models/studio_controller.hpp"

namespace studio {

namespace {

constexpr float kGap = 2.0f;

struct Quad {
  float x0, y0, x1, y1;
  uint8_t r, g, b, a;
};

}  // namespace

NlheMatrixItem::NlheMatrixItem(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
  setAcceptedMouseButtons(Qt::LeftButton);
  setAcceptHoverEvents(true);
  setClip(true);
}

void NlheMatrixItem::setController(QObject* ctrl) {
  if (controller_ == ctrl) return;
  if (auto* old_ctrl = qobject_cast<StudioController*>(controller_)) {
    disconnect(old_ctrl, nullptr, this, nullptr);
  }
  controller_ = ctrl;
  if (auto* new_ctrl = qobject_cast<StudioController*>(controller_)) {
    connect(new_ctrl, &StudioController::nodeViewChanged, this, [this, new_ctrl]() {
      setNodeView(new_ctrl->currentNodeView());
    });
    connect(new_ctrl, &StudioController::filterStateChanged, this, [this, new_ctrl]() {
      selected_row_ = new_ctrl->selectedNlheRow();
      selected_col_ = new_ctrl->selectedNlheCol();
      dirty_ = true;
      emit selectionChanged();
      update();
    });
    setNodeView(new_ctrl->currentNodeView());
  }
  emit controllerChanged();
}

void NlheMatrixItem::setDisplayMode(int mode) {
  if (display_mode_ == mode) return;
  display_mode_ = mode;
  dirty_ = true;
  emit displayModeChanged();
  update();
}

void NlheMatrixItem::setNodeView(std::shared_ptr<const NodeViewData> view) {
  view_ = std::move(view);
  dirty_ = true;
  update();
}

void NlheMatrixItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
  QQuickItem::geometryChange(newGeometry, oldGeometry);
  if (newGeometry.size() != oldGeometry.size()) {
    dirty_ = true;
    update();
  }
}

bool NlheMatrixItem::hitTestCell(qreal x, qreal y, int& row_out, int& col_out) const {
  const qreal w = width();
  const qreal h = height();
  if (w <= 1.0 || h <= 1.0 || x < 0 || y < 0 || x >= w || y >= h) return false;
  col_out = std::clamp(static_cast<int>((x / w) * 13.0), 0, 12);
  row_out = std::clamp(static_cast<int>((y / h) * 13.0), 0, 12);
  return true;
}

void NlheMatrixItem::mousePressEvent(QMouseEvent* event) {
  int r = -1, c = -1;
  if (!hitTestCell(event->position().x(), event->position().y(), r, c)) return;
  if (auto* ctrl = qobject_cast<StudioController*>(controller_)) {
    if (selected_row_ == r && selected_col_ == c) {
      ctrl->selectNlheCell(-1, -1);
    } else {
      ctrl->selectNlheCell(r, c);
    }
  }
}

void NlheMatrixItem::hoverMoveEvent(QHoverEvent* event) {
  int r = -1, c = -1;
  if (!hitTestCell(event->position().x(), event->position().y(), r, c)) return;
  if (r == hovered_row_ && c == hovered_col_) return;
  hovered_row_ = r;
  hovered_col_ = c;
  dirty_ = true;
  emit hoverChanged();
  update();
  if (auto* ctrl = qobject_cast<StudioController*>(controller_)) {
    ctrl->setHoveredNlheCell(r, c);
  }
}

void NlheMatrixItem::hoverLeaveEvent(QHoverEvent*) {
  hovered_row_ = -1;
  hovered_col_ = -1;
  dirty_ = true;
  emit hoverChanged();
  update();
  if (auto* ctrl = qobject_cast<StudioController*>(controller_)) {
    ctrl->setHoveredNlheCell(-1, -1);
  }
}

QSGNode* NlheMatrixItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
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

  std::vector<Quad> quads;
  quads.reserve(169 * 6);

  const float ev_span = view_ ? std::max(1e-3f, view_->max_ev - view_->min_ev) : 100.0f;

  for (int r = 0; r < 13; ++r) {
    const float y0 = r * ch + kGap * 0.5f;
    const float y1 = (r + 1) * ch - kGap * 0.5f;
    for (int c = 0; c < 13; ++c) {
      const float x0 = c * cw + kGap * 0.5f;
      const float x1 = (c + 1) * cw - kGap * 0.5f;
      const bool is_sel = (r == selected_row_ && c == selected_col_);
      const bool is_hov = (r == hovered_row_ && c == hovered_col_);

      if (is_sel) {
        quads.push_back({x0 - 1.5f, y0 - 1.5f, x1 + 1.5f, y1 + 1.5f, 255, 255, 255, 235});
      } else if (is_hov) {
        quads.push_back({x0 - 1.0f, y0 - 1.0f, x1 + 1.0f, y1 + 1.0f, 180, 195, 220, 190});
      }

      // Empty cell base (subtle dark slate)
      quads.push_back({x0, y0, x1, y1, 22, 26, 35, 255});

      if (!view_) continue;
      const auto& cell = view_->nlhe_grid[static_cast<size_t>(r)][static_cast<size_t>(c)];
      if (cell.combo_count <= 0 || cell.reach_sum <= 1e-6) continue;

      const float weight_ratio = std::clamp(
          static_cast<float>(cell.reach_sum / std::max(1.0, cell.max_possible_combos)), 0.08f,
          1.0f);
      const float bar_h = (display_mode_ == 1) ? (y1 - y0) * weight_ratio : (y1 - y0);
      const float by0 = y1 - bar_h;

      if (display_mode_ == 2) {
        // EV Heatmap: deep slate -> teal -> bright emerald
        const float t = std::clamp((cell.avg_ev - view_->min_ev) / ev_span, 0.0f, 1.0f);
        uint8_t cr = static_cast<uint8_t>(28 + (1.0f - t) * 40);
        uint8_t cg = static_cast<uint8_t>(55 + t * 155);
        uint8_t cb = static_cast<uint8_t>(75 + t * 65);
        quads.push_back({x0, by0, x1, y1, cr, cg, cb, 240});
      } else {
        // Classic PioSOLVER / GTO Wizard left-to-right stacked action colors
        float cur_x = x0;
        const float inner_w = x1 - x0;
        for (int a = 0; a < view_->num_actions && a < static_cast<int>(view_->actions.size());
             ++a) {
          const float f = cell.action_freq[static_cast<size_t>(a)];
          if (f <= 1e-4f) continue;
          const float seg_w = inner_w * f;
          const auto& rgb = view_->actions[static_cast<size_t>(a)].rgb;
          quads.push_back({cur_x, by0, cur_x + seg_w, y1, rgb[0], rgb[1], rgb[2], 235});
          cur_x += seg_w;
        }
      }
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
