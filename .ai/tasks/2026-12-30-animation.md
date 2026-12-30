# Animation system

Status: done for glTF. FBX waits for ROADMAP next work, item 5

## Goal

ROADMAP next work, item 6, for glTF: a skinned character plays and blends two animations, with correct shadows. Skeletons, skin weights and clips in an engine format which doesn't know assimp. Play, pause, loop, speed and cross-fade as an ECS component. Many instances of one model may play different animations and still share draws.

Not in this task: FBX (needs item 5 first), layers, bone masks and bone changes from code (milestone 6), morph targets.

## Decisions so far

- Skinning in the vertex shader, from one shared bone matrix buffer, with a bone offset for each scene index. All passes run the same code, which the `Equal` depth test needs, and instancing keeps working. Compute skinning was set aside: it needs a vertex buffer for each instance, which ends sharing.
- Animation math has no GPU dependency, so it is covered by `Tests.exe` and works in headless mode.
- `-animation` sample in Sandbox, plus animation of players in the networking sample only if asked.

- Own sampler and blender behind an engine interface, no ozz-animation. Reasons in `research/animation-import-and-libraries.md`.

## Design

**`Src/Animation/`, no graphics, no assimp**
- `Skeleton`: joints sorted parents first (name, parent index, local bind transform as position, rotation, scale). All nodes of the file are joints, so that unskinned parts can follow them too. `FindJoint(name)`.
- `AnimationClip`: name, duration in seconds, a track for each animated joint with position, rotation and scale keys (seconds) and Step, Linear or Cubic interpolation. Joints without a track stay in the bind pose.
- `AnimationPose`: local transforms of all joints. Functions: sample a clip at a time, blend two poses (shortest path nlerp), local to model space matrices.
- `AnimationSet`: shared, constant: skeleton and clips of one file and scale. Cached, the same file is read once.

**Components (`Src/Scene/Components/`)**
- `AnimatorComponent` on the root entity: `shared_ptr<const AnimationSet>`, playing clips with time, speed, loop and weight, model space matrices of the joints. `Play(clip name or index, fade time, loop)`, `Stop`, pause, speed, `SetTime`, `IsPlaying`, `HasFinished`. Play during a fade keeps all clips which still have weight and scales them to 1, so there is no jump.
- `SkinComponent` on an entity with a skinned mesh: animator entity, palette of (joint, inverse bind), box of each palette entry in joint space, skinning matrices.
- `JointAttachmentComponent`: an entity which follows a joint of an animator, with an offset. For unskinned meshes in animated files, and for things such as a weapon in a hand.

**`AnimationSystem`** runs after `Normal` systems and `OnUpdate`, before `Late` systems, in `Application::Update` and `HeadlessApplication::Step` alike. Advance, sample, blend, matrices, attachments, then palettes and boxes. A paused or finished animator which already has its pose costs nothing and marks nothing as changed.

**Bounds**: union of the joint space boxes moved by their joints. Every skinned vertex is a weighted mean of points inside these boxes, so the result is never too small. Sets `MeshComponent::boundingBox` and `boundingBoxChanged`.

**Import**: files with bones or animations get an additional root entity with an identity transform and the `AnimatorComponent`; all nodes, the assimp root included, are joints. Skinned mesh entities are children of that root with an identity transform. Unskinned mesh nodes become children of the root with a `JointAttachmentComponent`. Files without both import exactly as before. The palette is shared by all primitives of a node: bone indices are remapped to it. Geometry keys of skinned meshes contain file, scale and mesh index.

**Rendering (stage B)**
- `BLENDINDICES` (uint16 x4) and `BLENDWEIGHT` (float4) as vertex elements, macro `INPUT_SKINNING` in `VS.hlsl`. t2: skinning matrices, t3: first matrix for each scene index. Both `UploadedBuffer`s, ranges allocated for each `SkinComponent`, only changed ranges uploaded.
- G-buffer: a material variant `<name>#skinned`, since the vertex shader belongs to the material. Depth: a position buffer with bone data and an input layout of its own, plus texture coordinates for the opacity variant.
- Sample `-animation`: Fox and others, buttons and sliders for all functions, cross-fades, an object attached to a joint, a crowd of some hundred with different clips, checks with PASS/FAIL.

## Stages
- A: everything without graphics, with tests in `Tests/Src/AnimationTests.cpp`
- B: rendering, import into the scene, sample
- C: review, docs

## Result of stage A

- 20 tests, suite `Animation`, on seven real models. Interface: headers in `Src/Animation/` and the three components.
- `AnimationImporter::ReadScene` has to be used instead of `Importer::ReadFile`: assimp loses bone weights when it generates normals for indexed skinned meshes. It restores them.
- assimp reports STEP and CUBICSPLINE keys as linear, without tangents. `GltfInterpolation` reads these channels from the `.gltf` again. It uses rapidjson, which is only installed as a dependency of assimp and is not in `vcpkg.json` yet.
- Known limits: a mesh used by several skins gets the bones of the last one (assimp, RecursiveSkeletons). With duplicate node names the first one is animated. Attachments which are not direct children of the animator follow later movement of it one frame late.

## Result of stage B

- Drawn, instanced and with shadows. `Sandbox.exe -animation`, 5 checks pass in Debug and Release, no messages of the D3D12 debug layer.
- Release, crowd of 500 / 1000: Animation 0.72 / 1.43 ms, upload of skins 0.055 / 0.13 ms, whole CPU 1.72 / 2.55 ms, GPU 2.2 / 2.4 ms.
- Static models are drawn as before: ABeautifulGame and DamagedHelmet, rendered by builds from before and after this stage, are the same in every pixel.
- Not verified: panel buttons and the inspector section by hand, a transparent skinned model, animated files with cameras or lights.
- Left: rapidjson in `vcpkg.json` as a dependency of our own, once vcpkg works again. Problems found on the way are in ARCHITECTURE.md, section 9.

## Before this task

The networking sandbox, texture cache and shader debug file changes are finished but not committed. `ROADMAP.md` has changes by the user.

Their state before the first animation change is kept as git tree `aebab9eb94d4cd266772d411a9e4a6a25c4acdc6` (`git diff <tree>` shows what this task changed).
