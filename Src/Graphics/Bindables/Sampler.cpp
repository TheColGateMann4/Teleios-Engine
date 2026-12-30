#include "Sampler.h"
#include "Graphics/Core/RootSignature.h"
#include "Graphics/Core/ResourceList.h"
#include "Macros/ErrorMacros.h"

StaticSampler::StaticSampler(Graphics& graphics, D3D12_FILTER filter, D3D12_TEXTURE_ADDRESS_MODE overlappingMode, ResourceTargets targets, D3D12_COMPARISON_FUNC comparison)
	: 
	RootSignatureBindable(std::move(targets))
{
	m_staticSamplerDesc.Filter = filter;
	m_staticSamplerDesc.AddressU = overlappingMode;
	m_staticSamplerDesc.AddressV = overlappingMode;
	m_staticSamplerDesc.AddressW = overlappingMode;
	m_staticSamplerDesc.MipLODBias = 0;
	m_staticSamplerDesc.MaxAnisotropy = 16;
	m_staticSamplerDesc.ComparisonFunc = comparison;
	// outside of a shadow map nothing is in the way, so comparison samplers read the far plane there
	m_staticSamplerDesc.BorderColor = comparison == D3D12_COMPARISON_FUNC_NEVER ? D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK : D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
	m_staticSamplerDesc.MinLOD = 0;
	m_staticSamplerDesc.MaxLOD = D3D12_FLOAT32_MAX;
	m_staticSamplerDesc.RegisterSpace = GetTargets().empty() ? 0 : GetTargets().front().space;
}

std::shared_ptr<StaticSampler> StaticSampler::GetResource(Graphics& graphics, D3D12_FILTER filter, D3D12_TEXTURE_ADDRESS_MODE overlappingMode, ResourceTargets targets, D3D12_COMPARISON_FUNC comparison)
{
	return ResourceList::GetResource<StaticSampler>(graphics, filter, overlappingMode, targets, comparison);
}

std::string StaticSampler::GetIdentifier(D3D12_FILTER filter, D3D12_TEXTURE_ADDRESS_MODE overlappingMode, ResourceTargets targets, D3D12_COMPARISON_FUNC comparison)
{
	std::string resultString = "StaticSampler#";

	resultString += std::to_string(size_t(filter));
	resultString += '#';

	resultString += std::to_string(size_t(overlappingMode));
	resultString += '#';

	resultString += std::to_string(size_t(comparison));
	resultString += '#';

	for (const auto target : targets)
	{
		resultString += target.slot;
		resultString += '#';

		resultString += std::to_string(target.space);
		resultString += '#';

		resultString += std::to_string(size_t(target.target));
		resultString += '#';
	}

	return resultString;
}

void StaticSampler::AddGraphicsRootSignatureParam(RootSignatureParams* rootSignatureParams)
{
	for (const auto& target : GetTargets())
		rootSignatureParams->AddStaticSampler(this, target);
}

void StaticSampler::BindToCommandListAsRootParam(Graphics& graphics, CommandList* commandList, const RootBinding& binding)
{

}

BindableType StaticSampler::GetBindableType() const
{
	return BindableType::bindable_staticSampler;
}

RootSignatureBindableType StaticSampler::GetRootSignatureBindableType() const
{
	return RootSignatureBindableType::rootSignature_StaticSampler;
}

D3D12_GPU_VIRTUAL_ADDRESS StaticSampler::GetGPUAddress(Graphics& graphics) const
{
	// TODO: make diverged class for objects that don't own a resource but are RootParams
	THROW_INTERNAL_ERROR("Tried to get gpu address of root bind that doesn't own a resource");

	return {};
}

D3D12_STATIC_SAMPLER_DESC StaticSampler::Get() const
{
	return m_staticSamplerDesc;
}