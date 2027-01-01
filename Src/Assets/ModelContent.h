#pragma once
#include "Scene/ModelData.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

// content of an imported model file. The structure is saved field by field, vertices, indices, influences and
// animation keys as blocks, which is much faster to read
namespace ModelContent
{
	// of the layout, raise it when the content changes
	constexpr std::uint32_t version = 2;

	// throws if the model is not consistent, has no nodes or has a render texture, which only exists while running
	std::vector<std::byte> Write(const ModelData& model);

	// throws with the reason for data which is damaged
	ModelData Read(std::span<const std::byte> content);

	// the imported model of a source path, from the shared library. Throws if it wasn't imported
	ModelData Load(std::string_view path);

	// the same, shared while someone holds it, so that a model is read once however many things prepare or load it.
	// Every thread may call it
	std::shared_ptr<const ModelData> LoadShared(std::string_view path);
}
