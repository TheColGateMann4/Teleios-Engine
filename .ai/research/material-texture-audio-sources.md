# Source data of materials, textures and audio

Checked at: afacff3 (2026-12-31)
Covers: Src/Scene/Material.h Src/Scene/Material.cpp Src/Graphics/Bindables/Texture.h Src/Graphics/Bindables/Texture.cpp Src/Graphics/Bindables/TextureCache.cpp Src/Graphics/Bindables/MaterialBindings.cpp Src/System/ContentPaths.cpp Src/Audio/AudioClip.h Src/Audio/SteamAudio/SteamAudioClip.cpp Src/Audio/SteamAudio/SteamAudioVoice.cpp Src/Audio/SteamAudio/MiniaudioImplementation.cpp Src/Scene/Decals.h Src/Scene/Foliage.h Src/Particles/ParticleDescription.h Src/Graphics/RenderGraph/ParticleAssets.cpp Src/Graphics/RenderGraph/RenderPass/Fullscreen/SkyboxPass.cpp Src/Scene/FbxImporter.cpp
Uncommitted at the time: none

Outdated since imported files (part 6 of milestone 2): the readers of source files and `TextureProcessor` are in `Importer/`, `TextureCache` is gone, and the engine loads models and textures through `Src/Assets/`. Recheck findings about those.

Shortened by the main agent from the reply of the researcher.

## Material

- `Material(graphics, folder, MaterialProperties, isSkinned, isViewModel)`. The folder is put before each texture path. Factories: `CreateColored`, `CreateTextured`, `CreateFromRenderTexture`.
- `GetProperties()` gives everything back except the folder, the skinned and view model flags and the name.
- The constructor changes `twoSided` (also set when the albedo image has alpha, `Material.cpp:46`) and `specularOneChannelOnly` (from the texture format, `:102`), so a material needs to know both facts about its textures.
- Textures always use the default flags.

## Texture

- `Texture::GetResource(graphics, path, TextureType, flags)`. Only `texture_albedo` is sRGB (`Texture.cpp:236`). Flags: `NoMipMapping`, `NoCompression`.
- Sources: PNG, JPG, BMP, GIF, TIFF through WIC, TGA, HDR. `.dds` as a source throws (`:88`), it only works beside another file.
- Format: BC1 for 3 and 4 channels, BC3 for albedo with alpha, BC4 for one channel, BC5 for two. Normal maps are BC1.
- Decode, mips and compression are DirectXTex on the CPU. Their functions take `Graphics&` but don't use it, so they work without a device. The constructor and the upload need one.
- The mip count follows the width only (`:248`), so tall images have fewer mips.
- The sky is `Assets/Images/wooden_studio_09_4k.hdr`, fixed in `SkyboxPass.cpp:46`, with both flags.

## Paths

- `ContentPaths` puts a root before relative paths. Debug sets `../../`, Release uses the working directory.
- Audio doesn't use it: `LoadClip` takes the path as it is.

## Audio

- `LoadClip(path, Decode | Stream)`. The interface of a clip doesn't tell path or mode.
- WAV, FLAC and MP3 through the decoders in miniaudio 0.11.25. Streams are opened by path in the voice (`SteamAudioVoice.cpp:66`).
- **OGG**: miniaudio has a Vorbis decoder which is compiled in only if `stb_vorbis.c` is included before its implementation. `stb` is in vcpkg and already installed because of assimp. The place is `MiniaudioImplementation.cpp`. Not tested: length of streams, which `SteamAudioClip::Load` needs to be above 0 (`SteamAudioClip.cpp:59`).

## Others

- `DecalMaterial`: images in memory, or paths. `FoliageField`: plain data, but made with a callback. `ParticleEffectDescription`: plain data with a texture and a model path. A missing file falls back to a soft spot or a cube.
- `ParticleAssets.cpp:170` reads particle meshes with assimp by itself.

## Model files

- `.obj` and `.gltf` through assimp, `.fbx` through ufbx. `.glb` is refused. Images inside of FBX files are ignored, inside of glTF they make the import throw.
