$Id$

Yes, gerbv runs on windows too!  The native Windows build uses CMake and
Qt6; the package list maintained for the msys2 build pipeline lives in
.mc/windows_amd64/windows_amd64.yaml (mingw-w64-ucrt-x86_64-qt6-base and
friends).

Build from source inside msys2:

  cmake -S . -B build -G Ninja
  cmake --build build

The result is a native WIN32 application (qt/gerbv-qt.exe); the installer
is packaged with NSIS from win32/gerbv.nsi.in.