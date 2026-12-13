#pragma once

#include <cstdint>
#include <random>
#include <string>
#include <windows.h>

#include "../Dimps/Dimps__Eva.hxx"
#include "../common/MementoTail.hxx"
#include "../common/sf4e__NetplayConfig.hxx"
#include "../platform/HelperProcess.hxx"

namespace sf4e {
	typedef struct Args {
		bool bShowConsole = false;
	} Args;

	typedef struct Payload {
		uint32_t magic = 0x53463442; // SF4 bootstrap, independent of session settings.
		uint32_t version = 2;
		Args args;
		HANDLE hSyncEvent = NULL;
		// The launcher's crash dump channel (common/CrashDump.hxx).
		HANDLE hDumpRequest = NULL;
		HANDLE hDumpDone = NULL;
		HANDLE hDumpMailbox = NULL;
		platform::HelperBootstrap helper;
        platform::HelperBootstrap discord;
		uint32_t helperError = 0;
		NetplayConfig netplay = {};
	} Payload;

	inline bool IsCompatiblePayload(const Payload* payload, size_t length) {
		return payload && length == sizeof(Payload) && payload->magic == 0x53463442 && payload->version == 2 &&
			payload->netplay.version == SF4E_NETPLAY_CONFIG_VERSION;
	}

	extern std::string sidecarHash;
	extern std::mt19937 localRand;
	extern Args args;
	extern HANDLE hSyncEvent;

	void Install(HINSTANCE hinstDll, const Payload* const payload);
	// After the hook transaction that Install filled has committed: code
	// patches that are only safe with their hooks in place.
	void HooksCommitted();

	namespace Eva {
		struct IEmSpriteAction : Dimps::Eva::IEmSpriteAction {
			struct AdditionalMemento {
				Dimps::Eva::IEmSpriteAction action;
			};

			static void RecordToAdditionalMemento(Dimps::Eva::IEmSpriteAction* a, AdditionalMemento& m);
			static void RestoreFromAdditionalMemento(Dimps::Eva::IEmSpriteAction* a, const AdditionalMemento& m);
		};

		struct Task : Dimps::Eva::Task {
			struct TaskFunctorBuf {
				char pad[0x10];
			};

			struct AdditionalMemento {
				Dimps::Eva::Task rawTask;

				TaskFunctorBuf cancelFunctor;
				TaskFunctorBuf workFunctor;
				bool hasCancelFunctor;
				bool hasWorkFunctor;
			};

			// False when a functor has an unknown or oversized vtable; that
			// functor is left out and the state must not be used.
			static bool RecordToAdditionalMemento(Dimps::Eva::Task* t, AdditionalMemento& m);
			static void RestoreFromAdditionalMemento(Dimps::Eva::Task* t, const AdditionalMemento& m);
		};

		struct TaskCore : Dimps::Eva::TaskCore {
			// This is wrong- this is variable length, but we only care about storing
			// the data of the System task core right now. It would make more sense
			// for this to be associated with the Task memento, but the core is the
			// object that knows how large the private per-task data is.
			struct TaskDataBuf {
				// Derived from 0x5da300
				char pad[0x20];
			};

			// One listed task and its private data.
			struct TaskEntry {
				Task::AdditionalMemento task;
				TaskDataBuf data;
			};

			// The listed tasks are kept beside this, packed in list order, in
			// the System memento's tail.
			struct AdditionalMemento {
				int numUsed;
			};

			// The tasks a record keeps now: the core's list, at most
			// MAX_TASKS_PER_CORE. The System memento is sized with it.
			static std::uint32_t LiveTasks(Dimps::Eva::TaskCore* c);
			// Records what fits in `tasks` and sets Game::MementoFailure::record
			// when the core holds state the memento cannot represent; restore
			// sets Game::MementoFailure::restore when it cannot rebuild a task.
			static void RecordToAdditionalMemento(Dimps::Eva::TaskCore* c, AdditionalMemento& m,
				memento::Entries<TaskEntry> tasks);
			static void RestoreFromAdditionalMemento(Dimps::Eva::TaskCore* c, const AdditionalMemento& m,
				memento::Entries<const TaskEntry> tasks);
		};
	}
}
