# Solver Studio — Autonomous Progress Ledger

## Current Product State
- **Engine (`/home/jneuv/code/solver-engine`):** Complete C++23 + CUDA 13.0 (`sm_120` RTX 5070 Ti) engine supporting exact NLHE/PLO4 River, exact Turn + 48 Rivers, exact 3-street NLHE Flop, and Depth-2 PLO4 Flop + Canonical Turns, plus semantic query engine, PPT/Monker & NLHE range parsers, and GPU node-locking (River).
- **Application (`/home/jneuv/code/solver-studio`):** Native C++23 + Qt 6.4.2 Quick/QML desktop app linked directly in-process against `libsolver_engine.a`, with GPU-accelerated `NlheMatrixItem` and `RangePickerItem`, off-thread `SolverWorker`, virtualized `ComboTableModel`, and `RangePresetLibrary` (including PioSOLVER `hu100_pio_v1` ranges).

## Outstanding Deficiencies (Prioritized)
1. **Default Launch & PLO4-First Experience:** Currently launches to a modal-like Game Launcher instead of a ready-to-solve **PLO4 BTN vs BB 100bb SRP Flop** spot (with 1-click Solve and easy New Tree / NLHE switching). Also has nonfunctional placeholder nav destinations (`Library`, `Research`, `Trainer`) which violate the *"no empty dashboards"* principle.
2. **Design System Calibration:** Current palette (`#090B10` / `#10141D` / `14px` radii) is slightly too dark/rounded vs. the refined `#111318` / `#191C22` / `#20242C` / `4–8px` radius scientific restraint target.
3. **PLO4 Explorer Depth:** Needs:
   - True **PLO4 Draw + Made Hand** filtering (on Flop/Turn, flush draws & wraps matter enormously!),
   - **GPU Equity-vs-EV Strategy Cloud** toggleable as a secondary analytical lens inside the PLO4 Explorer (for serious Omaha pros),
   - **1-Click Node-Locking** directly inside the Solution Explorer (for River spots supported by `CudaRiverSolver`/`CpuRiverSolver`),
   - **"Why?" 1-Card Neighbor Diff** inspector in the Explorer (showing exact blocker/card-removal drivers on River).
4. **Multi-Street Navigation & Runout Inspection:** Turn/Flop solves currently browse only the starting street's action nodes; need clean **Turn/River subgame drill-down** and **4×13 Runout Card selector** where supported by `solver-engine`.
5. **Historical Hand Workflow (Secondary Deliverable):** Build real C++23 hand history parser (GGPoker / PokerStars PLO4 & NLHE fixtures) + local SQLite hand store + **Hands** workspace with session list, action-by-action hand replayer, canonical spot conversion, and 1-click **"Open in Solver"**!
6. **Automated Test Suite & Graphical QA Harness:** Add `ctest` C++ unit/integration tests (range parser/editor, tree estimation, hand history parser, solver worker roundtrip, duplicate card prevention) + repeatable 1920×1080 & 2560×1440 screenshot verification scripts.

## Completed Improvements
- Initial baseline repository setup, `DESIGN.md`, `AUTONOMOUS_PROGRESS.md`, and reusable build/capture scripts.

## Architectural Decisions
- **Direct In-Process Link (`libsolver_engine.a` + `CUDA::cudart`):** Eliminates IPC serialization overhead for 200k-combo PLO4 snapshots while keeping `solver-studio` builds under 4 seconds.
- **Immutable `std::shared_ptr<const SolveSnapshot>`:** Guarantees lock-free UI rendering while `SolverWorker` runs CUDA/CPU DCFR on a dedicated `QThread`.
- **Graphical QA on Native `DISPLAY=:1` via `QQuickWindow::grabWindow()` + `Qt6::Test`:** Tests real GPU-accelerated Qt Scene Graph rendering at exact `1920×1080` and `2560×1440` resolutions without installing privileged system packages.

## Actual Test Results
- Baseline build: 0 warnings (`-O3 -march=native -Wall -Wextra -Wpedantic`).
- Automated test suite: pending Iteration 1/5 setup.

## Screenshot Locations
- Verification screenshots will be stored under `/tmp/solver_studio_qa/`.

## Next Highest-Priority Task
- **Iteration 1:** Calibrate the `#111318` / `#191C22` / `#20242C` design system, remove nonfunctional stub nav items, default to a ready-to-solve **PLO4 BTN vs BB 100bb SRP** spot with 1-click solve, add **PLO4 Range Composition & Preset Picker**, and add **River GPU Node-Locking + "Why?" 1-Card Neighbor Diff** in the Solution Explorer.
