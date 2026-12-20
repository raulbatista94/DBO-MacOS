"""Build local GFx shader bytecode and a clang-compatible renderer copy."""
import os
from pathlib import Path
import re
import struct
import subprocess
import sys


def main(source, output, cxx, wine, prefix, compiler):
    source, output = Path(source), Path(output)
    output.mkdir(parents=True, exist_ok=True)
    text = source.read_text(encoding="latin-1")
    vertex = text.split("VertexShaderTextTable[", 1)[1].split("};", 1)[0]
    pixel = text.split("PixelShaderInitTable[", 1)[1].split("};", 1)[0]
    shaders = sorted({(name, "vs_3_0") for name in re.findall(r"\bp\w+Text\b", vertex)} |
                     {(name, "ps_3_0") for name in re.findall(r"\bpSource_PS_\w+\b", pixel)})
    if not shaders:
        raise ValueError("No GFx shaders found in the SDK renderer tables")

    header = source.parent / "ShadersD3D9/hlsl.cpp"
    extractor = output / "extract.cpp"
    extractor.write_text(f'#include <cstdio>\n#include <cstring>\n#include "{header.as_posix()}"\nint main() {{\n' +
                         "".join(f'  std::printf("%zu\\n%s", std::strlen({name}), {name});\n'
                                 for name, _ in shaders) + "}\n")
    executable = output / "extract"
    subprocess.run([cxx, extractor, "-o", executable], check=True)
    sources = subprocess.check_output([executable])
    compiled = []
    for name, profile in shaders:
        size, sources = sources.split(b"\n", 1)
        size = int(size)
        hlsl, sources = sources[:size], sources[size:]
        job = output / f"{name}.hlsl"
        binary = output / f"{name}.bin"
        job.write_bytes(hlsl)
        subprocess.run([wine, compiler, job, "main", profile, binary], check=True,
                       env=dict(os.environ, WINEPREFIX=prefix, WINEDEBUG="-all"))
        words = [f"0x{value:08x}" for (value,) in struct.iter_unpack("<I", binary.read_bytes())]
        compiled.append(f"static const DWORD Bytecode_{name}[] = {{{','.join(words)}}};\n")
    if sources:
        raise ValueError("Unexpected trailing shader extractor output")
    compiled.append("static const DWORD* FindGfxShader(const char* source) {\n")
    compiled.extend(f"    if (source == {name}) return Bytecode_{name};\n" for name, _ in shaders)
    compiled.append("    return nullptr;\n}\n")

    for kind in ("Vertex", "Pixel"):
        pattern = rf"(bool +Create{kind}Shader\(GPtr<[^\n]+\n) *\{{.*?\n    \}}"
        body = ("\\1    {\n"
                "        if (*pshaderPtr) return true;\n"
                "        const DWORD* code = FindGfxShader(pshaderText);\n"
                f"        return code && SUCCEEDED(pDevice->Create{kind}Shader(code, &pshaderPtr->GetRawRef()));\n"
                "    }")
        text, count = re.subn(pattern, body, text, flags=re.S)
        if count != 1:
            raise ValueError(f"Unsupported GFx {kind} shader initializer")
    # Dynamic filter shaders cannot use the static offline table.
    text = text.replace("VMCFlags = vmConfigFlags;", "FiltersSupported = 0;\n        VMCFlags = vmConfigFlags;")
    text = text.replace("#include <d3dx9.h>", '#include "gfx-d3d9-surface.h"')
    text = text.replace("D3DXLoadSurfaceFromMemory(", "GfxUploadSurface(")
    text = text.replace('#include "D3D9/D3D9BinaryShaders.cpp"', '#include "Shaders.inc"\n#include "D3D9/D3D9BinaryShaders.cpp"')
    (output / "Shaders.inc").write_text("".join(compiled))
    (output / "Renderer.cpp").write_text(text, encoding="latin-1")


if __name__ == "__main__":
    main(*sys.argv[1:])
