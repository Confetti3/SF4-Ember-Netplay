#pragma once

#include <optional>

#include "../Dimps/Dimps__Pad.hxx"

namespace sf4e {
	namespace Pad {
		void Install();
        bool MenuInputBlocked();
		// Pad updates during a GGPO session this PC fights in, since the last
		// call, in which Ember kept input from the game, and so from GGPO's local
		// input: cleared because the window was behind (focus), else all kept
		// while Ember's menu captured the pads (menu), else some buttons still
		// held from that capture kept after it (kept), else buttons a gesture held
		// back (gesture: the fight's chat chord). Each update counts once
		// (input::GatePad). Game thread; for the netplay log window.
		struct WithheldUpdates { unsigned focus = 0, menu = 0, kept = 0, gesture = 0; };
		WithheldUpdates TakeWithheldUpdates();

		// What a side reads in one update when something other than its own pad
		// decides it (System::OverrideFor): the game's mapped word and its raw one.
		struct SideRead { unsigned mapped = 0, raw = 0; };

		struct System : Dimps::Pad::System
		{
			struct Inputs {
				unsigned int mappedOn;
				unsigned int rawOn;
			};

			static const int PLAYBACK_MAX = 60;
			static Inputs playbackData[PLAYBACK_MAX][2];
			static int playbackFrame;
			static void Install();
            void UpdateInputs();
			void LoadButtonConfig();

			unsigned int GetButtons_RawOn(int pindex);
			unsigned int GetButtons_MappedOn(int pindex);
			// Both hooks above read through this: the side's override, else the native pad.
			unsigned int ReadButtons(int pindex, bool raw);
			// What a side reads instead of its native pad, the first that answers:
			// GGPO playback, then the training override, then a replay taken over
			// (sf4e__ReplayTakeover.hxx: ReadFor). None reads the native pad.
			std::optional<SideRead> OverrideFor(int pindex);
			// The native pad behind the menu capture.
			unsigned int NativeButtons(int pindex, bool raw);
		};

		// The game's keyboard scan, kept to the keyboards its object has room for.
		struct Keyboards : Dimps::Pad::System_RawInput
		{
			static void Install();
			// Once logging is up: what the scan during Main::Initialize found.
			static void LogFirstScan();
			int ScanDevices();
		};
	}
}
