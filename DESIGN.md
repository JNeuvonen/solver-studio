# Solver Studio — Design System & Interaction Principles

## Visual Philosophy
Solver Studio is a **native, commercial-grade quantitative poker research workstation** inspired by **Linear, TradingView, Zed, and GTO Wizard**.

Visual sophistication comes from **restraint, hierarchy, alignment, and craftsmanship** — never decorative shadows, gradients, nested borders, or generic admin-panel chrome.

## Color Tokens
- **Canvas Background:** `#111318` (deep calm neutral slate)
- **Navigation Rail:** `#0E1015`
- **Primary Surface:** `#191C22` (content regions without unnecessary borders)
- **Secondary / Interactive Surface:** `#20242C` (inputs, chips, hover states)
- **Hover / Active Surface:** `#272C36` / `#2E3442`
- **Hairline Border (sparingly):** `#2C3038`
- **Primary Text:** `#E8EAF0`
- **Secondary Text:** `#9299A8`
- **Muted / Meta Text:** `#676E7D`
- **Single Restrained Accent:** `#5B6EF5` (hover `#7283FF`)
- **Semantic Status:** Positive `#34C78A`, Warning `#E5A93B`, Danger `#E55365`, Info `#4BA3E3`

## Poker Action Palette (Consistent Across All Views)
- **Fold:** `#4E6E91` (cool slate-blue)
- **Check / Call:** `#3CA36B` (crisp balanced green)
- **Small Bet / Raise:** `#D97D54` (warm coral)
- **Medium Bet / Raise:** `#CC4B4B` (classic solver red)
- **Large / Pot Bet:** `#A6333F` (deep crimson)
- **All-In:** `#8F2654` (dark burgundy)

## 4-Color Poker Deck
- **Spades (♠):** `#E2E6EE`
- **Hearts (♥):** `#E85D75`
- **Diamonds (♦):** `#4DA6E8`
- **Clubs (♣):** `#3CC486`

## Typography & Spacing
- **UI Font:** Inter (fallback Ubuntu / Segoe UI), `12px–13px` body, `14px–16px` section headers, `20px–22px` primary KPIs.
- **Monospace (`JetBrains Mono`):** Strictly for card tokens, frequencies, EVs, pot/stack numbers, and diagnostic logs — always tabular aligned.
- **Spacing Grid:** 4px / 8px rhythm (`8px`, `12px`, `16px`, `20px`, `24px`).
- **Corner Radii:** Restrained `4px–8px` (no pill-overload or oversized 16px+ cards).

## Interaction Principles
1. **Poker-Native First:** Positions (`BTN`, `BB`), stacks (`100bb`), pots, cards, and ranges are represented visually. Raw syntax and advanced solver settings live behind progressive disclosure.
2. **Immediate First-Time Value:** Launch directly into a ready-to-solve **PLO4 BTN vs BB 100bb SRP** example spot (or switch to NLHE via New Tree), solvable in 1 click without consulting docs.
3. **Zero Empty Dashboards:** Navigation includes only active, functional workflows (`Solver`, `Hands` once built) — never stub/coming-soon pages.
4. **Solution as Focus:** Once a solve completes, the **Solution Explorer** puts the strategy, action frequencies, EV differences, and hand combinations front and center.
5. **Off-Thread & Contiguous Buffers:** All CFR/CUDA computation runs off the UI thread; 200k-combo datasets stay in contiguous native buffers rendered by custom GPU `QQuickItem`s or virtualized models.
