#include "GltfInterpolation.h"

#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <rapidjson/document.h> // installed with assimp

#include <algorithm>
#include <fstream>

namespace
{
	std::string ReadWholeFile(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);

		THROW_INTERNAL_ERROR_IF("Couldn't open a file of the glTF model", !file);

		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	const rapidjson::Value& GetMember(const rapidjson::Value& object, const char* name)
	{
		THROW_INTERNAL_ERROR_IF("Invalid glTF file, expected an object", !object.IsObject());

		const auto member = object.FindMember(name);

		THROW_INTERNAL_ERROR_IF("Invalid glTF file, a member is missing", member == object.MemberEnd());

		return member->value;
	}

	const rapidjson::Value& GetElement(const rapidjson::Value& array, size_t index)
	{
		THROW_INTERNAL_ERROR_IF("Invalid glTF file, index out of range", !array.IsArray() || index >= array.Size());

		return array[static_cast<rapidjson::SizeType>(index)];
	}

	size_t GetUnsigned(const rapidjson::Value& value)
	{
		THROW_INTERNAL_ERROR_IF("Invalid glTF file, expected an unsigned number", !value.IsUint64());

		return static_cast<size_t>(value.GetUint64());
	}

	size_t GetUnsignedOr(const rapidjson::Value& object, const char* name, size_t fallback)
	{
		return object.HasMember(name) ? GetUnsigned(object[name]) : fallback;
	}

	std::string GetStringOr(const rapidjson::Value& object, const char* name, const char* fallback)
	{
		if (!object.HasMember(name))
			return fallback;

		THROW_INTERNAL_ERROR_IF("Invalid glTF file, expected a string", !object[name].IsString());

		return object[name].GetString();
	}

	std::string DecodeBase64(std::string_view text)
	{
		std::string result;
		std::uint32_t bits = 0;
		int bitCount = 0;

		for (const char c : text)
		{
			int value = 0;

			if (c >= 'A' && c <= 'Z') value = c - 'A';
			else if (c >= 'a' && c <= 'z') value = c - 'a' + 26;
			else if (c >= '0' && c <= '9') value = c - '0' + 52;
			else if (c == '+') value = 62;
			else if (c == '/') value = 63;
			else break;

			bits = (bits << 6) | static_cast<std::uint32_t>(value);
			bitCount += 6;

			if (bitCount >= 8)
			{
				bitCount -= 8;
				result.push_back(static_cast<char>((bits >> bitCount) & 0xFF));
			}
		}

		return result;
	}

	std::string DecodeUri(const std::string& uri)
	{
		std::string result;

		for (size_t i = 0; i < uri.size(); i++)
		{
			if (uri[i] == '%' && i + 2 < uri.size())
			{
				result.push_back(static_cast<char>(std::stoi(uri.substr(i + 1, 2), nullptr, 16)));
				i += 2;
			}
			else
				result.push_back(uri[i]);
		}

		return result;
	}

	class GltfFile
	{
	public:
		GltfFile(const std::filesystem::path& path)
			:
			m_folder(path.parent_path())
		{
			const std::string text = ReadWholeFile(path);
			m_document.Parse(text.c_str(), text.size());

			THROW_INTERNAL_ERROR_IF("Couldn't parse the glTF file", m_document.HasParseError() || !m_document.IsObject());
		}

		GltfFile(const GltfFile&) = delete;
		GltfFile& operator=(const GltfFile&) = delete;

	public:
		const rapidjson::Value& GetRoot() const
		{
			return m_document;
		}

		// all components of all elements, normalized integers as floats
		std::vector<float> ReadAccessor(size_t index, size_t componentCount)
		{
			const rapidjson::Value& accessor = GetElement(GetMember(m_document, "accessors"), index);

			THROW_INTERNAL_ERROR_IF("Sparse animation accessors are not supported", accessor.HasMember("sparse") || !accessor.HasMember("bufferView"));

			const size_t count = GetUnsigned(GetMember(accessor, "count"));
			const size_t componentType = GetUnsigned(GetMember(accessor, "componentType"));
			const size_t componentSize = componentType == 5126 ? size_t{ 4 } : (componentType == 5122 || componentType == 5123) ? size_t{ 2 } : size_t{ 1 };

			THROW_INTERNAL_ERROR_IF("Unsupported component type of an animation accessor", componentType != 5126 && (componentType < 5120 || componentType > 5123));

			const rapidjson::Value& view = GetElement(GetMember(m_document, "bufferViews"), GetUnsigned(GetMember(accessor, "bufferView")));
			const std::string& buffer = GetBuffer(GetUnsigned(GetMember(view, "buffer")));

			const size_t offset = GetUnsignedOr(view, "byteOffset", 0) + GetUnsignedOr(accessor, "byteOffset", 0);
			const size_t stride = GetUnsignedOr(view, "byteStride", componentSize * componentCount);

			THROW_INTERNAL_ERROR_IF("Animation accessor does not fit its buffer",
				count != 0 && (count > buffer.size() || offset + stride * (count - 1) + componentSize * componentCount > buffer.size()));

			std::vector<float> result(count * componentCount);

			for (size_t element = 0; element < count; element++)
				for (size_t component = 0; component < componentCount; component++)
				{
					const char* source = buffer.data() + offset + element * stride + component * componentSize;
					float& value = result[element * componentCount + component];

					auto read = [source]<class T>(T number) { memcpy(&number, source, sizeof(number)); return number; };

					switch (componentType)
					{
						case 5120: value = std::max(static_cast<float>(read(std::int8_t{})) / 127.0f, -1.0f); break;
						case 5121: value = static_cast<float>(read(std::uint8_t{})) / 255.0f; break;
						case 5122: value = std::max(static_cast<float>(read(std::int16_t{})) / 32767.0f, -1.0f); break;
						case 5123: value = static_cast<float>(read(std::uint16_t{})) / 65535.0f; break;
						default: value = read(float{}); break;
					}
				}

			return result;
		}

	private:
		const std::string& GetBuffer(size_t index)
		{
			const auto found = m_buffers.find(index);

			if (found != m_buffers.end())
				return found->second;

			const rapidjson::Value& buffer = GetElement(GetMember(m_document, "buffers"), index);
			const std::string uri = GetStringOr(buffer, "uri", "");

			std::string content;

			if (uri.starts_with("data:"))
			{
				const size_t comma = uri.find(',');

				THROW_INTERNAL_ERROR_IF("Invalid data uri in glTF file", comma == std::string::npos);

				content = DecodeBase64(std::string_view(uri).substr(comma + 1));
			}
			else
				content = ReadWholeFile(m_folder / std::u8string_view(reinterpret_cast<const char8_t*>(DecodeUri(uri).c_str())));

			return m_buffers.emplace(index, std::move(content)).first->second;
		}

	private:
		std::filesystem::path m_folder;
		rapidjson::Document m_document;
		std::map<size_t, std::string> m_buffers;
	};

	// the same mirroring as aiProcess_ConvertToLeftHanded
	DirectX::XMFLOAT3 ToPosition(const float* v, float scale)
	{
		return { v[0] * scale, v[1] * scale, -v[2] * scale };
	}

	DirectX::XMFLOAT3 ToScale(const float* v, float)
	{
		return { v[0], v[1], v[2] };
	}

	DirectX::XMFLOAT4 ToRotation(const float* v, float)
	{
		return { -v[0], -v[1], v[2], v[3] };
	}

	template<class T, class Convert>
	void ReadKeys(GltfFile& file, const rapidjson::Value& sampler, AnimationInterpolation interpolation,
		size_t componentCount, float scale, Convert convert, AnimationKeys<T>& keys)
	{
		const std::vector<float> times = file.ReadAccessor(GetUnsigned(GetMember(sampler, "input")), 1);
		const std::vector<float> values = file.ReadAccessor(GetUnsigned(GetMember(sampler, "output")), componentCount);

		// cubic splines have in-tangent, value and out-tangent for each key
		const size_t perKey = interpolation == AnimationInterpolation::Cubic ? 3 : 1;

		THROW_INTERNAL_ERROR_IF("Animation sampler has mismatched keys and values", values.size() != times.size() * perKey * componentCount);

		keys = {};
		keys.interpolation = interpolation;
		keys.times = times;

		for (size_t i = 0; i < times.size(); i++)
		{
			const float* key = values.data() + i * perKey * componentCount;

			if (interpolation == AnimationInterpolation::Cubic)
			{
				keys.inTangents.push_back(convert(key, scale));
				keys.values.push_back(convert(key + componentCount, scale));
				keys.outTangents.push_back(convert(key + 2 * componentCount, scale));
			}
			else
				keys.values.push_back(convert(key, scale));
		}
	}
}

void GltfInterpolation::Apply(AnimationSet& set, const std::string& path)
{
	GltfFile file(path);

	if (!file.GetRoot().HasMember("animations"))
		return;

	const rapidjson::Value& animations = GetMember(file.GetRoot(), "animations");

	THROW_INTERNAL_ERROR_IF("Number of animations differs from the imported one", !animations.IsArray() || animations.Size() != set.clips.size());

	for (size_t clipIndex = 0; clipIndex < set.clips.size(); clipIndex++)
	{
		const rapidjson::Value& animation = GetElement(animations, clipIndex);
		const rapidjson::Value& channels = GetMember(animation, "channels");

		THROW_INTERNAL_ERROR_IF("Invalid glTF file, channels are not an array", !channels.IsArray());

		for (const rapidjson::Value& channel : channels.GetArray())
		{
			const rapidjson::Value& sampler = GetElement(GetMember(animation, "samplers"), GetUnsigned(GetMember(channel, "sampler")));
			const std::string name = GetStringOr(sampler, "interpolation", "LINEAR");
			const rapidjson::Value& target = GetMember(channel, "target");

			if (name == "LINEAR" || !target.HasMember("node"))
				continue;

			const AnimationInterpolation interpolation = name == "STEP" ? AnimationInterpolation::Step : AnimationInterpolation::Cubic;

			const size_t node = GetUnsigned(target["node"]);
			std::string nodeName = GetStringOr(GetElement(GetMember(file.GetRoot(), "nodes"), node), "name", "");

			// the name assimp gives to unnamed nodes
			if (nodeName.empty())
				nodeName = "nodes[" + std::to_string(node) + "]";

			const std::uint32_t joint = set.skeleton.FindJoint(nodeName);

			const auto track = std::ranges::find(set.clips[clipIndex].tracks, joint, &JointTrack::joint);

			if (track == set.clips[clipIndex].tracks.end())
				continue;

			const std::string targetPath = GetStringOr(target, "path", "");

			if (targetPath == "translation")
				ReadKeys(file, sampler, interpolation, 3, set.scale, ToPosition, track->positions);
			else if (targetPath == "rotation")
				ReadKeys(file, sampler, interpolation, 4, set.scale, ToRotation, track->rotations);
			else if (targetPath == "scale")
				ReadKeys(file, sampler, interpolation, 3, set.scale, ToScale, track->scales);
		}
	}
}
