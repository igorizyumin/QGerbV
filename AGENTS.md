# Repository Guidelines

gerbv is a viewer/renderer for **Gerber RS-274X, Excellon drill, and CSV pick-and-place**
files. A reusable **libgerbv** library (`src/`) plus a **Qt6** GUI (`qt/`, executable
`QGerbV`, which also serves as the headless CLI). GPL-2.0. Active branch is `develop`
(`main` is frozen). C23/C++23, CMake + Ninja.

## Architecture & Data Flow

Pipeline: **disk → parse → per-layer netlist → cairo render → export**.

- `gerbv_project::open_image()` (`src/gerbv.cpp`) is the entry funnel: `gerb_fopen()`
  slurps the file, a type sniff (`gerber_is_rs274x_p` / `drill_file_p` /
  `pick_and_place_check_file_type`) dispatches to `parse_gerb()` (`src/gerber.cpp`),
  `parse_drillfile()` (`src/drill.cpp`), or `pick_and_place_parse_file_to_image()`
  (`src/pick-and-place.cpp`).
- Each parser builds a `gerbv_image_t` (one layer) whose `netlist` is a
  `std::vector<gerbv_net_t>` — geometric primitives; polygons are `PAREA_START`…`PAREA_END`
  net pairs; arcs carry `std::optional<gerbv_cirseg_t>`.
- Core structs (all in `src/gerbv.h`): `gerbv_project_t` (container; operations are
  **member functions** — `open_image`, `analyze_stats`, `export_*`,
  `render_all_layers_to_cairo_target*`) → owns `gerbv_fileinfo_t` (one layer:
  color/alpha/visibility/transform, owns `unique_ptr<gerbv_image_t>`) → owns
  `gerbv_image_t` (netlist, `std::array<unique_ptr<gerbv_aperture_t>>`, amacros,
  format/info/stats).
- Render: `draw_image_to_cairo_target()` (`src/draw.cpp`) walks the netlist, applies
  layer/state/user transforms, and doubles as the selection hit-test engine
  (`enum draw_mode`). The Qt view calls it directly (`qt/BoardView.cpp`).
- Export: cairo-surface outputs (PNG/PDF/PS) in `src/export-image.cpp`; a custom SVG writer
  that bypasses cairo (`src/export-svg.cpp`, chosen via `use_cairo_svg`); format converters
  `export-{dxf,rs274x,drill,isel-drill}.cpp`.

## Key Directories

| Path | Purpose |
|------|---------|
| `src/` | libgerbv library: parsers, netlist, render, export, stats |
| `qt/` | Qt6 GUI (`QGerbV`): MainWindow, BoardView, ProjectFile, AnalyzeDialog, LogHub |
| `test/` | CTest suite, fixtures (`inputs/`), goldens (`golden/`, `golden_export/`) |
| `cmake/` | presets, toolchains, CPack, codegen/gettext helpers |
| `locale/` | gettext catalogs (ja, ru) |
| `thirdparty/` | vendored `dxflib` (DXF export) and `gettext-support` (`_()`/`N_()` macros) |
| `doc/` | spec links, aperture-macro notes, project-file format |
| `example/` | ~21 example board file sets (test corpus) |
| `.mc/` | mini-cross container build scripts for CI distro packages |
| `utils/` | legacy helper scripts (git-version-gen, git2cl) |

## Development Commands

```sh
cmake --preset macos-clang                              # configure once -> build-macos-clang/
cmake --build --preset macos-clang --config Debug       # build
ctest --test-dir build-macos-clang -C Debug             # run all 3 CTest tests
```

- Other presets: `linux-gnu-gcc`, `mingw-w64-gcc`, `msys2-ucrt64-gcc` (+ `-release`
  variants). List with `cmake --list-presets`.
- The whole PNG regression suite is **one** CTest test; to run a single sub-test, invoke the
  script directly from `test/`:
  `GERBV=../build-macos-clang/qt/Debug/QGerbV LD_LIBRARY_PATH=../build-macos-clang/src/Debug bash run_tests.sh <name>`
- Regenerate goldens (only after visually confirming the change is correct):
  `./run_tests.sh --regen <name>`, `./run_export_tests.sh --regen`.
- The executable is **`QGerbV`** (`build-macos-clang/qt/Debug/QGerbV`); it doubles as a
  headless CLI (`QGerbV -x <fmt> -o <out>`). There is no separate C CLI binary.
- **No linter/formatter** exists (`.clang-format`/`.clang-tidy` deliberately absent). The
  only enforcement is compiler warnings.

## Code Conventions & Common Patterns

- **Naming**: `gerbv_` prefix on the public API; `snake_case` functions; `typedef struct …
  _t` types (kept for API stability); `GERBV_*` enums. File-private helpers are unprefixed
  (`parse_gerb`, `draw_fill`). Newer code mixes in C++ idioms (`nullptr`, `static_cast`,
  `std::string` params).
- **C→C++ migration is mid-flight** — read `TODO.md` (dated "Modernization audit") before
  assuming anything. Done: `std::string`, `std::vector` (amacro / instruction / stats /
  netlist lists), `std::array<unique_ptr>` apertures, `unique_ptr` format/info/stats,
  `gerb_file_t` is a real class, project ops are member functions, GLib/GTK/TinyScheme
  removed. Still legacy: `void* next` layer/state chains, raw `new`/`delete` in places,
  mixed `NULL`/`nullptr`, C-style casts, `char buf[MAXL]` + snprintf.
- **Error handling** (no exceptions in the library): log macros `GERB_FATAL_ERROR` /
  `GERB_ERROR` / `GERB_WARNING` / `GERB_NOTE` (`src/gerbv.h`) → `gerbv_log_write()`.
  Severity policy: the `fatal: ` prefix is reserved for conditions that end the
  program; recoverable problems (parse errors on bad files, skipped operations)
  log `error: `. Parser anomalies are *additionally* recorded via
  `gerbv_stats_printf(error_list, GERBV_MESSAGE_*, layer, …)` so they surface in
  AnalyzeDialog. Note the two channels: `gerbv_stats_printf` *records*; `GERB_ERROR`
  only *logs*.
- **Memory**: prefer `std::make_unique`/`unique_ptr` + RAII destructors (`~gerbv_image`,
  `~gerbv_aperture`, `~gerbv_project`); `FilePtr` (`src/raii.h`) for `FILE*`. Manual
  `new`/`delete` remains for layers/states/projects/fileinfos — don't double-free when
  touching those paths.
- **Debug logging**: `DPRINTF` is defined once in `src/gerbv_log.h`, guarded by `DEBUG`
  from the generated `config.h`.
- **i18n**: `_()` / `N_()` from `thirdparty/gettext-support/common.h` for all user-visible
  library strings.
- **Style**: indentation is mixed (tabs in older files like `gerber.cpp`, 4-space in newer
  like `drill.cpp`) — match the surrounding file. K&R braces. **Do not run formatters or
  wholesale-reformat** (maintainer policy; reformat only files you already touch, sparingly).
  `HACKING` rules worth keeping: implementations put the return type on its own line and
  repeat the function name in a `/* name */` comment after the closing brace; `switch` must
  have `default`; mark fallthrough `[[fallthrough]]` (Clang is stricter — CI builds macOS).

## Important Files

- `src/gerbv.h` — the entire public libgerbv API + all core structs/enums; the only
  installed header.
- `qt/main.cpp` — program entry (also handles headless `-x`/`-o` export).
- `CMakeLists.txt` + `cmake/preset/*.json` — build config; `config/config.h.in` →
  `build/config/config.h` (`HAVE_*`, `DEBUG`).
- `TODO.md` — the living migration/task audit (very valuable; records the maintainer's own
  build/test commands).
- `AUTHORS` — source of the generated `config/authors.c` (`cmake/generate/generate_headers.cmake`),
  fed to xgettext as a translation source; nothing compiles it into the binary (the GTK-era
  About/bugs dialogs are gone). The old `BUGS` file was removed with the website cleanup —
  do not re-add a `bugs.c` generation step.
- `BUILD.md` — authoritative build doc. `HACKING` — contribution workflow + style (its
  "INTERNAL WORKINGS" half is stale GTK-era notes — ignore it).

## Runtime / Tooling Preferences

- **Toolchain**: CMake ≥ 3.28, Ninja Multi-Config, C23/C++23 compiler (both `REQUIRED`).
  macOS uses the `macos-clang` preset (Clang; toolchain adds `_GNU_SOURCE` + `QUARTZ`).
- **Dependencies**: cairo (pkg-config, required), Gettext (required), Qt6 Widgets +
  PrintSupport (required for GUI/tests), bundled `dxflib` + `gettext-support`. No GTK, no
  pango, no gtkmm, no libxml2.
- **Flags**: `-Wall -Wimplicit-fallthrough -O3 -Wno-deprecated-declarations` (+ `-g3` in
  Debug). Warning-as-errors is ON via the `base` preset but explicitly **OFF for
  `macos-clang`** — a clean macos build is not necessarily warning-clean.
- **Version** comes from git tags (`cmake/GetGitVersion.cmake`), overriding
  `project(VERSION …)`; CI enforces tag ↔ CMakeLists VERSION match on releases. Shallow
  clones without tags can break version parsing/packaging.
- Tests require **ImageMagick** (`magick` v7 or legacy `convert`).

## Testing & QA

No unit-test framework. Three CTest tests (registered in `test/CMakeLists.txt`):

| Test | What it does |
|------|--------------|
| `gerbv_regression_tests` | `test/run_tests.sh`: end-to-end render→PNG of parser+cairo, compared to `test/golden/*.png` via ImageMagick MAE (tolerance 10). ~130 entries in `test/tests.list` (Gerber apertures/macros/interpolation/transforms, Excellon drill, PnP, real boards). |
| `project_file_roundtrip` | `test/test_projectfile.cpp`: builds a project via the member API, saves/loads the JSON `.gvp` (`qt/ProjectFile.cpp`), asserts round-trip. Needs Qt6::Core. |
| `export_goldens` | `test/run_export_tests.sh`: headless `-x` export compared **byte-exact** to `test/golden_export/` for svg/ps/pdf/dxf/rs274x/drill/idrill + project SVG. |

- **Coverage**: RS274X parse+render, Excellon drill, headless export, project JSON
  round-trip. **Gaps**: GUI widgets (except ProjectFile), stats numeric output,
  error/malformed-input paths, aperture macros (only 3 cases).
- **Golden caveats**: PNG goldens are Cairo-version/CPU sensitive (a small-MAE "failure" on
  another machine may be a false positive — inspect `test/mismatch/<name>/` before
  regenerating). Export goldens normalize away version/timestamp lines; PS additionally
  tracks the platform cairo build's coordinate emission, so it uses a per-platform
  `test/golden_export-<os>/` overlay (same mechanism and stable OS keys as the PNG
  suite's `golden-<os>/`; regenerate via the dispatch-only `regen-goldens*` CI jobs).
  Golden PNGs are checked in — never blind-`--regen`. Tests with platform-dependent rasterization (PnP text
  labels: CoreText on macOS vs FreeType/fontconfig on Linux, GDI on Windows) use per-OS
  overlays in `test/golden-<os>/` (`golden-linux/`, `golden-windows/`), which `run_tests.sh`
  prefers automatically unless `-g` is given; regenerate via the dispatch-only `regen-goldens`
  / `regen-goldens-windows` CI jobs and commit the result.
- `test/inputs/` holds two committed generated intermediates
  (`test-merge-a+b_temporary.gbx`, `test-image-rotation-1-rotated.gbx`) produced by `!`
  (execute-only) `tests.list` entries — don't delete them as artifacts.
- **Test-failure semantics**: the `ci-sanitizers` job runs the same four ctest tests as a
  blocking check; the ctest steps of `ci-ubuntu`/`ci-macos`/`ci-windows` are
  `continue-on-error` (per-platform golden drift) and the ubuntu job uploads `test/mismatch/`
  as an artifact. A green badge does not necessarily mean tests passed — run ctest locally.

## Gotchas (read before editing)

- The codebase is **mid C→C++ migration**; list/netlist ownership and iteration style vary
  by file. Re-verify against `gerbv.h` + `TODO.md` rather than trusting an older doc or one
  file's style.
- **Stale docs**: `Structs.txt`, the "INTERNAL WORKINGS" half of `HACKING`,
  `README-git.txt`, and `README-release.txt` describe the removed GTK/autotools/GLib design.
  Trust `gerbv.h`, `TODO.md`, and `BUILD.md`.
- Internal coordinates are **inches** (parsers convert mm→inch).
- New translatable source files must be added to `GETTEXT_SOURCES` in
  `locale/CMakeLists.txt`; Qt `tr()` strings are currently untranslated (no `QTranslator`
  wiring).
- Some packaging scripts still reference a binary named `gerbv`/`gerbv.exe` that no longer
  exists (it is `QGerbV`).