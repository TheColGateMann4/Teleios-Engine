#pragma once
#include "Scene/ComponentTypes.h"

// positions of audio sources which are saved with scenes and fragments, so that a sound goes on where it was
namespace AudioPosition
{
	// of the component type which is written for a source whose position is not 0. Prefabs leave it out
	ComponentType CreateComponentType();
}
