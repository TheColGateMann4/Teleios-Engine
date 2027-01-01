#include "InstancePropertiesBuffer.h"

#include "Scene/SceneLimits.h"

InstancePropertiesBuffer::InstancePropertiesBuffer(Graphics& graphics)
	:
	UploadedBuffer(graphics, { ShaderVisibilityGraphic::VertexShader, 6 }, static_cast<unsigned int>(sizeof(InstancePropertiesData)), SceneLimits::initialTransformCapacity)
{

}

BindableType InstancePropertiesBuffer::GetBindableType() const
{
	return BindableType::bindable_instancePropertiesBuffer;
}

void InstancePropertiesBuffer::Update(Graphics& graphics, CommandList* commandList, InstancePropertiesStorage& storage)
{
	UploadRanges(graphics, commandList, storage.GetElements().data(), storage.GetElements().size(), storage.GetUploads());

	storage.ClearUploads();
}
