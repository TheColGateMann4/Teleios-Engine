#pragma once
#include "UiDataModel.h"
#include "UiSource.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class UiSystem;

struct UiPreviewValue
{
	std::string name;
	UiValue value;
};

struct UiPreviewList
{
	std::string name;
	std::vector<std::string> columns;
	std::vector<std::vector<UiValue>> rows; // a cell for each column
};

// what a document reads of one data model
struct UiPreviewModelInfo
{
	std::string name;
	std::vector<UiPreviewValue> values;
	std::vector<UiPreviewList> lists;
	std::vector<std::string> commands;
};

// the data models of a document without its game: made from what the source uses, with sample values which can be
// changed. One for each UiSystem, and it has to be updated before a document loads. Names are only ever added.
// Not made, and shown empty by the library: lists inside of rows and lists of plain values
class UiPreviewModel
{
public:
	using CommandHandler = std::function<void(const std::string& model, const std::string& command, std::span<const UiValue> arguments)>;

	static constexpr size_t sampleRows = 3;

public:
	UiPreviewModel();

public:
	// what the source uses, with sample values guessed from how they are used
	static std::vector<UiPreviewModelInfo> Read(const UiSource& source);

	// makes what is missing. Values which are there keep what they were set to
	void Update(UiSystem& ui, const UiSource& source);

	// with the values which are set now, also those which the document changed
	std::vector<UiPreviewModelInfo> GetModels() const;

	// false if there is none of that name
	bool SetValue(std::string_view model, std::string_view name, UiValue value);
	bool SetListSize(std::string_view model, std::string_view list, size_t rows);
	bool SetCell(std::string_view model, std::string_view list, size_t row, std::string_view column, UiValue value);

	// told when the document calls a command
	void SetCommandHandler(CommandHandler handler);

private:
	struct Model
	{
		UiPreviewModelInfo info;
		UiDataModel data;
	};

	struct State
	{
		std::vector<Model> models;
		CommandHandler handler;
	};

	Model* Find(std::string_view name) const;

private:
	std::shared_ptr<State> m_state; // commands of the library point to it
};
