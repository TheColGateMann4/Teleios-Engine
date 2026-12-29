#include "SteamAudioNode.h"
#include "Macros/ErrorMacros.h"

SteamAudioNode::~SteamAudioNode()
{
	Disconnect();
}

void SteamAudioNode::ConnectTo(SteamAudioNode& target)
{
	ConnectTo(&target.m_node);
}

void SteamAudioNode::ConnectTo(ma_node* pTarget)
{
	THROW_INTERNAL_ERROR_IF("Failed to connect audio node", ma_node_attach_output_bus(&m_node, 0, pTarget, 0) != MA_SUCCESS);
}

void SteamAudioNode::Initialize(ma_node_graph& graph, bool hasInput)
{
	static const ma_node_vtable sourceVtable = { &SteamAudioNode::OnProcess, nullptr, 0, 1, 0 };
	// runs also without input, for tails of effects
	static const ma_node_vtable mixerVtable = { &SteamAudioNode::OnProcess, nullptr, 1, 1, MA_NODE_FLAG_CONTINUOUS_PROCESSING };

	const ma_uint32 channelCount = 2;

	ma_node_config config = ma_node_config_init();
	config.vtable = hasInput ? &mixerVtable : &sourceVtable;
	config.pInputChannels = hasInput ? &channelCount : nullptr;
	config.pOutputChannels = &channelCount;

	m_node.pOwner = this;

	THROW_INTERNAL_ERROR_IF("Failed to create audio node", ma_node_init(&graph, &config, nullptr, &m_node) != MA_SUCCESS);

	m_isInitialized = true;
}

void SteamAudioNode::Disconnect() noexcept
{
	if (m_isInitialized)
		ma_node_uninit(&m_node, nullptr);

	m_isInitialized = false;
}

void SteamAudioNode::OnProcess(ma_node* pNode, const float** ppFramesIn, ma_uint32* pFrameCountIn, float** ppFramesOut, ma_uint32* pFrameCountOut)
{
	const float* input = ppFramesIn != nullptr ? ppFramesIn[0] : nullptr;

	static_cast<Node*>(pNode)->pOwner->Process(input, ppFramesOut[0], *pFrameCountOut);
}
