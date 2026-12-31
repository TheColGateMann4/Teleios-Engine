# Teleios Engine: Code Style

The conventions the existing code follows. How the engine works is in [ARCHITECTURE.md](ARCHITECTURE.md). There is no formatter config, so match these by hand, and when a file differs, match the file.

## 1. Formatting

- **C++**: tabs. **HLSL**: 4 spaces (`VS.hlsl` and `PS_Texture.hlsl` contain some tabs; leave them).
- **CRLF** line endings in the working tree.
- **Allman braces**: `{` on its own line.
- A single-statement `if` / `for` may omit braces.
- Use anonymous `{ }` blocks to group setup steps and limit the scope of temporaries.
- `case` labels are indented inside `switch`.
- Do not reformat lines you are not otherwise changing.

```cpp
SkyboxPass::SkyboxPass(Graphics& graphics)
	:
	FullscreenPass(graphics)
{
	// inverse projection matrix constant buffer
	{
		DynamicConstantBuffer::Layout layout;
		layout.Add<DynamicConstantBuffer::ElementType::Matrix>("inverseProjection");
		...
	}
}
```

Constructor initializer lists put `:` on its own line, then one member per line, in declaration order.

## 2. Naming

| What | Style | Example |
| --- | --- | --- |
| Files | PascalCase, same as the class | `SkyboxPass.cpp` |
| Classes, structs, methods, functions | PascalCase | `RenderGraph`, `GetDescriptorHeap` |
| Members | `m_camelCase` | `m_renderPasses` |
| Non-owning pointer members | `m_pCamelCase` | `m_pLightBuffer` |
| `ComPtr` members | `pPascalCase` | `pDescriptorHeap` |
| Public fields of plain structs | `camelCase` | `loadOperation` |
| Locals, parameters | `camelCase` | `bufferIndex` |
| Parameters that clash with a field | trailing underscore | `size_` |
| New enums | `enum class`, PascalCase values | `ComparisonFunction::Equal` |
| Macros | `UPPER_SNAKE_CASE` | `THROW_INTERNAL_ERROR_IF` |
| Constant buffer fields | camelCase string | `"cameraTransformIndex"` |

- `Application` and `Graphics` keep value subsystems without a prefix (`scene`, `renderer`). Follow that only there.
- When extending an older prefixed enum, keep its style: `BindableType::bindable_texture`, `TextureType::texture_albedo`.
- Existing misspellings are part of the API (`Propeties`, `glosiness`, `INPUT_TEXCCORDS`, `Matries`). **Use them exactly**: a corrected shader macro or field name silently fails to match. Spell new names correctly.

## 3. Headers and includes

- `#pragma once` in every header.
- Prefer forward declarations in headers.
- Order in a `.cpp`: own header, engine headers, then library headers.
- Engine headers use quotes and a path from `Src/` with forward slashes: `"Graphics/Core/Graphics.h"`. Same-folder includes may be short.
- Library headers use `<...>`. This also turns off their warnings.
- Include `<wrl.h>` only through `"Includes/WRLNoWarnings.h"`, and Windows headers only through `"Includes/CppIncludes.h"`, which removes conflicting macros such as `min`, `max` and `LoadImage`.
- Never write `using namespace`.

## 4. Classes

- Group declarations in repeated `public:` / `private:` sections by purpose, with an optional label: `public: // Execution`.
- Order: constructors, interface, helpers, data.
- Overrides are written with both words: `virtual void Update(...) override;`.
- Polymorphic base classes have `virtual ~T() = default;`.
- Delete copying on types that own GPU or OS resources; make moves `noexcept`.
- Initialize members at the declaration, pointers to `nullptr`.

```cpp
class ExamplePass : public FullscreenPass
{
public:
	ExamplePass(Graphics& graphics);
	virtual ~ExamplePass() = default;

	virtual void Initialize(Graphics& graphics, Scene& scene) override;

private:
	void UpdateConstants(Graphics& graphics);

private:
	std::shared_ptr<Texture> m_texture;
	RootSignatureConstants* m_pTextureIndexConstants = nullptr;
};
```

## 5. Ownership and parameters

- `Graphics& graphics` is the **first parameter** of anything that touches the GPU, and must be named `graphics`, because the error macros use that name.
- `std::shared_ptr` for cached or shared resources, `std::unique_ptr` for sole ownership, raw pointers for non-owning references.
- Pass sink arguments by value and `std::move` them.
- Get shareable state from `T::GetResource(graphics, ...)` rather than `std::make_shared<T>`. Per-object data such as constant buffers does use `make_shared`.
- For configurable state, use an options class with defaults and setters (`DepthStencilStateOptions`), not raw D3D12 descriptions.

## 6. Errors

All macros are in `Src/Macros/ErrorMacros.h`.

| Situation | Macro | Needs in scope |
| --- | --- | --- |
| D3D12 call returning `HRESULT` | `THROW_ERROR(call)` | `HRESULT hr;`, `graphics` |
| Same, inside `Graphics` | `THROW_ERROR_AT_GFX_INIT(call)` | `HRESULT hr;` |
| D3D12 call returning `void` | `THROW_INFO_ERROR(call)` | `graphics` |
| `HRESULT` with no info queue yet | `THROW_ERROR_NO_MSGS(call)` | `HRESULT hr;` |
| Broken invariant, bad argument | `THROW_INTERNAL_ERROR_IF("message", condition)` | |
| Wrong object state or call order | `THROW_OBJECT_STATE_ERROR_IF("message", condition)` | |
| Win32 failure | `THROW_LAST_ERROR` | |

- The **message comes first** and the condition describes the **failure**.
- These macros expand to several statements or a bare `if`. Always wrap them in braces inside an `if` / `else`.
- Do not ignore an `HRESULT` or swallow an exception.

## 7. Warnings

`EnableAllWarnings` is on and the code already emits many warnings, so check that you add none. Do not disable warnings in ordinary source files. If it cannot be avoided, use `push` / `pop` and a comment with the reason.

## 8. Comments

- `//` only, short and lower-case. No Doxygen.
- Explain **why**, or a constraint the code cannot show: `// transpose() since matrices on gpu have to be transposed`.
- `// TODO: ...` for known gaps. An unfinished path must throw, not silently do nothing.
- No commented-out code in new work. The scene list in `SandboxApplication.cpp` is a deliberate exception.

## 9. HLSL

- Files: `<Stage>_<Name>.hlsl`, for example `PS_Skybox.hlsl`. Entry points: `VSMain`, `PSMain`, `CSMain`.
- Prefixes by register type: `t_` textures, `s_` samplers, `b_` constant buffer values.
- Shader variants use `#ifdef` with macros passed to `Shader::GetResource`. Add a macro to an existing shader rather than copying the file.
- Document packed outputs above the struct (`// rt0 RGB: diffuse, A: roughness`).
- Layouts must match their `DynamicConstantBuffer::Layout` in field order and type. Root constants use `LayoutType::data`.
- `VS.hlsl` declares matrices `row_major` and multiplies `mul(vector, matrix)`; the fullscreen shaders use the default order and `mul(matrix, vector)`. Do not mix the two in one shader.

## 10. Commits

Short past-tense summary, as in the history: `Added skybox`, `Fixed hardcoded number of frames in flight in CBufferHeap`. One topic per commit.

- After an empty line, the body has one line for each notable change, in the past tense and without bullets. New files end it: `Registered water files in Teleios Engine.vcxproj and filters`.
- No attribution lines such as `Co-Authored-By`.
- Stage files by name. Changes of the user which are not part of the topic stay uncommitted.
