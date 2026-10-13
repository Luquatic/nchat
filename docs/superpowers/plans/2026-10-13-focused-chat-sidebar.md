# Focused Chat Sidebar Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add identity-safe Vim sidebar navigation and shared fuzzy chat filtering through the existing `goto_chat` action.

**Architecture:** A pure `UiChatNavigation` state object and `UiChatFilter` ranker isolate candidate/filter behavior from ncurses. `UiModel` orchestrates input and commits through existing `GotoChat()`, while `UiListView` renders focus state without causing chat side effects.

**Tech Stack:** C++17, ncurses, existing `StrUtil`, CMake/CTest.

**Spec:** `docs/superpowers/specs/2026-10-13-focused-chat-sidebar-design.md`

## Global Constraints

- No new external dependency.
- Non-Vim mode retains the modal chat picker.
- Candidate movement must not change the active chat or trigger protocol operations.
- Candidate identity must survive chat reordering.
- Existing unrelated behavior and files remain untouched.
- Do not commit unless the user explicitly requests it.

## Review Focus

- Enter and send-message key collisions while sidebar focus is active.
- Candidate behavior when chats reorder or disappear asynchronously.
- Unicode query folding and malformed/empty result handling.
- Sidebar visibility and terminal resize while focused.
- Vim operator/Visual behavior after restoring main-pane `gg/G`.

---

### Task 1: Pure Chat Ranking And Navigation State

**Files:**
- Create: `src/uichatnavigation.h`
- Create: `tests/test008.cpp`
- Modify: `tests/CMakeLists.txt`

**Interfaces:**
- Produces: `UiChatListItem`, `UiChatFilter::Rank(items, query)`, and `UiChatNavigation` focus/query/candidate methods used by later tasks.

- [ ] Write failing `test008` cases for fuzzy inclusion, contiguous/boundary ranking, stable ties, Unicode folding, empty query/results, clamped movement, filter transitions, reorder retention, and candidate removal fallback.
- [ ] Configure `test008` and run it; expect compilation failure because `uichatnavigation.h` is absent.
- [ ] Implement the minimal header-only domain types and ranking/state behavior.
- [ ] Run `test008`; expect all cases to pass without warnings.

### Task 2: Modal Picker Reuses Shared Ranking

**Files:**
- Modify: `src/uichatlistdialog.h`
- Modify: `src/uichatlistdialog.cpp`
- Test: `tests/test008.cpp`

**Interfaces:**
- Consumes: `UiChatListItem` and `UiChatFilter::Rank` from Task 1.
- Produces: modal result ordering through the shared ranker while preserving caller base order for ties.

- [ ] Add a failing rank test covering alphabetical and recency base-order preservation for equal scores.
- [ ] Run `test008`; expect the new ordering assertion to fail.
- [ ] Move the shared item type out of the dialog and replace substring filtering with shared ranking.
- [ ] Run `test008` and build `nchat`; expect both to pass.

### Task 3: Model Input Routing And Safe Selection

**Files:**
- Modify: `src/uimodel.h`
- Modify: `src/uimodel.cpp`
- Test: `tests/test008.cpp`

**Interfaces:**
- Consumes: `UiChatNavigation` from Task 1 and existing `GotoChat()`.
- Produces: locked sidebar-focus/query/result getters for views and focused key routing in `UiModel::KeyHandler`.

- [ ] Add failing state tests for Escape layering, `q`, clear-filter, no-match selection, and hidden/reordered candidate reconciliation.
- [ ] Run `test008`; expect failures in missing transitions.
- [ ] Add `UiChatNavigation` ownership, live item construction, Vim `goto_chat` focus entry, focused key routing, and commit/cancel handling.
- [ ] Keep structural global keys available and cancel focus before hiding the list.
- [ ] Run `test008` and build `nchat`; expect both to pass.

### Task 4: Sidebar And Focus Rendering

**Files:**
- Modify: `src/uilistview.cpp`
- Modify: `src/uihelpview.cpp`
- Modify: `src/uiview.cpp`
- Modify as required: `src/uimodel.h`, `src/uimodel.cpp`

**Interfaces:**
- Consumes: read-only focus mode, query, ranked items, candidate identity, and active identity from Task 3.
- Produces: candidate/active rendering, inline query state, LIST/FILTER badge, and cursor suppression.

- [ ] Build `nchat` before rendering changes and manually confirm there is no focus indication, establishing the integration gap.
- [ ] Render the candidate with selected style, mark the active chat with `>`, render filter context and software caret, and show empty results.
- [ ] Add LIST/FILTER help badges and hide the compose cursor during sidebar focus.
- [ ] Build `nchat`; expect a warning-free build.
- [ ] Manually exercise focus, filter, cancel, and commit paths in ncurses.

### Task 5: Restore Main-Pane `gg/G`

**Files:**
- Modify: `src/uivimmotion.h`
- Modify: `src/uimodel.h`
- Modify: `src/uimodel.cpp`
- Test: `tests/test006.cpp`

**Interfaces:**
- Produces: compose-buffer first/last line motions with independent pending `g` prefix state.

- [ ] Add failing tests for first/last line targets, counts, and operator/Visual-compatible linewise metadata.
- [ ] Run `test006`; expect the new helper/API assertions to fail.
- [ ] Separate pending `g` from pending operators and route `gg/G` to compose motions outside sidebar focus.
- [ ] Run `test006`, `test007`, `test008`, and build `nchat`; expect all to pass.

### Task 6: Documentation And Full Verification

**Files:**
- Modify: `README.md`
- Modify: `src/main.cpp`
- Generate when possible: `src/nchat.1`

**Interfaces:**
- Consumes: final behavior from Tasks 1-5.

- [ ] Document `/` focus/filter behavior, sidebar keys, fuzzy ranking, and restored compose `gg/G`.
- [ ] Run `./make.sh doc`; if `help2man` is unavailable, leave generated content untouched and report the blocker.
- [ ] Run `./make.sh tests`; expect all CTest targets to pass.
- [ ] Run `git diff --check`; expect no output.
- [ ] Run `NCHAT_PREFIX=/usr/local ./make.sh install`; expect successful installation.
- [ ] Request one fresh whole-change code review and address Critical/Important findings through RED-GREEN tests.
