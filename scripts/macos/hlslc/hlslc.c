// Offline HLSL compiler used by the macOS port: a tiny Windows program that is run under Wine and calls
// d3dcompiler_47 (vkd3d-shader) to turn the client's embedded HLSL into Shader Model 1-3 byte code.
//   hlslc.exe <source file> <entry> <profile> <output file> [NAME=VALUE ...]
// The byte code (with its constant table) is what D3DXCompileShader of the macOS platform layer hands out.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ID3DBlob ID3DBlob;
typedef struct { const char* Name; const char* Definition; } D3D_SHADER_MACRO;
typedef struct ID3DBlobVtbl
{
	void* QueryInterface;
	void* AddRef;
	ULONG (WINAPI* Release)(ID3DBlob*);
	void* (WINAPI* GetBufferPointer)(ID3DBlob*);
	SIZE_T (WINAPI* GetBufferSize)(ID3DBlob*);
} ID3DBlobVtbl;
struct ID3DBlob { const ID3DBlobVtbl* lpVtbl; };

typedef HRESULT (WINAPI* CompileFunction)(const void*, SIZE_T, const char*, const D3D_SHADER_MACRO*, void*, const char*, const char*, UINT, UINT, ID3DBlob**, ID3DBlob**);

int main(int argc, char** argv)
{
	if (argc < 5)
	{
		fprintf(stderr, "usage: hlslc <source> <entry> <profile> <output> [NAME=VALUE ...]\n");
		return 2;
	}
	FILE* file = fopen(argv[1], "rb");
	if (!file) { fprintf(stderr, "cannot open %s\n", argv[1]); return 2; }
	fseek(file, 0, SEEK_END);
	long size = ftell(file);
	fseek(file, 0, SEEK_SET);
	char* source = (char*)malloc(size + 1);
	fread(source, 1, size, file);
	source[size] = 0;
	fclose(file);

	D3D_SHADER_MACRO defines[32];
	int count = 0;
	for (int index = 5; index < argc && count < 30; ++index)
	{
		char* equals = strchr(argv[index], '=');
		if (equals) { *equals = 0; defines[count].Name = argv[index]; defines[count].Definition = equals + 1; }
		else { defines[count].Name = argv[index]; defines[count].Definition = "1"; }
		++count;
	}
	defines[count].Name = NULL;
	defines[count].Definition = NULL;

	HMODULE library = LoadLibraryA("d3dcompiler_47.dll");
	if (!library) { fprintf(stderr, "no d3dcompiler_47\n"); return 3; }
	CompileFunction compile = (CompileFunction)GetProcAddress(library, "D3DCompile");
	ID3DBlob* code = NULL;
	ID3DBlob* errors = NULL;
	// flags: D3DCOMPILE_SKIP_OPTIMIZATION would keep every instruction, the default optimizer is kept (0)
	HRESULT result = compile(source, size, "shader.hlsl", defines, NULL, argv[2], argv[3], 0, 0, &code, &errors);
	if (errors)
		fwrite(errors->lpVtbl->GetBufferPointer(errors), 1, errors->lpVtbl->GetBufferSize(errors), stderr);
	if (FAILED(result) || !code)
	{
		fprintf(stderr, "compile failed 0x%08lx\n", (unsigned long)result);
		return 1;
	}
	FILE* out = fopen(argv[4], "wb");
	fwrite(code->lpVtbl->GetBufferPointer(code), 1, code->lpVtbl->GetBufferSize(code), out);
	fclose(out);
	return 0;
}
