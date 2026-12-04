#pragma once
// The room's call over a game's own Training battle, in Ember's v2 look, for
// a game whose Training host follows the battle with training::CallFollower
// (SF4 draws its own in TrainingMeter.cxx): while a member waits in Training
// from a room, one muted line under the game's HUD saying where they stand
// there (TrainingInRoom.hxx), and while the call's count runs a band across
// the middle of the screen: "YOUR MATCH IS READY", who sat down and their pick
// as the room's lineup names it, and go now's prompt. Nothing here sends
// anything. Render thread, inside ImGui's frame; the foreground draw list.
#include "TrainingInRoom.hxx"
#include "../netplay/InputAssignment.hxx"
#include "../training/CallFollower.hxx"

namespace sf4e { namespace ui {

// Where the game's own battle HUD leaves room, as shares of the screen's
// height: the line under its life bars and timer, the band across the middle
// above the fighters' heads.
struct TrainingCallPlace { float roomLineTop = .23f, bandTop = .40f; };

// One frame of it: the joined room (null without one), the room's call, the
// battle as the host follows it, the room chat's unread count, whether
// Ember's shell is shown, whether the game's window has the focus, and the
// device go now's prompt is for (the runtime's input device).
struct TrainingCallFrame {
    const room::Snapshot* room = nullptr;
    input::CallIdentity call;
    training::CallFollower::View battle;
    unsigned unread = 0;
    bool shellShown = false, focused = false;
    input::Device device;
};

// What the call shows over the battle now: where the member stands in their
// room while a room's Training battle runs (empty otherwise; it is also when
// F10 and the lab's Back to room are the way back), and whether this battle
// is called (the call stands for it and its count runs).
struct TrainingCallHud { TrainingRoomStatus room; bool called = false; };
TrainingCallHud DescribeTrainingCall(const TrainingCallFrame& frame);

// The line while nothing is over the battle and it is not called, or the
// band while it is, over Ember's shell and the game's pause menu too (go now
// offered only with nothing over the battle: on the focused window's prompt
// device, or on an Xbox pad behind another window, as only the pad's View
// reaches the game there).
void DrawTrainingCall(const TrainingCallFrame& frame, const TrainingCallHud& hud, const TrainingCallPlace& place = {});

} }
