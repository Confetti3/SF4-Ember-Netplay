#pragma once
#include <cstdint>
#include <cstring>

// The menus' music bank: the menu reads its path from a table entry each time
// it loads its music (Dimps::Sound::LoadMenuBgm), so the entry is pointed at
// one of the catalog's banks, or back at the game's own path. Nothing on disk
// changes. The music player (sf4e__Music.cxx) points it, on the game thread.
namespace sf4e {
	namespace MenuMusic {
		// The menu's table entry and what must be true of it before it is written.
		struct Target {
			// The entry, or null where it is not writable data of the game.
			const char** entry;
			// The path it holds in the game, which the entry has to point at.
			const char* nativePath;
			// The game's image, which the entry's pointer has to lie in.
			std::uintptr_t imageBegin, imageEnd;
		};

		// The entry, checked once when it is made. An entry that is not the one this
		// code knows is never written.
		class Entry {
		public:
			explicit Entry(const Target& target) : target_(target) {
				unavailable_ = Check();
				if (!unavailable_) original_ = *target_.entry;
			}
			Entry(const Entry&) = delete;
			Entry& operator=(const Entry&) = delete;
			// Why the entry is left alone, or null when it is used.
			const char* Unavailable() const { return unavailable_; }
			// Points the entry at `path`, which must outlive the game's use of it (a
			// catalog track's path), or back at the game's own path with null.
			void Point(const char* path) {
				if (!unavailable_) *target_.entry = path ? path : original_;
			}
		private:
			const char* Check() const {
				if (!target_.entry) return "its table entry is not writable game data";
				const std::uintptr_t at = reinterpret_cast<std::uintptr_t>(*target_.entry);
				const std::size_t size = std::strlen(target_.nativePath) + 1;
				if (at < target_.imageBegin || at >= target_.imageEnd || target_.imageEnd - at < size)
					return "its table entry points outside the game";
				if (std::memcmp(*target_.entry, target_.nativePath, size) != 0) return "its table entry is not the menu track";
				return nullptr;
			}
			Target target_;
			const char* unavailable_ = nullptr;
			const char* original_ = nullptr;
		};

		// The game's entry, checked the first time it is asked for.
		Entry& Game();
	}
}
