# Builds Weststar for the OSS Scanner: an ordinary debug-info build in builddir/ and an AddressSanitizer build in builddir-asan/.
FROM ubuntu:26.04
ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8 \
    CC=clang \
    CXX=clang++
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates curl git python3 file gdb ripgrep \
      build-essential clang llvm pkg-config meson ninja-build \
      libsdl3-dev libcurl4-openssl-dev libssl-dev zlib1g-dev \
      libharfbuzz-dev libfribidi-dev libfontconfig-dev libfreetype-dev \
      libsqlite3-dev libseccomp-dev libbrotli-dev libzstd-dev \
      libopusfile-dev libvorbis-dev libthai-dev libenchant-2-dev \
      libepoxy-dev glslang-dev libegl1 libgl1-mesa-dri \
      libdav1d-dev libvpx-dev libopenh264-dev libopus-dev \
      fonts-dejavu-core fontconfig \
    && rm -rf /var/lib/apt/lists/*

COPY . /src
WORKDIR /src

RUN meson setup builddir --buildtype=debugoptimized -Db_lto=false \
      -Dc_args=-fno-omit-frame-pointer \
    && meson compile -C builddir

RUN CC=gcc CXX=g++ meson setup builddir-asan --buildtype=debugoptimized -Db_lto=false \
      -Db_sanitize=address -Db_lundef=false \
      -Dc_args=-fno-omit-frame-pointer \
    && meson compile -C builddir-asan

ENV NS_ALLOW_ROOT=1 \
    ASAN_OPTIONS=detect_leaks=0
RUN ./builddir/src/sdl/weststar --headless --dump=text about:start | head -5; \
    bash scripts/dev.sh smoke || echo "WARNING: the smoke run reported failures"
RUN NS_NO_SANDBOX=1 ./builddir-asan/src/sdl/weststar --headless --dump=text \
      file:///src/data/fixtures/basics.html | head -5
