//*****************************************************************************
// NtlFmodSilentMac.cpp - a silent stand-in for FMOD (macOS only)
//
// NtlSound is written against FMOD's C++ API and FMOD has no macOS binary in this repository. This file implements the
// calls the game makes so that every one succeeds and nothing is played; sounds and channels are small bookkeeping
// objects. It is replaced by the real audio engine (NtlAudioMac.cpp) in step 6 of docs/MACOS-NATIVE-PORT.md.
//*****************************************************************************
#if defined(__APPLE__)

#include "../../../DboClient/Lib/NtlSound/fmod/fmod.hpp"

#include <cstring>

namespace
{
	struct sFakeObject { bool playing = true; bool muted = false; float volume = 1.0f; unsigned int mode = 0; float minDistance = 1, maxDistance = 10000; char name[64] = {}; };

	template <typename T> sFakeObject* Data(T* object) { return reinterpret_cast<sFakeObject*>(object); }
	template <typename T> T* Make() { return reinterpret_cast<T*>(new sFakeObject); }
}

extern "C" FMOD_RESULT F_API FMOD_System_Create(FMOD_SYSTEM** system, unsigned int)
{
	*system = reinterpret_cast<FMOD_SYSTEM*>(new sFakeObject);
	return FMOD_OK;
}

namespace FMOD
{
	// ---- System ----
	FMOD_RESULT System::release()											{ delete Data(this); return FMOD_OK; }
	FMOD_RESULT System::init(int, FMOD_INITFLAGS, void*)					{ return FMOD_OK; }
	FMOD_RESULT System::close()												{ return FMOD_OK; }
	FMOD_RESULT System::update()											{ return FMOD_OK; }
	FMOD_RESULT System::getVersion(unsigned int* version)					{ *version = FMOD_VERSION; return FMOD_OK; }
	FMOD_RESULT System::getSoftwareFormat(int* rate, FMOD_SPEAKERMODE* mode, int* raw) { if (rate) *rate = 48000; if (mode) *mode = FMOD_SPEAKERMODE_STEREO; if (raw) *raw = 0; return FMOD_OK; }
	FMOD_RESULT System::setStreamBufferSize(unsigned int, FMOD_TIMEUNIT)	{ return FMOD_OK; }
	FMOD_RESULT System::set3DSettings(float, float, float)					{ return FMOD_OK; }
	FMOD_RESULT System::set3DListenerAttributes(int, const FMOD_VECTOR*, const FMOD_VECTOR*, const FMOD_VECTOR*, const FMOD_VECTOR*) { return FMOD_OK; }
	FMOD_RESULT System::get3DListenerAttributes(int, FMOD_VECTOR* position, FMOD_VECTOR* velocity, FMOD_VECTOR* forward, FMOD_VECTOR* up)
	{
		FMOD_VECTOR zero = { 0, 0, 0 };
		if (position) *position = zero;
		if (velocity) *velocity = zero;
		if (forward) *forward = { 0, 0, 1 };
		if (up) *up = { 0, 1, 0 };
		return FMOD_OK;
	}
	FMOD_RESULT System::getChannelsPlaying(int* channels, int* real)		{ if (channels) *channels = 0; if (real) *real = 0; return FMOD_OK; }
	FMOD_RESULT System::createSound(const char*, FMOD_MODE mode, FMOD_CREATESOUNDEXINFO*, Sound** sound)	{ *sound = Make<Sound>(); Data(*sound)->mode = mode; return FMOD_OK; }
	FMOD_RESULT System::createStream(const char*, FMOD_MODE mode, FMOD_CREATESOUNDEXINFO*, Sound** sound)	{ *sound = Make<Sound>(); Data(*sound)->mode = mode; return FMOD_OK; }
	FMOD_RESULT System::createDSPByType(FMOD_DSP_TYPE, DSP** dsp)			{ *dsp = Make<DSP>(); return FMOD_OK; }
	FMOD_RESULT System::createChannelGroup(const char* name, ChannelGroup** group)
	{
		*group = Make<ChannelGroup>();
		if (name) strncpy(Data(*group)->name, name, sizeof(Data(*group)->name) - 1);
		return FMOD_OK;
	}
	FMOD_RESULT System::playSound(Sound*, ChannelGroup*, bool, Channel** channel) { if (channel) *channel = Make<Channel>(); return FMOD_OK; }
	FMOD_RESULT System::getMasterChannelGroup(ChannelGroup** group)
	{
		static ChannelGroup* master = Make<ChannelGroup>();
		*group = master;
		return FMOD_OK;
	}

	// ---- Sound ----
	FMOD_RESULT Sound::release()											{ delete Data(this); return FMOD_OK; }
	FMOD_RESULT Sound::setMode(FMOD_MODE mode)								{ Data(this)->mode = mode; return FMOD_OK; }
	FMOD_RESULT Sound::getMode(FMOD_MODE* mode)								{ *mode = Data(this)->mode; return FMOD_OK; }

	// ---- ChannelControl (Channel and ChannelGroup) ----
	FMOD_RESULT ChannelControl::stop()										{ Data(this)->playing = false; return FMOD_OK; }
	FMOD_RESULT ChannelControl::setPaused(bool)								{ return FMOD_OK; }
	FMOD_RESULT ChannelControl::setVolume(float volume)						{ Data(this)->volume = volume; return FMOD_OK; }
	FMOD_RESULT ChannelControl::setVolumeRamp(bool)							{ return FMOD_OK; }
	FMOD_RESULT ChannelControl::setPitch(float)								{ return FMOD_OK; }
	FMOD_RESULT ChannelControl::setMute(bool mute)							{ Data(this)->muted = mute; return FMOD_OK; }
	FMOD_RESULT ChannelControl::getMute(bool* mute)							{ *mute = Data(this)->muted; return FMOD_OK; }
	FMOD_RESULT ChannelControl::getMode(FMOD_MODE* mode)					{ *mode = Data(this)->mode; return FMOD_OK; }
	FMOD_RESULT ChannelControl::isPlaying(bool* playing)					{ *playing = false; return FMOD_OK; }	// a silent sound ends at once
	FMOD_RESULT ChannelControl::getDSPClock(unsigned long long* clock, unsigned long long* parent) { if (clock) *clock = 0; if (parent) *parent = 0; return FMOD_OK; }
	FMOD_RESULT ChannelControl::addFadePoint(unsigned long long, float)		{ return FMOD_OK; }
	FMOD_RESULT ChannelControl::addDSP(int, DSP*)							{ return FMOD_OK; }
	FMOD_RESULT ChannelControl::set3DAttributes(const FMOD_VECTOR*, const FMOD_VECTOR*) { return FMOD_OK; }
	FMOD_RESULT ChannelControl::get3DAttributes(FMOD_VECTOR* position, FMOD_VECTOR* velocity) { FMOD_VECTOR zero = { 0, 0, 0 }; if (position) *position = zero; if (velocity) *velocity = zero; return FMOD_OK; }
	FMOD_RESULT ChannelControl::set3DMinMaxDistance(float minimum, float maximum) { Data(this)->minDistance = minimum; Data(this)->maxDistance = maximum; return FMOD_OK; }
	FMOD_RESULT ChannelControl::get3DMinMaxDistance(float* minimum, float* maximum) { *minimum = Data(this)->minDistance; *maximum = Data(this)->maxDistance; return FMOD_OK; }

	// ---- Channel ----
	FMOD_RESULT Channel::getPosition(unsigned int* position, FMOD_TIMEUNIT)	{ *position = 0; return FMOD_OK; }
	FMOD_RESULT Channel::setChannelGroup(ChannelGroup*)						{ return FMOD_OK; }

	// ---- ChannelGroup ----
	FMOD_RESULT ChannelGroup::release()										{ delete Data(this); return FMOD_OK; }
	FMOD_RESULT ChannelGroup::addGroup(ChannelGroup*, bool, DSPConnection**) { return FMOD_OK; }
	FMOD_RESULT ChannelGroup::getName(char* name, int length)				{ strncpy(name, Data(this)->name, length); return FMOD_OK; }
	FMOD_RESULT ChannelGroup::getNumChannels(int* channels)					{ *channels = 0; return FMOD_OK; }

	// ---- DSP ----
	FMOD_RESULT DSP::release()												{ delete Data(this); return FMOD_OK; }
	FMOD_RESULT DSP::setActive(bool)										{ return FMOD_OK; }
}

#endif // __APPLE__
