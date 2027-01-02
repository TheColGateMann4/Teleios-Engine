#include "UiPreviewModel.h"
#include "UiSystem.h"
#include "UiTextTools.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <map>
#include <optional>

namespace
{
	// how a name is used tells what it is, the stronger one counts
	struct Hint
	{
		UiValue value;
		int strength = 0;
	};

	struct Collected
	{
		struct List
		{
			std::string name;
			std::vector<std::pair<std::string, Hint>> columns;
		};

		std::string name;
		std::vector<std::pair<std::string, Hint>> values;
		std::vector<List> lists;
		std::vector<std::string> commands;
	};

	// the names of the loops around an element
	struct Scope
	{
		std::map<std::string, std::string> rows; // of a list, by the name of the loop. "" for one which isn't made
		std::vector<std::string> ignored;
	};

	// as the library takes names of variables and commands
	bool IsLegalName(std::string_view name)
	{
		const std::string lower = UiText::ToLower(name);

		if (lower.empty() || !UiText::IsLetter(lower[0]) || lower == "it" || lower == "it_index" || lower == "ev" || lower == "true"
			|| lower == "false" || lower == "size" || lower == "literal")
			return false;

		return std::ranges::all_of(lower, [](char c) { return c == '_' || UiText::IsLetter(c) || UiText::IsDigit(c); });
	}

	void Add(std::vector<std::pair<std::string, Hint>>& names, std::string_view name, Hint hint)
	{
		for (auto& [existing, current] : names)
			if (existing == name)
			{
				if (hint.strength > current.strength)
					current = std::move(hint);

				return;
			}

		names.emplace_back(name, std::move(hint));
	}

	struct Token
	{
		enum class Type { Name, Number, Text, Symbol } type;
		std::string text;
	};

	std::vector<Token> Tokenize(std::string_view expression)
	{
		std::vector<Token> result;

		for (size_t i = 0; i < expression.size();)
		{
			const char c = expression[i];
			size_t end = i + 1;

			if (UiText::IsSpace(c))
			{
				i++;
				continue;
			}

			if (c == '\'')
			{
				while (end < expression.size() && (expression[end] != '\'' || expression[end - 1] == '\\'))
					end++;

				result.push_back({ Token::Type::Text, std::string(expression.substr(i + 1, end - i - 1)) });
				end++;
			}
			else if (UiText::IsDigit(c))
			{
				while (end < expression.size() && (UiText::IsDigit(expression[end]) || expression[end] == '.'))
					end++;

				result.push_back({ Token::Type::Number, std::string(expression.substr(i, end - i)) });
			}
			else if (UiText::IsLetter(c) || c == '.')
			{
				// a '.' at the start continues what is in front of an index
				while (end < expression.size() && (UiText::IsLetter(expression[end]) || UiText::IsDigit(expression[end])
					|| expression[end] == '_' || expression[end] == '.'))
					end++;

				result.push_back({ Token::Type::Name, std::string(expression.substr(i, end - i)) });
			}
			else
			{
				const std::string_view two = expression.substr(i, 2);

				if (two == "==" || two == "!=" || two == "<=" || two == ">=" || two == "&&" || two == "||")
					end++;

				result.push_back({ Token::Type::Symbol, std::string(expression.substr(i, end - i)) });
			}

			i = end;
		}

		return result;
	}

	class Reader
	{
	public:
		Reader(Collected& model, const Scope& scope) : m_model(model), m_scope(scope) {}
		Reader(const Reader&) = delete;
		Reader& operator=(const Reader&) = delete;
		Reader(Reader&&) = delete;
		Reader& operator=(Reader&&) = delete;

		// 'fallback' is the hint for a name which nothing else tells about. 'isEvent' for statements of data-event
		void Read(std::string_view expression, const Hint& fallback, bool isEvent = false)
		{
			const std::vector<Token> tokens = Tokenize(expression);

			const auto is = [&tokens](size_t i, std::string_view symbol)
				{
					return i < tokens.size() && tokens[i].type == Token::Type::Symbol && tokens[i].text == symbol;
				};

			for (size_t i = 0; i < tokens.size(); i++)
			{
				if (tokens[i].type != Token::Type::Name || tokens[i].text.starts_with('.'))
					continue;

				const std::string& name = tokens[i].text;
				const bool isStatement = isEvent && (i == 0 || is(i - 1, ";"));

				if (is(i + 1, "("))
				{
					// else a transform
					if (isStatement && IsLegalName(name) && std::ranges::find(m_model.commands, name) == m_model.commands.end())
						m_model.commands.push_back(name);

					continue;
				}

				if (i > 0 && is(i - 1, "|"))
					continue;

				if (isStatement && !is(i + 1, "=") && (i + 1 >= tokens.size() || is(i + 1, ";")))
				{
					if (IsLegalName(name) && std::ranges::find(m_model.commands, name) == m_model.commands.end())
						m_model.commands.push_back(name);

					continue;
				}

				Hint hint = fallback;

				// compared with a literal
				size_t other = tokens.size();

				if (is(i + 1, "==") || is(i + 1, "!=") || is(i + 1, "<") || is(i + 1, ">") || is(i + 1, "<=") || is(i + 1, ">=") || is(i + 1, "="))
					other = i + 2;

				if (other < tokens.size())
				{
					const Token& literal = tokens[other];

					if (literal.type == Token::Type::Text)
						hint = { literal.text, 3 };
					else if (literal.type == Token::Type::Number)
					{
						double number = 0.0;
						std::from_chars(literal.text.data(), literal.text.data() + literal.text.size(), number);

						if (literal.text.find('.') == std::string::npos)
							hint = { static_cast<std::int64_t>(number), 3 };
						else
							hint = { number, 3 };
					}
					else if (literal.text == "true" || literal.text == "false")
						hint = { literal.text == "true", 3 };
				}

				// arithmetic and transforms of numbers
				const bool isCalculated = is(i + 1, "-") || is(i + 1, "*") || is(i + 1, "/") || (i > 0 && (is(i - 1, "-") || is(i - 1, "*")
					|| is(i - 1, "/"))) || (is(i + 1, "|") && i + 2 < tokens.size() && (tokens[i + 2].text == "format" || tokens[i + 2].text == "round"))
					|| (is(i + 1, "+") && i + 2 < tokens.size() && tokens[i + 2].type != Token::Type::Text);

				if (isCalculated && hint.strength < 2)
					hint = { 50.0, 2 };

				// an index, whose column follows it
				std::string column;

				if (is(i + 1, "["))
				{
					size_t close = i + 2;

					for (int depth = 1; close < tokens.size(); close++)
						if (is(close, "["))
							depth++;
						else if (is(close, "]") && --depth == 0)
							break;

					if (close + 1 < tokens.size() && tokens[close + 1].type == Token::Type::Name && tokens[close + 1].text.starts_with('.'))
						column = tokens[close + 1].text.substr(1);
				}

				Use(name, column, std::move(hint));
			}
		}

	private:
		void Use(std::string_view name, std::string_view column, Hint hint)
		{
			const size_t dot = name.find('.');
			const std::string_view root = name.substr(0, dot);

			if (column.empty() && dot != std::string_view::npos)
			{
				column = name.substr(dot + 1);
				column = column.substr(0, column.find('.'));
			}

			if (std::ranges::find(m_scope.ignored, root) != m_scope.ignored.end())
				return;

			if (const auto row = m_scope.rows.find(std::string(root)); row != m_scope.rows.end())
			{
				AddColumn(row->second, column, std::move(hint));
				return;
			}

			for (const Collected::List& list : m_model.lists)
				if (list.name == root)
				{
					AddColumn(list.name, column, std::move(hint));
					return;
				}

			if (IsLegalName(root))
				Add(m_model.values, root, std::move(hint));
		}

		void AddColumn(const std::string& list, std::string_view column, Hint hint)
		{
			// "size" is the length of the list
			if (column.empty() || column == "size")
				return;

			for (Collected::List& candidate : m_model.lists)
				if (candidate.name == list)
					Add(candidate.columns, column, std::move(hint));
		}

	private:
		Collected& m_model;
		const Scope& m_scope;
	};

	void AddLoop(std::string_view expression, Collected& model, Scope& scope)
	{
		const size_t colon = expression.find(':');
		const std::string_view container = UiText::Trim(colon == std::string_view::npos ? expression : expression.substr(colon + 1));

		std::string_view names = colon == std::string_view::npos ? std::string_view() : expression.substr(0, colon);
		const size_t comma = names.find(',');
		std::string row(UiText::Trim(names.substr(0, comma)));
		std::string index(comma == std::string_view::npos ? std::string_view() : UiText::Trim(names.substr(comma + 1)));

		if (row.empty())
			row = "it";

		scope.ignored.push_back(index.empty() ? "it_index" : index);
		std::erase(scope.ignored, row);

		// a list of the model itself
		if (!IsLegalName(container))
		{
			scope.rows[row] = "";
			return;
		}

		scope.rows[row] = std::string(container);

		if (std::ranges::find(model.lists, container, &Collected::List::name) == model.lists.end())
			model.lists.push_back({ std::string(container), {} });
	}

	std::string GetValueOf(const UiSource& source, size_t element, std::string_view name)
	{
		const UiSourceAttribute* attribute = source.FindAttribute(element, name);

		return attribute != nullptr ? attribute->value : std::string();
	}

	// what an attribute with a binding needs
	Hint GetHint(const UiSource& source, size_t element, const std::string& attribute, std::string_view expression)
	{
		const std::string tag = source.GetElements()[element].tag;
		const std::string type = GetValueOf(source, element, "type");
		const bool isName = IsLegalName(UiText::Trim(expression));

		if (attribute == "data-checked")
			return type == "radio" ? Hint{ GetValueOf(source, element, "value"), 4 } : Hint{ true, 4 };

		if (attribute == "data-value")
		{
			if (tag == "input" && (type == "range" || type == "number"))
			{
				double minimum = 0.0;
				double maximum = 100.0;
				const std::string lower = GetValueOf(source, element, "min");
				const std::string upper = GetValueOf(source, element, "max");
				std::from_chars(lower.data(), lower.data() + lower.size(), minimum);
				std::from_chars(upper.data(), upper.data() + upper.size(), maximum);

				return { (minimum + maximum) * 0.5, 4 };
			}

			if (type == "checkbox")
				return { true, 4 };

			if (tag == "select")
				for (const UiSourceChild& child : source.GetElements()[element].children)
					if (child.element != UiSource::none && source.GetElements()[child.element].tag == "option")
						return { GetValueOf(source, child.element, "value"), 4 };

			return { std::string(UiText::Trim(expression)), 1 };
		}

		if (isName && (attribute == "data-if" || attribute == "data-visible"))
			return { true, 2 };

		// shown, so that what is inside can be seen
		if (attribute == "data-if" || attribute == "data-visible")
			return { UiText::Trim(expression).starts_with('!') ? false : true, 1 };

		if (attribute.starts_with("data-class-"))
			return { false, 2 };

		if (attribute.starts_with("data-style-"))
			return attribute.ends_with("color") ? Hint{ std::string("#808080"), 2 } : Hint{ 50.0, 1 };

		if (attribute.starts_with("data-attr"))
			return { std::string(), 1 };

		return {};
	}

	// 'current' is the model of the elements around, by its place since the list grows
	void Visit(const UiSource& source, size_t element, size_t current, Scope scope, std::vector<Collected>& models)
	{
		const UiSourceElement& target = source.GetElements()[element];

		if (const UiSourceAttribute* name = source.FindAttribute(element, "data-model"); name != nullptr && IsLegalName(name->value))
		{
			const auto existing = std::ranges::find(models, name->value, &Collected::name);

			current = static_cast<size_t>(existing - models.begin());

			if (existing == models.end())
				models.push_back({ name->value, {}, {}, {} });

			scope = {};
		}

		if (current != UiSource::none)
		{
			Collected* model = &models[current];

			if (const UiSourceAttribute* loop = source.FindAttribute(element, "data-for"))
				AddLoop(loop->value, *model, scope);

			for (const UiSourceAttribute& attribute : target.attributes)
				if (attribute.name.starts_with("data-alias-"))
				{
					const auto row = scope.rows.find(attribute.value);

					if (row != scope.rows.end())
						scope.rows[attribute.name.substr(11)] = row->second;
					else
						scope.ignored.push_back(attribute.name.substr(11));
				}

			Reader reader(*model, scope);

			for (const UiBinding& binding : source.GetBindings(element))
			{
				if (binding.attribute == "data-for" || binding.attribute.starts_with("data-alias-"))
					continue;

				if (binding.attribute.empty())
					reader.Read(binding.expression, {});
				else
					reader.Read(binding.expression, GetHint(source, element, binding.attribute, binding.expression),
						binding.attribute.starts_with("data-event-"));
			}
		}

		for (const UiSourceChild& child : target.children)
			if (child.element != UiSource::none)
				Visit(source, child.element, current, scope, models);
	}

	UiValue GetSample(const Hint& hint, const std::string& name)
	{
		// nothing but text shows it, so it shows what it is
		return hint.strength > 0 ? hint.value : UiValue(name);
	}
}

UiPreviewModel::UiPreviewModel()
	:
	m_state(std::make_shared<State>())
{

}

std::vector<UiPreviewModelInfo> UiPreviewModel::Read(const UiSource& source)
{
	std::vector<Collected> models;

	// deeper files are damaged ones, and the walk would not end well
	constexpr size_t maxDepth = 500;

	for (size_t i = 0; i < source.GetElements().size(); i++)
	{
		size_t depth = 0;

		for (size_t parent = source.GetElements()[i].parent; parent != UiSource::none; parent = source.GetElements()[parent].parent)
			if (++depth > maxDepth)
				return {};
	}

	if (!source.GetElements().empty())
		Visit(source, 0, UiSource::none, {}, models);

	std::vector<UiPreviewModelInfo> result;

	for (const Collected& model : models)
	{
		UiPreviewModelInfo info{ model.name, {}, {}, model.commands };

		for (const auto& [name, hint] : model.values)
			if (std::ranges::find(model.lists, name, &Collected::List::name) == model.lists.end())
				info.values.push_back({ name, GetSample(hint, name) });

		for (const Collected::List& list : model.lists)
		{
			UiPreviewList preview{ list.name, {}, std::vector<std::vector<UiValue>>(sampleRows) };

			for (const auto& [column, hint] : list.columns)
			{
				preview.columns.push_back(column);

				for (size_t row = 0; row < sampleRows; row++)
					preview.rows[row].push_back(GetSample(hint, std::format("{} {}", column, row + 1)));
			}

			info.lists.push_back(std::move(preview));
		}

		result.push_back(std::move(info));
	}

	return result;
}

UiPreviewModel::Model* UiPreviewModel::Find(std::string_view name) const
{
	for (Model& model : m_state->models)
		if (model.info.name == name)
			return &model;

	return nullptr;
}

void UiPreviewModel::Update(UiSystem& ui, const UiSource& source)
{
	for (const UiPreviewModelInfo& wanted : Read(source))
	{
		Model* model = Find(wanted.name);

		if (model == nullptr)
		{
			UiDataModel data = ui.CreateDataModel(wanted.name);
			m_state->models.push_back({ { wanted.name, {}, {}, {} }, std::move(data) });
			model = &m_state->models.back();
		}

		const auto hasValue = [model](const std::string& name) { return std::ranges::find(model->info.values, name, &UiPreviewValue::name) != model->info.values.end(); };
		const auto findList = [model](const std::string& name) { return std::ranges::find(model->info.lists, name, &UiPreviewList::name); };

		for (const UiPreviewList& list : wanted.lists)
		{
			// the library can't take a name back, the value stays
			if (hasValue(list.name))
				continue;

			if (findList(list.name) == model->info.lists.end())
			{
				model->data.CreateList(list.name, {});
				model->data.SetListSize(list.name, list.rows.size());
				model->info.lists.push_back({ list.name, {}, std::vector<std::vector<UiValue>>(list.rows.size()) });
			}

			UiPreviewList& made = *findList(list.name);

			for (size_t column = 0; column < list.columns.size(); column++)
			{
				if (std::ranges::find(made.columns, list.columns[column]) != made.columns.end())
					continue;

				made.columns.push_back(list.columns[column]);
				model->data.AddListColumn(list.name, list.columns[column]);

				for (size_t row = 0; row < made.rows.size(); row++)
				{
					const UiValue value = list.rows[std::min(row, list.rows.size() - 1)][column];
					made.rows[row].push_back(value);
					model->data.SetCell(list.name, row, list.columns[column], value);
				}
			}
		}

		for (const UiPreviewValue& value : wanted.values)
			if (!hasValue(value.name) && findList(value.name) == model->info.lists.end())
			{
				model->data.Set(value.name, value.value);
				model->info.values.push_back(value);
			}

		for (const std::string& command : wanted.commands)
			if (std::ranges::find(model->info.commands, command) == model->info.commands.end())
			{
				// weak, the model is held by the state itself
				model->data.SetCommand(command, [state = std::weak_ptr<State>(m_state), name = wanted.name, command](std::span<const UiValue> arguments)
					{
						if (const std::shared_ptr<State> locked = state.lock(); locked && locked->handler)
							locked->handler(name, command, arguments);
					});
				model->info.commands.push_back(command);
			}
	}
}

std::vector<UiPreviewModelInfo> UiPreviewModel::GetModels() const
{
	std::vector<UiPreviewModelInfo> result;

	for (const Model& model : m_state->models)
	{
		UiPreviewModelInfo info = model.info;

		for (UiPreviewValue& value : info.values)
			value.value = model.data.Get(value.name);

		result.push_back(std::move(info));
	}

	return result;
}

bool UiPreviewModel::SetValue(std::string_view model, std::string_view name, UiValue value)
{
	Model* target = Find(model);

	if (target == nullptr || std::ranges::find(target->info.values, name, &UiPreviewValue::name) == target->info.values.end())
		return false;

	target->data.Set(name, std::move(value));

	return true;
}

bool UiPreviewModel::SetListSize(std::string_view model, std::string_view list, size_t rows)
{
	Model* target = Find(model);

	if (target == nullptr)
		return false;

	const auto made = std::ranges::find(target->info.lists, list, &UiPreviewList::name);

	if (made == target->info.lists.end())
		return false;

	const size_t before = made->rows.size();
	made->rows.resize(rows);
	target->data.SetListSize(list, rows);

	for (size_t row = before; row < rows; row++)
		for (const std::string& column : made->columns)
		{
			made->rows[row].push_back(std::format("{} {}", column, row + 1));

			// of the type of the rows before
			if (before > 0)
				made->rows[row].back() = made->rows[0][made->rows[row].size() - 1];

			target->data.SetCell(list, row, column, made->rows[row].back());
		}

	return true;
}

bool UiPreviewModel::SetCell(std::string_view model, std::string_view list, size_t row, std::string_view column, UiValue value)
{
	Model* target = Find(model);

	if (target == nullptr)
		return false;

	const auto made = std::ranges::find(target->info.lists, list, &UiPreviewList::name);

	if (made == target->info.lists.end() || row >= made->rows.size())
		return false;

	const auto found = std::ranges::find(made->columns, column);

	if (found == made->columns.end())
		return false;

	made->rows[row][static_cast<size_t>(found - made->columns.begin())] = value;
	target->data.SetCell(list, row, column, std::move(value));

	return true;
}

void UiPreviewModel::SetCommandHandler(CommandHandler handler)
{
	m_state->handler = std::move(handler);
}
