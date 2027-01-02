#include "EventHub.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <map>

namespace
{
	struct Listener
	{
		std::uint64_t id = 0; // grows, so it is the order of listening
		bool isActive = true;
		EventHub::Callback callback;
	};

	using Listeners = std::map<std::string, std::vector<std::shared_ptr<Listener>>, std::less<>>;

	template<class T>
	std::optional<T> Parse(const std::string& text)
	{
		T result{};
		const char* end = text.data() + text.size();
		const std::from_chars_result parsed = std::from_chars(text.data(), end, result);

		return parsed.ec == std::errc{} && parsed.ptr == end ? std::optional<T>(result) : std::nullopt;
	}
}

struct EventHub::State
{
	Listeners names;
	Listeners prefixes; // of patterns, without the '*'
	std::map<std::uint64_t, std::shared_ptr<Source>> sources;
	std::uint64_t nextId = 0;
};

const EndpointValue* EndpointEvent::Find(std::string_view valueName) const
{
	const auto found = std::ranges::find(values, valueName, &EndpointNamedValue::name);

	return found == values.end() ? nullptr : &found->value;
}

void EndpointEvent::Set(std::string_view valueName, EndpointValue value)
{
	const auto found = std::ranges::find(values, valueName, &EndpointNamedValue::name);

	if (found == values.end())
		values.push_back({ std::string(valueName), std::move(value) });
	else
		found->value = std::move(value);
}

bool EndpointEvent::GetBool(std::string_view valueName, bool fallback) const
{
	const EndpointValue* value = Find(valueName);

	if (value == nullptr)
		return fallback;

	if (const std::string* text = std::get_if<std::string>(value))
		return *text == "true" || *text == "1" ? true : (*text == "false" || *text == "0" ? false : fallback);

	return std::visit([fallback](const auto& held)
		{
			if constexpr (std::is_arithmetic_v<std::remove_cvref_t<decltype(held)>>)
				return held != 0;
			else
				return fallback;
		}, *value);
}

std::int64_t EndpointEvent::GetInteger(std::string_view valueName, std::int64_t fallback) const
{
	const EndpointValue* value = Find(valueName);

	if (value == nullptr)
		return fallback;

	if (const std::string* text = std::get_if<std::string>(value))
		return Parse<std::int64_t>(*text).value_or(fallback);

	if (const double* number = std::get_if<double>(value))
		// fractions are cut off, what doesn't fit is no integer
		return std::fabs(*number) < 9.2e18 ? static_cast<std::int64_t>(*number) : fallback;

	if (const std::int64_t* integer = std::get_if<std::int64_t>(value))
		return *integer;

	return std::get<bool>(*value) ? 1 : 0;
}

double EndpointEvent::GetNumber(std::string_view valueName, double fallback) const
{
	const EndpointValue* value = Find(valueName);

	if (value == nullptr)
		return fallback;

	if (const std::string* text = std::get_if<std::string>(value))
		return Parse<double>(*text).value_or(fallback);

	if (const double* number = std::get_if<double>(value))
		return *number;

	if (const std::int64_t* integer = std::get_if<std::int64_t>(value))
		return static_cast<double>(*integer);

	return std::get<bool>(*value) ? 1.0 : 0.0;
}

std::string EndpointEvent::GetString(std::string_view valueName, std::string_view fallback) const
{
	const EndpointValue* value = Find(valueName);

	if (value == nullptr)
		return std::string(fallback);

	return std::visit([](const auto& held)
		{
			if constexpr (std::is_same_v<std::remove_cvref_t<decltype(held)>, std::string>)
				return held;
			else
				return std::format("{}", held);
		}, *value);
}

EventSubscription::EventSubscription(EventSubscription&& other) noexcept
	:
	m_end(std::exchange(other.m_end, nullptr))
{

}

EventSubscription& EventSubscription::operator=(EventSubscription&& other) noexcept
{
	if (this != &other)
	{
		Reset();
		m_end = std::exchange(other.m_end, nullptr);
	}

	return *this;
}

EventSubscription::~EventSubscription()
{
	Reset();
}

void EventSubscription::Reset()
{
	// taken out first, what is released may reset this again
	if (const std::function<void()> end = std::exchange(m_end, nullptr))
		end();
}

EventHub::EventHub()
	:
	m_state(std::make_shared<State>())
{

}

EventHub::~EventHub() = default;

EventSubscription EventHub::Listen(std::string_view name, Callback callback)
{
	THROW_INTERNAL_ERROR_IF("Listening needs a name and a callback", name.empty() || !callback);

	const bool isPattern = name == "*" || name.ends_with("/*");
	const std::string key(isPattern ? name.substr(0, name.size() - 1) : name);

	auto listener = std::make_shared<Listener>();
	listener->id = m_state->nextId++;
	listener->callback = std::move(callback);

	(isPattern ? m_state->prefixes : m_state->names)[key].push_back(listener);

	return EventSubscription([weakState = std::weak_ptr<State>(m_state), weakListener = std::weak_ptr<Listener>(listener), key, isPattern]()
		{
			const std::shared_ptr<State> state = weakState.lock();
			// held until it is out of the list, releasing the callback may end other subscriptions
			const std::shared_ptr<Listener> ended = weakListener.lock();

			if (!state || !ended)
				return;

			ended->isActive = false;

			Listeners& listeners = isPattern ? state->prefixes : state->names;

			if (const auto found = listeners.find(key); found != listeners.end())
			{
				std::erase(found->second, ended);

				if (found->second.empty())
					listeners.erase(found);
			}
		});
}

void EventHub::Emit(const EndpointEvent& event)
{
	// a copy, since listeners change the lists and may change the event which they were given
	std::vector<std::shared_ptr<Listener>> called;

	const auto add = [&called](const Listeners& listeners, std::string_view key)
		{
			if (const auto found = listeners.find(key); found != listeners.end())
				called.insert(called.end(), found->second.begin(), found->second.end());
		};

	const std::string_view name = event.name;

	add(m_state->names, name);
	add(m_state->prefixes, {});

	for (size_t slash = name.find('/'); slash != std::string_view::npos && slash + 1 < name.size(); slash = name.find('/', slash + 1))
		add(m_state->prefixes, name.substr(0, slash + 1));

	if (called.empty())
		return;

	std::ranges::sort(called, {}, [](const std::shared_ptr<Listener>& listener) { return listener->id; });

	const EndpointEvent copy = event;

	for (const std::shared_ptr<Listener>& listener : called)
		if (listener->isActive)
			listener->callback(copy);
}

EventSubscription EventHub::AddSource(Source source)
{
	THROW_INTERNAL_ERROR_IF("A source of endpoints needs a function", !source);

	const std::uint64_t id = m_state->nextId++;
	m_state->sources.emplace(id, std::make_shared<Source>(std::move(source)));

	return EventSubscription([weakState = std::weak_ptr<State>(m_state), id]()
		{
			if (const std::shared_ptr<State> state = weakState.lock())
				state->sources.erase(id);
		});
}

std::vector<EndpointDeclaration> EventHub::GetEndpoints() const
{
	std::vector<EndpointDeclaration> all;

	for (const auto& [id, source] : m_state->sources)
		(*source)(all);

	const auto key = [](const EndpointDeclaration& declaration) { return std::tie(declaration.name, declaration.kind, declaration.source); };

	std::ranges::sort(all, [&key](const EndpointDeclaration& a, const EndpointDeclaration& b) { return key(a) < key(b); });

	std::vector<EndpointDeclaration> result;

	for (EndpointDeclaration& declaration : all)
	{
		if (!result.empty() && key(result.back()) == key(declaration))
			result.back().count += declaration.count;
		else
			result.push_back(std::move(declaration));
	}

	return result;
}

std::vector<std::string> EventHub::GetUnmatched() const
{
	const std::vector<EndpointDeclaration> endpoints = GetEndpoints();
	std::vector<std::string> result;

	for (const auto& [name, listeners] : m_state->names)
		if (std::ranges::find(endpoints, name, &EndpointDeclaration::name) == endpoints.end())
			result.push_back(name);

	for (const auto& [prefix, listeners] : m_state->prefixes)
		if (std::ranges::none_of(endpoints, [&prefix](const EndpointDeclaration& endpoint) { return endpoint.name.starts_with(prefix); }))
			result.push_back(prefix + '*');

	std::ranges::sort(result);

	return result;
}
