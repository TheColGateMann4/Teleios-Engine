#include "EditorSceneSettings.h"

#include "Scene/ComponentDescriptions.h"
#include "Scene/Scene.h"
#include "Serialization/ObjectWriter.h"

#include <algorithm>
#include <cmath>

namespace
{
	// the names of colors which don't say it
	bool IsColor(std::string_view name)
	{
		constexpr std::string_view colors[] = { "ambientSky", "ambientGround", "zenith", "horizon", "ground", "color", "sunColor",
			"moonColor", "colorFilter" };

		return std::ranges::find(colors, name) != std::end(colors);
	}

	// the roots of the paths, which the settings of a file have the same names for
	struct Root
	{
		const char* name;
		const TypeDescription& type;
		void* object;
	};

	std::array<Root, 2> GetRoots(EditorSceneSettings& settings)
	{
		return { Root{ "environment", GetType<SceneEnvironment>(), &settings.environment },
			Root{ "postProcess", GetType<PostProcessSettings>(), &settings.postProcess } };
	}

	DynamicValue ReadValue(const FieldDescription& field, const void* data)
	{
		switch (field.value.kind)
		{
			case ValueKind::Bool: return DynamicValue::Make(*static_cast<const bool*>(data));
			case ValueKind::Float: return DynamicValue::Make(*static_cast<const float*>(data));
			case ValueKind::Float3: return DynamicValue::Make(*static_cast<const DirectX::XMFLOAT3*>(data));
			case ValueKind::Enum:
			{
				const EnumDescription::Value* value = field.value.enumeration->Find(field.value.enumeration->Read(data));

				return DynamicValue::MakeEnum(value != nullptr ? value->name : std::string());
			}
			default:
				THROW_INTERNAL_ERROR("A setting of a scene has a kind which the editor doesn't know");
		}
	}

	bool WriteValue(const FieldDescription& field, void* data, const DynamicValue& value)
	{
		const auto clamp = [&](float number)
			{
				if (field.minimum)
					number = (std::max)(number, static_cast<float>(*field.minimum));

				if (field.maximum)
					number = (std::min)(number, static_cast<float>(*field.maximum));

				return number;
			};

		switch (field.value.kind)
		{
			case ValueKind::Bool:
				if (value.kind != ValueKind::Bool)
					return false;

				*static_cast<bool*>(data) = value.integer != 0;
				return true;

			case ValueKind::Float:
			{
				const std::optional<float> number = value.Get<float>();

				if (!number || !std::isfinite(*number))
					return false;

				*static_cast<float*>(data) = clamp(*number);
				return true;
			}

			case ValueKind::Float3:
			{
				if (value.kind != ValueKind::Float3 || value.floats.size() != 3
					|| !std::ranges::all_of(value.floats, [](float number) { return std::isfinite(number); }))
					return false;

				*static_cast<DirectX::XMFLOAT3*>(data) = { clamp(value.floats[0]), clamp(value.floats[1]), clamp(value.floats[2]) };
				return true;
			}

			case ValueKind::Enum:
			{
				const EnumDescription::Value* found = field.value.enumeration->Find(std::string_view(value.text));

				if (found == nullptr)
					return false;

				field.value.enumeration->Write(data, found->value);
				return true;
			}

			default:
				return false;
		}
	}

	void AddFields(std::vector<EditorSettingsField>& result, const TypeDescription& type, const void* object, const std::string& prefix,
		unsigned int depth)
	{
		for (const FieldDescription& field : type.GetFields())
		{
			const void* data = static_cast<const std::byte*>(object) + field.offset;

			EditorSettingsField& added = result.emplace_back();
			added.path = prefix + field.name;
			added.name = field.name;
			added.depth = depth;
			added.minimum = field.minimum;
			added.maximum = field.maximum;
			added.isColor = IsColor(field.name) && field.value.kind == ValueKind::Float3;

			if (field.value.kind == ValueKind::Struct)
			{
				added.value.kind = ValueKind::Struct;
				AddFields(result, *field.value.type, data, added.path + '.', depth + 1);
				continue;
			}

			added.value = ReadValue(field, data);

			if (field.value.kind == ValueKind::Enum)
				for (const EnumDescription::Value& value : field.value.enumeration->GetValues())
					added.enumValues.push_back(value.name);
		}
	}

	std::vector<std::byte> GetBytes(const EditorSceneSettings& settings)
	{
		ObjectWriter writer;
		writer.Write(settings.environment);
		writer.Write(settings.postProcess);
		writer.GetValues().Write(settings.timeScale);

		return writer.Finish();
	}

	class SettingsCommand : public EditorCommand
	{
	public:
		SettingsCommand(std::string path, DynamicValue value)
			:
			m_path(std::move(path)),
			m_value(std::move(value))
		{

		}

		virtual bool Do(EditorContext& context) override
		{
			if (!m_isDone)
			{
				m_before = EditorSettingsAccess::Get(context.scene);
				m_after = m_before;

				if (!EditorSettingsAccess::Set(m_after, m_path, m_value) || GetBytes(m_after) == GetBytes(m_before))
					return false;

				m_isDone = true;
			}

			EditorSettingsAccess::Apply(context.scene, m_after);

			return true;
		}

		virtual void Undo(EditorContext& context) override
		{
			EditorSettingsAccess::Apply(context.scene, m_before);
		}

		virtual size_t GetSize() const override
		{
			return sizeof(*this) + m_path.size();
		}

		virtual bool Merge(EditorCommand& next) override
		{
			const SettingsCommand* command = dynamic_cast<const SettingsCommand*>(&next);

			if (command == nullptr)
				return false;

			m_after = command->m_after;

			return true;
		}

	private:
		std::string m_path;
		DynamicValue m_value;
		EditorSceneSettings m_before;
		EditorSceneSettings m_after;
		bool m_isDone = false;
	};
}

EditorSceneSettings EditorSettingsAccess::Get(Scene& scene)
{
	return { scene.GetEnvironment(), scene.GetPostProcess(), scene.GetTimeScale() };
}

void EditorSettingsAccess::Apply(Scene& scene, const EditorSceneSettings& settings)
{
	scene.GetEnvironment() = settings.environment;
	scene.GetPostProcess() = settings.postProcess;
	scene.SetTimeScale(settings.timeScale);
}

std::vector<EditorSettingsField> EditorSettingsAccess::GetFields(const EditorSceneSettings& settings)
{
	EditorSceneSettings copy = settings;
	std::vector<EditorSettingsField> result;

	for (const Root& root : GetRoots(copy))
	{
		EditorSettingsField& added = result.emplace_back();
		added.path = root.name;
		added.name = root.name;
		added.value.kind = ValueKind::Struct;

		AddFields(result, root.type, root.object, std::string(root.name) + '.', 1);
	}

	EditorSettingsField& timeScale = result.emplace_back();
	timeScale.path = "timeScale";
	timeScale.name = "timeScale";
	timeScale.value = DynamicValue::Make(settings.timeScale);
	timeScale.minimum = 0.0;

	return result;
}

bool EditorSettingsAccess::Set(EditorSceneSettings& settings, std::string_view path, const DynamicValue& value)
{
	if (path == "timeScale")
	{
		const std::optional<float> number = value.Get<float>();

		if (!number || !std::isfinite(*number))
			return false;

		settings.timeScale = (std::max)(*number, 0.0f);
		return true;
	}

	for (const Root& root : GetRoots(settings))
	{
		const std::string_view name = root.name;

		if (!path.starts_with(name) || path.size() <= name.size() || path[name.size()] != '.')
			continue;

		std::string_view rest = path.substr(name.size() + 1);
		const TypeDescription* type = &root.type;
		std::byte* object = static_cast<std::byte*>(root.object);

		while (true)
		{
			const size_t dot = rest.find('.');
			const std::optional<size_t> index = type->FindField(rest.substr(0, dot));

			if (!index)
				return false;

			const FieldDescription& field = type->GetFields()[*index];
			object += field.offset;

			if (dot == std::string_view::npos)
				return WriteValue(field, object, value);

			if (field.value.kind != ValueKind::Struct)
				return false;

			type = field.value.type;
			rest.remove_prefix(dot + 1);
		}
	}

	return false;
}

bool EditorSettingsAccess::Change(EditorDocument& document, std::string_view path, const DynamicValue& value, std::uint64_t mergeKey)
{
	return document.Execute(std::make_unique<SettingsCommand>(std::string(path), value), mergeKey);
}
