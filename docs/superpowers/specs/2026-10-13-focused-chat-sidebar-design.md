# Focused Chat Sidebar Design

## Goal

Add a Vim-focused chat navigation context to nchat's persistent sidebar. Users enter it through the existing configurable `goto_chat` action (`/` by default), browse without changing the active chat, filter with a local fuzzy matcher, and commit a selection explicitly.

## Interaction

In Vim Normal mode, `goto_chat` shows the sidebar when necessary and focuses it in navigation mode. Non-Vim mode retains the existing modal chat picker.

Sidebar navigation supports:

- `j`, `k`, Up, and Down to move the candidate.
- `gg` and `G` to select the first and last visible chat.
- Enter or `l` to open the candidate and return to the main pane.
- `/` to enter inline filter input.
- Escape or `q` to return to the main pane without changing chats.
- `h` has no sidebar action.

Filter input supports printable characters and Backspace, Up/Down and `Ctrl-n`/`Ctrl-p` result movement, Enter to open, and Escape to preserve the query while returning to sidebar navigation. In filtered navigation, `/` resumes editing, `Ctrl-x` clears the query, Escape clears the query before a subsequent Escape leaves the sidebar, and `q` leaves immediately.

Main-pane `gg` and `G` return to compose-buffer motions. Tab and Shift-Tab retain direct chat switching outside sidebar focus.

## State And Ownership

`UiChatNavigation` is an ncurses-independent state object. It owns only focus mode, query text, and candidate chat identity. It accepts plain chat items and returns identities; it does not know about `UiModel`, views, protocols, or network operations.

`UiChatFilter` is a pure fuzzy-ranking function shared by sidebar navigation and the existing modal chat picker. Matching uses existing Unicode folding. Query characters must occur in order; contiguous, boundary-aligned, early, and tightly grouped matches rank higher. Equal scores preserve caller order. The implementation adds no dependency.

`UiModel` owns `UiChatNavigation`, routes context-sensitive input, builds current chat items, and calls existing `GotoChat()` only when a candidate is committed. Candidate movement must never trigger message fetches, status requests, or protocol current-chat notifications.

`UiListView` renders visible ranked items. The candidate uses the existing selected style. When it differs from the active chat, the active chat is marked with `>`. The unused top row displays list/filter context and a software filter caret. `UiHelpView` displays `LIST` or `FILTER`; `UiView` hides the compose cursor while sidebar focus is active.

## Dynamic Data

Candidate state is stored by `(profileId, chatId)`, never by raw index. Every operation reconciles against the live chat list. Reordering retains the same candidate. If the candidate disappears, selection falls back to the current chat when visible, then the first result. Empty lists and empty result sets remain cancellable and make movement/selection no-ops.

Hiding the sidebar cancels focus and filter state before layout recreation. Terminal resize preserves focus only while the sidebar remains renderable. Editing an existing message blocks sidebar entry, matching existing chat-switch restrictions.

## Compatibility

Non-Vim modal selection remains available and adopts the shared fuzzy ranking. Existing key configuration remains authoritative; no leader or generic focus framework is introduced. Global terminal events, quit, help, and list visibility remain available while sidebar focus owns other input.

## Verification

Pure tests cover fuzzy ranking, Unicode folding, stable ties, focus/filter transitions, boundary-clamped movement, reorder reconciliation, candidate removal, and empty results. Vim motion tests cover restored `gg/G` behavior. Integration is verified through focused builds, the complete CTest suite, manual ncurses interaction, installation, and `git diff --check`.
