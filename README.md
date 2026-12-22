# `solver-studio`

Native **C++23 + Qt 6 Quick** desktop GTO Poker Studio & Trainer powered by [`solver-engine`](https://github.com/JNeuvonen/solver-engine) (CUDA GPU NLHE & PLO4).

## Features

- **Unified Tree & Range Explorer (`UnifiedExplorerView`):**
  - 2-tier tab bar for **NLHE (`100bb | 200bb | Compare 100 vs 200`)** and **PLO4 (`100bb`)**.
  - Instant stack-depth comparison (`Compare 100 vs 200`) across **Flop, Turn, and River** with stacked frequency bars, `Δ Agg` deltas, `Δ Heatmap [D]`, and GTO-Wizard-style suit-combo hover/lock cards.
  - Full **Monker / board syntax search** (`T`, `9x`, `Q9hh`, `JJ+`, `:tp`, `:op`, `:fd`, `:sd`, `:air`, boolean `, | & !`) with live subset frequency recalculation and matrix filtering.
- **Monker-Style Interactive Preflop Game Tree Explorer (`PreflopView`):**
  - Supports **NLHE Heads-Up** (`50bb Limp`, `100bb`, `200bb`), **NLHE 8-Max Multiway MTT** (`25bb BBA` with exact 3-street folded-player bunching), and **PLO4 Heads-Up**.
  - Interactive 8-max seat strip (`UTG → BB`), clickable action cards (`Fold / Limp / Raise / Call / 3B / AllIn`) with frequency `%` and child-seat routing, live action-history breadcrumb bar, and `Backspace` / `Root` navigation.
- **GTO Poker Trainer (`TrainerView`):**
  - **Real Poker** full-hand play (Preflop → Flop → Turn → River) at `100bb` & `200bb` NLHE and `100bb` PLO4, plus targeted **SRP / 3BP / 4BP** postflop and **Preflop-only** drills with live EV-loss (`bb/100`) scoring and SQLite hand-history tracking.
- **Interactive Postflop GPU Solver & Hand Replayer:**
  - Live progressive CUDA solving with mid-solve node-locking, PLO4 semantic composition bars, 4×13 runout drill-down, and "Why?" 1-card neighbor diff.

## Build

Requires **Qt 6 (Quick, QuickControls2, Sql)**, **CUDA Toolkit 12+**, **CMake**, **Ninja**, and [`solver-engine`](https://github.com/JNeuvonen/solver-engine) checked out as a sibling directory (`../solver-engine`).

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/solver_studio
```
