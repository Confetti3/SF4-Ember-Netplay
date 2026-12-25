#pragma once

#include <windows.h>

#include "Dimps__Eva.hxx"
#include "Dimps__Game.hxx"
#include "Dimps__Game__Battle.hxx"
#include "Dimps__Game__Battle__Chara.hxx"
#include "Dimps__Math.hxx"

namespace Dimps {
    namespace Game {
        namespace Battle {
            using Dimps::Math::FixedPoint;

            struct System
            {
                enum BattleFlow {
                    BF__START_DEMO = 0,
                    BF__READY = 1,
                    BF__FIGHT = 2,
                    BF__FINISH = 3,
                    BF__ROUND_RESULT = 4,
                    BF__MATCH_RESULT = 5,
                    BF__DRAW_RESULT = 6,
                    BF__BONUS_RESULT = 7,
                    BF__CONTINUE = 8,
                    BF__GAME_OVER = 9,
                    BF__BTL_START = 10,
                    BF__BTL_OVER = 11,
                    BF__MATCH_START = 12,
                    BF__MATCH_OVER = 13,
                    BF__ROUND_START = 14,
                    BF__ROUND_OVER = 15,
                    BF__IDLE = 16,
                    BF__RESTART = 17,
                };

                enum UnitIndex {
                    U_CHARA = 0,
                    U_STAGE = 1,
                    U_VFX = 2,
                    U_HUD = 3,
                    U_CAMERA = 4,
                    U_LIGHT = 5,
                    U_SOUND = 6,
                    U_EFFECT = 7,
                    U_COMMAND = 8,
                    U_NETWORK = 9,
                    U_COM = 10,
                    U_PAUSE = 11
                };

                enum TaskCoreIndex {
                    TCI_UPDATE = 0,
                    TCI_RENDER = 1
                };

                enum BattleExitType {
                    // A non-arcade battle has ended, or an arcade battle has
                    // ended in the player's favor. This may mean displaying
                    // a menu to the users (like versus mode), or it may not
                    // (like network mode).
                    BET_RESULT = 0x0,

                    // Only used by Arcade mode, to return to the main menu
                    // when the player doesn't continue.
                    BET_GAMEOVER = 0x1,

                    // Only used by Arcade mode, to return to the character
                    // select screen when the player continues.
                    BET_CONTINUE = 0x2,

                    // A user paused and selected "exit to main menu", "stop
                    // replay", or otherwise backed completely out of the game.
                    BET_PAUSE_TOMAINMENU = 0x3,

                    // A user paused and selected "exit to character select",
                    // from any of the modes that support that.
                    BET_PAUSE_TOCHARACTER = 0x4,

                    // In trials, the user selected "to next trial" from the
                    // pause menu.
                    BET_TRIAL_TONEXTTRIAL = 0x7,

                    BET_UNDEFINED = 0xffffffff
                };

                enum SystemSimulationFlags {
                    // System+0x1454: pause/Training hold, native online wait,
                    // and Battle Log replay freeze (CheckAny @ 0x5D9B80).
                    SSF_PAUSE_OR_HOLD = 0x1,
                    SSF_NATIVE_ONLINE_WAIT = 0x4,
                    SSF_REPLAY_FREEZE = 0x8,
                };

                enum SystemTransitionType {
                    STT_NONE = 0,
                    STT_FADEINFROMBLACK = 1,
                    STT_FADEOUTTOBLACK = 2
                };

                typedef struct Memento {
                    char pad[0x700];
                } Memento;

                enum ReadyState {
                    RS_START = 0x0,
                    RS_LOADING = 0x1,
                    RS_INITIALIZING = 0x2,
                    RS_INITIALIZED = 0x3,
                    RS_UNK4 = 0x4,
                    RS_FIGHT = 0x5,
                    RS_ISLEAVING = 0x6,
                    RS_HALTED = 0x7,
                };

                // Who plays a side (GetPlayerControl). Everything that picks a
                // fighter's next action tests for PC_DUMMY: 0x599520 and
                // 0x59A6A0 send it to the dummy's own logic, which follows the
                // Training menu's Action and Guard (0x598A00) and allows no
                // move of its own unless the Action is CPU (0x5996F0); any
                // other value plays the side from its pad input.
                enum PlayerControl {
                    PC_PAD = 0,
                    PC_DUMMY = 2,
                    // The pause menu's own Record and Playback.
                    PC_MENU_RECORDER = 3,
                };

                typedef struct __staticVars {
                    DWORD* CurrentBattleFlow;
                    DWORD* PreviousBattleFlow;
                    DWORD* CurrentBattleFlowSubstate;
                    DWORD* PreviousBattleFlowSubstate;
                    FixedPoint* CurrentBattleFlowFrame;
                    FixedPoint* CurrentBattleFlowSubstateFrame;
                    FixedPoint* PreviousBattleFlowSubstateFrame;
                    FixedPoint* PreviousBattleFlowFrame;
                    void(**BattleFlowCallback_CallEveryFrame_aa9254)(System* sys);
                    void(**BattleFlowSubstateCallable_aa9258)(System* sys);
                } __staticVars;

                typedef struct __publicMethods {
                    void (System::* BattleUpdate)();

                    Chara::Unit* (System::* GetCharaUnit)();
                    GameManager* (System::* GetGameManager)();
                    void (System::* GetGlobalTimeScale_Fixed)(FixedPoint* out);
                    void (System::* GetUnitTimeScale_Fixed)(FixedPoint* localTimeScale, int side);

                    // Realistically this is an IUnit*, but since I don't have complete
                    // typings for now, just mark it as void* and rely on the caller to
                    // cast based on the unit index.
                    void* (System::* GetUnitByIndex)(unsigned int index);

                    void (System::* SysMain_HandleTrainingModeFeatures)();
                    void (System::* SysMain_UpdatePauseState)();
                    // 0x5D7750, called only by SysMain_UpdatePauseState after the
                    // pause menu check: in a fight with the slow-motion flag set
                    // (GetSlowMotion) it sets SSF_REPLAY_FREEZE on one call and
                    // clears it on the next, and otherwise clears it. That is the
                    // Battle Log's half speed.
                    void (System::* ReplayCadence)();
                    Eva::TaskCore* (System::* GetTaskCore)(unsigned int index);
                    void (System::* CloseBattle)();
                    bool (System::* IsFight)();
                    bool (System::* IsLeavingBattle)();
                    void (System::* RecordAllToInternalMementoKeys)();
                    void (System::* RestoreAllFromInternalMementoKeys)();

                    void (System::* RecordToInternalMementoKey)(GameMementoKey::MementoID* id);
                    void (System::* RestoreFromInternalMementoKey)(GameMementoKey::MementoID* id);

                    int (System::* GetGameMode)();
                    int (System::* GetNumCharasToSimulateThisFrame)();
                } __publicMethods;

                typedef struct __mementoableMethods {
                    int (System::* GetMementoSize)();
                    int (System::* RecordToMemento)(Memento* memento, GameMementoKey::MementoID* id);
                    int (System::* RestoreFromMemento)(Memento* memento, GameMementoKey::MementoID* id);
                } __mementoableMethods;

                typedef struct __staticMethods {
                    System* (*GetSingleton)();
                    void (*OnBattleFlow_BattleStart)(System* s);
                    void (*SetBattleFlow)(System* s, int newFlow);
                } __staticMethods;

                // When IMementoable methods are called, the base of the `this`
                // pointer needs to point at the IMementoable vtable contained
                // in the System object, which is _not_ the base of the object-
                // it's at offset 0x4. These helpers can make things a little
                // more clear when invoking IMementoable methods.
                static System* ToMementoable(System* s) {
                    return (System*)((unsigned int)s + 0x4);
                }
                static System* FromMementoable(System* s) {
                    return (System*)((unsigned int)s - 0x4);
                }

                static void Locate(HMODULE peRoot);
                static FixedPoint* GetNumFramesSimulated_FixedPoint(System* s) {
                    return (FixedPoint*)((unsigned int)s + 0xdd4);
                }
                static int* GetBattleExitType(System* s) {
                    return (int*)((unsigned int)s + 0xe40);
                }
                // The camera's two targets and their previous frame's (+0x10, +0x20,
                // +0x30, +0x40, each a vec4): set by updateCameraTargets (0x5e1460),
                // and what the screen clamp keeps each fighter within 2.5 of.
                static void SetCameraX(System* s, float x) {
                    for (unsigned at = 0x10; at <= 0x40; at += 0x10) *(float*)((unsigned int)s + at) = x;
                }
                static int* GetFirstCharaToSimulate(System* s) {
                    return (int*)((unsigned int)s + 0xd74);
                }

                static int* GetReadyState(System* s) {
                    return (int*)((unsigned int)s + 0xdf8);
                }
                static Eva::EmRandom* GetRandom(System* s) {
                    return (Eva::EmRandom*)((unsigned int)s + 0x50);
                }
                static Request** GetRequest(System* s) {
                    return (Request**)((unsigned int)s + 0x98);
                }
                // A side's PlayerControl as the battle plays it, null outside a
                // battle. The battle keeps two copies of its players, 0x2B8
                // bytes a side with the control at +0x1C: the one it plays
                // (+0xA0, read through the pointer at +0x9C, 0x5D9770) and the
                // one the Training menu sets (+0x6D8). The Action is turned
                // into the menu's copy only when the pause menu closes or the
                // battle starts (0x5D8D90: 4 is PC_PAD, 5 and 6 are
                // PC_MENU_RECORDER, any other PC_DUMMY), and 0x5D8AB0 then
                // copies it over the played one, so writing the Action alone
                // changes no control. Neither copy is in the battle's memento.
                static int* GetPlayerControl(System* s, int side);
                // The same side's control in the menu's copy.
                static int* GetMenuPlayerControl(System* s, int side) {
                    return (int*)((unsigned int)s + 0x6d8 + side * 0x2b8 + 0x1c);
                }
                static DWORD* GetSkipRelatedFlags_0xd8c(System* s) {
                    return (DWORD*)((unsigned int)s + 0xd8c);
                }
                static DWORD* GetSimulationFlags(System* s) {
                    return (DWORD*)((unsigned int)s + 0x1454);
                }
                // Whether the pause state (0x5DBAA0) holds the update core's
                // tasks: CheckAny(0xd) as it last acted on it (TaskHold.hxx).
                // Not in the System memento; SaveState keeps it (d.tasksHeld).
                static DWORD* GetTasksHeld(System* s) {
                    return (DWORD*)((unsigned int)s + 0x145c);
                }
                static int* GetPausingPlayer(System* s) {
                    // 0x5DB7BE stores the player after Pause::Unit Open at 0x5DB799.
                    // 0x5DB673 (forced close), 0x5DB8C4 (resume), and 0x5DA896
                    // (CloseBattle/SYS START reset) store -1. Training hold leaves it unset.
                    return (int*)((unsigned int)s + 0x1458);
                }
                // +0x1464, the Battle Log's half speed: read through vtable
                // +0x1DC (0x5D9FB0) and written through +0x1E0 (0x5D9FC0), both
                // plain dword accesses. The replay battle's "BATTLE CHECK SLOW"
                // task (0x484170) flips it on a Select press in the fight, and
                // 0x5DA5F0 zeroes it with the simulation flags.
                static int* GetSlowMotion(System* s) {
                    return (int*)((unsigned int)s + 0x1464);
                }
                // +0x14A4, the key RecordToInternalMementoKey (0x5DAAB0) and its
                // restore use for the battle's own memento. The constructor
                // (0x5D94B0) zeroes it; the record initializes it while its
                // mementoableObject is null.
                static GameMementoKey* GetMementoKey(System* s) {
                    return (GameMementoKey*)((unsigned int)s + 0x14a4);
                }
                static FixedPoint* GetTransitionProgress(System* s) {
                    return (FixedPoint*)((unsigned int)s + 0xe24);
                }
                static FixedPoint* GetTransitionSpeed(System* s) {
                    return (FixedPoint*)((unsigned int)s + 0xe28);
                }
                static int* GetTransitionType(System* s) {
                    return (int*)((unsigned int)s + 0xe20);
                }
                static __mementoableMethods mementoableMethods;
                static __publicMethods publicMethods;
                static __staticMethods staticMethods;
                static __staticVars staticVars;
            };
        }
    }
}
