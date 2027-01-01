#pragma once
#include "Includes/CppIncludes.h"

#include "UploadedBuffer.h"
#include "Scene/InstancePropertiesStorage.h"

// tint and data of meshes, indexed by scene index like the transforms (t6)
class InstancePropertiesBuffer : public UploadedBuffer
{
public:
	InstancePropertiesBuffer(Graphics& graphics);

public:
	virtual BindableType GetBindableType() const override;

	// records the copies of the changed elements, has to be called before any draw of the frame
	void Update(Graphics& graphics, CommandList* commandList, InstancePropertiesStorage& storage);
};
