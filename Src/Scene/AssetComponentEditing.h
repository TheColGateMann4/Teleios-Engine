#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/ComponentTypes.h"

// how ComponentAccess shows and changes decals and audio sources: their textures and clips are the paths of the
// assets, where a scene file holds indices into its tables
namespace AssetComponentEditing
{
	// set the functions for editing of the types
	void ExtendDecal(ComponentType& type);
	void ExtendAudioSource(ComponentType& type);
}
