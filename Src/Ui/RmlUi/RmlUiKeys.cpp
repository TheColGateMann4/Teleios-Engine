#include "RmlUiInternal.h"

namespace
{
	struct Key
	{
		int virtualKey;
		Rml::Input::KeyIdentifier identifier;
	};

	// keys beside digits, letters, the number pad and function keys, which are in rows
	constexpr Key keys[] =
	{
		{ VK_BACK, Rml::Input::KI_BACK },
		{ VK_TAB, Rml::Input::KI_TAB },
		{ VK_RETURN, Rml::Input::KI_RETURN },
		{ VK_ESCAPE, Rml::Input::KI_ESCAPE },
		{ VK_SPACE, Rml::Input::KI_SPACE },
		{ VK_PRIOR, Rml::Input::KI_PRIOR },
		{ VK_NEXT, Rml::Input::KI_NEXT },
		{ VK_END, Rml::Input::KI_END },
		{ VK_HOME, Rml::Input::KI_HOME },
		{ VK_LEFT, Rml::Input::KI_LEFT },
		{ VK_UP, Rml::Input::KI_UP },
		{ VK_RIGHT, Rml::Input::KI_RIGHT },
		{ VK_DOWN, Rml::Input::KI_DOWN },
		{ VK_INSERT, Rml::Input::KI_INSERT },
		{ VK_DELETE, Rml::Input::KI_DELETE }
	};
}

Rml::Input::KeyIdentifier UiRml::GetKeyIdentifier(int virtualKey)
{
	if (virtualKey >= '0' && virtualKey <= '9')
		return static_cast<Rml::Input::KeyIdentifier>(Rml::Input::KI_0 + (virtualKey - '0'));

	if (virtualKey >= 'A' && virtualKey <= 'Z')
		return static_cast<Rml::Input::KeyIdentifier>(Rml::Input::KI_A + (virtualKey - 'A'));

	if (virtualKey >= VK_NUMPAD0 && virtualKey <= VK_NUMPAD9)
		return static_cast<Rml::Input::KeyIdentifier>(Rml::Input::KI_NUMPAD0 + (virtualKey - VK_NUMPAD0));

	if (virtualKey >= VK_F1 && virtualKey <= VK_F12)
		return static_cast<Rml::Input::KeyIdentifier>(Rml::Input::KI_F1 + (virtualKey - VK_F1));

	for (const Key& key : keys)
		if (key.virtualKey == virtualKey)
			return key.identifier;

	return Rml::Input::KI_UNKNOWN;
}

int UiRml::GetVirtualKey(int keyIdentifier)
{
	for (int virtualKey = VK_BACK; virtualKey < 256; virtualKey++)
		if (const Rml::Input::KeyIdentifier identifier = GetKeyIdentifier(virtualKey); identifier != Rml::Input::KI_UNKNOWN && identifier == keyIdentifier)
			return virtualKey;

	return 0;
}
