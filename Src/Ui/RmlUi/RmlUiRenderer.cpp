#include "RmlUiInternal.h"

#include <algorithm>
#include <cstring>

static_assert(sizeof(Rml::Vertex) == sizeof(UiVertex) && offsetof(Rml::Vertex, colour) == offsetof(UiVertex, color)
	&& offsetof(Rml::Vertex, tex_coord) == offsetof(UiVertex, u), "vertices are handed over as they are");

UiRml::Renderer::Renderer(UiSystem::Impl& impl)
	:
	m_impl(impl)
{

}

void UiRml::Renderer::Begin(UiDrawList& drawList, unsigned int width, unsigned int height)
{
	m_drawList = &drawList;
	drawList.Clear();
	drawList.width = width;
	drawList.height = height;

	m_hasScissor = false;
	m_hasClip = false;
	m_clipReference = 1;
	m_transform = -1;
}

void UiRml::Renderer::End()
{
	m_drawList = nullptr;
}

Rml::CompiledGeometryHandle UiRml::Renderer::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices)
{
	if (!m_impl.backend)
		return 1;

	return m_impl.backend->CreateGeometry({ reinterpret_cast<const UiVertex*>(vertices.data()), vertices.size() }, { indices.data(), indices.size() });
}

UiDrawCommand UiRml::Renderer::MakeCommand(UiDrawType type, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation) const
{
	UiDrawCommand command;
	command.type = type;
	command.geometry = static_cast<UiGeometryHandle>(geometry);
	command.x = translation.x;
	command.y = translation.y;
	command.hasScissor = m_hasScissor;
	command.scissor = m_scissor;
	command.transform = m_transform;

	return command;
}

void UiRml::Renderer::RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture)
{
	if (!m_drawList)
		return;

	UiDrawCommand command = MakeCommand(UiDrawType::Draw, geometry, translation);
	command.texture = static_cast<UiTextureHandle>(texture);
	command.hasClip = m_hasClip;
	command.clipReference = m_clipReference;

	m_drawList->commands.push_back(command);
}

void UiRml::Renderer::ReleaseGeometry(Rml::CompiledGeometryHandle geometry)
{
	if (m_impl.backend)
		m_impl.backend->ReleaseGeometry(static_cast<UiGeometryHandle>(geometry));
}

Rml::TextureHandle UiRml::Renderer::LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source)
{
	if (source.starts_with("image:"))
	{
		const auto image = m_impl.images.find(source.substr(6));

		if (image == m_impl.images.end())
		{
			Rml::Log::Message(Rml::Log::LT_WARNING, "There is no image '%s'", source.c_str());
			return 0;
		}

		textureDimensions = { static_cast<int>(image->second.width), static_cast<int>(image->second.height) };

		if (!m_impl.backend)
			return 1;

		if (image->second.texture)
			return m_impl.backend->CreateEngineTexture(image->second.texture);

		return m_impl.backend->CreateTexture(image->second.pixels, image->second.width, image->second.height);
	}

	if (!m_impl.backend)
		return 0;

	unsigned int width = 0;
	unsigned int height = 0;
	std::string error;

	const UiTextureHandle texture = m_impl.backend->LoadImageFile(source, width, height, error);

	if (texture == 0)
		Rml::Log::Message(Rml::Log::LT_WARNING, "Image '%s' could not be loaded: %s", source.c_str(), error.c_str());

	textureDimensions = { static_cast<int>(width), static_cast<int>(height) };

	return texture;
}

Rml::TextureHandle UiRml::Renderer::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions)
{
	if (!m_impl.backend)
		return 1;

	return m_impl.backend->CreateTexture({ reinterpret_cast<const std::byte*>(source.data()), source.size() },
		static_cast<unsigned int>(sourceDimensions.x), static_cast<unsigned int>(sourceDimensions.y));
}

void UiRml::Renderer::ReleaseTexture(Rml::TextureHandle texture)
{
	if (m_impl.backend)
		m_impl.backend->ReleaseTexture(static_cast<UiTextureHandle>(texture));
}

void UiRml::Renderer::EnableScissorRegion(bool enable)
{
	m_hasScissor = enable;
}

void UiRml::Renderer::SetScissorRegion(Rml::Rectanglei region)
{
	m_scissor = { region.Left(), region.Top(), region.Right(), region.Bottom() };
}

void UiRml::Renderer::EnableClipMask(bool enable)
{
	m_hasClip = enable;
}

void UiRml::Renderer::RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation)
{
	if (!m_drawList)
		return;

	UiDrawType type = UiDrawType::ClipSet;

	if (operation == Rml::ClipMaskOperation::Set)
	{
		m_clipReference = 1;
	}
	else if (operation == Rml::ClipMaskOperation::SetInverse)
	{
		// what the geometry covers gets a 1, and the rest stays visible
		type = UiDrawType::ClipSetInverse;
		m_clipReference = 0;
	}
	else
	{
		type = UiDrawType::ClipIntersect;
		m_clipReference++;
	}

	UiDrawCommand command = MakeCommand(type, geometry, translation);
	command.clipReference = m_clipReference;

	m_drawList->commands.push_back(command);
}

void UiRml::Renderer::SetTransform(const Rml::Matrix4f* transform)
{
	if (!m_drawList || !transform)
	{
		m_transform = -1;
		return;
	}

	UiTransform copy;
	std::memcpy(copy.values, transform->data(), sizeof(copy.values));

	m_transform = static_cast<int>(m_drawList->transforms.size());
	m_drawList->transforms.push_back(copy);
}
