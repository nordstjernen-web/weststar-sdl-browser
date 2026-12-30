# Classic Mac OS on PowerPC

This experimental Retro68 port builds Weststar SDL Browser (and the earlier
plain-HTTP reader and offline demo) for PowerPC Macs running Mac OS 9.

## Build the full browser

With the same prerequisites as the reader below, plus a trusted CA bundle
(defaults to `/etc/ssl/certs/ca-certificates.crt`), enable `WESTSTAR_BROWSER`:

```sh
cmake -S ports/classic -B build-classic-browser -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake" \
  -DWESTSTAR_MACSDK="$PWD/../weststar-sdk" -DWESTSTAR_BROWSER=ON \
  -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build-classic-browser -j2 --target Weststar_APPL
```

Generate a private `Weststar.seed` with `python3 ports/classic/tls/seed.py
Weststar.seed` and place it beside the application on the Mac. Missing or
corrupt seeds are rejected at startup.

Known differences and limitations:
- AVIF, WebGL, audio playback, IPv6, HTTP/2 and incoming sockets are unavailable.
- Only DejaVu Sans is embedded, so CJK codepoints render as fallback boxes.
- `quickjs-stack.patch` pads QuickJS's five dynamic `alloca()` sites by 32 bytes
  to work around a Retro68 GCC 16.1.0 bug where `alloca()` buffers start at
  `r1+64`/`r1+80` while locals start 8 bytes earlier (`r31+56`/`r31+72`).
- HFS profile storage lives in `Preferences:Weststar Profile`, using `~digest`
  data files and `!digest` logical-name sidecars for long or case-sensitive names.
- Verified in QEMU Mac OS 9.2.2; real PowerPC hardware is UNVERIFIED.

### Full-browser verification on 2026-12-30

- Local test page (external CSS, floated GIF, QuickJS DOM update
  `Hello, PowerPC!`, 25-bar `<canvas>` sine wave, and keyboard form submit
  `Tab` + `Return` → `Hello, Mac OS 9!`): all rendered cleanly.
- Verified HTTPS (`https://example.com/` via Command-L): loaded without a
  "Not secure" warning, rendering the SVG icon, English, shaped RTL Arabic and
  French text; Command-Q exited cleanly to the Mac OS 9 desktop.
- Default build (`http://info.cern.ch/hypertext/WWW/TheProject.html`): loaded
  and displayed cleanly in QEMU Mac OS 9.2.2.
- `ports/classic/tests/profile.c` (`ws_profile_test`, buildable with
  `-DWESTSTAR_PROFILE_TEST=ON --target ProfileProbe_APPL`): Mac OS 9.2.2 guest
  run returned `probe.status = 0`, verifying >31-char SHA-256 filenames,
  `Case`/`case` distinction, `opendir`/`readdir`, overwriting `ws_rename`,
  `ws_pread`/`ws_pwrite`, `ws_remove`, and SQLite rollback persistence.
- `ports/classic/net/test_http.c` passed on host (`-std=c99 -Wall -Wextra -Werror`).
- `WESTSTAR_READER=OFF` built cleanly; `WESTSTAR_READER=ON -DWESTSTAR_AUTOTEST=ON`
  (including the `_Thread_local` check in `sdl/thread_probe.c`) returned
  `probe.status = 0` in QEMU Mac OS 9.2.2.

## Build the reader

The earlier static reader opens CERN's World Wide Web project page over plain
HTTP. Use public test pages only. There is no TLS, authentication or protection
against modified responses.

The main thread owns the Toolbox event loop, window and QuickDraw display.
A cooperative Mac Thread Manager worker, started through SDL2, runs Open
Transport, Lexbor, Weststar's CSS cascade, layout, text and paint code.
SDL2 supplies an in-memory surface and synchronization. Weststar's nstext
uses FreeType, FriBidi, HarfBuzz and an embedded DejaVu Sans font.

## Build the reader

Use CMake 3.24+, Ninja, GNU patch, hfsutils, Python 3 and Retro68 with its PowerPC
C and C++ toolchains. Set RETRO68 to the toolchain prefix. From the
Weststar root, prepare a fresh copy of the Open Transport SDK for GCC.

```sh
git clone https://github.com/clang-retro/mac-sdk.git ../mac-sdk
git -C ../mac-sdk checkout 6e75d822a98b8a79c635b71a946d223e7592856e
python3 ports/classic/net/prepare-sdk.py ../mac-sdk ../weststar-sdk
cmake -S ports/classic -B build-classic -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake" \
  -DWESTSTAR_MACSDK="$PWD/../weststar-sdk" -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build-classic -j2 --target Weststar_APPL
file build-classic/Weststar.APPL
```

CMake downloads checksum-pinned dependencies. For offline builds set
LEXBOR_SOURCE_DIR and FETCHCONTENT_SOURCE_DIR_WESTSTAR_ followed by
SDL2, QJS, ZLIB, HARFBUZZ, FREETYPE2, FRIBIDI and DEJAVU to the
corresponding unpacked source trees. Patches apply to build-local copies.

Transfer Weststar.bin as binary and decode MacBinary on the Mac, or
mount Weststar.dsk. Open Weststar on a Mac with TCP/IP configured.

* Click links, Back or Reload. Command-[ and Command-R also work.
* Click the address or use Command-L. Type an entire http:// URL and
  press Return. Command-A selects all, Escape cancels.
* Use Up, Down, Space, Page Up, Page Down, Home or End. Command-Q quits.

This is a static reader. It accepts uncompressed HTTP 200 text/html
responses under 128 KiB without chunked encoding. No redirects, cookies,
forms submission, images, external stylesheets, media or page scripts.
It reads inline styling and the first style element. The worker yields
during network waits. Layout and paint can still delay input. Navigation
is serialized, and closing waits for the current operation.

## Tests

```sh
cc -std=c99 -Wall -Wextra -Werror ports/classic/net/{http,test_http}.c -o test-http
./test-http
```

Configure a separate reader build with WESTSTAR_AUTOTEST=ON. In a
configured classicposix checkout with a private RunProbe boot image,
use a new results directory and an absolute TEST_BUILD path.

```sh
. ./env.sh
tests/run-guest --net --mem 512 --timeout 360 "$TEST_BUILD/Weststar.bin" "$NEW_RESULTS"
test "$(cat "$NEW_RESULTS/probe.status")" = 0
```

The test checks thread identity, thread-local storage, synchronization,
joining, page loading and dark pixels. Check appearance separately.
Command-Q finishes the test early. Otherwise it exits 5,400 Mac ticks
after the last completed request. Missing status is a failure.

## Offline demo

Set WESTSTAR_READER=OFF to build the earlier fixed star and DOM demo.
It needs no Open Transport SDK. Its deterministic QuickJS-ng test runs
only a built-in expression. Never use this seed for external scripts.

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
the stock Retro68 libraries into classicposix.

## Verification on 2026-12-30

The reader was built with Retro68 GCC 16.1.0 and local dependency
source overrides. The CMake configure command above also completed with
fresh downloads. In QEMU running Mac OS 9.2, the guest check above
returned 0 after Command-R and Command-Q. The HTTP tests exited 0.
The normal build opened the same page. Real hardware is UNVERIFIED.

To repeat the interaction check, press Space on the project page,
click History, press Backspace, then use Command-L to enter
`http://info.cern.ch/`. The observed headings included “World Wide
Web” and “History to date”. The first page showed 2,217 bytes.
On the final interactive run, `strings "$NEW_RESULTS/net.pcap" | grep -E
'^GET |^HTTP/1.1 200'` showed requests for TheProject.html,
History.html, TheProject.html and /, each followed by HTTP/1.1 200 OK.

The disk packaging step checks the MacBinary data and resource forks
after a round trip through HFS. On the reader build, `hmount
build-classic/Weststar.dsk && hls -l && humount` showed a 7,341,425-byte
data fork and a 428-byte resource fork. On an earlier build, the same
command on Rez's original image showed 7,253,504 bytes and no resource
fork even though the input PEF had 7,345,666 bytes.

### Earlier offline demo and compile check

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
