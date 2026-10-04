# Contribution workflow

1. Read the scope contract, `AGENTS.md`, and milestone status. Inspect `git status` before editing.
2. Choose the smallest working vertical slice at the current milestone. Review interfaces and
   dependency/licensing effects before changing them.
3. Use C++20, PascalCase types, camelCase functions/variables, lowercase kebab-case source names,
   and module namespaces. Keep platform/graphics types out of gameplay interfaces.
4. Run `scripts\build.cmd windows-debug` and relevant Release checks. Run
   `python scripts/check-format.py` with clang-format 20.1.8 available. Warnings are errors for
   project targets; do not silence new warnings or weaken tests to make a build pass.
5. Review the diff, update current docs, and report exact tested facts and manual checks.

Commits are made only when requested. Do not stage scope documents or unrelated files as part
of an implementation commit without checking ownership/intention. Keep build outputs out of Git.
No protected-interface, serialization, networking or dependency change is exempt from review.
