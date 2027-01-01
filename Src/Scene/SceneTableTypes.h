#pragma once
#include "Audio/AudioSource.h"
#include "Audio/AudioTypes.h"
#include "Scene/Decals.h"
#include "Scene/Foliage.h"
#include "Scene/SceneTables.h"

class RenderTexture;
struct AudioGeometryMesh;

// the tables of the engine and the components which use them: decals, foliage, render textures and audio

// descriptions of types of the engine, which games can use as fields
void Describe(TypeBuilder<FoliageSettings>& type);
void Describe(TypeBuilder<AudioSourceDescription>& type); // without the bus, which is a pointer
void Describe(TypeBuilder<AudioMaterial>& type);

// the material of that name shows a render texture. The material itself is with the other materials
struct SceneMaterialTexture
{
	std::string material;
	std::shared_ptr<RenderTexture> texture; // null if it can't be created
	std::string problem; // why not
};

struct DecalImageTable
{
	using Type = DecalImage;
	static constexpr const char* name = "decalImages";

	static void Write(SceneTableWriter& context, const DecalImage& image);
	static std::shared_ptr<DecalImage> Read(SceneTableReader& context);
};

struct DecalMaterialTable
{
	using Type = DecalMaterial;
	static constexpr const char* name = "decalMaterials";

	static void Write(SceneTableWriter& context, const DecalMaterial& material);
	static std::shared_ptr<DecalMaterial> Read(SceneTableReader& context);
	static void Collect(ObjectReader& reader, PreparationNeeds& needs);
};

struct FoliageFieldTable
{
	using Type = FoliageField;
	static constexpr const char* name = "foliageFields";

	static void Write(SceneTableWriter& context, const FoliageField& field);
	static std::shared_ptr<FoliageField> Read(SceneTableReader& context);
};

struct RenderTextureTable
{
	using Type = RenderTexture;
	static constexpr const char* name = "renderTextures";

	static void Write(SceneTableWriter& context, const RenderTexture& texture);
	// created here, which needs the Graphics of the load context
	static std::shared_ptr<RenderTexture> Read(SceneTableReader& context);
};

struct MaterialTextureTable
{
	using Type = SceneMaterialTexture;
	static constexpr const char* name = "materialRenderTextures";

	static void Write(SceneTableWriter& context, const SceneMaterialTexture& link);
	static std::shared_ptr<SceneMaterialTexture> Read(SceneTableReader& context);
};

struct AudioClipTable
{
	using Type = AudioClip;
	static constexpr const char* name = "audioClips";

	static void Write(SceneTableWriter& context, const AudioClip& clip);
	static std::shared_ptr<AudioClip> Read(SceneTableReader& context);
	static void Collect(ObjectReader& reader, PreparationNeeds& needs);
};

struct AudioMeshTable
{
	using Type = AudioGeometryMesh;
	static constexpr const char* name = "audioMeshes";

	static void Write(SceneTableWriter& context, const AudioGeometryMesh& mesh);
	static std::shared_ptr<AudioGeometryMesh> Read(SceneTableReader& context);
};

std::vector<SceneTableType> CreateEngineSceneTables();

// of DecalComponent, FoliageComponent, CameraRenderTargetComponent, AudioSourceComponent and AudioGeometryComponent
std::vector<ComponentType> CreateTableComponentTypes();
