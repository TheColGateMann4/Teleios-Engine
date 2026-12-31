#pragma once
#include <rapidjson/document.h> // installed with assimp

#include <filesystem>
#include <map>
#include <string>
#include <vector>

// only for the glTF readers of the animation importer, for what assimp gets wrong

// access to members of the file which throws instead of asserting
namespace GltfJson
{
	const rapidjson::Value& GetMember(const rapidjson::Value& object, const char* name);
	const rapidjson::Value& GetElement(const rapidjson::Value& array, size_t index);
	size_t GetUnsigned(const rapidjson::Value& value);
	size_t GetUnsignedOr(const rapidjson::Value& object, const char* name, size_t fallback);
	std::string GetStringOr(const rapidjson::Value& object, const char* name, const char* fallback);
}

class GltfFile
{
public:
	GltfFile(const std::filesystem::path& path);

	GltfFile(const GltfFile&) = delete;
	GltfFile& operator=(const GltfFile&) = delete;

public:
	const rapidjson::Value& GetRoot() const;

	// all components of all elements, normalized integers as floats
	std::vector<float> ReadAccessor(size_t index, size_t componentCount);

private:
	const std::string& GetBuffer(size_t index);

private:
	std::filesystem::path m_folder;
	rapidjson::Document m_document;
	std::map<size_t, std::string> m_buffers;
};
