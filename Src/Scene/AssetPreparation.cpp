#include "AssetPreparation.h"

#include "Animation/AnimationSets.h"
#include "Assets/AssetLibrary.h"
#include "Assets/ModelContent.h"
#include "Audio/AudioSystem.h"
#include "Graphics/Bindables/Shader.h"
#include "Graphics/Bindables/Texture.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/ResourceList.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "Terrain/TerrainAssets.h"
#include "Terrain/TerrainFile.h"

#include "Material.h"
#include "Mesh.h"
#include "ModelData.h"
#include "ModelImporter.h"
#include "ModelMesh.h"
#include "PreparationNeeds.h"
#include "Prefab.h"
#include "SceneContent.h"
#include "SceneFile.h"
#include "SceneModelTypes.h"
#include "SurfaceShader.h"

#include <algorithm>
#include <deque>
#include <map>

namespace
{
	// what the jobs and the main thread steps of one model have to do
	struct ModelRequest
	{
		std::string path;
		bool hasAllMeshes = false; // at allScale
		float allScale = 1.0f;
		std::vector<PreparationNeeds::Mesh> meshes;
		std::set<float> animationScales;
		std::vector<ModelShapeDescription> shapes;
	};

	struct BuiltShape
	{
		ModelShapeDescription description; // with the root scale filled in
		std::shared_ptr<const PhysicsShape> shape;
	};

	// a tile of terrain which a job read
	struct ReadTerrain
	{
		AssetId id;
		std::shared_ptr<const TerrainTileData> tile;
		std::shared_ptr<const PhysicsHeightFieldShape> shape; // cooked, null without physics
		std::string error;
	};

	// read and checked content of a scene or prefab, with what it needs
	struct ReadContent
	{
		const AssetLibrary* library = nullptr;
		std::shared_ptr<SceneContentAsset> scene;
		std::shared_ptr<Prefab> prefab;
		std::unique_ptr<PreparationNeeds> needs;
	};
}

// only used by the main thread, jobs get copies and share what can't change
struct AssetPreparation::State : std::enable_shared_from_this<AssetPreparation::State>
{
	// one thing which is waited for, and what the main thread does with it then
	struct Item
	{
		std::function<bool()> isReady;
		std::function<void()> wait;
		std::function<void()> cancel;
		std::move_only_function<void(float weight)> run;
		float weight = 0.0f; // share of the progress, what run doesn't give to new items is done after it
	};

	State(JobSystem& jobSystem, const SceneLoadContext& loadContext, JobPriority jobPriority)
		:
		jobs(jobSystem),
		context(loadContext),
		priority(jobPriority)
	{}

	State(const State&) = delete;
	State& operator=(const State&) = delete;
	State& operator=(State&&) = delete;

	~State()
	{
		// running ones finish and free their results themselves, which hold nothing of the GPU
		for (Item& item : waiting)
			if (item.cancel)
				item.cancel();
	}

	void Fail(std::string reason)
	{
		if (error.empty())
			error = std::move(reason);
	}

	void Add(Item item)
	{
		given += item.weight;
		waiting.push_back(std::move(item));
	}

	// then(result, weight) runs on the main thread after work ran on a worker
	template<class F, class T>
	void AddJob(float weight, F work, T then)
	{
		auto job = jobs.Run(std::move(work), priority);

		Item item;
		item.isReady = [job]() { return job.IsDone(); };
		item.wait = [job]() { job.Wait(); };
		item.cancel = [job]() mutable { job.Cancel(); };
		item.run = [job, then = std::move(then)](float itemWeight) mutable
			{
				then(job.Get(), itemWeight);
			};
		item.weight = weight;

		Add(std::move(item));
	}

	// then(weight) runs once the handles are done
	template<class T>
	void AddHandles(float weight, std::shared_ptr<std::vector<PreparedHandle>> handles, T then)
	{
		Item item;
		item.isReady = [handles]() { return std::ranges::all_of(*handles, &PreparedHandle::IsDone); };
		item.wait = [handles]()
			{
				for (PreparedHandle& handle : *handles)
					handle.Wait();
			};
		item.run = [handles, then = std::move(then)](float itemWeight) mutable { then(itemWeight); };
		item.weight = weight;

		Add(std::move(item));
	}

	template<class T>
	void AddHandle(float weight, PreparedHandle handle, T then)
	{
		auto handles = std::make_shared<std::vector<PreparedHandle>>();
		handles->push_back(std::move(handle));

		AddHandles(weight, std::move(handles), std::move(then));
	}

	// the next Poll runs with the following UpdateMainThread
	void Schedule()
	{
		if (isPollQueued || isBeingWaitedFor || (waiting.empty() && ready.empty()))
			return;

		isPollQueued = true;

		auto token = std::make_shared<char>();
		poll = token;

		jobs.RunOnMainThread([weak = weak_from_this(), token = std::move(token)]()
			{
				if (const std::shared_ptr<State> state = weak.lock())
				{
					state->isPollQueued = false;
					state->MoveReady();
					state->Schedule();
				}
			});
	}

	// each ready item gets a function of its own, so that the budget of UpdateMainThread applies to each
	void MoveReady()
	{
		for (size_t i = 0; i < waiting.size();)
		{
			if (!waiting[i].isReady())
			{
				i++;
				continue;
			}

			ready.push_back(std::move(waiting[i]));
			waiting.erase(waiting.begin() + static_cast<ptrdiff_t>(i));

			if (!isBeingWaitedFor)
				jobs.RunOnMainThread([weak = weak_from_this()]()
					{
						if (const std::shared_ptr<State> state = weak.lock())
						{
							state->RunStep();
							state->Schedule();
						}
					});
		}
	}

	void RunStep()
	{
		if (ready.empty())
			return;

		Item item = std::move(ready.front());
		ready.pop_front();

		given = 0.0f;

		try
		{
			item.run(item.weight);
		}
		catch (...)
		{
			Fail(SceneContent::GetExceptionReason());
		}

		done += std::max(item.weight - given, 0.0f);

		// the GPU work of the last step, such as growing buffers, belongs to a frame before the one of the load.
		// The token expires once the function has run, or was dropped by a job system which is destroyed
		if (!isBeingWaitedFor && waiting.empty() && ready.empty())
		{
			auto token = std::make_shared<char>();
			settling = token;
			jobs.RunOnMainThread([token = std::move(token)]() {});
		}
	}

	bool IsDone()
	{
		if (waiting.empty() && ready.empty())
			return settling.expired();

		// the poll stays queued while something is left, only a job system which is destroyed drops it without running it
		if (isPollQueued && poll.expired())
		{
			Fail("The job system was destroyed before everything was prepared");
			return true;
		}

		return false;
	}

	void Wait()
	{
		if (IsDone())
			return;

		settling.reset();

		isBeingWaitedFor = true;

		while (!waiting.empty() || !ready.empty())
		{
			if (ready.empty())
			{
				MoveReady();

				// the calling thread runs the job if no worker has started it
				if (ready.empty())
					waiting.front().wait();

				continue;
			}

			RunStep();
		}

		isBeingWaitedFor = false;
	}

public: // what is prepared
	void AddTexture(const std::string& path, TextureType type, float weight)
	{
		Graphics& graphics = *context.graphics;

		if (!added.insert(Texture::GetIdentifier(path.c_str(), type, TextureFlags::None)).second)
			return;

		AddHandle(weight, Texture::Prepare(graphics, jobs, path.c_str(), type, TextureFlags::None, priority), [this, path, type](float)
			{
				Graphics& target = *context.graphics;
				std::shared_ptr<Texture> texture = Texture::GetResource(target, path.c_str(), type);

				// spreads the uploads of the GPU over frames. Waiting may happen where no command list is open
				if (!isBeingWaitedFor)
					texture->InitializeGraphicResources(target, target.GetRenderer().GetPipeline());

				held.push_back(std::move(texture));
			});
	}

	void AddShader(const wchar_t* name, ShaderType type, std::vector<ShaderMacro> macros, float weight)
	{
		if (!added.insert(Shader::GetIdentifier(name, type, macros)).second)
			return;

		PreparedHandle handle = Shader::Prepare(*context.graphics, jobs, name, type, macros, priority);

		AddHandle(weight, std::move(handle), [this, name, type, macros](float)
			{
				held.push_back(Shader::GetResource(*context.graphics, name, type, macros));
			});
	}

	// the variants which Mesh::CreateSurfaceTechnique takes, the same as in Material::Prepare
	static void AddSurfaceShaders(MaterialResources::SurfaceMacros& macros, const MaterialProperties::MaterialProperties& properties, std::vector<MaterialResources::Shader>& shaders)
	{
		if (properties.isTransparent)
			return;

		const SurfaceShaderDescription& description = SurfaceShaders::Find(properties.surface.shader)->GetDescription();

		if (description.movesVertices || description.clips)
			shaders.push_back({ L"VS", ShaderType::VertexShader, std::move(macros.depthVertex) });

		if (description.clips)
			shaders.push_back({ L"PS_GBuffer", ShaderType::PixelShader, std::move(macros.depthPixel) });

		if (description.movesVertices)
			shaders.push_back({ L"VS", ShaderType::VertexShader, std::move(macros.velocityVertex) });

		if (description.emissive)
			shaders.push_back({ L"PS_GBuffer", ShaderType::PixelShader, std::move(macros.emissivePixel) });
	}

	void AddMaterial(const std::string& filePath, const MaterialProperties::MaterialProperties& properties, bool isSkinned, float weight)
	{
		MaterialResources resources = Material::GetResources(filePath, properties, isSkinned);

		// those which Mesh adds for depth and velocity
		if (!properties.isTransparent)
			for (MaterialResources::Shader& shader : Mesh::GetImplicitShaders(isSkinned))
				resources.shaders.push_back(std::move(shader));

		if (resources.surface)
			AddSurfaceShaders(*resources.surface, properties, resources.shaders);

		const float share = weight / static_cast<float>(resources.textures.size() + resources.shaders.size());

		for (const MaterialResources::Texture& texture : resources.textures)
			AddTexture(texture.path, texture.type, share);

		for (MaterialResources::Shader& shader : resources.shaders)
			AddShader(shader.name, shader.type, std::move(shader.macros), share);
	}

	// materials and buffers of the meshes of a model
	void AddModelGraphics(const std::shared_ptr<const ModelData>& model, const ModelRequest& request, AssetId asset, float weight)
	{
		// the folder of the maps
		const size_t slash = request.path.find_last_of("/\\");
		const std::string folder = slash == std::string::npos ? std::string() : request.path.substr(0, slash + 1);

		struct MeshUse
		{
			std::uint32_t node = 0;
			std::uint32_t index = 0; // of the node
			float scale = 1.0f;
		};

		std::vector<MeshUse> uses;

		if (request.hasAllMeshes)
			for (std::uint32_t node = 0; node < model->nodes.size(); node++)
				for (std::uint32_t i = 0; i < model->nodes[node].meshes.size(); i++)
					uses.push_back({ node, i, request.allScale });

		for (const PreparationNeeds::Mesh& mesh : request.meshes)
		{
			const std::optional<std::uint32_t> node = SceneModelTypes::FindNode(*model, mesh.node, mesh.nodeName);

			// the load reports what is missing
			if (node && mesh.mesh < model->nodes[*node].meshes.size())
				uses.push_back({ *node, mesh.mesh, mesh.importScale });
		}

		// each mesh once, by the key of its geometry
		std::map<std::string, MeshUse> meshes;

		for (const MeshUse& use : uses)
		{
			const std::uint32_t mesh = model->nodes[use.node].meshes[use.index];

			meshes.emplace(model->skins.contains(use.node)
				? ModelImporter::GetSkinnedGeometryKey(asset, use.scale, use.node, mesh)
				: ModelImporter::GetGeometryKey(asset, use.scale, mesh), use);
		}

		if (uses.empty())
			return;

		// textures first, they take the longest
		const float materialWeight = weight * 0.7f;
		const float meshWeight = weight - materialWeight;

		std::vector<std::pair<std::uint32_t, bool>> materials; // index and whether skinned

		for (std::uint32_t i = 0; i < model->materials.size(); i++)
			materials.emplace_back(i, false);

		for (const auto& [node, skin] : model->skins)
			for (const std::uint32_t mesh : model->nodes[node].meshes)
				materials.emplace_back(model->meshes[mesh].material, true);

		for (const auto& [material, isSkinned] : materials)
			AddMaterial(folder, model->materials[material].properties, isSkinned, materialWeight / static_cast<float>(materials.size()));

		for (const auto& [key, use] : meshes)
		{
			const MeshData& mesh = model->meshes[model->nodes[use.node].meshes[use.index]];
			const auto skin = model->skins.find(use.node);

			std::span<const VertexInfluences> influences;

			if (skin != model->skins.end())
				influences = skin->second.meshes[use.index];

			// the mesh and the influences live as long as the model, which the jobs and this hold
			PreparedHandle handle = ModelMesh::Prepare(*context.graphics, jobs, model, mesh, use.scale, influences, key, priority);

			AddHandle(meshWeight / static_cast<float>(meshes.size()), std::move(handle),
				[this, &mesh, scale = use.scale, influences, key = key](float)
				{
					for (std::shared_ptr<const void>& buffer : ModelMesh::CreateBuffers(*context.graphics, mesh, scale, influences, key))
						held.push_back(std::move(buffer));
				});
		}
	}

	void AddModelShape(const std::shared_ptr<const ModelData>& model, const ModelShapeDescription& description, float weight)
	{
		if (std::shared_ptr<const PhysicsShape> shape = ModelShapes::FindShared(description))
		{
			held.push_back(std::move(shape));
			return;
		}

		std::function<void(const PhysicsShape&)> cook = context.physics != nullptr ? context.physics->GetShapeCooker() : nullptr;

		AddJob(weight, [model, description, cook]()
			{
				BuiltShape built{ description, nullptr };

				if (!built.description.rootScale)
					built.description.rootScale = ModelShapes::GetFileRootScale(*model);

				built.shape = ModelShapes::Build(*model, built.description);

				if (cook)
					cook(*built.shape);

				return built;
			}, [this, description](BuiltShape& built, float)
			{
				held.push_back(ModelShapes::Share(description, built.description, built.shape));
			});
	}

	void AddModel(ModelRequest request, float weight)
	{
		const std::string path = request.path;

		AddJob(weight, [path]() { return ModelContent::LoadShared(path); },
			[this, request = std::move(request)](const std::shared_ptr<const ModelData>& model, float modelWeight)
			{
				held.push_back(model);

				const AssetId asset = AssetLibrary::GetShared().Require(request.path, AssetType::Model);
				const bool hasMeshes = context.graphics != nullptr && (request.hasAllMeshes || !request.meshes.empty());
				const size_t animationCount = model->animations ? request.animationScales.size() : 0;
				const size_t smallCount = animationCount + request.shapes.size();

				// the rest is for reading the model, which is done now
				const float remaining = modelWeight * 0.9f;
				const float smallWeight = smallCount == 0 ? 0.0f : (hasMeshes ? remaining * 0.1f : remaining) / static_cast<float>(smallCount);

				if (model->animations)
					for (const float scale : request.animationScales)
						AddJob(smallWeight, [model, scale]() { return ScaleAnimationSet(*model->animations, scale); },
							[this, path = request.path, scale](AnimationSet& animations, float)
							{
								held.push_back(AnimationSets::Share(path, scale, [&animations]() { return std::move(animations); }));
							});

				for (const ModelShapeDescription& shape : request.shapes)
					AddModelShape(model, shape, smallWeight);

				if (hasMeshes)
					AddModelGraphics(model, request, asset, remaining - smallWeight * static_cast<float>(smallCount));
			});
	}

	// tiles and their colliders, then 'then' on the main thread
	void AddTerrains(const std::set<std::string>& paths, float weight, std::function<void()> then)
	{
		if (paths.empty())
		{
			then();
			return;
		}

		const AssetLibrary* library = context.assets;
		const std::function<void(const PhysicsShape&)> cook = context.physics != nullptr ? context.physics->GetShapeCooker() : nullptr;
		auto remaining = std::make_shared<size_t>(paths.size());
		auto following = std::make_shared<std::function<void()>>(std::move(then));

		for (const std::string& path : paths)
			AddJob(weight / static_cast<float>(paths.size()), [library, path, cook]()
				{
					ReadTerrain result;

					// what fails here is an issue of the load, and what comes after the tiles still has to run
					try
					{
						const AssetLibrary& used = library != nullptr ? *library : AssetLibrary::GetShared();

						result.id = used.Require(path, AssetType::Terrain);
						result.tile = std::make_shared<const TerrainTileData>(TerrainFile::Read(used.Load(result.id, AssetType::Terrain, TerrainFile::version)));

						if (cook)
						{
							result.shape = TerrainAssets::BuildShape(*result.tile);
							cook(*result.shape);
						}
					}
					catch (...)
					{
						result.error = SceneContent::GetExceptionReason();
					}

					return result;
				}, [this, library, remaining, following](ReadTerrain& read, float)
				{
					if (!read.error.empty())
						Fail(std::move(read.error));
					else
					{
						const AssetLibrary& used = library != nullptr ? *library : AssetLibrary::GetShared();
						std::shared_ptr<const TerrainTileData> tile = TerrainAssets::Share(used, read.id, std::move(read.tile));

						if (read.shape != nullptr)
							held.push_back(TerrainAssets::ShareShape(tile, std::move(read.shape)));

						held.push_back(std::move(tile));
					}

					if (--*remaining == 0)
						(*following)();
				});
	}

	// layer textures and colliders of the tiles of a content, after its tables
	void AddTerrainResources(const SceneContent::PreparedTables& tables, float weight)
	{
		if (context.graphics != nullptr)
			for (const std::shared_ptr<const TerrainTileData>& tile : tables.terrains)
				for (const TerrainLayer& layer : tile->layers)
				{
					// the usage of TerrainPass
					const std::pair<const std::string*, TextureType> textures[] = { { &layer.albedoTexture, TextureType::texture_albedo },
						{ &layer.normalTexture, TextureType::texture_normal }, { &layer.ormTexture, TextureType::texture_metalness_roughness } };

					for (const auto& [path, type] : textures)
						if (!path->empty())
							AddTexture(*path, type, weight * 0.5f / static_cast<float>(tables.terrains.size() * tile->layers.size() * 3));
				}

		if (context.physics == nullptr)
			return;

		// those of tiles which the content holds itself, the imported ones are made already
		for (const std::shared_ptr<const TerrainTileData>& tile : tables.colliderTerrains)
		{
			if (std::shared_ptr<const PhysicsHeightFieldShape> shape = TerrainAssets::FindSharedShape(tile))
			{
				held.push_back(std::move(shape));
				continue;
			}

			AddJob(weight * 0.5f / static_cast<float>(tables.colliderTerrains.size()), [tile, cook = context.physics->GetShapeCooker()]()
				{
					std::shared_ptr<const PhysicsHeightFieldShape> shape = TerrainAssets::BuildShape(*tile);
					cook(*shape);

					return shape;
				}, [this, tile](std::shared_ptr<const PhysicsHeightFieldShape>& shape, float)
				{
					held.push_back(TerrainAssets::ShareShape(tile, std::move(shape)));
				});
		}
	}

	void AddContent(SceneContent& content, const PreparationNeeds& needs, float weight)
	{
		// the load throws the same
		if (const std::string problem = content.FindMissingSystem(context); !problem.empty())
			Fail(problem);

		std::map<std::string, ModelRequest> models;

		const auto getModel = [&models](const std::string& path) -> ModelRequest&
			{
				ModelRequest& request = models[GetAssetPathKey(path)];

				if (request.path.empty())
					request.path = path;

				return request;
			};

		for (const PreparationNeeds::Mesh& mesh : needs.meshes)
			getModel(mesh.model).meshes.push_back(mesh);

		for (const auto& [path, scale] : needs.animations)
			getModel(path).animationScales.insert(scale);

		for (const ModelShapeDescription& shape : needs.modelShapes)
			getModel(shape.path).shapes.push_back(shape);

		auto shapes = content.GetShapeJobs();

		if (context.physics == nullptr)
			shapes.clear();

		const size_t count = models.size() * 4 + shapes.size() + needs.terrains.size() + 2;
		const float share = weight * 0.95f / static_cast<float>(count);

		for (auto& [key, request] : models)
			AddModel(std::move(request), share * 4.0f);

		for (auto& [index, create] : shapes)
			AddJob(share, [create = std::move(create), cook = context.physics->GetShapeCooker()]()
				{
					std::shared_ptr<const PhysicsShape> shape = create();
					cook(*shape);

					return shape;
				}, [&content, index = index](std::shared_ptr<const PhysicsShape>& shape, float)
				{
					content.SetPreparedShape(index, shape);
				});

		if (context.graphics != nullptr)
			for (const auto& [path, type] : needs.textures)
				AddTexture(path, type, share / static_cast<float>(needs.textures.size()));

		// clips are decoded before the tables create them
		auto clips = std::make_shared<std::vector<PreparedHandle>>();

		if (context.audio != nullptr)
			for (const auto& [path, isStreamed] : needs.clips)
				clips->push_back(context.audio->PrepareClip(jobs, path, isStreamed ? AudioLoadMode::Stream : AudioLoadMode::Decode, priority));

		// the tables find the imported tiles which the jobs read
		AddTerrains(needs.terrains, share * static_cast<float>(needs.terrains.size()), [this, &content, clips, share]()
			{
				AddHandles(share * 2.0f, clips, [this, &content](float tableWeight)
					{
						const SceneContent::PreparedTables tables = content.PrepareTables(context);

						if (!tables.problem.empty())
							Fail(tables.problem);

						AddTerrainResources(tables, tableWeight * (tables.materials.empty() ? 0.9f : 0.4f));

						if (context.graphics == nullptr)
							return;

						const float materialWeight = tableWeight * (tables.terrains.empty() ? 0.9f : 0.5f);

						for (const MaterialData& material : tables.materials)
							AddMaterial(material.filePath, material.properties, material.isSkinned, materialWeight / static_cast<float>(tables.materials.size()));
					});
			});
	}

	// reads the file in a job, then prepares its content
	template<class F>
	void AddFile(F read)
	{
		AddJob(1.0f, std::move(read), [this](ReadContent& file, float weight)
			{
				if (file.prefab)
				{
					// another one may be shared by now
					std::shared_ptr<Prefab> prefab = Prefab::Share(std::move(file.prefab), *file.library);
					held.push_back(prefab);
					AddContent(prefab->GetContent(), *file.needs, weight * 0.9f);
				}
				else
				{
					std::shared_ptr<SceneContentAsset> scene = SceneContentAsset::Share(std::move(file.scene));
					held.push_back(scene);
					AddContent(scene->content, *file.needs, weight * 0.9f);
				}
			});
	}

	static ReadContent ReadPrefab(const AssetLibrary& library, AssetId id)
	{
		ReadContent file;
		file.library = &library;
		file.prefab = Prefab::Read(id, library);
		file.needs = std::make_unique<PreparationNeeds>(&library);
		file.prefab->GetContent().CollectNeeds(*file.needs);

		return file;
	}

	static ReadContent ReadScene(const AssetLibrary& library, AssetId id)
	{
		ReadContent file;
		file.library = &library;
		file.scene = std::make_shared<SceneContentAsset>(library, id);
		file.needs = std::make_unique<PreparationNeeds>(&library);
		file.scene->content.CollectNeeds(*file.needs);

		return file;
	}

public:
	JobSystem& jobs;
	const SceneLoadContext context;
	const JobPriority priority;

	std::deque<Item> waiting;
	std::deque<Item> ready;
	std::vector<std::shared_ptr<const void>> held; // keeps what was prepared for the load
	std::set<std::string> added; // identifiers of textures and shaders
	std::string error;
	std::weak_ptr<void> settling;
	std::weak_ptr<void> poll;

	float done = 0.0f;
	float given = 0.0f; // weight of the items which the running step added
	bool isPollQueued = false;
	bool isBeingWaitedFor = false;
};

AssetPreparation::AssetPreparation(std::shared_ptr<State> state)
	:
	m_state(std::move(state))
{

}

AssetPreparation AssetPreparation::PrepareModel(JobSystem& jobs, const SceneLoadContext& context, std::string path, float scale,
	std::span<const ModelShapeType> shapes, JobPriority priority)
{
	auto state = std::make_shared<State>(jobs, context, priority);

	ModelRequest request;
	request.path = std::move(path);
	request.hasAllMeshes = true;
	request.allScale = scale;
	request.animationScales.insert(scale);

	for (const ModelShapeType type : shapes)
		request.shapes.push_back({ request.path, scale, type, std::nullopt });

	state->AddModel(std::move(request), 1.0f);
	state->Schedule();

	return AssetPreparation(std::move(state));
}

AssetPreparation AssetPreparation::PreparePrefab(JobSystem& jobs, const SceneLoadContext& context, std::string_view path, JobPriority priority)
{
	auto state = std::make_shared<State>(jobs, context, priority);

	state->AddFile([library = context.assets, path = std::string(path)]()
		{
			const AssetLibrary& used = library != nullptr ? *library : AssetLibrary::GetShared();

			return State::ReadPrefab(used, used.Require(path, AssetType::Prefab));
		});
	state->Schedule();

	return AssetPreparation(std::move(state));
}

AssetPreparation AssetPreparation::PreparePrefab(JobSystem& jobs, const SceneLoadContext& context, AssetId id, JobPriority priority)
{
	auto state = std::make_shared<State>(jobs, context, priority);

	state->AddFile([library = context.assets, id]() { return State::ReadPrefab(library != nullptr ? *library : AssetLibrary::GetShared(), id); });
	state->Schedule();

	return AssetPreparation(std::move(state));
}

AssetPreparation AssetPreparation::PrepareScene(JobSystem& jobs, const SceneLoadContext& context, std::string_view path, JobPriority priority)
{
	auto state = std::make_shared<State>(jobs, context, priority);

	state->AddFile([library = context.assets, path = std::string(path)]()
		{
			const AssetLibrary& used = library != nullptr ? *library : AssetLibrary::GetShared();

			return State::ReadScene(used, used.Require(path, AssetType::Scene));
		});
	state->Schedule();

	return AssetPreparation(std::move(state));
}

AssetPreparation AssetPreparation::PrepareScene(JobSystem& jobs, const SceneLoadContext& context, AssetId id, JobPriority priority)
{
	auto state = std::make_shared<State>(jobs, context, priority);

	state->AddFile([library = context.assets, id]() { return State::ReadScene(library != nullptr ? *library : AssetLibrary::GetShared(), id); });
	state->Schedule();

	return AssetPreparation(std::move(state));
}

AssetPreparation AssetPreparation::PrepareContent(JobSystem& jobs, const SceneLoadContext& context, SceneContent& content, JobPriority priority)
{
	auto state = std::make_shared<State>(jobs, context, priority);

	PreparationNeeds needs(context.assets);

	try
	{
		content.CollectNeeds(needs);
		state->AddContent(content, needs, 1.0f);
	}
	catch (...)
	{
		state->Fail(SceneContent::GetExceptionReason());
	}

	state->Schedule();

	return AssetPreparation(std::move(state));
}

bool AssetPreparation::IsValid() const
{
	return m_state != nullptr;
}

bool AssetPreparation::IsDone() const
{
	return m_state && m_state->IsDone();
}

bool AssetPreparation::HasFailed() const
{
	if (!m_state)
		return false;

	static_cast<void>(m_state->IsDone());

	return !m_state->error.empty();
}

const std::string& AssetPreparation::GetError() const
{
	static const std::string none;

	return HasFailed() ? m_state->error : none;
}

float AssetPreparation::GetProgress() const
{
	if (!m_state)
		return 0.0f;

	return m_state->IsDone() ? 1.0f : std::min(m_state->done, 0.999f);
}

void AssetPreparation::Wait()
{
	if (m_state)
		m_state->Wait();
}
