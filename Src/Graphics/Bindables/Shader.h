#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Shaders/TargetShaders.h"
#include "Bindable.h"
#include "Graphics/Core/PreparedResources.h"
#include <directx-dxc/d3d12shader.h>
#include <directx-dxc/dxcapi.h>

class Graphics;
class GraphicsPipelineState;

struct ShaderMacro
{
	const wchar_t* macro;
	const wchar_t* val = nullptr;
};

class Shader : public Bindable, public PipelineStateBindable
{
public:
	// should think of some cool way to ship the engine
	Shader(Graphics& graphics, const wchar_t* name, ShaderType type, std::vector<ShaderMacro> shaderMacros = {});

public:
	static std::shared_ptr<Shader> GetResource(Graphics& graphics, const wchar_t* name, ShaderType type, std::vector<ShaderMacro> shaderMacros = {});

	static std::string GetIdentifier(const wchar_t* name, ShaderType type, std::vector<ShaderMacro> shaderMacros = {});

	// compiles the shader in a job, for a constructor which is called later. The handle owns the result.
	// Only from the main thread
	static PreparedHandle Prepare(Graphics& graphics, JobSystem& jobs, const wchar_t* name, ShaderType type, std::vector<ShaderMacro> shaderMacros = {}, JobPriority priority = JobPriority::Background);

public:
	void Reload(Graphics& graphics);

	D3D12_SHADER_BYTECODE GetShaderByteCode() const;

	virtual void AddPipelineStateParam(Graphics& graphics, GraphicsPipelineStateParams* params) override;

	virtual void AddComputePipelineStateParam(Graphics& graphics, ComputePipelineStateParams* params) override;

	virtual BindableType GetBindableType() const override;

	ShaderType GetShaderType() const;

	DirectX::XMUINT3 GetNumThreads() const;

	const std::wstring& GetPath() const;

	// name, type, entry point and macros
	const std::string& GetUniqueName() const;

private:
	// what a job can make without the shader object
	struct Content
	{
		std::vector<std::byte> byteCode;
		Microsoft::WRL::ComPtr<ID3D12ShaderReflection> pReflectionData;
	};

	static Content Load(const std::wstring& fileName, ShaderType type, const std::vector<DxcDefine>& shaderMacros, const std::string& uniqueName);

	void SetContent(Content&& content);

	static void DebugDataToFile(const std::string& fileName, const std::vector<std::byte>& data);

private:
	Microsoft::WRL::ComPtr<ID3D12ShaderReflection> pReflectionData;
	std::vector<std::byte> m_shaderCode;

	ShaderType m_type;
	std::wstring m_name;
	std::wstring m_path;

	std::vector<DxcDefine> m_shaderMacros;

	std::string m_uniqueName;
};
