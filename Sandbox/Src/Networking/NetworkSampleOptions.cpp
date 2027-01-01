#include "NetworkSampleOptions.h"

#include <charconv>

namespace
{
	bool ParseNumber(const std::string& text, float& value)
	{
		const char* pEnd = text.data() + text.size();
		const std::from_chars_result result = std::from_chars(text.data(), pEnd, value);

		return result.ec == std::errc{} && result.ptr == pEnd && std::isfinite(value);
	}

	bool ParseNumber(const std::string& text, int& value)
	{
		const char* pEnd = text.data() + text.size();
		const std::from_chars_result result = std::from_chars(text.data(), pEnd, value);

		return result.ec == std::errc{} && result.ptr == pEnd;
	}
}

NetworkOptions NetworkSampleOptions::MakeNetworkOptions() const
{
	NetworkOptions options;
	options.SetProtocol(isTcp ? NetworkProtocol::Tcp : NetworkProtocol::Udp);
	options.SetSimulation(simulation);

	if (serverKey)
		options.SetServerKey(*serverKey);

	return options;
}

std::vector<std::string> SplitCommandLine(std::string_view commandLine)
{
	std::vector<std::string> words;
	std::string word;
	bool isQuoted = false;
	bool hasWord = false;

	for (const char character : commandLine)
	{
		if (character == '"')
		{
			isQuoted = !isQuoted;
			hasWord = true;
		}
		else if (!isQuoted && (character == ' ' || character == '\t' || character == '\r' || character == '\n'))
		{
			if (hasWord)
				words.push_back(std::move(word));

			word.clear();
			hasWord = false;
		}
		else
		{
			word.push_back(character);
			hasWord = true;
		}
	}

	if (hasWord)
		words.push_back(std::move(word));

	return words;
}

bool ParseNetworkSampleOptions(const std::vector<std::string>& words, NetworkSampleOptions& options, std::string& error)
{
	const std::array<std::pair<std::string_view, NetworkSampleMode>, 7> modes = { {
		{ "-server", NetworkSampleMode::Server },
		{ "-client", NetworkSampleMode::Client },
		{ "-host", NetworkSampleMode::Host },
		{ "-join", NetworkSampleMode::Join },
		{ "-dedicated", NetworkSampleMode::Dedicated },
		{ "-introducer", NetworkSampleMode::Introducer },
		{ "-selftest", NetworkSampleMode::SelfTest }
	} };

	options = {};

	bool hasNetworking = false;
	bool hasFilter = false;

	for (std::size_t i = 0; i < words.size(); i++)
	{
		const std::string& word = words[i];

		if (word == "-networking")
		{
			hasNetworking = true;
			continue;
		}

		const auto mode = std::find_if(modes.begin(), modes.end(), [&](const auto& entry) { return entry.first == word; });

		if (mode != modes.end())
		{
			if (options.mode != NetworkSampleMode::Menu)
			{
				error = "only one mode can be given, found another one: " + word;
				return false;
			}

			options.mode = mode->second;
			continue;
		}

		if (word == "-tcp")
		{
			options.isTcp = true;
			continue;
		}

		if (word == "-bot")
		{
			options.isBot = true;
			continue;
		}

		const bool takesValue = word == "-address" || word == "-port" || word == "-name" || word == "-loss" || word == "-duplication"
			|| word == "-latency" || word == "-jitter" || word == "-duration" || word == "-tile" || word == "-filter" || word == "-visible" || word == "-key";

		if (!takesValue)
		{
			error = "unknown argument: " + word;
			return false;
		}

		if (i + 1 >= words.size() || words[i + 1].empty())
		{
			error = word + " needs a value";
			return false;
		}

		const std::string& value = words[++i];
		float number = 0.0f;
		int integer = 0;
		bool isValid = true;

		if (word == "-address")
			options.address = value;
		else if (word == "-name")
		{
			options.name = value;
			isValid = value.size() <= 32;
		}
		else if (word == "-filter")
		{
			options.filter = value;
			hasFilter = true;
		}
		else if (word == "-key")
		{
			options.serverKey = NetworkPublicKey::FromString(value);
			isValid = options.serverKey.has_value();
		}
		else if (word == "-port")
		{
			isValid = ParseNumber(value, integer) && integer >= 0 && integer <= 65535;
			options.port = static_cast<std::uint16_t>(integer);
		}
		else if (word == "-tile")
		{
			isValid = ParseNumber(value, integer) && integer >= 0 && integer <= 3;
			options.tile = integer;
		}
		else if (word == "-loss" || word == "-duplication")
		{
			isValid = ParseNumber(value, number) && number >= 0.0f && number <= 1.0f;
			(word == "-loss" ? options.simulation.loss : options.simulation.duplication) = number;
		}
		else if (word == "-latency" || word == "-jitter")
		{
			isValid = ParseNumber(value, number) && number >= 0.0f && number <= 10000.0f;
			(word == "-latency" ? options.simulation.latency : options.simulation.jitter) = number / 1000.0f;
		}
		else
		{
			isValid = ParseNumber(value, number) && number > 0.0f;

			if (word == "-visible")
				options.visibleDistance = number;
			else
				options.duration = number;
		}

		if (!isValid)
		{
			error = "bad value for " + word + ": " + value;
			return false;
		}
	}

	if (!hasNetworking)
		error = "-networking is missing";
	else if (hasFilter && options.mode != NetworkSampleMode::SelfTest)
		error = "-filter is only for -selftest";
	else if (options.serverKey && options.mode != NetworkSampleMode::Menu && options.mode != NetworkSampleMode::Client && options.mode != NetworkSampleMode::Join)
		error = "-key is only for -client, -join and the menu";
	else if (options.visibleDistance && options.mode != NetworkSampleMode::Server && options.mode != NetworkSampleMode::Dedicated)
		error = "-visible is only for -server and -dedicated";
	else if (options.isTcp && (options.mode == NetworkSampleMode::Host || options.mode == NetworkSampleMode::Join || options.mode == NetworkSampleMode::Introducer))
		error = "peer to peer works only over UDP, not with -tcp";
	else if (options.port == 0 && (options.mode == NetworkSampleMode::Client || options.mode == NetworkSampleMode::Join))
		error = "-port 0 can't be connected to";
	else
		return true;

	return false;
}
