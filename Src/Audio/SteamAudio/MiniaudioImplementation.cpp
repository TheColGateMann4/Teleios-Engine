// compiles miniaudio itself, must not include Includes/CppIncludes.h: its NOSOUND and similar macros break miniaudio's use of windows.h
// miniaudio decodes Vorbis if stb_vorbis is declared before its implementation, the code of stb_vorbis follows it
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

#define MINIAUDIO_IMPLEMENTATION
#include "Audio/SteamAudio/MiniaudioInclude.h"

ma_decoding_backend_vtable** SoundDecoding::GetBackends(ma_uint32& count)
{
	static ma_decoding_backend_vtable* backends[] = { &g_ma_decoding_backend_vtable_stbvorbis };
	count = 1;

	return backends;
}

ma_decoder_config SoundDecoding::MakeDecoderConfig(ma_uint32 channelCount, ma_uint32 sampleRate)
{
	ma_decoder_config config = ma_decoder_config_init(ma_format_f32, channelCount, sampleRate);
	config.ppCustomBackendVTables = GetBackends(config.customBackendCount);

	return config;
}

// a third party file which was not written for all warnings being on
#undef STB_VORBIS_HEADER_ONLY
#pragma warning(push, 0)
#pragma warning(disable : 4701 4703)
#include <stb_vorbis.c>
#pragma warning(pop)

// short names which it leaves behind
#undef L
#undef C
#undef R
