#pragma once
#include "Includes/CppIncludes.h"
#include "RenderTechnique.h"
#include "Material.h"

class Renderer;
class InputLayout;

class Mesh
{
public:
	Mesh() = default;
	Mesh(Mesh&&) noexcept = default;
	Mesh(const Mesh&) = delete;

	virtual ~Mesh() = default;

public:
	void Initialize(Graphics& graphics, Pipeline& pipeline);

public:
	void AddTechnique(RenderTechnique&& technique);

	// the vertices have bones. The position buffer of the steps has them too, and this is its layout
	void SetSkinned(std::shared_ptr<InputLayout> depthInputLayout);

	// before Initialize: the lit technique goes to ViewModelPass, and there is no depth technique
	void SetViewModel();

	RenderTechnique& GetTechnique(RenderJob::JobType type);
	bool HasTechnique(RenderJob::JobType type);

	std::vector<RenderTechnique>& GetTechniques();

public:
	// the shaders which Initialize adds to a mesh for its depth and velocity techniques, for preparing them
	static std::vector<MaterialResources::Shader> GetImplicitShaders(bool isSkinned);

public:
	void SubmitJobs(Renderer& renderer);

private:
	void CreateImplicitTechniques(Graphics& graphics, Pipeline& pipeline);

	void CreateDepthTechnique(Graphics& graphics, Pipeline& pipeline);

	// draws the positions of this and of the last frame, for motion vectors of upscaling
	void CreateVelocityTechnique(Graphics& graphics, RenderJob::JobType type);

	// depth, velocity and emissive techniques of materials with surface shaders. False where the usual ones fit
	bool CreateSurfaceTechnique(Graphics& graphics, RenderJob::JobType type);

	// of the vertex shaders of the implicit techniques
	static std::vector<ShaderMacro> GetDepthMacros(bool hasOpacity, bool isSkinned);
	static std::vector<ShaderMacro> GetVelocityMacros(bool isSkinned, bool isViewModel);

	static bool StepHasOpacity(const RenderGraphicsGeometryStep& geometryStep);

	static const MeshBindableContainer& GetTextureContainerOfStep(const RenderGraphicsGeometryStep& step);

	static std::optional<const Texture*> GetAlbedoTexture(const std::vector<Texture*>& textures);

	RenderTechnique* m_GetTechnique(RenderJob::JobType type);

protected:
	std::vector<RenderTechnique> m_techniques;
	std::shared_ptr<InputLayout> m_depthInputLayout; // only for skinned meshes
	bool m_isViewModel = false;
};