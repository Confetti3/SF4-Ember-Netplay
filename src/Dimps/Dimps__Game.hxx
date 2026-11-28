#pragma once

#include <cstddef>
#include <cstdint>

#include <windows.h>

#include "Dimps__Eva.hxx"

namespace Dimps {
	namespace Game {
		using Dimps::Eva::IEmSpriteNode;

		void Locate(HMODULE peRoot);

		struct GameMementoKey {
			struct MementoID {
				DWORD lo;
				DWORD hi;
			};

			struct Metadata {
				MementoID id;
				void* memento;
			};

			typedef struct __publicMethods {
				void (GameMementoKey::* Initialize)(void* mementoable, int numMementos);
				void (GameMementoKey::* ClearKey)();
			} __publicMethods;

			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;

			static int* totalMementoSize;

			void* mementoableObject;
			Metadata* metadata;
			int numMementos;
			void* mementos;
			int sizeAllocated;
			int nextMementoIndex;
		};

		struct ProgressData {
			enum NextBattleType {
				NBT_PVP = 0,
				NBT_PVC = 1,
				NBT_CVC = 2,
			};

			struct BattleTypeSettings {
				int diffculty;
				int rounds;
				Math::FixedPoint timeLimit;
				BOOL recordReplay;
				BOOL editionSelect;
			};

			static NextBattleType* GetNextBattleType(ProgressData* data) {
				return (NextBattleType*)((unsigned int)data + 0xec);
			}
			static BattleTypeSettings* GetBattleTypeSettings(ProgressData* data) {
				return (BattleTypeSettings*)((unsigned int)data + 0xf0);
			}
		};

		// Dimps::Game::ReplayInfoList, the game's 310 replay slots (vector at
		// +8). common/ReplaySlots.hxx has the record layout; Read (vtable
		// slot 2, 0x676EF0) fills the slots from the LIST file's stream.
		// The slots form four lists, laid out by a table of first slots
		// (0xA6A014) and a table of sizes (0x962684: size, largest file).
		struct ReplayInfoList {
			typedef struct __publicMethods {
				BOOL (ReplayInfoList::* Read)(void* stream);
			} __publicMethods;

			// The vector's begin and end on the list, and an entry: 0x108
			// bytes, its vtable (whose third function, 0x676820, fills it
			// from a stream holding a 125-byte record), the slot it names at
			// +4 (-1 when never filled, 0x676B70) and the slot's two bytes
			// at +0x106.
			static constexpr std::size_t Entries = 0x8, EntriesEnd = 0xC, EntryBytes = 0x108, EntrySlot = 0x4, EntrySlotBytes = 0x106, EntryDeserialize = 2;
			// The same, read: the vector's two ends, the n-th entry of a
			// table that starts at `entries`, the slot an entry names and
			// where its two bytes are.
			static std::uint8_t* GetEntries(ReplayInfoList* list) { return *reinterpret_cast<std::uint8_t**>(reinterpret_cast<std::uint8_t*>(list) + Entries); }
			static std::uint8_t* GetEntriesEnd(ReplayInfoList* list) { return *reinterpret_cast<std::uint8_t**>(reinterpret_cast<std::uint8_t*>(list) + EntriesEnd); }
			static std::uint8_t* GetEntry(std::uint8_t* entries, int at) { return entries + at * EntryBytes; }
			static std::uint32_t GetEntrySlot(const std::uint8_t* entry) { return *reinterpret_cast<const std::uint32_t*>(entry + EntrySlot); }
			static std::uint8_t* GetEntrySlotBytes(std::uint8_t* entry) { return entry + EntrySlotBytes; }
			// An entry's own function that fills it from a stream.
			static PVOID GetEntryDeserialize(std::uint8_t* entry) { return (*reinterpret_cast<PVOID**>(entry))[EntryDeserialize]; }

			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;
			static DWORD* listFirstSlot;
			static DWORD* listSizes;
		};

		// What the game does to play a replay it has loaded into the replay
		// system (the replay channel's ReplayPlayer, 0x482CE0): a battle
		// Request (two 0xA0-byte player blocks) is built from the replay's
		// header and its slot record (a ReplayInfoList entry, 0x108 bytes),
		// and handed to the battle flow, whose Versus state then loads it.
		// The local battle log's list (BattleLog::SelectEvent's +0x44, created
		// in 0x470820): rows of 0x38 bytes between +0x74 and +0x78 with the
		// slot first, the selected row at +0x84. The DECIDE handler (0x4797C0)
		// stores the row and calls PlayRow (0x4796D0): it reads the slot through
		// the save controller into the mode event's buffer and sets the list's
		// step (+0x6C, run by the Select event's task) to the game's own chain:
		// 0x479020 checks the read, 0x478D40 loads the replay system, builds the
		// request into the mode event and ends Select with 0, which moves the
		// mode to Versus and then Battle.
		struct ReplayBattle {
			static constexpr std::size_t SelectList = 0x44, ListRowsBegin = 0x74, ListRowsEnd = 0x78, ListRowBytes = 0x38, ListSelected = 0x84;
			// The Versus splash (the Versus state's +0x48) advances when its Flash
			// movies finish and the announcer voice ends, or when the player
			// presses Start (0x605240 at 0x605371): the voice at +0x150 is faded
			// (0x686B50), its phase +0x18C and state +0x11C are set to 3, which
			// the state's check waits for, and the two movies at +0x2C8 (8 bytes
			// each) get the "Close" signal (0x78DAF0) when valid (0x78ECD0).
			static constexpr std::size_t VersusSplash = 0x48, SplashState = 0x11C, SplashPhase = 0x18C, SplashVoice = 0x150, SplashMovies = 0x2C8;
			// When the replay's match is over the Battle state opens its end
			// menu (the object at +0x464, 0x484609) and its step 0x484310 waits
			// for the choice at +0x480, which the menu's handler writes
			// (0x42DFEF) and is -1 until then: 0 plays the replay again
			// (0x4846C0), anything else ends the state, which puts the log back
			// on its list. Read from the code; which number the menu's own
			// "leave" writes was not seen, so 1 stands for it.
			static constexpr std::size_t BattleEndChoice = 0x480;
			static constexpr int EndChoiceLeave = 1;
			// The button guide under the replay (END, SLO MO) is the Battle
			// state's bank of four guides at +0x54: the state's start
			// (0x484940) fills it (0x483D00, a guide each from ID_NAV_0023,
			// 0024, 0000 and 0001) and asks it to show the fourth (0x444880),
			// its render (0x483BF0) draws the one shown (0x443E30), and
			// ClearGuides (0x444780) empties it, as the state's setup
			// (0x483ED0) does before the start fills it.
			static constexpr std::size_t BattleGuides = 0x54;
			struct List;
			struct Voice;
			struct Movie;
			struct Splash;
			// The same, read. The battle log's list on its Select state, its
			// rows (each begins with its slot) and the row it has selected.
			static List* GetList(void* select) { return *reinterpret_cast<List**>(reinterpret_cast<std::uint8_t*>(select) + SelectList); }
			static const int* GetRowsBegin(List* list) { return *reinterpret_cast<const int**>(reinterpret_cast<std::uint8_t*>(list) + ListRowsBegin); }
			static const int* GetRowsEnd(List* list) { return *reinterpret_cast<const int**>(reinterpret_cast<std::uint8_t*>(list) + ListRowsEnd); }
			static const int* NextRow(const int* row) { return reinterpret_cast<const int*>(reinterpret_cast<const std::uint8_t*>(row) + ListRowBytes); }
			static int RowIndex(const int* begin, const int* row) { return static_cast<int>((reinterpret_cast<const std::uint8_t*>(row) - reinterpret_cast<const std::uint8_t*>(begin)) / ListRowBytes); }
			static int* GetSelectedRow(List* list) { return reinterpret_cast<int*>(reinterpret_cast<std::uint8_t*>(list) + ListSelected); }
			// The Versus state's splash, its state and phase, its announcer
			// voice and its two movies.
			static Splash* GetSplash(void* versus) { return *reinterpret_cast<Splash**>(reinterpret_cast<std::uint8_t*>(versus) + VersusSplash); }
			static int* GetSplashState(Splash* splash) { return reinterpret_cast<int*>(reinterpret_cast<std::uint8_t*>(splash) + SplashState); }
			static int* GetSplashPhase(Splash* splash) { return reinterpret_cast<int*>(reinterpret_cast<std::uint8_t*>(splash) + SplashPhase); }
			static Voice* GetSplashVoice(Splash* splash) { return *reinterpret_cast<Voice**>(reinterpret_cast<std::uint8_t*>(splash) + SplashVoice); }
			static Movie* GetSplashMovie(Splash* splash, int movie) { return reinterpret_cast<Movie*>(reinterpret_cast<std::uint8_t*>(splash) + SplashMovies + movie * 8); }
			struct Guides;
			static Guides* GetGuides(void* battle) { return reinterpret_cast<Guides*>(reinterpret_cast<std::uint8_t*>(battle) + BattleGuides); }
			typedef struct __staticMethods {
				void (__thiscall* PlayRow)(List* list);
				void (__thiscall* FadeVoice)(Voice* voice, int frames);
				bool (__thiscall* MovieValid)(Movie* movie);
				void (__thiscall* MovieSignal)(Movie* movie, const char* name, int);
				void (__thiscall* ClearGuides)(Guides* guides);
			} __staticMethods;

			static void Locate(HMODULE peRoot);
			static __staticMethods staticMethods;
		};

		// Dimps::Game::SaveDataController (singleton from 0x67C880), which reads
		// and writes the save files through Steam. The replay channel reads a
		// slot into a buffer with ReadSlot (0x67C450) and Start (0x67C3F0),
		// then waits for State (0x67C410, the implementation's +0x240) to
		// reach 2; Busy (0x67C430) refuses a new request while one runs.
		struct SaveDataController {
			struct UnlockMessage;
			typedef struct __publicMethods {
				void (SaveDataController::* ReadSlot)(int slot, void* buffer, int bytes, int a, int b);
				void (SaveDataController::* Start)(int);
				int (SaveDataController::* State)();
				BOOL (SaveDataController::* Busy)();
				// Marks the save data changed (0x67C530), as the Options screen does on leaving; it writes nothing itself.
				void (SaveDataController::* RequestSave)();
				// Starts a save (0x67C3B0), which writes the changed data: the main menu's next start does it
				// for the Options screen. Flag 2 skips the unlock messages first (the battles' replay saves pass 6).
				void (SaveDataController::* StartOperation)(int flags);
			} __publicMethods;
			typedef struct __staticMethods {
				SaveDataController* (*GetSingleton)();
				bool (__thiscall* UnlockIdle)(UnlockMessage* unlock);
			} __staticMethods;

			// The implementation's UnlockMessage, idle once every unlock box a save
			// shows first (0x4DE760) is answered; null until the game's boot builds
			// the implementation (the singleton's own constructor leaves it null).
			static constexpr std::size_t Implementation = 0x4, ImplementationUnlock = 0x4;
			static UnlockMessage* GetUnlockMessage(SaveDataController* controller) {
				auto* const implementation = *reinterpret_cast<std::uint8_t**>(reinterpret_cast<std::uint8_t*>(controller) + Implementation);
				return implementation ? reinterpret_cast<UnlockMessage*>(implementation + ImplementationUnlock) : nullptr;
			}
			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;
			static __staticMethods staticMethods;
		};

		struct Request {
			typedef struct __publicMethods {
				DWORD (Request::* GetRandomSeed)();
				void (Request::* SetIsOnlineBattle)(BOOL isOnlineBattle);
				void (Request::* SetRandomSeed)(DWORD seed);
				// One of a player's battle parameters. The request keeps a
				// table of them a player (0x2B of them, at +0xF0, 0x2B8 bytes
				// a player) and refuses a value outside the parameter's own
				// range. The battle reads them back through
				// Battle::System's vtable +0x158.
				void (Request::* SetPlayerParam)(int player, int param, int value);
			} __publicMethods;

			// The parameters the fighter's own update reads every frame for
			// its gauges, and what their values do there (actor code at
			// 0x5529F0, 0x552B20, 0x557E20, 0x557F60, 0x552E50):
			// PM_NORMAL the gauge behaves as in a match, PM_EMPTY holds it
			// at nothing, PM_FULL holds it full, PM_REFILL fills it again
			// while the fighter is left alone. Training mode sets the same
			// values from its pause menu. PP_VITALITY at PM_REFILL also
			// skips the knockout (0x55C89A).
			enum PlayerParam {
				PP_VITALITY = 0x1A,
				PP_RECOVERABLE_VITALITY = 0x1C,
				PP_SUPER_COMBO = 0x1E,
				PP_REVENGE = 0x21,
				PP_STUN = 0x24,
			};
			enum ParamMode { PM_NORMAL = 0, PM_EMPTY = 6, PM_FULL = 7, PM_REFILL = 8 };

			// The fighter a player brought into the battle, as its native id.
			// Each player has a block in the request, Player 1's at +0x08 and
			// Player 2's at +0x2C0 (0x2B8 apart, the parameter table's own
			// stride), and the block starts with that id. Read off a Training
			// battle of Ken (1) against Hakan (33). Not checked here: the caller
			// validates it against the fighter catalog.
			static int GetFighterId(const Request* r, int player) {
				return *(const int*)((const char*)r + (player ? 0x2C0 : 0x08));
			}
			// The edition the player picked for that fighter (Battle::Edition),
			// the block's last dword (+0x2B4; +0x14 is the voice language):
			// CommonResourceHolder::load (0x5E88E0) chooses the fighter's
			// script folder by the two.
			static int GetFighterEdition(const Request* r, int player) {
				return *(const int*)((const char*)r + (player ? 0x2C0 : 0x08) + 0x2B4);
			}

			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;
		};

		namespace Sprite {
			struct Control {
				typedef struct __publicMethods {
					// The polymorphism here is technically wrong- these methods
					// are deduplicated by the compiler for subclasses of Control
					// with identical implementations. There's no way to safely
					// express this duplication with Detours, because multiple
					// pointers to the same function could hypothetically
					// be independently detoured, which would result in a last-writer-wins
					// situation. Instead, just put it in the parent class and be careful.
					void(Control::* Disable_0x57bd80)();
					void(Control::* Enable_0x577910)();
					void(Control::* Enable_0x588450)();
				} __publicMethods;

				static DWORD* GetEnabled(Control* c) {
					return (DWORD*)((unsigned int)c + 0x18);
				}
				static void Locate(HMODULE peRoot);
				static __publicMethods publicMethods;
			};

			struct SingleNodeControl : Control {
				static int* GetCurrentFrame(SingleNodeControl* c) {
					return (int*)((unsigned int)c + 0x28);
				}
				static IEmSpriteNode** GetSpriteNode(SingleNodeControl* c) {
					return (IEmSpriteNode**)((unsigned int)c + 0x1c);
				}
			};

			// The textures the game makes of a picture sheet (#EMB, 0x6DF130 Emb_CreateTextures):
			// one a picture, in the sheet's order, cut short at the first picture it cannot make.
			// A texture's width is at +0x10, its height at +0x14.
			struct EmbTextureList {
				void* vtbl;
				void** items;
				DWORD capacity;
				DWORD count;
			};
			static_assert(offsetof(EmbTextureList, items) == 0x4 && offsetof(EmbTextureList, count) == 0xc, "the texture list's layout");

			// One key of a HUD sprite's picture track, 32 bytes as the #EMS file holds it: the
			// picture's number in the sheet (negative: none), flags, and its part of the picture in pixels.
			struct PictureKey {
				int picture;
				DWORD flags;
				DWORD pad_0x8;
				DWORD wrap;
				float uv[4];
			};
			static_assert(sizeof(PictureKey) == 0x20, "a picture key is 32 bytes");

			// A sprite of a battle HUD (vtable 0x9c7ba0, 0x260 bytes): one #EMS action played with the
			// textures of its sheet.
			struct EmSprite {
				typedef struct __publicMethods {
					// 0x6ed070, __thiscall, returns with ret 8; its one caller is the sprite's track update
					// 0x6eda90, as the sprite resets and each frame after. It reads the texture of the key's
					// picture from the sprite's list (items[picture], then its width and height) without
					// checking the number against the list's count; a negative number, or no list, takes the
					// path that clears the sprite's texture (+0xa0).
					char (EmSprite::* ApplyTextureKey)(PictureKey* key, void* colour);
				} __publicMethods;

				// The #EMS action the sprite plays; its name, up to 32 characters, is at +0x30.
				static const char** GetAction(EmSprite* s) {
					return (const char**)((unsigned int)s + 0x8);
				}
				static EmbTextureList** GetTextureList(EmSprite* s) {
					return (EmbTextureList**)((unsigned int)s + 0xc);
				}
				static void Locate(HMODULE peRoot);
				static __publicMethods publicMethods;
			};
		}
	}
}