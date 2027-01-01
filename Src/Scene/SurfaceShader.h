#pragma once
#include "Includes/CppIncludes.h"
#include "Graphics/Bindables/Shader.h"
#include "Graphics/Bindables/TextureSettings.h"

#include <DirectXMath.h>
#include <string>
#include <string_view>
#include <vector>

// surface shaders of an application. One is a file of a shader folder (see ContentPaths) with the function
// ShadeSurface and optionally MoveVertex, which the shaders of all passes of the engine call, see Surface.hlsli

enum class SurfaceParameterType
{
	Float,
	Float2,
	Float3,
	Float4,
	Int,
	Uint
};

// as many components as the type has, integers are converted. Unlike XMFLOAT4 it can be written as { 1.0f }
struct SurfaceDefaultValue
{
	operator DirectX::XMFLOAT4() const
	{
		return { x, y, z, w };
	}

	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
	float w = 0.0f;
};

// a value which the shader reads as parameters.<name>
struct SurfaceParameter
{
	std::string name;
	SurfaceParameterType type = SurfaceParameterType::Float;
	SurfaceDefaultValue defaultValue = {};
};

// a texture which the shader reads as SampleSurfaceTexture(<name>, uv)
struct SurfaceTexture
{
	std::string name;
	std::string defaultPath; // relative to the asset root, like "Assets/Images/brickwall.jpg"
	TextureType type = TextureType::texture_albedo; // says whether the picture is a colour or data
};

struct SurfaceShaderDescription
{
	std::string name; // under which materials name it, and scene files save it
	std::string file; // "Surface_<name>.hlsli" if empty

	std::vector<SurfaceParameter> parameters;
	std::vector<SurfaceTexture> textures;

	// the file has MoveVertex. Objects with it are redrawn into the shadow maps and the velocity buffer every frame
	bool movesVertices = false;
	// ShadeSurface sets an opacity below one half where nothing is to be drawn, also in depth and shadow maps
	bool clips = false;
	bool twoSided = false;
	bool emissive = false; // ShadeSurface sets surface.emissive
	bool usesVertexColor = false; // input.color, only for meshes whose vertices have colours
	// input.time. Without it the constants are only written when a parameter changes, and with clips shadows
	// are only drawn again then
	bool usesTime = true;
	float boundsPadding = 0.0f; // how far MoveVertex can move a vertex, in units of the mesh
};

// macros of the shaders of a material with a surface shader
class SurfaceShader
{
public:
	explicit SurfaceShader(SurfaceShaderDescription description);
	SurfaceShader(const SurfaceShader&) = delete;

public:
	const SurfaceShaderDescription& GetDescription() const;

	// of every stage. The strings live as long as this object
	std::vector<ShaderMacro> GetMacros() const;

	// nullptr if there is none
	const SurfaceParameter* FindParameter(std::string_view name) const;
	const SurfaceTexture* FindTexture(std::string_view name) const;

private:
	SurfaceShaderDescription m_description;
	std::wstring m_file; // with quotes, for #include
	std::wstring m_parameterList;
	std::wstring m_textureList;
};

namespace SurfaceShaders
{
	// at startup, on the main thread and before materials use it. Throws for a second shader of a name,
	// and for names which are no identifiers of HLSL
	const SurfaceShader& Register(SurfaceShaderDescription description);

	// nullptr if no shader of that name is registered
	const SurfaceShader* Find(std::string_view name);

	std::vector<std::string> GetNames();
}
