// The saved settings (netplay/SavedRead.hxx): read once as the runtime starts,
// and a read that failed tried again from the tick; until one has succeeded no
// save writes a setting the player has not changed. Menu speech is turned off
// here too after a crash in a Windows speech engine, where the settings load.
#include "sf4e__NetplayRuntime.hxx"
#include "../common/SpeechCrashFile.hxx"
#include "../netplay/PlayerPreferencesJson.hxx"
#include "../netplay/PlayerPreferencesRead.hxx"
#include "../platform/Speech.hxx"
#include "../platform/Utf8.hxx"
#include <ctime>

namespace sf4e { namespace NetplayFacade {
namespace {
// What the saved settings read (or did not) mean for the preferences, once.
// `atStart`: the preferences hold their defaults; else they hold what the
// player has changed since, which wins over what is read late. Until a read has
// succeeded every setting is held, so only a change the player makes is saved
// (PlayerPreferences::guard); a read that never does freezes the saving, and the
// player is told once.
void TakeSavedSettings(bool atStart) {
	auto& read = *runtime->savedSettings;
	auto& preferences = runtime->EditPreferences();
	using State = netplay::SavedRead::State;
	const auto applyEffects = [&] {
		// The music player starts on the first read's choices; a later read changes them.
		if (atStart) Game().music.Start(preferences.music);
		else Game().music.Use(preferences.music);
		Game().themes.TurnOff(preferences.gameThemes);
		Game().themes.Use(preferences.gameThemes);
	};
	if (read.state() == State::Pending) {
		spdlog::warn("Settings: the saved settings could not be read ({}){}; trying again, and saving nothing meanwhile", read.error(),
			read.lockHolder().empty() ? std::string() : " while " + read.lockHolder() + " holds them");
		// The room defaults start from the lobby, as a read of settings with none does.
		netplay::ReadRoomPreferences(nlohmann::json::object(), preferences);
		preferences.guard = netplay::GuardEverything(netplay::PlayerPreferencesValues(preferences));
		applyEffects();
		return;
	}
	if (read.state() == State::Read && read.failedTries() > 0)
		spdlog::warn("Settings: read at try {}, after: {}", read.failedTries() + 1, read.error());
	switch (read.state()) {
	case State::Read: {
		const auto report = netplay::ApplySavedSettings(atStart ? read.saved() : netplay::SavedUnderChanges(read.saved(), preferences), preferences);
		if (report.recordInvalid) runtime->error = loc::T("runtime.record_invalid");
		if (report.fieldsFailed) {
			spdlog::warn("Settings: a saved setting could not be read; it keeps its default and the file keeps its value");
			runtime->error = loc::T("runtime.interface_preferences_failed");
		}
		if (report.roomDefaultsInvalid) runtime->error = loc::T("runtime.room_defaults_invalid");
		if (atStart) {
			// ponytail: no input delay saved means Ember never saved here, a fresh install: welcome the player once.
			if (!read.saved().contains("inputDelay")) preferences.welcomed = false;
		}
		// Sharing covers games saved since it came on: on with no cutoff (the
		// default-on first run, or older settings) starts it now, saved here
		// since the preferences writer starts later, so no older game is sent.
		const auto loaded = preferences.shareReplaysSince;
		preferences.shareReplaysSince = netplay::ShareReplaysSince(preferences.shareReplays, loaded, static_cast<std::uint64_t>(_time64(nullptr)));
		std::string settingsError;
		if (preferences.shareReplaysSince != loaded &&
			!netplay::SettingsStore(netplay::SettingsStore::DefaultDirectory()).SaveLauncher({{"shareReplaysSince", preferences.shareReplaysSince}}, settingsError))
			spdlog::warn("Replays: when sharing came on could not be saved: {}", settingsError);
		break;
	}
	case State::Damaged: {
		// A fresh file stands where the damaged one was; the player starts from the defaults.
		const auto kept = platform::WideToUtf8(read.keptAside());
		spdlog::warn("Settings: the settings file was not valid ({}); kept as {} and a new one started", read.error(), kept);
		if (atStart) {
			netplay::ReadRoomPreferences(nlohmann::json::object(), preferences);
			preferences.welcomed = false;
		}
		preferences.guard = {};
		runtime->error = loc::Tf("runtime.settings_damaged", kept);
		break;
	}
	case State::GaveUp:
		spdlog::error("Settings: the saved settings could not be read after {} tries ({}){}; nothing is saved this run", read.failedTries(), read.error(),
			read.lockHolder().empty() ? std::string() : " while " + read.lockHolder() + " holds them");
		// Given up at start (a file of a version this build does not take): the defaults stand, held.
		if (atStart) netplay::ReadRoomPreferences(nlohmann::json::object(), preferences);
		preferences.guard.frozen = true;
		runtime->error = loc::T("runtime.settings_unreadable");
		break;
	case State::Pending: break;
	}
	applyEffects();
}

// A crash in a Windows speech engine left a marker beside the crash log
// (SpeechCrash.hxx). With speech on, every start would crash the same way, so
// it is turned off as the settings load: saved off first, and only then is the
// marker removed. The engine stays down for this session whatever asks for it
// (the welcome speaks regardless), and the menu tells the player once. Speech
// turned off before a late read of the settings is this run's change, and wins
// over it.
void TurnSpeechOffAfterCrash(netplay::PlayerPreferences& preferences) {
	netplay::SettingsStore store(netplay::SettingsStore::DefaultDirectory());
	std::string settingsError;
	const auto recovery = crash::RecoverFromSpeechCrash(std::filesystem::path(netplay::SettingsStore::DefaultDirectory()) / L"logs", preferences.speech.enabled, [&] {
		nlohmann::json off; netplay::WriteSpeechPreferences(preferences, off);
		const bool saved = store.SaveLauncher(off, settingsError);
		if (!saved) spdlog::warn("Speech: turning menu speech off could not be saved: {}", settingsError);
		return saved;
	});
	if (recovery.found) {
		speech::Quarantine();
		spdlog::warn("Speech: the Windows voice ({}) crashed the game last time, so menu speech is turned off", recovery.module.empty() ? "unknown module" : recovery.module);
	}
	runtime->speechCrashedOff = recovery.turnedOff;
}
}

namespace internal {
void ReadSavedSettings() {
	auto& preferences = runtime->EditPreferences();
	// The lobby the launcher's config carries, before the saved settings are read:
	// reading them (ApplySavedSettings) takes the room defaults from it.
	preferences.lobby.editionSelect = GetConfig().editionSelect != 0;
	preferences.lobby.roundCount = GetConfig().roundCount;
	preferences.lobby.roundTime = GetConfig().roundTimeIntegral;
	if (!preferences.lobby.Valid()) preferences.lobby = {};
	// Read once here; one that failed is tried again from the tick, and until a read
	// has succeeded no save writes any setting the player has not changed.
	runtime->savedSettings.reset(new netplay::SavedRead(netplay::SettingsStore(netplay::SettingsStore::DefaultDirectory()), netplay::SavedRead::Clock::now()));
	TakeSavedSettings(true);
	TurnSpeechOffAfterCrash(preferences);
}

void PollSavedSettings() {
	if (runtime->savedSettings && runtime->savedSettings->Poll(netplay::SavedRead::Clock::now())) TakeSavedSettings(false);
}
} // namespace internal
} } // namespace sf4e::NetplayFacade
