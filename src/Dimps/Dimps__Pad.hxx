#pragma once

#include <windows.h>
#include "../common/PadKind.hxx"
#include "../common/PadBindingRecords.hxx"
#include "../common/MenuButtons.hxx"

namespace Dimps {
	namespace Pad {
		void Locate(HMODULE peRoot);
        sf4e::gamepads::PadBindingRecords BindingRecords();
		
		enum PadType {
			PADTYPE_RAWINPUT = 1,
			PADTYPE_XINPUT = 3,
            PADTYPE_DIRECTINPUT = 4,
		};
		// The UI and input code name the pad kinds without Dimps.
		static_assert(PADTYPE_RAWINPUT == sf4e::input::PadKeyboard && PADTYPE_XINPUT == sf4e::input::PadXInput &&
			PADTYPE_DIRECTINPUT == sf4e::input::PadDirectInput, "sf4e::input::PadKind must match PadType");

		// Game thread, main menu or offline training; never assigns a side.
		bool ReadController(int deviceType, int deviceIndex, unsigned int& held, unsigned int* physicalButtons = nullptr);
        // The buttons that confirm and go back in Ember's menus for a device
        // the game reads (input::ResolveMenuButtons): what the game's own
        // menus use. Reads only; a device that is disconnected or has no
        // valid record still gets an answer.
        sf4e::input::MenuButtons MenuButtons(int deviceType, int deviceIndex);
		struct System {
			static const int BUTTON_MAPPING_FIGHT;
			static const int BUTTON_MAPPING_MENU;

			struct PlayerEntry {
				BYTE pad[80];

				static int* DeviceType(PlayerEntry* e) {
					return (int*)((unsigned int)e + 0x44);
				}
				static int* DeviceIndex(PlayerEntry* e) {
					return (int*)((unsigned int)e + 0x0);
				}
				static int* AssignedController(PlayerEntry* e) {
					return (int*)((unsigned int)e + 0x48);
				}
			};

			typedef struct __publicMethods {
				void (System::* UpdateInputs)();
				unsigned int(System::* GetButtons_RawOn)(int pindex);
				unsigned int(System::* GetButtons_MappedOn)(int pindex);
				unsigned int(System::* GetButtons_RawRising)(int pindex);
				unsigned int(System::* GetButtons_RawFalling)(int pindex);
				unsigned int(System::* GetButtons_RawRisingWithRepeat)(int pindex);
				int(System::* GetAllDeviceCount)();
				int(System::* GetOKDeviceCount)();
				char*(System::* GetDeviceName)(int dindex);
				int (System::* GetDeviceIndexForPlayer)(int pindex);
				int (System::* GetDeviceTypeForPlayer)(int pindex);
				int (System::* GetAssigmentStatusForPlayer)(int pindex);
				void (System::* AssociatePlayerAndGamepad)(int side, int deviceIndex);
				void (System::* SetSideHasAssignedController)(int side, int clearIfFalse);
				void (System::* SetDeviceTypeForPlayer)(int side, int deviceType);
				void (System::* SetActiveButtonMapping)(int buttonMapping);
				int (System::* CaptureNextMatchingPadToSide)(int side, DWORD inputMask, int unk3);
				// Virtual +0xB4 (0x5100E0): masks both players' button states. The
				// update calls it with zero masks and clearDevices set, which also
				// clears the keyboards and pads, on each frame the window is behind.
				void (System::* ClearInputs)(int mask0, int mask1, int mask2, int mask3, char clearDevices);
				// Virtual +0xC4 (0x51BC30): reads every .ctrlsav file and writes the
				// binding records' fight and menu tables (system+0xD4, stride 0x27C;
				// 0x516540 does the writing). The title screen task 0x638130 calls it.
				void (System::* LoadButtonConfig)();
			} __publicMethods;

			typedef struct __staticMethods {
				System* (*GetSingleton)();
			} __staticMethods;

			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;
			static __staticMethods staticMethods;
			// The update's "window in front" gate, `test ebx, ebx` at 0x5121AD
			// (common/FocusGate.hxx).
			static BYTE* focusGate;
			// The update reads and publishes inputs, gate included, only while this is set.
			static int* GetUpdating(System* s) {
				return (int*)((unsigned int)s + 0xf4);
			}
			// Native input-suspension gate used by 00511110/00511640 (e.g. Steam overlay).
			static bool InputSuspended(const System* s) {
				return *reinterpret_cast<const int*>(reinterpret_cast<const BYTE*>(s) + 0xfc) != 0;
			}
			// BUTTON_MAPPING_FIGHT or BUTTON_MAPPING_MENU: the table the next
			// update maps both sides' buttons through (PadBindingRecords.hxx).
			// SetActiveButtonMapping writes it, and for the menu table also
			// clears both sides' assignments.
			static int* GetActiveButtonMapping(System* s) {
				return (int*)((unsigned int)s + 0x08);
			}
			static PlayerEntry* GetPlayerEntry(System* s, int side) {
				return (PlayerEntry*)((unsigned int)s + 0x14 + side * sizeof(PlayerEntry));
			}
		};

		struct System_RawInput {
			typedef struct __publicMethods {
				unsigned int(System_RawInput::* SetDeviceInUse)(int deviceIdx, int bInUse);
				// Virtual +0x44 (0x6DF8E0): releases every key of every keyboard.
				void (System_RawInput::* ClearKeys)();
				// Virtual +0xC (0x6DFA00): turns the window's raw keyboard input
				// into key states, while the byte at +0x10 is set. The device
				// loop (0x6C97E0) calls it each frame; the pad update (0x512180)
				// sets the byte for the next one, and clears it while the Steam
				// overlay is open.
				void (System_RawInput::* Update)();
				// 0x6E0150: lists the raw input keyboards and registers for them,
				// once after start and again after a device change. It adds one
				// keyboard per device with no limit, past the eight the object
				// holds (common/KeyboardSlots.hxx).
				int (System_RawInput::* ScanDevices)();
			} __publicMethods;

			typedef struct __staticMethods {
				System_RawInput* (*GetSingleton)();
			} __staticMethods;

			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;
			static __staticMethods staticMethods;
		};

		struct System_XInput {
			typedef struct __publicMethods {
                int(System_XInput::* GetDeviceCount)();
                int(System_XInput::* GetDeviceStatus)(int index);
                char*(System_XInput::* GetDeviceName)(int index);
                unsigned int(System_XInput::* GetButtonsOn)(int index);
				unsigned int(System_XInput::* SetDeviceInUse)(int deviceIdx, int bInUse);
				// Virtual +0xC (0x6D8D70): polls the XInput and DirectInput pads,
				// only while the game window is in front.
				int (System_XInput::* Update)();
			} __publicMethods;

			typedef struct __staticMethods {
				System_XInput* (*GetSingleton)();
			} __staticMethods;

			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;
			static __staticMethods staticMethods;
			// The poll's "window in front" gate, `test ebx, ebx` at 0x6D8D8A.
			static BYTE* focusGate;
		};
	}
}
