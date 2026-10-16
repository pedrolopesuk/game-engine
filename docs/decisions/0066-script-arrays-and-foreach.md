# 0066 - Script arrays and ForEach

Status: Proposed - needs human review

## Context

Visual script values were scalars only (bool, int, float, vec3, string, entity). Lists of
items (inventory slots, server rows, scoreboard entries) need a graph-level array, as in
Blueprints. ADR 0063 part 14 (ListView) depends on it.

## Decision

- `script::Value` gains an `ArrayHandle` alternative: an ordered list of values with value
  semantics. Every array operation returns a new array, so copies never alias. A null handle is
  empty. Elements keep one type; a mixed Set or Add is a run-time error.
- `Type::Array` is the pin and variable type. `Type::Any` is used only by native signatures to
  accept any element type; the compiler skips the type check for it and the run-time store checks
  the result against the variable.
- Built-in natives, registered by every `script::Bindings`: `Array.Length`, `Array.Get`,
  `Array.Set`, `Array.Add`, `Array.Remove`, `Array.Clear`. Set, Add, Remove and Clear return the
  new array, stored back through the Call node's result variable. An out-of-range index fails the
  instance with a message naming the index.
- `Op::ForEach`: argument 0 is the array. Exec pin `Body` runs once per element with the element
  in the variable named by the node's `result` and the index in the optional int variable named
  by `name`. Exec pin `Completed` runs afterwards. The array is copied before the loop, so the body
  cannot change the walk. `Delay` is a compile error inside a body, because it would resume after
  the loop.
- `.fpsgraph` version 3 (identity migration from 2). Arrays serialize as `array <n>` followed by
  `<type> "<encoded value>"` per element, recursively. Version 4 is still rejected.

## Consequences

- Graph text grows for array variables. The format is still line-based and stable on round trip.
- Native signatures with `Any` do not fully type-check at compile time; mismatches are caught at
  run time with a message.
- Maps, sets and typed array pins are not included. Adding them needs another decision.

## Verification

- `script-tests`: natives in a running graph (length before and after mutation, add, get, remove),
  ForEach body order and Completed, an out-of-range Get failure, a mixed-type Add failure, a
  Delay-in-body compile error, nested array round trip, stable text, display form.
- Debug CTest 57/57, Release CTest and `--gpu-tests` green (see status.md).

## Limits

- No editor palette entries yet: the graph editor needs to list the array natives and ForEach
  (the node pins for ForEach are authored with the node).
- No array-valued event payloads or array literals in the editor.

## Pending human verification

- Build a ForEach in the visual script editor, wire Body and Completed, run in editor Play.
