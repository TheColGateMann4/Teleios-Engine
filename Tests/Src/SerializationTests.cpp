// descriptions of types, and saving and loading objects through them
#include "Error/ErrorHandler.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Serialization/TypeDescription.h"

#include <doctest/doctest.h>

#include <chrono>
#include <limits>
#include <random>

namespace SerializationTest
{
	enum class Color : std::int8_t
	{
		Red = -1,
		Green = 5,
		Blue = 6
	};

	void Describe(EnumBuilder<Color>& type)
	{
		type.SetName("Color");
		type.Value("Red", Color::Red);
		type.Value("Green", Color::Green);
		type.Value("Blue", Color::Blue);
		type.OldName("Azure", Color::Blue);
	}

	struct Base
	{
		int inherited = 1;
	};

	struct Part
	{
		std::string name;
		float weight = 1.0f;

		bool operator==(const Part&) const = default;
	};

	void Describe(TypeBuilder<Part>& type)
	{
		type.SetName("Part");
		type.Field("name", &Part::name);
		type.Field("weight", &Part::weight).SetLimits(0.0, 100.0);
	}

	struct Everything : public Base
	{
		bool flag = false;
		std::int8_t int8 = 0;
		std::uint8_t uint8 = 0;
		std::int16_t int16 = 0;
		std::uint16_t uint16 = 0;
		std::int32_t int32 = 0;
		std::uint32_t uint32 = 0;
		std::int64_t int64 = 0;
		std::uint64_t uint64 = 0;
		float number = 0.0f;
		double precise = 0.0;
		DirectX::XMFLOAT2 float2 = {};
		DirectX::XMFLOAT3 float3 = {};
		DirectX::XMFLOAT4 float4 = {};
		DirectX::XMFLOAT4X4 matrix = {};
		std::string text;
		Color color = Color::Red;
		Entity entity;
		Part part;
		std::vector<Part> parts;
		std::vector<std::vector<std::uint8_t>> nested;
		std::array<int, 3> fixed = {};
		std::optional<DirectX::XMFLOAT3> empty;
		std::optional<DirectX::XMFLOAT3> filled;
	};

	void Describe(TypeBuilder<Everything>& type)
	{
		type.SetName("Everything");
		type.Field("inherited", &Everything::inherited);
		type.Field("flag", &Everything::flag);
		type.Field("int8", &Everything::int8);
		type.Field("uint8", &Everything::uint8);
		type.Field("int16", &Everything::int16);
		type.Field("uint16", &Everything::uint16);
		type.Field("int32", &Everything::int32);
		type.Field("uint32", &Everything::uint32);
		type.Field("int64", &Everything::int64);
		type.Field("uint64", &Everything::uint64);
		type.Field("number", &Everything::number);
		type.Field("precise", &Everything::precise);
		type.Field("float2", &Everything::float2);
		type.Field("float3", &Everything::float3);
		type.Field("float4", &Everything::float4);
		type.Field("matrix", &Everything::matrix);
		type.Field("text", &Everything::text);
		type.Field("color", &Everything::color);
		type.Field("entity", &Everything::entity);
		type.Field("part", &Everything::part);
		type.Field("parts", &Everything::parts);
		type.Field("nested", &Everything::nested);
		type.Field("fixed", &Everything::fixed);
		type.Field("empty", &Everything::empty);
		type.Field("filled", &Everything::filled);
	}

	Everything CreateEverything()
	{
		Everything object;
		object.inherited = 77;
		object.flag = true;
		object.int8 = -128;
		object.uint8 = 255;
		object.int16 = -32768;
		object.uint16 = 65535;
		object.int32 = std::numeric_limits<std::int32_t>::min();
		object.uint32 = std::numeric_limits<std::uint32_t>::max();
		object.int64 = std::numeric_limits<std::int64_t>::min();
		object.uint64 = std::numeric_limits<std::uint64_t>::max();
		object.number = std::numeric_limits<float>::infinity();
		object.precise = 0.1;
		object.float2 = { 1.0f, 2.0f };
		object.float3 = { 3.0f, 4.0f, 5.0f };
		object.float4 = { 6.0f, 7.0f, 8.0f, 9.0f };
		DirectX::XMStoreFloat4x4(&object.matrix, DirectX::XMMatrixTranslation(1.0f, 2.0f, 3.0f));
		object.text = std::string("text with a \0 in it", 19);
		object.color = Color::Green;
		object.entity = Entity(12);
		object.part = { "single", 2.5f };
		object.parts = { { "first", 1.5f }, { "second", 100.0f } };
		object.nested = { { 1, 2, 3 }, {}, { 4 } };
		object.fixed = { { 10, 20, 30 } };
		object.filled = { 1.0f, 1.0f, 2.0f };

		return object;
	}

	// two versions of a type, as before and after a change of the game
	struct OldDoor
	{
		int width = 0;
		float angle = 0.0f;
		std::string removed = "removed";
		std::string changed = "text";
		std::uint16_t count = 0;
		Color color = Color::Red;
		std::vector<int> list;
		std::array<int, 3> shrunk = { { 1, 2, 3 } };
	};

	void Describe(TypeBuilder<OldDoor>& type)
	{
		type.SetName("Door");
		type.Field("width", &OldDoor::width);
		type.Field("angle", &OldDoor::angle);
		type.Field("removed", &OldDoor::removed);
		type.Field("changed", &OldDoor::changed);
		type.Field("count", &OldDoor::count);
		type.Field("color", &OldDoor::color);
		type.Field("list", &OldDoor::list);
		type.Field("shrunk", &OldDoor::shrunk);
	}

	enum class NewColor
	{
		Blue,
		Green
	};

	void Describe(EnumBuilder<NewColor>& type)
	{
		type.SetName("Color");
		type.Value("Blue", NewColor::Blue);
		type.Value("Green", NewColor::Green);
	}

	struct NewDoor
	{
		std::vector<float> list;
		NewColor color = NewColor::Blue;
		float added = 9.0f;
		float openAngle = 0.0f;
		std::int64_t count = 0;
		float width = 0.0f;
		DirectX::XMFLOAT3 changed = { 1.0f, 2.0f, 3.0f };
		std::array<int, 2> shrunk = { { 8, 9 } };
	};

	void Describe(TypeBuilder<NewDoor>& type)
	{
		type.SetName("Door");
		type.Field("list", &NewDoor::list);
		type.Field("color", &NewDoor::color);
		type.Field("added", &NewDoor::added);
		type.Field("openAngle", &NewDoor::openAngle).SetLimits(0.0, 3.14).AddOldName("angle");
		type.Field("count", &NewDoor::count);
		type.Field("width", &NewDoor::width);
		type.Field("changed", &NewDoor::changed);
		type.Field("shrunk", &NewDoor::shrunk);
	}

	struct Numbers
	{
		double a = 0.0;
		double b = 0.0;
		double c = 0.0;
		double d = 0.0;
	};

	void Describe(TypeBuilder<Numbers>& type)
	{
		type.SetName("Numbers");
		type.Field("a", &Numbers::a);
		type.Field("b", &Numbers::b);
		type.Field("c", &Numbers::c);
		type.Field("d", &Numbers::d);
	}

	struct SmallNumbers
	{
		std::uint8_t a = 42;
		int b = 42;
		float c = 42.0f;
		std::uint64_t d = 42;
	};

	void Describe(TypeBuilder<SmallNumbers>& type)
	{
		type.SetName("Numbers");
		type.Field("a", &SmallNumbers::a);
		type.Field("b", &SmallNumbers::b);
		type.Field("c", &SmallNumbers::c).SetMinimum(0.0);
		type.Field("d", &SmallNumbers::d);
	}

	struct Twice
	{
		int a = 0;
		int b = 0;
	};

	void Describe(TypeBuilder<Twice>& type)
	{
		type.SetName("Twice");
		type.Field("a", &Twice::a);
		type.Field("a", &Twice::b);
	}

	// described by a friend, which may name private members
	class Chest
	{
	public:
		Chest() = default;

		explicit Chest(int gold)
			:
			m_gold(gold)
		{

		}

		int GetGold() const
		{
			return m_gold;
		}

	private:
		friend void Describe(TypeBuilder<Chest>& type)
		{
			type.SetName("Chest");
			type.Field("gold", &Chest::m_gold);
		}

	private:
		int m_gold = 0;
	};

	// the members of the second base don't start at the start of the object
	struct FirstBase
	{
		std::uint8_t first = 0;
		double padding = 0.0;
	};

	struct SecondBase
	{
		std::string second;
		float third = 0.0f;
	};

	struct TwoBases : public FirstBase, public SecondBase
	{
		int own = 0;
	};

	void Describe(TypeBuilder<TwoBases>& type)
	{
		type.SetName("TwoBases");
		type.Field("first", &TwoBases::first);
		type.Field("second", &TwoBases::second);
		type.Field("third", &TwoBases::third);
		type.Field("own", &TwoBases::own);
	}

	enum class Short : std::int16_t
	{
		Low = -30000,
		High = 30000
	};

	void Describe(EnumBuilder<Short>& type)
	{
		type.SetName("Short");
		type.Value("Low", Short::Low);
		type.Value("High", Short::High);
	}

	enum class Medium : std::int32_t
	{
		Negative = -2000000000,
		Zero = 0
	};

	void Describe(EnumBuilder<Medium>& type)
	{
		type.SetName("Medium");
		type.Value("Negative", Medium::Negative);
		type.Value("Zero", Medium::Zero);
	}

	enum class Huge : std::uint64_t
	{
		Zero = 0,
		Top = 0xFFFFFFFFFFFFFFFF
	};

	void Describe(EnumBuilder<Huge>& type)
	{
		type.SetName("Huge");
		type.Value("Zero", Huge::Zero);
		type.Value("Top", Huge::Top);
	}

	// with neighbours which must not be overwritten, and integer types which aren't one of the fixed size names
	struct Sizes
	{
		Color color = Color::Blue;
		std::uint8_t afterColor = 0;
		Short shortValue = Short::High;
		std::uint16_t afterSmall = 0;
		Medium medium = Medium::Zero;
		std::uint32_t afterMedium = 0;
		Huge huge = Huge::Zero;
		char character = 0;
		wchar_t wide = 0;
		long longValue = 0;
		unsigned long unsignedLong = 0;
	};

	void Describe(TypeBuilder<Sizes>& type)
	{
		type.SetName("Sizes");
		type.Field("color", &Sizes::color);
		type.Field("afterColor", &Sizes::afterColor);
		type.Field("shortValue", &Sizes::shortValue);
		type.Field("afterSmall", &Sizes::afterSmall);
		type.Field("medium", &Sizes::medium);
		type.Field("afterMedium", &Sizes::afterMedium);
		type.Field("huge", &Sizes::huge);
		type.Field("character", &Sizes::character);
		type.Field("wide", &Sizes::wide);
		type.Field("longValue", &Sizes::longValue);
		type.Field("unsignedLong", &Sizes::unsignedLong);
	}

	struct Large
	{
		std::vector<float> numbers;
		std::vector<Part> parts;
	};

	void Describe(TypeBuilder<Large>& type)
	{
		type.SetName("Large");
		type.Field("numbers", &Large::numbers);
		type.Field("parts", &Large::parts);
	}

	// the same names with other element types
	template<class Flat, class Nested, class Deep>
	struct Lists
	{
		Flat flat;
		Nested nested;
		Deep deep;
	};

	template<class Flat, class Nested, class Deep>
	void Describe(TypeBuilder<Lists<Flat, Nested, Deep>>& type)
	{
		type.SetName("Lists");
		type.Field("flat", &Lists<Flat, Nested, Deep>::flat);
		type.Field("nested", &Lists<Flat, Nested, Deep>::nested);
		type.Field("deep", &Lists<Flat, Nested, Deep>::deep);
	}

	template<class T>
	using Grid = std::vector<std::vector<T>>;

	using NumberLists = Lists<std::vector<int>, Grid<int>, std::vector<Grid<int>>>;
	using TextLists = Lists<std::vector<std::string>, Grid<std::string>, std::vector<Grid<std::string>>>;

	// elements which are skipped by their content, followed by one with another count
	using VariableLists = Lists<Grid<std::string>, Grid<Part>, Grid<Color>>;
	using FixedLists = Lists<std::vector<std::array<std::string, 2>>, std::vector<std::array<Part, 2>>, std::vector<std::array<Color, 2>>>;

	struct Numbered
	{
		std::vector<std::uint32_t> values;
	};

	void Describe(TypeBuilder<Numbered>& type)
	{
		type.SetName("Numbered");
		type.Field("values", &Numbered::values);
	}

	struct Parts
	{
		std::vector<Part> values;
	};

	void Describe(TypeBuilder<Parts>& type)
	{
		type.SetName("Parts");
		type.Field("values", &Parts::values);
	}

	// sets the four bytes which start this far before the end
	void SetCount(std::vector<std::byte>& data, size_t fromEnd, std::uint32_t count)
	{
		std::memcpy(data.data() + data.size() - fromEnd, &count, sizeof(count));
	}

	template<class T>
	std::vector<std::byte> Save(const T& object)
	{
		ObjectWriter writer([](Entity entity) { return entity.GetHandle() + 1000ull; });
		writer.Write(object);

		return writer.Finish();
	}
}

using namespace SerializationTest;

TEST_SUITE("Serialization")
{
	TEST_CASE("Every kind of value comes back")
	{
		const Everything saved = CreateEverything();
		const std::vector<std::byte> data = Save(saved);

		ObjectReader reader(data, [](std::uint64_t id) { return Entity(static_cast<std::uint32_t>(id - 1000)); });
		Everything loaded;
		loaded.empty = { 1.0f, 1.0f, 1.0f };
		loaded.parts.resize(5);

		REQUIRE(reader.Read(loaded));
		CHECK(reader.GetIssues().empty());
		CHECK(reader.GetValues().IsAtEnd());

		CHECK(loaded.inherited == saved.inherited);
		CHECK(loaded.flag == saved.flag);
		CHECK(loaded.int8 == saved.int8);
		CHECK(loaded.uint8 == saved.uint8);
		CHECK(loaded.int16 == saved.int16);
		CHECK(loaded.uint16 == saved.uint16);
		CHECK(loaded.int32 == saved.int32);
		CHECK(loaded.uint32 == saved.uint32);
		CHECK(loaded.int64 == saved.int64);
		CHECK(loaded.uint64 == saved.uint64);
		CHECK(loaded.number == saved.number);
		CHECK(loaded.precise == saved.precise);
		CHECK(loaded.float2.y == saved.float2.y);
		CHECK(loaded.float3.z == saved.float3.z);
		CHECK(loaded.float4.w == saved.float4.w);
		CHECK(std::memcmp(&loaded.matrix, &saved.matrix, sizeof(saved.matrix)) == 0);
		CHECK(loaded.text == saved.text);
		CHECK(loaded.color == saved.color);
		CHECK(loaded.entity == saved.entity);
		CHECK(loaded.part == saved.part);
		CHECK(loaded.parts == saved.parts);
		CHECK(loaded.nested == saved.nested);
		CHECK(loaded.fixed == saved.fixed);
		CHECK_FALSE(loaded.empty.has_value());
		REQUIRE(loaded.filled.has_value());
		CHECK(loaded.filled->z == 2.0f);

		// the same object gives the same bytes
		CHECK(Save(loaded) == data);
	}

	TEST_CASE("Old data fits a changed type")
	{
		OldDoor saved;
		saved.width = 7;
		saved.angle = 1.5f;
		saved.count = 65535;
		saved.color = Color::Green;
		saved.list = { 1, -2, 3 };

		const std::vector<std::byte> data = Save(saved);

		ObjectReader reader(data);
		NewDoor loaded;

		REQUIRE(reader.Read(loaded));
		CHECK(loaded.width == 7.0f);
		CHECK(loaded.openAngle == 1.5f);
		CHECK(loaded.count == 65535);
		CHECK(loaded.color == NewColor::Green);
		CHECK(loaded.list == std::vector{ 1.0f, -2.0f, 3.0f });

		// not in the data, or not usable
		CHECK(loaded.added == 9.0f);
		CHECK(loaded.changed.y == 2.0f);
		CHECK(loaded.shrunk[0] == 8);

		REQUIRE(reader.GetIssues().size() == 2);
		CHECK(reader.GetIssues()[0] == "Door.changed was saved as another type");
		CHECK(reader.GetIssues()[1] == "Door.shrunk was saved with 3 elements");
	}

	TEST_CASE("Unknown values of enums are reported")
	{
		OldDoor saved;
		saved.color = Color::Red;

		const std::vector<std::byte> data = Save(saved);

		ObjectReader reader(data);
		NewDoor loaded;
		loaded.color = NewColor::Green;

		REQUIRE(reader.Read(loaded));
		CHECK(loaded.color == NewColor::Green);
		REQUIRE(reader.GetIssues().size() == 3);
		CHECK(reader.GetIssues()[1] == "Door.color has the unknown value Red");

		CHECK(GetEnum<Color>().Find("Azure")->value == static_cast<std::int64_t>(Color::Blue));
	}

	TEST_CASE("Limits are applied")
	{
		OldDoor saved;

		SUBCASE("too large")
		{
			saved.angle = 10.0f;

			const std::vector<std::byte> data = Save(saved);
			ObjectReader reader(data);
			NewDoor loaded;

			REQUIRE(reader.Read(loaded));
			CHECK(loaded.openAngle == 3.14f);
			CHECK(reader.GetIssues()[0] == "Door.openAngle was 10, which is outside of its limits");
		}

		// 3.14f is a bit more than 3.14
		SUBCASE("exactly at the limit")
		{
			saved.angle = 3.14f;

			const std::vector<std::byte> data = Save(saved);
			ObjectReader reader(data);
			NewDoor loaded;

			REQUIRE(reader.Read(loaded));
			CHECK(loaded.openAngle == 3.14f);
			CHECK(reader.GetIssues().size() == 3);
		}

		SUBCASE("not a number")
		{
			saved.angle = std::numeric_limits<float>::quiet_NaN();

			const std::vector<std::byte> data = Save(saved);
			ObjectReader reader(data);
			NewDoor loaded;
			loaded.openAngle = 1.0f;

			REQUIRE(reader.Read(loaded));
			CHECK(loaded.openAngle == 1.0f);
			CHECK(reader.GetIssues()[0] == "Door.openAngle is not a number");
		}
	}

	TEST_CASE("Numbers which don't fit are reported and leave the default")
	{
		const std::vector<std::byte> data = Save(Numbers{ 256.0, -3.9, -1.0, 1e300 });

		ObjectReader reader(data);
		SmallNumbers loaded;

		REQUIRE(reader.Read(loaded));
		CHECK(loaded.a == 42);
		CHECK(loaded.b == -3);
		CHECK(loaded.c == 0.0f);
		CHECK(loaded.d == 42);
		CHECK(reader.GetIssues().size() == 3);
	}

	TEST_CASE("Objects of unknown types can be skipped")
	{
		ObjectWriter writer;
		writer.GetValues().WriteString("Door");
		writer.Write(OldDoor());
		writer.GetValues().WriteString("Part");
		writer.Write(Part{ "wheel", 4.0f });

		const std::vector<std::byte> data = writer.Finish();
		ObjectReader reader(data);

		CHECK(reader.GetValues().ReadString() == "Door");
		reader.Skip();
		CHECK(reader.GetValues().ReadString() == "Part");

		Part loaded;
		REQUIRE(reader.Read(loaded));
		CHECK(loaded == Part{ "wheel", 4.0f });
		CHECK(reader.GetValues().IsAtEnd());
	}

	TEST_CASE("Entities need a translation")
	{
		Everything object;
		ObjectWriter writer;

		// null is always possible
		CHECK_NOTHROW(writer.Write(object));

		object.entity = Entity(3);
		CHECK_THROWS_AS(writer.Write(object), ErrorHandler::ObjectStateException);

		const std::vector<std::byte> data = Save(object);

		ObjectReader reader(data, [](std::uint64_t) { return Entity(); });
		Everything loaded;
		REQUIRE(reader.Read(loaded));
		CHECK(loaded.entity.IsNull());
		REQUIRE(reader.GetIssues().size() == 1);
		CHECK(reader.GetIssues()[0] == "Everything.entity refers to an entity which is missing");
	}

	TEST_CASE("Damaged data never crashes")
	{
		const std::vector<std::byte> data = Save(CreateEverything());

		// cut off at every place
		for (size_t size = 0; size < data.size(); size++)
		{
			ObjectReader reader(std::span(data).first(size));
			Everything loaded;

			CHECK_FALSE(reader.Read(loaded));
		}

		std::mt19937 random(1);
		std::uniform_int_distribution<size_t> place(0, data.size() - 1);
		std::uniform_int_distribution<int> value(0, 255);

		for (int i = 0; i < 20000; i++)
		{
			std::vector<std::byte> damaged = data;

			for (int j = 0; j < 3; j++)
				damaged[place(random)] = static_cast<std::byte>(value(random));

			ObjectReader reader(damaged);
			Everything loaded;
			reader.Read(loaded);
		}
	}

	TEST_CASE("Private fields can be described by a friend")
	{
		const std::vector<std::byte> data = Save(Chest(250));

		ObjectReader reader(data);
		Chest loaded;

		REQUIRE(reader.Read(loaded));
		CHECK(loaded.GetGold() == 250);
	}

	TEST_CASE("Fields of several base classes have their own places")
	{
		TwoBases saved;
		saved.first = 3;
		saved.second = "second base";
		saved.third = 2.5f;
		saved.own = 9;

		const std::vector<std::byte> data = Save(saved);

		ObjectReader reader(data);
		TwoBases loaded;

		REQUIRE(reader.Read(loaded));
		CHECK(loaded.first == 3);
		CHECK(loaded.second == "second base");
		CHECK(loaded.third == 2.5f);
		CHECK(loaded.own == 9);
	}

	TEST_CASE("Enums and integers of every size come back")
	{
		Sizes saved;
		saved.color = Color::Red;
		saved.afterColor = 1;
		saved.shortValue = Short::Low;
		saved.afterSmall = 2;
		saved.medium = Medium::Negative;
		saved.afterMedium = 3;
		saved.huge = Huge::Top;
		saved.character = 'x';
		saved.wide = L'\u00e4';
		saved.longValue = -5;
		saved.unsignedLong = 4000000000ul;

		const std::vector<std::byte> data = Save(saved);

		ObjectReader reader(data);
		Sizes loaded;

		REQUIRE(reader.Read(loaded));
		CHECK(reader.GetIssues().empty());
		CHECK(loaded.color == saved.color);
		CHECK(loaded.afterColor == 1);
		CHECK(loaded.shortValue == saved.shortValue);
		CHECK(loaded.afterSmall == 2);
		CHECK(loaded.medium == saved.medium);
		CHECK(loaded.afterMedium == 3);
		CHECK(loaded.huge == saved.huge);
		CHECK(loaded.character == 'x');
		CHECK(loaded.wide == saved.wide);
		CHECK(loaded.longValue == -5);
		CHECK(loaded.unsignedLong == saved.unsignedLong);
	}

	TEST_CASE("Large arrays are saved and loaded")
	{
		Large saved;
		saved.numbers.resize(300'000);
		saved.parts.resize(10'000);

		for (size_t i = 0; i < saved.numbers.size(); i++)
			saved.numbers[i] = static_cast<float>(i);

		for (size_t i = 0; i < saved.parts.size(); i++)
			saved.parts[i] = { "part " + std::to_string(i), 1.0f };

		const auto start = std::chrono::steady_clock::now();

		const std::vector<std::byte> data = Save(saved);

		const auto written = std::chrono::steady_clock::now();

		ObjectReader reader(data);
		Large loaded;
		REQUIRE(reader.Read(loaded));

		const auto read = std::chrono::steady_clock::now();

		MESSAGE("300000 floats and 10000 structs: ", data.size(), " bytes, written in ",
			std::chrono::duration<double, std::milli>(written - start).count(), " ms, read in ",
			std::chrono::duration<double, std::milli>(read - written).count(), " ms");

		CHECK(reader.GetIssues().empty());
		CHECK(loaded.numbers == saved.numbers);
		CHECK(loaded.parts == saved.parts);
	}

	TEST_CASE("Arrays with elements of another type stay as they were")
	{
		NumberLists saved;
		saved.flat = { 1, 2 };
		saved.nested = { { 1, 2 }, { 3 } };
		saved.deep = { { {}, { 4 } } };

		const std::vector<std::byte> data = Save(saved);

		ObjectReader reader(data);
		TextLists loaded;
		loaded.flat = { "kept" };
		loaded.nested = { { "kept" } };
		loaded.deep = { { { "kept" } } };

		REQUIRE(reader.Read(loaded));
		CHECK(loaded.flat == std::vector<std::string>{ "kept" });
		CHECK(loaded.nested == Grid<std::string>{ { "kept" } });
		CHECK(loaded.deep == std::vector<Grid<std::string>>{ { { "kept" } } });
		CHECK(reader.GetIssues().size() == 3);
	}

	TEST_CASE("Arrays with inner arrays of another count stay as they were")
	{
		VariableLists saved;
		saved.flat = { { "a", "bb" }, { "c" } };
		saved.nested = { { { "a", 1.0f }, { "b", 2.0f } }, { { "c", 3.0f } } };
		saved.deep = { { Color::Red, Color::Green }, { Color::Blue } };

		const std::vector<std::byte> data = Save(saved);

		ObjectReader reader(data);
		FixedLists loaded;
		loaded.flat = { { { "kept", "kept" } } };
		loaded.nested.resize(1);
		loaded.deep = { { { Color::Green, Color::Green } } };

		REQUIRE(reader.Read(loaded));
		CHECK(loaded.flat.size() == 1);
		CHECK(loaded.flat[0][0] == "kept");
		CHECK(loaded.nested.size() == 1);
		CHECK(loaded.deep.size() == 1);
		CHECK(loaded.deep[0][0] == Color::Green);
		CHECK(reader.GetIssues().size() == 3);

		// and into the same type they come back
		ObjectReader again(data);
		VariableLists same;

		REQUIRE(again.Read(same));
		CHECK(again.GetIssues().empty());
		CHECK(same.flat == saved.flat);
		CHECK(same.nested == saved.nested);
		CHECK(same.deep == saved.deep);
	}

	TEST_CASE("Huge counts in damaged data don't allocate")
	{
		SUBCASE("numbers")
		{
			std::vector<std::byte> data = Save(Numbered{ { 7 } });
			SetCount(data, 8, 0xFFFFFFFF);

			ObjectReader reader(data);
			Numbered loaded;

			CHECK_FALSE(reader.Read(loaded));
			CHECK(loaded.values.capacity() == 0);
		}

		SUBCASE("structs")
		{
			std::vector<std::byte> data = Save(Parts{});
			SetCount(data, 4, 0xFFFFFFFF);

			ObjectReader reader(data);
			Parts loaded;

			CHECK_FALSE(reader.Read(loaded));
			CHECK(loaded.values.capacity() == 0);
		}

		SUBCASE("names")
		{
			std::vector<std::byte> data = Save(Parts{});
			SetCount(data, data.size(), 0xFFFFFFFF);

			ObjectReader reader(data);
			CHECK_FALSE(reader.IsValid());
		}
	}

	TEST_CASE("Wrong descriptions throw")
	{
		CHECK_THROWS_AS(GetType<Twice>(), ErrorHandler::InternalException);

		// a value of an enum which isn't described
		OldDoor object;
		object.color = static_cast<Color>(100);
		CHECK_THROWS_AS(Save(object), ErrorHandler::InternalException);
	}

	TEST_CASE("Descriptions can be walked over")
	{
		const TypeDescription& type = GetType<NewDoor>();

		CHECK(type.GetName() == "Door");
		CHECK(type.GetFields().size() == 8);
		CHECK(type.FindField("openAngle") == type.FindField("angle"));
		CHECK_FALSE(type.FindField("removed").has_value());

		const FieldDescription& angle = type.GetFields()[*type.FindField("angle")];
		CHECK(angle.name == "openAngle");
		CHECK(angle.value.kind == ValueKind::Float);
		CHECK(*angle.maximum == doctest::Approx(3.14));

		NewDoor door;
		door.openAngle = 2.0f;
		CHECK(*reinterpret_cast<const float*>(reinterpret_cast<const std::byte*>(&door) + angle.offset) == 2.0f);
	}
}
