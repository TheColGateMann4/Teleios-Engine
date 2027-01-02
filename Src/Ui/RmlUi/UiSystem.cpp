#include "RmlUiInternal.h"
#include "Macros/ErrorMacros.h"
#include "System/ContentPaths.h"
#include "System/Input.h"

#include <RmlUi/Core/DataModelHandle.h>

#include <algorithm>
#include <cmath>

namespace
{
	constexpr float tooltipDelay = 0.4f;
	constexpr float firstRepeat = 0.4f;
	constexpr float nextRepeat = 0.1f;

	constexpr const char* tooltipDocument = R"rml(<rml><head><link type="text/rcss" href="engine:base.rcss"/><style>
body { pointer-events: none; max-width: 340dp; padding: 6dp 10dp; font-size: 18dp; background-color: #101522f4; border: 1dp #8fa3cc; border-radius: 4dp; }
</style></head><body><div id="text"></div></body></rml>)rml";

	std::filesystem::path FromUtf8(const std::string& path)
	{
		return std::filesystem::path(reinterpret_cast<const char8_t*>(path.c_str()));
	}

	bool IsFile(const std::string& path)
	{
		std::error_code error;
		return std::filesystem::is_regular_file(FromUtf8(path), error);
	}

	std::map<Rml::Context*, UiSystem::Impl*> s_systems;

	int GetModifiers(const Input& input)
	{
		int modifiers = 0;

		if (input.GetKey(VK_SHIFT))
			modifiers |= Rml::Input::KM_SHIFT;

		if (input.GetKey(VK_CONTROL))
			modifiers |= Rml::Input::KM_CTRL;

		if (input.GetKey(VK_MENU))
			modifiers |= Rml::Input::KM_ALT;

		return modifiers;
	}

	int CountCharacters(std::string_view text)
	{
		return static_cast<int>(Rml::StringUtilities::LengthUTF8(Rml::StringView(text.data(), text.data() + text.size())));
	}
}

UiSystem::Impl* UiRml::FindSystem(Rml::Context* context)
{
	const auto system = s_systems.find(context);

	return system != s_systems.end() ? system->second : nullptr;
}

UiSystem::Impl::Impl(std::unique_ptr<UiRenderBackend> backend_)
	:
	backend(std::move(backend_)),
	renderer(*this)
{

}

UiSystem::Impl::~Impl()
{
	if (!context)
		return;

	{
		const UiRml::ActiveSystem active(this);
		isClosing = true;

		if (backend)
			backend->SetDrawList(nullptr);

		for (const std::shared_ptr<void>& model : dataModels)
			UiRml::DetachDataModel(model.get());

		// everything which the library holds of this system goes, the backend is still there
		s_systems.erase(context);
		Rml::RemoveContext(contextName);
		context = nullptr;
		Rml::ReleaseTextures(&renderer);
		Rml::ReleaseCompiledGeometry(&renderer);
		Rml::ReleaseRenderManagers();
	}

	UiRml::RemoveLibraryUser();
}

void UiSystem::Impl::EnsureContext()
{
	if (context)
		return;

	static unsigned int count = 0;

	UiRml::AddLibraryUser();

	const UiRml::ActiveSystem active(this);

	contextName = "ui" + std::to_string(count++);
	context = Rml::CreateContext(contextName, { static_cast<int>(width), static_cast<int>(height) }, &renderer, this);

	THROW_INTERNAL_ERROR_IF("RmlUi context could not be created", context == nullptr);

	s_systems[context] = this;
	context->SetDensityIndependentPixelRatio(std::clamp(static_cast<float>(height) / 1080.0f * scale, 0.25f, 8.0f));

	LoadDefaultFonts();

	for (const PendingFont& font : pendingFonts)
		LoadFontNow(font.path, font.isFallback, font.family, font.isBold, font.isItalic);

	pendingFonts.clear();

	AttachEndpoints();
}

void UiSystem::Impl::LoadDefaultFonts()
{
	// once for the library, which keeps them until it ends
	static bool isWarned = false;

	if (!useSystemFonts)
		return;

	char windowsFolder[MAX_PATH] = {};

	if (GetSystemWindowsDirectoryA(windowsFolder, MAX_PATH) == 0)
		return;

	const std::string folder = std::string(windowsFolder) + "/Fonts/";

	struct Font
	{
		const char* file;
		const char* family;
		bool isBold;
		bool isItalic;
		bool isFallback;
	};

	// the fallbacks give Japanese, Korean and Chinese glyphs, in this order
	constexpr Font fonts[] =
	{
		{ "segoeui.ttf", "ui", false, false, false },
		{ "segoeuib.ttf", "ui", true, false, false },
		{ "segoeuii.ttf", "ui", false, true, false },
		{ "segoeuiz.ttf", "ui", true, true, false },
		{ "YuGothM.ttc", "ui-japanese", false, false, true },
		{ "malgun.ttf", "ui-korean", false, false, true },
		{ "msyh.ttc", "ui-chinese", false, false, true }
	};

	for (const Font& font : fonts)
	{
		const std::string path = folder + font.file;

		if (!IsFile(path))
		{
			if (!isWarned)
				Rml::Log::Message(Rml::Log::LT_WARNING, "Font of Windows is missing, skipped: %s", path.c_str());

			continue;
		}

		LoadFontNow(path, font.isFallback, font.family, font.isBold, font.isItalic);
	}

	isWarned = true;
}

bool UiSystem::Impl::LoadFontNow(const std::string& path, bool isFallback, const std::string& family, bool isBold, bool isItalic)
{
	const Rml::Style::FontStyle style = isItalic ? Rml::Style::FontStyle::Italic : Rml::Style::FontStyle::Normal;
	const Rml::Style::FontWeight weight = isBold ? Rml::Style::FontWeight::Bold : Rml::Style::FontWeight::Normal;

	if (family.empty())
		return Rml::LoadFontFace(path, isFallback);

	return Rml::LoadFontFace(path, family, style, weight, isFallback);
}

std::string UiSystem::Impl::FindFile(const std::string& path) const
{
	if (FromUtf8(path).has_root_path())
		return IsFile(path) ? path : std::string();

	for (auto folder = folders.rbegin(); folder != folders.rend(); folder++)
		if (const std::string candidate = *folder + path; IsFile(candidate))
			return candidate;

	if (const std::string candidate = ContentPaths::ResolveAsset(path); IsFile(candidate))
		return candidate;

	// files of the engine, beside the executable
	if (const std::string candidate = "Ui/" + path; IsFile(candidate))
		return candidate;

	return {};
}

Rml::ElementDocument* UiSystem::Impl::GetFrontModalDocument() const
{
	Rml::ElementDocument* result = nullptr;

	// from the back to the front
	for (int i = 0; i < context->GetNumDocuments(); i++)
	{
		Rml::ElementDocument* document = context->GetDocument(i);

		if (document->IsModal() && document->IsVisible())
			result = document;
	}

	return result;
}

bool UiSystem::Impl::IsTextFieldFocused() const
{
	Rml::Element* focus = context->GetFocusElement();

	if (!focus || !focus->IsVisible(true))
		return false;

	if (focus->GetTagName() == "textarea")
		return true;

	if (focus->GetTagName() != "input")
		return false;

	const Rml::String type = focus->GetAttribute<Rml::String>("type", "text");

	return type == "text" || type == "password";
}

void UiSystem::Impl::ThrowPendingException()
{
	if (exception)
		std::rethrow_exception(std::exchange(exception, nullptr));
}

void UiSystem::Impl::ProcessMouse(Input& input, bool isMouseFree)
{
	constexpr unsigned short keys[] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON };
	const int modifiers = GetModifiers(input);

	if (!isMouseFree)
	{
		for (int button = 0; button < 3; button++)
			if (std::exchange(mouseButtons[button], false))
				context->ProcessMouseButtonUp(button, modifiers);

		if (std::exchange(isMouseInside, false))
			context->ProcessMouseLeave();

		return;
	}

	POINTS position = input.GetMousePosition();

	if (view)
	{
		const float x = (static_cast<float>(position.x) - view->x) / view->scale;
		const float y = (static_cast<float>(position.y) - view->y) / view->scale;

		position = { static_cast<SHORT>(std::clamp(x, -32000.0f, 32000.0f)), static_cast<SHORT>(std::clamp(y, -32000.0f, 32000.0f)) };
	}

	// only a mouse which moved starts and ends hovering, not a document which is shown below it
	isMouseMoving = mousePosition != Rml::Vector2i(position.x, position.y);
	mousePosition = { position.x, position.y };
	isMouseInside = true;

	context->ProcessMouseMove(position.x, position.y, modifiers);
	isMouseMoving = false;

	const float wheel = input.GetMouseWheel();
	const float horizontalWheel = input.GetMouseWheelHorizontal();

	if (wheel != 0.0f || horizontalWheel != 0.0f)
		context->ProcessMouseWheel(Rml::Vector2f(horizontalWheel, -wheel), modifiers);

	for (int button = 0; button < 3; button++)
	{
		const unsigned short key = keys[button];

		if (mouseButtons[button] && input.GetKeyUp(key))
		{
			context->ProcessMouseButtonUp(button, modifiers);
			mouseButtons[button] = false;
		}

		if (input.GetKeyDown(key))
		{
			if (context->IsMouseInteracting() || GetFrontModalDocument())
				input.ConsumeKey(key);
			else if (IsTextFieldFocused())
				context->GetFocusElement()->Blur(); // a click into the game ends typing

			context->ProcessMouseButtonDown(button, modifiers);
			mouseButtons[button] = true;
		}

		// also after a tap within one frame
		if (mouseButtons[button] && !input.GetKeyHeldNow(key))
		{
			context->ProcessMouseButtonUp(button, modifiers);
			mouseButtons[button] = false;
		}
	}
}

bool UiSystem::Impl::GoBack()
{
	if (Rml::ElementDocument* modal = GetFrontModalDocument())
	{
		const auto handler = backHandlers.find(modal);

		if (handler != backHandlers.end() && handler->second)
		{
			// a copy, the handler may replace itself
			const std::function<void()> callback = handler->second;
			const UiRml::CodeScope code(this);
			callback();

			return true;
		}
	}

	if (IsTextFieldFocused())
	{
		context->GetFocusElement()->Blur();
		return true;
	}

	return false;
}

void UiSystem::Impl::ProcessKeyboard(Input& input, bool isKeyboardFree)
{
	if (!isKeyboardFree || (!GetFrontModalDocument() && !IsTextFieldFocused()))
		return;

	const int modifiers = GetModifiers(input);

	// mouse buttons are the keys below backspace
	for (unsigned short key = VK_BACK; key < Input::keyCount; key++)
	{
		if (input.GetKeyRepeated(key))
		{
			// the input method has its own keys while it composes, and Alt+Enter is of the application
			if (isComposing || (key == VK_RETURN && input.GetKey(VK_MENU)))
				continue;

			if (key == VK_ESCAPE)
			{
				if (input.GetKeyDown(key) && GoBack())
					input.ConsumeKey(key);

				continue;
			}

			input.ConsumeKey(key);

			if (const Rml::Input::KeyIdentifier identifier = UiRml::GetKeyIdentifier(key); identifier != Rml::Input::KI_UNKNOWN)
				context->ProcessKeyDown(identifier, modifiers);

			if (key == VK_RETURN && IsTextFieldFocused() && context->GetFocusElement()->GetTagName() == "textarea")
				context->ProcessTextInput('\n');
		}

		if (input.GetKeyUp(key))
			if (const Rml::Input::KeyIdentifier identifier = UiRml::GetKeyIdentifier(key); identifier != Rml::Input::KI_UNKNOWN)
				context->ProcessKeyUp(identifier, modifiers);
	}

	if (!input.GetTextInput().empty() && IsTextFieldFocused())
		context->ProcessTextInput(Rml::String(input.GetTextInput()));
}

void UiSystem::Impl::ProcessGamepad(Input& input)
{
	Rml::ElementDocument* modal = GetFrontModalDocument();

	// pads navigate menus, the rest of the time they belong to the game
	input.SetGamepadCaptured(modal != nullptr);

	if (!modal)
	{
		heldDirection = -1;
		return;
	}

	const float x = input.GetGamepadAxis(GamepadAxis::LeftX);
	const float y = input.GetGamepadAxis(GamepadAxis::LeftY);

	int direction = -1;

	if (input.GetGamepadButton(GamepadButton::Up) || (y > 0.5f && std::abs(y) >= std::abs(x)))
		direction = 0;
	else if (input.GetGamepadButton(GamepadButton::Down) || (y < -0.5f && std::abs(y) >= std::abs(x)))
		direction = 1;
	else if (input.GetGamepadButton(GamepadButton::Left) || x < -0.5f)
		direction = 2;
	else if (input.GetGamepadButton(GamepadButton::Right) || x > 0.5f)
		direction = 3;

	bool isMove = false;

	if (direction != heldDirection)
	{
		heldDirection = direction;
		repeatTime = firstRepeat;
		isMove = direction >= 0;
	}
	else if (direction >= 0)
	{
		repeatTime -= lastDeltaTime;

		if (repeatTime <= 0.0f)
		{
			repeatTime = nextRepeat;
			isMove = true;
		}
	}

	if (isMove)
	{
		constexpr Rml::Input::KeyIdentifier keys[] = { Rml::Input::KI_UP, Rml::Input::KI_DOWN, Rml::Input::KI_LEFT, Rml::Input::KI_RIGHT };
		const Rml::Element* focus = context->GetFocusElement();

		// without a focused element the first move takes the first one
		if (!focus || focus == modal || focus == context->GetRootElement())
		{
			modal->Focus();
			context->ProcessKeyDown(Rml::Input::KI_TAB, 0);
		}
		else
			context->ProcessKeyDown(keys[direction], 0);
	}

	if (input.GetGamepadButtonDown(GamepadButton::A))
	{
		input.ConsumeGamepadButton(GamepadButton::A);
		context->ProcessKeyDown(Rml::Input::KI_RETURN, 0);
		context->ProcessKeyUp(Rml::Input::KI_RETURN, 0);
	}

	if (input.GetGamepadButtonDown(GamepadButton::B))
	{
		input.ConsumeGamepadButton(GamepadButton::B);
		GoBack();
	}
}

void UiSystem::Impl::UpdateTooltip(float deltaTime)
{
	Rml::Element* source = isMouseInside && !mouseButtons[0] ? context->GetHoverElement() : nullptr;

	while (source && !source->HasAttribute("tooltip"))
		source = source->GetParentNode();

	// the hovered element stays when a document is shown or hidden under a resting mouse
	if (source && (!source->IsVisible(true) || !source->IsPointWithinElement(Rml::Vector2f(mousePosition))))
		source = nullptr;

	if (source != tooltipSource)
	{
		tooltipSource = source;
		tooltipTime = 0.0f;

		if (tooltip)
			tooltip->Hide();
	}

	if (!source)
		return;

	tooltipTime += deltaTime;

	if (tooltipTime < tooltipDelay)
		return;

	const Rml::String text = source->GetAttribute<Rml::String>("tooltip", "");

	if (text.empty())
		return;

	if (!tooltip)
		tooltip = context->LoadDocumentFromMemory(tooltipDocument, "tooltip.rml");

	if (!tooltip)
		return;

	if (Rml::Element* element = tooltip->GetElementById("text"))
		if (element->GetInnerRML() != UiRml::EscapeText(text))
			element->SetInnerRML(UiRml::EscapeText(text));

	if (!tooltip->IsVisible())
		tooltip->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);

	tooltip->PullToFront();
	tooltip->UpdateDocument();

	const float offset = 16.0f * context->GetDensityIndependentPixelRatio();
	const Rml::Vector2f size = tooltip->GetBox().GetSize(Rml::BoxArea::Border);
	float x = static_cast<float>(mousePosition.x) + offset;
	float y = static_cast<float>(mousePosition.y) + offset;

	if (x + size.x > static_cast<float>(width))
		x = static_cast<float>(mousePosition.x) - offset * 0.5f - size.x;

	if (y + size.y > static_cast<float>(height))
		y = static_cast<float>(mousePosition.y) - offset * 0.5f - size.y;

	tooltip->SetProperty(Rml::PropertyId::Left, Rml::Property(std::max(x, 0.0f), Rml::Unit::PX));
	tooltip->SetProperty(Rml::PropertyId::Top, Rml::Property(std::max(y, 0.0f), Rml::Unit::PX));
}

void UiSystem::Impl::OnActivate(Rml::TextInputContext* context_)
{
	textContext = context_;
}

void UiSystem::Impl::OnDeactivate(Rml::TextInputContext* context_)
{
	if (textContext != context_)
		return;

	textContext = nullptr;
	isComposing = false;
	hasCompositionRange = false;
}

void UiSystem::Impl::OnDestroy(Rml::TextInputContext* context_)
{
	OnDeactivate(context_);
}

UiSystem::UiSystem(std::unique_ptr<UiRenderBackend> backend)
	:
	m_impl(std::make_unique<Impl>(std::move(backend)))
{

}

UiSystem::~UiSystem() = default;

UiDocument UiSystem::LoadDocument(const std::string& path)
{
	m_impl->EnsureContext();

	const UiRml::ActiveSystem active(m_impl.get());
	const size_t firstMessage = UiRml::GetMessageCount();

	Rml::ElementDocument* document = m_impl->context->LoadDocument(path);

	m_impl->ThrowPendingException();

	if (!document)
	{
		THROW_INTERNAL_ERROR(("Document of the interface could not be loaded: " + path + UiRml::JoinMessages(firstMessage)).c_str());
	}

	return UiDocument(std::shared_ptr<void>(std::make_shared<Rml::ObserverPtr<Rml::Element>>(document->GetObserverPtr())));
}

std::string UiSystem::FindDocument(const std::string& path) const
{
	return m_impl->FindFile(path);
}

bool UiSystem::HasDataModel(const std::string& name) const
{
	if (!m_impl->context)
		return false;

	// GetDataModel of the library logs an error for a missing one
	return m_impl->context->GetDataModels().contains(name);
}

UiDocument UiSystem::LoadDocumentFromMemory(std::string_view rml, const std::string& sourceName)
{
	m_impl->EnsureContext();

	const UiRml::ActiveSystem active(m_impl.get());
	const size_t firstMessage = UiRml::GetMessageCount();

	// the library takes the ':' of a drive for the one of a protocol, it writes '|' there too
	std::string url = sourceName;

	if (url.size() > 1 && url[1] == ':')
		url[1] = '|';

	Rml::ElementDocument* document = m_impl->context->LoadDocumentFromMemory(Rml::String(rml), url);

	m_impl->ThrowPendingException();

	if (!document)
	{
		THROW_INTERNAL_ERROR(("Document of the interface could not be loaded: " + sourceName + UiRml::JoinMessages(firstMessage)).c_str());
	}

	return UiDocument(std::shared_ptr<void>(std::make_shared<Rml::ObserverPtr<Rml::Element>>(document->GetObserverPtr())));
}

void UiDocument::SetBackHandler(std::function<void()> handler)
{
	Rml::ElementDocument* document = rmlui_dynamic_cast<Rml::ElementDocument*>(UiRml::Unwrap(*this));

	THROW_OBJECT_STATE_ERROR_IF("The element is no document", document == nullptr);

	UiRml::SetBackHandler(document, std::move(handler));
}

void UiSystem::AddFolder(const std::string& folder)
{
	std::string path = folder;

	if (!path.empty() && path.back() != '/' && path.back() != '\\')
		path += '/';

	m_impl->folders.push_back(std::move(path));
}

std::shared_ptr<UiVirtualList> UiSystem::CreateVirtualList(UiElement container, float rowHeight, UiVirtualList::CreateRow create, UiVirtualList::BindRow bind)
{
	auto list = std::make_shared<UiVirtualList>(std::move(container), rowHeight, std::move(create), std::move(bind));

	m_impl->virtualLists.push_back(list);

	return list;
}

bool UiSystem::LoadFont(const std::string& path, bool isFallback, const std::string& family, bool isBold, bool isItalic)
{
	if (!m_impl->context)
	{
		if (m_impl->FindFile(path).empty())
			return false;

		m_impl->pendingFonts.push_back({ path, isFallback, family, isBold, isItalic });
		return true;
	}

	const UiRml::ActiveSystem active(m_impl.get());

	return m_impl->LoadFontNow(path, isFallback, family, isBold, isItalic);
}

void UiSystem::SetSystemFonts(bool useSystemFonts)
{
	m_impl->useSystemFonts = useSystemFonts;
}

void UiSystem::CreateImage(const std::string& name, std::span<const std::byte> pixels, unsigned int width, unsigned int height)
{
	THROW_INTERNAL_ERROR_IF("The pixels don't have the size of the image", width == 0 || height == 0 || pixels.size() != static_cast<size_t>(width) * height * 4);

	UiImage image;
	image.width = width;
	image.height = height;
	image.pixels.assign(pixels.begin(), pixels.end());

	// the interface blends with premultiplied alpha
	for (size_t i = 0; i < image.pixels.size(); i += 4)
	{
		const unsigned int alpha = std::to_integer<unsigned int>(image.pixels[i + 3]);

		for (size_t channel = 0; channel < 3; channel++)
			image.pixels[i + channel] = static_cast<std::byte>((std::to_integer<unsigned int>(image.pixels[i + channel]) * alpha + 127) / 255);
	}

	RemoveImage(name);
	m_impl->images[name] = std::move(image);
}

void UiSystem::SetImage(const std::string& name, std::shared_ptr<IndexedTexture> texture, unsigned int width, unsigned int height)
{
	THROW_INTERNAL_ERROR_IF("There is no texture for the image", texture == nullptr);

	RemoveImage(name);

	UiImage& image = m_impl->images[name];
	image.texture = std::move(texture);
	image.width = width;
	image.height = height;
}

void UiSystem::RemoveImage(const std::string& name)
{
	if (m_impl->images.erase(name) == 0 || !m_impl->context)
		return;

	const UiRml::ActiveSystem active(m_impl.get());

	// documents which show it ask for it again
	Rml::ReleaseTexture("image:" + name, &m_impl->renderer);
}

void UiSystem::SetSize(unsigned int width, unsigned int height)
{
	m_impl->outputWidth = width;
	m_impl->outputHeight = height;
	ApplySize();
}

void UiSystem::SetView(const std::optional<UiView>& view)
{
	m_impl->view = view;
	ApplySize();
}

void UiSystem::ApplySize()
{
	const unsigned int width = m_impl->view ? m_impl->view->width : m_impl->outputWidth;
	const unsigned int height = m_impl->view ? m_impl->view->height : m_impl->outputHeight;

	if (width == m_impl->width && height == m_impl->height)
		return;

	m_impl->width = width;
	m_impl->height = height;

	if (!m_impl->context)
		return;

	const UiRml::ActiveSystem active(m_impl.get());

	m_impl->context->SetDimensions({ static_cast<int>(width), static_cast<int>(height) });
	m_impl->context->SetDensityIndependentPixelRatio(GetPixelRatio());
}

void UiSystem::SetScale(float scale)
{
	m_impl->scale = std::clamp(scale, 0.25f, 4.0f);

	if (!m_impl->context)
		return;

	const UiRml::ActiveSystem active(m_impl.get());

	m_impl->context->SetDensityIndependentPixelRatio(GetPixelRatio());
}

float UiSystem::GetScale() const
{
	return m_impl->scale;
}

float UiSystem::GetPixelRatio() const
{
	return std::clamp(static_cast<float>(m_impl->height) / 1080.0f * m_impl->scale, 0.25f, 8.0f);
}

void UiSystem::ProcessInput(Input& input, bool isMouseFree, bool isKeyboardFree)
{
	Impl& impl = *m_impl;
	impl.isWantingMouse = false;
	impl.isWantingKeyboard = false;

	if (!impl.context)
	{
		input.SetGamepadCaptured(false);
		return;
	}

	const UiRml::ActiveSystem active(&impl);

	const bool takesInput = !impl.view || impl.view->takesInput;

	// what changes the focus from here on is the player
	impl.isUserInput = takesInput;

	impl.ProcessMouse(input, isMouseFree && takesInput);
	impl.ProcessKeyboard(input, isKeyboardFree && takesInput);

	if (takesInput)
		impl.ProcessGamepad(input);

	impl.isUserInput = false;
	impl.ThrowPendingException();
	impl.EmitEndpoints();

	const bool isModal = impl.GetFrontModalDocument() != nullptr;

	impl.isWantingMouse = isModal || (impl.isMouseInside && impl.context->IsMouseInteracting());
	impl.isWantingKeyboard = isModal || impl.IsTextFieldFocused();

	if (impl.isWantingMouse)
		input.SetMouseCaptured(true);

	if (impl.isWantingKeyboard)
		input.SetKeyboardCaptured(true);
}

void UiSystem::Update(float deltaTime)
{
	Impl& impl = *m_impl;
	impl.time += deltaTime;
	impl.lastDeltaTime = deltaTime;

	if (!impl.context)
		return;

	const UiRml::ActiveSystem active(&impl);

	impl.context->Update();

	// they need the sizes of the layout
	std::erase_if(impl.virtualLists, [](const std::weak_ptr<UiVirtualList>& list) { return list.expired(); });

	for (size_t i = 0; i < impl.virtualLists.size(); i++)
		if (const std::shared_ptr<UiVirtualList> list = impl.virtualLists[i].lock())
			list->Update(GetPixelRatio());

	impl.UpdateTooltip(deltaTime);
	// before the layout, so that what listeners change is drawn
	impl.EmitEndpoints();
	impl.context->Update();

	impl.renderer.Begin(impl.drawList, impl.width, impl.height);

	if (impl.view)
		impl.drawList.area =
		{
			static_cast<int>(std::lround(impl.view->x)),
			static_cast<int>(std::lround(impl.view->y)),
			static_cast<int>(std::lround(impl.view->x + static_cast<float>(impl.width) * impl.view->scale)),
			static_cast<int>(std::lround(impl.view->y + static_cast<float>(impl.height) * impl.view->scale))
		};

	impl.context->Render();
	impl.renderer.End();

	if (impl.backend)
		impl.backend->SetDrawList(&impl.drawList);

	impl.ThrowPendingException();
}

bool UiSystem::IsTextInputActive() const
{
	return m_impl->textContext != nullptr;
}

bool UiSystem::IsComposing() const
{
	return m_impl->isComposing;
}

void UiSystem::StartComposition()
{
	m_impl->isComposing = true;
	m_impl->hasCompositionRange = false;
}

void UiSystem::SetComposition(std::string_view text, int cursor)
{
	Impl& impl = *m_impl;

	if (!impl.isComposing)
		StartComposition();

	if (!impl.textContext)
		return;

	const UiRml::ActiveSystem active(&impl);

	if (!impl.hasCompositionRange)
	{
		impl.textContext->GetSelectionRange(impl.compositionStart, impl.compositionEnd);
		impl.hasCompositionRange = true;
	}

	impl.textContext->SetText(Rml::StringView(text.data(), text.data() + text.size()), impl.compositionStart, impl.compositionEnd);
	impl.compositionEnd = impl.compositionStart + CountCharacters(text);

	if (cursor >= 0)
	{
		impl.textContext->SetCursorPosition(impl.compositionStart + cursor);
		impl.textContext->SetCompositionRange(impl.compositionStart, impl.compositionEnd);
	}
	else
		impl.textContext->SetSelectionRange(impl.compositionStart, impl.compositionEnd);
}

void UiSystem::CommitComposition(std::string_view text)
{
	Impl& impl = *m_impl;

	SetComposition(text, -1);

	if (impl.textContext)
	{
		const UiRml::ActiveSystem active(&impl);

		impl.textContext->SetCompositionRange(impl.compositionStart, impl.compositionEnd);
		impl.textContext->CommitComposition(Rml::StringView(text.data(), text.data() + text.size()));
		impl.textContext->SetCursorPosition(impl.compositionEnd);

		// the library tells nothing about text of an input method, which endpoints and On(Change) have to get
		if (Rml::ElementFormControl* control = rmlui_dynamic_cast<Rml::ElementFormControl*>(impl.context->GetFocusElement()))
		{
			Rml::Dictionary parameters;
			parameters["value"] = control->GetValue();
			control->DispatchEvent(Rml::EventId::Change, parameters);
		}
	}

	EndComposition();
}

void UiSystem::CancelComposition()
{
	Impl& impl = *m_impl;

	if (impl.isComposing && impl.textContext && impl.hasCompositionRange)
	{
		const UiRml::ActiveSystem active(&impl);

		impl.textContext->SetText({}, impl.compositionStart, impl.compositionEnd);
		impl.textContext->SetCursorPosition(impl.compositionStart);
	}

	EndComposition();
}

void UiSystem::EndComposition()
{
	Impl& impl = *m_impl;

	if (impl.isComposing && impl.textContext)
	{
		const UiRml::ActiveSystem active(&impl);
		impl.textContext->SetCompositionRange(0, 0);
	}

	impl.isComposing = false;
	impl.hasCompositionRange = false;
}

bool UiSystem::GetCaret(float& x, float& y, float& lineHeight) const
{
	if (!m_impl->hasCaret || !m_impl->textContext)
		return false;

	x = m_impl->caret.x;
	y = m_impl->caret.y;
	lineHeight = m_impl->caretHeight;

	// the candidate window belongs to the place in the window
	if (const std::optional<UiView>& view = m_impl->view)
	{
		x = view->x + x * view->scale;
		y = view->y + y * view->scale;
		lineHeight *= view->scale;
	}

	return true;
}

bool UiSystem::HasModalDocument() const
{
	return m_impl->context && m_impl->GetFrontModalDocument() != nullptr;
}

bool UiSystem::IsWantingMouse() const
{
	return m_impl->isWantingMouse;
}

bool UiSystem::IsWantingKeyboard() const
{
	return m_impl->isWantingKeyboard;
}

std::vector<UiMessage> UiSystem::TakeMessages()
{
	return UiRml::TakeMessages();
}

const UiDrawList& UiSystem::GetDrawList() const
{
	return m_impl->drawList;
}
