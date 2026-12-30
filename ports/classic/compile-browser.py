#!/usr/bin/env python3
"""Compile the browser translation units against classicposix. No link step."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import configparser
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
# Codeload archives at the revisions in the git wraps.
GIT_HASHES = {
    'fe15d889cabeb574eda7ebb3047c3a0532324e14':
        '9852ec1af4f3bb148ed13e8fd853863db1c509c59a27749eb33cdecfe5137465',
    '664effea99bd2d0dcb22e7359e10c724dedf10f3':
        'f533338cdb127f592a328f2b6e04cdfb680e92bd142ccc52ce320fdd10919934',
}
INCLUDES = ['zlib', 'quickjs-ng', 'sqlite3', 'curl/include', 'mbedtls/include',
            'lexbor/source', 'freetype2/include', 'sdl2/include', 'fribidi/lib',
            'harfbuzz/src', 'wuffs/release/c']


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def headers(name, dest, cache):
    spec = configparser.ConfigParser(interpolation=None)
    spec.read(ROOT / 'subprojects' / (name + '.wrap'))
    w = spec[spec.sections()[0]]
    if 'revision' in w:
        digest = GIT_HASHES.get(w['revision'])
        if not digest:
            sys.exit('Pin an archive hash for the new revision of ' + name)
        base = w['url'].removesuffix('.git').replace('github.com', 'codeload.github.com')
        urls = [base + '/tar.gz/' + w['revision']]
    else:
        digest = w['source_hash']
        urls = [w[k] for k in ('source_url', 'source_fallback_url') if k in w]
    archive = cache / digest
    if not archive.exists():
        with tempfile.NamedTemporaryFile(dir=cache, delete=False) as f:
            tmp = Path(f.name)
        try:
            for url in urls:
                if subprocess.call(['curl', '-fsSL', '--max-time', '120', '-o', tmp, url]) == 0:
                    if hashlib.sha256(tmp.read_bytes()).hexdigest() == digest:
                        tmp.replace(archive)
                        break
            else:
                sys.exit('No verified archive for ' + name)
        finally:
            tmp.unlink(missing_ok=True)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        sys.exit('Checksum mismatch: ' + str(archive))
    folder = dest / name
    folder.mkdir()
    run('bsdtar', 'xf', archive, '--strip-components', '1', '-C', folder)


def generate(d, browser=False):
    def embed(src, out, symbol):
        run(sys.executable, 'scripts/embed-text.py', src, d / out, symbol)

    for stem, stem_js, symbol in [('polyfills', 'polyfills', 'ns_js_polyfills_src'),
                                   ('typed_om', 'typed-om', 'ns_js_typed_om_src'),
                                   ('wpt_hook', 'wpt-hook', 'ns_wpt_hook_src')]:
        embed('data/js/' + stem_js + '.js', stem + '.h', symbol)
    icons = 'data/icons/hicolor/scalable/apps/'
    embed(icons + 'weststar.gif', 'logo_gif.h', 'ns_logo_gif')
    includes, rows = [], []
    names = Path('src/meson.build').read_text().split('ns_icon_names = [')[1].split(']')[0]
    for name in re.findall("'(weststar[\\w-]*)'", names):
        key = name.replace('-', '_')
        symbol = 'ns_icon_' + key
        out = 'icon_' + key + '.h'
        embed(icons + name + '.svg', out, symbol)
        includes.append(f'#include "{out}"')
        rows.append(f'    {{ "{name}", {symbol}, sizeof {symbol} - 1 }},')
    template = Path('src/embedded/ns_icons.h.in').read_text()
    (d / 'ns_icons.h').write_text(template.replace('@ICON_INCLUDES@', '\n'.join(includes))
                                .replace('@ICON_ROWS@', '\n'.join(rows)))
    if browser:
        run(sys.executable, "scripts/gen-safebrowsing-key.py", d / "ns_sb_key.h",
            env=dict(os.environ, NS_SAFE_BROWSING_API_KEY=""))
        return
    fonts = Path('src/fc/nsfc_bundled_fonts.h.in').read_text()
    (d / 'nsfc_bundled_fonts.h').write_text(fonts.replace('@BUNDLED_FONT_INCLUDES@', '')
                                           .replace('@BUNDLED_FONT_ROWS@', ''))
    (d / 'nstext-config.h').write_text('#undef HAVE_LIBTHAI\n#undef HAVE_TH_BRK_FIND_BREAKS\n')
    run(sys.executable, 'scripts/gen-safebrowsing-key.py', d / 'ns_sb_key.h',
        env=dict(os.environ, NS_SAFE_BROWSING_API_KEY=''))
    run('meson', 'setup', d / 'fribuild', d / 'fribidi', '--wrap-mode=nodownload')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('classicposix', type=Path)
    parser.add_argument('output', type=Path, help='new directory outside the checkout')
    parser.add_argument('-j', type=int, default=2)
    args = parser.parse_args()
    posix = args.classicposix.resolve()
    d = args.output.resolve()
    if not (posix / 'tools/build-libc').is_file() or not os.getenv('FRONT_CC'):
        parser.error('source env.sh in your prepared classicposix checkout first')
    if d.is_relative_to(ROOT):
        parser.error('use a new directory outside the checkout')
    os.chdir(ROOT)
    d.mkdir()
    cache = d.parent / 'weststar-downloads'
    cache.mkdir(exist_ok=True)
    for path in INCLUDES:
        headers(path.split('/')[0], d, cache)
    generate(d)
    flags = ['-O0', '-Umacintosh', '-UMacintosh', '-D__unix__', '-DNS_SDL2',
             '-DNS_HAVE_FREETYPE=1', '-DNS_HAVE_FONTCONFIG=1', '-DNS_FC_INTREE=1',
             '-DNS_BUILD_DATE="classic"', '-DNS_VERSION="compile-test"',
             '-DNS_LEXBOR_VERSION="3"', '-include', 'math.h']
    dirs = [ROOT / p for p in ('src/core', 'src', 'src/gfx', 'src/text', 'src/fc',
                                'src/sdl', 'subprojects/plmpeg', 'subprojects/nuklear')]
    dirs += [d, d / 'fribuild/lib'] + [d / p for p in INCLUDES]
    flags.extend('-I' + str(p) for p in dirs)
    # SDL2, Mbed TLS, no AVIF or audio playback. Emoji scanner is included
    # directly by nstext-emoji.c.
    skip = {'ns_crypto_openssl.c', 'image_avif.c', 'nstext-emoji-scanner.c',
            'audio.c', 'minimp3_impl.c'}
    sources = sorted(p for p in (ROOT / 'src').rglob('*.c') if p.name not in skip)
    obj = d / 'objects'
    obj.mkdir()

    def compile_one(p):
        out = obj / ('_'.join(p.relative_to(ROOT).parts) + '.o')
        run('tools/build-libc', 'client', *flags, '-c', p, '-o', out, cwd=posix)
        return out

    with ThreadPoolExecutor(args.j) as pool:
        objects = list(pool.map(compile_one, sources))
    archive = d / 'weststar.a'
    run('powerpc-apple-macos-ar', 'rcsD', archive, *objects)
    print(f'Compiled {len(objects)} objects into {archive} (not linked)')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--embed':
        os.chdir(ROOT)
        generate(Path(sys.argv[2]), browser=True)
    else:
        main()
