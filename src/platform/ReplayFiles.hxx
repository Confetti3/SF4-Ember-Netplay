#pragma once

// The game's replay files on this PC (ReplaySlots.hxx has their layout):
// copying every match replay out of the game's slots into Ember's archive,
// and putting an archived one back. Shared by the launcher, which archives
// before and after a game run, and Sidecar, which archives as the game saves,
// lists the archive and imports from it while the game runs.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../common/ReplayInputDetails.hxx"
#include "../common/ReplaySlots.hxx"
#include "../common/ReplayFileSafety.hxx"
#include "../common/ReplayProvenance.hxx"

namespace sf4e { namespace platform { namespace replays {

// The slots a Versus battle saves into: the match list Sidecar gives the game
// (sf4e__Game__Battle.cxx). The stock game uses 300 to 309 and keeps replays
// the native online service handed out in 280 to 299, which are copied too.
constexpr int kFirstMatchSlot = 280, kLastMatchSlot = replayslots::kSlots - 1;

// The game's save folders, one for each Steam account that has played on this
// PC, and the folder the replays are copied to (%APPDATA%\sf4e\replays).
// archive is empty when Windows has no settings folder for this user, saves
// when there is no Steam path or no settings folder.
// active is the one of saves that belongs to the account signed in to the
// running Steam client (its ActiveUser, or under Proton the client's
// MostRecent login), empty when Steam is not running or that account has no
// saves here. outbox holds replays on their way into the
// archive (%LOCALAPPDATA%, so a failing archive folder does not stop it),
// empty when Windows has no local settings folder.
struct Folders {
	std::vector<std::filesystem::path> saves;
	std::filesystem::path archive, active, outbox;
};
Folders FindFolders();
// Folders' archive alone, without the look for the game's saves.
std::filesystem::path ArchivePath();

// Copies every match replay not yet in the archive, one file each, named by
// its save time (UTC) and CRC (ReplayArchivePass.hxx). The archive holds a
// replay when one of its files is that replay, whatever its save time: a
// replay put back into the game is saved there under a new time. Sidecar
// copies the signed-in account's replays as the game saves them: each match
// start and end and each change to the save folder asks for a pass, passes go
// on for two minutes after a match ends, and every thirty seconds while the
// outbox holds replays. A replay goes through the outbox, which it leaves
// once the archive holds it. Its record is made from its own header, never
// taken from the game's index (ReplayArchivePass.hxx: ExportFromFile). This
// is the launcher's sweep before and after a game run, for every account,
// which also empties an outbox a closed game left. Returns how many were copied, or -1 when there is nowhere to copy
// from or to.
int Archive();

// Preparation reads slots/indexes, verifies the backup and encodes recovery on
// the worker. The immutable result is handed once to the game owner. Commit
// rereads exact overwrite targets and the verified backup in the single Apply
// executor's pre-write gate, then performs Steam/live-table
// publication and rollback. Incomplete recovery is retained and persisted by
// the worker, and blocks all further imports. No planning or archive scans in Commit.
struct Imported {
	int slot = -1;
	replayslots::Bytes record, slotBytes;
};
// Failures distinguish rejection, restored originals and incomplete recovery.
enum class ImportResult { Done, NoFolder, NotAReplay, IndexBehind, ArchiveFailed, IndexDamaged, RejectedBeforeWrite, FailedRestored, RecoveryIncomplete };
inline const char* ImportNotice(ImportResult result) {
 switch (result) {
 case ImportResult::IndexBehind: return "replays.not_added_yet";
 case ImportResult::NotAReplay: return "replays.not_added";
 case ImportResult::ArchiveFailed: return "replays.not_added_archive";
 case ImportResult::FailedRestored: return "replays.not_added_restored";
 case ImportResult::RecoveryIncomplete: return "replays.not_added_recovery";
 case ImportResult::Done: return "";
 default: return "replays.not_added_files";
 }
}
using Writer = std::function<bool(const std::string& name, const replayslots::Bytes& contents)>;
using Remover = std::function<bool(const std::string& name)>;
using Publisher = std::function<bool(const Imported& imported)>;
struct PreparedImport {
 ImportResult result = ImportResult::RejectedBeforeWrite;
 Imported imported;
 std::vector<replayfiles::Change> changes;
 replayfiles::BackupEvidence backup;
 std::filesystem::path source, recoveryFile;
 replayslots::Bytes recoveryBytes;
 // Armed before any reads; notifications only invalidate the owned snapshots.
 std::function<bool()> notInvalidated;
 bool Fresh() const {
  return notInvalidated && notInvalidated() && replayfiles::ImportFilesUnchanged(changes, backup);
 }
};
using ImportTransaction = std::shared_ptr<const PreparedImport>;
// Done here means queued; only CommitImport reports a completed import.
ImportResult WantImport(const std::filesystem::path& file);
bool TakeImport(ImportTransaction& out);
ImportResult CommitImport(const ImportTransaction& prepared, const Writer& write, const Remover& remove, const Publisher& publish, bool watched);

// Enqueue recording-boundary facts only. One worker observes the active
// account's slots and binds delayed saves; a missed baseline receives no names.
// On native close, bind a unique newly saved body to these names; no archive-to-time
// join is performed. Native metadata has no verified Ember player/session ID,
// so initial attribution uses account, slot change, fighters and native save
// time within this match's lifetime. Body-bound notes thereafter are exact.
// A tournament game passes its set (SetTag); the names keep it only when
// NoteMatchEnd says its result was confirmed.
// Both also ask for an archive pass (Archive).
// A battle the game does not save (the opponent left) passes the replay the
// recorder holds, or nothing: the next archive pass puts it in the archive,
// and the names bind to it.
// No class for either side.
inline const SkillBadge NoClasses[2] = {};
// `classes` are the sides' classes as the match HUD shows them (MatchSide::badge);
// only a class is kept, never "?" or the developer mark.
void NoteMatchStart(const std::string& p1, const std::string& p2, bool spectating, int fighter1, int fighter2, bool recordingEnabled,
	const replayfiles::SetTag& set = {}, const SkillBadge (&classes)[2] = NoClasses);
void NoteMatchEnd(bool confirmed, replayslots::Bytes unsaved);
// An in-place rematch: the game before it ended with a confirmed result, and
// the next starts in the same battle with the same players, fighters and set.
// `ended` is the replay of the game that ended when the game did not save it
// (it saves a battle's first game only, common/InPlaceReplays.hxx), kept and
// named as NoteMatchEnd keeps a battle the game did not save.
void NoteGameRestarted(replayslots::Bytes ended);

// Remembers that an archived replay was played with Watch now (watched.txt in
// the archive), so the list can say so.
void MarkWatched(const std::filesystem::path& file);
// Marks a replay the player wants to find again (kept.txt), or takes the mark off.
void MarkKept(const std::filesystem::path& file, bool kept);
// The same for a replay its set's bridge or the replay archive has (sent.txt),
// and for a set's replay its bridge refused because the set is closed
// (closed.txt), which the replay archive may still take.
void MarkSent(const std::filesystem::path& file);
void MarkSetClosed(const std::filesystem::path& file);

// Where a set's pack is saved: packs\<matchId>.emberpack in the archive, the
// folder made. Empty when there is no archive or the ID is not a plain one.
std::filesystem::path SetPackPath(const std::string& matchId);
// Where a game downloaded from the public replay archive to be watched is
// saved: watching\<digest>.emberreplay in the archive folder, the folder made.
// The folder is not part of the archive's listing
// (Ember's own files are listed from the archive's root), so a game watched
// this way is not a match of the player's own. Empty when there is no archive
// or the digest is not 64 lowercase hex digits.
std::filesystem::path ArchiveWatchPath(const std::string& digest);
// Removes every other file there: only the game asked for last is kept.
void PruneArchiveWatching(const std::filesystem::path& keep);
// Removes the games downloaded to watch (ArchiveWatchPath): at the start, when none is waited for.
void ClearArchiveWatching();
// Puts every game of a set's pack, or the one replay of a replay file
// (platform/ReplaySetPack.hxx: UnpackFile), into the archive, as games this PC
// watched, those of a set under their set. A game the archive already holds is
// not written again. How many of the file's games the archive holds now; 0 for
// a file that is not a whole replay or pack.
std::size_t ImportReplayFile(const std::filesystem::path& file);

// The archive, newest first. label is the save time in local time, fighters
// the two native fighter IDs from the replay's record (-1 when the file
// holds none), names the players Ember noted (empty when it noted none),
// provenance whether this PC played or only watched that match (Unknown when
// Ember noted neither), watched whether
// it was played with Watch now before, sent whether its set's bridge or the
// replay archive has it, or refused it for good, and setClosed whether its
// set's bridge refused it for a closed set: done for the set only. kept is
// the player's own mark on it (MarkKept). endedEarly: the file stops before
// its match ended (the game or the PC stopped while it was written); only a
// game that writes its replay as the match is played can leave one (SFxT
// Ember), so SF4's and SFV's archives, saved when a match ends, never set it.
struct ArchivedReplay {
	std::filesystem::path path;
	std::string label;
	std::uint64_t time = 0;
	int fighters[2] = {-1, -1};
	int partners[2] = {-1, -1};
	std::string names[2];
	// Each side's public room class when the match was played, as this PC's
	// HUD showed it (ReplayNames::classes); none when it noted none.
	SkillBadge classes[2];
	replayfiles::Provenance provenance = replayfiles::Provenance::Unknown;
	bool watched = false, sent = false, setClosed = false, kept = false;
	bool endedEarly = false;
	// A direct recording identifies the local side inside the file. The helper
	// checks its exact bytes again before removing private session metadata.
	struct RecordedSource { std::string digest; int side; };
	std::optional<RecordedSource> source;
	// The tournament set it was a game of, or none.
	replayfiles::SetTag set;
	// An exported video (<name>.mp4) is beside it.
	bool video = false;
	// What the replay itself says of the match (common/ReplayInputs.hxx);
	// none for a file that is not one it reads.
	std::optional<replayinputs::Summary> summary;
};

// Lists the archive on a thread of its own: Ember's own files from the
// archive root, and usf4-replay-saver's (.usf4replay) from any folder under
// it, those with time and fighters from the replay's header and no names.
// Any thread may ask and read: WantListing asks for a listing, which starts
// within two seconds of the one before, and LatestListing is the last one
// made (null before the first). A listing reads bounded files and reuses
// parsed summaries only when their complete contents are unchanged. All of
// that work stays on the worker. StopListing ends
// the thread and waits for a listing in progress; called once, at shutdown,
// and never under the loader lock.
void WantListing();
std::shared_ptr<const std::vector<ArchivedReplay>> LatestListing();
void StopListing();

// Every screen entry has a new revision. Completion exists even when the
// worker cannot allocate a detail. The immutable value is shared by all views.
// Each requester has its own request and completion, so the Replays screen
// and a playback's input lanes (Playback) never take each other's.
enum class DetailFor { Screen, Playback };
void WantDetail(const std::string& file, std::uint64_t revision, DetailFor requester = DetailFor::Screen);
replayinputs::DetailCompletion LatestDetail(DetailFor requester = DetailFor::Screen);

} } }
