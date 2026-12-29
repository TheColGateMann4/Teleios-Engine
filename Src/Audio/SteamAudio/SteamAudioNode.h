#pragma once
#include "Includes/CppIncludes.h"
#include "Audio/SteamAudio/MiniaudioInclude.h"

// internal to the Steam Audio backend
// node of the miniaudio graph with a stereo output
class SteamAudioNode
{
public:
	SteamAudioNode(const SteamAudioNode&) = delete;
	SteamAudioNode& operator=(const SteamAudioNode&) = delete;
	virtual ~SteamAudioNode();

public: // game thread
	// sends the output into another node which has an input
	void ConnectTo(SteamAudioNode& target);
	void ConnectTo(ma_node* pTarget);

protected:
	SteamAudioNode() = default;

	void Initialize(ma_node_graph& graph, bool hasInput);

	// removes the node from the graph and waits for the audio thread to leave it
	// derived destructors have to call it before their members go away
	void Disconnect() noexcept;

	// audio thread. input is nullptr without an input
	virtual void Process(const float* input, float* output, unsigned int frameCount) noexcept = 0;

private:
	struct Node
	{
		ma_node_base base; // has to be first
		SteamAudioNode* pOwner;
	};

	static void OnProcess(ma_node* pNode, const float** ppFramesIn, ma_uint32* pFrameCountIn, float** ppFramesOut, ma_uint32* pFrameCountOut);

private:
	Node m_node = {};
	bool m_isInitialized = false;
};
