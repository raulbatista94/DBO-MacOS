#!/usr/bin/env python3
"""Offline HLSL compilation for the macOS port.

The client compiles HLSL at run time with D3DX (D3DXCompileShader / D3DXCreateEffect). There is no D3DX on macOS,
so NtlD3dxMac.cpp looks the byte code up in a cache of files named
    <hash>.<entry>.<profile>.bin           (hash: FNV-1a 64 over the source and the defines)
and, when a file is missing and OPENDBO_DUMP_SHADERS=<dir> is set, writes what it needs to <dir>:
    <hash>.hlsl      the original source
    <hash>.job       "shader <entry> <profile> [NAME=VALUE ...]" or "effect"
This script compiles every dumped job with d3dcompiler_47 (vkd3d-shader) under Wine (scripts/macos/hlslc/hlslc.exe)
and writes the .bin files to DboClient/macos_shaders. Usage:
    scripts/macos/build-shaders.py [--embedded] [dump dir]       (default build/macos/shader-dump)
--embedded also writes the jobs of the shaders embedded in DboClient/Lib/NtlPresentation/*Shader*.h, so they need not be
discovered by running the client (keep the list EMBEDDED in step with the callers).
"""
import os, re, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUTPUT = os.path.join(ROOT, 'DboClient', 'macos_shaders')
WINE = '/Applications/Wine Stable.app/Contents/Resources/wine/bin/wine'
HLSLC = os.path.join(ROOT, 'scripts', 'macos', 'hlslc', 'hlslc.exe')
PREFIX = os.path.join(os.environ.get('TMPDIR', '/tmp'), 'opendbo-wine-prefix')


def match_brace(text, start):
    """index just after the } that closes the { at text[start]"""
    depth = 0
    for index in range(start, len(text)):
        if text[index] == '{':
            depth += 1
        elif text[index] == '}':
            depth -= 1
            if depth == 0:
                return index + 1
    raise ValueError('unbalanced braces')


def strip_effect(text):
    """effect source -> plain HLSL: no techniques, no sampler state blocks, no texture declarations"""
    out = []
    position = 0
    pattern = re.compile(r'\btechnique\w*\s+\w+\s*(<[^>]*>)?\s*\{|\bsampler(?:2D|3D|CUBE)?\s+\w+\s*(?:=\s*sampler_state\s*)?\{|\b(?:Pixel|Vertex)Shader\s+\w+\s*=\s*asm\s*\{|^\s*texture(?:2D|3D|CUBE)?\s+\w+[^;]*;', re.M)
    while True:
        found = pattern.search(text, position)
        if not found:
            out.append(text[position:])
            break
        out.append(text[position:found.start()])
        word = found.group(0).lstrip()
        if word.startswith('technique'):
            position = match_brace(text, found.end() - 1)
        elif word.startswith('PixelShader') or word.startswith('VertexShader'):
            end = match_brace(text, found.end() - 1)
            position = text.index(';', end - 1) + 1 if text[end:end + 1] != ';' else end + 1
        elif word.startswith('sampler'):
            name = re.match(r'sampler(?:2D|3D|CUBE)?\s+(\w+)', word)
            kind = word.split()[0]
            end = match_brace(text, found.end() - 1)
            semi = text.index(';', end - 1) + 1 if text[end:end + 1] != ';' else end + 1
            out.append('%s %s;' % (kind, name.group(1)))
            position = semi
        else:
            position = found.end()
    return ''.join(out)


def without_comments(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def passes_of(text):
    """(entry, profile) of every shader a pass compiles"""
    result = set()
    text = without_comments(text)
    for found in re.finditer(r'(VertexShader|PixelShader)\s*=\s*compile\s+(\w+)\s+(\w+)\s*\(', text):
        result.add((found.group(3), found.group(2)))
    return sorted(result)


def compile_one(source_path, entry, profile, defines, output):
    environment = dict(os.environ, WINEPREFIX=PREFIX, WINEDEBUG='-all')
    command = [WINE, HLSLC, source_path, entry, profile, output] + ['%s=%s' % pair for pair in defines]
    run = subprocess.run(command, env=environment, capture_output=True, text=True)
    if run.returncode != 0 or not os.path.exists(output):
        message = [line for line in (run.stderr + run.stdout).splitlines() if 'mvk-info' not in line and not line.startswith('\t')]
        print('  FAILED %s %s: %s' % (entry, profile, '\n'.join(message[-6:])))
        return False
    return True


def fnv_hash(source, defines):
    """the key of NtlD3dxEffectMac.cpp (HashOf): FNV-1a 64 over the source, then \\nNAME=VALUE for every define"""
    data = source if isinstance(source, bytes) else source.encode('latin-1')
    for name, value in defines:
        data += b'\n' + name.encode() + b'=' + value.encode()
    result = 14695981039346656037
    for byte in data:
        result = ((result ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return '%016x' % result


def literal_of(header):
    """the text of the first `static const char X[] = "..." "...";` of a header"""
    text = open(os.path.join(ROOT, 'DboClient', 'Lib', 'NtlPresentation', header), encoding='latin-1').read()
    body = text[text.index('[] ='):]
    pieces = re.findall(r'"((?:[^"\\]|\\.)*)"', body)
    return ''.join(pieces).encode('latin-1').decode('unicode_escape').encode('latin-1')


# the shaders embedded in the client (HLSL in C++ string literals): header, jobs
EMBEDDED = [
    ('NtlTerrainShaderSource.h', [('vs_main', 'vs_3_0', [])] + [('ps_main', 'ps_3_0', [('LAYERS', str(layers))]) for layers in range(0, 6)]),
    ('NtlSoftParticlesShader.h', [('vs_main', 'vs_3_0', []), ('ps_main', 'ps_3_0', [])]),
    ('NtlVegetationWindShader.h', [('vs_main', 'vs_2_0', [('HAS_NORMAL', str(normal)), ('HAS_COLOR', str(colour))]) for normal in (0, 1) for colour in (0, 1)]),
    ('NtlScreenBloomShader.h', 'effect'),
    ('NtlDepthAtmosphereShader.h', 'effect'),
    ('NtlDynamicShadowsShader.h', 'effect'),
]


def write_embedded_jobs(dump):
    """jobs for every embedded shader, so one run of this script compiles them all (the client then finds them)"""
    for header, jobs in EMBEDDED:
        source = literal_of(header)
        if jobs == 'effect':
            key = fnv_hash(source, [])
            open(os.path.join(dump, key + '.hlsl'), 'wb').write(source)
            open(os.path.join(dump, key + '.job'), 'w').write('effect')
            continue
        for entry, profile, defines in jobs:
            key = fnv_hash(source, defines)
            open(os.path.join(dump, key + '.hlsl'), 'wb').write(source)
            # a source compiled for several entry points (vertex and pixel shader) shares one key: one line each
            with open(os.path.join(dump, key + '.job'), 'a') as job_file:
                job_file.write('shader %s %s %s\n' % (entry, profile, ' '.join('%s=%s' % pair for pair in defines)))


def ensure_compiler_tool():
    """hlslc.exe (a Windows program that calls d3dcompiler_47) is built from hlslc.c with mingw-w64 (brew install mingw-w64)"""
    if os.path.exists(HLSLC):
        return
    command = ['x86_64-w64-mingw32-gcc', '-O2', '-o', HLSLC, HLSLC[:-4] + '.c']
    print('building hlslc.exe:', ' '.join(command))
    subprocess.run(command, check=True)


def main():
    ensure_compiler_tool()
    arguments = [argument for argument in sys.argv[1:] if not argument.startswith('--')]
    dump = arguments[0] if arguments else os.path.join(ROOT, 'build', 'macos', 'shader-dump')
    os.makedirs(dump, exist_ok=True)
    if '--embedded' in sys.argv:
        for stale in os.listdir(dump):
            if stale.endswith('.job'):
                os.remove(os.path.join(dump, stale))
        write_embedded_jobs(dump)
    os.makedirs(OUTPUT, exist_ok=True)
    scratch = os.path.join(dump, 'work')
    os.makedirs(scratch, exist_ok=True)
    failures = 0
    for name in sorted(os.listdir(dump)):
        if not name.endswith('.job'):
            continue
        key = name[:-4]
        lines = [line.split() for line in open(os.path.join(dump, name)).read().splitlines() if line.strip()]
        source = open(os.path.join(dump, key + '.hlsl'), encoding='latin-1').read()
        if lines[0][0] == 'effect':
            plain = strip_effect(source)
            targets = [(entry, profile, []) for entry, profile in passes_of(source)]
        else:
            plain = source
            targets = [(words[1], words[2], [tuple(item.split('=', 1)) for item in words[3:]]) for words in lines]
        plain_path = os.path.join(scratch, key + '.plain.hlsl')
        open(plain_path, 'w', encoding='latin-1').write(plain)
        for entry, profile, defines in targets:
            output = os.path.join(OUTPUT, '%s.%s.%s.bin' % (key, entry, profile))
            if os.path.exists(output):
                continue
            print('compile %s %s %s %s' % (key, entry, profile, defines))
            if not compile_one(plain_path, entry, profile, defines, output):
                failures += 1
    print('done, %d failure(s)' % failures)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
