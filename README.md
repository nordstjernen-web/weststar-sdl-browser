# Weststar SDL Browser

[![linux](https://github.com/nordstjernen-web/weststar-sdl-browser/actions/workflows/linux.yml/badge.svg)](https://github.com/nordstjernen-web/weststar-sdl-browser/actions/workflows/linux.yml)
[![windows](https://github.com/nordstjernen-web/weststar-sdl-browser/actions/workflows/windows.yml/badge.svg)](https://github.com/nordstjernen-web/weststar-sdl-browser/actions/workflows/windows.yml)
[![macos](https://github.com/nordstjernen-web/weststar-sdl-browser/actions/workflows/macos.yml/badge.svg)](https://github.com/nordstjernen-web/weststar-sdl-browser/actions/workflows/macos.yml)

Weststar is a small web browser built on [SDL](https://libsdl.org). It is
a fork of the
[Northstar Web Browser](https://github.com/nordstjernen-web/northstar-web-browser)
with GTK, Cairo and Pango replaced: SDL3 (or SDL2 on older systems) gives
the window, input and sound, and Weststar draws pages, text and its own
toolbar itself. The page engine is Northstar's hand-written C engine, with
lexbor for HTML, QuickJS-ng for JavaScript and libcurl for the network.

It runs on Linux and Windows, and builds for Windows XP and macOS. The aim
is a browser that runs wherever SDL does, the Amiga family included.

The current version is 1.0.2, licensed under the GNU GPL, version 3 or
later.

![Weststar 1.0.2 on Windows 11, showing its start page](docs/screenshot.png)

## Download

[![Downloads of all releases](https://img.shields.io/github/downloads/nordstjernen-web/weststar-sdl-browser/total?style=flat-square&logo=github&label=downloads)](https://github.com/nordstjernen-web/weststar-sdl-browser/releases)
[![Downloads of the latest release](https://img.shields.io/github/downloads/nordstjernen-web/weststar-sdl-browser/latest/total?style=flat-square&logo=github&label=latest%20release)](https://github.com/nordstjernen-web/weststar-sdl-browser/releases/latest)

The [releases page](https://github.com/nordstjernen-web/weststar-sdl-browser/releases)
has, for each release:

| File | For |
|------|-----|
| `weststar-<version>-windows-x64-setup.exe` | Windows 10 and 11: an installer for the current user, no administrator rights needed |
| `weststar-<version>-windows-x64.zip` | Windows 10 and 11, without installing |
| `weststar-<version>-windows-xp-i686.zip` | Windows XP and later, 32-bit |
| `weststar-<version>-amd64.deb` | Ubuntu 26.04 and later: `sudo apt install ./weststar-<version>-amd64.deb` |
| `weststar-<version>-x86_64.AppImage` | other Linux on x86-64 with a glibc as new as Ubuntu 26.04's: make it executable and run it |
| `weststar-<version>-linux-x86_64.tar.gz` | Linux on x86-64 with SDL 3 installed, to unpack and run in place |

## Building

Weststar builds with meson and ninja. On Debian or Ubuntu:

```sh
sudo apt install build-essential pkg-config meson ninja-build \
    libsdl3-dev libcurl4-openssl-dev libssl-dev libharfbuzz-dev \
    libfribidi-dev libfontconfig-dev libfreetype-dev \
    libsqlite3-dev libseccomp-dev zlib1g-dev \
    libdav1d-dev libvpx-dev libopus-dev
meson setup builddir
meson compile -C builddir
./builddir/src/sdl/weststar https://example.org
```

On Windows, use the same commands in an MSYS2 UCRT64 shell. Systems
without SDL3 can build against SDL2 with `-Dsdl=sdl2`.
[docs/building.md](docs/building.md) has the packages for each system,
every build option (including the ones for small and old systems) and how
releases are made. Like Northstar, Weststar has no tests by policy; CI
builds it and runs it headless on a few pages.

## Using it

Keyboard: Ctrl+L address bar, Ctrl+F find, Alt+Left / Alt+Right back and
forward, F5 reload, Ctrl+D bookmark, Ctrl+H history, Ctrl+S save the page,
Ctrl+N new window, Ctrl+W close, Ctrl+= / Ctrl+- / Ctrl+0 zoom, F11 full
screen, F12 the console (what pages log, and their script errors;
`weststar --debug=js` prints the same on the terminal).

Headless mode needs no display (`weststar --help` lists the options):

```sh
weststar --headless --dump=text https://example.org
weststar --headless --dump=png:page.png https://example.org
```

## Not there yet

- Tabs: each page opens in a window of its own.
- Printing and PDF export.
- Developer tools beyond the console (F12), address-bar suggestions and
  a downloads list.
- WebGPU (WebGL 1 and 2 are there) and live camera pictures.
- An Amiga build.

## How it is made

About 305,000 lines of C, of which the page engine in `src/` is 234,000.
Weststar's own parts, in place of GTK, Cairo, Pango and GLib:

- `src/sdl/`: the window, the toolbar (drawn with
  [Nuklear](https://github.com/Immediate-Mode-UI/Nuklear)) and the page view
- `src/gfx/`: the 2D rasterizer
- `src/text/`: text layout on HarfBuzz, FriBidi and FreeType
- `src/core/`: the core library in GLib's place
- `src/plat/`: threads, files, the event loop and crypto over SDL
- `src/fc/`: finds fonts where fontconfig is missing

[docs/architecture.md](docs/architecture.md) describes how they fit
together, [docs/porting-to-sdl.md](docs/porting-to-sdl.md) how the port
was done, and [docs/security-model.md](docs/security-model.md) how it defends
against hostile pages. The libraries it uses, and their licences, are in
[THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md).

Weststar keeps Northstar's internal names (`ns_` prefixes,
`libnorthstar.c`) so that engine fixes carry between the two, but has its
own executable and profile folders, so both can be installed side by side.
The other browsers of the family are
[Nordstjernen Sol](https://github.com/nordstjernen-web/nordstjernen-sol-browser),
[Northstar](https://github.com/nordstjernen-web/northstar-web-browser) and
[Southstar](https://github.com/nordstjernen-web/southstar-browser).
