#include "sf4e__UltraMusic.hxx"

#include <windows.h>
#include <detours/detours.h>
#include <atomic>

#include "spdlog/spdlog.h"

#include "../Dimps/Dimps__Game__Battle.hxx"
#include "../Dimps/Dimps__Game__Battle__System.hxx"
#include "../training/TrainingRuntime.hxx"

namespace {
using rSystem = Dimps::Game::Battle::System;
using rSoundUnit = Dimps::Game::Battle::Sound::Unit;
std::atomic<bool> s_on{true};
bool s_attached = false;

struct fSoundUnit : rSoundUnit {
	// The game thread, every battle frame.
	void SetTrack(int track) {
		(this->*rSoundUnit::publicMethods.SetTrack)(sf4e::ultra_music::Track(track, sf4e::training::GaugesLikeTraining(rSystem::staticMethods.GetSingleton()), s_on.load()));
	}
};
}

namespace sf4e { namespace ultra_music {

void Install() {
	if (!IsNative(*reinterpret_cast<const unsigned char* const*>(&rSoundUnit::publicMethods.SetTrack))) {
		spdlog::warn("Ultra music: the battle's music track setter holds other bytes than this game build's; the setting is unavailable");
		return;
	}
	void (fSoundUnit::* setTrack)(int) = &fSoundUnit::SetTrack;
	s_attached = DetourAttach((PVOID*)&rSoundUnit::publicMethods.SetTrack, *(PVOID*)&setTrack) == NO_ERROR;
	if (!s_attached) spdlog::warn("Ultra music: the hook on the battle's music track setter could not be attached; the setting is unavailable");
}

void Use(bool on) { s_on.store(on); }
bool Available() { return s_attached; }

} }
