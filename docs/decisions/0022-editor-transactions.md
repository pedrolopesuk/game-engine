# ADR 0022: Unified editor transactions and history

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

Roadmap R2 issue #8 requires scoped/grouped editor transactions, bounded history, and one undo/redo
stack for scene and Blueprint edits. The editor currently has a scene-local full-document snapshot
stack and a separate Blueprint snapshot stack. Both documents can be open together, but keyboard and
toolbar history target whichever document has focus. Dirty state is independently derived by
comparison with each document's last-saved baseline, and document replacement already prompts
Save/Discard/Cancel.

## Decision

Use one editor-owned, bounded transaction history whose ordered entries contain typed document
snapshots for Scene and `.fpsobj` Blueprint documents. A scope captures each affected document once;
committing it records one atomic history entry, and cancelling or abandoning it restores captured
values. Sequential edits remain individually undoable unless explicitly grouped. Undo/redo swaps the
captured values with current document values, preserving both sides of the operation without
serializing history. History remains independent of save baselines and the existing dirty comparison
remains the source of truth. Clear history when replacing/opening a document set to prevent snapshots
from crossing document identities. Keep selection, play/runtime state, and saved baselines outside
transactions.

Retain value snapshots for the current small editor documents. Bound the shared stack to 128 committed
transactions, dropping the oldest; this intentionally favors correctness and compatibility over a
premature reflected-property delta format. The transaction API supports grouped changes touching both
documents, while this first vertical slice wires the existing scene and Blueprint edit paths into that
shared history.

## Alternatives considered

- **Keep independent per-document histories:** rejected because Ctrl+Z cannot traverse edits in the
  order the user made them across Scene and Blueprint documents.
- **Introduce reflected-property deltas now:** deferred; reflection is a new descriptor system and the
  current `.fps`/`.fpsobj` typed value models already provide reliable snapshots without serialization
  or migration changes.
- **History keyed to saved files or dirty flags:** rejected because undoing to a saved value must clear
  dirty state, and save/discard/cancel must remain document lifecycle decisions rather than history
  mutations.

## Consequences and remaining work

Scene transform, create/delete, rename, and hierarchy edits and Blueprint component/property edits
share one history timeline. Undo/redo across document kinds restores actual typed values while dirty
state continues to compare against the existing saved baselines. Save/Discard/Cancel behavior and all
existing serialized formats remain unchanged.

This first slice does not add a history panel, collaborative editing, multi-selection, graph/assets
transactions beyond the current Blueprint document, cross-file atomic persistence, reflected deltas,
or history across replacing/reopening documents. Native GUI validation remains required.

## Verification

Debug build and CTest passed **21/21**. Focused editor tests cover deterministic mixed Scene/Blueprint
undo/redo sequences, chronological cross-document traversal, saved-baseline dirty restoration,
two-document grouped scopes, abandoned-scope rollback, a 96-edit deterministic fuzz-style sequence,
and history bounds. Release, formatting, diff, and native GUI results are tracked in
`docs/agent/status.md`.

Human review is requested for snapshot-based grouped transactions, the 128-entry bound, and history
reset on document replacement.
