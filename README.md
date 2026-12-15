# QGerbV – a Gerber file viewer 

This is a fork of gerbv.

## Build

See [BUILD.md](https://github.com/gerbv/gerbv/blob/develop/BUILD.md) for how to compile
it using CMake with presets.

## About QGerbV

* QGerbV is a viewer for Gerber RS-274X files, Excellon drill files, and CSV
  pick-and-place files.  (Note:  RS-274D files are not supported.)
* QGerbV is a multi-platform app that uses the Qt6 library.
* QGerbV is free/open-source software.


## About this fork

The goal was an AI-assisted modernization and code cleanup. A secondary goal was
improving the UI by replacing the ancient GTK2 library with modern Qt. This allows
for much better multiplatform support and a removal of various UNIX dependencies.

##  Supported platforms

Gerbv has been built and tested on

* MacOS 27

## License

Gerbv and all associated files is placed under the GNU Public License (GPL)
version 2.0.  See the toplevel [COPYING](COPYING) file for more information.

Gerbv bundles [dxflib](https://qcad.org/en/90-dxflib), which is licensed
under the GNU General Public License (GPL) version 2.0 or later. See
[thirdparty/dxflib/gpl-2.0greater.txt](thirdparty/dxflib/gpl-2.0greater.txt)
for details.

Programs and associated files are:
Copyright 2001, 2002 by Stefan Petersen and the respective original authors
(which are listed on the respective files)

