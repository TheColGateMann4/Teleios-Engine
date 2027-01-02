#include "RmlUiInternal.h"
#include "Macros/ErrorMacros.h"

#include <RmlUi/Core/DataModelHandle.h>

#include <algorithm>

namespace
{
	void ToVariant(const UiValue& value, Rml::Variant& variant)
	{
		std::visit([&variant](const auto& content) { variant = content; }, value);
	}

	// keeps the type of 'value' where the variant can be read as it
	void FromVariant(const Rml::Variant& variant, UiValue& value)
	{
		std::visit([&variant](auto& content) { variant.GetInto(content); }, value);
	}

	UiValue ToValue(const Rml::Variant& variant)
	{
		const Rml::Variant::Type type = variant.GetType();

		if (type == Rml::Variant::BOOL)
			return variant.Get<bool>();

		if (type == Rml::Variant::INT || type == Rml::Variant::INT64 || type == Rml::Variant::UINT || type == Rml::Variant::UINT64)
			return static_cast<std::int64_t>(variant.Get<std::int64_t>());

		if (type == Rml::Variant::FLOAT || type == Rml::Variant::DOUBLE)
			return variant.Get<double>();

		return variant.Get<Rml::String>();
	}

	class CellDefinition : public Rml::VariableDefinition
	{
	public:
		CellDefinition() : VariableDefinition(Rml::DataVariableType::Scalar) {}

		virtual bool Get(void* ptr, Rml::Variant& variant) override
		{
			ToVariant(*static_cast<UiValue*>(ptr), variant);
			return true;
		}

		virtual bool Set(void* ptr, const Rml::Variant& variant) override
		{
			FromVariant(variant, *static_cast<UiValue*>(ptr));
			return true;
		}
	};

	CellDefinition s_cellDefinition;

	struct List;

	struct Row
	{
		const List* list = nullptr;
		std::vector<UiValue> cells;
	};

	class RowDefinition : public Rml::VariableDefinition
	{
	public:
		RowDefinition() : VariableDefinition(Rml::DataVariableType::Struct) {}

		virtual Rml::DataVariable Child(void* ptr, const Rml::DataAddressEntry& address) override;
	};

	RowDefinition s_rowDefinition;

	struct List
	{
		std::vector<std::string> columns;
		std::vector<Row> rows;
	};

	Rml::DataVariable RowDefinition::Child(void* ptr, const Rml::DataAddressEntry& address)
	{
		Row& row = *static_cast<Row*>(ptr);
		const std::vector<std::string>& columns = row.list->columns;
		const auto column = std::find(columns.begin(), columns.end(), address.name);

		if (column == columns.end())
		{
			Rml::Log::Message(Rml::Log::LT_WARNING, "A data list has no column '%s'", address.name.c_str());
			return {};
		}

		return Rml::DataVariable(&s_cellDefinition, &row.cells[static_cast<size_t>(column - columns.begin())]);
	}

	class ListDefinition : public Rml::VariableDefinition
	{
	public:
		ListDefinition() : VariableDefinition(Rml::DataVariableType::Array) {}

		virtual int Size(void* ptr) override
		{
			return static_cast<int>(static_cast<List*>(ptr)->rows.size());
		}

		virtual Rml::DataVariable Child(void* ptr, const Rml::DataAddressEntry& address) override
		{
			List& list = *static_cast<List*>(ptr);

			if (address.index < 0 || address.index >= static_cast<int>(list.rows.size()))
				return address.name == "size" ? Rml::MakeLiteralIntVariable(static_cast<int>(list.rows.size())) : Rml::DataVariable();

			return Rml::DataVariable(&s_rowDefinition, &list.rows[static_cast<size_t>(address.index)]);
		}
	};

	ListDefinition s_listDefinition;

	struct Model
	{
		Rml::DataModelConstructor constructor;
		Rml::DataModelHandle handle;
		// nodes of maps stay where they are, the library holds pointers to them
		std::map<std::string, UiValue, std::less<>> values;
		std::map<std::string, List, std::less<>> lists;

		List& GetList(std::string_view name)
		{
			const auto list = lists.find(name);

			THROW_INTERNAL_ERROR_IF("The data model has no list of this name", list == lists.end());

			return list->second;
		}

		// false once the system is gone
		bool isAttached = true;

		void Dirty(std::string_view name)
		{
			handle.DirtyVariable(Rml::String(name));
		}
	};

	Model& GetModel(const std::shared_ptr<void>& model)
	{
		THROW_OBJECT_STATE_ERROR_IF("The data model is empty", model == nullptr);

		THROW_OBJECT_STATE_ERROR_IF("The system of the data model is gone", !static_cast<Model*>(model.get())->isAttached);

		return *static_cast<Model*>(model.get());
	}
}

void UiRml::DetachDataModel(void* model)
{
	static_cast<Model*>(model)->isAttached = false;
}

UiDataModel UiSystem::CreateDataModel(const std::string& name)
{
	m_impl->EnsureContext();

	const UiRml::ActiveSystem active(m_impl.get());

	auto model = std::make_shared<Model>();
	model->constructor = m_impl->context->CreateDataModel(name);

	THROW_INTERNAL_ERROR_IF("A data model of this name exists already", !model->constructor);

	model->handle = model->constructor.GetModelHandle();

	// the context keeps pointers into the model
	m_impl->dataModels.push_back(model);

	return UiDataModel(std::move(model));
}

void UiDataModel::Set(std::string_view name, UiValue value)
{
	Model& model = GetModel(m_model);
	const auto existing = model.values.find(name);

	if (existing != model.values.end())
	{
		if (existing->second == value)
			return;

		existing->second = std::move(value);
		model.Dirty(name);
		return;
	}

	const auto [entry, isNew] = model.values.emplace(std::string(name), std::move(value));
	UiValue* stored = &entry->second;

	model.constructor.BindFunc(entry->first,
		[stored](Rml::Variant& variant) { ToVariant(*stored, variant); },
		[stored](const Rml::Variant& variant) { FromVariant(variant, *stored); });
}

UiValue UiDataModel::Get(std::string_view name) const
{
	const Model& model = GetModel(m_model);
	const auto value = model.values.find(name);

	THROW_INTERNAL_ERROR_IF("The data model has no value of this name", value == model.values.end());

	return value->second;
}

void UiDataModel::CreateList(std::string_view name, std::initializer_list<std::string_view> columns)
{
	Model& model = GetModel(m_model);
	const auto [entry, isNew] = model.lists.try_emplace(std::string(name));

	THROW_INTERNAL_ERROR_IF("The data model has a list of this name already", !isNew);

	entry->second.columns.assign(columns.begin(), columns.end());
	model.constructor.BindCustomDataVariable(entry->first, Rml::DataVariable(&s_listDefinition, &entry->second));
}

void UiDataModel::AddListColumn(std::string_view name, std::string_view column)
{
	Model& model = GetModel(m_model);
	List& list = model.GetList(name);

	if (std::find(list.columns.begin(), list.columns.end(), column) != list.columns.end())
		return;

	list.columns.emplace_back(column);

	for (Row& row : list.rows)
		row.cells.emplace_back(std::string());

	model.Dirty(name);
}

void UiDataModel::SetListSize(std::string_view name, size_t rows)
{
	Model& model = GetModel(m_model);
	List& list = model.GetList(name);

	if (list.rows.size() == rows)
		return;

	list.rows.resize(rows, Row{ &list, std::vector<UiValue>(list.columns.size(), std::string()) });
	model.Dirty(name);
}

size_t UiDataModel::GetListSize(std::string_view name) const
{
	return GetModel(m_model).GetList(name).rows.size();
}

void UiDataModel::SetCell(std::string_view name, size_t row, std::string_view column, UiValue value)
{
	Model& model = GetModel(m_model);
	List& list = model.GetList(name);
	const auto found = std::find(list.columns.begin(), list.columns.end(), column);

	THROW_INTERNAL_ERROR_IF("Wrong row or column of a data list", row >= list.rows.size() || found == list.columns.end());

	UiValue& cell = list.rows[row].cells[static_cast<size_t>(found - list.columns.begin())];

	if (cell == value)
		return;

	cell = std::move(value);
	model.Dirty(name);
}

UiValue UiDataModel::GetCell(std::string_view name, size_t row, std::string_view column) const
{
	List& list = GetModel(m_model).GetList(name);
	const auto found = std::find(list.columns.begin(), list.columns.end(), column);

	THROW_INTERNAL_ERROR_IF("Wrong row or column of a data list", row >= list.rows.size() || found == list.columns.end());

	return list.rows[row].cells[static_cast<size_t>(found - list.columns.begin())];
}

void UiDataModel::AddRow(std::string_view name, std::span<const UiValue> cells)
{
	Model& model = GetModel(m_model);
	List& list = model.GetList(name);

	THROW_INTERNAL_ERROR_IF("A row needs a cell for each column", cells.size() != list.columns.size());

	list.rows.push_back({ &list, std::vector<UiValue>(cells.begin(), cells.end()) });
	model.Dirty(name);
}

void UiDataModel::AddRow(std::string_view name, std::initializer_list<UiValue> cells)
{
	AddRow(name, std::span<const UiValue>(cells.begin(), cells.size()));
}

void UiDataModel::RemoveRow(std::string_view name, size_t row)
{
	Model& model = GetModel(m_model);
	List& list = model.GetList(name);

	THROW_INTERNAL_ERROR_IF("Wrong row of a data list", row >= list.rows.size());

	list.rows.erase(list.rows.begin() + static_cast<ptrdiff_t>(row));
	model.Dirty(name);
}

void UiDataModel::SetCommand(std::string_view name, std::function<void(std::span<const UiValue> arguments)> command)
{
	Model& model = GetModel(m_model);

	model.constructor.BindEventCallback(Rml::String(name), [command = std::move(command)](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments)
		{
			std::vector<UiValue> values;

			for (const Rml::Variant& argument : arguments)
				values.push_back(ToValue(argument));

			const UiRml::CodeScope code(UiRml::GetActiveSystem());

			// the library has no way to hand an exception on
			try
			{
				command(values);
			}
			catch (...)
			{
				UiRml::StoreException();
			}
		});
}
