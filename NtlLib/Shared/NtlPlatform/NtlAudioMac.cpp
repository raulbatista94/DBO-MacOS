//*****************************************************************************
// NtlAudioMac.cpp - the audio engine behind the game's FMOD calls (macOS only)
//
// NtlSound is written against FMOD's C++ API and FMOD has no macOS binary in this repository. This file implements the
// subset of that API the game uses on top of SDL3 audio:
//   * sounds       WAV (PCM and IMA/MS ADPCM), Ogg Vorbis (libvorbisfile) and MP3 (mpg123), from memory or from a file;
//                  everything is decoded at creation to 16 bit samples (a stream is the same, only opened lazily by FMOD)
//   * channels     one voice each: volume, pitch, pause, mute, loop, position, 3D (distance and pan from the listener)
//   * groups       a tree of channel groups; volume, mute and pitch multiply down the tree
//   * fades        addFadePoint / getDSPClock automate the volume of a channel or group
//   * DSP effects  accepted and ignored
// The mixer runs in the SDL audio callback thread and all shared state is behind one mutex.
// A Channel is not a pointer: its address is a handle (slot + generation), like FMOD's, so a finished channel reports
// FMOD_ERR_INVALID_HANDLE instead of touching a newer sound.
//*****************************************************************************
#if defined(__APPLE__)

#include "../../../DboClient/Lib/NtlSound/fmod/fmod.hpp"

#include <SDL3/SDL.h>
#include <vorbis/vorbisfile.h>
#include <mpg123.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace
{
	constexpr int		kOutputRate		= 48000;
	constexpr int		kMaxVoices		= 192;
	constexpr uint64_t	kVoiceTag		= 1ull << 62;
	const bool			g_trace			= getenv("OPENDBO_TRACE_AUDIO") != nullptr;

	//-------------------------------------------------------------------------------------------------------------
	// Decoded sounds
	//-------------------------------------------------------------------------------------------------------------
	struct sSound
	{
		std::vector<int16_t>	samples;			// interleaved
		int						channels = 2;
		int						rate = 44100;
		unsigned int			mode = 0;
		size_t					Frames() const { return channels ? samples.size() / channels : 0; }
	};

	uint16_t ReadU16(const uint8_t* bytes) { return (uint16_t)(bytes[0] | (bytes[1] << 8)); }
	uint32_t ReadU32(const uint8_t* bytes) { return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24); }
	int16_t Clamp16(int value) { return (int16_t)std::max(-32768, std::min(32767, value)); }

	//--- IMA ADPCM ---
	const int kImaStep[89] = { 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };
	const int kImaIndex[16] = { -1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8 };

	struct sImaState { int predictor = 0; int index = 0; };
	int16_t ImaDecode(sImaState& state, int nibble)
	{
		int step = kImaStep[state.index];
		int diff = step >> 3;
		if (nibble & 1) diff += step >> 2;
		if (nibble & 2) diff += step >> 1;
		if (nibble & 4) diff += step;
		if (nibble & 8) diff = -diff;
		state.predictor = std::max(-32768, std::min(32767, state.predictor + diff));
		state.index = std::max(0, std::min(88, state.index + kImaIndex[nibble]));
		return (int16_t)state.predictor;
	}

	void DecodeImaAdpcm(const uint8_t* data, size_t size, int channels, int blockAlign, std::vector<int16_t>& out)
	{
		for (size_t blockStart = 0; blockStart + 4 * channels <= size; blockStart += blockAlign)
		{
			const uint8_t* block = data + blockStart;
			size_t blockSize = std::min<size_t>(blockAlign, size - blockStart);
			std::vector<sImaState> states(channels);
			std::vector<std::vector<int16_t>> perChannel(channels);
			for (int channel = 0; channel < channels; ++channel)
			{
				states[channel].predictor = (int16_t)ReadU16(block + 4 * channel);
				states[channel].index = std::min<int>(88, block[4 * channel + 2]);
				perChannel[channel].push_back((int16_t)states[channel].predictor);
			}
			size_t offset = 4 * channels;
			while (offset + 4 * channels <= blockSize)		// groups of 4 bytes (8 samples) per channel
			{
				for (int channel = 0; channel < channels; ++channel)
					for (int byteIndex = 0; byteIndex < 4; ++byteIndex)
					{
						uint8_t value = block[offset + 4 * channel + byteIndex];
						perChannel[channel].push_back(ImaDecode(states[channel], value & 0xF));
						perChannel[channel].push_back(ImaDecode(states[channel], value >> 4));
					}
				offset += 4 * channels;
			}
			for (size_t frame = 0; frame < perChannel[0].size(); ++frame)
				for (int channel = 0; channel < channels; ++channel)
					out.push_back(frame < perChannel[channel].size() ? perChannel[channel][frame] : 0);
		}
	}

	//--- Microsoft ADPCM ---
	const int kMsAdapt[16] = { 230,230,230,230,307,409,512,614,768,614,512,409,307,230,230,230 };
	const int kMsCoef1[7] = { 256,512,0,192,240,460,392 };
	const int kMsCoef2[7] = { 0,-256,0,64,0,-208,-232 };

	void DecodeMsAdpcm(const uint8_t* data, size_t size, int channels, int blockAlign, std::vector<int16_t>& out)
	{
		for (size_t blockStart = 0; blockStart + 7 * channels <= size; blockStart += blockAlign)
		{
			const uint8_t* block = data + blockStart;
			size_t blockSize = std::min<size_t>(blockAlign, size - blockStart);
			int predictor[2] = {}, delta[2] = {}, sample1[2] = {}, sample2[2] = {};
			size_t offset = 0;
			for (int channel = 0; channel < channels; ++channel) predictor[channel] = std::min<int>(6, block[offset++]);
			for (int channel = 0; channel < channels; ++channel) { delta[channel] = (int16_t)ReadU16(block + offset); offset += 2; }
			for (int channel = 0; channel < channels; ++channel) { sample1[channel] = (int16_t)ReadU16(block + offset); offset += 2; }
			for (int channel = 0; channel < channels; ++channel) { sample2[channel] = (int16_t)ReadU16(block + offset); offset += 2; }
			for (int channel = 0; channel < channels; ++channel) out.push_back((int16_t)sample2[channel]);
			for (int channel = 0; channel < channels; ++channel) out.push_back((int16_t)sample1[channel]);
			int nibbleIndex = 0;
			size_t nibbleCount = (blockSize - offset) * 2;
			for (size_t nibblePos = 0; nibblePos < nibbleCount; ++nibblePos)
			{
				int channel = channels == 2 ? (int)(nibblePos & 1) : 0;
				uint8_t value = block[offset + nibblePos / 2];
				int nibble = (nibblePos & 1) ? (value & 0xF) : (value >> 4);
				int signedNibble = nibble >= 8 ? nibble - 16 : nibble;
				int prediction = (sample1[channel] * kMsCoef1[predictor[channel]] + sample2[channel] * kMsCoef2[predictor[channel]]) / 256;
				int sample = Clamp16(prediction + signedNibble * delta[channel]);
				sample2[channel] = sample1[channel];
				sample1[channel] = sample;
				delta[channel] = std::max(16, (kMsAdapt[nibble] * delta[channel]) / 256);
				out.push_back((int16_t)sample);
				(void)nibbleIndex;
			}
		}
	}

	bool DecodeWav(const uint8_t* data, size_t size, sSound& sound)
	{
		if (size < 12 || memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0)
			return false;
		int format = 0, channels = 0, rate = 0, bits = 0, blockAlign = 0;
		const uint8_t* payload = nullptr;
		size_t payloadSize = 0;
		for (size_t offset = 12; offset + 8 <= size; )
		{
			uint32_t chunkSize = ReadU32(data + offset + 4);
			const uint8_t* chunk = data + offset + 8;
			size_t available = std::min<size_t>(chunkSize, size - (offset + 8));
			if (memcmp(data + offset, "fmt ", 4) == 0 && available >= 16)
			{
				format = ReadU16(chunk); channels = ReadU16(chunk + 2); rate = (int)ReadU32(chunk + 4);
				blockAlign = ReadU16(chunk + 12); bits = ReadU16(chunk + 14);
				if (format == 0xFFFE && available >= 26)		// WAVE_FORMAT_EXTENSIBLE: the real tag is the first GUID word
					format = ReadU16(chunk + 24);
			}
			else if (memcmp(data + offset, "data", 4) == 0)
			{
				payload = chunk;
				payloadSize = available;
				break;
			}
			offset += 8 + chunkSize + (chunkSize & 1);
		}
		if (!payload || channels < 1 || channels > 2 || rate <= 0)
			return false;

		sound.channels = channels;
		sound.rate = rate;
		if (format == 1)		// PCM
		{
			size_t bytesPerSample = bits / 8;
			size_t count = bytesPerSample ? payloadSize / bytesPerSample : 0;
			sound.samples.resize(count);
			for (size_t index = 0; index < count; ++index)
			{
				const uint8_t* sample = payload + index * bytesPerSample;
				switch (bits)
				{
				case 8:  sound.samples[index] = (int16_t)((sample[0] - 128) << 8); break;
				case 16: sound.samples[index] = (int16_t)ReadU16(sample); break;
				case 24: sound.samples[index] = (int16_t)ReadU16(sample + 1); break;
				case 32: sound.samples[index] = (int16_t)ReadU16(sample + 2); break;
				default: return false;
				}
			}
			return true;
		}
		if (format == 3 && bits == 32)		// IEEE float
		{
			size_t count = payloadSize / 4;
			sound.samples.resize(count);
			for (size_t index = 0; index < count; ++index)
			{
				float value;
				memcpy(&value, payload + index * 4, 4);
				sound.samples[index] = Clamp16((int)(value * 32767.0f));
			}
			return true;
		}
		if (format == 0x11) { DecodeImaAdpcm(payload, payloadSize, channels, blockAlign, sound.samples); return !sound.samples.empty(); }
		if (format == 0x02) { DecodeMsAdpcm(payload, payloadSize, channels, blockAlign, sound.samples); return !sound.samples.empty(); }
		fprintf(stderr, "[OpenDBO audio] unsupported WAV format tag 0x%x\n", format);
		return false;
	}

	//--- Ogg Vorbis from memory ---
	struct sMemoryFile { const uint8_t* data; size_t size; size_t position; };
	size_t MemoryRead(void* buffer, size_t blockSize, size_t blockCount, void* source)
	{
		sMemoryFile* file = static_cast<sMemoryFile*>(source);
		size_t wanted = blockSize * blockCount, available = file->size - file->position;
		size_t count = std::min(wanted, available);
		memcpy(buffer, file->data + file->position, count);
		file->position += count;
		return blockSize ? count / blockSize : 0;
	}
	int MemorySeek(void* source, ogg_int64_t offset, int whence)
	{
		sMemoryFile* file = static_cast<sMemoryFile*>(source);
		ogg_int64_t target = whence == SEEK_SET ? offset : whence == SEEK_CUR ? (ogg_int64_t)file->position + offset : (ogg_int64_t)file->size + offset;
		if (target < 0 || target > (ogg_int64_t)file->size) return -1;
		file->position = (size_t)target;
		return 0;
	}
	long MemoryTell(void* source) { return (long)static_cast<sMemoryFile*>(source)->position; }

	bool DecodeOgg(const uint8_t* data, size_t size, sSound& sound)
	{
		if (size < 4 || memcmp(data, "OggS", 4) != 0)
			return false;
		sMemoryFile file = { data, size, 0 };
		ov_callbacks callbacks = { MemoryRead, MemorySeek, nullptr, MemoryTell };
		OggVorbis_File vorbis;
		if (ov_open_callbacks(&file, &vorbis, nullptr, 0, callbacks) < 0)
			return false;
		vorbis_info* info = ov_info(&vorbis, -1);
		sound.channels = std::min(info->channels, 2);
		sound.rate = (int)info->rate;
		std::vector<char> buffer(16384);
		for (;;)
		{
			int section = 0;
			long got = ov_read(&vorbis, buffer.data(), (int)buffer.size(), 0, 2, 1, &section);
			if (got <= 0)
				break;
			const int16_t* samples = reinterpret_cast<const int16_t*>(buffer.data());
			size_t count = (size_t)got / 2;
			if (info->channels <= 2)
				sound.samples.insert(sound.samples.end(), samples, samples + count);
			else
				for (size_t index = 0; index + info->channels <= count; index += info->channels)	// keep the first two channels
				{
					sound.samples.push_back(samples[index]);
					sound.samples.push_back(samples[index + 1]);
				}
		}
		ov_clear(&vorbis);
		return !sound.samples.empty();
	}

	bool DecodeMp3(const uint8_t* data, size_t size, sSound& sound)
	{
		static bool initialised = (mpg123_init() == MPG123_OK);
		if (!initialised) return false;
		int error = 0;
		mpg123_handle* handle = mpg123_new(nullptr, &error);
		if (!handle) return false;
		mpg123_param(handle, MPG123_FLAGS, MPG123_FORCE_STEREO | MPG123_QUIET, 0);
		bool ok = false;
		if (mpg123_open_feed(handle) == MPG123_OK && mpg123_feed(handle, data, size) == MPG123_OK)
		{
			long rate = 0; int channels = 0, encoding = 0;
			unsigned char buffer[16384];
			size_t done = 0;
			int result;
			mpg123_format_none(handle);
			mpg123_format(handle, 8000, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			mpg123_format(handle, 11025, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			mpg123_format(handle, 12000, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			mpg123_format(handle, 16000, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			mpg123_format(handle, 22050, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			mpg123_format(handle, 24000, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			mpg123_format(handle, 32000, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			mpg123_format(handle, 44100, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			mpg123_format(handle, 48000, MPG123_STEREO, MPG123_ENC_SIGNED_16);
			while ((result = mpg123_read(handle, buffer, sizeof(buffer), &done)) == MPG123_OK || result == MPG123_NEW_FORMAT || done > 0)
			{
				if (result == MPG123_NEW_FORMAT)
				{
					mpg123_getformat(handle, &rate, &channels, &encoding);
					sound.rate = (int)rate;
					sound.channels = 2;
				}
				const int16_t* samples = reinterpret_cast<const int16_t*>(buffer);
				sound.samples.insert(sound.samples.end(), samples, samples + done / 2);
				if (result != MPG123_OK && result != MPG123_NEW_FORMAT) break;
				ok = true;
			}
		}
		mpg123_delete(handle);
		return ok && !sound.samples.empty();
	}

	bool DecodeAny(const uint8_t* data, size_t size, sSound& sound)
	{
		return DecodeWav(data, size, sound) || DecodeOgg(data, size, sound) || DecodeMp3(data, size, sound);
	}

	//-------------------------------------------------------------------------------------------------------------
	// Mixer state
	//-------------------------------------------------------------------------------------------------------------
	struct sFadePoint { unsigned long long clock; float volume; };

	struct sGroup
	{
		sGroup*					parent = nullptr;
		float					volume = 1.0f;
		float					pitch = 1.0f;
		bool					muted = false;
		unsigned int			mode = 0;
		float					minDistance = 1.0f, maxDistance = 10000.0f;
		std::vector<sFadePoint>	fades;
		char					name[64] = {};
	};

	struct sVoice
	{
		bool					active = false;
		uint32_t				generation = 0;
		sSound*					sound = nullptr;
		sGroup*					group = nullptr;
		double					position = 0.0;			// in source frames
		float					volume = 1.0f;
		float					pitch = 1.0f;
		float					appliedGain[2] = { 0.0f, 0.0f };
		bool					muted = false;
		bool					paused = false;
		bool					looping = false;
		bool					is3D = false;
		float					worldPosition[3] = {};
		float					minDistance = 1.0f, maxDistance = 10000.0f;
		std::vector<sFadePoint>	fades;
	};

	std::mutex					g_lock;
	sVoice						g_voices[kMaxVoices];
	sGroup						g_master;
	std::vector<std::unique_ptr<sGroup>> g_groups;
	std::vector<std::unique_ptr<sSound>> g_sounds;
	float						g_listenerPosition[3] = {}, g_listenerForward[3] = { 0, 0, 1 }, g_listenerUp[3] = { 0, 1, 0 };
	unsigned long long			g_dspClock = 0;
	SDL_AudioStream*			g_stream = nullptr;
	bool						g_ownsAudio = false;

	bool IsVoiceHandle(const void* object) { return (reinterpret_cast<uintptr_t>(object) & kVoiceTag) != 0; }

	sVoice* ResolveVoice(const void* object)		// caller holds g_lock
	{
		uint64_t handle = reinterpret_cast<uintptr_t>(object);
		if (!(handle & kVoiceTag)) return nullptr;
		size_t slot = (size_t)(handle & 0xFFFF);
		uint32_t generation = (uint32_t)((handle >> 16) & 0xFFFFFFFF);
		if (slot >= (size_t)kMaxVoices) return nullptr;
		sVoice& voice = g_voices[slot];
		return voice.active && voice.generation == generation ? &voice : nullptr;
	}

	sGroup* ResolveGroup(const void* object) { return IsVoiceHandle(object) ? nullptr : (object ? const_cast<sGroup*>(static_cast<const sGroup*>(object)) : &g_master); }

	float FadeGain(const std::vector<sFadePoint>& fades)
	{
		if (fades.empty()) return 1.0f;
		if (g_dspClock <= fades.front().clock) return fades.front().clock == g_dspClock ? fades.front().volume : 1.0f;
		for (size_t index = 1; index < fades.size(); ++index)
			if (g_dspClock <= fades[index].clock)
			{
				double span = (double)(fades[index].clock - fades[index - 1].clock);
				double along = span > 0 ? (double)(g_dspClock - fades[index - 1].clock) / span : 1.0;
				return (float)(fades[index - 1].volume + (fades[index].volume - fades[index - 1].volume) * along);
			}
		return fades.back().volume;
	}

	void GroupChain(const sGroup* group, float& gain, float& pitch, bool& muted)
	{
		for (const sGroup* walk = group; walk; walk = walk->parent)
		{
			gain *= walk->volume * FadeGain(walk->fades);
			pitch *= walk->pitch;
			if (walk->muted) muted = true;
		}
	}

	bool InGroup(const sGroup* group, const sGroup* ancestor)
	{
		for (const sGroup* walk = group; walk; walk = walk->parent)
			if (walk == ancestor) return true;
		return false;
	}

	void Mix(float* output, int frames)			// caller holds g_lock; output is interleaved stereo, already zeroed
	{
		const float listenerRight[3] = {
			g_listenerForward[1] * g_listenerUp[2] - g_listenerForward[2] * g_listenerUp[1],
			g_listenerForward[2] * g_listenerUp[0] - g_listenerForward[0] * g_listenerUp[2],
			g_listenerForward[0] * g_listenerUp[1] - g_listenerForward[1] * g_listenerUp[0] };
		const float rightLength = std::sqrt(listenerRight[0] * listenerRight[0] + listenerRight[1] * listenerRight[1] + listenerRight[2] * listenerRight[2]);

		for (sVoice& voice : g_voices)
		{
			if (!voice.active || voice.paused || !voice.sound) continue;
			const sSound& sound = *voice.sound;
			const size_t totalFrames = sound.Frames();
			if (totalFrames == 0) { voice.active = false; continue; }

			float gain = voice.volume * FadeGain(voice.fades), pitch = voice.pitch;
			bool muted = voice.muted;
			GroupChain(voice.group, gain, pitch, muted);
			if (muted) gain = 0.0f;

			float pan = 0.0f;			// -1 left .. +1 right
			if (voice.is3D)
			{
				float toSource[3] = { voice.worldPosition[0] - g_listenerPosition[0], voice.worldPosition[1] - g_listenerPosition[1], voice.worldPosition[2] - g_listenerPosition[2] };
				float distance = std::sqrt(toSource[0] * toSource[0] + toSource[1] * toSource[1] + toSource[2] * toSource[2]);
				float effective = std::min(std::max(distance, voice.minDistance), voice.maxDistance);
				gain *= voice.minDistance / std::max(effective, 0.0001f);		// inverse roll-off
				if (distance > 0.001f && rightLength > 0.0001f)
					pan = (toSource[0] * listenerRight[0] + toSource[1] * listenerRight[1] + toSource[2] * listenerRight[2]) / (distance * rightLength);
			}
			const float targetLeft = gain * std::sqrt(0.5f * (1.0f - pan * 0.7f)) * 1.4142f * 0.7071f;
			const float targetRight = gain * std::sqrt(0.5f * (1.0f + pan * 0.7f)) * 1.4142f * 0.7071f;

			const double step = (double)sound.rate / kOutputRate * pitch;
			float leftGain = voice.appliedGain[0], rightGain = voice.appliedGain[1];
			const float leftDelta = (targetLeft - leftGain) / std::max(frames, 1);
			const float rightDelta = (targetRight - rightGain) / std::max(frames, 1);

			for (int frame = 0; frame < frames; ++frame)
			{
				size_t index = (size_t)voice.position;
				if (index >= totalFrames)
				{
					if (voice.looping) { voice.position = std::fmod(voice.position, (double)totalFrames); index = (size_t)voice.position; }
					else { voice.active = false; break; }
				}
				size_t next = index + 1 < totalFrames ? index + 1 : (voice.looping ? 0 : index);
				float fraction = (float)(voice.position - (double)index);
				float sampleLeft, sampleRight;
				if (sound.channels == 2)
				{
					const int16_t* current = &sound.samples[index * 2];
					const int16_t* following = &sound.samples[next * 2];
					sampleLeft = (current[0] + (following[0] - current[0]) * fraction) * (1.0f / 32768.0f);
					sampleRight = (current[1] + (following[1] - current[1]) * fraction) * (1.0f / 32768.0f);
				}
				else
				{
					float mono = (sound.samples[index] + (sound.samples[next] - sound.samples[index]) * fraction) * (1.0f / 32768.0f);
					sampleLeft = sampleRight = mono;
				}
				leftGain += leftDelta;
				rightGain += rightDelta;
				output[frame * 2] += sampleLeft * leftGain;
				output[frame * 2 + 1] += sampleRight * rightGain;
				voice.position += step;
			}
			voice.appliedGain[0] = targetLeft;
			voice.appliedGain[1] = targetRight;
		}
		g_dspClock += (unsigned long long)frames;
	}

	void SDLCALL AudioCallback(void*, SDL_AudioStream* stream, int additionalAmount, int)
	{
		static std::vector<float> buffer;
		int frames = additionalAmount / (int)(sizeof(float) * 2);
		while (frames > 0)
		{
			int chunk = std::min(frames, 1024);
			buffer.assign((size_t)chunk * 2, 0.0f);
			{
				std::lock_guard<std::mutex> guard(g_lock);
				Mix(buffer.data(), chunk);
			}
			for (float& sample : buffer) sample = std::max(-1.0f, std::min(1.0f, sample));
			if (g_trace)
			{
				static float peak = 0; static int blocks = 0;
				for (float sample : buffer) peak = std::max(peak, std::fabs(sample));
				if (++blocks >= 200)
				{
					int active = 0;
					{
						std::lock_guard<std::mutex> guard(g_lock);
						for (const sVoice& voice : g_voices)
							if (voice.active)
							{
								++active;
								float gain = voice.volume * FadeGain(voice.fades), pitch = voice.pitch; bool muted = voice.muted;
								GroupChain(voice.group, gain, pitch, muted);
								fprintf(stderr, "[OpenDBO audio]   voice: vol %.2f fade %.2f chain-gain %.2f pitch %.2f muted %d paused %d loop %d 3d %d pos %.0f/%zu group %s\n", voice.volume, FadeGain(voice.fades), gain, pitch, (int)muted, (int)voice.paused, (int)voice.looping, (int)voice.is3D, voice.position, voice.sound ? voice.sound->Frames() : 0, voice.group ? voice.group->name : "-");
								for (const sGroup* walk = voice.group; walk; walk = walk->parent)
									fprintf(stderr, "[OpenDBO audio]     group '%s' volume %.3f pitch %.2f muted %d fades %zu\n", walk->name, walk->volume, walk->pitch, (int)walk->muted, walk->fades.size());
							}
					}
					fprintf(stderr, "[OpenDBO audio] mixer: %d voices, peak %.3f\n", active, peak);
					peak = 0; blocks = 0;
				}
			}
			SDL_PutAudioStreamData(stream, buffer.data(), chunk * (int)(sizeof(float) * 2));
			frames -= chunk;
		}
	}

	sSound* LoadSound(const char* nameOrData, FMOD_MODE mode, FMOD_CREATESOUNDEXINFO* exinfo)
	{
		std::vector<uint8_t> file;
		const uint8_t* data = nullptr;
		size_t size = 0;
		if (mode & FMOD_OPENMEMORY)
		{
			data = reinterpret_cast<const uint8_t*>(nameOrData);
			size = exinfo ? exinfo->length : 0;
		}
		else if (nameOrData)
		{
			std::string path = nameOrData;
			for (char& character : path) if (character == '\\') character = '/';
			if (FILE* handle = fopen(path.c_str(), "rb"))
			{
				fseek(handle, 0, SEEK_END);
				long length = ftell(handle);
				fseek(handle, 0, SEEK_SET);
				file.resize(length > 0 ? (size_t)length : 0);
				if (!file.empty() && fread(file.data(), 1, file.size(), handle) != file.size()) file.clear();
				fclose(handle);
				data = file.data();
				size = file.size();
			}
		}
		std::unique_ptr<sSound> sound(new sSound);
		sound->mode = mode;
		if (data && size && DecodeAny(data, size, *sound))
		{
			if (g_trace) fprintf(stderr, "[OpenDBO audio] sound %s: %d ch %d Hz %zu frames\n", (mode & FMOD_OPENMEMORY) ? "(memory)" : nameOrData, sound->channels, sound->rate, sound->Frames());
		}
		else
		{
			if (g_trace) fprintf(stderr, "[OpenDBO audio] cannot decode %s (%zu bytes)\n", (mode & FMOD_OPENMEMORY) ? "(memory)" : (nameOrData ? nameOrData : "?"), size);
			sound->samples.clear();		// a silent sound: it plays and ends at once
		}
		sSound* result = sound.get();
		std::lock_guard<std::mutex> guard(g_lock);
		g_sounds.push_back(std::move(sound));
		return result;
	}

	void EnsureOutput()
	{
		if (g_stream) return;
		if (!SDL_WasInit(SDL_INIT_AUDIO))
		{
			if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) { fprintf(stderr, "[OpenDBO audio] SDL audio unavailable: %s\n", SDL_GetError()); return; }
			g_ownsAudio = true;
		}
		SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, kOutputRate };
		g_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, AudioCallback, nullptr);
		if (!g_stream) { fprintf(stderr, "[OpenDBO audio] cannot open the output: %s\n", SDL_GetError()); return; }
		SDL_ResumeAudioStreamDevice(g_stream);
	}

	sSound* SoundOf(const void* object) { return const_cast<sSound*>(static_cast<const sSound*>(object)); }
}

extern "C" FMOD_RESULT F_API FMOD_System_Create(FMOD_SYSTEM** system, unsigned int)
{
	*system = reinterpret_cast<FMOD_SYSTEM*>(&g_master);		// the system object is only a token
	return FMOD_OK;
}

namespace FMOD
{
	// ---- System ----
	FMOD_RESULT System::release()											{ return FMOD_OK; }
	FMOD_RESULT System::init(int, FMOD_INITFLAGS, void*)					{ EnsureOutput(); return FMOD_OK; }
	FMOD_RESULT System::close()
	{
		if (g_stream) { SDL_DestroyAudioStream(g_stream); g_stream = nullptr; }
		std::lock_guard<std::mutex> guard(g_lock);
		for (sVoice& voice : g_voices) voice.active = false;
		return FMOD_OK;
	}
	FMOD_RESULT System::update()											{ return FMOD_OK; }
	FMOD_RESULT System::getVersion(unsigned int* version)					{ *version = FMOD_VERSION; return FMOD_OK; }
	FMOD_RESULT System::getSoftwareFormat(int* rate, FMOD_SPEAKERMODE* mode, int* raw) { if (rate) *rate = kOutputRate; if (mode) *mode = FMOD_SPEAKERMODE_STEREO; if (raw) *raw = 0; return FMOD_OK; }
	FMOD_RESULT System::setStreamBufferSize(unsigned int, FMOD_TIMEUNIT)	{ return FMOD_OK; }
	FMOD_RESULT System::set3DSettings(float, float, float)					{ return FMOD_OK; }
	FMOD_RESULT System::set3DListenerAttributes(int, const FMOD_VECTOR* position, const FMOD_VECTOR*, const FMOD_VECTOR* forward, const FMOD_VECTOR* up)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (position) { g_listenerPosition[0] = position->x; g_listenerPosition[1] = position->y; g_listenerPosition[2] = position->z; }
		if (forward) { g_listenerForward[0] = forward->x; g_listenerForward[1] = forward->y; g_listenerForward[2] = forward->z; }
		if (up) { g_listenerUp[0] = up->x; g_listenerUp[1] = up->y; g_listenerUp[2] = up->z; }
		return FMOD_OK;
	}
	FMOD_RESULT System::get3DListenerAttributes(int, FMOD_VECTOR* position, FMOD_VECTOR* velocity, FMOD_VECTOR* forward, FMOD_VECTOR* up)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (position) *position = { g_listenerPosition[0], g_listenerPosition[1], g_listenerPosition[2] };
		if (velocity) *velocity = { 0, 0, 0 };
		if (forward) *forward = { g_listenerForward[0], g_listenerForward[1], g_listenerForward[2] };
		if (up) *up = { g_listenerUp[0], g_listenerUp[1], g_listenerUp[2] };
		return FMOD_OK;
	}
	FMOD_RESULT System::getChannelsPlaying(int* channels, int* real)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		int count = 0;
		for (const sVoice& voice : g_voices) if (voice.active) ++count;
		if (channels) *channels = count;
		if (real) *real = count;
		return FMOD_OK;
	}
	FMOD_RESULT System::createSound(const char* nameOrData, FMOD_MODE mode, FMOD_CREATESOUNDEXINFO* exinfo, Sound** sound)	{ *sound = reinterpret_cast<Sound*>(LoadSound(nameOrData, mode, exinfo)); return FMOD_OK; }
	FMOD_RESULT System::createStream(const char* nameOrData, FMOD_MODE mode, FMOD_CREATESOUNDEXINFO* exinfo, Sound** sound)	{ *sound = reinterpret_cast<Sound*>(LoadSound(nameOrData, mode, exinfo)); return FMOD_OK; }
	FMOD_RESULT System::createDSPByType(FMOD_DSP_TYPE, DSP** dsp)			{ *dsp = reinterpret_cast<DSP*>(new char[1]); return FMOD_OK; }
	FMOD_RESULT System::createChannelGroup(const char* name, ChannelGroup** group)
	{
		std::unique_ptr<sGroup> created(new sGroup);
		if (name) strncpy(created->name, name, sizeof(created->name) - 1);
		created->parent = &g_master;
		*group = reinterpret_cast<ChannelGroup*>(created.get());
		std::lock_guard<std::mutex> guard(g_lock);
		g_groups.push_back(std::move(created));
		return FMOD_OK;
	}
	FMOD_RESULT System::playSound(Sound* soundObject, ChannelGroup* group, bool paused, Channel** channel)
	{
		sSound* sound = SoundOf(soundObject);
		std::lock_guard<std::mutex> guard(g_lock);
		for (size_t slot = 0; slot < (size_t)kMaxVoices; ++slot)
		{
			sVoice& voice = g_voices[slot];
			if (voice.active) continue;
			uint32_t generation = voice.generation + 1;
			voice = sVoice();
			voice.generation = generation;
			voice.active = true;
			voice.sound = sound;
			voice.group = group ? ResolveGroup(group) : &g_master;
			voice.paused = paused;
			voice.looping = (sound->mode & FMOD_LOOP_NORMAL) != 0;
			voice.is3D = (sound->mode & FMOD_3D) != 0;
			if (channel) *channel = reinterpret_cast<Channel*>((uintptr_t)(kVoiceTag | ((uint64_t)generation << 16) | slot));
			return FMOD_OK;
		}
		if (channel) *channel = nullptr;
		return FMOD_ERR_CHANNEL_ALLOC;
	}
	FMOD_RESULT System::getMasterChannelGroup(ChannelGroup** group)			{ *group = reinterpret_cast<ChannelGroup*>(&g_master); return FMOD_OK; }

	// ---- Sound ----
	FMOD_RESULT Sound::release()
	{
		sSound* sound = SoundOf(this);
		std::lock_guard<std::mutex> guard(g_lock);
		for (sVoice& voice : g_voices) if (voice.active && voice.sound == sound) voice.active = false;
		for (size_t index = 0; index < g_sounds.size(); ++index)
			if (g_sounds[index].get() == sound) { g_sounds.erase(g_sounds.begin() + (long)index); break; }
		return FMOD_OK;
	}
	FMOD_RESULT Sound::setMode(FMOD_MODE mode)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		sSound* sound = SoundOf(this);
		sound->mode = mode;
		for (sVoice& voice : g_voices)
			if (voice.active && voice.sound == sound) voice.looping = (mode & FMOD_LOOP_NORMAL) != 0;
		return FMOD_OK;
	}
	FMOD_RESULT Sound::getMode(FMOD_MODE* mode)								{ *mode = SoundOf(this)->mode; return FMOD_OK; }

	// ---- ChannelControl (Channel and ChannelGroup) ----
	FMOD_RESULT ChannelControl::stop()
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { voice->active = false; return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		sGroup* group = ResolveGroup(this);
		for (sVoice& voice : g_voices) if (voice.active && InGroup(voice.group, group)) voice.active = false;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::setPaused(bool paused)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { voice->paused = paused; return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		sGroup* group = ResolveGroup(this);
		for (sVoice& voice : g_voices) if (voice.active && InGroup(voice.group, group)) voice.paused = paused;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::setVolume(float volume)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { voice->volume = volume; return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		ResolveGroup(this)->volume = volume;
		if (g_trace) fprintf(stderr, "[OpenDBO audio] group '%s' volume -> %.3f\n", ResolveGroup(this)->name, volume);
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::setVolumeRamp(bool)							{ return FMOD_OK; }	// gains are always ramped per block
	FMOD_RESULT ChannelControl::setPitch(float pitch)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { voice->pitch = pitch; return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		ResolveGroup(this)->pitch = pitch;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::setMute(bool mute)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { voice->muted = mute; return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		ResolveGroup(this)->muted = mute;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::getMute(bool* mute)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { *mute = voice->muted; return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		*mute = ResolveGroup(this)->muted;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::getMode(FMOD_MODE* mode)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { *mode = voice->sound ? voice->sound->mode : 0; return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		*mode = ResolveGroup(this)->mode;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::isPlaying(bool* playing)					// true while paused, like FMOD
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { *playing = true; (void)voice; return FMOD_OK; }
		if (IsVoiceHandle(this)) { *playing = false; return FMOD_ERR_INVALID_HANDLE; }
		sGroup* group = ResolveGroup(this);
		*playing = false;
		for (const sVoice& voice : g_voices) if (voice.active && InGroup(voice.group, group)) { *playing = true; break; }
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::getDSPClock(unsigned long long* clock, unsigned long long* parent)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (clock) *clock = g_dspClock;
		if (parent) *parent = g_dspClock;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::addFadePoint(unsigned long long clock, float volume)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		std::vector<sFadePoint>* fades = nullptr;
		if (sVoice* voice = ResolveVoice(this)) fades = &voice->fades;
		else if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		else fades = &ResolveGroup(this)->fades;
		auto position = std::lower_bound(fades->begin(), fades->end(), clock, [](const sFadePoint& point, unsigned long long value) { return point.clock < value; });
		if (position != fades->end() && position->clock == clock) position->volume = volume;
		else fades->insert(position, { clock, volume });
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::addDSP(int, DSP*)							{ return FMOD_OK; }
	FMOD_RESULT ChannelControl::set3DAttributes(const FMOD_VECTOR* position, const FMOD_VECTOR*)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this))
		{
			if (position) { voice->worldPosition[0] = position->x; voice->worldPosition[1] = position->y; voice->worldPosition[2] = position->z; }
			return FMOD_OK;
		}
		return IsVoiceHandle(this) ? FMOD_ERR_INVALID_HANDLE : FMOD_OK;
	}
	FMOD_RESULT ChannelControl::get3DAttributes(FMOD_VECTOR* position, FMOD_VECTOR* velocity)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (velocity) *velocity = { 0, 0, 0 };
		if (sVoice* voice = ResolveVoice(this)) { if (position) *position = { voice->worldPosition[0], voice->worldPosition[1], voice->worldPosition[2] }; return FMOD_OK; }
		if (position) *position = { 0, 0, 0 };
		return IsVoiceHandle(this) ? FMOD_ERR_INVALID_HANDLE : FMOD_OK;
	}
	FMOD_RESULT ChannelControl::set3DMinMaxDistance(float minimum, float maximum)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { voice->minDistance = std::max(minimum, 0.0001f); voice->maxDistance = std::max(maximum, minimum); return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		ResolveGroup(this)->minDistance = minimum; ResolveGroup(this)->maxDistance = maximum;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelControl::get3DMinMaxDistance(float* minimum, float* maximum)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		if (sVoice* voice = ResolveVoice(this)) { *minimum = voice->minDistance; *maximum = voice->maxDistance; return FMOD_OK; }
		if (IsVoiceHandle(this)) return FMOD_ERR_INVALID_HANDLE;
		*minimum = ResolveGroup(this)->minDistance; *maximum = ResolveGroup(this)->maxDistance;
		return FMOD_OK;
	}

	// ---- Channel ----
	FMOD_RESULT Channel::getPosition(unsigned int* position, FMOD_TIMEUNIT unit)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		sVoice* voice = ResolveVoice(this);
		if (!voice) { *position = 0; return FMOD_ERR_INVALID_HANDLE; }
		double frames = voice->position;
		*position = unit == FMOD_TIMEUNIT_MS && voice->sound ? (unsigned int)(frames * 1000.0 / std::max(voice->sound->rate, 1)) : (unsigned int)frames;
		return FMOD_OK;
	}
	FMOD_RESULT Channel::setChannelGroup(ChannelGroup* group)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		sVoice* voice = ResolveVoice(this);
		if (!voice) return FMOD_ERR_INVALID_HANDLE;
		voice->group = group ? ResolveGroup(group) : &g_master;
		return FMOD_OK;
	}

	// ---- ChannelGroup ----
	FMOD_RESULT ChannelGroup::release()
	{
		std::lock_guard<std::mutex> guard(g_lock);
		sGroup* group = ResolveGroup(this);
		for (sVoice& voice : g_voices) if (voice.active && voice.group == group) voice.group = &g_master;
		for (auto& other : g_groups) if (other->parent == group) other->parent = &g_master;
		for (size_t index = 0; index < g_groups.size(); ++index)
			if (g_groups[index].get() == group) { g_groups.erase(g_groups.begin() + (long)index); break; }
		return FMOD_OK;
	}
	FMOD_RESULT ChannelGroup::addGroup(ChannelGroup* child, bool, DSPConnection**)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		sGroup* parentGroup = ResolveGroup(this);
		sGroup* childGroup = ResolveGroup(child);
		if (childGroup && childGroup != parentGroup && childGroup != &g_master) childGroup->parent = parentGroup;
		return FMOD_OK;
	}
	FMOD_RESULT ChannelGroup::getName(char* name, int length)				{ strncpy(name, ResolveGroup(this)->name, (size_t)length); return FMOD_OK; }
	FMOD_RESULT ChannelGroup::getNumChannels(int* channels)
	{
		std::lock_guard<std::mutex> guard(g_lock);
		sGroup* group = ResolveGroup(this);
		int count = 0;
		for (const sVoice& voice : g_voices) if (voice.active && voice.group == group) ++count;
		*channels = count;
		return FMOD_OK;
	}

	// ---- DSP ----
	FMOD_RESULT DSP::release()												{ delete[] reinterpret_cast<char*>(this); return FMOD_OK; }
	FMOD_RESULT DSP::setActive(bool)										{ return FMOD_OK; }
}

#endif // __APPLE__
