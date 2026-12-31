#pragma once
// internal to the Steam Audio backend
// every include of miniaudio.h has to see the same defines, or struct layouts differ
#define MA_NO_ENCODING
#define MA_NO_GENERATION

#include <miniaudio.h>

namespace SoundDecoding
{
	// decoding backends to use beside the ones built into miniaudio: the one for Vorbis. It has to be tried first,
	// since miniaudio tries MP3 before Vorbis when it has no extension to go by, and could take OGG data for MP3
	ma_decoding_backend_vtable** GetBackends(ma_uint32& count);

	// for a decoder of a sound file in memory, 0 keeps the channels or the rate of the file
	ma_decoder_config MakeDecoderConfig(ma_uint32 channelCount, ma_uint32 sampleRate);
}
