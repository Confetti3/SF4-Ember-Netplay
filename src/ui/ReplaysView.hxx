#pragma once
#include "../common/ReplayInputDetails.hxx"
#include "../common/ReplayInputLane.hxx"
#include "../common/ReplayExport.hxx"
#include "../common/ReplayRequest.hxx"
#include "../common/ReplayTransport.hxx"
#include "../platform/ReplayFiles.hxx"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sf4e { namespace ui {
// Replays, as the runtime publishes them (RuntimeSnapshot::Replays) and the
// shell reads them (ShellView::replays). ready: an archived one can go into
// the game's replay list now (the native main menu, the game's table seen,
// the match list's 30 slots in place). notice: the outcome of the last
// request. logOpens and returns: sf4e__ReplayStore's counts, for Ember's
// menu to get out of the way and to come back on. link: the file a replay
// link asked for, until the player answers.
// archive: the last listing of the archive, or null (platform::replays::WantListing).
struct ReplaysView {
	bool ready = false;
	std::string notice;
	bool noticeError = false;
	std::uint64_t logOpens = 0, returns = 0;
	bool playlist = false;
	std::uint64_t watchEnded = 0, rejected = 0;
	replay::WatchOutcome watchOutcome = replay::WatchOutcome::Finished;
	std::string link;
	// The caption of the export that is recording, to draw over the game.
	replay::Caption caption;
	bool captionShown = false;
	// A replay is playing with the frame meter shown: asked for
	// with it, or turned on (F5) during the playback.
	bool meterShown = false;
	// The replay controls (sf4e__ReplayPlayback.hxx) as this tick
	// left them, and the lanes of the replay Ember plays, or null.
	replaytransport::View playback;
	std::shared_ptr<const replaylane::Lanes> lanes;
	// The running export: how far it has got, and the frames of its replay
	// played so far out of all of them, 0 until known (sf4e__ReplayStore.hxx: Status).
	replay::ExportStage exportStage = replay::ExportStage::None;
	std::uint32_t exportFrames = 0, exportTotal = 0;
	// The last export to end and whether it saved its video (sf4e__ReplayStore.hxx: Status).
	std::uint64_t exportEnded = 0;
	bool exportSaved = false;
	std::shared_ptr<const std::vector<platform::replays::ArchivedReplay>> archive;
	// Completion of the last requested entry (platform::replays::WantDetail).
	replayinputs::DetailCompletion detail;
	// The last set pack saved or imported: what to say, whether it failed,
	// and how many have been said, so a new one can be told from the last.
	std::string setNotice;
	bool setNoticeError = false;
	std::uint64_t setNotices = 0;
	// The replay files waiting to import (sf4e__NetplayRuntime: ReplayImports),
	// and how many batches of them have begun.
	std::size_t importWaiting = 0;
	std::uint64_t importBatches = 0;
	// How many have ended, and what the last came to. A batch that begins and ends between two
	// snapshots shows both counts moved, so the answer is the batch's own, not a shared notice's.
	std::uint64_t importFinished = 0;
	std::string importNotice;
	bool importNoticeError = false;
};
} }
