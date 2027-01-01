#include "SurfaceShader.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <map>
#include <memory>

namespace
{
	// entries are never removed, so the macros of compiled shaders stay valid
	std::map<std::string, std::unique_ptr<SurfaceShader>, std::less<>>& Registry()
	{
		static std::map<std::string, std::unique_ptr<SurfaceShader>, std::less<>> shaders;
		return shaders;
	}

	bool IsIdentifier(const std::string& name)
	{
		const auto isLetter = [](char character) { return character == '_' || (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z'); };

		return !name.empty() && isLetter(name.front())
			&& std::ranges::all_of(name, [&](char character) { return isLetter(character) || (character >= '0' && character <= '9'); });
	}

	const wchar_t* GetTypeName(SurfaceParameterType type)
	{
		switch (type)
		{
			case SurfaceParameterType::Float: return L"float";
			case SurfaceParameterType::Float2: return L"float2";
			case SurfaceParameterType::Float3: return L"float3";
			case SurfaceParameterType::Float4: return L"float4";
			case SurfaceParameterType::Int: return L"int";
			case SurfaceParameterType::Uint: return L"uint";
		}

		THROW_INTERNAL_ERROR("Unknown type of a surface parameter");
	}

	// names are checked to be identifiers, which are ASCII
	std::wstring Widen(const std::string& text)
	{
		return std::wstring(text.begin(), text.end());
	}
}

SurfaceShader::SurfaceShader(SurfaceShaderDescription description)
	:
	m_description(std::move(description))
{
	if (m_description.file.empty())
		m_description.file = "Surface_" + m_description.name + ".hlsli";

	m_file = L"\"" + Widen(m_description.file) + L"\"";

	for (const SurfaceParameter& parameter : m_description.parameters)
		m_parameterList += std::wstring(L"X(") + GetTypeName(parameter.type) + L"," + Widen(parameter.name) + L") ";

	for (const SurfaceTexture& texture : m_description.textures)
		m_textureList += L"X(" + Widen(texture.name) + L") ";
}

const SurfaceShaderDescription& SurfaceShader::GetDescription() const
{
	return m_description;
}

std::vector<ShaderMacro> SurfaceShader::GetMacros() const
{
	std::vector<ShaderMacro> macros =
	{
		{ L"SURFACE_SHADER" },
		{ L"SURFACE_SHADER_FILE", m_file.c_str() },
		{ L"SURFACE_PARAMETER_LIST(X)", m_parameterList.c_str() },
		{ L"SURFACE_TEXTURE_LIST(X)", m_textureList.c_str() }
	};

	if (m_description.usesVertexColor)
		macros.push_back({ L"INPUT_COLOR" });

	return macros;
}

const SurfaceParameter* SurfaceShader::FindParameter(std::string_view name) const
{
	const auto found = std::ranges::find(m_description.parameters, name, &SurfaceParameter::name);

	return found != m_description.parameters.end() ? &*found : nullptr;
}

const SurfaceTexture* SurfaceShader::FindTexture(std::string_view name) const
{
	const auto found = std::ranges::find(m_description.textures, name, &SurfaceTexture::name);

	return found != m_description.textures.end() ? &*found : nullptr;
}

const SurfaceShader& SurfaceShaders::Register(SurfaceShaderDescription description)
{
	THROW_INTERNAL_ERROR_IF("A surface shader needs a name which is an identifier", !IsIdentifier(description.name));
	THROW_INTERNAL_ERROR_IF("A surface shader of this name is already registered", Registry().contains(description.name));

	std::vector<std::string> names;

	for (const SurfaceParameter& parameter : description.parameters)
		names.push_back(parameter.name);

	for (const SurfaceTexture& texture : description.textures)
	{
		THROW_INTERNAL_ERROR_IF("A texture of a surface shader needs a default picture", texture.defaultPath.empty());
		names.push_back(texture.name);
	}

	std::ranges::sort(names);

	THROW_INTERNAL_ERROR_IF("Parameters and textures of a surface shader need names which are identifiers", !std::ranges::all_of(names, IsIdentifier));
	THROW_INTERNAL_ERROR_IF("A surface shader has two parameters or textures of one name", std::ranges::adjacent_find(names) != names.end());

	const std::string name = description.name;

	return *(Registry()[name] = std::make_unique<SurfaceShader>(std::move(description)));
}

const SurfaceShader* SurfaceShaders::Find(std::string_view name)
{
	const auto found = Registry().find(name);

	return found != Registry().end() ? found->second.get() : nullptr;
}

std::vector<std::string> SurfaceShaders::GetNames()
{
	std::vector<std::string> names;

	for (const auto& [name, shader] : Registry())
		names.push_back(name);

	return names;
}
