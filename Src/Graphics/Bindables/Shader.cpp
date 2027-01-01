#include "Shader.h"
#include "Macros/ErrorMacros.h"
#include "Graphics/Core/PipelineState.h"
#include "Graphics/Core/Graphics.h"
#include "System/ContentPaths.h"
#include "Graphics/Core/ShaderCompiler.h"

#include "Graphics/Core/ResourceList.h"

/*
			Shader Contructor
*/

Shader::Shader(Graphics& graphics, const wchar_t* name, ShaderType type, std::vector<ShaderMacro> shaderMacros)
	:
	m_type(type),
	m_name(std::wstring(name) + L".hlsl"),
	m_path(ContentPaths::ResolveShader(m_name)),
	m_uniqueName(GetIdentifier(name, type, shaderMacros))
{

	for (auto shaderMacro : shaderMacros)
		m_shaderMacros.push_back(DxcDefine{ shaderMacro.macro, shaderMacro.val });


	if (std::optional<Content> content = graphics.GetPreparedResources().Take<Shader, Content>(m_uniqueName))
		SetContent(std::move(*content));
	else
		Reload(graphics);
}

std::shared_ptr<Shader> Shader::GetResource(Graphics& graphics, const wchar_t* name, ShaderType type, std::vector<ShaderMacro> shaderMacros)
{
	return ResourceList::GetResource<Shader>(graphics, name, type, shaderMacros);
}

std::string Shader::GetIdentifier(const wchar_t* name, ShaderType type, std::vector<ShaderMacro> shaderMacros)
{
	std::string resultString = "Shader#";

	const std::wstring wName = std::wstring(name) + L'#' + ShaderCompiler::GetEntryPointName(type);

	resultString += std::string(wName.begin(), wName.end());
	resultString += '#';

	resultString += std::to_string(size_t(type));
	resultString += '#';

	if(!shaderMacros.empty())
	{
		std::wstring allMacros = {};

		for (const auto shaderMacro : shaderMacros)
		{
			allMacros += shaderMacro.macro;

			if(shaderMacro.val != nullptr)
			{
				allMacros += L'=';
				allMacros += shaderMacro.val;
			}

			allMacros += L';';
		}

		resultString += std::to_string(std::hash<std::wstring>{}(allMacros));
		resultString += '#';
	}

	return resultString;
}

PreparedHandle Shader::Prepare(Graphics& graphics, JobSystem& jobs, const wchar_t* name, ShaderType type, std::vector<ShaderMacro> shaderMacros, JobPriority priority)
{
	const std::string identifier = GetIdentifier(name, type, shaderMacros);

	if (ResourceList::Contains<Shader>(identifier))
		return {};

	// the job needs strings of its own, the caller's may be gone when it runs
	std::vector<std::pair<std::wstring, std::optional<std::wstring>>> macros;

	for (const ShaderMacro& macro : shaderMacros)
		macros.emplace_back(macro.macro, macro.val != nullptr ? std::optional<std::wstring>(macro.val) : std::nullopt);

	return graphics.GetPreparedResources().Prepare<Shader, Content>(identifier, jobs, priority,
		[fileName = std::wstring(name) + L".hlsl", type, macros = std::move(macros), identifier]()
		{
			std::vector<DxcDefine> defines;

			for (const auto& [macro, value] : macros)
				defines.push_back(DxcDefine{ macro.c_str(), value ? value->c_str() : nullptr });

			return Load(fileName, type, defines, identifier);
		});
}

void Shader::Reload(Graphics& graphics)
{
	SetContent(Load(m_name, m_type, m_shaderMacros, m_uniqueName));
}

Shader::Content Shader::Load(const std::wstring& fileName, ShaderType type, const std::vector<DxcDefine>& shaderMacros, const std::string& uniqueName)
{
	CompiledShader compiled = ShaderCompiler::Compile(fileName, type, shaderMacros);

	Content content;

	// getting shader reflection data
	{
		HRESULT hr;

		Microsoft::WRL::ComPtr<IDxcUtils> dxUtils;
		THROW_ERROR_NO_MSGS(DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(&dxUtils)));

		const DxcBuffer reflectionBuffer =
		{
			.Ptr = compiled.reflection.data(),
			.Size = compiled.reflection.size(),
			.Encoding = 0
		};

		THROW_ERROR_NO_MSGS(dxUtils->CreateReflection(&reflectionBuffer, IID_PPV_ARGS(&content.pReflectionData)));
	}

	// saving .pdb files for graphic debugger
	if (!compiled.debugData.empty())
		DebugDataToFile(uniqueName + ".pdb", compiled.debugData);

	content.byteCode = std::move(compiled.bytecode);

	return content;
}

void Shader::SetContent(Content&& content)
{
	m_shaderCode = std::move(content.byteCode);
	pReflectionData = std::move(content.pReflectionData);
}

D3D12_SHADER_BYTECODE Shader::GetShaderByteCode() const
{
	D3D12_SHADER_BYTECODE shaderBytecode = {};
	shaderBytecode.pShaderBytecode = m_shaderCode.data();
	shaderBytecode.BytecodeLength = m_shaderCode.size();

	return shaderBytecode;
}

void Shader::AddPipelineStateParam(Graphics& graphics, GraphicsPipelineStateParams* params)
{
	params->SetShader(this);
}

void Shader::AddComputePipelineStateParam(Graphics& graphics, ComputePipelineStateParams* params)
{
	params->SetShader(this);
}

BindableType Shader::GetBindableType() const
{
	return BindableType::bindable_shader;
}

ShaderType Shader::GetShaderType() const
{
	return m_type;
}

DirectX::XMUINT3 Shader::GetNumThreads() const
{
	THROW_INTERNAL_ERROR_IF("Tried to get number of threads of non compute shader", m_type != ShaderType::ComputeShader);
	
	DirectX::XMUINT3 result;

	pReflectionData->GetThreadGroupSize(&result.x, &result.y, &result.z);

	return result;
}

const std::wstring& Shader::GetPath() const
{
	return m_path;
}

const std::string& Shader::GetUniqueName() const
{
	return m_uniqueName;
}

void Shader::DebugDataToFile(const std::string& fileName, const std::vector<std::byte>& data)
{
	const char* targetFolder = "Shaders/";

	if (!CreateDirectoryA(targetFolder, nullptr))
	{
		DWORD lastError = GetLastError();

		THROW_INTERNAL_ERROR_IF((std::string("Failed to create folder") + targetFolder).c_str(), lastError != ERROR_ALREADY_EXISTS);
	}


	std::string filePath = targetFolder + fileName;

	HANDLE hFile = CreateFileA(
		filePath.c_str(),
		GENERIC_WRITE,
		FILE_SHARE_READ,
		nullptr,
		CREATE_ALWAYS,
		NULL,
		NULL
	);

	if (hFile == INVALID_HANDLE_VALUE)
	{
		const DWORD lastError = GetLastError();

		// another instance is writing or reading the file. It only helps debugging tools, so it can be skipped
		if (lastError == ERROR_SHARING_VIOLATION || lastError == ERROR_ACCESS_DENIED)
			return;

		SetLastError(lastError);
		THROW_LAST_ERROR;
	}

	if (WriteFile(
		hFile,
		data.data(),
		static_cast<DWORD>(data.size()),
		nullptr,
		nullptr
	) != TRUE)
	{
		const DWORD lastError = GetLastError();

		CloseHandle(hFile);

		SetLastError(lastError);
		THROW_LAST_ERROR;
	}


	CloseHandle(hFile);
}