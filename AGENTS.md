# FPS Engine agent context

Read `fps_engine_scope_and_ai_implementation_contract.md` before planning or changing code.
It is authoritative. Then read `docs/agent/status.md` and relevant implementation files.

- Work in milestone order and small testable vertical slices. No fake/empty subsystem delivery.
- Inspect Git status; preserve user-authored files and unrelated changes. Never commit without a request.
- Build/test: `scripts\build.cmd windows-debug`; optimized check: `scripts\build.cmd windows-release`.
- Format: clang-format 20.1.8, then `python scripts/check-format.py`.
- C++20/MSVC, CMake/Ninja. Dependency commits belong in `cmake/Dependencies.cmake`, reviews in `LICENSES.md`.
- Keep library types behind engine boundaries; no AI provider/network dependency in runtime.
- Report build/tests, failure paths, limitations and exact manual steps. GPU checks need visual validation.
- Follow contract section 9.2; review protected interfaces/build/dependencies especially carefully.
