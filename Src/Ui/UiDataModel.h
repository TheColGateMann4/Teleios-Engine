#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// values of the game which documents show: <div data-model="hud">{{health}}</div>. Create the model and set every
// value, list and command before the document which binds it is loaded

using UiValue = std::variant<bool, std::int64_t, double, std::string>;

class UiDataModel
{
public:
	UiDataModel() = default;

public:
	bool IsValid() const { return m_model != nullptr; }

	// a named value. Documents which change it, through data-value or data-checked, change what Get returns.
	// Costs nothing if the value is the same
	void Set(std::string_view name, UiValue value);
	UiValue Get(std::string_view name) const;

	void SetBool(std::string_view name, bool value) { Set(name, UiValue(value)); }
	void SetInteger(std::string_view name, std::int64_t value) { Set(name, UiValue(value)); }
	void SetNumber(std::string_view name, double value) { Set(name, UiValue(value)); }
	void SetString(std::string_view name, std::string_view value) { Set(name, UiValue(std::string(value))); }

	// a list of rows with named columns, shown with data-for="row : name" and {{row.column}}
	void CreateList(std::string_view name, std::initializer_list<std::string_view> columns);
	// a column which is added later, for previews of editors. Nothing if the list has it
	void AddListColumn(std::string_view name, std::string_view column);
	void SetListSize(std::string_view name, size_t rows);
	size_t GetListSize(std::string_view name) const;
	void SetCell(std::string_view name, size_t row, std::string_view column, UiValue value);
	UiValue GetCell(std::string_view name, size_t row, std::string_view column) const;
	void AddRow(std::string_view name, std::span<const UiValue> cells);
	void AddRow(std::string_view name, std::initializer_list<UiValue> cells);
	void RemoveRow(std::string_view name, size_t row);

	// called by data-event-click="name(row.id, 2)" and similar
	void SetCommand(std::string_view name, std::function<void(std::span<const UiValue> arguments)> command);

public:
	// of the implementation
	explicit UiDataModel(std::shared_ptr<void> model) : m_model(std::move(model)) {}

private:
	std::shared_ptr<void> m_model;
};
