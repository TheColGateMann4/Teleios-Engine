#include "ShaderCompiler.h"
#include "ShaderCache.h"
#include "Macros/ErrorMacros.h"
#include "System/ContentPaths.h"

#include <algorithm>
#include <atomic>
#include <format>

using Microsoft::WRL::ComPtr;

namespace
{
	std::string ToUtf8(std::wstring_view text)
	{
		if (text.empty())
			return {};

		const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);

		std::string result(static_cast<size_t>(size), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);

		return result;
	}

	std::wstring GetShaderVersion(ShaderType type)
	{
		std::wstring result;

		switch (type)
		{
			case ShaderType::PixelShader:
				result = L"ps"; break;
			case ShaderType::VertexShader:
				result = L"vs"; break;
			case ShaderType::ComputeShader:
				result = L"cs"; break;
			case ShaderType::HullShader:
				result = L"hs"; break;
			case ShaderType::DomainShader:
				result = L"ds"; break;
			case ShaderType::GeometryShader:
				result = L"gs"; break;
		}

		result += '_';
		result += USED_SHADER_MODEL;

		return result;
	}

	// hands the includes to the default handler and notes which files were read, for the cache
	class RecordingIncludeHandler : public IDxcIncludeHandler
	{
	public:
		RecordingIncludeHandler(ComPtr<IDxcIncludeHandler> pDefaultHandler, std::vector<ShaderCacheSource>& sources, bool& areSourcesKnown)
			:
			m_pDefaultHandler(std::move(pDefaultHandler)),
			m_sources(sources),
			m_areSourcesKnown(areSourcesKnown)
		{

		}

	public:
		virtual ~RecordingIncludeHandler() = default;

		virtual HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR fileName, IDxcBlob** ppIncludeSource) override
		{
			// the compiler tries the including file's folder and then the -I folders. Which file of a name is taken
			// has to follow the order of the shader folders instead
			const std::wstring path = ContentPaths::ResolveShaderPath(fileName);

			// read before the compiler does, so a change in between is noticed the next time
			const std::optional<std::uint64_t> hash = ShaderCache::HashFile(path);
			const HRESULT result = m_pDefaultHandler->LoadSource(path.c_str(), ppIncludeSource);

			if (result != S_OK)
				return result;

			if (!hash)
				m_areSourcesKnown = false;
			else if (std::ranges::none_of(m_sources, [&path](const ShaderCacheSource& source) { return source.path == path; }))
				m_sources.push_back({ path, *hash });

			return result;
		}

		virtual HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppObject) override
		{
			if (riid != __uuidof(IDxcIncludeHandler) && riid != __uuidof(IUnknown))
			{
				*ppObject = nullptr;
				return E_NOINTERFACE;
			}

			*ppObject = static_cast<IDxcIncludeHandler*>(this);
			AddRef();

			return S_OK;
		}

		// lives on the stack, longer than the compiler uses it
		virtual ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
		virtual ULONG STDMETHODCALLTYPE Release() override { return 1; }

	private:
		ComPtr<IDxcIncludeHandler> m_pDefaultHandler;
		std::vector<ShaderCacheSource>& m_sources;
		bool& m_areSourcesKnown;
	};

	// changes with every other compiler
	std::string ReadCompilerVersion()
	{
		HRESULT hr;

		ComPtr<IDxcCompiler3> pCompiler;
		THROW_ERROR_NO_MSGS(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&pCompiler)));

		std::string result;
		ComPtr<IDxcVersionInfo> pVersion;

		if (SUCCEEDED(pCompiler.As(&pVersion)))
		{
			UINT32 major = 0;
			UINT32 minor = 0;
			pVersion->GetVersion(&major, &minor);

			result = std::format("{}.{}", major, minor);
		}

		ComPtr<IDxcVersionInfo2> pCommit;

		if (SUCCEEDED(pCompiler.As(&pCommit)))
		{
			UINT32 count = 0;
			char* hash = nullptr;

			if (SUCCEEDED(pCommit->GetCommitInfo(&count, &hash)) && hash != nullptr)
			{
				result += std::format(" {} {}", count, hash);
				CoTaskMemFree(hash);
			}
		}

		return result;
	}

	const std::string& GetCompilerVersion()
	{
		static const std::string version = ReadCompilerVersion();

		return version;
	}

	struct CompileCall
	{
		const wchar_t* name;
		ShaderType type;
		std::span<const DxcDefine> macros;
		IDxcCompiler3* pCompiler;
		IDxcUtils* pUtils;
		IDxcIncludeHandler* pIncludeHandler;
	};

	ComPtr<IDxcResult> CompileBlob(const CompileCall& call, const DxcBuffer& source, const std::vector<const wchar_t*>& extraArgs)
	{
		HRESULT hr;
		ComPtr<IDxcCompilerArgs> pCompilerArgs;

		// includes are searched in the shader folders
		std::vector<std::wstring> shaderFolders;

		for (const std::string& folder : ContentPaths::GetShaderSearchFolders())
			shaderFolders.push_back(std::filesystem::path(folder).wstring());

		std::vector<const wchar_t*> args = extraArgs;

		for (const std::wstring& folder : shaderFolders)
		{
			args.push_back(L"-I");
			args.push_back(folder.c_str());
		}

		THROW_ERROR_NO_MSGS(call.pUtils->BuildArguments(
			call.name,
			ShaderCompiler::GetEntryPointName(call.type),
			GetShaderVersion(call.type).c_str(),
			args.data(),
			static_cast<UINT32>(args.size()),
			call.macros.data(),
			static_cast<UINT32>(call.macros.size()),
			&pCompilerArgs)
		);

		ComPtr<IDxcResult> pResult;

		THROW_ERROR_NO_MSGS(call.pCompiler->Compile(
			&source,
			pCompilerArgs->GetArguments(),
			pCompilerArgs->GetCount(),
			call.pIncludeHandler,
			IID_PPV_ARGS(&pResult))
		);

		return pResult;
	}

	ComPtr<ID3DBlob> GetResult(IDxcResult* pResult, DXC_OUT_KIND resultKind)
	{
		HRESULT hr;
		ComPtr<ID3DBlob> pBlob;

		if (pResult->HasOutput(resultKind) == TRUE)
		{
			THROW_ERROR_NO_MSGS(pResult->GetOutput(
				resultKind,
				IID_PPV_ARGS(&pBlob),
				nullptr)
			);
		}

		return pBlob;
	}

	void ThrowErrorMessagesResult(IDxcResult* pResult)
	{
		const ComPtr<ID3DBlob> pMessages = GetResult(pResult, DXC_OUT_ERRORS);

#ifdef _DEBUG
		// warnings are errors
		if (pMessages && pMessages->GetBufferSize() != 0)
			throw ErrorHandler::BlobMsgException{ static_cast<unsigned int>(__LINE__), __FILE__, __FUNCTION__, pMessages.Get() };
#endif

		HRESULT status = S_OK;
		HRESULT hr;
		THROW_ERROR_NO_MSGS(pResult->GetStatus(&status));

		if (FAILED(status))
		{
			const std::string messages = pMessages ? std::string(static_cast<const char*>(pMessages->GetBufferPointer()), pMessages->GetBufferSize()) : std::string("no message");

			THROW_INTERNAL_ERROR(("Shader did not compile: " + messages).c_str());
		}
	}

	std::vector<std::byte> ToBytes(ID3DBlob* pBlob)
	{
		if (pBlob == nullptr)
			return {};

		const std::byte* data = static_cast<const std::byte*>(pBlob->GetBufferPointer());

		return std::vector<std::byte>(data, data + pBlob->GetBufferSize());
	}
}

const wchar_t* ShaderCompiler::GetEntryPointName(ShaderType type)
{
	switch (type)
	{
		case ShaderType::PixelShader:
			return L"PSMain";
		case ShaderType::VertexShader:
			return L"VSMain";
		case ShaderType::ComputeShader:
			return L"CSMain";
		case ShaderType::HullShader:
			return L"HSMain";
		case ShaderType::DomainShader:
			return L"DSMain";
		case ShaderType::GeometryShader:
			return L"GSMain";
		default:
			THROW_INTERNAL_ERROR("Unknown shader type");
	}
}

CompiledShader ShaderCompiler::Compile(const std::wstring& name, ShaderType type, std::span<const DxcDefine> macros)
{
#ifdef _DEBUG
	const std::vector<const wchar_t*> binaryArgs = { DXC_ARG_DEBUG, DXC_ARG_SKIP_OPTIMIZATIONS, DXC_ARG_IEEE_STRICTNESS, DXC_ARG_ENABLE_STRICTNESS, DXC_ARG_WARNINGS_ARE_ERRORS, DXC_ARG_ALL_RESOURCES_BOUND, DXC_ARG_DEBUG_NAME_FOR_BINARY };
	const std::vector<const wchar_t*> sourceArgs = { L"-P" };
	constexpr const char* configuration = "Debug";
#else
	const std::vector<const wchar_t*> binaryArgs = { DXC_ARG_OPTIMIZATION_LEVEL3 };
	const std::vector<const wchar_t*> sourceArgs;
	constexpr const char* configuration = "Release";
#endif

	const std::wstring path = ContentPaths::ResolveShader(name);

	// everything which changes the result, except the content of the files
	std::string key = std::format("{}\n{}\n{}\n{}\n{}\n", configuration, GetCompilerVersion(), ToUtf8(GetShaderVersion(type)), ToUtf8(path), ToUtf8(GetEntryPointName(type)));

	for (const DxcDefine& macro : macros)
	{
		key += "-D" + ToUtf8(macro.Name);

		if (macro.Value != nullptr)
			key += "=" + ToUtf8(macro.Value);

		key += '\n';
	}

	for (const std::vector<const wchar_t*>* args : { &sourceArgs, &binaryArgs })
		for (const wchar_t* argument : *args)
			key += ToUtf8(argument) + "\n";

	const ShaderCache cache(ContentPaths::GetShaderCacheFolder());

	// an entry is also old when a shader folder now has its own file of one of the names
	const auto isUsedStill = [](const ShaderCacheSource& source) { return ContentPaths::ResolveShaderPath(source.path) == source.path; };

	if (std::optional<ShaderCacheEntry> entry = cache.Load(name, key); entry && std::ranges::all_of(entry->sources, isUsedStill))
		return { std::move(entry->bytecode), std::move(entry->reflection), std::move(entry->debugData), true };

	HRESULT hr;

	ComPtr<IDxcUtils> pUtils; // for loading file data and building args
	THROW_ERROR_NO_MSGS(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&pUtils)));

	std::vector<ShaderCacheSource> sources;
	bool areSourcesKnown = true;

	// read before the compiler does, so a change in between is noticed the next time
	const std::optional<std::uint64_t> mainHash = ShaderCache::HashFile(path);

	ComPtr<IDxcBlobEncoding> pEncodedFileBlob;
	THROW_ERROR_NO_MSGS(pUtils->LoadFile(path.c_str(), nullptr, &pEncodedFileBlob));

	if (mainHash)
		sources.push_back({ path, *mainHash });
	else
		areSourcesKnown = false;

	ComPtr<IDxcCompiler3> pCompiler;
	THROW_ERROR_NO_MSGS(DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(&pCompiler)));

	ComPtr<IDxcIncludeHandler> pDefaultHandler;
	THROW_ERROR_NO_MSGS(pUtils->CreateDefaultIncludeHandler(&pDefaultHandler));

	RecordingIncludeHandler includeHandler(std::move(pDefaultHandler), sources, areSourcesKnown);

	const CompileCall call{ name.c_str(), type, macros, pCompiler.Get(), pUtils.Get(), &includeHandler };

	DxcBuffer source{ pEncodedFileBlob->GetBufferPointer(), pEncodedFileBlob->GetBufferSize(), 0 };

#ifdef _DEBUG
	// getting main source without macros
	ComPtr<ID3DBlob> pSourceWithoutMacros;
	{
		const ComPtr<IDxcResult> pResult = CompileBlob(call, source, sourceArgs);

		pSourceWithoutMacros = GetResult(pResult.Get(), DXC_OUT_HLSL);

		if (!pSourceWithoutMacros)
		{
			ThrowErrorMessagesResult(pResult.Get());
			THROW_INTERNAL_ERROR("Failed to preprocess the shader");
		}
	}

	source = { pSourceWithoutMacros->GetBufferPointer(), pSourceWithoutMacros->GetBufferSize(), 0 };
#endif

	const ComPtr<IDxcResult> pResult = CompileBlob(call, source, binaryArgs);

	ThrowErrorMessagesResult(pResult.Get());

	CompiledShader result;
	result.bytecode = ToBytes(GetResult(pResult.Get(), DXC_OUT_OBJECT).Get());
	result.reflection = ToBytes(GetResult(pResult.Get(), DXC_OUT_REFLECTION).Get());

#ifdef _DEBUG
	result.debugData = ToBytes(GetResult(pResult.Get(), DXC_OUT_PDB).Get());
#endif

	THROW_INTERNAL_ERROR_IF("The compiler gave no shader", result.bytecode.empty() || result.reflection.empty());

	if (areSourcesKnown)
		cache.Store(name, key, { result.bytecode, result.reflection, result.debugData, sources });

	return result;
}
