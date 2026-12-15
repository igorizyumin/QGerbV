# TODO

Follow-ups identified during the Qt6 conversion / TinyScheme removal
(commit e1b5d1f and friends). Not scheduled; kept so they are not forgotten.

- [ ] **Debian package deps lack a GUI runtime.** `CPACK_DEBIAN_PACKAGE_DEPENDS`
  in `cmake/Packing.cmake` still lists no GUI library after `libgtk2.0-0` was
  dropped. Add the Qt6 runtime packages (`libqt6core6`, `libqt6gui6`,
  `libqt6widgets6`, `libqt6printsupport6` …); note the names change with the
  64-bit `time_t` transition (`libqt6core6t64` on trixie+), so pin per target
  release or use virtual packages.

- [x] **Packaging referenced a binary name that no longer exists.** Resolved
  2026-12-14: the executable is `QGerbV` (`qt/Debug/QGerbV[.exe]`).
  `.mc/package-macos.sh` and `.mc/package-msys2.sh` were rewritten for it
  (macdeployqt / windeployqt based, output to `dist/`); `win32/gerbv.nsi.in`
  is gone and `test/README.md` was already updated. The distro
  (deb/rpm/NSIS-cross) CI jobs and their `.mc` container configs were removed
  in the same CI simplification (targets are now macOS / Windows / Ubuntu
  24.04 only); the CPack presets in `cmake/preset/linux-gnu-gcc.json` remain
  for local distro packaging.

- [ ] **Regenerate the translation catalog.** `locale/locale/gerbv.pot` still
  carries three entries sourced from the deleted
  `thirdparty/tinyscheme/dynload.c`; it also predates the new user-visible
  strings (Qt `tr()` and the JSON project-file messages). Run the gettext
  update (`locale/` CMake target / `xgettext` + `msgmerge`) and refresh `ja`/`ru`.

- [x] **Two drill regression tests failed at HEAD (pre-existing).** Resolved
  2026-12-06 as part of the characterization-test work: the suppression
  test's double load (input file column plus `-p`) was fixed in
  `tests.list` and `run_drill_tests.sh`; the LimeSDR and
  `example_pick_and_place_LED` goldens (GTK-era text rendering) were
  regenerated from the Qt renderer; and both PNG scripts now tolerate
  anti-aliasing-level MAE via `GERBV_MAE_TOLERANCE` (see test/README.md).

- [ ] **Qt UI strings are never translated.** The frontend uses tr() but
  nothing loads a QTranslator: no .qm files exist in the tree and there is no
  lupdate/lrelease step, so ja/ru cover only libgerbv messages (gettext .po)
  while the window chrome stays English. Add lupdate/lrelease for qt/ plus a
  QTranslator load in main.cpp (or wire tr() strings into the gettext catalog
  if one mechanism is preferred).

---

# Modernization audit (2026-12-07)

C-style → C++23/STL opportunities found while auditing the ownership migration.
Baseline: C++23 already on (CMakeLists.txt:15); apertures are `array<unique_ptr>`,
fileinfos are `vector<unique_ptr>`, strings are `std::string`, project ops are member
functions. **Complete 2026-12-08** — every item below is done; deliberate exceptions are
noted per item (vsnprintf plumbing, tooltable FILE* reader, svg_fmt_coord, CSV buffers,
variadic fmt params, 2 nullable API params, internal-header params, cairo integer-key hack).

- Build: `cmake --build --preset macos-clang --config Debug`
- Tests: `ctest --test-dir build-macos-clang -C Debug` (regression tests exercise the parsers)

## P0 — Bugs

- [x] gerber.cpp:2016 — `free(s)` on a `new`-allocated `macro_stack_t` (new_stack at
      :2001 uses `new`). UB on a live path (new_stack called at :2067 for every macro
      aperture). Fixed 2026-12-07: `free(s)` → `delete s`; build + 3/3 tests green.
- [x] Follow-up: `macro_stack_t.stack` → `std::vector<double>`, dropped new_stack/free_stack
      (2026-12-07, commit 98c296c). `sp` kept (the VM resets it without clearing and reads
      fixed indices); the CVE-2021-40400 capacity clamp + push overflow guard now use
      `stack.size()`; operand memcpy reads `stack.data()`.

## P1 — Structural

- [x] amacro.cpp — `new_instruction` malloc+memset → `new T{}`; `free_amacro` free→delete;
      error-path leak fixed. (2026-12-07, commit ee8a6eb)
- [x] amacro.cpp:98 — `MATH_OP_*` macros → `MathOpStack` struct over
      `std::array<gerbv_opcodes_t, 2>`. (2026-12-07, commit ee8a6eb)
- [x] Intrusive linked lists → `std::vector` (hand-written destroy fns removed):
  - [x] `error_list` / `aperture_list` / `D_code_list` / `drill_list` (stats structs) →
        `std::vector`; sentinel + destroy fns + manual new/delete removed (2026-12-07,
        commit 11cf0fe)
  - [x] instruction list → `std::vector<gerbv_instruction_t>` (commit 5bbc919)
  - [x] amacro list → `std::vector<std::unique_ptr<gerbv_amacro_t>>` (commit d9b1b43)
  - [x] `simplified_amacro` list → `std::vector<gerbv_simplified_amacro_t>`; consumers take
        `std::span` (commit 7c18454)
  - [x] `netlist` (+ per-aperture `block_netlist`) → `std::vector<gerbv_net_t>`; sentinel +
        `next` + raw `cirseg` removed (cirseg is now `std::optional`) (2026-12-07,
        commit a3af811)
- [x] `void*` type erasure → typed (2026-12-07, commit 611ee35): selection `image`/`net`
      → `gerbv_image_t*`/`gerbv_net_t*`; `gerbv_layer_t::next`/`gerbv_netstate_t::next` →
      typed pointers (intrusive chains kept — nets hold stable pointers into them); removed
      the dead `privateRenderData` and dead `gerbv_HID_Attribute::value` fields. Still open:
- [x] `enumerations` `const char**` → `std::vector<std::string>` (2026-12-08, commit b56621b):
      sentinel lists are now vectors; FormatDialog iterates directly.
- [x] instruction `union {int ival; float fval;}` → `std::variant<int, float>` (2026-12-08,
      commit b56621b): writes use assigning-conversion (std::get assignment throws on the
      wrong alternative); per-opcode read audit found no cross-alternative punning.
- [x] gerb_file.cpp → proper C++ class (2026-12-07, commit d4f0eca): private
      buffer/cursor + public methods (get/unget/rewind/back/read_int/read_double/
      get_string); dropped `datalen`; free functions kept as thin wrappers so the
      parser API is stable (9 direct fd->ptr/fd->datalen accesses updated).
      Deferred optional polish (skipped to preserve behavior exactly):
      std::expected/optional over errno+NULL, std::from_chars, string_view slices.

## P2 — Mechanical

- [x] `NULL` → `nullptr` (2026-12-07, commit 309ab0e): 182 code sites converted via a
      char-scanning pass that skips string/char literals and comments; the 3 NULLs inside
      strings and ~21 inside comments were left as-is.
- [ ] C-style casts → `static_cast`/`reinterpret_cast` (~123 sites; audit each, some are
      pointer casts that need reinterpret_cast)
- [x] `char buf[MAXL]` sniff loops → `std::string` (2026-12-07, commit 9c07c7f):
      gerber_is_rs274x_p/rs274d_p, drill_file_p and pick_and_place_check_file_type now read
      lines through a read_sniff_line helper over get_string('\n'); also removed a
      provably-dead comment-block scan in drill_file_p. Left as-is on purpose:
      svg_fmt_coord (std::format diverges from snprintf on positive NaN and |val|>~1e28),
      the pick-and-place CSV buf/buf0 (feed the vendored csv_row_parse C API), the
      char[MAXL] struct members, and tooltable's FILE* reader.
- [x] `typedef struct`/`typedef enum` → plain `struct`/`enum` + `using X_t = X;` aliases
      (2026-12-08, commit 96c364d): all 76 sites. No enum class — unscoped enums kept to
      avoid enumerator-scope churn; consumer code untouched.
- [x] `#define round(x) floor(x+0.5)` ×3 (export-rs274x.cpp:40, export-drill.cpp:39,
      export-isel-drill.cpp:43) → one shared named `constexpr` (e.g. `round_half_up`).
      NOTE: differs from `::round` that draw.cpp:61 uses — they disagree on negatives;
      make the rounding mode explicit, don't silently swap semantics.
- [x] `DPRINTF` duplicated in draw.cpp:44, drill.cpp:61, drill_stats.cpp:41,
      gerb_file.cpp:50, export-rs274x.cpp:38 (+5 more identical sites) → folded into
      `src/gerbv_log.h`
- [x] `MAXL`, `TOOL_MIN/TOOL_MAX`, `DRILL_READ_DOUBLE_SIZE` → constexpr int (2026-12-08,
      commit 96c364d); `MATH_OP_STACK_SIZE` already gone via MathOpStack (ee8a6eb)

## P3 — Stylistic (optional, do last or skip)

- [x] `FILE*`/`fprintf` exporters → `std::ofstream` + `std::format` (2026-12-08, commits
      6c840ce + a978da0): all four exporters converted (rs274x 68 sites, geda 18 incl.
      fputs, isel-drill 5, drill 8); raii.h/FilePtr deleted (zero users — tooltable keeps
      its deliberate raw FILE* reader). geda has no golden → proven byte-identical via a
      9-input before/after harness. std::print avoided (stdout).
- [x] `strstr`/`strlen`/`strtok` → string methods / string_view tokenizing (2026-12-08,
      commit a15c2da): strtok gone — string_view tokenizer replicates the two-stage
      semantics exactly; strstr chains → contains/starts_with; gerbv_log.cpp vsnprintf
      plumbing deliberately kept.
- [x] `char const*` params → `std::string_view` (public API) (2026-12-08, commit b707cd1):
      19 functions converted; 2 nullable params kept const char* (null meaningful:
      create_image type, process_tools_file); variadic fmt + return types out of scope;
      internal-header params listed in audit, unconverted.
- [x] `goto` cleanup in export-image.cpp → RAII (2026-12-08, commit 4ed056e): local
      TempFileGuard (std::scope_exit unavailable in this libc++); error sites break directly.

## stdio removal (2026-12-08) — printf family → C++23 print

Directive: strip stdio (printf family) in favor of std::print/std::println (<print> is
available; std::scope_exit is NOT). Slices: H DPRINTF×127 (done, 87b03a1);
I bare printf/fprintf(stderr)/dump/default_handler; J pick-and-place sscanf/snprintf;
K tooltable + qt log file + vestigial includes.

- [x] H: DPRINTF macro + 127 sites → std::println/print (87b03a1); 9 multi-call trace
      sites keep exact bytes via inline std::print; libc++ <format> has no enum
      formatter → enum args static_cast<int> (≡ %d); object pointers via const void* (≡ %p).
- [x] I: amacro print_program ×11 (+fflush→cout.flush), drill fprintf(stderr)×3,
      gerb_image dump ×19 (zero callers — dead public debug API, converted anyway),
      gerb_file.cpp:260 (DEBUG-gated dead code, kept), default_handler, export-svg
      class_name→std::string (commit cd019e3). gettext-wrapped formats use the runtime
      path: print/println + std::vformat + make_format_args (consteval format_string
      rejects runtime _()); verified byte-identical vs printf originals via harness.
      5 msgids move (%s/%f/%d→{}/{:.6f}) — .po update pending.
- [x] J: pnp snprintf ×9 → std::string members (csv E2BIG bound makes the old 198-char
      truncation lossless; memset → value-init) (commit b2fa2a8). The sscanf ×5
      from_chars replicas were REVERTED per user judgment (commit 46165eb) — messier
      than the originals; sscanf stays. Quirks documented: the "%40s." literal dot can
      never match (%40s consumes dots) → def_unit effectively gets the whole token;
      %lf accepts '+', inf/nan/exponents.
- [x] K: tooltable feof/fgets → getline (exact 78-char + trailing-newline replication,
      probe-verified), qt/main g_logFile → ofstream (fixes a latent use-after-close),
      13 fprintf(stderr) → println(cerr) across main/Export/BoardView (4 GERBV_SELECTION_
      TRACE sites keep partial-line bytes via std::print), 8 vestigial stdio.h includes
      removed, no transitive fixups (commit 8bbc1bc).
- Kept (documented exceptions): GERB_*/gerbv_log_write/gerbv_format/gerbv_stats_printf
      (printf-style API; format strings are gettext msgids — converting would break
      ru/ja translations); svg_fmt_coord snprintf (std::format diverges on NaN/|v|≥1e28);
      csv_row_parse char buffers (vendored C API); QString::asprintf (Qt API, not stdio);
      gerb_file_t::fgets method (in-memory emulation, name only).

---

# Modernization round 2: ownership & architecture (2026-12-08)

Four parallel scouts (core model, render/export, qt, headers/utils) audited raw-pointer
passing + architecture. Directive: get rid of raw pointers being passed around; better
architecture; breaking changes fine (build + ctest 3/3 is the oracle; golden export
tests are semantic oracles). Slices below are dependency-ordered; each lands as one
commit, green between slices. Source findings: agent transcripts CoreModelScout /
RenderExportScout / QtGuiScout / HeadersUtilScout (2026-12-08).

- [x] **R1 qt lifetime** (Qt F1/F5/F8/F9 + 2 latent bugs, commit c1c0dff): MainWindow owns
      project (unique_ptr first member; main.cpp:353 leak path + destroy-before-teardown
      ordering fixed; 7 gerbv_destroy_project calls die); BoardView/LayerList stable
      `gerbv_project_t&` members; s_instance/renderTypeHook → applyProjectRenderType();
      qt-internal borrows → refs; objectReport Builder class (never-reset length sum
      fixed — clear now resets; ustr() dangling const char* → QString).
- [x] **R2 build/packaging** (Headers F10/F11, commit 6b97ec3): gerbv-lib INTERFACE→OBJECT
      lib (TUs were compiled twice); PUBLIC include dir (manual ../src in qt/test dropped);
      -O3 dropped (Debug stays unoptimized), -Wextra added (15-warning backlog, kept);
      gerbv.h+gerbv_log.h via FILE_SET cxx_headers (pc consumers were broken); pc.in
      -std=c++23; examples 1-5 .c→.cpp vs current API; bonus: stale `install(DIRECTORY
      share/)` (dir deleted in eb0363b) made every cmake --install fail — removed.
- [x] **R3 ownership foundation** (Core F2/F4/F6, Headers F1/F2/F3, Qt F7, commit aab9190):
      project->file → vector<unique_ptr<fileinfo>> (dtor leak fixed — implicit dtor;
      unload_layer = erase, change_layer_order = rotate; max_files/curr_index die);
      layers/states → deque<unique_ptr> (node-stable for net borrows; ->next chains die);
      attr_list+n_attr → vector (dup takes span/returns vector; parse_drillfile's raw
      nullable INPUT param stays for R4); info → value member (dead null checks die);
      FormatDialog span+editedAttributes(), findChildren hack → member pointer.
      example2 copy-direction fix + info adaptation: commit 15b6d51 (Wave1Reviewer).
- [x] **R4 factories & destroy-fn purge** (Core F3/F3b, Headers F4, Qt F4, commit cf1560c):
      all owning factories → unique_ptr (create_image drops its in-param; create_project;
      parse_gerb/parse_drillfile take gerb_file_t& + span attrs); all gerbv_destroy_* die;
      stats are values (analyze_* return by value); gerb_file's 6-wrapper facade deleted
      (~200 call sites → members); dead-code purge (malloc-fatals, post-new null checks,
      dump hack, reinterpret_cast sentinel → null side-pointers); qt teardown hardened
      (project outlives widgets; MainWindow borrows `gerbv_project_t&`). Self-caught
      BOT-reload routing bug mid-slice; perl-truncation incident fully recovered.
      Warning delta 0 vs throwaway HEAD worktree.
- [x] **R5 render/export API** (Render F1/F2/F3/F4, Qt F3, commit 1cbd3e5): all 31
      render_info params → refs (const where read-only; fit-display writers get mutable&);
      CairoSurfaceGuard/CairoContextGuard at the 3 export-image create sites (cairo_t*
      stays a pointer — C API); duplicate_image → unique_ptr + const& transform (const-
      qualified), copy_image dest → ref; dead null-transform branches + export-rs274x
      static-identity fallback deleted; kIdentityTransform constexpr; exporters take
      const image& (stay free functions — member-move noted deferred); svg_render_layer
      const. draw_image_to_cairo_target image param waits for R6 (selection items blocked
      it). Warning delta 0.
- [x] **R6 selection by index** (Qt F2 — biggest GUI architecture win, commit 208e096):
      gerbv_selection_item_t → {layerIndex, netIndex, blockIndex} (blockIndex needed —
      block nets live in aperture->block_netlist; two fields can't express them);
      gerbv_selection_locate() bounds-checked resolver; selection_remove_layer/
      selection_rotate_layers maintenance (rotation mapping hand-verified both
      directions); revert/open self-heal instead of dangling; layersReordered(from,to)
      for drag-reorder remap; selection_remove_items_of_image, removeSelectionOf,
      gerbv_image_find_net, last qt get_fileinfo_for_image call all die;
      draw_image_to_cairo_target image param finally const (R5's deferred item).
- [x] **R7 globals** (Core F5, Qt F11, commit e61115c): ToolTable value on gerbv_project
      (loaded flag + diameters + get_diameter); process_tools_file pure → optional<ToolTable>;
      exit(1) on bad table → log + continue; not-loaded drill behavior preserved EXACTLY
      (direct API test: 0.024/0.032 + spurious errors w/o table, 0.035/0.047 clean w/);
      defaultColorIndex → project member; defaultColors/Transformations → static constexpr;
      CLocaleGuard save/restore at THREE parse sites (gerber, drill, + pick-and-place found
      by sweep); Measure hint now describes real behavior.
- [x] **R8 header hygiene** (Headers F5/F6/F7/F9-step1/F12/F14, Core F6 residue, commit 5456101):
      8 headers self-contained (10/10 standalone-compile verified); MIN/MAX `_Generic` →
      std::min/max (~60 sites, every operand type verified — all double-double); M_PI →
      std::numbers::pi; constant macros → inline constexpr (zero churn); dead MAX_*MSGLEN
      deleted; A2I → constexpr a2i (~50 case labels); escape_char compound-literal hack →
      inline per-char table function; csv_defines.h + csv_row_parse_wcs + orphaned wcs
      helpers deleted (CMake list updated); 13 enums → enum class with `using enum` in 15
      consumer files (drill g/m codes: 152 sites, bare-int case labels verified as
      identical-value enumerators; int boundaries explicitly cast; heavy enums left
      unscoped); GERBV_INTERPOLATION_x10 dead alias deleted; amacro borrow documented;
      drill_attribute_list → static const; dead `struct _cairo;` deleted; DEBUG-0 guard
      in gerbv_log.h. CORRECTION: gerbv_layer_color is NOT dead (scout claim rejected —
      defaultColors[] uses it, *257-converted to gerbv_color_t at 4 sites); kept.

## Deferred (noted, unscheduled)
- gerbv.h physical split (needs R8 self-containment first; umbrella forwarding header
  would keep churn near-zero — 29 files include gerbv.h directly).
- `_t` suffix purge (24 alias pairs + struct names; ~25 files, pure cosmetic churn;
  do after any split).
- Log handler C callback → std::function (touches src logging API + qt/LogHub).
- bugs.c mid-function include → generated constexpr header (icons.h pattern).
- Export.cpp vs MainWindow::exportMergedGeometry dedupe (after R5).
- C-style casts (~123 sites, P2 above — still open).
- cairo integer-as-key hack (flagged in round 1).
- **locale clean-build bug**: locale/CMakeLists.txt copies .po files at configure time,
  but Gettext_helpers.cmake declares them as custom-command OUTPUTs — `ninja clean` /
  `--clean-first` deletes them and the next build fails (`msgmerge: No such file`).
  Workaround: re-run `cmake --preset macos-clang` after cleaning. (Found during R2.)
- **gerber.cpp mutable globals** (R7 sweep): `knockoutMeasure` (~:84) + `cairo_matrix_t
  currentMatrix` (~:88) — external-linkage, written during parse/draw; need threading
  through the gerb_state_t/draw call chain. Not trivial; unscheduled.

## Multi-layer selection (2026-12-09 — landed: 9496000 + 2cdd51d)

User request: layer list supports multi-selection → group move (b), group
show/hide + group delete via right-click (c), single-layer-only menu items (color
etc.) grayed out for groups (d); selection persists across reload() by fileinfo
pointer. Mid-slice user revision: hit testing drops the layer filter ENTIRELY —
objects on any visible layer are selectable regardless of layer selection or
active layer ("the current implementation is very confusing"); layer-list
selection then only affects the group ops.
Persistence requirement (user, second revision): selection must PERSIST on
invisible layers — hiding a layer never clears its selection (overlay highlighting
stays governed by the existing show_invisible_selection setting); hit testing
still skips hidden layers; group delete routes through unload_layer +
selection_remove_layer so R6 maintenance applies.
LANDED 2026-12-09 (commit 9496000): ExtendedSelection layer list; hit-test
scans every visible layer (filter gone); selection persists across hiding and
across reload() via model-owned row->fileinfo table; group move/show/hide/delete
with one confirmation; single-layer-only menu items (Change color, Edit file
format) grayed in group mode; selectionChanged fires from every mutation path.
qt/-only, no core changes. Probe 46/46 + screenshots. Block drag deliberately
skipped (dropMimeData still single-row).
- [x] **Follow-up: inspector for selected objects** (user, commit 2cdd51d): ObjectInspector
  dock (right area, QSettings-persisted, View-menu toggle) — one Builder section per
  selected object incl. hidden-layer selections; live on selectionChanged + refreshLayers
  + unit change; stale items skipped; empty-state placeholder. Statusbar count already
  existed, so the user got both requested shapes. Probe 60/60 + screenshots.
- [x] **Bug: point click selects all overlapping objects** (user, 2026-12-09 — fixed in
  commit a8985a3): hit pass gained a COLLECT mode (optional hitCollector on
  gerbv_selection_info_t; all other modes byte-identical); point clicks select exactly the
  topmost hit, repeated clicks within 3px step down the stack with wrap; different spot or
  changed candidate set resets; box select + ADD/TOGGLE unchanged; hidden layers excluded;
  block-net items cycle like any candidate. Probe 32/32 + single-highlight screenshot.
- [x] **Group move: block semantics** (user, 2026-12-10 — commit 1882e94): selected rows
  travel as one block (relative order kept), spliced behind/ahead of the anchor = first
  unselected row below topmost selected (down) / last one above bottommost (up); no anchor
  = no-op; boundary rows (last_loaded, row 0 for up) stay put inside the permutation stream;
  selection-sort realization via change_layer_order + remapSelectionLayers (<= n moves);
  single-row behavior unchanged; up/down pinned to display direction (old port had them
  swapped). ABCD+{A,C} down -> BACD. Probe 54/54 + screenshot.
- [ ] **Observation: ObjectInspector QTextEdit stalls in setHtml offscreen** (2026-12-10,
  flagged by GroupMoveSlice): offscreen, some paths (placeholder-after-report) stall inside
  setHtml; NOT reproduced/verified with a visible window; product code untouched. Investigate
  whether a real session can freeze (inspector dock, 2cdd51d); probe worked around it by
  hiding the dock.
- [x] **Drag-and-drop group move** (user, 2026-12-10 — commit 6786046): dragged rows splice
  as one block at the drop gap (U[0..k) + S + U[k..), gap clamped to [0, last_loaded+1] so
  append lands past the last row); realized through the shared applyLayerOrder loop; no-op
  drops REJECTED (Qt 6.12 clearOrRemove would delete rows after accept); group re-selected
  by fileinfo identity after the view's post-accept removal, never collapsed; single-row
  drops now land in the visible gap (BACD, not BCAD) — deliberate alignment with groups.
  Probe 86/86 + menu probe 54/54 + screenshot.
- [x] **Status bar grammar** (user, 2026-12-11 — commit d937ddd): "%1 object are currently
  selected" (no agreement) replaced by "%1 object(s) selected" at all three emit sites, per
  user's chosen shape; empty-state branch untouched; ja/ru .po need a refresh for the new
  msgid. Probe captured both counts verbatim.
- [x] **Layer color uses the native picker** (user, 2026-12-11): dropped DontUseNativeDialog
  from layerColorRequested; ShowAlphaChannel kept — on macOS it drives the NSColorPanel
  opacity slider and Qt's cocoa helper round-trips alpha both ways (qcocoacolordialoghelper.mm:
  setShowsAlpha on show, alpha in getRed/setRgbF), so layer alpha survives. Both color dialogs
  now native on macOS; background keeps no slider because background is stored opaque RGB.
  Needs a real-session click test (headless can't show NSColorPanel).
- [x] **Layer color sequence never resets** (user, 2026-12-11 — commit 2043ae6): defaultColorIndex
  returns to 0 when the project becomes empty (core unload_layer/unload_all_layers emptiness
  check: new project, delete-all one-by-one or group) and on projectfile::open success (pre-loop
  so load-time table colors start at the head; post-loop because the load loop increments per
  restored layer). Partial deletes keep advancing; table/cycling/append/saved-color restore
  untouched. Probe 28/28.
- [x] **Pointer-to-unique_ptr out-params** (user, 2026-12-11 — commit 2fb94c0): the only
  such shape was pick_and_place_parse_file_to_images (two unique_ptr<image>* sides, three
  call sites). Now PnpSide mask (constexpr operator|) + PnpImages by-value return; skip
  semantics preserved. Sweep: no other pointer-to-smart-pointer in src/ qt/ test/
  (gerb_find_file char**paths is a search-path in-param, left alone). Probe 13/13.
- [x] **License notice consistency + gEDA removal** (user, 2026-12-11 — commit 763271e):
  canonical GPL paragraph verbatim in 62 first-party files (prefix style + copyright lines
  preserved); gEDA lineage lines out of 28 headers; historical prose kept per user's scoped
  instruction; gEDA PCB exporter deleted feature-and-all (file, CMake, decl, menu+slot; no
  enum/persisted state, no tests pinned it). Open: live window title still "Gerbv — gEDA's
  Gerber Viewer" (qt/MainWindow.cpp:772), kept under the softened scope — user veto pending.
  COPYING followed up in commit 2ab5cd1: verbatim current FSF GPL-2.0 text
  (verified byte-identical against gnu.org before committing); terms unchanged since 1991.
- [x] **Whole-app rename to QGerbV** (user, 2026-12-12 — commit 214d249): binary/CMake target,
  UI strings (title fallback tr("QGerbV"), 13x "QGerbV Alert", about/help), applicationName +
  explicit QSettings("gerbv","gerbv") continuity at all 5 sites, desktop entry/svg icons, man
  QGerbV.1.in, README title + homepage. Kept: project() = gerbv (libgerbv install dir/CI/
  packaging), .desktop filename, on-disk keys/MIME/symbols, historical prose, .po msgids.
  Pre-existing quirk noted: title not refreshed on .gvp open (updateTitle only ctor+saveAs).
- [x] **Toolbar/menu UI polish** (user, 2026-12-12 — commit 61af9c0): Help→Known-bugs action +
  orphaned slot removed (Help = About only; config/bugs.c generation untouched, entry unused);
  New/Open/Revert drawn glyphs in the file's existing QPainter convention; quality combo moved
  to toolbar right end (verbatim connections), Layers dock flush. Probe 22/22 + screenshot.
- [x] **Render quality: persist + default High** (user, 2026-12-12 — commit ce9f735): key
  visual/rendering/type written only in renderComboChanged(), read only in restoreSettings
  (default High); startup precedence CLI .gvp > saved setting > High via projectLoadedFromFile
  flag; .gvp open syncs combo with QSignalBlocker (never writes key); quit-time storeSettings
  write removed. Core default -> HIGH_QUALITY; goldens unaffected (no core reader of
  renderType; CLI quality stays -a-driven). Probe 22/22. Caveat: probe touched the real macOS
  settings backend (2-arg QSettings forces NativeFormat); key reset to 1 after a debug write.
- [x] **Analyze menu enablement never wired** (user, 2026-12-13 — commit 57e735d): actions
  were disabled locals with no enable path (dead since port f331f21); now members +
  updateAnalyzeEnablement() from refreshLayers() keyed on visible-layer kind (non-drill vs
  GERBV_LAYERTYPE_DRILL). Call graph audited (all mutation paths reach refreshLayers; drag
  reorder cannot change kinds). Probe 13/13 through the real menu bar.
- [x] **Analyze dialog: blank/scrambled rows + garbage stats** (user, 2026-12-13 — commit
  b5b14fc): BUG A sort/insert race fixed via unsorted population + finalizeTable() (indicator
  cleared before enabling; 14 tables, both Kinds); BUG B root cause = uninitialized aggregate
  locals in the aggregators -> default member initializers = 0 on every counter of both stats
  structs. Probe cross-checked vs file content (G04=15, D1=5, M48=1); zero blank rows.
  Follow-up candidate: drill add_layer emits each note twice (deduped list; doubled console
  note: lines) — src/drill_stats.cpp:113-116 vs :139-142.
  Column-width follow-up landed in commit 0f05f5a: short columns
  ResizeToContents + last column Stretch (LayerList precedent) + 720px opening width; the
  918px absolute-path warning row still elides until widened (reported limit).
- [ ] **Analyze dialogs: numeric columns sort lexicographically** (user, 2026-12-13): QString
  DisplayRole -> lexicographic QTableWidgetItem::operator<; numeric cells need numeric QVariant
  DisplayRole. All pure-numeric columns (Layer/Count/Params/Dia.); prefixed labels stay
  lexicographic. In progress: NumericSortSlice. Reviewer verdict on the uncommitted rework:
  SOUND (verified against Qt 6.12: virtual operator< dispatch, qint64 DisplayRole, C-locale
  parsing); two non-blocking notes folded into QtMainWindow below (wrong setData comment,
  mixed-type count column).

---

# Code review (2026-12-13)

Four parallel reviews (core lib, Qt UI, security/parsers, build+CI). Every CRITICAL claim
re-verified against source by the main thread. Work split into file-disjoint slices run by
subagents (wave 1 parallel, wave 2 after); each slice owns exactly the files listed — no
cross-file API changes without main-thread sign-off. Findings priority: C = critical
(file-triggerable memory safety), M = major, m = minor.

## Wave 1 — criticals & majors

- [x] **ParserSafety** — owns `src/gerber.cpp`, `src/amacro.cpp`, `src/gerb_file.cpp`.
      LANDED 2026-12-13 (uncommitted). SEGV triggers proven pre→post via relinked
      HEAD-variant binary + Guard Malloc; %ADD leak measured by RSS (230→65.7 MB on 2000
      malformed ADDs); valid-file png/svg/rs274x exports byte-identical.
  - [x] C1: `<= APERTURE_MAX` admits index 9999 into the 9999-slot `aperture` array
        (gerbv.h:764, valid 0..9998) at gerber.cpp:112, :1101 (G54), :1202 (D-code),
        :1756 (%ADD) -> OOB write into the adjacent `layers` deque member / OOB deref in
        render+export. `%ADD9999C,0.5*%` is a ~15-byte trigger. Strict `<` (cf. correct
        `%ABD` check at gerber.cpp:1304).
  - [x] C2: PPOP/PPUSH bounds check logs but falls through and writes anyway
      (fixed + sibling ADD/SUB/MUL/DIV stale-pop aborts; verified under Guard Malloc).
        (gerber.cpp:2071-2085) -> attacker-indexed OOB heap write/read
        (`$20000=1*` in any `%AM`). Make the guards actually stop.
  - [x] C3: OUTLINE_NUMBER_OF_POINTS stored unvalidated (gerber.cpp:2149-2160); consumers
      (clamped at simplify time: OUTLINE_MAX_POINTS=5000 rotation-inclusive — task's 5001
      formula was wrong; MACRO_COUNT_MAX=1e6 for polygon/moire; count validated before the
      int cast, fixing latent CVE-2021-40394-adjacent UB).
        index/loop with it (draw.cpp:492, gerb_image.cpp:567, export-rs274x.cpp:56,
        export-svg.cpp:278 — read-modify-write OOB under non-identity transform). Clamp at
        simplify_aperture_macro time; reject negative/non-finite. Same for
        POLYGON_NUMBER_OF_POINTS / MOIRE_NUMBER_OF_CIRCLES loop bounds.
  - [x] C4: %ADD referencing an unknown/forward macro name leaves `amacro == nullptr`; the
      (error reported + aperture dropped; null guards return).
        null guard logs and falls through to deref (gerber.cpp:2050-2057, :2445-2464;
        DPRINTF evaluates its args even with DEBUG off). Error + skip instead.
  - [x] M: %ADD error paths leak the raw ~80 KB `new gerbv_aperture_t`
        (gerber.cpp:1750-1770) -> unique_ptr, release only on success.
  - [x] M: `gerb_fopen` slurps with no size cap (gerb_file.cpp:170-186) -> `%IF/dev/zero*%`
      (256 MB cap; non-regular files rejected pre-open — also fixes the FIFO open() hang).
        OOM/hang. Cap (e.g. 256 MB) and reject non-regular files.
  - [x] m: `read_int` ERANGE path returns 0 without setting `*len`/advancing `ptr`
        (gerb_file.cpp:100-116) -> stale len corrupts trailing-zero scaling; also silent
        long->int truncation (D4294967306* -> aperture 10). Reject out-of-int-range tokens.
  - [x] m: signed-overflow UB in digit accumulation (gerber.cpp:1284 `%ABD` ap_num,
      (clamped %ABD/primitive; trailing-zero multiply accumulates in unsigned long long —
      bit-identical to legacy wrap, verified on wrapping LZ coords).
        amacro.cpp:249 primitive number, gerber.cpp:2810-2818 trailing-zero multiply).
- [x] **ImageDrillSafety** — owns `src/gerb_image.cpp`, `src/drill.cpp`, `src/draw.cpp`,
      `src/drill_stats.cpp`. LANDED 2026-12-13 (uncommitted). 23/23 drill/SR/polygon
      regressions pixel-identical vs goldens; DoS triggers bounded (R-flood 0.65 s, worst
      moire 2.2 s, SR 0.55 s); caps DRILL_MAX_NETS / GERBV_DRAW_MAX_FILE_LOOPS / _SR_PER_AXIS.
  - [x] C5: G85 slot handler is the only `add_*`-style site missing the sibling null-check
        on `aperture[current_tool]` (drill.cpp:876 vs :323,384,509,631) -> SEGV on
        `T00` + draw + `G85X1Y1`.
  - [x] C6: `gerbv_image_find_unused_aperture_number` returns -1 when full; callers index
      (-1 checked at all in-slice callers; affected nets dropped + counted, never indexed).
        `aperture[-1]` unchecked (gerb_image.cpp:776, 823-826) -> OOB write via the real
        GUI flow (qt/Export.cpp:137 merges all layers).
  - [x] M: `trans_apers` sized to last-used aperture but `aper_last_id` increments unbounded
        (gerb_image.cpp:313-319, :448, :585) -> temp-array + aperture-array overrun under
        transforms. Bound-check before allocating.
  - [x] M: `read_double` trailing-suppression rebuild fills all 32 bytes of `tmp2` for
        31-char tokens -> no NUL, `strlen`/copy-back OOB on the stack (drill.cpp:2735-2757;
        guard at :2723 bounds `wantdigits`, not `temp_len`). Trigger: `METRIC,LZ` + 31 digits.
  - [x] M: DoS from tiny inputs — unbounded R-code count (drill.cpp:1299, `R2000000000`
      (all five capped with logged truncation; moire `dia<=0` now breaks; polygon-sides cap
      also fixes the huge-double→int cast UB. export-svg %SR twin fixed via moire break +
      the source-side clamp).
        -> ~2e9 nets), M02 pattern replay amplification (drill.cpp:1143, buffer only cleared
        by M25 -> N*K nets), `%SR X65535 Y65535*%` (draw.cpp:1412 -> 4e9 iterations),
        moire/polygon loops unbounded (draw.cpp:351, :592; `dia <= 0 -> continue` doesn't
        terminate when diameterDifference <= 0). Cap to sane maxima (e.g. 1e6) with logged
        truncation.
  - [x] M: leaks — duplicated aperture on rect/oval rotation-error path skips the reset
        (gerb_image.cpp:428-446); `state` leaked on FMAT,1 early return (drill.cpp:807).
  - [x] m: `exit(1)` inside a library call (drill.cpp:2787) -> log + return 0 (sibling
        branch already does this at :2712).
  - [x] m: copy-paste — thermal/moire error reports print the polygon counter
        (gerb_image.cpp:672-688); drill_stats adds `input_stats->error_list` twice
        (drill_stats.cpp:113-116 vs :140-143; second loop dead only via dedup).
  - [x] m: dead code — `get_line(fd++)` increments the by-value pointer (drill.cpp:1717);
      (the post-increment also corrupted the subsequent `fd->name()` use).
        `'\n'/'\r' == temp` check inside an `EOF == temp` block (drill.cpp:1937-1941).
- [x] **ExportCorrectness** — owns `src/export-rs274x.cpp`, `src/export-drill.cpp`,
      `src/export-isel-drill.cpp`, `src/export-dxf.cpp`, `src/export-svg.cpp`,
      `src/gerbv.cpp`, `src/pick-and-place.cpp`, `src/gerb_stats.cpp`.
      LANDED 2026-12-13 (uncommitted). Netstate EMIT route proven PNG-byte-identical
      round-trip; CLocaleGuard was already the shared utility (task premise wrong — better
      outcome than four local copies); export goldens 8/8; PnP junk nets gone (net-line
      counts exact); follow-up grant landed qt/Export.cpp exit-code propagation.
  - [x] M: `save_layer_from_index` ignores exporter bools, clears dirty and returns true on
      (propagated; layer stays dirty on failure; verified via /tmp harness, both exporters).
        failed write (gerbv.cpp:274-317) -> user sees success on disk-full. Propagate.
  - [x] M: RS274X export silently drops all mid-file netstate changes — empty
      (EMIT route taken: SF/OF/LM/LR/AS + layer %RO emitted on value difference — units
      deliberately ignored (coords normalized to inches, %MOIN in header); goldens
      byte-identical; round-trip PNG-identical proven).
        `export_rs274x_write_state_change` (export-rs274x.cpp:187) though called per net;
        units/offsets/scale/mirror lost -> exported file renders different geometry. Emit
        state blocks, or detect non-default states and refuse+warn (golden-safety first).
  - [x] m: export-dxf.cpp:254 inner `for (i = 0; i < 4; i++)` clobbers the netlist loop's
      (was 1 entity for a 5-net rect-flash file; now all 5 LWPOLYLINEs).
        `i` -> nets silently skipped after every rectangle flash. Distinct variable.
  - [x] M: exporters `setlocale(LC_NUMERIC,"C")` before fd checks with no exception guard
      (shared CLocaleGuard from thirdparty/gettext-support/common.h in all four exporters;
      de_DE locale-restore verified after failed export).
        (export-rs274x.cpp:205, export-drill.cpp:46, export-isel-drill.cpp:50) -> process
        stuck on "C" locale on failure. Self-contained RAII guard per file (do NOT move
        CLocaleGuard across ownership lines).
  - [x] m: `get_boundingbox` top/bottom inversion (gerbv.cpp:735-737): NOT swapped — slice
        verified every consumer computes height as `bottom - top` / treats `top` as minY
        (zoom_to_fit_display in gerbv.cpp, export-image.cpp:236, qt/Export.cpp:78,
        qt/main.cpp ~:477); swapping one side would make headless-export heights negative
        (clamped to 1px). Documented + consumer map at gerbv.cpp:740. Real convention fix
        deferred below (all four consumers, one commit).
  - [x] M: PnP conversion creates two nets per part — first orphaned by the side filter
      (side filter before net creation; tr_rot unique_ptr in BOTH parse functions — a
      second same-kind leak at convert :582 was found and fixed; task's fifth early-return
      site was a false positive).
        (pick-and-place.cpp:625 vs :651); `tr_rot` leaked on five early returns
        (pick-and-place.cpp:240 -> :287,292,341,368,410).
  - [x] m: error-list unbounded + O(n²) dedup (gerb_stats.cpp:131-172) -> cap (~10k then
      (GERBV_STATS_ERROR_LIST_MAX=10000 + one trailing summary entry; O(1) past cap; log
      channel untouched. Persistent hash-set needs a gerbv.h struct change — deferred).
        summarize) and/or hash-set dedup; 10 MB junk file currently ~GB of entries.
  - [ ] Deferred (decision needed, not scheduled): cairo user-data stack pointers
        (gerbv.cpp:824-826, theoretical — read side
        lives in draw.cpp, cross-slice); drill-export arcs flattened to G85 chords
        (export-drill.cpp:78-105) + O(tools x nets) rescan; `%IF` include path confinement
        (absolute/`..` accepted, gerber.cpp:1561-1580 — behavior change, needs a decision);
        `get_boundingbox` top/bottom convention fix (see above — needs export-image.cpp +
        qt/Export.cpp owners, one commit); render-type exports (png/pdf/svg/ps) stay void
        in the public API (gerbv.h:903-914) — bool propagation needs a cross-slice
        signature change; headless rc for present-but-unparseable input files stays 0
        (historic warn-and-continue; the missing-file fix was deliberately narrowed to
        `std::filesystem::exists()`, qt/main.cpp:377-393). LANDED since listing: RS274X
        layer-RO emission (folded into the netstate work); qt/Export.cpp:143-165 exit 1 on
        failed rs274x/drill/idrill/dxf writes (dead kNumTypes deleted); missing input file
        → exit 1; `gerbv_project_t.last_loaded = -1` default member initializer
        (gerbv.h:869-871 — fixes uninitialized bare-declaration garbage that crashed a
        probe). MainWindow.cpp:1199/:1258 checks were already correct and now fire.
        Dynamic parameter arrays LANDED 2026-12-13 — see Wave 3 below.
- [x] **QtLogsProject** — owns `qt/main.cpp`, `qt/LogHub.cpp`, `qt/MessagesPane.cpp`,
      `qt/ProjectFile.cpp`. LANDED 2026-12-13 (uncommitted). `-l` chain verified headless
      (file log + Messages-pane replay both fire); LogHub probe 12000→5000 cap exact;
      project_file_roundtrip PASS. (Also edited qt/LogHub.h — declarations for its own
      component, no other slice owned it; accepted.)
  - [x] M: `-l FILE` in GUI mode replaces the LogHub sink (gerbv_log_set_handler is
      (chainedLogHandler in main.cpp; export mode keeps the direct file handler).
        single-slot; main.cpp:272 install then :305 file handler) -> Messages pane dead,
        no auto-open on errors, buffer replay empty. Chain file handler into LogHub.
  - [x] m: log buffer unbounded for process lifetime + O(n²) replay (setTextCursor per
      (kMaxBufferedMessages=5000 with amortized batched trim; batched replay; clearLog
      clears the hub buffer too).
        message) (LogHub.cpp:52, MessagesPane.cpp:60-71); `clearMessages()` doesn't clear
        the hub buffer -> recreated pane replays "cleared" messages. Cap + batch replay.
  - [x] m: project layer `alpha` loaded with no range check (ProjectFile.cpp:372-374),
      (alphaFromJson mirrors colorFromJson; illegal → logged + default kept, byte-identical
      render proven; old INI-parser message text recovered from history).
        wraps on uint16_t assignment; colors already validate. Clamp like colors.
- [x] **QtMainWindow** — owns `qt/MainWindow.cpp`, `qt/BoardView.cpp`, `qt/LayerList.cpp`,
      `qt/AnalyzeDialog.cpp`, `qt/ObjectReport.cpp`. LANDED 2026-12-13 (uncommitted).
      Probes 10/10 offscreen; scope addition (exporter-bool propagation in
      exportGeometryForLayer/exportMergedGeometry + "Export failed." warning) landed;
      two pre-existing latent warnings fixed en passant (-Wformat-security pragma,
      /*action*/). User's uncommitted NumericItem rework untouched (comment-only edits).
  - [x] M: opening a `.gvp` over loaded layers merges two projects — appends at
      (GTK-worded prompt + unload_all_layers on confirm; updateTitle on open; probe-verified).
        last_loaded+1, no prompt, next Save overwrites the opened file (MainWindow.cpp:
        :1043-1050; GTK original asked + unloaded first). Prompt + unload_all_layers.
  - [x] M: `newProject()` doesn't clear the project name/title (MainWindow.cpp:1082-1094)
        -> Save project overwrites the PREVIOUS .gvp with the empty project. Clear +
        updateTitle.
  - [x] m: `saveLayerAs()` silently writes PNG under unknown/missing extensions, suggests
      (drill layers suggest .drill; unknown suffix → warning + no export; merge path no
      longer requires an active layer).
        `.gbr` even for drill layers (MainWindow.cpp:1113-1160); merged-geometry export
        returns early without an active layer though merge uses all layers
        (MainWindow.cpp:1226-1232).
  - [x] m: `DisplayUnit` from settings unvalidated (MainWindow.cpp:2150-2152); render/unit
      (std::clamp; QSignalBlocker kills the double-fire — emission count verified 0).
        menu lambdas double-fire handlers (MainWindow.cpp:641-660); `applyZoomOutline()`
        misses the GERBV_SCALE_MIN clamp that zoomAtViewport applies (BoardView.cpp:349-380
        vs :310).
  - [x] m: LayerList Space doesn't toggle the visibility checkbox on column 0
        (LayerList.cpp:353-359) — a11y gap vs GTK tree.
  - [x] m: ObjectReport derefs `sam` without an empty check for MACRO apertures
        (ObjectReport.cpp:73-77,102; core tolerates empty `simplified`). Cheap hardening.
  - [x] m: AnalyzeDialog (uncommitted rework, sound): the comment claiming QString-constructed
      (comment corrected to the real rationale; detect-row Count cell left unset — null
      cells sort last in both directions per Qt 6.12 source, rendering identical).
        items keep DisplayRole after setData() is factually wrong for Qt 6 (harmless
        workaround, misleading rationale) (:113-116); drill "Misc. codes" count column
        mixes qint64 with one empty-string item (:460) — note or normalize.
- [x] **CITestInfra** — owns `.github/workflows/`, `test/` (scripts + lists), `test/CMakeLists.txt`.
      LANDED 2026-12-13 (uncommitted). Blocking ci-sanitizers job (ASan+UBSan, no
      continue-on-error); dead coverage matrix + run_valgrind_tests.sh truncation deleted
      (the orphaned script itself removed by Main post-wave-2); suite runs build-side —
      source tree provably clean; three latent run_tests.sh bugs fixed beyond the list
      (empty args field, `expr` rc-1 killing set -e, unknown-name grep death).
  - [x] M: CI cannot fail on tests — `continue-on-error: true` on ctest in all native jobs
      (blocking sanitizer job added; dead matrix deleted; existing flags kept + documented
      pending golden stabilization — see Deferred).
        (ci.yaml:97,102,230,274); coverage/valgrind matrix hardwired empty (ci.yaml:38-42);
        the coverage job's run_tests.sh call lacks GERBV (would fail everything if revived,
        ci.yaml:105-107). Add a blocking ASan+UBSan job; fix the GERBV env. Keep the
        existing continue-on-error until per-platform goldens stabilize (TODO below).
  - [x] M: `test/run_drill_tests.sh` is dead — hardcoded nonexistent `../build/src/gerbv`,
      (deleted; 11-entry duplication verified; only TODO.md references remain).
        IMv6-only compare, exits 0 unconditionally, duplicates ~13 tests.list entries. Delete.
  - [x] M: suite mutates the source tree — CTest WORKING_DIRECTORY = source `test/`
      (build-side GENINCDIR for `!` entries; downstream resolution kept; checksum-verified
      clean source tree after runs).
        (test/CMakeLists.txt:6), `!` entries write into `inputs/` (tests.list:154, :192),
        outputs/ + mismatch/ in-tree; every run dirties the working tree (this is why the
        two .gbx inputs show modified). Generate into the build dir instead.
  - [x] m: run_tests.sh — stale GERBV default `../src/run_gerbv` (:142-144) predates the Qt
      (auto-locates QGerbV; mismatch read from field 4 + wired in; skips reported, rc keys
      on fail!=0; banner updated).
        rewrite; mismatch flag tested in field 2 but the format puts it in field 4 (:260,
        latent); stale "may not be functional at all" banner (:54-59); skip counted as fail
        (:369-371) is brittle next to orphaned fixtures.
  - [x] m: orphaned fixture — test-include-file-1.gbx + include-file-1.gbx + golden exist
      (entry added by CITestInfra; golden REGENERATED by wave 2 after triage — passes).
        but no tests.list entry -> RS274X `%IF` include support untested. Add the entry.
  - [x] m: `find_package(Qt6 REQUIRED)` in test/CMakeLists.txt:9 even when tests are
      (BUILD_TESTING guard inside test/CMakeLists.txt; isolated -DBUILD_TESTING=OFF
      configure proved 0 tests, no target; parent untouched per ownership).
        unwanted -> gate behind BUILD_TESTING/include(CTest).
- [ ] Deferred (not scheduled): make ctest gating real (drop continue-on-error) once
      goldens are stable per-platform; ubuntu-22.04 pins + no ARM64 Linux runner;
      warnings-as-errors off for macos-clang + global -Wno-deprecated-declarations;
      Release config never tested; SONAME hardcoded 1.11.0 (src/CMakeLists.txt:52-54);
      re-enable ASan leak detection in ci-sanitizers after one detect_leaks=1 triage run
      (pre-existing leaks unmeasured; LSan unsupported on the macOS dev machine);
      the two test/inputs/*.gbx files still carry -dirty version stamps from pre-fix suite
      runs — restore or let the next clean regeneration settle them.

## Wave 2 — after wave 1 lands

- [x] **RegressionFixtures** — LANDED 2026-12-13 (uncommitted): 18 minimal triggers in
      test/inputs/safety/ + test/run_safety_tests.sh (4th CTest test `safety_tests`,
      build-side, timeout/signal/rc-classified, per-fixture expected diagnostics).
      TEETH PROVEN: 14/18 fail the HEAD baseline binary (git archive + own build dir) —
      8 crash/hang, 6 missing-diagnostic; the other 4 are leak/UB-only (CI's ASan+UBSan
      job covers those; LSan off pending triage). Golden triage: test-include-file-1
      REGENERATED (GTK-era centered placement stale; trimmed geometry pixel-identical,
      +16+13 matches the 114 passing goldens' convention; baseline binary passes it too,
      so the regen encodes no wave-specific behavior); export-pdf-gerber → structure
      check — root cause: /CreationDate lives compressed inside an ObjStm so the
      line-based sed never stripped it, and the byte-compare FALSE-PASSED (sed
      illegal-byte-sequence truncated both PDFs to identical 9-byte stubs; the baseline's
      "3/3 at HEAD" export pass was partly this artifact). Final state: ctest 4/4 —
      regression 115/115, project_file_roundtrip, export_goldens 8/8 honest, safety 18/18;
      baseline attribution shows zero wave-1/2 regressions. GUI/API-only gaps (not
      fixture-able headlessly): aperture-table-full merge (C6), gerb_stats cap.

## Wave 3 — dynamic parameter arrays (2026-12-13)

- [x] **ParamVectorRefactor** — `gerbv_aperture::parameter` and
      `gerbv_simplified_amacro::parameter` (gerbv.h:421,435) → `std::vector<double>`
      sized to the actual parameter count; `APERTURE_PARAMETERS_MAX = 10006` survives
      only as the parse-time validation bound (parse cap, VM idx guards, outline clamp,
      nuf clamps — all byte-unchanged). 8 files, +115/−27.
      - Macro VM: `lp` = vector copy with on-demand zero-fill resize inside the existing
        MAX guards; out-of-nuf `$n` references keep reading/writing discarded zeros
        exactly as the fat array did (zero-invariant proven: value-init at every
        allocation site; `lp` never copied back).
      - Simplified vectors sized to the NOMINAL per-type nuf, not the post-cap nuf:
        the scale-conversion switch and consumers read/write up to nominal−1
        unconditionally, so post-cap sizing would be a heap OOB write (e.g. LINE20 with
        2 pushes: nuf capped 7→2, then `parameter[5] /= scale`). Caps kept verbatim;
        memcpy length ≤ size since caps only shrink.
      - New additive inline helper `gerbv_aperture_parameter_min_slots()` (CIRCLE 3,
        RECT/OVAL 4, POLYGON 5, default 1) closes the per-type over-read class
        structurally: malformed defs (`%ADD10C*%`) and type-agnostic `parameter[0]`
        reads land on zero-filled slots as before — not just ASan-covered.
      - `find_existing_aperture_match`: full-MAX compare → common-prefix + all-zero-tail
        compare, proven equivalent under the zero invariant (NaN/−0.0 semantics kept).
      - `gerbv_aperture_list::parameter[5]` (stats) and qt/AnalyzeDialog.cpp untouched.
      - Verified: ctest 4/4 goldens byte-identical (regression 115/115, roundtrip,
        export 8/8, safety 18/18); ASan+UBSan full ctest 4/4 + stress beyond the suite
        (beyond-nuf PPUSH/PPOP macro, 10-point outline, big1000, bigmac) clean; zero new
        warnings vs stash baseline; /tmp/big1000.svg + bigmac.svg cmp-identical old vs
        new. Peak footprint big1000: 93.8 → 11.7 MB (−87.5%; Qt-library floor ~11.0 MB)
        — the ~65 MB RSS is library mappings, footprint is the allocation signal.
      - ABI note: struct layout changed (fixed array → 24-byte vector); prebuilt
        libgerbv consumers must recompile. No public function signatures changed.

## Wave 4 — Excellon T0 attribution bug (2026-12-13, user-reported)

- [x] **ExcellonT0Fix** — `drill.cpp` special-cased `tool_num == 0` as "nominally an
      unload-tool command" (comment even named ekf2): a header `T0C0.006` was consumed
      without creating aperture[0] or a stats entry, and a data `T0` early-returned
      leaving `current_tool` stale — T0 holes were attributed to whatever tool was
      current at that point (T27 after the header → inspector showed T27/0.126" for a
      0.006" hole; T1 after any `T1`). Long-standing since the C++ conversion
      (cd37702), NOT a review-wave regression — pre-wave baseline byte-identical.
      `TOOL_MIN = 1` ("T00 reserved for unload") was why the special case existed.
      - Fix: T0 flows through the normal path (definition incl. unit conversion +
        redefinition guard, stats entry, selectable `current_tool = 0`); bare T0
        never defined → diagnostic + keep current tool (no crash, no hole loss —
        true unload usage still works).
      - Inspector: `net.aperture` has NO -1 sentinel (0 is the de-facto unset value —
        gerber.cpp:496, deletion markers gerb_image.cpp:920/928, PnP), and
        drillReport dereferenced `img.aperture[num]` unguarded → a bare-T0 file
        would SEGV the inspector. Gate now `>= 0 && != nullptr`
        (qt/ObjectReport.cpp:264, the draw.cpp:1132 anchor pattern). Audit of
        sibling `> 0` patterns: only this one was wrong; the gerb_image.cpp:884
        dedup convention left alone deliberately (cosmetic-only impact,
        high blast radius).
      - Verified: example/ekf2/drill30.exc export attribution 17 holes @T27/0.126 +
        56 @T10/0.012 (pre-fix) → 70 @0.006 + 3 @0.012, 73/73 no loss (post-fix;
        independently re-verified by Main). Teeth via DYLD_LIBRARY_PATH-forced
        pre-fix dylib — the saved pre-fix exe's rpath resolved to the FIXED dylib,
        so bare saved binaries are untrustworthy for before/after comparisons.
      - Coverage: test-drill-t0-zero (export golden; sub-pixel diameters) +
        test-drill-t0-large (render golden, T0C0.050 visible at 640x480; pre-fix
        MAE 45.18 = 4.5x tolerance, post-fix 0) — both fail pre-fix, pass post.
        The two ekf2 render goldens were REGENERATED: they were bit-identical
        characterizations of the buggy render (md5-proven vs pre-fix binary);
        correct 0.006"/0.012" holes are sub-pixel at 640x480 so the new goldens
        are near-black — they catch the bug's return (oversized holes paint ink)
        but not total hole loss; the large fixture closes that gap.
      - ctest 4/4: regression 117/117 (115 + 2 new), project_file_roundtrip,
        export_goldens 9/9, safety 18/18. Zero new warnings.