#pragma once
#include "Includes/CppIncludes.h"
#include "Ecs/Entity.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// connects what files name with the code of a game: scene files and UI documents declare endpoints, a game listens to
// their names. Main thread only

// what happened at an endpoint. Scene files keep the names of the scene kinds
enum class EndpointKind : std::uint8_t
{
	TriggerEnter,
	TriggerExit,
	ContactBegin,
	ContactEnd,
	UiClick,
	UiChange,
	UiSubmit,
	Custom,
	// new ones at the end
	UiHoverStart, // of the mouse
	UiHoverEnd,
	UiFocus,
	UiBlur,
	UiShow, // of a whole document
	UiHide
};

// the same types as UiValue
using EndpointValue = std::variant<bool, std::int64_t, double, std::string>;

struct EndpointNamedValue
{
	std::string name;
	EndpointValue value;
};

struct EndpointEvent
{
	std::string name;
	EndpointKind kind = EndpointKind::Custom;
	Entity entity; // which has the endpoint or the document, null for documents which the game loaded itself
	Entity other; // what entered, left or touched it, null if there is none
	std::vector<EndpointNamedValue> values;

	// nullptr if there is none
	const EndpointValue* Find(std::string_view valueName) const;
	// replaces the value of the name, or adds it
	void Set(std::string_view valueName, EndpointValue value);

	// values of files are often text, so these convert. The fallback if there is no value or it doesn't convert
	bool GetBool(std::string_view valueName, bool fallback = false) const;
	std::int64_t GetInteger(std::string_view valueName, std::int64_t fallback = 0) const;
	double GetNumber(std::string_view valueName, double fallback = 0.0) const;
	std::string GetString(std::string_view valueName, std::string_view fallback = {}) const;
};

// an endpoint which a loaded file offers
struct EndpointDeclaration
{
	std::string name;
	EndpointKind kind = EndpointKind::Custom;
	std::string source; // name of the entity or of the document
	size_t count = 1;
};

// ends what it was returned for when it is destroyed, also after the hub
class EventSubscription
{
public:
	EventSubscription() = default;
	explicit EventSubscription(std::function<void()> end) : m_end(std::move(end)) {}
	EventSubscription(const EventSubscription&) = delete;
	EventSubscription& operator=(const EventSubscription&) = delete;
	EventSubscription(EventSubscription&& other) noexcept;
	EventSubscription& operator=(EventSubscription&& other) noexcept;
	~EventSubscription();

public:
	void Reset();
	bool IsActive() const { return static_cast<bool>(m_end); }

private:
	std::function<void()> m_end;
};

class EventHub
{
public:
	using Callback = std::function<void(const EndpointEvent& event)>;
	// appends what it offers now
	using Source = std::function<void(std::vector<EndpointDeclaration>& declarations)>;

public:
	EventHub();
	~EventHub();
	EventHub(const EventHub&) = delete;
	EventHub& operator=(const EventHub&) = delete;

public:
	// "cellar/door" is one name, "cellar/*" everything below "cellar", "*" everything
	[[nodiscard]] EventSubscription Listen(std::string_view name, Callback callback);

	// calls the listeners of the name in the order in which they started to listen. They may listen, stop listening, emit,
	// destroy entities and load scenes. One which starts now gets the next event, one which stopped gets none.
	// An exception passes through, the listeners after it don't get this event
	void Emit(const EndpointEvent& event);

public: // what files offer
	// asked whenever the endpoints are, so that nothing has to be told about changes
	[[nodiscard]] EventSubscription AddSource(Source source);

	// sorted by name, kind and source. Equal ones are counted
	std::vector<EndpointDeclaration> GetEndpoints() const;
	// listened names and patterns for which no file declares an endpoint, sorted
	std::vector<std::string> GetUnmatched() const;

private:
	struct State;
	std::shared_ptr<State> m_state; // subscriptions only hold it weakly
};
