#include "NetworkSampleInterface.h"

#include "NetworkSampleApplicationVisuals.h"
#include "NetworkSampleProcesses.h"
#include "Scene/Components/PrimitiveComponent.h"

#include <imgui.h>

namespace
{
	constexpr std::size_t pingSamples = 120;
	constexpr float sampleInterval = 0.25f;

	const char* GetRoleName(NetworkSampleRole role)
	{
		switch (role)
		{
			case NetworkSampleRole::Offline: return "offline";
			case NetworkSampleRole::Server: return "server";
			case NetworkSampleRole::Client: return "client";
			case NetworkSampleRole::PeerHost: return "peer host";
			case NetworkSampleRole::PeerJoin: return "peer";
			case NetworkSampleRole::Introducer: return "introducer";
			default: return "unknown";
		}
	}

	const char* GetStateName(NetworkSampleRequestState state)
	{
		switch (state)
		{
			case NetworkSampleRequestState::Pending: return "pending";
			case NetworkSampleRequestState::Confirmed: return "confirmed";
			case NetworkSampleRequestState::Rejected: return "rejected";
			case NetworkSampleRequestState::TimedOut: return "timed out";
			case NetworkSampleRequestState::ConnectionLost: return "connection lost";
			case NetworkSampleRequestState::Cancelled: return "cancelled";
			default: return "unknown";
		}
	}

	// text which came from another machine
	void Text(const std::string& text)
	{
		ImGui::TextUnformatted(text.data(), text.data() + text.size());
	}

	std::string Format(const char* format, double value)
	{
		std::array<char, 64> buffer = {};
		std::snprintf(buffer.data(), buffer.size(), format, value);

		return buffer.data();
	}

	bool BeginScrolled(const char* id)
	{
		return ImGui::BeginChild(id, { 0.0f, 0.0f }, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
	}

	// follows new lines as long as the view is at the end
	void EndScrolled()
	{
		if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
			ImGui::SetScrollHereY(1.0f);

		ImGui::EndChild();
	}
}

NetworkSampleInterface::NetworkSampleInterface(NetworkSampleSession& session, NetworkSampleApplicationVisuals& visuals, NetworkSampleProcesses& processes,
	NetworkSampleSettings& settings, NetworkSampleActions actions)
	:
	m_session(session),
	m_visuals(visuals),
	m_processes(processes),
	m_settings(settings),
	m_actions(std::move(actions))
{

}

void NetworkSampleInterface::Update(float deltaTime)
{
	m_sinceSample += deltaTime;

	if (m_sinceSample < sampleInterval)
		return;

	m_sinceSample = 0.0f;

	std::map<ConnectionId, std::deque<float>> pings;

	for (const NetworkSampleConnectionInfo& info : m_session.GetConnections())
	{
		std::deque<float>& samples = pings[info.connection];
		samples = std::move(m_pings[info.connection]);
		samples.push_back(info.statistics.roundTripTime * 1000.0f);

		if (samples.size() > pingSamples)
			samples.pop_front();
	}

	// connections which are gone are dropped
	m_pings = std::move(pings);
}

void NetworkSampleInterface::Draw(const NetworkSampleAim& aim)
{
	const ImVec2 display = ImGui::GetIO().DisplaySize;
	const float width = (std::min)(440.0f, display.x * 0.5f);

	ImGui::SetNextWindowPos({ display.x - width - 8.0f, 8.0f }, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({ width, display.y - 16.0f }, ImGuiCond_FirstUseEver);

	// instances of different sizes share imgui.ini, saved positions could be outside of the window
	if (ImGui::Begin("Networking", nullptr, ImGuiWindowFlags_NoSavedSettings) && ImGui::BeginTabBar("networkTabs", ImGuiTabBarFlags_FittingPolicyScroll))
	{
		const bool isRunning = m_session.IsRunning();

		const auto tab = [](const char* name, const auto& draw)
			{
				if (ImGui::BeginTabItem(name))
				{
					draw();
					ImGui::EndTabItem();
				}
			};

		if (!isRunning)
			tab("Menu", [this]() { DrawMenu(); });
		else
		{
			tab("Session", [this]() { DrawSession(); });
			tab("Chat", [this]() { DrawChat(); });
			tab("Spawn", [&]() { DrawSpawn(aim); });
			tab("Requests", [this]() { DrawRequests(); });
			tab("Network", [this]() { DrawNetwork(); });
		}

		tab("Audio", [this]() { m_visuals.DrawAudioPanel(); });
		tab("Log", [this]() { DrawLog(); });
		tab("Instances", [this]() { DrawInstances(); });

		ImGui::EndTabBar();
	}

	ImGui::End();
}

void NetworkSampleInterface::SetNotice(std::string notice)
{
	m_notice = std::move(notice);
}

NetworkSampleSpawnDescription NetworkSampleInterface::GetSpawnDescription() const
{
	constexpr NetworkSampleObjectKind kinds[] = { NetworkSampleObjectKind::Prop, NetworkSampleObjectKind::Lamp, NetworkSampleObjectKind::Speaker };
	constexpr PrimitiveType shapes[] = { PrimitiveType::Box, PrimitiveType::Sphere, PrimitiveType::Capsule, PrimitiveType::Pyramid };

	NetworkSampleSpawnDescription description;
	description.kind = kinds[m_spawnKind];
	description.shape = shapes[m_spawnShape];
	description.size = { m_spawnSize[0], m_spawnSize[1], m_spawnSize[2] };
	description.color = { m_spawnColor[0], m_spawnColor[1], m_spawnColor[2] };
	description.sound = static_cast<NetworkSampleSound>(m_spawnSound);

	// the height of a capsule has to be larger than its diameter
	if (description.shape == PrimitiveType::Capsule)
		description.size.y = (std::max)(description.size.y, 2.0f * description.size.x + 0.05f);

	return description;
}

void NetworkSampleInterface::DrawMenu()
{
	if (!m_notice.empty())
	{
		ImGui::PushStyleColor(ImGuiCol_Text, { 1.0f, 0.5f, 0.3f, 1.0f });
		ImGui::TextWrapped("%s", m_notice.c_str());
		ImGui::PopStyleColor();
		ImGui::Separator();
	}

	const std::pair<const char*, NetworkSampleRole> roles[] = {
		{ "server with a player", NetworkSampleRole::Server },
		{ "client", NetworkSampleRole::Client },
		{ "peer to peer: host", NetworkSampleRole::PeerHost },
		{ "peer to peer: join", NetworkSampleRole::PeerJoin },
		{ "offline playground", NetworkSampleRole::Offline }
	};

	for (const auto& [name, role] : roles)
		if (ImGui::RadioButton(name, m_settings.role == role))
			m_settings.role = role;

	ImGui::Separator();

	const bool isJoining = m_settings.role == NetworkSampleRole::Client || m_settings.role == NetworkSampleRole::PeerJoin;
	const bool isPeer = m_settings.role == NetworkSampleRole::PeerHost || m_settings.role == NetworkSampleRole::PeerJoin;

	ImGui::BeginDisabled(!isJoining);
	ImGui::InputText("address", m_settings.address.data(), m_settings.address.size());
	ImGui::InputText("server key", m_settings.serverKey.data(), m_settings.serverKey.size());
	ImGui::EndDisabled();

	if (ImGui::InputInt("port", &m_settings.port))
		m_settings.port = std::clamp(m_settings.port, 0, 65535);

	ImGui::InputText("name", m_settings.name.data(), m_settings.name.size());
	ImGui::ColorEdit3("color", m_settings.color.data());

	ImGui::BeginDisabled(isPeer);
	ImGui::Checkbox("TCP instead of UDP (client and server)", &m_settings.isTcp);
	ImGui::EndDisabled();

	ImGui::Checkbox("the player is a bot", &m_settings.isBot);
	ImGui::Checkbox("server or host has a player", &m_settings.hasLocalPlayer);
	ImGui::Checkbox("stay in the session when it is lost", &m_settings.keepsLostSession);

	if (ImGui::CollapsingHeader("simulated bad network (UDP, outgoing)"))
		DrawSimulationSliders();

	if (ImGui::Button("Start", { 160.0f, 0.0f }))
	{
		m_notice.clear();
		m_actions.start();
	}

	ImGui::Separator();
	ImGui::TextWrapped("Keys in a session: arrows walk, J jump, F shoot, G push, B spawn, X remove, T teleport, N ping, H highlight, C follow camera. "
		"W S A E Space Ctrl Shift move the camera, Esc mouse look, Insert hides the windows.");
}

void NetworkSampleInterface::DrawSimulationSliders()
{
	ImGui::SliderFloat("loss", &m_settings.loss, 0.0f, 0.9f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SliderFloat("duplication", &m_settings.duplication, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SliderFloat("latency ms", &m_settings.latency, 0.0f, 1000.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SliderFloat("jitter ms", &m_settings.jitter, 0.0f, 500.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
}

void NetworkSampleInterface::DrawSession()
{
	ImGui::Text("%s, machine %u", GetRoleName(m_session.GetRole()), m_session.GetMachineId().value);
	Text(m_session.GetStatus());

	if (const std::optional<NetworkPublicKey> key = m_session.GetPublicKey())
	{
		const std::string text = key->ToString();
		Text("key: " + text.substr(0, 16) + "...");
		ImGui::SameLine();

		if (ImGui::SmallButton("copy key"))
			ImGui::SetClipboardText(text.c_str());
	}

	if (!m_session.GetMotd().empty())
		Text("motd: " + m_session.GetMotd());

	if (ImGui::Button("Stop"))
		m_actions.stop();

	ImGui::SameLine();

	if (m_session.GetRole() == NetworkSampleRole::Client && m_session.HasLostSession() && ImGui::Button("Reconnect"))
		m_session.Reconnect();

	ImGui::SeparatorText("players");

	if (ImGui::BeginTable("players", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("name");
		ImGui::TableSetupColumn("machine");
		ImGui::TableSetupColumn("score");
		ImGui::TableSetupColumn("id");
		ImGui::TableHeadersRow();

		for (const NetworkSamplePlayerInfo& player : m_session.GetPlayers())
		{
			ImGui::TableNextColumn();
			ImGui::ColorButton("##color", { player.color.x, player.color.y, player.color.z, 1.0f }, ImGuiColorEditFlags_NoTooltip,
				{ ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight() });
			ImGui::SameLine();
			Text(player.isLocal ? player.name + " (you)" : player.name);
			ImGui::TableNextColumn();
			ImGui::Text("%u", player.machine.value);
			ImGui::TableNextColumn();
			ImGui::Text("%u", player.score);
			ImGui::TableNextColumn();
			ImGui::Text("%u:%u", player.id.machine.value, player.id.index);
		}

		ImGui::EndTable();
	}

	DrawConnections();
}

void NetworkSampleInterface::DrawConnections()
{
	ImGui::SeparatorText("connections");
	ImGui::InputText("disconnect text", m_disconnectText.data(), m_disconnectText.size());

	for (const NetworkSampleConnectionInfo& info : m_session.GetConnections())
	{
		ImGui::PushID(static_cast<int>(info.connection.value));

		Text("machine " + std::to_string(info.machine.value) + " at " + info.address);
		ImGui::Text("ping %.1f ms, loss %.1f %%", info.statistics.roundTripTime * 1000.0f, info.statistics.packetLoss * 100.0f);
		ImGui::Text("out %.1f kB/s (%llu kB), in %.1f kB/s (%llu kB)", info.sendRate / 1000.0f, static_cast<unsigned long long>(info.statistics.bytesSent / 1000),
			info.receiveRate / 1000.0f, static_cast<unsigned long long>(info.statistics.bytesReceived / 1000));

		if (const auto samples = m_pings.find(info.connection); samples != m_pings.end() && !samples->second.empty())
		{
			const std::vector<float> values(samples->second.begin(), samples->second.end());
			const float highest = *std::max_element(values.begin(), values.end());

			ImGui::PlotLines("ping ms", values.data(), static_cast<int>(values.size()), 0, nullptr, 0.0f, (std::max)(highest * 1.2f, 5.0f), { 0.0f, 40.0f });
		}

		if (ImGui::SmallButton("disconnect"))
			m_session.Disconnect(info.connection, m_disconnectText.data());

		ImGui::Separator();
		ImGui::PopID();
	}
}

void NetworkSampleInterface::DrawChat()
{
	bool send = ImGui::InputText("##chat", m_chatText.data(), m_chatText.size(), ImGuiInputTextFlags_EnterReturnsTrue);

	ImGui::SameLine();
	send = ImGui::Button("send") || send;

	if (send && m_session.SendChat(m_chatText.data()))
		m_chatText[0] = '\0';

	if (BeginScrolled("chatLines"))
		for (const NetworkSampleChatLine& line : m_session.GetChat())
			Text(line.name + " #" + std::to_string(line.sender.value) + ": " + line.text);

	EndScrolled();
}

void NetworkSampleInterface::DrawSpawn(const NetworkSampleAim& aim)
{
	ImGui::Combo("kind", &m_spawnKind, "prop\0lamp\0speaker\0");

	if (m_spawnKind == 0)
	{
		ImGui::Combo("shape", &m_spawnShape, "box\0sphere\0capsule\0pyramid\0");

		// the ranges which the server accepts
		if (m_spawnShape == 1)
			ImGui::SliderFloat("radius", &m_spawnSize[0], 0.1f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		else if (m_spawnShape == 2)
		{
			m_spawnSize[0] = (std::min)(m_spawnSize[0], 1.0f);
			ImGui::SliderFloat("radius", &m_spawnSize[0], 0.1f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderFloat("height", &m_spawnSize[1], 0.3f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		}
		else
			ImGui::SliderFloat3("half extents", m_spawnSize.data(), 0.1f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	}
	else if (m_spawnKind == 1)
		ImGui::TextWrapped("Only the oldest light is shaded by the engine, so further lamps don't light the scene yet. At most 8 lamps.");

	ImGui::ColorEdit3("color##spawn", m_spawnColor.data());
	ImGui::Combo("sound", &m_spawnSound, "beep\0clap\0chime\0");

	if (ImGui::Button("spawn (B)"))
		m_actions.spawn(1);

	ImGui::SameLine();

	if (ImGui::Button("spawn 10"))
		m_actions.spawn(10);

	ImGui::SameLine();

	if (ImGui::Button("spawn 50"))
		m_actions.spawn(50);

	if (ImGui::Button("spawn a too large one"))
	{
		NetworkSampleSpawnDescription description = GetSpawnDescription();
		description.kind = NetworkSampleObjectKind::Prop;
		description.size = { 10.0f, 10.0f, 10.0f };
		description.position = m_session.GetPointInFront(4.0f, 3.0f);
		m_session.Spawn(description);
	}

	ImGui::SeparatorText("pointed object");

	const NetworkEntityId id = m_session.GetId(aim.pointed);
	ImGui::Text(aim.pointed.IsNull() ? "nothing" : "id %u:%u", id.machine.value, id.index);

	if (ImGui::Button("remove (X)"))
		m_actions.remove();

	ImGui::SameLine();

	if (ImGui::Button("highlight (H)") && !aim.pointed.IsNull())
		m_session.SendHighlight(aim.pointed);

	ImGui::SameLine();

	if (ImGui::Button("stop replicating") && !aim.pointed.IsNull())
		m_session.StopReplicating(aim.pointed);

	ImGui::SeparatorText("player");

	if (ImGui::Button("push (G)"))
		m_actions.push();

	ImGui::SameLine();

	if (ImGui::Button("teleport (T)"))
		m_actions.teleport();

	const NetworkSampleSound sound = static_cast<NetworkSampleSound>(m_spawnSound);

	if (ImGui::Button("ping (N)"))
		m_actions.effect(NetworkSampleEffectKind::Marker, sound);

	ImGui::SameLine();

	if (ImGui::Button("emote"))
		m_actions.effect(NetworkSampleEffectKind::Emote, sound);

	ImGui::SameLine();

	if (ImGui::Button("play the sound there"))
		m_actions.effect(NetworkSampleEffectKind::Sound, sound);

	ImGui::SeparatorText("objects");

	const std::pair<const char*, NetworkSampleObjectKind> kinds[] = { { "props", NetworkSampleObjectKind::Prop }, { "lamps", NetworkSampleObjectKind::Lamp },
		{ "speakers", NetworkSampleObjectKind::Speaker }, { "projectiles", NetworkSampleObjectKind::Projectile } };

	for (const auto& [name, kind] : kinds)
		ImGui::Text("%s: %zu", name, m_session.GetObjects(kind).size());
}

void NetworkSampleInterface::DrawRequests()
{
	const std::vector<NetworkSampleConnectionInfo> connections = m_session.GetConnections();

	m_target = std::clamp(m_target, 0, static_cast<int>(connections.size()));
	const std::string preview = m_target == 0 ? "server or host" : "machine " + std::to_string(connections[m_target - 1].machine.value);

	if (ImGui::BeginCombo("target", preview.c_str()))
	{
		if (ImGui::Selectable("server or host", m_target == 0))
			m_target = 0;

		for (std::size_t i = 0; i < connections.size(); i++)
			if (ImGui::Selectable(("machine " + std::to_string(connections[i].machine.value)).c_str(), m_target == static_cast<int>(i) + 1))
				m_target = static_cast<int>(i) + 1;

		ImGui::EndCombo();
	}

	const ConnectionId target = m_target == 0 ? ConnectionId{} : connections[m_target - 1].connection;

	if (ImGui::Button("echo"))
		m_session.SendEcho(target);

	ImGui::SameLine();

	if (ImGui::Button("slow answer"))
		m_session.SendSlow(m_slowDelay, m_slowTimeout, target);

	ImGui::SameLine();

	if (ImGui::Button("unanswered"))
		m_session.SendUnanswered(target);

	ImGui::SameLine();

	if (ImGui::Button("no handler"))
		m_session.SendUnhandled(target);

	ImGui::SliderFloat("answer after s", &m_slowDelay, 0.0f, 20.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::SliderFloat("timeout s", &m_slowTimeout, 0.5f, 20.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);

	if (ImGui::BeginTable("history", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit))
	{
		ImGui::TableSetupColumn("request");
		ImGui::TableSetupColumn("state");
		ImGui::TableSetupColumn("time");
		ImGui::TableSetupColumn("details", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableHeadersRow();

		// newest first
		const std::deque<NetworkSampleRequestInfo>& requests = m_session.GetRequests();

		for (auto iterator = requests.rbegin(); iterator != requests.rend(); ++iterator)
		{
			const NetworkSampleRequestInfo& request = *iterator;

			ImGui::TableNextColumn();
			Text(std::to_string(request.number) + " " + request.kind);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(GetStateName(request.state));
			ImGui::TableNextColumn();
			ImGui::Text("%.0f ms", request.duration * 1000.0f);
			ImGui::TableNextColumn();

			std::string details = request.text;

			if (request.code != 0)
				details = "code " + std::to_string(request.code) + " " + details;

			if (!request.entity.IsNull())
				details += " id " + std::to_string(request.entity.machine.value) + ":" + std::to_string(request.entity.index);

			if (request.distance > 0.0f)
				details += Format(" at %.1f m", request.distance);

			ImGui::PushTextWrapPos(0.0f);
			Text(details);
			ImGui::PopTextWrapPos();
		}

		ImGui::EndTable();
	}
}

void NetworkSampleInterface::DrawNetwork()
{
	ImGui::SeparatorText("simulated bad network");
	DrawSimulationSliders();

	if (ImGui::Button("apply (restarts the session)"))
		m_actions.start();

	ImGui::SeparatorText("blob to all connections");
	ImGui::SliderInt("kilobytes", &m_blobKilobytes, 0, 1024, "%d", ImGuiSliderFlags_AlwaysClamp);
	ImGui::Checkbox("unreliable (refused when larger than a datagram)", &m_isBlobUnreliable);

	const NetworkDelivery delivery = m_isBlobUnreliable ? NetworkDelivery::Unreliable : NetworkDelivery::Reliable;

	if (ImGui::Button("send"))
		m_session.SendBlob(static_cast<std::size_t>(m_blobKilobytes) * 1024, delivery);

	ImGui::SameLine();

	if (ImGui::Button("send 2 MiB (refused)"))
		m_session.SendBlob(2 * maxSampleBlobSize, delivery);

	ImGui::SeparatorText("counters");

	const NetworkSampleCounters& counters = m_session.GetCounters();

	const std::pair<const char*, std::uint32_t> values[] = {
		{ "errors", counters.errors }, { "ignored packets", counters.ignoredPackets }, { "inputs received", counters.inputsReceived },
		{ "old inputs", counters.oldInputs }, { "chats received", counters.chatsReceived }, { "effects", counters.effects },
		{ "shots", counters.shots }, { "hits", counters.hits }, { "highlights", counters.highlights },
		{ "blobs received", counters.blobsReceived }, { "damaged blobs", counters.damagedBlobs }, { "own blobs arrived", counters.blobReceipts }
	};

	for (const auto& [name, value] : values)
		ImGui::Text("%s: %u", name, value);
}

void NetworkSampleInterface::DrawLog()
{
	if (BeginScrolled("logLines"))
		for (const NetworkSampleLogLine& line : m_session.GetLog())
			Text(Format("%7.1f  ", line.time) + line.text);

	EndScrolled();
}

void NetworkSampleInterface::DrawInstances()
{
	const bool isHosting = m_session.IsRunning() && m_session.GetPort() != 0;

	ImGui::Text("running: %u", m_processes.GetRunningCount());
	ImGui::TextWrapped("Started instances use the address, port and network simulation of the menu, or connect here if this one hosts.");

	ImGui::BeginDisabled(isHosting && m_session.GetRole() != NetworkSampleRole::Server);

	if (ImGui::Button("client"))
		Launch("-client", false);

	ImGui::SameLine();

	if (ImGui::Button("bot client"))
		Launch("-client", true);

	ImGui::EndDisabled();
	ImGui::BeginDisabled(isHosting && m_session.GetRole() == NetworkSampleRole::Server);

	if (ImGui::Button("peer"))
		Launch("-join", false);

	ImGui::SameLine();

	if (ImGui::Button("bot peer"))
		Launch("-join", true);

	ImGui::EndDisabled();

	if (ImGui::Button("dedicated server"))
		Launch("-dedicated", false);

	ImGui::SameLine();

	if (ImGui::Button("introducer"))
		Launch("-introducer", false);

	ImGui::SameLine();

	if (ImGui::Button("close all"))
		m_processes.CloseAll();

	if (!m_processes.GetLastError().empty())
		Text(m_processes.GetLastError());

	ImGui::SeparatorText("checks");
	ImGui::InputText("filter", m_checkFilter.data(), m_checkFilter.size());

	ImGui::BeginDisabled(m_processes.IsChecking());

	if (ImGui::Button("run checks"))
		m_processes.StartChecks(m_checkFilter.data());

	ImGui::EndDisabled();

	if (BeginScrolled("checkLines"))
		for (const std::string& line : m_processes.GetCheckLines())
		{
			const bool isPass = line.starts_with("PASS");
			const bool isFail = line.starts_with("FAIL");

			if (isPass || isFail)
				ImGui::PushStyleColor(ImGuiCol_Text, isPass ? ImVec4(0.4f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.35f, 0.35f, 1.0f));

			Text(line);

			if (isPass || isFail)
				ImGui::PopStyleColor();
		}

	EndScrolled();
}

void NetworkSampleInterface::Launch(const char* mode, bool isBot)
{
	const std::string_view modeName = mode;
	const bool isWindowed = modeName == "-client" || modeName == "-join";
	const bool isHosting = m_session.IsRunning() && m_session.GetPort() != 0;

	std::string address = m_settings.address.data();
	int port = m_settings.port;

	if (isHosting)
	{
		address = "127.0.0.1";
		port = m_session.GetPort();

		// the port is taken by this instance
		if (!isWindowed)
			port = port < 65535 ? port + 1 : port - 1;
	}

	std::vector<std::string> arguments = { mode, "-port", std::to_string(port) };

	const auto add = [&arguments](const char* name, float value)
		{
			if (value > 0.0f)
			{
				arguments.push_back(name);
				arguments.push_back(std::to_string(value));
			}
		};

	add("-loss", m_settings.loss);
	add("-duplication", m_settings.duplication);
	add("-latency", m_settings.latency);
	add("-jitter", m_settings.jitter);

	if (m_settings.isTcp && (modeName == "-client" || modeName == "-dedicated"))
		arguments.push_back("-tcp");

	// the own one of a server or host, otherwise the one from the menu
	if (isWindowed)
	{
		std::string key = m_settings.serverKey.data();

		if (const std::optional<NetworkPublicKey> own = m_session.GetPublicKey())
			key = own->ToString();

		// something else would end the new instance
		if (NetworkPublicKey::FromString(key))
		{
			arguments.push_back("-key");
			arguments.push_back(std::move(key));
		}
	}

	if (isWindowed)
	{
		// quotes can't be passed, everything else is kept together by them
		std::erase(address, '"');

		if (!address.empty())
		{
			arguments.push_back("-address");
			arguments.push_back("\"" + address + "\"");
		}

		if (isBot)
		{
			arguments.push_back("-bot");
			arguments.push_back("-name");
			arguments.push_back("bot" + std::to_string(m_tile));
		}

		arguments.push_back("-tile");
		arguments.push_back(std::to_string(m_tile));
	}

	if (m_processes.Launch(arguments) && isWindowed)
		m_tile = (m_tile + 1) % 4;
}
