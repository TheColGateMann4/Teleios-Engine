#pragma once

class AudioSystem;

// ImGui window showing live audio system diagnostics and active sources
class AudioDebugWindow
{
public:
	static void Draw(const AudioSystem& audio, bool visible);
};
