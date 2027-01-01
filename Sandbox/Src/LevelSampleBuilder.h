#pragma once

// makes the level and its prefabs from code, writes them into the Assets folder of the repository and lists them in
// the asset list. The models, textures and sounds they use have to be imported already. Needs no window and no GPU.
// Returns the exit code
int BuildLevelSample();
