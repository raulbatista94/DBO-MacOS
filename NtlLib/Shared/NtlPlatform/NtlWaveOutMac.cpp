//*****************************************************************************
// NtlWaveOutMac.cpp - the waveOut calls of the movie player on an SDL3 audio stream (macOS only)
//
// Windows hands a queue of buffers to the sound driver and marks each WAVEHDR done (clears WHDR_INQUEUE) when it has
// been played. The player polls those flags. Here the buffers go into an SDL audio stream, and an SDL callback (run on
// the audio thread whenever the device wants more) marks the headers whose last byte the device has taken.
//*****************************************************************************
#if defined(__APPLE__)

#include <SDL3/SDL.h>
#include "macos_shim/win32_client.h"

#include <deque>
#include <mutex>

struct waveout_handle_tag
{
	SDL_AudioStream*	stream = NULL;
	SDL_AudioSpec		spec = {};
	int					bytesPerFrame = 4;
	std::mutex			lock;
	uint64_t			bytesQueued = 0;			// total bytes ever put into the stream
	uint64_t			bytesDiscarded = 0;			// queued but dropped by waveOutReset
	struct sPending { WAVEHDR* header; uint64_t endsAt; };
	std::deque<sPending> pending;
};

namespace
{
	uint64_t BytesPlayed(waveout_handle_tag* output)
	{
		// "queued" is still in the source format, "available" is already converted to the device format: bring it back
		SDL_AudioSpec deviceSpec = {};
		SDL_GetAudioStreamFormat(output->stream, nullptr, &deviceSpec);
		double sourceRate = (double)output->spec.freq * output->bytesPerFrame;
		double deviceRate = (double)deviceSpec.freq * deviceSpec.channels * SDL_AUDIO_BYTESIZE(deviceSpec.format);
		uint64_t convertedBack = deviceRate > 0 ? (uint64_t)((double)std::max(0, SDL_GetAudioStreamAvailable(output->stream)) * sourceRate / deviceRate) : 0;
		uint64_t queuedBytes = (uint64_t)std::max(0, SDL_GetAudioStreamQueued(output->stream));
		if (queuedBytes + convertedBack < 512 && queuedBytes > 0)		// a last fragment the device never asks for: let it out
			SDL_FlushAudioStream(output->stream);
		uint64_t inStream = queuedBytes + convertedBack;
		uint64_t total = output->bytesQueued - output->bytesDiscarded;
		return total > inStream ? total - inStream : 0;
	}

	void CompleteFinished(waveout_handle_tag* output)
	{
		std::lock_guard<std::mutex> guard(output->lock);
		uint64_t played = BytesPlayed(output) + output->bytesDiscarded;
		while (!output->pending.empty() && output->pending.front().endsAt <= played)
		{
			WAVEHDR* header = output->pending.front().header;
			header->dwFlags = (header->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
			output->pending.pop_front();
		}
	}

	// No device callback on purpose: it runs on the audio thread with the stream locked, and CompleteFinished locks the
	// output then the stream (the same order as every other call), so a callback would deadlock against the game thread.
	// Headers are completed whenever the game polls (waveOutGetPosition / waveOutWrite).
}

MMRESULT waveOutOpen(HWAVEOUT* handle, UINT, const WAVEFORMATEX* format, DWORD_PTR, DWORD_PTR, DWORD)
{
	if (!handle || !format || format->wFormatTag != WAVE_FORMAT_PCM) return MMSYSERR_ERROR;
	if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return MMSYSERR_ERROR;

	HWAVEOUT output = new waveout_handle_tag;
	output->spec.format = format->wBitsPerSample == 8 ? SDL_AUDIO_U8 : SDL_AUDIO_S16;
	output->spec.channels = format->nChannels;
	output->spec.freq = (int)format->nSamplesPerSec;
	output->bytesPerFrame = format->nBlockAlign ? format->nBlockAlign : 4;
	output->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &output->spec, NULL, NULL);
	if (!output->stream) { delete output; return MMSYSERR_ERROR; }
	*handle = output;			// the device stream starts paused, like a waveOut opened and then paused
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutClose(HWAVEOUT output)
{
	if (!output) return MMSYSERR_ERROR;
	SDL_DestroyAudioStream(output->stream);
	delete output;
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutPause(HWAVEOUT output)		{ return output && SDL_PauseAudioStreamDevice(output->stream) ? MMSYSERR_NOERROR : MMSYSERR_ERROR; }
MMRESULT waveOutRestart(HWAVEOUT output)	{ return output && SDL_ResumeAudioStreamDevice(output->stream) ? MMSYSERR_NOERROR : MMSYSERR_ERROR; }

MMRESULT waveOutReset(HWAVEOUT output)
{
	if (!output) return MMSYSERR_ERROR;
	std::lock_guard<std::mutex> guard(output->lock);
	SDL_ClearAudioStream(output->stream);
	output->bytesDiscarded = output->bytesQueued;
	for (auto& entry : output->pending)
		entry.header->dwFlags = (entry.header->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
	output->pending.clear();
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutPrepareHeader(HWAVEOUT, WAVEHDR* header, UINT) { header->dwFlags |= WHDR_PREPARED; header->dwFlags &= ~(WHDR_DONE | WHDR_INQUEUE); return MMSYSERR_NOERROR; }
MMRESULT waveOutUnprepareHeader(HWAVEOUT, WAVEHDR* header, UINT) { header->dwFlags &= ~(WHDR_PREPARED | WHDR_INQUEUE); return MMSYSERR_NOERROR; }

MMRESULT waveOutWrite(HWAVEOUT output, WAVEHDR* header, UINT)
{
	if (!output || !header || !(header->dwFlags & WHDR_PREPARED)) return MMSYSERR_ERROR;
	std::lock_guard<std::mutex> guard(output->lock);
	if (!SDL_PutAudioStreamData(output->stream, header->lpData, (int)header->dwBufferLength)) return MMSYSERR_ERROR;
	output->bytesQueued += header->dwBufferLength;
	header->dwFlags = (header->dwFlags & ~WHDR_DONE) | WHDR_INQUEUE;
	output->pending.push_back({ header, output->bytesQueued });
	return MMSYSERR_NOERROR;
}

MMRESULT waveOutGetPosition(HWAVEOUT output, LPMMTIME time, UINT)
{
	if (!output || !time) return MMSYSERR_ERROR;
	CompleteFinished(output);			// headers are also completed here, so polling works even when the device callback is idle
	std::lock_guard<std::mutex> guard(output->lock);
	uint64_t played = BytesPlayed(output) + output->bytesDiscarded;
	time->wType = TIME_SAMPLES;
	time->u.sample = (DWORD)(played / (uint64_t)output->bytesPerFrame);
	if (getenv("OPENDBO_TRACE_AUDIO"))
	{
		static int calls = 0;
		if (++calls % 120 == 0)
			fprintf(stderr, "[OpenDBO waveout] queued %llu discarded %llu queuedInStream %d available %d pending %zu played %llu\n", (unsigned long long)output->bytesQueued, (unsigned long long)output->bytesDiscarded, SDL_GetAudioStreamQueued(output->stream), SDL_GetAudioStreamAvailable(output->stream), output->pending.size(), (unsigned long long)played);
	}
	return MMSYSERR_NOERROR;
}

#endif // __APPLE__
