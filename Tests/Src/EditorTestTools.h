#pragma once
#include "TestApplication.h"

#include "EditorDocument.h"

#include "Assets/AssetReference.h"
#include "Scene/ComponentTypes.h"
#include "Scene/EntityFactory.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/IdComponent.h"
#include "Scene/Components/NameComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/UnsavedComponent.h"

#include <filesystem>
#include <format>
#include <fstream>

namespace EditorTest
{
	enum class Mode
	{
		Slow,
		Fast
	};

	struct Item
	{
		std::string name = "item";
		float value = 1.0f;
	};

	// a component of a game with one field of each kind which the editor treats in its own way
	struct Thing
	{
		DirectX::XMFLOAT3 tint = { 1.0f, 1.0f, 1.0f };
		DirectX::XMFLOAT3 offset = {};
		float amount = 0.5f;
		Mode mode = Mode::Slow;
		Entity target;
		std::vector<Item> items;
		AssetReference<AssetType::Texture> picture;
		std::string modelPath;
	};

	inline void Describe(EnumBuilder<Mode>& type)
	{
		type.SetName("EditorTestMode");
		type.Value("Slow", Mode::Slow);
		type.Value("Fast", Mode::Fast);
	}

	inline void Describe(TypeBuilder<Item>& type)
	{
		type.SetName("EditorTestItem");
		type.Field("name", &Item::name);
		type.Field("value", &Item::value);
	}

	inline void Describe(TypeBuilder<Thing>& type)
	{
		type.SetName("EditorTestThing");
		type.Field("tint", &Thing::tint);
		type.Field("offset", &Thing::offset);
		type.Field("amount", &Thing::amount).SetLimits(0.0, 1.0);
		type.Field("mode", &Thing::mode);
		type.Field("target", &Thing::target);
		type.Field("items", &Thing::items);
		type.Field("picture", &Thing::picture);
		type.Field("modelPath", &Thing::modelPath);
	}

	inline void RegisterThing()
	{
		static const bool isRegistered = (ComponentTypes::Register<Thing>(), true);
		static_cast<void>(isRegistered);
	}

	// a folder of one test, removed with it
	struct Folder
	{
		std::filesystem::path path;

		Folder()
		{
			static int count = 0;
			path = std::filesystem::temp_directory_path() / std::format("TeleiosEditorTests-{}-{}", GetCurrentProcessId(), count++);
			std::filesystem::create_directories(path);
		}

		~Folder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}

		Folder(const Folder&) = delete;
		Folder& operator=(const Folder&) = delete;

		void Write(const std::filesystem::path& file, std::string_view text) const
		{
			std::filesystem::create_directories((path / file).parent_path());
			std::ofstream(path / file, std::ios::binary) << text;
		}
	};

	inline std::string Read(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);

		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	// what an editor switches off
	class Application : public TestApplication
	{
	public:
		using HeadlessApplication::SetSimulating;
	};

	// the document of an editor on a headless application, with a camera of the viewport as the editor makes one
	struct World
	{
		Application app;
		Folder folder;
		std::unique_ptr<EditorDocument> document;
		Entity viewCamera;

		explicit World(size_t historyLimit = EditorHistory::defaultByteLimit)
		{
			RegisterThing();
			app.Initialize();
			app.SetSimulating(false);

			SceneLoadContext context;
			context.physics = app.physics.get();
			context.audio = app.audio.get();

			document = std::make_unique<EditorDocument>(app.scene, context, historyLimit);
			document->SetViewCamera([this](Scene& scene, Entity)
				{
					viewCamera = EntityFactory::CreateCamera(scene);
					scene.GetRegistry().Add<UnsavedComponent>(viewCamera);
					scene.SetActiveCamera(viewCamera);

					return viewCamera;
				});

			Frame([this]() { document->New(); });
		}

		// as the editor does it: in OnUpdate, before the scene is updated
		void Frame(const std::function<void()>& action = {})
		{
			app.update = [&](float) { if (action) action(); };
			app.Step(1.0f / 60.0f);
			app.update = nullptr;
		}

		Registry& GetRegistry()
		{
			return app.scene.GetRegistry();
		}

		std::uint64_t GetId(Entity entity)
		{
			return GetRegistry().Get<IdComponent>(entity).id;
		}

		std::uint64_t Create(const std::string& name, DirectX::XMFLOAT3 position = {})
		{
			std::uint64_t id = 0;
			Frame([&]() { id = GetId(app.CreateEntityAt(name, position)); });

			return id;
		}

		Entity Find(std::uint64_t id)
		{
			return document->Find(id);
		}

		// the bytes of the scene as a file gets them
		std::string Save()
		{
			const std::filesystem::path path = folder.path / "save.scene";
			bool isSaved = false;

			Frame([&]() { isSaved = document->SaveAs(path); });

			return isSaved ? Read(path) : std::string();
		}
	};
}
