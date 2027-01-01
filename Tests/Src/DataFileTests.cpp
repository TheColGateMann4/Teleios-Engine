// definitions: described objects in .data files, and the table of their types. The importer is in ImporterTests.cpp
#include "Assets/AssetFile.h"
#include "Assets/AssetReference.h"
#include "Assets/DataFile.h"
#include "Assets/DataTypes.h"
#include "Error/ErrorHandler.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace DataFileTest
{
	enum class WeaponKind
	{
		Pistol,
		Rifle
	};

	void Describe(EnumBuilder<WeaponKind>& type)
	{
		type.SetName("TestWeaponKind");
		type.Value("Pistol", WeaponKind::Pistol);
		type.Value("Rifle", WeaponKind::Rifle);
	}

	struct Damage
	{
		float amount = 1.0f;
		int pellets = 1;

		bool operator==(const Damage&) const = default;
	};

	void Describe(TypeBuilder<Damage>& type)
	{
		type.SetName("TestDamage");
		type.Field("amount", &Damage::amount).SetLimits(0.0, 1000.0);
		type.Field("pellets", &Damage::pellets);
	}

	struct Weapon
	{
		std::string name = "none";
		int ammo = 10;
		double range = 1.0;
		WeaponKind kind = WeaponKind::Pistol;
		Damage damage;
		std::vector<Damage> falloff;
		AssetReference<AssetType::Audio> sound;
		std::vector<AssetReference<AssetType::Model>> models;
		std::array<AssetReference<AssetType::Texture>, 2> icons = {};

		bool operator==(const Weapon&) const = default;
	};

	void Describe(TypeBuilder<Weapon>& type)
	{
		type.SetName("TestWeapon");
		type.Field("name", &Weapon::name);
		type.Field("ammo", &Weapon::ammo).SetLimits(0.0, 1000.0);
		type.Field("range", &Weapon::range);
		type.Field("kind", &Weapon::kind);
		type.Field("damage", &Weapon::damage);
		type.Field("falloff", &Weapon::falloff);
		type.Field("sound", &Weapon::sound);
		type.Field("models", &Weapon::models);
		type.Field("icons", &Weapon::icons);
	}

	// has the name of Weapon
	struct Impostor
	{
		int value = 0;
	};

	void Describe(TypeBuilder<Impostor>& type)
	{
		type.SetName("TestWeapon");
		type.Field("value", &Impostor::value);
	}

	// one type before and after it was changed
	struct OldEnemy
	{
		int health = 1;
		float speed = 1.0f;
		std::string title;
		int removed = 3;
	};

	void Describe(TypeBuilder<OldEnemy>& type)
	{
		type.SetName("TestEnemy");
		type.Field("health", &OldEnemy::health);
		type.Field("speed", &OldEnemy::speed);
		type.Field("title", &OldEnemy::title);
		type.Field("removed", &OldEnemy::removed);
	}

	struct NewEnemy
	{
		int health = 100;
		float speed = 2.0f;
		std::string name;
		int armor = 7;
	};

	void Describe(TypeBuilder<NewEnemy>& type)
	{
		type.SetName("TestEnemy");
		type.Field("health", &NewEnemy::health);
		type.Field("speed", &NewEnemy::speed).SetLimits(0.0, 10.0);
		type.Field("name", &NewEnemy::name).AddOldName("title");
		type.Field("armor", &NewEnemy::armor);
	}

	struct Unregistered
	{
		int value = 5;
	};

	void Describe(TypeBuilder<Unregistered>& type)
	{
		type.SetName("TestUnregistered");
		type.Field("value", &Unregistered::value);
	}
}

namespace
{
	using namespace DataFileTest;

	struct TemporaryFolder
	{
		std::filesystem::path path;

		TemporaryFolder()
		{
			static unsigned int counter = 0;

			path = std::filesystem::temp_directory_path() /
				("TeleiosData_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));
			std::filesystem::create_directories(path);
		}

		~TemporaryFolder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}
	};

	Weapon MakeWeapon()
	{
		Weapon weapon;
		weapon.name = "shotgun";
		weapon.ammo = 8;
		weapon.range = 12.5;
		weapon.kind = WeaponKind::Rifle;
		weapon.damage = { 30.0f, 8 };
		weapon.falloff = { { 20.0f, 1 }, { 5.0f, 2 } };
		weapon.sound = { 0x1234567890abcdefull };
		weapon.models = { { 1 }, {}, { 0xffffffffffffffffull } };
		weapon.icons = { { { 7 }, { 9 } } };

		return weapon;
	}

	template<class Function>
	std::string GetMessage(Function function)
	{
		try
		{
			function();
		}
		catch (const ErrorHandler::InternalException& exception)
		{
			return exception.GetErrorString();
		}

		return {};
	}

	bool Contains(const std::string& text, const char* part)
	{
		return text.find(part) != std::string::npos;
	}

	// the field of an object whose C++ type isn't used
	template<class T>
	T& GetField(const DataTypes::Type& type, void* object, const char* name)
	{
		const std::optional<size_t> index = type.description->FindField(name);
		REQUIRE(index);

		return *reinterpret_cast<T*>(static_cast<std::byte*>(object) + type.description->GetFields()[*index].offset);
	}
}

TEST_SUITE("DataFile")
{
	TEST_CASE("A definition comes back with every field")
	{
		const Weapon weapon = MakeWeapon();

		CHECK(DataFile::Read<Weapon>(DataFile::Write(weapon)) == weapon);
		CHECK(DataFile::ReadTypeName(DataFile::Write(weapon)) == "TestWeapon");

		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "Weapons" / "shotgun.data";

		DataFile::Save(path, weapon);
		CHECK(DataFile::ReadSource<Weapon>(path) == weapon);
		CHECK(AssetFile::Read(path, AssetType::Data, DataFile::version) == DataFile::Write(weapon));
	}

	TEST_CASE("References have a description for each type of asset")
	{
		CHECK(GetType<AssetReference<AssetType::Model>>().GetName() == "model reference");
		CHECK(GetType<AssetReference<AssetType::Data>>().GetName() == "data reference");

		const AssetReference<AssetType::Model> none;
		CHECK_FALSE(none.IsSet());
		CHECK(AssetReference<AssetType::Model>{ 5 }.IsSet());
		CHECK(AssetReference<AssetType::Model>{ 5 }.GetId() == AssetId(5));
	}

	TEST_CASE("The table of types")
	{
		DataTypes::Register<Weapon>();
		DataTypes::Register<Damage>();
		DataTypes::Register<Weapon>();

		CHECK_THROWS(DataTypes::Register<Impostor>());
		REQUIRE(DataTypes::Find("TestWeapon") != nullptr);
		CHECK(DataTypes::Find("TestWeapon")->description == &GetType<Weapon>());
		CHECK(DataTypes::Find("TestNothing") == nullptr);

		const std::vector<const DataTypes::Type*> types = DataTypes::GetAll();
		CHECK(std::ranges::is_sorted(types, {}, [](const DataTypes::Type* type) { return type->description->GetName(); }));
		CHECK(std::ranges::count(types, DataTypes::Find("TestWeapon")) == 1);
		CHECK(std::ranges::count(types, DataTypes::Find("TestDamage")) == 1);
	}

	TEST_CASE("The table is enough to create, save and load")
	{
		DataTypes::Register<Weapon>();

		const DataTypes::Type* type = DataTypes::Find("TestWeapon");
		REQUIRE(type != nullptr);

		const std::shared_ptr<void> object = type->create();
		CHECK(GetField<int>(*type, object.get(), "ammo") == 10);
		CHECK(GetField<std::string>(*type, object.get(), "name") == "none");
		GetField<int>(*type, object.get(), "ammo") = 55;

		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "weapon.data";
		DataFile::Save(path, *type->description, object.get());

		const DataFile::Object loaded = DataFile::ReadAnySource(path);
		REQUIRE(loaded.type == type);
		CHECK(GetField<int>(*type, loaded.value.get(), "ammo") == 55);

		const std::shared_ptr<void> other = type->create();
		DataFile::ReadSourceInto(path, *type->description, other.get());
		CHECK(GetField<int>(*type, other.get(), "ammo") == 55);
	}

	TEST_CASE("Definitions which were saved before their type changed")
	{
		OldEnemy old;
		old.health = 40;
		old.speed = 5.0f;
		old.title = "boss";

		// added, removed and renamed fields are no issues
		{
			const NewEnemy enemy = DataFile::Read<NewEnemy>(DataFile::Write(old));
			CHECK(enemy.health == 40);
			CHECK(enemy.speed == 5.0f);
			CHECK(enemy.name == "boss");
			CHECK(enemy.armor == 7);
		}

		old.speed = 25.0f;
		const std::vector<std::byte> content = DataFile::Write(old);

		std::vector<std::string> issues;
		const NewEnemy enemy = DataFile::Read<NewEnemy>(content, &issues);
		CHECK(enemy.speed == 10.0f);
		CHECK(enemy.health == 40);
		CHECK(enemy.name == "boss");
		REQUIRE(issues.size() == 1);
		CHECK(Contains(issues.front(), "TestEnemy.speed"));

		const std::string message = GetMessage([&] { (void)DataFile::Read<NewEnemy>(content); });
		CHECK(Contains(message, "TestEnemy.speed"));

		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "enemy.data";
		DataFile::Save(path, old);

		issues.clear();
		CHECK(DataFile::ReadSource<NewEnemy>(path, &issues).speed == 10.0f);
		CHECK(issues.size() == 1);

		const std::string fileMessage = GetMessage([&] { (void)DataFile::ReadSource<NewEnemy>(path); });
		CHECK(Contains(fileMessage, "enemy.data"));
		CHECK(Contains(fileMessage, "TestEnemy.speed"));
	}

	TEST_CASE("Another type and an unknown type are refused by name")
	{
		const std::vector<std::byte> content = DataFile::Write(MakeWeapon());

		const std::string wrong = GetMessage([&] { (void)DataFile::Read<OldEnemy>(content); });
		CHECK(Contains(wrong, "TestWeapon"));
		CHECK(Contains(wrong, "TestEnemy"));

		const std::vector<std::byte> unknown = DataFile::Write(Unregistered{});
		CHECK(Contains(GetMessage([&] { (void)DataFile::ReadAny(unknown); }), "TestUnregistered"));
	}

	TEST_CASE("Damaged content throws or gives a valid object")
	{
		DataTypes::Register<Weapon>();

		Weapon weapon = MakeWeapon();
		weapon.models = { { 3 } };

		const std::vector<std::byte> content = DataFile::Write(weapon);

		for (size_t size = 0; size < content.size(); size++)
		{
			CAPTURE(size);
			CHECK_THROWS(DataFile::Read<Weapon>(std::span(content).first(size)));
			CHECK_THROWS(DataFile::ReadAny(std::span(content).first(size)));
			CHECK_THROWS(DataFile::ReadTypeName(std::span(content).first(size)));
		}

		std::vector<std::byte> longer = content;
		longer.push_back(std::byte{ 0 });
		CHECK_THROWS(DataFile::Read<Weapon>(longer));
		CHECK_THROWS(DataFile::ReadTypeName(longer));

		std::vector<std::byte> damaged = content;

		for (size_t i = 0; i < content.size(); i++)
			for (const std::byte value : { std::byte{ 0 }, std::byte{ 0xFF }, content[i] ^ std::byte{ 1 }, content[i] ^ std::byte{ 0x80 } })
			{
				damaged[i] = value;
				std::vector<std::string> issues;

				try
				{
					const Weapon read = DataFile::Read<Weapon>(damaged, &issues);
					CHECK(read.ammo >= 0);
					CHECK(read.ammo <= 1000);
					CHECK(read.damage.amount >= 0.0f);
					CHECK(read.damage.amount <= 1000.0f);
					CHECK((read.kind == WeaponKind::Pistol || read.kind == WeaponKind::Rifle));
				}
				catch (const ErrorHandler::Exception&)
				{
				}

				damaged[i] = content[i];
			}
	}

	TEST_CASE("A damaged file is refused")
	{
		const TemporaryFolder folder;
		const std::filesystem::path path = folder.path / "damaged.data";
		DataFile::Save(path, Unregistered{});

		const std::optional<std::string> file = AssetFile::ReadText(path);
		REQUIRE(file);

		const auto write = [&path](const std::string& bytes)
			{
				std::ofstream(path, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
			};

		for (size_t size = 0; size < file->size(); size++)
		{
			CAPTURE(size);
			write(file->substr(0, size));
			CHECK_THROWS(DataFile::ReadSource<Unregistered>(path));
		}

		for (size_t i = 0; i < file->size(); i++)
		{
			CAPTURE(i);
			std::string damaged = *file;
			damaged[i] ^= 1;
			write(damaged);
			CHECK_THROWS(DataFile::ReadSource<Unregistered>(path));
		}

		write(*file);
		CHECK(DataFile::ReadSource<Unregistered>(path).value == 5);
	}

	// the other tests give a library of their own
	TEST_CASE("The shared library is asked for definitions and references by path")
	{
		CHECK(Contains(GetMessage([] { (void)DataFile::Load<Unregistered>("Assets/nothing.data"); }), "Assets/nothing.data"));
		CHECK(Contains(GetMessage([] { (void)AssetReference<AssetType::Data>::FromPath("Assets/nothing.data"); }), "Assets/nothing.data"));
		CHECK_THROWS(DataFile::Load<Unregistered>(AssetId(1)));
		CHECK_THROWS(AssetReference<AssetType::Data>{}.GetPath());
	}
}
