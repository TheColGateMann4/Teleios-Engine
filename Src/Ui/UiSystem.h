#pragma once
#include "UiDataModel.h"
#include "UiElement.h"
#include "UiRenderBackend.h"
#include "UiVirtualList.h"

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class Input;

enum class UiMessageSeverity
{
	Info,
	Warning,
	Error
};

// of the library, errors of documents and style sheets name the file and the line
struct UiMessage
{
	UiMessageSeverity severity = UiMessageSeverity::Info;
	std::string text;
};

// for editors: documents are laid out for an output of this size, and shown scaled into a part of the window.
// Points of documents (GetElementAt, GetBounds) are pixels of that output
struct UiView
{
	unsigned int width = 0;
	unsigned int height = 0;
	float x = 0.0f; // of the top left corner in the window
	float y = 0.0f;
	float scale = 1.0f; // window pixels for one of the output
	bool takesInput = true; // else documents don't react to mouse, keys and pads
};

// the game interface, made of documents (.rml) with style sheets (.rcss). Costs nothing until it is used.
// Main thread only. The tools of the engine use ImGui instead
class UiSystem
{
public:
	// without a backend nothing is drawn, documents are still laid out
	explicit UiSystem(std::unique_ptr<UiRenderBackend> backend);
	~UiSystem();

	UiSystem(const UiSystem&) = delete;
	UiSystem& operator=(const UiSystem&) = delete;

public: // documents
	// relative paths are looked up in the added folders, then in the asset root and in the folder of the engine.
	// Throws with the messages of the library if it can't be loaded
	UiDocument LoadDocument(const std::string& path);
	// where LoadDocument would read the file from, empty if it is in none of the folders
	std::string FindDocument(const std::string& path) const;
	// one of that name was made by CreateDataModel, which documents need when they are loaded
	bool HasDataModel(const std::string& name) const;
	// 'sourceName' is the name which messages and relative paths use
	UiDocument LoadDocumentFromMemory(std::string_view rml, const std::string& sourceName = "memory.rml");
	// for editors: loads the changed text in place of 'previous', which is closed. What it showed stays: whether it
	// is shown and modal, scroll positions and focus, by id or place. An invalid 'previous' only loads.
	// Style sheets are read again. Listeners of UiElement::On are not carried over
	UiDocument ReloadDocument(const UiDocument& previous, std::string_view rml, const std::string& sourceName = "memory.rml");
	// for editors: this content is read instead of the file, such as a style sheet which is not saved yet.
	// Documents see it when they are loaded again
	void SetFileContent(const std::string& path, std::string content);
	void RemoveFileContent(const std::string& path);

	// searched before those added earlier
	void AddFolder(const std::string& folder);

	UiDataModel CreateDataModel(const std::string& name);

	std::shared_ptr<UiVirtualList> CreateVirtualList(UiElement container, float rowHeight, UiVirtualList::CreateRow create, UiVirtualList::BindRow bind);

public: // endpoints
	// elements with an endpoint="menu/start" attribute emit to the hub: a form when it is submitted, inputs, text areas and
	// drop-downs when their value changes, everything else when clicked, or for each of the events which
	// endpoint-event="click hover focus" names, see UiSource::GetEndpointEvents. Hover is only told when the mouse moved,
	// focus and blur only for what the player did, show and hide (on <body>) also for code.
	// data- attributes which no data binding uses become values of the event, also "value" of a changed control and the
	// fields of a form. Events are emitted at the end of ProcessInput and in Update. The documents declare their
	// endpoints to the hub, which has to outlive the system. Application connects its own
	void ConnectEndpoints(EventHub& events);

public: // fonts. Documents use "font-family: ui" for the default one
	// 'isFallback' fonts give the glyphs which others don't have
	bool LoadFont(const std::string& path, bool isFallback = false, const std::string& family = {}, bool isBold = false, bool isItalic = false);
	// without fonts of Windows, for a game which brings all of its own. Call it before the first use
	void SetSystemFonts(bool useSystemFonts);

public: // images, which documents show with <img src="image:name"/> or "decorator: image(image:name)"
	// RGBA with 8 bits and alpha which is not premultiplied
	void CreateImage(const std::string& name, std::span<const std::byte> pixels, unsigned int width, unsigned int height);
	// such as a RenderTexture
	void SetImage(const std::string& name, std::shared_ptr<IndexedTexture> texture, unsigned int width, unsigned int height);
	void RemoveImage(const std::string& name);

public: // scale
	// size of the output in pixels. Application calls this
	void SetSize(unsigned int width, unsigned int height);
	// setting of the player, 1 by default. One dp is height / 1080 * scale pixels
	void SetScale(float scale);
	float GetScale() const;
	// pixels per dp
	float GetPixelRatio() const;
	// for editors, until it is taken back with no value. SetSize keeps giving the size of the window meanwhile.
	// What a game at the size of the view shows is drawn, only smaller or larger
	void SetView(const std::optional<UiView>& view);

public: // frame
	// hands the input of this frame to the documents. 'isMouseFree' is false while the mouse is locked or used by the
	// tools, 'isKeyboardFree' while they use the keyboard. Afterwards the captures of 'input' also say what the interface
	// uses, and keys which it used are consumed
	void ProcessInput(Input& input, bool isMouseFree, bool isKeyboardFree);

	// updates and lays out the documents, then records what is drawn. 'deltaTime' drives animations and the tooltips
	void Update(float deltaTime);

public: // input method, fed by UiImeWin32. Positions in the text are counted in characters
	// a text field has the focus
	bool IsTextInputActive() const;
	bool IsComposing() const;
	void StartComposition();
	// 'cursor' in characters within the composition, -1 selects all of it
	void SetComposition(std::string_view text, int cursor);
	void CommitComposition(std::string_view text);
	void CancelComposition();
	void EndComposition();
	// where the candidate window belongs, in pixels
	bool GetCaret(float& x, float& y, float& lineHeight) const;

public: // state
	// a visible document is modal
	bool HasModalDocument() const;
	bool IsWantingMouse() const;
	bool IsWantingKeyboard() const;

	// of the whole library since the last call. Also written to the debug output
	std::vector<UiMessage> TakeMessages();

	const UiDrawList& GetDrawList() const;

public:
	struct Impl;

private:
	void ApplySize();

private:
	std::unique_ptr<Impl> m_impl;
};
