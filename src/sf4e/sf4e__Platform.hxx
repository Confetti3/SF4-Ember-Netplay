#pragma once

#include <vector>
#include <windows.h>
#include "../Dimps/Dimps__Platform.hxx"
#include "../common/GfxActionPoolState.hxx"
#include "sf4e.hxx"

namespace sf4e {
	namespace Platform {
		void Install();
		unsigned long long AsyncLogDropped();

		struct D3D : Dimps::Platform::D3D
		{
			static void Install();

			void Destroy();
			DWORD Reset();
			void RunScene_Render(Dimps::Platform::CommandBuffer* sceneCommandList);
			int LimitFrame(float frameDelta);
			int LimitPacedFrame(float frameDelta);
			void BuildPresentParameters();
			DWORD CreateDevice();

			// Rift pacing hand-off with the game tick. The limiter runs after
			// Present on the game thread (0x7716E0), whatever the game's
			// RenderingThread setting. A request applies to the next limiter call
			// (positive: longer frame). Take returns what the limiter really
			// changed since the last take. Cancel drops anything in flight so
			// it cannot reach a reset controller.
			static void RequestFrameShift(double ms);
			static double TakeAppliedShift();
			static void CancelFrameShift();
		};

		struct GFxApp : Dimps::Platform::GFxApp
		{
			using ActionMemento = sf4e::Eva::IEmSpriteAction::AdditionalMemento;

			// The actions of the slots `pool` marks in use are kept beside it,
			// packed in slot order (gfx::PackInUse), in the System memento's tail.
			struct AdditionalMemento {
				gfx::PoolState pool;
			};

			// The actions a record keeps now: one per slot the live pool marks
			// in use. The System memento is sized with it.
			static std::uint32_t LiveActions(Dimps::Platform::GFxApp* a);
			// A pool the memento cannot represent, `actions` not holding one
			// entry per slot in use, or a saved pool that does not fit the live
			// one, sets Game::MementoFailure (no action is written then).
			static void RecordToAdditionalMemento(Dimps::Platform::GFxApp* a, AdditionalMemento& m,
				memento::Entries<ActionMemento> actions);
			static void RestoreFromAdditionalMemento(Dimps::Platform::GFxApp* a, const AdditionalMemento& m,
				memento::Entries<const ActionMemento> actions);
		};

		struct Main : Dimps::Platform::Main
		{
			static void Install();

			int Initialize(void*, void*, void*);
			int ApplyStartupParams(void* params);
			void Destroy();
			void WriteDisplayConfig();
			static void WINAPI RunWindowFunc(Dimps::Platform::Main* lpMain, HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
		};

		struct Sound : Dimps::Platform::Sound
		{
			static void Install();
			static bool bAllowNewPlayers;

			static uint32_t GetNewPlayerHandle();
		};

		template <int N>
		struct SoundObjectPoolEntry : Dimps::Platform::SoundObjectPoolEntry<N> {
			struct SaveState {
				uint32_t handle;
				DWORD field_0x4;
				uint8_t data[N];
			};
		};

		template <int N>
		struct SoundObjectPool : Dimps::Platform::SoundObjectPool<N> {
			struct SaveState {
				std::vector<typename SoundObjectPoolEntry<N>::SaveState> inactive;
				std::vector<typename SoundObjectPoolEntry<N>::SaveState> active;
			};

			static void Load(Dimps::Platform::SoundObjectPool<N>* pool, SaveState* src) {
				Dimps::Platform::SoundObjectPoolEntry<N>* cursor;
				// Move all active entries to inactive so that we can
				// then pull them off as are needed.
				for (cursor = pool->activeHead; pool->activeHead != NULL; cursor = pool->activeHead) {
					pool->activeHead = cursor->next;
					cursor->prev = pool->inactiveTail;
					cursor->next = NULL;
					if (pool->inactiveHead == NULL) {
						pool->inactiveHead = cursor;
					}
					if (pool->inactiveTail != NULL) {
						pool->inactiveTail->next = cursor;
					}
					pool->inactiveTail = cursor;
				}
				pool->activeTail = NULL;

				// The pool's entries are fixed, so a saved state never holds more
				// than it has; the checks keep a mismatch from walking off a list.
				for (auto activeIter = src->active.begin(); activeIter != src->active.end() && pool->inactiveHead != NULL; activeIter++) {
					Dimps::Platform::SoundObjectPoolEntry<N>* newActiveEntry = pool->inactiveHead;
					pool->inactiveHead = newActiveEntry->next;
					// The new head must not point back at an entry that is now active.
					if (pool->inactiveHead == NULL) {
						pool->inactiveTail = NULL;
					}
					else {
						pool->inactiveHead->prev = NULL;
					}
					newActiveEntry->prev = pool->activeTail;
					newActiveEntry->next = NULL;
					newActiveEntry->handle = activeIter->handle;
					newActiveEntry->field_0x4 = activeIter->field_0x4;
					memcpy(newActiveEntry->data, activeIter->data, N);

					// Update the pool's active list pointers. This newly active
					// item will always be the last, but it may also require
					// additional reconciliation.
					if (pool->activeHead == NULL) {
						pool->activeHead = newActiveEntry;
					}
					if (pool->activeTail != NULL) {
						pool->activeTail->next = newActiveEntry;
					}
					pool->activeTail = newActiveEntry;
				}

				cursor = pool->inactiveHead;
				for (auto inactiveIter = src->inactive.begin(); inactiveIter != src->inactive.end() && cursor != NULL; inactiveIter++) {
					cursor->handle = inactiveIter->handle;
					cursor->field_0x4 = inactiveIter->field_0x4;
					memcpy(cursor->data, inactiveIter->data, N);
					cursor = cursor->next;
				}
			}

			// Overwrites dst. Its vectors are cleared, not freed, so a reused
			// record keeps its capacity.
			static void Save(Dimps::Platform::SoundObjectPool<N>* pool, SaveState* dst) {
				dst->inactive.clear();
				dst->active.clear();
				Dimps::Platform::SoundObjectPoolEntry<N>* cursor;
				for (cursor = pool->inactiveHead; cursor != NULL; cursor = cursor->next) {
					typename SoundObjectPoolEntry<N>::SaveState entryState;
					entryState.handle = cursor->handle;
					entryState.field_0x4 = cursor->field_0x4;
					memcpy(entryState.data, cursor->data, N);
					dst->inactive.push_back(entryState);
				}
				for (cursor = pool->activeHead; cursor != NULL; cursor = cursor->next) {
					typename SoundObjectPoolEntry<N>::SaveState entryState;
					entryState.handle = cursor->handle;
					entryState.field_0x4 = cursor->field_0x4;
					memcpy(entryState.data, cursor->data, N);
					dst->active.push_back(entryState);
				}
			}
		};
	}
}
