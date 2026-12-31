# Model geometry and import

Checked at: afacff3 (2026-12-31)
Covers: Src/Scene/ModelImporter.cpp Src/Scene/ModelImporter.h Src/Scene/ModelMesh.cpp Src/Scene/ModelMesh.h Src/Scene/Mesh.cpp Src/Scene/Mesh.h Src/Scene/FbxImporter.cpp Src/Scene/FbxImporter.h Src/Scene/PrimitiveMesh.cpp Src/Scene/Material.cpp Src/Scene/Components/ModelComponent.h Src/Scene/Components/TransformComponent.cpp Src/Scene/Components/JointAttachmentComponent.h Src/Scene/Systems/MeshSystem.cpp Src/Scene/Systems/AnimationSystem.cpp Src/Scene/Scene.cpp Src/Graphics/Data/DynamicVertex.h Src/Graphics/Data/DynamicVertex.cpp Src/Graphics/Bindables/VertexBuffer.h Src/Graphics/Bindables/VertexBuffer.cpp Src/Graphics/Bindables/IndexBuffer.h Src/Graphics/Bindables/IndexBuffer.cpp Src/Graphics/Bindables/InputLayout.cpp Src/Graphics/Core/OcclusionPrimitives.h Src/Graphics/Core/OcclusionPrimitives.cpp Src/Graphics/Core/ResourceList.h Src/Animation/AnimationImporter.h Src/Animation/AnimationImporter.cpp Src/Animation/AnimationSet.h Src/Animation/Skeleton.h Src/Animation/Skeleton.cpp Src/Animation/AnimationClip.h Src/Animation/SkinData.h Src/Animation/GltfFile.h Src/Animation/GltfInterpolation.h Src/Physics/PhysicsShape.h Src/Physics/PhysicsShape.cpp Src/Physics/PhysX/PhysXGeometry.cpp Src/Shaders/VS.hlsl Src/System/ContentPaths.cpp Sandbox/Src/Playground/PlaygroundCourse.cpp ThirdParty/ufbx/ufbx.h (only the thread option note)
Uncommitted at the time: none

Outdated since imported files (part 6 of milestone 2): the readers of source files and `TextureProcessor` are in `Importer/`, `TextureCache` is gone, and the engine loads models and textures through `Src/Assets/`. Recheck findings about those.

## Answer

**1. Path from file to GPU (static, skinned, animated).**

Static and animated share the front half:

- `ModelImporter::AddModelFromFile(Graphics&, const char* path, float scale, Scene&) -> Entity` (`ModelImporter.h:18`, `.cpp:64`) calls `AddModelsFromFile(graphics, path, scale, 1, scene)`. Needs Graphics (it creates Materials and entities).
- `ModelImporter::AddModelsFromFile(Graphics&, const char*, float scale, unsigned count, Scene&) -> std::vector<Entity>` (`.cpp:71-124`). Splits the path (`:76-98`), resolves it with `ContentPaths::ResolveAsset` (`:100`), builds `ModelFile` (`:103`), names the model with `aiScene::GetShortFilename` (`:106`), makes cameras and lights (`:110-111`, inside a loop of `count`), makes materials (`:114`), then branches on `IsAnimated` (`:116`).
- `ModelFile::ModelFile(const std::string& file)` (`AnimationImporter.cpp:217-241`). No Graphics. `.fbx` goes to `FbxImporter::Read` (`:225`). `.obj` and `.gltf` go to `AnimationImporter::ReadScene` with an `Assimp::Importer` (`:230-231`). `.glb` and other extensions throw.
- `AnimationImporter::ReadScene(Assimp::Importer&, const std::string& file) -> const aiScene*` (`AnimationImporter.cpp:258-291`). No Graphics. Two post-processing passes (see question 8).

Static models go to `PushModel(Graphics&, Scene&, modelName, scale, aiNode*, aiMesh**, aiMaterial**, path, Entity parent) -> Entity` (`ModelImporter.cpp:477-525`). It makes one entity per node, sets the node transform (`:486-487`), adds `ModelComponent` (`:491-495`), and for each mesh calls `ModelMesh::Build(graphics, entity, aiMesh*, scale)` (`:510`). Material names are `modelName + '@' + materialName` (`:511`). Children recurse with the node entity as parent.

Animated models (any bones or animations, `IsAnimated` at `:36-46`) go to `AddAnimatedModels(Graphics&, Scene&, const aiScene&, filePath, modelName, scale, path, roots, count)` (`ModelImporter.cpp:126-251`):

- `AnimationImporter::LoadAnimationSet(path, scale, &importedScene)` (`:128`), see question 5.
- `AnimationImporter::GetJointNodes(importedScene)` (`:129`) gives the nodes in joint order.
- `AnimationImporter::LoadSharedSkins(path, animations->skeleton, scale)` (`:142`), only for `.gltf` with a mesh used by several skins.
- For each joint node with meshes (`:144-186`): `IsSkinned` (`:27-34`). Skinned nodes get material `modelName@name#skinned` (`:166-174`). `AnimationImporter::BuildSkin(meshes, skeleton, joint, scale, nodeSkin*)` (`:179-185`) returns `SkinData`.
- Per copy (`:198-203`): one root entity with `ModelComponent` and `AnimatorComponent(animations)`.
- Per mesh node (`:205-249`): one entity, child of the root (`:234`). Each mesh is built with `ModelMesh::BuildSkinned(graphics, entity, aiMesh*, scale, span<VertexInfluences>, geometryKey)` (`:225`, key at `:223`) or `ModelMesh::Build` (`:228`). Then `MaterialComponent`, `MeshComponent`, and either `SkinComponent` (palette, jointBounds, animator; `:238-242`) or `JointAttachmentComponent` (animator, joint; `:245-247`).

Geometry (`ModelMesh.cpp`):

- `ModelMesh::Build(Graphics&, Entity, aiMesh*, float scale) -> Mesh` (`ModelMesh.h:15`, `.cpp:210-213`) calls `BuildMesh` with no influences and the key `mesh->mName`.
- `ModelMesh::BuildSkinned(Graphics&, Entity, aiMesh*, float, span<const VertexInfluences>, const std::string& geometryKey) -> Mesh` (`ModelMesh.h:18`, `.cpp:215-220`).
- `BuildMesh` (`.cpp:185-207`) makes one `RenderTechnique(JobType::GBuffer)` with one `RenderGraphicsGeometryStep(entity)`. It calls `HandleVertexData` (`:34-167`) and `HandleIndiceData` (`:169-180`), adds `PrimitiveTechnology` (triangle, `:200`), and if skinned `Mesh::SetSkinned(depthInputLayout)` (`:195`).
- `HandleVertexData` builds two `DynamicVertex` buffers and their entries: the attribute buffer (`:81-115`, entry through `GetVertexEntry` at `:114`) and the position-only buffer (`:132-158`). It also sets the bounding box (`:155`) and the input layout (`:164`).
- `HandleIndiceData` builds `std::vector<unsigned int>` from the faces (`:171-177`), then `IndexBufferEntry::GetResource(graphics, geometryKey + "#IndexBuffer", std::move(indices))` (`:178-179`).
- `Mesh::Initialize(Graphics&, Pipeline&)` (`Mesh.cpp:12-19`) runs later, from `MeshSystem::InitializeNewMeshes` (`MeshSystem.cpp:162`). Each step initializes, then `CreateImplicitTechniques` (`Mesh.cpp:68-100`) adds the Depth technique (`CreateDepthTechnique`, `:102-173`) and the Velocity technique (`CreateVelocityTechnique`, `:175-222`). Both need Graphics (shaders, topology, static sampler).

Needs Graphics, per step:

| Step | Signature | Graphics? |
| --- | --- | --- |
| `ModelFile` ctor | `(const std::string&)` | no |
| `ReadScene` | `(Assimp::Importer&, const std::string&)` | no |
| `FbxImporter::Read` | `(const std::string&) -> std::unique_ptr<aiScene>` | no |
| `LoadAnimationSet` | `(path, scale, const aiScene* = nullptr)` | no (static cache) |
| `Import`, `GetJointNodes`, `LoadSharedSkins`, `BuildSkin` | see question 5 | no |
| `DynamicVertex` (layout, ctor, `EmplaceBack`, `GetPropety`) | `DynamicVertex.h:121-234` | no |
| `BoundingBox(const DynamicVertex&)` | `OcclusionPrimitives.h`, `.cpp:4` | no |
| `InputLayout::GetResource` | `(Graphics&, layout)`, `InputLayout.cpp:19` | parameter only, the ctor ignores it (inferred) |
| `VertexBufferEntry::GetResource` | `(Graphics&, id, DynamicVertex&)` or `(Graphics&, id, void*, layout, count)`, `VertexBuffer.cpp:103-111` | yes, buffer push |
| `IndexBufferEntry::GetResource` | `(Graphics&, id, std::vector<unsigned int>&&)`, `IndexBuffer.cpp:102-105` | yes, buffer push |
| `ModelMesh::Build` / `BuildSkinned` | see above | yes (the entries) |
| `Mesh::Initialize` / `CreateDepthTechnique` | `Mesh.cpp:12`, `:102` | yes |

**2. Data of one mesh before the GPU.**

Attribute buffer (`VertexBufferEntry`, key `<key>#AttributeBuffer`). Elements in this order (`ModelMesh.cpp:55-76`), each with `DynamicVertex::ElementMap` format and semantic (`DynamicVertex.h:29-118`):

1. `Position`: R32G32B32_FLOAT, `POSITION`, offset 0, always. Scaled by import scale (`:91`).
2. `TextureCoords`: R32G32_FLOAT, `TEXCOORDS`, only if `mTextureCoords[0]` exists (`:57-58`). Raw UV.
3. `Normal`: R32G32B32_FLOAT, `NORMAL`, if normals (`:60-61`). Not scaled.
4. `Tangent` and `Bitangent`: R32G32B32_FLOAT, `TANGENT` and `BITANGENT`, only if both exist (`:63-67`). Not scaled.
5. `Color4`: R32G32B32A32_FLOAT, `COLOR`, if `mColors[0]` (`:69-70`).
6. `BlendIndices`: R16G16B16A16_UINT, `BLENDINDICES`, skinned only (`:72-76`).
7. `BlendWeight`: R32G32B32A32_FLOAT, `BLENDWEIGHT`, skinned only (`:72-76`).

All elements use semantic index 0 and input slot 0, per vertex (`DynamicVertex.cpp:25-44`).

Position-only buffer (key `<key>#PositionBuffer`, `:117-158`):

- Unskinned: `Position` only, stride 12.
- Skinned: `Position`, then `TextureCoords` if UVs exist, `BlendIndices`, `BlendWeight` (`:120-130`).

Input layouts. The attribute layout is bound as the step's `InputLayout` (`:164`). For depth and velocity (`Mesh.cpp:119-133`, `:191-197`):

- Skinned: the position-only layout (`m_depthInputLayout`, `:160-161`).
- Unskinned: the full attribute layout, bound against the position buffer (stride 12). Extra elements are unused because the depth VS declares only the macro-selected inputs (`VS.hlsl:65-111`: `INPUT_TEXCCORDS`, `INPUT_NORMAL`, `INPUT_TANGENT`, `INPUT_BITANGENT`, `INPUT_SKINNING`). Depth passes only `INPUT_TEXCCORDS` (when opacity) and `INPUT_SKINNING` (`Mesh.cpp:144-150`). So the VS reads only POSITION (and TEXCOORDS, BLEND*) (inferred from the macros, not from a compile test).
- Depth/velocity draw from the attribute buffer only when opacity needs UVs and the mesh is unskinned (`Mesh.cpp:122-125`), otherwise from the position buffer.

Index buffer: always `R32_UINT`, stride 4 (`IndexBuffer.cpp:10`, `ModelMesh.cpp:171-179`). Key `IndexBuffer#4`. Triangles are read from `mFaces` as `faceIndex * 3 + i` using the first face's index count (`:171-176`). ReadScene and FBX both triangulate.

Topology: `D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE` (`ModelMesh.cpp:200`). The concrete D3D topology is set in `PrimitiveTechnology.cpp:54` (triangle type).

Bounding box:

- Unskinned: `BoundingBox(positionOnlyVertexBuffer)` (`ModelMesh.cpp:155`), i.e. the min and max of scaled positions, with the count from `GetNumVertices()` (`OcclusionPrimitives.cpp:93-110`).
- Skinned: bind-pose box from scaled positions, one point each (`ModelMesh.cpp:150`). Later replaced by the animation (`SkinComponent.jointBounds`).
- Box is set on the step (`:155`), then `MeshSystem::UpdateBoundingBox` merges the steps (`MeshSystem.cpp:74-84`).

Scale and node transform:

- Import scale is applied to vertex positions only (`ModelMesh.cpp:91`, `:140`), and to skin: bone offset translation (`AnimationImporter.cpp:513`), glTF inverse bind translation (`:198-199`), joint bind position (`:349`), joint space bounds (`:538`), clip positions (`:82`). Normals, tangents, scales and rotations are not scaled (`:84`, `:351`).
- Static node transform: not baked into geometry. `PushModel` sets the entity's `TransformComponent` with `SetFromMatrix(transform, {0,0,0}, scale)` (`ModelImporter.cpp:486-487`). That function scales the translation (`TransformComponent.cpp:48-50`), keeps the decomposed scale unscaled, and sets rotation. Child nodes keep their own transforms relative to parents (`SetParent`, `:519`, `:522`).
- Animated: `AddAnimatedModels` does not set node transforms. Joints get their pose from `AnimatorComponent`, and non-skinned mesh entities follow it through `JointAttachmentComponent` with identity offset (`JointAttachmentComponent.h:12`, `AnimationSystem.cpp:56-86`). Skinned vertices use palette matrices from `SkinComponent` (`AnimationSystem.cpp:88+`).
- FBX: `target_unit_meters = 1` and geometry is converted, so the node transforms are baked into the geometry by ufbx, not by the engine (`FbxImporter.cpp:646-661`). Import scale is then applied by `ModelMesh` as for assimp.

**3. The off-by-one.**

- `DynamicVertex` counter: `DynamicVertex.h:231` (`int m_numVertices`), `DynamicVertex.cpp:155` (initialized to `-1`), `:166-169` (`EmplaceBack` increments), `:173` (`Back()` indexes with it), `:186-189` (`GetNumVertices()` returns it). After N `EmplaceBack` calls, `GetNumVertices()` is N-1.
- The extra read: `ModelMesh.cpp:41`, `size_t numVertices = isSkinned ? mesh->mNumVertices : mesh->mNumVertices + 1;`. Used at `:81` (attribute alloc), `:83` (loop), `:132` (position-only alloc), `:135` (loop). So the loop reads `mesh->mVertices[mNumVertices]`, and the same index on normals, UVs, tangents, bitangents, colors (`:89-107`, `:139-147`). That is one element past the assimp array (out of bounds, undefined behaviour). The value is written into the DynamicVertex memory, which has room for it.
- Users of `GetNumVertices()`:
  - `VertexBuffer.cpp:38` (throws if `<= 0`), `:40` (count for push), `:98` (`VertexBufferEntry(graphics, DynamicVertex&)` ctor, count for the push).
  - `OcclusionPrimitives.cpp:95` (`BoundingBox::Add(DynamicVertex&)`, used at `ModelMesh.cpp:155` and by the bounding box ctor).
  - `ModelMesh.cpp:19-25`: `GetVertexEntry` uses `GetResource(name, vertexBuffer)` for unskinned (so `GetNumVertices()` = mNumVertices, which is correct by accident), and passes `mesh->mNumVertices` explicitly for skinned.
  - Not used by: `PrimitiveMesh.cpp:266` passes the real count explicitly (comment at `:265`). No Tests or Sandbox code calls `GetNumVertices`.
- Net effect: for unskinned meshes the number pushed is correct (`mNumVertices`), so the only harm is the out-of-bounds read of one element per array.
- FBX: `FbxImporter.cpp:77-87` (`MakeVertexArray`) allocates `size + 1` zeroed elements, so ModelMesh's read is inside allocated memory for FBX. Assimp arrays have no padding.
- To fix together: `ModelMesh.cpp:41` to `mNumVertices`; keep the explicit count in `GetVertexEntry` (already done for skinned) and in `PrimitiveMesh`; if `DynamicVertex` is changed to count from 0, `Back()` at `DynamicVertex.cpp:173` must index `count - 1`, and `VertexBuffer.cpp:38/40/98` and `OcclusionPrimitives.cpp:95` keep working. The FBX pad (`FbxImporter.cpp:81`) can stay or go once nothing reads past the end. ARCHITECTURE.md section 9 describes this correctly.

**4. `FbxImporter`.**

- `FbxImporter::Read(const std::string& file) -> std::unique_ptr<aiScene>` (`FbxImporter.h:13`, `.cpp:644-710`). It reads with ufbx (`ufbx_load_file_len`, `:664`), not assimp. Options are at `:646-661`: left-handed Y-up, meters, mirror on Z, geometry-space conversion, compensated inherit mode, generated and normalized normals and tangents, cleaned skin weights, Blender PBR materials, embedded data ignored.
- Its output is an `aiScene` built by hand from the ufbx scene: nodes (`BuildNode`, `:617-641`), meshes with triangles, UVs flipped (`:168`), tangents calculated if the file has none (`CalculateTangents`, `:90-137`, used at `:201-202`), bones with weights (`FillBones`, `:208-270`, four largest, normalized), materials (`CreateMaterial`, `:386-453`), and animations baked with ufbx (`CreateAnimation`, `:554-614`).
- Callers: `ModelFile::ModelFile` (`AnimationImporter.cpp:223-226`) and `Tests/Src/FbxImporterTests.cpp`. Nothing else in Src calls it.
- Failures throw (`:666-674`).
- The aiScene from it goes through the same code as assimp scenes (ModelImporter, AnimationImporter). It skips `ReadScene`'s post-processing, because ufbx already did the equivalent.

**5. Animation types for an assimp-free file.**

Types (all plain data):

- `AnimationSet` (`AnimationSet.h:6-23`): `Skeleton skeleton`; `std::vector<AnimationClip> clips`; `float scale`. Has `FindClip(name)`.
- `Skeleton` (`Skeleton.h:27-43`): `std::vector<Joint> m_joints`; `std::unordered_map<std::string, std::uint32_t> m_jointNames` (derived from names, rebuilt in the ctor, `Skeleton.cpp:6-16`). Ctor throws if a parent does not come before its child.
- `Joint` (`Skeleton.h:17-24`): `std::string name`; `std::uint32_t parent` (`Joint::none` = 0xFFFFFFFF); `JointTransform bindTransform`.
- `JointTransform` (`Skeleton.h:10-15`): `XMFLOAT3 position`; `XMFLOAT4 rotation` (x, y, z, w); `XMFLOAT3 scale`.
- `AnimationClip` (`AnimationClip.h:35-40`): `std::string name`; `float duration` (seconds); `std::vector<JointTrack> tracks`.
- `JointTrack` (`AnimationClip.h:27-33`): `std::uint32_t joint`; `AnimationKeys<XMFLOAT3> positions`; `AnimationKeys<XMFLOAT4> rotations`; `AnimationKeys<XMFLOAT3> scales`.
- `AnimationKeys<T>` (`AnimationClip.h:17-24`): `AnimationInterpolation interpolation` (enum class `Step`, `Linear`, `Cubic`; default `Linear`); `std::vector<float> times`; `std::vector<T> values`; `std::vector<T> inTangents`; `std::vector<T> outTangents` (Cubic only).
- `SkinData` (`SkinData.h:22-27`): `std::vector<SkinPaletteEntry> palette`; `std::vector<BoundingBox> jointBounds` (one per palette entry; `BoundingBox` is `XMFLOAT3 min`, `XMFLOAT3 max`); `std::vector<std::vector<VertexInfluences>> meshes` (per mesh, `mNumVertices` entries).
- `SkinPaletteEntry` (`SkinData.h:9-13`): `std::uint32_t joint`; `XMFLOAT4X4 inverseBind`.
- `VertexInfluences` (`SkinData.h:15-19`): `std::array<std::uint16_t, 4> indices`; `std::array<float, 4> weights`.
- `NodeSkin` (`AnimationImporter.h:42-47`): `std::vector<std::uint32_t> joints`; `std::vector<XMFLOAT4X4> inverseBinds`. Only used during import of shared glTF skins; the result is copied into `SkinData` by `BuildSkin`.

So a file that stores `AnimationSet` + `SkinData` per node + the mesh geometry (attribute and index arrays, the bounding boxes) + the node list (names, parent, mesh indices, joint index, node transform) + the material names and properties + `ModelComponent` data (`filePath`, `importScale`, `nodeName`, `ModelComponent.h:5-11`) would recreate an animated model without assimp. Clip sampling in `Src/Animation/` needs no GPU (ARCHITECTURE section 7 / Animation).

Functions which need a file or an aiScene:

- Needs a file: `ModelFile` ctor (`AnimationImporter.cpp:217`); `AnimationImporter::ReadScene` (`:258`, reads the file through assimp); `LoadAnimationSet` when no scene is passed (`:310-314`, reads `path` through `ModelFile`); `GltfInterpolation::Apply(set, targetFile)` (`:318-319`, reads the `.gltf` again for STEP and CUBICSPLINE keys); `LoadSharedSkins` (`:374-464`, `.gltf` only, reads via `GltfFile`); `FbxImporter::Read` (`:644`).
- Needs an aiScene: `AnimationImporter::Import(const aiScene&, scale)` (`:326-361`); `GetJointNodes(const aiScene&)` (`:363-372`); `BuildSkin(span<const aiMesh*>, ...)` (`:466-557`, reads `aiBone` names, offset matrices, weights, `mNumVertices`, `mVertices`); internal `ImportClip(aiAnimation&)` (`:45-92`); `ModelImporter::ProcessMaterialProperties(aiMaterial*)` (`ModelImporter.cpp:324`); `ProcessCameras` and `ProcessLights` (`:253-300`).
- Pure: `Skeleton`, `FindJoint`, `AnimationSet::FindClip`, and the types above.

**6. `ResourceList` keys for model geometry.**

- `ResourceList::GetResourceByID<T>(identifier, ...)` keys by `(typeid(T), identifier)` (`ResourceList.h:22-35`, `:56`). The map is one static `unordered_map` (`:67-71`). `ClearUnusedResources` drops entries with `use_count() == 1` at the end of each frame (`:37-53`).
- Unskinned meshes (`ModelMesh.cpp:212`): `geometryKey = mesh->mName.C_Str()`. Derived names: `<name>#AttributeBuffer` (`:113`), `<name>#PositionBuffer` (`:157`), `<name>#IndexBuffer` (`:178`). They are keyed by type, so a `VertexBufferEntry` and an `IndexBufferEntry` with the same identifier do not collide.
- Skinned meshes (`ModelImporter.cpp:223`): `std::format("{}#{}#{}#{}", path, scale, joint, meshIndexInScene)`. `path` is the raw argument (not the resolved path). The scale is formatted with the default float format (1.0 gives `1`).
- Scale is not part of the unskinned key, so two loads of the same mesh name at different scales share the first one's geometry while the entry lives. Two files whose meshes have the same name also collide. Assimp names are only what the file says. FBX names are `<resolved file>#<typed id>#<index>` (`FbxImporter.cpp:505`), so they are unique per file, but still not per scale.
- An unnamed assimp mesh gives the key `#AttributeBuffer` (inferred from `mName` being empty). All unnamed meshes would then share geometry. Not tested.
- Also note: `VertexBuffer#<layout identifier>` and `InputLayout#<layout identifier>` are per layout, not per mesh (`VertexBuffer.cpp:32`, `InputLayout.cpp:24-28`). `IndexBuffer#<stride>` (`IndexBuffer.cpp:30`).

**7. Physics input and existing collider code.**

- `PhysicsConvexShape(std::span<const XMFLOAT3> points)` (`PhysicsShape.h:106-118`, `.cpp:112-118`): copies the points, needs at least 4, runs `CheckPoints`. Cooked at first body creation with `eCOMPUTE_CONVEX | eSHIFT_VERTICES` (`PhysXGeometry.cpp:258-297`). It throws if the points are flat (`HasVolume`, `:264`).
- `PhysicsMeshShape(std::span<const XMFLOAT3> vertices, std::span<const std::uint32_t> indices)` (`PhysicsShape.h:120-136`, `.cpp:130-144`): copies both. Needs at least one triangle, indices a multiple of 3, every index below the vertex count, then `CheckPoints`. Triangles are `indices[3i..3i+2]` with the engine winding. Cooked with weld tolerance 0.001 (`PhysXGeometry.cpp:299-330`, weld at `:318-320`).
- Read back: yes. `PhysicsConvexShape::GetPoints()` (`PhysicsShape.h:114`), `PhysicsMeshShape::GetVertices()` and `GetIndices()` (`:130-131`) return const references to the copies.
- Existing model-to-collider code: none (confirmed by search over Src, Sandbox and Tests, excluding Build). Users of `PhysicsMeshShape` are `Sandbox/Src/Playground/PlaygroundCourse.cpp:430-435` (a literal pyramid), `Tests/Src/PhysicsBodyTests.cpp:83`, `Tests/Src/PhysicsQueryTests.cpp:52`. Users of `PrimitiveMesh::GetPhysicsShape` (`PrimitiveMesh.cpp:342`) are the primitive samples (`Sandbox/Src/PhysicsSampleApplication.cpp:92`, `Sandbox/Src/EcsSampleApplication.cpp:57, 174`).
- Triangles from a model file: not available today. `ModelMesh` keeps only GPU entries and the bounding box. The `DynamicVertex` and index vector are locals (`ModelMesh.cpp:81`, `:172`). So the triangles would come from the `aiMesh` (positions times scale as in `ModelMesh.cpp:91`, faces as in `:171-176`), or a new CPU copy. Nothing reads the GPU buffers back.
- Constraint: child entities cannot have a physics body (`Scene.cpp:431`). In `PushModel` and `AddAnimatedModels` mesh entities are children, so a collider must sit on a root entity, with node transforms baked into the collider points, or on a new top-level entity.

**8. Assimp post-processing flags.**

- `AnimationImporter::ReadScene` (`AnimationImporter.cpp:258-291`), used for `.obj` and `.gltf`:
  - First `ReadFile` (`:263-270`): `aiProcess_ConvertToLeftHanded`, `aiProcess_Triangulate`, `aiProcess_SortByPType`, `aiProcess_GenUVCoords`, `aiProcess_OptimizeMeshes`, `aiProcess_ValidateDataStructure`, `aiProcess_LimitBoneWeights`.
  - Then `ApplyPostProcessing(GenNormals | CalcTangentSpace)` (`:261`, `:280`). It runs as a separate pass so that bone weights can be restored by `CollectWeights` / `RestoreWeights` (`:108-168`, `:275-288`). The code says GenNormals and CalcTangentSpace need one vertex per face corner (`:260`).
- `ParticleAssets.cpp:172-178` uses its own assimp flags (`ConvertToLeftHanded`, `Triangulate`, `GenSmoothNormals`, `PreTransformVertices`, `SortByPType`). Not part of model import.
- `Tests/Src/AnimationTests.cpp:712-714` reads with a similar set for comparison.
- FBX uses no assimp flags, since it does not call assimp.
- Inferred: `GenNormals` only fills missing normals and `CalcTangentSpace` only meshes with UVs, so meshes without UVs have no tangents.

**9. Thread safety.**

- Parsing with no engine state: `FbxImporter::Read` (no static state in the file; ufbx options are local, `FbxImporter.cpp:646-661`; no ufbx thread pool is configured, inferred), `ModelFile`, `ReadScene` (own `Assimp::Importer`, `AnimationImporter.cpp:258-291`), `Import`, `GetJointNodes`, `BuildSkin`, `LoadSharedSkins` (its own `GltfFile`, `:381`), `DynamicVertex`, `BoundingBox`.
- Global or static state touched:
  - `ResourceList::GetMap()` static unordered_map (`ResourceList.h:67-71`). Not locked. Used by `VertexBuffer`, `IndexBuffer`, `InputLayout`, `Shader`, `Material`. Main thread only.
  - `AnimationImporter::LoadAnimationSet` static `std::map` cache (`AnimationImporter.cpp:295`). Not locked. The header says "Main thread only" (`AnimationImporter.h:57`).
  - `ContentPaths` statics: `AssetRoot()` and `ShaderFolder()` (`ContentPaths.cpp:9-19`). Read-only if set at startup.
  - Assimp's logger: not checked in Src (no `DefaultLogger` in Src). Unknown whether the default logger is safe across importers.
- Needs the main thread: everything with `Graphics&` (buffer pushes, Materials, Shaders, Mesh techniques, `Scene` and `Registry`). The CPU part of `HandleVertexData` can be split from `GetVertexEntry` (`ModelMesh.cpp:113-114`, `:157-158`).

## Findings

- `ModelImporter.cpp:64-71` AddModelFromFile and AddModelsFromFile signatures; `:76-100` path split and resolve; `:103` ModelFile; `:110-111` cameras and lights are created inside a loop of `count`, so each imported camera or light is created `count` times (confirmed by reading the loop; not run).
- `ModelImporter.cpp:126-251` AddAnimatedModels; `:223` skinned geometry key uses the raw `path`.
- `ModelImporter.cpp:477-525` PushModel; `:486-487` node transform applied through `SetFromMatrix`; `:510` `ModelMesh::Build`.
- `ModelMesh.cpp:19-25` GetVertexEntry; `:41` the +1; `:91` position scale; `:113-114` attribute entry; `:155` box; `:157-158` position entry; `:171-179` indices; `:212` unskinned key.
- `DynamicVertex.cpp:155` count starts at -1; `:166-169` EmplaceBack; `:186-189` GetNumVertices.
- `VertexBuffer.cpp:38-40`, `:98`: count from GetNumVertices. `:46-55` raw push. `:103-111` GetResource.
- `IndexBuffer.cpp:10` R16 or R32 by stride; `:30` key `IndexBuffer#<stride>`; `:33-36` vector push.
- `InputLayout.cpp:19-22` GetResource key `InputLayout#<layout id>`; `:10` takes layout.GetInputLayout().
- `OcclusionPrimitives.cpp:93-110` BoundingBox::Add(DynamicVertex).
- `FbxImporter.cpp:77-87` pad; `:644-710` Read; `:505` mesh name; `:168` UV flip; `:90-137` tangents.
- `AnimationImporter.cpp:217-256` ModelFile; `:258-291` ReadScene flags; `:293-324` LoadAnimationSet; `:326-361` Import; `:363-372` GetJointNodes; `:374-464` LoadSharedSkins; `:466-557` BuildSkin.
- `AnimationImporter.cpp:82-84` clip positions scaled, rotations and scales not; `:349-351` skeleton positions scaled only; `:513` bone offset translation scaled; `:538` bounds in scaled positions.
- `Mesh.cpp:102-173` depth technique; `:122-125` attribute vs position buffer; `:130-133` input layout; `:144-150` macros.
- `Material.cpp:34` INPUT_TEXCCORDS for textured materials; `:57-58` INPUT_TANGENT and INPUT_BITANGENT only with a normal map; `:192` INPUT_NORMAL always; `:215-216` INPUT_SKINNING for skinned material variants. A textured material on a mesh without UVs (or a normal map without tangents) would miss a semantic (inferred from these lines, not tested).
- `VS.hlsl:65-111` vertex inputs by macro.
- `Scene.cpp:431` child entities cannot have physics bodies.
- `PrimitiveMesh.cpp:265-266` explicit count and comment.
- `JointAttachmentComponent.h:12` identity offset by default.
- `TransformComponent.cpp:33-54` SetFromMatrix: scales only the position.
- `ResourceList.h:22-53, 67-71`; `ContentPaths.cpp:9-19, 50-57`.
- `PhysicsShape.h:106-136`, `PhysicsShape.cpp:112-159`, `PhysXGeometry.cpp:258-330`.

## Inferred

- The depth VS reads only POSITION for unskinned meshes without opacity, so binding the full attribute input layout to a position-only buffer is safe. Rests on `Mesh.cpp:130-133` and `VS.hlsl:65-111`. No compile test was run.
- `aiProcess_GenNormals` and `CalcTangentSpace` do not overwrite existing normals and tangents. Rests on assimp's documented behaviour, not on a test here.
- The off-by-one never changes what is uploaded, only what is read. Rests on `ModelMesh.cpp:41` and `VertexBuffer.cpp:98` with the `DynamicVertex` count.
- Unnamed assimp meshes share one geometry key. Rests on `ModelMesh.cpp:212` plus assimp's naming rules.
- ufbx runs single-threaded here, since `FbxImporter.cpp:646-661` sets no thread pool. Rests on the option list.

## Unknown

- Whether assimp's default logger and `Assimp::Importer` are safe to use from several threads at once. Not checked.
- Whether ufbx has global state that matters across threads. Not checked (ThirdParty/ufbx/ufbx.h mentions thread groups only as an option).
- Whether `GenNormals` and `CalcTangentSpace` change existing data in any file. Not tested.
- Whether a skinned mesh whose node skin is shared through LoadSharedSkins keeps the same bones as assimp for all glTF files. Not tested.
- Whether the glTF interpolation re-read (`GltfInterpolation::Apply`) covers every channel type. Not read in full.
- Exact clip sampling code in `Src/Animation/ClipPlayback.cpp` and `AnimationPose.cpp` was not read (not needed for import).
