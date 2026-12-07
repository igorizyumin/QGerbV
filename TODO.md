# TODO

Follow-ups identified during the Qt6 conversion / TinyScheme removal
(commit e1b5d1f and friends). Not scheduled; kept so they are not forgotten.

- [ ] **Debian package deps lack a GUI runtime.** `CPACK_DEBIAN_PACKAGE_DEPENDS`
  in `cmake/Packing.cmake` still lists no GUI library after `libgtk2.0-0` was
  dropped. Add the Qt6 runtime packages (`libqt6core6`, `libqt6gui6`,
  `libqt6widgets6`, `libqt6printsupport6` …); note the names change with the
  64-bit `time_t` transition (`libqt6core6t64` on trixie+), so pin per target
  release or use virtual packages.

- [ ] **Packaging and installer reference a binary name that no longer exists.**
  The CMake target outputs `gerbv-qt` (`OUTPUT_NAME gerbv-qt`), but these still
  copy/link `gerbv` / `gerbv.exe`:
  - `.mc/package-macos.sh:61` (`build-macos-clang/src/Debug/gerbv`)
  - `.mc/package-msys2.sh:81,91` (`build/src/Debug/gerbv.exe`)
  - `win32/gerbv.nsi.in:104-109,128` (`$INSTDIR\bin\gerbv.exe`)
  - `test/README.md:33` (`GERBV=../build/src/Debug/gerbv`)
  Either rename the target back to `gerbv` or update all of the above.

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