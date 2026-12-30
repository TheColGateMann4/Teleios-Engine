# Animation: assimp import, libraries, test models

Checked at: `21defdb`, assimp 6.0.4#3. Covers `Src/Scene/ModelImporter.cpp`, `ModelMesh.cpp`, assimp headers, skinned models in `Assets/Models/glTF`. Points marked (?) are not confirmed.

## assimp and glTF
- `aiBone::mOffsetMatrix` is the inverse bind (mesh to joint). Bones are matched to nodes by name. Each aiMesh lists its own subset of bones.
- `mTicksPerSecond` is 1000, keys are in ticks. STEP and LINEAR come with an interpolation enum. CUBICSPLINE comes as three keys per time: in-tangent, value, out-tangent (?).
- `aiMatrix4x4` is row-major with column vectors: transpose for DirectXMath. Quaternions are w, x, y, z.
- `ConvertToLeftHanded` converts vertices, nodes, bones and keys consistently: no second flip.
- Add `LimitBoneWeights`. `OptimizeMeshes` never merges skinned meshes. Avoid `OptimizeGraph` and `PreTransformVertices`.

## Skinning matrix (row vectors)
- `skin = inverseBind * jointGlobal`, no inverse root. In the bind pose it is the identity, if the file's nodes are in the bind pose.
- The transform of the node which holds the skinned mesh is ignored.
- Uniform import scale: multiply only the translations of node transforms, position keys and inverse binds, and the vertices.

## ozz-animation
MIT, 0.17.0, sampling, blending, masks, additive. vcpkg port not confirmed. 0.15 and 0.16 broke file formats. No inverse binds and no import from assimp: both stay our work.

## Test models (`Assets/Models/glTF/<name>/glTF/<name>.gltf`), all with at most 4 influences
| Model | Clips | Notes |
| --- | --- | --- |
| Fox | Survey, Walk, Run | no normals in the file, textured, about 100 times too large |
| CesiumMan | 1 | textured, Z_UP root |
| RiggedFigure, RiggedSimple | 1 | untextured, Z_UP root |
| BrainStem | 1 | many primitives, licence is a special EULA |
| SimpleSkin | 1 | unnamed nodes, no normals |
| RecursiveSkeletons | 1 | 84 skins, unnamed nodes |

Sources: assimp `glTF2Importer.cpp`, `ConvertToLHProcess.cpp`, `OptimizeMeshes.cpp` on GitHub; https://github.com/guillaumeblanc/ozz-animation and its runtime documentation.
