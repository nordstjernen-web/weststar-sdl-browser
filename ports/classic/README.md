# Classic Mac OS on PowerPC

This experimental port has two independent build targets.

* The **offline test application** runs a fixed document through Weststar's
  HTML parser and DOM. It evaluates a fixed expression through Weststar's
  QuickJS-ng adapters, copies its result into a text node and draws the
  star with Weststar's rasterizer on an SDL2 surface. A native window
  displays the pixels and three text runs using QuickDraw.
* The **browser compile check** builds the engine and SDL frontend as
  PowerPC objects for classicposix. Linking a browsing application is
  still outstanding. The targets use different C libraries and ABIs.
  Keep their objects separate.

## Build the offline application

On a host with CMake 3.24+, Ninja, GNU patch and a working Retro68
PowerPC SDK, set RETRO68 to the toolchain prefix. From the Weststar root:

```sh
cmake -S ports/classic -B build-classic -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build-classic -j2
file build-classic/Weststar.APPL
```

CMake downloads checksum-pinned SDL2, Lexbor, QuickJS-ng and zlib sources.
To build offline, point FETCHCONTENT_SOURCE_DIR_WESTSTAR_SDL2,
LEXBOR_SOURCE_DIR, FETCHCONTENT_SOURCE_DIR_WESTSTAR_QJS and
FETCHCONTENT_SOURCE_DIR_WESTSTAR_ZLIB at the corresponding unmodified
source directories. QuickJS-ng patches apply to a build-local copy.

Transfer Weststar.bin as a binary file and decode MacBinary on the Mac,
or mount Weststar.dsk. Open Weststar. The expected window has a turquoise
star, a heading, the decoded ampersand in “PowerPC & Mac OS 9” and a
footer containing “QuickJS”. Command-Q exits.

The application uses manual positions, single-threaded SDL2 dummy video
and a Toolbox event loop. It has no address field, web DOM bindings,
CSS layout, network or user scripts. Its deterministic JS seed exists
only for this fixed offline test. Never run external content with it.

## Automated guest check

Use a separate build directory with the same toolchain, adding
`-DWESTSTAR_AUTOTEST=ON`. With a configured classicposix checkout and
a private RunProbe boot image, from that checkout run:

```sh
. ./env.sh
tests/run-guest --timeout 240 "$TEST_BUILD/Weststar.bin" "$NEW_RESULTS"
test "$(cat "$NEW_RESULTS/probe.status")" = 0
```

Use a fresh test volume and result directory every time. The test closes
after 900 Mac ticks. A missing result is a failure. Nonzero results
identify parser/DOM (1–2), graphics world or drawing (3–4), window or
update (5), SDL startup (6), CopyBits (7) or JavaScript (8). Verify the
appearance separately with a screenshot.

## Compile the browser with classicposix

This optional check needs Python 3.10+, curl, bsdtar, Meson and a
prepared classicposix stage-10 checkout with its front compiler and
headers. Use an absolute path to Weststar and a fresh output directory.
The script reads the upstream dependency wraps, caches checksum-verified
archives beside the output directory and generates headers locally.
It uses the SDL2 frontend, Mbed TLS, the in-tree font finder and the
audio playback stub, with AVIF and WebGL disabled.

```sh
cd "$CLASSICPOSIX"
. ./env.sh
python3 "$WESTSTAR/ports/classic/compile-browser.py" "$CLASSICPOSIX" "$OUT" -j2
powerpc-apple-macos-ar t "$OUT/weststar.a" | wc -l
tools/host-runtime clients "$OUT/clients" "$OUT"/objects/*.o
```

The archive contains Weststar objects only. The third-party headers
suffice for this compile check. A full link needs libraries built for
the same ABI, including the patched JavaScript engine, networking,
text shaping, image decoding and storage libraries. Do not link
the stock Retro68 offline test libraries into classicposix.

## Evidence and next steps

On 2026-12-30 with Weststar f9fb1c5 and Retro68 GCC 16.1.0, the
CMake commands above produced a PowerPC PEF executable. In a QEMU
Mac OS 9.2 guest the automated test displayed all three labels and
the star, and the resulting probe.status contained 0. Real hardware
is UNVERIFIED.

The browser archive command above printed 160 and the client conversion
exited 0. Two builds produced identical objects (`diff -qr`) and
identical archives when repacked with `powerpc-apple-macos-ar rcsD`
(`cmp` exited 0). With classicposix stage-10-libuv at a877c6d and an existing
libc build, `tools/build-libc resolve` accepted the converted objects.
Comparing undefined and defined symbols from
`powerpc-apple-macos-nm -g *.o` in the resolved directory left
`pthread_create`, `SDL_CreateThread` and `SDL_CreateThreadWithStackSize`
among the external references. This was an object audit, not a link.

Before trying a browser window, provide real scheduling for
src/sdl/enginethread.c and src/plat/ns_job.c, and handle the POSIX
diagnostic thread in src/threaddump.c. The offline test selects SDL's
generic thread implementation. Its SDL_SYS_CreateThread returns an
unsupported error in SDL2 src/thread/generic/SDL_systhread.c. Running
the full browser with this backend is UNVERIFIED. A real SDL video
and input backend, a working filesystem, trusted TLS roots and a
production entropy source are also needed for browsing.
