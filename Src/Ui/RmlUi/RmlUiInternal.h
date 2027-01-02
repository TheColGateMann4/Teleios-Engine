#pragma once
// only the files of this folder include it, and with it the library
#include "Includes/CppIncludes.h"
#include "Ui/UiSystem.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/TextInputContext.h>
#include <RmlUi/Core/TextInputHandler.h>

#include <chrono>
#include <deque>
#include <exception>
#include <map>
#include <set>
#include <unordered_map>

namespace UiRml
{
	// RmlUi is one library for the whole process: it is started with the first user and ended with the last
	void AddLibraryUser();
	void RemoveLibraryUser();

	// the system whose folders, clock and clipboard the library asks, while one of its calls runs
	class ActiveSystem
	{
	public:
		explicit ActiveSystem(UiSystem::Impl* impl);
		~ActiveSystem();

	private:
		UiSystem::Impl* m_previous;
	};

	// around a callback of the game: what it changes is not what the player did
	class CodeScope
	{
	public:
		explicit CodeScope(UiSystem::Impl* impl);
		~CodeScope();
		CodeScope(const CodeScope&) = delete;
		CodeScope& operator=(const CodeScope&) = delete;

	private:
		UiSystem::Impl* m_impl;
	};

	// the active system, nullptr outside of its calls
	UiSystem::Impl* GetActiveSystem();

	// keeps the exception which is being handled, for the active system to throw it when the library has returned
	void StoreException();
	// the active system is being destroyed, callbacks of the game are not called then
	bool IsClosing();
	// the data model can't be used after its system
	void DetachDataModel(void* model);
	// the system of a context
	UiSystem::Impl* FindSystem(Rml::Context* context);

	std::vector<UiMessage> TakeMessages();
	// number of messages which were logged, and those from 'first' on as one text
	size_t GetMessageCount();
	std::string JoinMessages(size_t first);

	std::string EscapeText(std::string_view text);
	void SetBackHandler(Rml::ElementDocument* document, std::function<void()> handler);

	UiElement WrapElement(Rml::Element* element);
	Rml::Element* Unwrap(const UiElement& element);

	Rml::Input::KeyIdentifier GetKeyIdentifier(int virtualKey);
	int GetVirtualKey(int keyIdentifier);

	// records what the library draws
	class Renderer : public Rml::RenderInterface
	{
	public:
		explicit Renderer(UiSystem::Impl& impl);

	public:
		void Begin(UiDrawList& drawList, unsigned int width, unsigned int height);
		void End();

		virtual Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
		virtual void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
		virtual void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

		virtual Rml::TextureHandle LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source) override;
		virtual Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions) override;
		virtual void ReleaseTexture(Rml::TextureHandle texture) override;

		virtual void EnableScissorRegion(bool enable) override;
		virtual void SetScissorRegion(Rml::Rectanglei region) override;

		virtual void EnableClipMask(bool enable) override;
		virtual void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation) override;
		virtual void SetTransform(const Rml::Matrix4f* transform) override;

	private:
		UiDrawCommand MakeCommand(UiDrawType type, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation) const;

	private:
		UiSystem::Impl& m_impl;
		UiDrawList* m_drawList = nullptr;
		UiRect m_scissor = {};
		bool m_hasScissor = false;
		bool m_hasClip = false;
		std::uint8_t m_clipReference = 1;
		int m_transform = -1;
	};
}

// an image which documents show as "image:name"
struct UiImage
{
	std::vector<std::byte> pixels; // premultiplied, empty for an engine texture
	std::shared_ptr<IndexedTexture> texture;
	unsigned int width = 0;
	unsigned int height = 0;
};

struct UiSystem::Impl : public Rml::TextInputHandler
{
	explicit Impl(std::unique_ptr<UiRenderBackend> backend_);
	virtual ~Impl();

	void EnsureContext();
	void LoadDefaultFonts();
	bool LoadFontNow(const std::string& path, bool isFallback, const std::string& family, bool isBold, bool isItalic);

	// where a file is, empty if it is in none of the folders
	std::string FindFile(const std::string& path) const;
	// one name for all ways to write the path of a file
	std::string GetContentKey(const std::string& path) const;

	Rml::ElementDocument* GetFrontModalDocument() const;
	bool IsTextFieldFocused() const;
	void ThrowPendingException();

	void ProcessMouse(Input& input, bool isMouseFree);
	void ProcessKeyboard(Input& input, bool isKeyboardFree);
	void ProcessGamepad(Input& input);
	bool GoBack();
	void UpdateTooltip(float deltaTime);
	// listens at the context, so that documents and elements which appear later are heard too
	void AttachEndpoints();
	// emits what the library collected, outside of its calls so that listeners may do anything
	void EmitEndpoints();
	void DeclareEndpoints(std::vector<EndpointDeclaration>& declarations) const;

	// Rml::TextInputHandler
	virtual void OnActivate(Rml::TextInputContext* context_) override;
	virtual void OnDeactivate(Rml::TextInputContext* context_) override;
	virtual void OnDestroy(Rml::TextInputContext* context_) override;

	std::unique_ptr<UiRenderBackend> backend;
	UiRml::Renderer renderer;
	UiDrawList drawList;

	Rml::Context* context = nullptr;
	std::string contextName;

	std::vector<std::string> folders; // last added is searched first
	std::map<std::string, std::string> fileContents; // read instead of the files, by GetContentKey
	std::map<std::string, UiImage> images;
	struct PendingFont
	{
		std::string path;
		bool isFallback;
		std::string family;
		bool isBold;
		bool isItalic;
	};
	std::vector<PendingFont> pendingFonts;
	bool useSystemFonts = true;

	unsigned int width = 1920; // of the layout
	unsigned int height = 1080;
	unsigned int outputWidth = 1920;
	unsigned int outputHeight = 1080;
	std::optional<UiView> view; // of an editor
	float scale = 1.0f;
	double time = 0.0;

	std::exception_ptr exception; // of a callback, thrown when the library has returned
	bool isClosing = false;

	std::map<Rml::ElementDocument*, std::function<void()>> backHandlers;
	std::vector<std::weak_ptr<UiVirtualList>> virtualLists;
	std::vector<std::shared_ptr<void>> dataModels;

	// endpoints
	EventHub* events = nullptr;
	std::unique_ptr<Rml::EventListener> endpointListener; // while there is a context
	// with their elements, which are only compared
	std::deque<std::pair<const Rml::Element*, EndpointEvent>> endpointEvents;
	EventSubscription endpointSource;

	// documents of a scene, see UiDocument::SetEntity
	struct Owner
	{
		Rml::ObserverPtr<Rml::Element> document;
		Entity entity;
		std::vector<UiEndpoint> declared;
	};
	std::vector<Owner> owners;
	const Owner* FindOwner(const Rml::Element* document) const;
	// which were reported as shown, only compared
	std::set<const Rml::Element*> shownDocuments;
	bool isUserInput = false; // inside of ProcessInput
	bool isMouseMoving = false; // inside of the move of a mouse which has another position
	int codeDepth = 0; // callbacks of the game which run

	// input
	bool mouseButtons[3] = {};
	bool isMouseInside = false;
	bool isWantingMouse = false;
	bool isWantingKeyboard = false;
	int heldDirection = -1; // of a gamepad
	Rml::Vector2i mousePosition = {};
	float repeatTime = 0.0f;
	float lastDeltaTime = 0.0f;

	// text input
	Rml::TextInputContext* textContext = nullptr;
	bool isComposing = false;
	int compositionStart = 0;
	int compositionEnd = 0;
	bool hasCompositionRange = false;
	Rml::Vector2f caret = {};
	float caretHeight = 0.0f;
	bool hasCaret = false;

	// tooltip
	Rml::ElementDocument* tooltip = nullptr;
	Rml::Element* tooltipSource = nullptr;
	float tooltipTime = 0.0f;
};
