#pragma once
#include "Includes/CppIncludes.h"
#include "Networking/NetworkTypes.h"

// the parsed command line of "Sandbox.exe -networking"
enum class NetworkSampleMode
{
	Menu,
	Server,
	Client,
	Host,
	Join,
	Dedicated,
	Introducer,
	SelfTest
};

struct NetworkSampleOptions
{
	NetworkSampleMode mode = NetworkSampleMode::Menu;

	std::string address = "127.0.0.1";
	std::uint16_t port = 27015;
	bool isTcp = false;

	std::string name; // empty takes a default
	bool isBot = false;

	NetworkSimulation simulation; // latency and jitter are in seconds

	std::optional<float> duration; // in seconds
	std::optional<int> tile; // quarter of the screen, 0 - 3
	std::optional<float> visibleDistance; // servers send only what is near a player

	std::string filter; // of the checks
	std::optional<NetworkPublicKey> serverKey; // of the server or host to connect to

public:
	// with protocol, simulation and server key
	NetworkOptions MakeNetworkOptions() const;
};

// whole words, double quotes keep spaces together
std::vector<std::string> SplitCommandLine(std::string_view commandLine);

// false with an error text for anything unknown or bad
bool ParseNetworkSampleOptions(const std::vector<std::string>& words, NetworkSampleOptions& options, std::string& error);
