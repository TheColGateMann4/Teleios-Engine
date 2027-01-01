#pragma once
#include "Networking/NetworkClient.h"
#include "Networking/NetworkServer.h"

#include <chrono>
#include <thread>

namespace NetworkTestTools
{
	inline NetworkOptions GetOptions(NetworkProtocol protocol)
	{
		NetworkOptions options;
		options.SetProtocol(protocol);
		return options;
	}

	// a client which only takes the owner of the key of this server
	inline std::unique_ptr<NetworkClient> CreateClient(const NetworkServer& server, NetworkOptions options)
	{
		options.SetServerKey(server.GetPublicKey());
		return NetworkClient::Create(options);
	}

	struct DisconnectRecord
	{
		unsigned int count = 0;
		DisconnectReason reason = DisconnectReason::LocalRequest;
		std::string text;

		void Watch(NetworkEndpoint& endpoint)
		{
			endpoint.SetDisconnectedHandler([this](ConnectionId, DisconnectReason reason_, const std::string& text_)
				{
					count++;
					reason = reason_;
					text = text_;
				});
		}
	};

	// updates the endpoints until done, returns false after the deadline
	template<typename TCondition>
	bool Pump(std::initializer_list<NetworkEndpoint*> endpoints, TCondition isDone, float deadline = 10.0f)
	{
		using Clock = std::chrono::steady_clock;

		const Clock::time_point start = Clock::now();
		Clock::time_point last = start;

		while (!isDone())
		{
			const Clock::time_point now = Clock::now();
			const float deltaTime = std::chrono::duration<float>(now - last).count();
			last = now;

			for (NetworkEndpoint* pEndpoint : endpoints)
				pEndpoint->Update(deltaTime);

			if (std::chrono::duration<float>(now - start).count() > deadline)
				return false;

			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}

		return true;
	}

	// connects and waits until both sides know about it
	inline bool Connect(NetworkServer& server, NetworkClient& client, const std::string& host = "127.0.0.1")
	{
		const std::size_t count = server.GetConnections().size();
		client.Connect(host, server.GetPort());

		return Pump({ &server, &client }, [&]() { return client.GetState() == NetworkClientState::Connected && server.GetConnections().size() == count + 1; });
	}
}
