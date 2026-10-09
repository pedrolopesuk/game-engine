# FPS Engine agent context

Read `SPECIFICATION.md` before planning or changing code.
It is authoritative. Then read `docs/agent/HANDOFF.md` (current state, owner rules, known issues),
`docs/agent/status.md` and relevant implementation files.

Current roadmap state: M0–M3, M4.1–M4.6, M4-VS1 are complete; M4.7 Basic Bot Foundation is
implemented with Debug/Release tests passing; native manual verification remains pending; M4.8 Packaged Sandbox is next. M5 AI-Native
Development System follows M4. Follow `SPECIFICATION.md` §11. Do not start later M4 slices or M5
unless the task requests them.

- Work in milestone order and small testable vertical slices. No fake/empty subsystem delivery.
- Inspect Git status; preserve user-authored files and unrelated changes. Never commit without a request.
- Build/test: `scripts\build.cmd windows-debug`; optimized check: `scripts\build.cmd windows-release`.
- Format: clang-format 20.1.8, then `python scripts/check-format.py`.
- C++20/MSVC, CMake/Ninja. Dependency commits belong in `cmake/Dependencies.cmake`, reviews in `LICENSES.md`.
- Keep library types behind engine boundaries; no AI provider/network dependency in runtime.
- Report build/tests, failure paths, limitations and exact manual steps. GPU checks need visual validation.
- Follow contract section 9.2; review protected interfaces/build/dependencies especially carefully.
