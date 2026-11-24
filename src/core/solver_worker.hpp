#pragma once

#include <QObject>
#include <atomic>
#include <memory>

#include "core/solve_snapshot.hpp"

namespace studio {

class SolverWorker : public QObject {
  Q_OBJECT
 public:
  explicit SolverWorker(QObject* parent = nullptr);

  void requestCancel() noexcept { cancel_requested_.store(true, std::memory_order_relaxed); }

 public slots:
  void runSolve(const studio::SolveRequest& req);

 signals:
  void snapshotReady(std::shared_ptr<const studio::SolveSnapshot> snapshot);
  void solveFailed(const QString& error_message);

 private:
  std::atomic<bool> cancel_requested_{false};
  uint64_t generation_{0};
};

}  // namespace studio

Q_DECLARE_METATYPE(studio::SolveRequest)
Q_DECLARE_METATYPE(std::shared_ptr<const studio::SolveSnapshot>)
