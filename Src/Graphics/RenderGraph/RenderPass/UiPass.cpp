#include "UiPass.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Ui/UiGraphicsBackend.h"

bool UiPass::IsActive(const Graphics& graphics) const
{
	const UiGraphicsBackend* backend = const_cast<Graphics&>(graphics).GetRenderer().GetUiBackend();

	return backend && backend->HasWork();
}

void UiPass::ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene)
{
	if (UiGraphicsBackend* backend = graphics.GetRenderer().GetUiBackend())
		backend->Record(graphics, *commandList, GetRenderTargets().front().resource->GetDescriptor(graphics));
}
