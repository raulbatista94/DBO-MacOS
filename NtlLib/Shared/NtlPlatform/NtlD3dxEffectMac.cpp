//*****************************************************************************
// NtlD3dxEffectMac.cpp - D3DXCompileShader and ID3DXEffect for the macOS port
//
// There is no D3DX (and so no HLSL compiler) on macOS. The client's shaders are HLSL text compiled at run time, so
// they are compiled ahead of time instead: scripts/macos/build-shaders.py runs d3dcompiler_47 (vkd3d-shader) under
// Wine and writes Shader Model 3 byte code to DboClient/macos_shaders/<hash>.<entry>.<profile>.bin. This file
//   - D3DXCompileShader:  looks that byte code up (hash of source + defines + entry + profile),
//   - D3DXCreateEffect:   parses the effect text (globals, samplers, techniques, passes and their states) and runs
//                         the passes itself with the byte code of every pass; constants are placed through the
//                         constant table (CTAB) that the compiler stores in the byte code.
// A shader that is not in the cache fails like before (the callers disable the effect) and, with
// OPENDBO_DUMP_SHADERS=<dir>, is written to <dir> for build-shaders.py.
//*****************************************************************************
#if defined(__APPLE__)

#include "macos_shim/win32_client.h"
#include "../../../DboClient/Renderware/Include/d3dx9.h"

#include <mach-o/dyld.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{
	const HRESULT kInvalidData = (HRESULT)0x8876086C;	// D3DXERR_INVALIDDATA

	//=========================================================================
	// byte code cache
	//=========================================================================
	uint64_t HashBytes(const void* data, size_t size, uint64_t seed)
	{
		const unsigned char* bytes = static_cast<const unsigned char*>(data);
		uint64_t hash = seed;
		for (size_t index = 0; index < size; ++index)
		{
			hash ^= bytes[index];
			hash *= 1099511628211ull;
		}
		return hash;
	}

	std::string HashOf(const char* source, size_t length, const D3DXMACRO* defines)
	{
		uint64_t hash = HashBytes(source, length, 14695981039346656037ull);
		for (const D3DXMACRO* define = defines; define && define->Name; ++define)
		{
			hash = HashBytes("\n", 1, hash);
			hash = HashBytes(define->Name, strlen(define->Name), hash);
			hash = HashBytes("=", 1, hash);
			if (define->Definition)
				hash = HashBytes(define->Definition, strlen(define->Definition), hash);
		}
		char text[32];
		snprintf(text, sizeof(text), "%016llx", (unsigned long long)hash);
		return text;
	}

	bool DirectoryExists(const std::string& path)
	{
		struct stat info;
		return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
	}

	const std::string& ShaderDirectory()
	{
		static std::string directory;
		static bool resolved = false;
		if (resolved)
			return directory;
		resolved = true;
		if (const char* fromEnvironment = getenv("OPENDBO_SHADERS"))
			directory = fromEnvironment;
		if (directory.empty() || !DirectoryExists(directory))
		{
			char path[4096];
			uint32_t size = sizeof(path);
			if (_NSGetExecutablePath(path, &size) == 0)
			{
				std::string executable = path;
				const size_t slash = executable.rfind('/');
				if (slash != std::string::npos)
				{
					const std::string bundled = executable.substr(0, slash) + "/../Resources/shaders";
					if (DirectoryExists(bundled))
						directory = bundled;
				}
			}
		}
#ifdef DBO_SHADER_DIR
		if (directory.empty() || !DirectoryExists(directory))
			directory = DBO_SHADER_DIR;
#endif
		return directory;
	}

	std::string CacheFile(const std::string& hash, const std::string& entry, const std::string& profile)
	{
		return ShaderDirectory() + "/" + hash + "." + entry + "." + profile + ".bin";
	}

	bool ReadFile(const std::string& path, std::vector<char>& bytes)
	{
		FILE* file = fopen(path.c_str(), "rb");
		if (!file)
			return false;
		fseek(file, 0, SEEK_END);
		const long size = ftell(file);
		fseek(file, 0, SEEK_SET);
		bytes.resize(size > 0 ? size : 0);
		const bool ok = size > 0 && fread(bytes.data(), 1, size, file) == (size_t)size;
		fclose(file);
		return ok;
	}

	// a job for build-shaders.py: <hash>.hlsl (the source) and <hash>.job
	void DumpJob(const std::string& hash, const char* source, size_t length, const std::string& description)
	{
		const char* directory = getenv("OPENDBO_DUMP_SHADERS");
		if (!directory || !*directory)
			return;
		mkdir(directory, 0755);
		const std::string base = std::string(directory) + "/" + hash;
		if (FILE* file = fopen((base + ".hlsl").c_str(), "wb"))
		{
			fwrite(source, 1, length, file);
			fclose(file);
		}
		// an effect is one job for the whole text; shaders of one source (vertex and pixel entry, the same defines) share the key,
		// one line each
		if (FILE* file = fopen((base + ".job").c_str(), description.compare(0, 6, "effect") == 0 ? "wb" : "ab"))
		{
			fwrite(description.data(), 1, description.size(), file);
			fputc('\n', file);
			fclose(file);
		}
	}

	class Buffer : public ID3DXBuffer
	{
	public:
		explicit Buffer(const void* data, size_t size) : m_references(1), m_data(static_cast<const char*>(data), static_cast<const char*>(data) + size) {}
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, LPVOID*) override { return E_NOINTERFACE; }
		ULONG STDMETHODCALLTYPE AddRef() override { return ++m_references; }
		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG left = --m_references;
			if (left == 0)
				delete this;
			return left;
		}
		LPVOID STDMETHODCALLTYPE GetBufferPointer() override { return m_data.data(); }
		DWORD STDMETHODCALLTYPE GetBufferSize() override { return (DWORD)m_data.size(); }

	private:
		ULONG m_references;
		std::vector<char> m_data;
	};

	void SetErrorText(ID3DXBuffer** errors, const std::string& text)
	{
		if (errors)
			*errors = new Buffer(text.c_str(), text.size() + 1);
	}

	//=========================================================================
	// constant table (CTAB) of a Shader Model 1-3 byte code
	//=========================================================================
	struct ShaderConstant
	{
		std::string name;
		int registerSet;		// 0 bool, 1 int4, 2 float4, 3 sampler
		int registerIndex;
		int registerCount;
		int typeClass;			// 0 scalar, 1 vector, 2 matrix rows, 3 matrix columns
		int rows, columns, elements;
	};

	std::vector<ShaderConstant> ReadConstantTable(const std::vector<char>& code)
	{
		std::vector<ShaderConstant> constants;
		const uint32_t* tokens = reinterpret_cast<const uint32_t*>(code.data());
		const size_t count = code.size() / 4;
		size_t position = 1;
		while (position < count)
		{
			const uint32_t token = tokens[position];
			if ((token & 0xFFFF) == 0xFFFE)	// comment: length in the high half
			{
				const size_t length = (token >> 16) & 0x7FFF;
				if (position + 1 < count && tokens[position + 1] == 0x42415443 && position + 1 + length <= count)	// 'CTAB'
				{
					const char* base = reinterpret_cast<const char*>(&tokens[position + 2]);
					const size_t available = (length - 1) * 4;
					struct Header { uint32_t size, creator, version, constantCount, constantInfo, flags, target; };
					struct Info { uint32_t name; uint16_t registerSet, registerIndex, registerCount, reserved; uint32_t typeInfo, defaultValue; };
					struct Type { uint16_t typeClass, type, rows, columns, elements, structMembers; uint32_t structInfo; };
					Header header;
					if (available < sizeof(header))
						return constants;
					memcpy(&header, base, sizeof(header));
					for (uint32_t index = 0; index < header.constantCount; ++index)
					{
						Info info;
						const size_t infoOffset = header.constantInfo + index * sizeof(Info);
						if (infoOffset + sizeof(info) > available)
							break;
						memcpy(&info, base + infoOffset, sizeof(info));
						Type type = {};
						if (info.typeInfo + sizeof(type) <= available)
							memcpy(&type, base + info.typeInfo, sizeof(type));
						ShaderConstant constant;
						constant.name = info.name < available ? std::string(base + info.name) : std::string();
						constant.registerSet = info.registerSet;
						constant.registerIndex = info.registerIndex;
						constant.registerCount = info.registerCount;
						constant.typeClass = type.typeClass;
						constant.rows = type.rows ? type.rows : 1;
						constant.columns = type.columns ? type.columns : 1;
						constant.elements = type.elements ? type.elements : 1;
						constants.push_back(constant);
					}
					return constants;
				}
				position += 1 + length;
			}
			else if (token == 0x0000FFFF)	// end
				break;
			else
				++position;
		}
		return constants;
	}

	//=========================================================================
	// effect text
	//=========================================================================
	std::string StripComments(const std::string& text)
	{
		std::string result;
		result.reserve(text.size());
		for (size_t index = 0; index < text.size(); ++index)
		{
			if (text[index] == '/' && index + 1 < text.size() && text[index + 1] == '/')
			{
				while (index < text.size() && text[index] != '\n')
					++index;
				result += '\n';
			}
			else if (text[index] == '/' && index + 1 < text.size() && text[index + 1] == '*')
			{
				index += 2;
				while (index + 1 < text.size() && !(text[index] == '*' && text[index + 1] == '/'))
					++index;
				++index;
				result += ' ';
			}
			else
				result += text[index];
		}
		return result;
	}

	std::string Trim(const std::string& text)
	{
		size_t first = 0, last = text.size();
		while (first < last && isspace((unsigned char)text[first])) ++first;
		while (last > first && isspace((unsigned char)text[last - 1])) --last;
		return text.substr(first, last - first);
	}

	std::string Lower(std::string text)
	{
		for (char& letter : text)
			letter = (char)tolower((unsigned char)letter);
		return text;
	}

	bool IsWordCharacter(char letter) { return isalnum((unsigned char)letter) || letter == '_'; }

	// the position just after the } that closes the { at `open`
	size_t MatchBrace(const std::string& text, size_t open)
	{
		int depth = 0;
		for (size_t index = open; index < text.size(); ++index)
		{
			if (text[index] == '{') ++depth;
			else if (text[index] == '}' && --depth == 0) return index + 1;
		}
		return text.size();
	}

	std::vector<std::string> Words(const std::string& text)
	{
		std::vector<std::string> words;
		size_t index = 0;
		while (index < text.size())
		{
			if (isspace((unsigned char)text[index])) { ++index; continue; }
			size_t end = index;
			if (IsWordCharacter(text[index]) || text[index] == '.')
			{
				while (end < text.size() && (IsWordCharacter(text[end]) || text[end] == '.')) ++end;
			}
			else
				end = index + 1;
			words.push_back(text.substr(index, end - index));
			index = end;
		}
		return words;
	}

	//=========================================================================
	// render / sampler state tables
	//=========================================================================
	enum StateKind { kBool, kInteger, kBlend, kBlendOp, kCull, kCompare, kStencilOp, kFill, kFloat };

	struct StateInfo { const char* name; DWORD state; StateKind kind; };

	const StateInfo kRenderStates[] = {
		{ "zenable", D3DRS_ZENABLE, kInteger }, { "zwriteenable", D3DRS_ZWRITEENABLE, kBool }, { "zfunc", D3DRS_ZFUNC, kCompare },
		{ "alphatestenable", D3DRS_ALPHATESTENABLE, kBool }, { "alpharef", D3DRS_ALPHAREF, kInteger }, { "alphafunc", D3DRS_ALPHAFUNC, kCompare },
		{ "cullmode", D3DRS_CULLMODE, kCull }, { "alphablendenable", D3DRS_ALPHABLENDENABLE, kBool },
		{ "blendop", D3DRS_BLENDOP, kBlendOp }, { "srcblend", D3DRS_SRCBLEND, kBlend }, { "destblend", D3DRS_DESTBLEND, kBlend },
		{ "separatealphablendenable", D3DRS_SEPARATEALPHABLENDENABLE, kBool }, { "blendopalpha", D3DRS_BLENDOPALPHA, kBlendOp },
		{ "srcblendalpha", D3DRS_SRCBLENDALPHA, kBlend }, { "destblendalpha", D3DRS_DESTBLENDALPHA, kBlend },
		{ "srgbwriteenable", D3DRS_SRGBWRITEENABLE, kBool }, { "stencilenable", D3DRS_STENCILENABLE, kBool },
		{ "stencilfail", D3DRS_STENCILFAIL, kStencilOp }, { "stencilzfail", D3DRS_STENCILZFAIL, kStencilOp }, { "stencilpass", D3DRS_STENCILPASS, kStencilOp },
		{ "stencilfunc", D3DRS_STENCILFUNC, kCompare }, { "stencilref", D3DRS_STENCILREF, kInteger },
		{ "stencilmask", D3DRS_STENCILMASK, kInteger }, { "stencilwritemask", D3DRS_STENCILWRITEMASK, kInteger },
		{ "twosidedstencilmode", D3DRS_TWOSIDEDSTENCILMODE, kBool }, { "ccw_stencilfail", D3DRS_CCW_STENCILFAIL, kStencilOp },
		{ "ccw_stencilzfail", D3DRS_CCW_STENCILZFAIL, kStencilOp }, { "ccw_stencilpass", D3DRS_CCW_STENCILPASS, kStencilOp },
		{ "ccw_stencilfunc", D3DRS_CCW_STENCILFUNC, kCompare },
		{ "fogenable", D3DRS_FOGENABLE, kBool }, { "scissortestenable", D3DRS_SCISSORTESTENABLE, kBool },
		{ "colorwriteenable", D3DRS_COLORWRITEENABLE, kInteger }, { "colorwriteenable1", D3DRS_COLORWRITEENABLE1, kInteger },
		{ "colorwriteenable2", D3DRS_COLORWRITEENABLE2, kInteger }, { "colorwriteenable3", D3DRS_COLORWRITEENABLE3, kInteger },
		{ "fillmode", D3DRS_FILLMODE, kFill }, { "depthbias", D3DRS_DEPTHBIAS, kFloat }, { "slopescaledepthbias", D3DRS_SLOPESCALEDEPTHBIAS, kFloat },
		{ "lighting", D3DRS_LIGHTING, kBool }, { "specularenable", D3DRS_SPECULARENABLE, kBool }, { "clipping", D3DRS_CLIPPING, kBool },
	};

	struct NamedValue { const char* name; DWORD value; };

	const NamedValue kBlends[] = {
		{ "zero", D3DBLEND_ZERO }, { "one", D3DBLEND_ONE }, { "srccolor", D3DBLEND_SRCCOLOR }, { "invsrccolor", D3DBLEND_INVSRCCOLOR },
		{ "srcalpha", D3DBLEND_SRCALPHA }, { "invsrcalpha", D3DBLEND_INVSRCALPHA }, { "destalpha", D3DBLEND_DESTALPHA },
		{ "invdestalpha", D3DBLEND_INVDESTALPHA }, { "destcolor", D3DBLEND_DESTCOLOR }, { "invdestcolor", D3DBLEND_INVDESTCOLOR },
		{ "srcalphasat", D3DBLEND_SRCALPHASAT }, { "blendfactor", D3DBLEND_BLENDFACTOR }, { "invblendfactor", D3DBLEND_INVBLENDFACTOR } };
	const NamedValue kBlendOps[] = { { "add", D3DBLENDOP_ADD }, { "subtract", D3DBLENDOP_SUBTRACT }, { "revsubtract", D3DBLENDOP_REVSUBTRACT },
		{ "min", D3DBLENDOP_MIN }, { "max", D3DBLENDOP_MAX } };
	const NamedValue kCulls[] = { { "none", D3DCULL_NONE }, { "cw", D3DCULL_CW }, { "ccw", D3DCULL_CCW } };
	const NamedValue kCompares[] = { { "never", D3DCMP_NEVER }, { "less", D3DCMP_LESS }, { "equal", D3DCMP_EQUAL }, { "lessequal", D3DCMP_LESSEQUAL },
		{ "greater", D3DCMP_GREATER }, { "notequal", D3DCMP_NOTEQUAL }, { "greaterequal", D3DCMP_GREATEREQUAL }, { "always", D3DCMP_ALWAYS } };
	const NamedValue kStencilOps[] = { { "keep", D3DSTENCILOP_KEEP }, { "zero", D3DSTENCILOP_ZERO }, { "replace", D3DSTENCILOP_REPLACE },
		{ "incrsat", D3DSTENCILOP_INCRSAT }, { "decrsat", D3DSTENCILOP_DECRSAT }, { "invert", D3DSTENCILOP_INVERT },
		{ "incr", D3DSTENCILOP_INCR }, { "decr", D3DSTENCILOP_DECR } };
	const NamedValue kFills[] = { { "point", D3DFILL_POINT }, { "wireframe", D3DFILL_WIREFRAME }, { "solid", D3DFILL_SOLID } };
	const NamedValue kAddresses[] = { { "wrap", D3DTADDRESS_WRAP }, { "mirror", D3DTADDRESS_MIRROR }, { "clamp", D3DTADDRESS_CLAMP },
		{ "border", D3DTADDRESS_BORDER }, { "mirroronce", D3DTADDRESS_MIRRORONCE } };
	const NamedValue kFilters[] = { { "none", D3DTEXF_NONE }, { "point", D3DTEXF_POINT }, { "linear", D3DTEXF_LINEAR }, { "anisotropic", D3DTEXF_ANISOTROPIC } };

	template <size_t Count>
	bool FindNamed(const NamedValue (&table)[Count], const std::string& name, DWORD& value)
	{
		for (const NamedValue& entry : table)
			if (name == entry.name) { value = entry.value; return true; }
		return false;
	}

	bool ParseBool(const std::string& text, DWORD& value)
	{
		if (text == "true") { value = TRUE; return true; }
		if (text == "false") { value = FALSE; return true; }
		return false;
	}

	bool ParseNumber(const std::string& text, DWORD& value)
	{
		char* end = nullptr;
		const unsigned long parsed = strtoul(text.c_str(), &end, 0);
		if (end == text.c_str() || *end)
			return false;
		value = (DWORD)parsed;
		return true;
	}

	bool ParseStateValue(StateKind kind, const std::string& rawText, DWORD& value)
	{
		const std::string text = Lower(Trim(rawText));
		if (kind == kFloat)
		{
			const float number = (float)atof(text.c_str());
			memcpy(&value, &number, sizeof(value));
			return true;
		}
		if (ParseNumber(text, value))
			return true;
		switch (kind)
		{
		case kBool: return ParseBool(text, value);
		case kInteger: return ParseBool(text, value);
		case kBlend: return FindNamed(kBlends, text, value);
		case kBlendOp: return FindNamed(kBlendOps, text, value);
		case kCull: return FindNamed(kCulls, text, value);
		case kCompare: return FindNamed(kCompares, text, value);
		case kStencilOp: return FindNamed(kStencilOps, text, value);
		case kFill: return FindNamed(kFills, text, value);
		default: return false;
		}
	}

	const D3DSAMPLERSTATETYPE kSamplerStates[] = { D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV, D3DSAMP_ADDRESSW, D3DSAMP_MAGFILTER, D3DSAMP_MINFILTER,
		D3DSAMP_MIPFILTER, D3DSAMP_SRGBTEXTURE, D3DSAMP_MAXANISOTROPY, D3DSAMP_MIPMAPLODBIAS };

	//=========================================================================
	// effect object
	//=========================================================================
	struct Parameter
	{
		std::string name;
		bool isTexture = false;
		int rows = 1, columns = 1, elements = 1;
		std::vector<float> values;			// elements * rows * columns, row-major
		IDirect3DBaseTexture9* texture = nullptr;
	};

	struct SamplerDeclaration
	{
		std::string name;
		std::string textureParameter;
		std::vector<std::pair<D3DSAMPLERSTATETYPE, DWORD>> states;
	};

	struct Pass
	{
		std::string name;
		std::string vertexEntry, pixelEntry;
		std::vector<std::pair<DWORD, DWORD>> renderStates;
		std::vector<std::pair<DWORD, std::string>> samplerAssignments;	// Sampler[stage] = (declaration)
		IDirect3DVertexShader9* vertexShader = nullptr;
		IDirect3DPixelShader9* pixelShader = nullptr;
		std::vector<ShaderConstant> vertexConstants, pixelConstants;
	};

	struct Technique
	{
		std::string name;
		std::vector<Pass> passes;
	};

	class Effect : public ID3DXEffect
	{
	public:
		Effect(IDirect3DDevice9* device) : m_references(1), m_device(device) { m_device->AddRef(); }
		~Effect()
		{
			for (Technique& technique : m_techniques)
				for (Pass& pass : technique.passes)
				{
					if (pass.vertexShader) pass.vertexShader->Release();
					if (pass.pixelShader) pass.pixelShader->Release();
				}
			for (auto& parameter : m_parameters)
				if (parameter->texture) parameter->texture->Release();
			m_device->Release();
		}

		bool Build(const char* source, size_t length, const D3DXMACRO* defines, std::string& error);

		// IUnknown
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, LPVOID*) override { return E_NOINTERFACE; }
		ULONG STDMETHODCALLTYPE AddRef() override { return ++m_references; }
		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG left = --m_references;
			if (left == 0)
				delete this;
			return left;
		}

		// descriptors
		HRESULT STDMETHODCALLTYPE GetDesc(D3DXEFFECT_DESC*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetParameterDesc(D3DXHANDLE, D3DXPARAMETER_DESC*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetTechniqueDesc(D3DXHANDLE, D3DXTECHNIQUE_DESC*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetPassDesc(D3DXHANDLE, D3DXPASS_DESC*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetFunctionDesc(D3DXHANDLE, D3DXFUNCTION_DESC*) override { return E_NOTIMPL; }

		// handles
		D3DXHANDLE STDMETHODCALLTYPE GetParameter(D3DXHANDLE, UINT index) override
		{
			return index < m_parameters.size() ? m_parameters[index]->name.c_str() : nullptr;
		}
		D3DXHANDLE STDMETHODCALLTYPE GetParameterByName(D3DXHANDLE, LPCSTR name) override
		{
			Parameter* parameter = name ? Find(name) : nullptr;
			return parameter ? parameter->name.c_str() : nullptr;
		}
		D3DXHANDLE STDMETHODCALLTYPE GetParameterBySemantic(D3DXHANDLE, LPCSTR) override { return nullptr; }
		D3DXHANDLE STDMETHODCALLTYPE GetParameterElement(D3DXHANDLE, UINT) override { return nullptr; }
		D3DXHANDLE STDMETHODCALLTYPE GetTechnique(UINT index) override
		{
			return index < m_techniques.size() ? m_techniques[index].name.c_str() : nullptr;
		}
		D3DXHANDLE STDMETHODCALLTYPE GetTechniqueByName(LPCSTR name) override
		{
			const int index = FindTechnique(name);
			return index >= 0 ? m_techniques[index].name.c_str() : nullptr;
		}
		D3DXHANDLE STDMETHODCALLTYPE GetPass(D3DXHANDLE technique, UINT index) override
		{
			const int found = FindTechnique(technique);
			if (found < 0 || index >= m_techniques[found].passes.size())
				return nullptr;
			return m_techniques[found].passes[index].name.c_str();
		}
		D3DXHANDLE STDMETHODCALLTYPE GetPassByName(D3DXHANDLE technique, LPCSTR name) override
		{
			const int found = FindTechnique(technique);
			if (found < 0 || !name)
				return nullptr;
			for (Pass& pass : m_techniques[found].passes)
				if (pass.name == name)
					return pass.name.c_str();
			return nullptr;
		}
		D3DXHANDLE STDMETHODCALLTYPE GetFunction(UINT) override { return nullptr; }
		D3DXHANDLE STDMETHODCALLTYPE GetFunctionByName(LPCSTR) override { return nullptr; }
		D3DXHANDLE STDMETHODCALLTYPE GetAnnotation(D3DXHANDLE, UINT) override { return nullptr; }
		D3DXHANDLE STDMETHODCALLTYPE GetAnnotationByName(D3DXHANDLE, LPCSTR) override { return nullptr; }

		// values
		HRESULT STDMETHODCALLTYPE SetValue(D3DXHANDLE handle, LPCVOID data, UINT bytes) override
		{
			return StoreFloats(handle, static_cast<const float*>(data), bytes / sizeof(float));
		}
		HRESULT STDMETHODCALLTYPE GetValue(D3DXHANDLE, LPVOID, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetBool(D3DXHANDLE handle, BOOL value) override { const float number = value ? 1.0f : 0.0f; return StoreFloats(handle, &number, 1); }
		HRESULT STDMETHODCALLTYPE GetBool(D3DXHANDLE, BOOL*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetBoolArray(D3DXHANDLE, CONST BOOL*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetBoolArray(D3DXHANDLE, BOOL*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetInt(D3DXHANDLE handle, INT value) override { const float number = (float)value; return StoreFloats(handle, &number, 1); }
		HRESULT STDMETHODCALLTYPE GetInt(D3DXHANDLE, INT*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetIntArray(D3DXHANDLE, CONST INT*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetIntArray(D3DXHANDLE, INT*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetFloat(D3DXHANDLE handle, FLOAT value) override { return StoreFloats(handle, &value, 1); }
		HRESULT STDMETHODCALLTYPE GetFloat(D3DXHANDLE handle, FLOAT* value) override
		{
			Parameter* parameter = Resolve(handle);
			if (!parameter || parameter->values.empty() || !value) return D3DERR_INVALIDCALL;
			*value = parameter->values[0];
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE SetFloatArray(D3DXHANDLE handle, CONST FLOAT* values, UINT count) override { return StoreFloats(handle, values, count); }
		HRESULT STDMETHODCALLTYPE GetFloatArray(D3DXHANDLE, FLOAT*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetVector(D3DXHANDLE handle, CONST D3DXVECTOR4* vector) override
		{
			return StoreFloats(handle, reinterpret_cast<const float*>(vector), 4);
		}
		HRESULT STDMETHODCALLTYPE GetVector(D3DXHANDLE, D3DXVECTOR4*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetVectorArray(D3DXHANDLE handle, CONST D3DXVECTOR4* vectors, UINT count) override
		{
			// an array of float3 / float2 elements takes the leading components of each vector
			Parameter* parameter = Resolve(handle);
			if (!parameter) return D3DERR_INVALIDCALL;
			const float* source = reinterpret_cast<const float*>(vectors);
			const int stride = parameter->rows * parameter->columns;
			for (UINT element = 0; element < count && (int)element < parameter->elements; ++element)
				for (int component = 0; component < stride && component < 4; ++component)
					parameter->values[element * stride + component] = source[element * 4 + component];
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE GetVectorArray(D3DXHANDLE, D3DXVECTOR4*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetMatrix(D3DXHANDLE handle, CONST D3DXMATRIX* matrix) override
		{
			return StoreFloats(handle, reinterpret_cast<const float*>(matrix), 16);
		}
		HRESULT STDMETHODCALLTYPE GetMatrix(D3DXHANDLE, D3DXMATRIX*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetMatrixArray(D3DXHANDLE handle, CONST D3DXMATRIX* matrices, UINT count) override
		{
			return StoreFloats(handle, reinterpret_cast<const float*>(matrices), count * 16);
		}
		HRESULT STDMETHODCALLTYPE GetMatrixArray(D3DXHANDLE, D3DXMATRIX*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetMatrixPointerArray(D3DXHANDLE, CONST D3DXMATRIX**, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetMatrixPointerArray(D3DXHANDLE, D3DXMATRIX**, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetMatrixTranspose(D3DXHANDLE handle, CONST D3DXMATRIX* matrix) override
		{
			D3DXMATRIX transposed;
			for (int row = 0; row < 4; ++row)
				for (int column = 0; column < 4; ++column)
					transposed.m[row][column] = matrix->m[column][row];
			return StoreFloats(handle, &transposed.m[0][0], 16);
		}
		HRESULT STDMETHODCALLTYPE GetMatrixTranspose(D3DXHANDLE, D3DXMATRIX*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetMatrixTransposeArray(D3DXHANDLE, CONST D3DXMATRIX*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetMatrixTransposeArray(D3DXHANDLE, D3DXMATRIX*, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetMatrixTransposePointerArray(D3DXHANDLE, CONST D3DXMATRIX**, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetMatrixTransposePointerArray(D3DXHANDLE, D3DXMATRIX**, UINT) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetString(D3DXHANDLE, LPCSTR) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetString(D3DXHANDLE, LPCSTR*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetTexture(D3DXHANDLE handle, LPDIRECT3DBASETEXTURE9 texture) override
		{
			Parameter* parameter = Resolve(handle);
			if (!parameter) return D3DERR_INVALIDCALL;
			if (texture) texture->AddRef();
			if (parameter->texture) parameter->texture->Release();
			parameter->texture = texture;
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE GetTexture(D3DXHANDLE handle, LPDIRECT3DBASETEXTURE9* texture) override
		{
			Parameter* parameter = Resolve(handle);
			if (!parameter || !texture) return D3DERR_INVALIDCALL;
			*texture = parameter->texture;
			if (*texture) (*texture)->AddRef();
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE GetPixelShader(D3DXHANDLE, LPDIRECT3DPIXELSHADER9*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetVertexShader(D3DXHANDLE, LPDIRECT3DVERTEXSHADER9*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetArrayRange(D3DXHANDLE, UINT, UINT) override { return D3D_OK; }

		// effect
		HRESULT STDMETHODCALLTYPE GetPool(LPD3DXEFFECTPOOL*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetTechnique(D3DXHANDLE handle) override
		{
			const int found = FindTechnique(handle);
			if (found < 0) return D3DERR_INVALIDCALL;
			m_current = found;
			return D3D_OK;
		}
		D3DXHANDLE STDMETHODCALLTYPE GetCurrentTechnique() override
		{
			return m_current >= 0 ? m_techniques[m_current].name.c_str() : nullptr;
		}
		HRESULT STDMETHODCALLTYPE ValidateTechnique(D3DXHANDLE handle) override { return FindTechnique(handle) >= 0 ? D3D_OK : D3DERR_INVALIDCALL; }
		HRESULT STDMETHODCALLTYPE FindNextValidTechnique(D3DXHANDLE, D3DXHANDLE*) override { return E_NOTIMPL; }
		BOOL STDMETHODCALLTYPE IsParameterUsed(D3DXHANDLE, D3DXHANDLE) override { return TRUE; }

		HRESULT STDMETHODCALLTYPE Begin(UINT* passes, DWORD) override
		{
			if (m_current < 0 || m_active) return D3DERR_INVALIDCALL;
			m_active = true;
			m_activePass = -1;
			if (getenv("OPENDBO_TRACE_SHADER") && m_traced++ < 3)
				fprintf(stderr, "[OpenDBO effect] Begin technique %s (%zu pass(es))\n", m_techniques[m_current].name.c_str(), m_techniques[m_current].passes.size());
			SaveState();
			if (passes) *passes = (UINT)m_techniques[m_current].passes.size();
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE BeginPass(UINT index) override
		{
			if (!m_active || index >= m_techniques[m_current].passes.size()) return D3DERR_INVALIDCALL;
			m_activePass = (int)index;
			Pass& pass = m_techniques[m_current].passes[index];
			m_device->SetVertexShader(pass.vertexShader);
			m_device->SetPixelShader(pass.pixelShader);
			for (const auto& state : pass.renderStates)
				m_device->SetRenderState((D3DRENDERSTATETYPE)state.first, state.second);
			Apply(pass);
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE CommitChanges() override
		{
			if (!m_active || m_activePass < 0) return D3DERR_INVALIDCALL;
			Apply(m_techniques[m_current].passes[m_activePass]);
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE EndPass() override { m_activePass = -1; return D3D_OK; }
		HRESULT STDMETHODCALLTYPE End() override
		{
			if (!m_active) return D3DERR_INVALIDCALL;
			RestoreState();
			m_active = false;
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE GetDevice(LPDIRECT3DDEVICE9* device) override
		{
			if (!device) return D3DERR_INVALIDCALL;
			*device = m_device;
			m_device->AddRef();
			return D3D_OK;
		}
		HRESULT STDMETHODCALLTYPE OnLostDevice() override { return D3D_OK; }
		HRESULT STDMETHODCALLTYPE OnResetDevice() override { return D3D_OK; }
		HRESULT STDMETHODCALLTYPE SetStateManager(LPD3DXEFFECTSTATEMANAGER) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetStateManager(LPD3DXEFFECTSTATEMANAGER*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE BeginParameterBlock() override { return E_NOTIMPL; }
		D3DXHANDLE STDMETHODCALLTYPE EndParameterBlock() override { return nullptr; }
		HRESULT STDMETHODCALLTYPE ApplyParameterBlock(D3DXHANDLE) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE DeleteParameterBlock(D3DXHANDLE) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE CloneEffect(LPDIRECT3DDEVICE9, ID3DXEffect**) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetRawValue(D3DXHANDLE handle, LPCVOID data, UINT offset, UINT bytes) override
		{
			Parameter* parameter = Resolve(handle);
			if (!parameter || offset % sizeof(float) || bytes % sizeof(float)) return D3DERR_INVALIDCALL;
			const size_t first = offset / sizeof(float);
			if (first + bytes / sizeof(float) > parameter->values.size()) return D3DERR_INVALIDCALL;
			memcpy(parameter->values.data() + first, data, bytes);
			return D3D_OK;
		}

	private:
		Parameter* Find(const std::string& name)
		{
			auto found = m_parameterByName.find(name);
			return found == m_parameterByName.end() ? nullptr : found->second;
		}
		Parameter* Resolve(D3DXHANDLE handle) { return handle ? Find(handle) : nullptr; }
		int FindTechnique(const char* name) const
		{
			if (!name) return -1;
			for (size_t index = 0; index < m_techniques.size(); ++index)
				if (m_techniques[index].name == name)
					return (int)index;
			return -1;
		}
		HRESULT StoreFloats(D3DXHANDLE handle, const float* values, size_t count)
		{
			Parameter* parameter = Resolve(handle);
			if (!parameter || parameter->isTexture) return D3DERR_INVALIDCALL;
			const size_t room = parameter->values.size();
			memcpy(parameter->values.data(), values, std::min(count, room) * sizeof(float));
			return D3D_OK;
		}

		void ParseGlobals(const std::string& text);
		void ParseSamplers(const std::string& text);
		bool ParseTechniques(const std::string& text, std::string& error);
		bool CreateShaders(const std::string& hash, std::string& error);
		void Apply(Pass& pass);
		const SamplerDeclaration* FindSampler(const std::string& name) const;
		void ApplySampler(DWORD stage, const SamplerDeclaration* declaration);
		void UploadConstants(const std::vector<ShaderConstant>& constants, bool vertex);
		void SaveState();
		void RestoreState();

		ULONG m_references;
		IDirect3DDevice9* m_device;
		std::vector<std::unique_ptr<Parameter>> m_parameters;
		std::map<std::string, Parameter*> m_parameterByName;
		std::vector<SamplerDeclaration> m_samplers;
		std::vector<Technique> m_techniques;
		int m_current = -1;
		bool m_active = false;
		int m_activePass = -1;
		int m_traced = 0;

		// what Begin saved and End puts back
		struct SavedSampler { DWORD sampler; IDirect3DBaseTexture9* texture; DWORD states[sizeof(kSamplerStates) / sizeof(kSamplerStates[0])]; };
		std::vector<std::pair<DWORD, DWORD>> m_savedRenderStates;
		std::vector<SavedSampler> m_savedSamplers;
		IDirect3DVertexShader9* m_savedVertexShader = nullptr;
		IDirect3DPixelShader9* m_savedPixelShader = nullptr;
	};

	void Effect::ParseGlobals(const std::string& text)
	{
		// globals are the declarations at brace depth 0: "<type> <name>[N] [: semantic] [= value];"
		int depth = 0;
		size_t statementStart = 0;
		for (size_t index = 0; index < text.size(); ++index)
		{
			const char letter = text[index];
			if (letter == '{') { ++depth; }
			else if (letter == '}') { if (--depth == 0) statementStart = index + 1; }
			else if (letter == ';' && depth == 0)
			{
				const std::string statement = Trim(text.substr(statementStart, index - statementStart));
				statementStart = index + 1;
				std::vector<std::string> words = Words(statement);
				if (words.size() < 2) continue;
				size_t position = 0;
				if (words[0] == "uniform") ++position;
				if (position + 1 >= words.size() || words[position] == "static" || words[position] == "const" || words[position] == "struct")
					continue;
				const std::string type = words[position];
				const std::string name = words[position + 1];
				if (!isalpha((unsigned char)name[0]) && name[0] != '_') continue;
				auto parameter = std::make_unique<Parameter>();
				parameter->name = name;
				if (type.compare(0, 7, "texture") == 0)
					parameter->isTexture = true;
				else if (type.compare(0, 7, "sampler") == 0)
					continue;
				else
				{
					// float, float2..4, float4x4, int, bool (the base type is ignored)
					const size_t digit = type.find_first_of("1234");
					if (digit != std::string::npos)
					{
						parameter->rows = 1;
						parameter->columns = type[digit] - '0';
						if (digit + 2 < type.size() && type[digit + 1] == 'x')
						{
							parameter->rows = type[digit] - '0';
							parameter->columns = type[digit + 2] - '0';
						}
					}
					if (words.size() > position + 4 && words[position + 2] == "[")
						parameter->elements = std::max(1, atoi(words[position + 3].c_str()));
					parameter->values.assign((size_t)parameter->elements * parameter->rows * parameter->columns, 0.0f);
				}
				m_parameterByName[parameter->name] = parameter.get();
				m_parameters.push_back(std::move(parameter));
			}
		}
	}

	void Effect::ParseSamplers(const std::string& text)
	{
		size_t position = 0;
		while (true)
		{
			size_t found = text.find("sampler", position);
			if (found == std::string::npos) break;
			position = found + 7;
			if (found > 0 && IsWordCharacter(text[found - 1])) continue;
			size_t cursor = position;
			while (cursor < text.size() && IsWordCharacter(text[cursor])) ++cursor;	// 2D / 3D / CUBE
			while (cursor < text.size() && isspace((unsigned char)text[cursor])) ++cursor;
			size_t nameEnd = cursor;
			while (nameEnd < text.size() && IsWordCharacter(text[nameEnd])) ++nameEnd;
			if (nameEnd == cursor) continue;
			SamplerDeclaration declaration;
			declaration.name = text.substr(cursor, nameEnd - cursor);
			cursor = nameEnd;
			while (cursor < text.size() && isspace((unsigned char)text[cursor])) ++cursor;
			if (cursor < text.size() && text[cursor] == ':')	// ": register(s0)"
			{
				const size_t shut = text.find(')', cursor);
				cursor = shut == std::string::npos ? text.size() : shut + 1;
				while (cursor < text.size() && isspace((unsigned char)text[cursor])) ++cursor;
			}
			if (cursor < text.size() && text[cursor] == '=')	// sampler name = sampler_state { ... };
			{
				++cursor;
				while (cursor < text.size() && isspace((unsigned char)text[cursor])) ++cursor;
				while (cursor < text.size() && IsWordCharacter(text[cursor])) ++cursor;
				while (cursor < text.size() && isspace((unsigned char)text[cursor])) ++cursor;
			}
			if (cursor >= text.size() || text[cursor] != '{')
			{
				m_samplers.push_back(declaration);	// "sampler name;": no states, the texture comes from the device
				continue;
			}
			const size_t close = MatchBrace(text, cursor);
			const std::string body = text.substr(cursor + 1, close - cursor - 2);
			position = close;
			size_t start = 0;
			while (start < body.size())
			{
				size_t end = body.find(';', start);
				if (end == std::string::npos) end = body.size();
				const std::string statement = body.substr(start, end - start);
				start = end + 1;
				const size_t equals = statement.find('=');
				if (equals == std::string::npos) continue;
				const std::string key = Lower(Trim(statement.substr(0, equals)));
				std::string value = Trim(statement.substr(equals + 1));
				if (key == "texture")
				{
					const size_t open = value.find('<'), shut = value.find('>');
					if (open != std::string::npos && shut != std::string::npos)
						declaration.textureParameter = Trim(value.substr(open + 1, shut - open - 1));
					continue;
				}
				value = Lower(value);
				DWORD number = 0;
				if (key == "addressu" && FindNamed(kAddresses, value, number)) declaration.states.push_back({ D3DSAMP_ADDRESSU, number });
				else if (key == "addressv" && FindNamed(kAddresses, value, number)) declaration.states.push_back({ D3DSAMP_ADDRESSV, number });
				else if (key == "addressw" && FindNamed(kAddresses, value, number)) declaration.states.push_back({ D3DSAMP_ADDRESSW, number });
				else if (key == "minfilter" && FindNamed(kFilters, value, number)) declaration.states.push_back({ D3DSAMP_MINFILTER, number });
				else if (key == "magfilter" && FindNamed(kFilters, value, number)) declaration.states.push_back({ D3DSAMP_MAGFILTER, number });
				else if (key == "mipfilter" && FindNamed(kFilters, value, number)) declaration.states.push_back({ D3DSAMP_MIPFILTER, number });
				else if (key == "srgbtexture" && ParseBool(value, number)) declaration.states.push_back({ D3DSAMP_SRGBTEXTURE, number });
				else if (key == "maxanisotropy" && ParseNumber(value, number)) declaration.states.push_back({ D3DSAMP_MAXANISOTROPY, number });
			}
			m_samplers.push_back(declaration);
		}
	}

	bool Effect::ParseTechniques(const std::string& text, std::string& error)
	{
		size_t position = 0;
		while (true)
		{
			const size_t found = text.find("technique", position);
			if (found == std::string::npos) break;
			position = found + 9;
			if (found > 0 && IsWordCharacter(text[found - 1])) continue;
			size_t cursor = position;
			while (cursor < text.size() && isspace((unsigned char)text[cursor])) ++cursor;
			size_t nameEnd = cursor;
			while (nameEnd < text.size() && IsWordCharacter(text[nameEnd])) ++nameEnd;
			const size_t open = text.find('{', nameEnd);
			if (nameEnd == cursor || open == std::string::npos) continue;
			Technique technique;
			technique.name = text.substr(cursor, nameEnd - cursor);
			const size_t close = MatchBrace(text, open);
			const std::string body = text.substr(open + 1, close - open - 2);
			position = close;
			size_t passPosition = 0;
			while (true)
			{
				const size_t passFound = body.find("pass", passPosition);
				if (passFound == std::string::npos) break;
				passPosition = passFound + 4;
				if (passFound > 0 && IsWordCharacter(body[passFound - 1])) continue;
				size_t passCursor = passPosition;
				while (passCursor < body.size() && isspace((unsigned char)body[passCursor])) ++passCursor;
				size_t passNameEnd = passCursor;
				while (passNameEnd < body.size() && IsWordCharacter(body[passNameEnd])) ++passNameEnd;
				const size_t passOpen = body.find('{', passNameEnd);
				if (passNameEnd == passCursor || passOpen == std::string::npos) continue;
				Pass pass;
				pass.name = body.substr(passCursor, passNameEnd - passCursor);
				const size_t passClose = MatchBrace(body, passOpen);
				const std::string passBody = body.substr(passOpen + 1, passClose - passOpen - 2);
				passPosition = passClose;
				size_t start = 0;
				while (start < passBody.size())
				{
					size_t end = passBody.find(';', start);
					if (end == std::string::npos) end = passBody.size();
					const std::string statement = passBody.substr(start, end - start);
					start = end + 1;
					const size_t equals = statement.find('=');
					if (equals == std::string::npos) continue;
					const std::string key = Lower(Trim(statement.substr(0, equals)));
					const std::string value = Trim(statement.substr(equals + 1));
					if (key == "vertexshader" || key == "pixelshader")
					{
						const std::vector<std::string> words = Words(value);	// compile vs_3_0 Entry ( )
						if (words.size() < 3 || words[0] != "compile")
						{
							if (Lower(value) != "null") { error = "unsupported shader statement: " + statement; return false; }
							continue;
						}
						(key == "vertexshader" ? pass.vertexEntry : pass.pixelEntry) = words[1] + " " + words[2];
						continue;
					}
					if (key.compare(0, 8, "sampler[") == 0)
					{
						std::string declaration = value;
						for (char& letter : declaration)
							if (letter == '(' || letter == ')' || letter == '<' || letter == '>') letter = ' ';
						pass.samplerAssignments.push_back({ (DWORD)atoi(key.c_str() + 8), Trim(declaration) });
						continue;
					}
					bool known = false;
					for (const StateInfo& info : kRenderStates)
					{
						if (key != info.name) continue;
						known = true;
						DWORD parsed = 0;
						if (ParseStateValue(info.kind, value, parsed))
							pass.renderStates.push_back({ info.state, parsed });
						else
						{
							error = "bad value for " + key + ": " + value;
							return false;
						}
						break;
					}
					if (!known)
						fprintf(stderr, "[OpenDBO effect] render state '%s' is not supported (ignored)\n", key.c_str());
				}
				technique.passes.push_back(std::move(pass));
			}
			if (!technique.passes.empty())
				m_techniques.push_back(std::move(technique));
		}
		if (m_techniques.empty())
		{
			error = "no technique in the effect";
			return false;
		}
		return true;
	}

	bool Effect::CreateShaders(const std::string& hash, std::string& error)
	{
		for (Technique& technique : m_techniques)
		{
			for (Pass& pass : technique.passes)
			{
				for (int stage = 0; stage < 2; ++stage)
				{
					const std::string& entryAndProfile = stage == 0 ? pass.vertexEntry : pass.pixelEntry;
					if (entryAndProfile.empty()) continue;
					const size_t space = entryAndProfile.find(' ');
					const std::string profile = entryAndProfile.substr(0, space), entry = entryAndProfile.substr(space + 1);
					std::vector<char> code;
					if (!ReadFile(CacheFile(hash, entry, profile), code))
					{
						error = "shader not precompiled: " + entry + " " + profile + " (" + hash + "), run scripts/macos/build-shaders.py";
						return false;
					}
					HRESULT result;
					if (stage == 0)
					{
						result = m_device->CreateVertexShader(reinterpret_cast<const DWORD*>(code.data()), &pass.vertexShader);
						pass.vertexConstants = ReadConstantTable(code);
					}
					else
					{
						result = m_device->CreatePixelShader(reinterpret_cast<const DWORD*>(code.data()), &pass.pixelShader);
						pass.pixelConstants = ReadConstantTable(code);
					}
					if (FAILED(result))
					{
						error = "CreateShader failed for " + entry + " " + profile;
						return false;
					}
				}
			}
		}
		return true;
	}

	bool Effect::Build(const char* source, size_t length, const D3DXMACRO* defines, std::string& error)
	{
		const std::string hash = HashOf(source, length, defines);
		const std::string text = StripComments(std::string(source, length));
		ParseGlobals(text);
		ParseSamplers(text);
		if (!ParseTechniques(text, error))
			return false;
		if (!CreateShaders(hash, error))
		{
			DumpJob(hash, source, length, "effect");
			return false;
		}
		m_current = 0;
		if (getenv("OPENDBO_TRACE_SHADER"))
			fprintf(stderr, "[OpenDBO effect] %s created: %zu technique(s), %zu parameter(s), %zu sampler(s)\n", hash.c_str(), m_techniques.size(), m_parameters.size(), m_samplers.size());
		return true;
	}

	void Effect::UploadConstants(const std::vector<ShaderConstant>& constants, bool vertex)
	{
		for (const ShaderConstant& constant : constants)
		{
			if (constant.registerSet != 2 || constant.registerCount <= 0) continue;	// float constants only
			Parameter* parameter = Find(constant.name);
			if (!parameter || parameter->isTexture || parameter->values.empty()) continue;
			std::vector<float> registers((size_t)constant.registerCount * 4, 0.0f);
			const int cellsPerElement = parameter->rows * parameter->columns;
			for (int element = 0; element < parameter->elements; ++element)
			{
				const float* data = parameter->values.data() + (size_t)element * cellsPerElement;
				if (parameter->rows == 1)
				{
					if (element >= constant.registerCount) break;
					for (int component = 0; component < parameter->columns && component < 4; ++component)
						registers[element * 4 + component] = data[component];
				}
				else if (constant.typeClass == 3)	// column major: one register per column
				{
					for (int column = 0; column < parameter->columns; ++column)
					{
						const int registerOffset = element * parameter->columns + column;
						if (registerOffset >= constant.registerCount) break;
						for (int row = 0; row < parameter->rows && row < 4; ++row)
							registers[registerOffset * 4 + row] = data[row * parameter->columns + column];
					}
				}
				else								// row major: one register per row
				{
					for (int row = 0; row < parameter->rows; ++row)
					{
						const int registerOffset = element * parameter->rows + row;
						if (registerOffset >= constant.registerCount) break;
						for (int column = 0; column < parameter->columns && column < 4; ++column)
							registers[registerOffset * 4 + column] = data[row * parameter->columns + column];
					}
				}
			}
			if (vertex)
				m_device->SetVertexShaderConstantF(constant.registerIndex, registers.data(), constant.registerCount);
			else
				m_device->SetPixelShaderConstantF(constant.registerIndex, registers.data(), constant.registerCount);
		}
	}

	void Effect::Apply(Pass& pass)
	{
		UploadConstants(pass.vertexConstants, true);
		UploadConstants(pass.pixelConstants, false);
		// samplers of the pixel shader: a declaration with a texture binds it, one without leaves what the application set
		for (const ShaderConstant& constant : pass.pixelConstants)
		{
			if (constant.registerSet != 3) continue;
			ApplySampler(constant.registerIndex, FindSampler(constant.name));
		}
		for (const auto& assignment : pass.samplerAssignments)
			ApplySampler(assignment.first, FindSampler(assignment.second));
	}

	const SamplerDeclaration* Effect::FindSampler(const std::string& name) const
	{
		for (const SamplerDeclaration& candidate : m_samplers)
			if (candidate.name == name)
				return &candidate;
		return nullptr;
	}

	void Effect::ApplySampler(DWORD stage, const SamplerDeclaration* declaration)
	{
		if (!declaration) return;
		if (!declaration->textureParameter.empty())
		{
			Parameter* texture = Find(declaration->textureParameter);
			m_device->SetTexture(stage, texture ? texture->texture : nullptr);
		}
		for (const auto& state : declaration->states)
			m_device->SetSamplerState(stage, state.first, state.second);
	}

	void Effect::SaveState()
	{
		m_savedRenderStates.clear();
		m_savedSamplers.clear();
		for (Pass& pass : m_techniques[m_current].passes)
		{
			for (const auto& state : pass.renderStates)
			{
				bool seen = false;
				for (const auto& saved : m_savedRenderStates)
					seen = seen || saved.first == state.first;
				if (seen) continue;
				DWORD value = 0;
				m_device->GetRenderState((D3DRENDERSTATETYPE)state.first, &value);
				m_savedRenderStates.push_back({ state.first, value });
			}
			std::vector<DWORD> stages;
			for (const ShaderConstant& constant : pass.pixelConstants)
				if (constant.registerSet == 3)
					stages.push_back(constant.registerIndex);
			for (const auto& assignment : pass.samplerAssignments)
				stages.push_back(assignment.first);
			for (const DWORD stage : stages)
			{
				bool seen = false;
				for (const SavedSampler& saved : m_savedSamplers)
					seen = seen || saved.sampler == stage;
				if (seen) continue;
				SavedSampler saved = {};
				saved.sampler = stage;
				m_device->GetTexture(saved.sampler, &saved.texture);
				for (size_t index = 0; index < sizeof(kSamplerStates) / sizeof(kSamplerStates[0]); ++index)
					m_device->GetSamplerState(saved.sampler, kSamplerStates[index], &saved.states[index]);
				m_savedSamplers.push_back(saved);
			}
		}
		m_device->GetVertexShader(&m_savedVertexShader);
		m_device->GetPixelShader(&m_savedPixelShader);
	}

	void Effect::RestoreState()
	{
		m_device->SetVertexShader(m_savedVertexShader);
		m_device->SetPixelShader(m_savedPixelShader);
		if (m_savedVertexShader) { m_savedVertexShader->Release(); m_savedVertexShader = nullptr; }
		if (m_savedPixelShader) { m_savedPixelShader->Release(); m_savedPixelShader = nullptr; }
		for (const auto& state : m_savedRenderStates)
			m_device->SetRenderState((D3DRENDERSTATETYPE)state.first, state.second);
		for (SavedSampler& saved : m_savedSamplers)
		{
			m_device->SetTexture(saved.sampler, saved.texture);
			if (saved.texture) saved.texture->Release();
			for (size_t index = 0; index < sizeof(kSamplerStates) / sizeof(kSamplerStates[0]); ++index)
				m_device->SetSamplerState(saved.sampler, kSamplerStates[index], saved.states[index]);
		}
		m_savedRenderStates.clear();
		m_savedSamplers.clear();
	}

	std::string DefinesText(const D3DXMACRO* defines)
	{
		std::string text;
		for (const D3DXMACRO* define = defines; define && define->Name; ++define)
			text += std::string(" ") + define->Name + "=" + (define->Definition ? define->Definition : "1");
		return text;
	}
}

HRESULT WINAPI D3DXCompileShader(LPCSTR source, UINT length, CONST D3DXMACRO* defines, ID3DXInclude*, LPCSTR entry, LPCSTR profile, DWORD,
	ID3DXBuffer** shader, ID3DXBuffer** errors, struct ID3DXConstantTable** table)
{
	if (shader) *shader = NULL;
	if (errors) *errors = NULL;
	if (table) *table = NULL;
	if (!source || !entry || !profile)
		return D3DERR_INVALIDCALL;
	const std::string hash = HashOf(source, length, defines);
	std::vector<char> code;
	if (!ReadFile(CacheFile(hash, entry, profile), code))
	{
		DumpJob(hash, source, length, std::string("shader ") + entry + " " + profile + DefinesText(defines));
		SetErrorText(errors, std::string("shader not precompiled: ") + entry + " " + profile + " (" + hash + "), run scripts/macos/build-shaders.py\n");
		return kInvalidData;
	}
	if (getenv("OPENDBO_TRACE_SHADER"))
		fprintf(stderr, "[OpenDBO shader] %s %s %s -> %zu bytes\n", hash.c_str(), entry, profile, code.size());
	if (shader) *shader = new Buffer(code.data(), code.size());
	return D3D_OK;
}

HRESULT WINAPI D3DXCreateEffect(LPDIRECT3DDEVICE9 device, LPCVOID source, UINT length, CONST D3DXMACRO* defines, ID3DXInclude*, DWORD, LPVOID,
	LPD3DXEFFECT* effectOut, ID3DXBuffer** errors)
{
	if (effectOut) *effectOut = NULL;
	if (errors) *errors = NULL;
	if (!device || !source || !effectOut)
		return D3DERR_INVALIDCALL;
	std::unique_ptr<Effect, void (*)(Effect*)> effect(new Effect(device), [](Effect* doomed) { doomed->Release(); });
	std::string error;
	if (!effect->Build(static_cast<const char*>(source), length, defines, error))
	{
		SetErrorText(errors, "D3DXCreateEffect: " + error + "\n");
		return kInvalidData;
	}
	*effectOut = effect.release();
	return D3D_OK;
}

HRESULT WINAPI D3DXCreateEffectFromFileA(LPDIRECT3DDEVICE9 device, LPCSTR path, CONST D3DXMACRO* defines, ID3DXInclude* include, DWORD flags, LPVOID pool,
	LPD3DXEFFECT* effectOut, ID3DXBuffer** errors)
{
	if (effectOut) *effectOut = NULL;
	if (errors) *errors = NULL;
	std::vector<char> text;
	if (!path || !ReadFile(path, text))
		return D3DERR_INVALIDCALL;
	return D3DXCreateEffect(device, text.data(), (UINT)text.size(), defines, include, flags, pool, effectOut, errors);
}

HRESULT WINAPI D3DXCreateEffectFromFileW(LPDIRECT3DDEVICE9 device, LPCWSTR path, CONST D3DXMACRO* defines, ID3DXInclude* include, DWORD flags, LPVOID pool,
	LPD3DXEFFECT* effectOut, ID3DXBuffer** errors)
{
	if (effectOut) *effectOut = NULL;
	if (errors) *errors = NULL;
	std::string narrow;
	for (const WCHAR* letter = path; letter && *letter; ++letter)
		narrow += (char)*letter;
	return D3DXCreateEffectFromFileA(device, narrow.c_str(), defines, include, flags, pool, effectOut, errors);
}

#endif // __APPLE__
