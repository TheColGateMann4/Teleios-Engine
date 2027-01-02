#pragma once
#include "EditorDocument.h"
#include "Assets/AssetTypes.h"
#include "Scene/ComponentAccess.h"

// what the inspector shows of the selected entities. It is made again only after a change, not in each frame, since
// ComponentAccess makes the fields of a component through its bytes

// the control of a field
enum class EditorWidget
{
	Bool,
	Integer,
	Number,
	Vector, // of 2 to 4 numbers
	Color,
	Rotation, // a quaternion, shown in degrees
	Text,
	Choice, // of an enum
	EntityPicker,
	Asset, // picked from those of one type
	Matrix,
	Group, // a struct, its parts follow
	List // an array, its elements follow
};

struct EditorField
{
	ComponentAccess::Field field;
	EditorWidget widget = EditorWidget::Text;
	std::optional<AssetType> assetType;
	// the field which takes the id of the asset, and the one for its path, each empty without one
	std::string assetId;
	std::string assetPath;
	bool isMixed = false; // the selected entities have different values
	size_t count = 0; // elements of a list
	std::string summary; // of a group: its text "name", else its first one
};

struct EditorComponentView
{
	ComponentAccess::Component component;
	std::vector<EditorField> fields; // empty if it can't be edited
	std::string note; // what someone who changes it should know, empty mostly
};

// the components which all selected entities have, with the values of the first one. Further entities are compared up
// to 'maxCompared' of them
std::vector<EditorComponentView> InspectSelection(const EditorDocument& document, size_t maxCompared = 64);

// names of types which at least one selected entity doesn't have and can get
std::vector<std::string> GetAddableComponents(const EditorDocument& document);

// types which none of the selected ones without it can get, each with why
std::vector<ComponentAccess::Refused> GetRefusedComponents(const EditorDocument& document);

// by the name of the field, since descriptions have nothing else to say it with
bool IsColorName(std::string_view name);

// the name of the struct at a path of a component, empty if it is none or unknown
std::string GetStructName(std::string_view component, std::string_view path);

// case of ASCII letters doesn't matter, everything contains an empty text
bool ContainsText(std::string_view text, std::string_view part);
