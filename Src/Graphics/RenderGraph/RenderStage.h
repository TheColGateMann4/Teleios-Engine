#pragma once

// fixed places of the frame at which an application can add passes of its own, see Renderer::AddPass.
// "Render" size is what the scene is drawn at, "output" the window, equal without an upscaler
enum class RenderStage
{
	// the G-buffer and the depth are complete, before ambient occlusion and lighting. Writes the G-buffer. Render size
	AfterGBuffer,
	// over the lit opaque scene and the sky, before water and what is transparent. Writes the scene. Render size
	AfterOpaque,
	// over the whole scene with view models, before upscaling. Writes the scene. Render size, jittered
	AfterScene,
	// after upscaling, before bloom. Writes the output, still HDR. Output size
	AfterUpscaling,
	// over the finished picture, before the game UI. Writes the swap chain buffer. Output size
	AfterPostProcess,

	Count
};
