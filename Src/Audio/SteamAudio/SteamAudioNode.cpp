#include "SteamAudioNode.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

SteamAudioNode::~SteamAudioNode()
{
	Disconnect();
}

void SteamAudioNode::ConnectTo(SteamAudioNode& target)
{
	ConnectOutput(0, target);
}

void SteamAudioNode::ConnectTo(ma_node* pTarget)
{
	THROW_INTERNAL_ERROR_IF("Failed to connect audio node", ma_node_attach_output_bus(&m_node, 0, pTarget, 0) != MA_SUCCESS);
}

void SteamAudioNode::ConnectOutput(unsigned int outputBusIndex, SteamAudioNode& target)
{
	THROW_INTERNAL_ERROR_IF("Failed to connect audio node", ma_node_attach_output_bus(&m_node, outputBusIndex, &target.m_node, 0) != MA_SUCCESS);
}

void SteamAudioNode::Initialize(ma_node_graph& graph, bool hasInput, unsigned int outputBusCount)
{
	THROW_INTERNAL_ERROR_IF("Audio node supports only 1 or 2 output buses", outputBusCount != 1 && outputBusCount != 2);
	THROW_INTERNAL_ERROR_IF("Audio mixer node supports only 1 output bus", hasInput && outputBusCount != 1);

	static const ma_node_vtable sourceVtable = { &SteamAudioNode::OnProcess, nullptr, 0, 1, 0 };
	// two outputs take miniaudio's caching path, so without continuous processing an inputless node is skipped
	static const ma_node_vtable dualSourceVtable = { &SteamAudioNode::OnProcess, nullptr, 0, 2, MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT };
	// runs also without input, for tails of effects
	static const ma_node_vtable mixerVtable = { &SteamAudioNode::OnProcess, nullptr, 1, 1, MA_NODE_FLAG_CONTINUOUS_PROCESSING };

	const ma_uint32 inputChannelCount = 2;
	const ma_uint32 outputChannels[2] = { 2, 2 };

	ma_node_config config = ma_node_config_init();
	config.vtable = hasInput ? &mixerVtable : (outputBusCount == 2 ? &dualSourceVtable : &sourceVtable);
	config.pInputChannels = hasInput ? &inputChannelCount : nullptr;
	config.pOutputChannels = outputChannels;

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

void SteamAudioNode::ProcessMultiOutput(const float* input, float** outputs, unsigned int outputBusCount, unsigned int frameCount) noexcept
{
	Process(input, outputs[0], frameCount);

	if (outputBusCount >= 2 && outputs[1] != nullptr)
		std::fill(outputs[1], outputs[1] + static_cast<size_t>(frameCount) * 2, 0.0f);
}

void SteamAudioNode::OnProcess(ma_node* pNode, const float** ppFramesIn, ma_uint32* pFrameCountIn, float** ppFramesOut, ma_uint32* pFrameCountOut)
{
	const float* input = ppFramesIn != nullptr ? ppFramesIn[0] : nullptr;

	static_cast<Node*>(pNode)->pOwner->ProcessMultiOutput(input, ppFramesOut, ma_node_get_output_bus_count(pNode), *pFrameCountOut);
}
