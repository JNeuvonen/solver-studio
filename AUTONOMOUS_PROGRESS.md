# Solver Studio — Autonomous Progress Ledger

## Current Product State
- **Engine (`/home/jneuv/code/solver-engine`):** C++23 + CUDA 13.0 (`sm_120` RTX 5070 Ti) engine linked directly in-process via `libsolver_engine.a`.
- **Application (`/home/jneuv/code/solver-studio`):** Commercial-grade native C++23 + Qt 6.4.2 Quick/QML desktop workstation with two fully functional, tightly integrated workspaces:
  1. **Solver Workspace (`Spot Setup` & `Solution Explorer`):**
     - Launches directly into a ready-to-solve **PLO4 · BTN vs BB · 100bb SRP Flop** (`Pot 6.5 bb`, `Eff. Stack 96.5 bb`, `SPR 14.85`, `Rake 5% / 3bb cap`, `Ks Jd 7c`) with 1-click GPU solving.
     - Game format (`PLO4` / `NLHE`) is chosen at tree creation and locked thereafter (`+ New Tree`).
     - Poker-native **PLO4 Range Composition Bars** (`Double-Suited`, `Paired Hands`, `Aces (AAxx)`, `Connected Rundowns`, `All-Broadway`) + PLO4 range presets; **NLHE GPU 13×13 Range Previews** with crisp `AA`–`22` labels + drag-to-paint **Range Selector** dialog (with PioSOLVER `hu100_pio_v1` HUNL 3BP/SRP presets & persistent custom range saving).
     - All-streets **`OOP BETS | IP BETS | RAISES`** sizing table with arbitrary custom `%` chips and progressive disclosure **`Advanced ▸`** settings.
     - **Solution Explorer:** Classic GPU 13×13 NLHE Matrix (`Strategy | Weight-Scaled | EV`), PLO4 Hand-Category Strategy Bars with **Flop/Turn Draw Filter Pills** (`Nut FD`, `Non-Nut FD`, `Wrap / OESD`, `No Draw`) and **River Blocker Filter Pills**, **4×13 Runout Card Drill-Down** (`+ Deal Turn` / `+ Deal River`), **1-Click River Node-Locking**, **"Why?" 1-Card Neighbor Diff**, and virtualized searchable combo table.
     - Honest metrics: displays exact exploitability and per-combo EVs where computed by the engine, and `—` / iteration count where Depth-2 Flop/Turn solvers do not export per-combo EVs.
  2. **Hands Workspace (`HandsView.qml`):**
     - Streaming C++23 PokerStars/GGPoker PLO4 & NLHE hand history parser (`src/analytics/hand_history.cpp`) loaded with realistic PLO4 & NLHE fixtures (`fixtures/sample_hands.txt`).
     - Session summary KPIs, hand list, action-by-action street replayer, honest match-quality classification (`Approximate (Formation Preset)`), and 1-click **`Solve Flop / Turn / River in Solver →`** bridge.

## Completed Improvements
- **Iteration 1:** Calibrated `#111318` / `#191C22` / `#20242C` design system (`DESIGN.md`), removed nonfunctional stub nav items, defaulted to 1-click PLO4 BTN vs BB 100bb SRP, added PLO4 range composition bars, River GPU Node-Locking, and "Why?" 1-card neighbor diff. Fixed raked-game negative exploitability and `std::move(snap)` use-after-move bug.
- **Iteration 2:** Added Flop/Turn Draw classification & filter pills (`Nut FD`, `Non-Nut FD`, `Wrap / OESD`, `No Draw`) and 4×13 Runout Card Drill-Down (`+ Deal Turn` / `+ Deal River`).
- **Iteration 3:** Fixed Selected Hand Inspector action pill overlap on dynamic models, fixed fractional Pot/Stack formatting (`6.5` / `96.5`), replaced misleading `0.0` EVs on Depth-2 Flop with honest `—`, and fixed `Hands` header title.
- **Iteration 4:** Built real C++23 hand-history parser, `HandHistoryModel`, `HandsView.qml` replayer, and 1-click `openHistoricalHandInSolver()` bridge.
- **Iteration 5:** Added `ctest` automated C++ test suite (`tests/test_studio.cpp` — 5/5 tests passing in `0.76s`) and repeatable graphical QA capture scripts at `1920×1080` and `2560×1440`.

## Actual Test Results
- **Build:** `0` compiler warnings (`-O3 -march=native -Wall -Wextra -Wpedantic`), `0` QML runtime warnings.
- **`ctest` (`test_studio`):** `100% passed` (`5/5` slots in `0.76s`: RangeEditor mixed weights, HandHistory parser, duplicate card & invalid range safety, real NLHE River solve + exploitability verification, historical hand-to-solver bridge).
- **Live GPU Benchmarks (RTX 5070 Ti):**
  - PLO4 3BP River (`28,532` active combos): `362 ms`
  - PLO4 Depth-2 Flop SRP (`32,221` active combos, 120 iters): `4,630 ms`
  - NLHE 3BP River (`721` active combos): `63 ms`

## Screenshot Locations (Visually Verified)
- `/tmp/solver_studio_qa/setup_plo4_1920x1080.png` & `setup_plo4_2560x1440.png`
- `/tmp/solver_studio_qa/explorer_plo4_1920x1080.png`
- `/tmp/solver_studio_qa/explorer_plo4_flop_fixed_1920x1080.png`
- `/tmp/solver_studio_qa/explorer_nlhe_1920x1080.png`
- `/tmp/solver_studio_qa/hands_1920x1080.png`

## Known Limitations & Next Highest-Priority Tasks
1. **Engine per-combo EVs & Turn/Flop Node-Locking:** Extend `CudaTurnSolver` and `CudaNlheFlopSolver` / `CudaPlo4Depth2FlopSolver` to export exact per-combo EVs and support Turn/Flop node-locking.
2. **File Import Dialog & SQLite Persistence:** Add native `FileDialog` in `HandsView.qml` to import user `.txt` hand history directories into a persistent SQLite database.
3. **Pre-Solved 1,755-Flop Library:** Build `.slvpack` generator CLI using `solver-engine` for O(1) exact session EV-loss grading.
