#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/WRLNoWarnings.h"
#include "Shaders/TargetShaders.h"

#include <directx-dxc/dxcapi.h>

#include <cstddef>
#include <span>
#include <string>

struct CompiledShader
{
	std::vector<std::byte> bytecode;
	std::vector<std::byte> reflection;
	std::vector<std::byte> debugData; // the .pdb, only in Debug
	bool isFromCache = false;
};

// compiles shaders of the shader folder and keeps the results in the cache folder, both of ContentPaths.
// Needs no Graphics and may be called from every thread, each call has DXC objects of its own
namespace ShaderCompiler
{
	// name of the file, such as "VS.hlsl"
	CompiledShader Compile(const std::wstring& name, ShaderType type, std::span<const DxcDefine> macros);

	const wchar_t* GetEntryPointName(ShaderType type);
}
