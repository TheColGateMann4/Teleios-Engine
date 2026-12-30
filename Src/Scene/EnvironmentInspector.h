#pragma once

struct SceneEnvironment;

namespace EnvironmentInspector
{
	// a collapsed section of the current window, for ambient light, fog and sky
	void Draw(SceneEnvironment& environment);
}
