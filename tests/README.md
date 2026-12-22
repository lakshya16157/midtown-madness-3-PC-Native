# Tests

Each `mm3_*_regression.py` compiles a C contract against the real sources (and, for the
seam tests, the generated code in `src/recomp/gen`) and runs it. Run one with
`python tests/<name>.py`, or all of them from a shell where the compiler is available.

Needs:

- **Windows:** a Visual Studio developer shell (`vcvars64.bat`), so `cl` is on the path, and the
  Visual Studio CMake ahead of any MSYS/devkitPro `cmake` (an MSYS CMake reads `C:/...` as a relative
  path and the seam tests fail with "file failed to open for reading").
- **Linux:** clang (or gcc) and CMake on the path, or `CC`/`CXX` set to the compiler to use. `tests/cc.py`
  turns the tests' MSVC options into the clang/gcc ones, and `tests/posix/` holds the few Windows headers they
  need beyond the port's own `src/compat/posix/`. A test of a Windows-only feature says so and is skipped.
- **Python packages:** `unicorn` and `capstone` (the CPU, ABI and tree regressions emulate x86).
  A throwaway environment is enough: `python -m venv .venv-tests && .venv-tests/Scripts/pip install unicorn capstone`.
  (`.venv-tests/bin/pip` on Linux.)
- **Generated code:** `python scripts/setup.py --iso ...` must have produced `src/recomp/gen` first.

The builder's own tests (`tests/test_build_gui.py`) need nothing else and are the only tests CI runs.
`tools/game_test/` holds the runtime harness (needs the built game and extracted assets).

The runtime's tests are in `tools/xboxrecomp/tests/<name>`, each a CMake project of its own:
`cmake -S tools/xboxrecomp/tests/<name> -B build-t/<name> -G Ninja`, build, then `ctest` in the build folder.
The graphics ones need a Vulkan device and a display; the Direct3D 11 ones stop at configure off Windows.
Tests that read depth through a Y16 view skip that part unless configured with
`-DXBOXRECOMP_NV2A_SHADER_DIR=<checkout>/src/mods/shaders/nv2a`.
