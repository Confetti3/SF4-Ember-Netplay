#include "ApplicationShell.hxx"
#include "ButtonLayoutProfiles.hxx"
#include <ctime>

namespace sf4e { namespace ui {
using namespace gamepads;
namespace {
bool Served(const PadView& pad) { return pad.state == RowState::Recognised || pad.state == RowState::Steam; }
// A layout is a setting a room leaves open (ShellView::CanEditRoomSettings), edited at the
// main menu only, with the controller layer serving the pad. The runtime takes
// a room's layouts on the same rule (CanEditButtonLayoutNow). The lock is why
// it cannot be edited now, as the rows say it; none while it can.
std::optional<const char*> LayoutLock(const ShellView& view) {
    if (netplay::Fighting(view.session.match)) return "button_layout.refused_game";
    if (!view.atMainMenu) return "button_layout.refused_menu";
    if (view.padLayer == Layer::GameReads) return "player.button_layout_game_reads";
    if (view.padLayer == Layer::Failed) return "player.button_layout_failed";
    if (!view.CanEditRoomSettings()) return "settings.leave_room_to_edit";
    return {};
}
bool CanEditLayout(const ShellView& view) { return !LayoutLock(view); }
std::string LayoutRefused(const ShellView& view) {
    const auto lock = LayoutLock(view);
    return lock ? std::string(loc::T(*lock)) : std::string();
}
std::vector<Identity> ConnectedLayoutPads(const ShellView& view) {
    std::vector<Identity> connected;
    for (const auto& pad : view.pads) if (pad.state != RowState::Absent) connected.push_back(pad.identity);
    return connected;
}
// The pad's own menu buttons (input::MenuButtons) select and go back here.
unsigned TargetInput(const PadView& pad) {
    unsigned result = 0;
    const std::pair<const char*, unsigned> buttons[] = {{"up", MenuInput::Up}, {"down", MenuInput::Down},
        {"left", MenuInput::Left}, {"right", MenuInput::Right}, {pad.menuButtons.confirmGlyph, MenuInput::Select}, {pad.menuButtons.backGlyph, MenuInput::Back}};
    for (const auto& button : buttons)
        if (std::find(pad.held.begin(), pad.held.end(), button.first) != pad.held.end()) result |= button.second;
    return result;
}
}
void ApplicationShell::SyncLayoutPaths(const ShellView& view) {
    if (view.padLayer != Layer::Active) return;
    const auto connected = ConnectedLayoutPads(view);
    for (const auto& pad : connected) {
        const auto match = FindLayout(preferences_.buttonLayouts, pad, connected);
        if (match.byGuid) preferences_.buttonLayouts[*match.index].identity.path = pad.path;
    }
}
void ApplicationShell::SetGameplayLayoutPrompts(const ShellView& view) {
    ButtonLayout table = DefaultLayout;
    for (const auto& pad : view.pads) if (pad.gameplay) {
        table = pad.table;
        if (preferencesDirty_) {
            const auto match = FindLayout(preferences_.buttonLayouts, pad.identity, ConnectedLayoutPads(view));
            if (match.index) table = preferences_.buttonLayouts[*match.index].buttons;
        }
    }
    SetMenuPromptBrand(ResolvePrompts(preferences_.buttonPrompts, view.inputDevice.type, view.gameplayBrand), NamesOf(table));
}
void ApplicationShell::CancelLayoutCapture(const ShellView& view, const Submit& submit) {
    if (!layoutCapture_.Active() || !layoutPad_) return;
    layoutCapture_.Read(clock_.Now(), {}, layoutPad_->has, LayoutCancel::State);
    LayoutLog(view, submit, fmt::format("layout capture for id {} {} cancelled (state)", layoutPad_->id,
        layoutCaptureFunction_ ? "assign " + LayoutCaptureRow(layoutCaptureFunction_) : std::string("pick")));
    layoutNeutral_ = true; menu_.navigation.Rearm();
}
void ApplicationShell::OpenButtonLayout(const PadView& pad) {
    layoutPad_ = pad; layoutChanged_ = false; layoutAbsent_ = pad.state == RowState::Absent;
    layoutCapture_ = {}; layoutCaptureFunction_.reset(); layoutNeutral_ = true;
    menu_.navigation.Push("button-layout");
    menu_.navigation.Focus("test", ButtonLayoutRows(pad, preferences_.layoutProfiles, true, {}));
}
bool ApplicationShell::ControllerActivate(const MenuAction& action, const ShellView& view, const Submit& submit) {
    const auto& screen = menu_.navigation.Screen();
    // Button layout opens the gameplay pad's layout from wherever its row is (Settings, Controls, Buttons).
    if (action.id == "controls") {
        const auto pad = std::find_if(view.pads.begin(), view.pads.end(), [](const PadView& pad) { return pad.gameplay; });
        if (pad != view.pads.end() && view.atMainMenu && !netplay::Fighting(view.session.match) && view.padLayer == Layer::Active && view.inputDevice.type != input::PadKeyboard) OpenButtonLayout(*pad);
        return true;
    }
    if (screen != "controllers" || action.id.compare(0, 4, "pad-") != 0) return false;
    const auto request = ControllerAction(action, view.pads);
    if (!request) return true;
    const auto pad = std::find_if(view.pads.begin(), view.pads.end(), [&](const PadView& pad) { return pad.id == request->id; });
    if (pad == view.pads.end()) return true;
    if (request->kind == ControllerRequest::Kind::OpenLayout) { if (view.atMainMenu && !netplay::Fighting(view.session.match)) OpenButtonLayout(*pad); }
    else if (request->kind == ControllerRequest::Kind::Setup) BeginPadSetup(*pad, view, submit);
    else {
        if (!submit(commands::Pad{view.session.generation, *request})) error_ = loc::T("error.queue_failed");
    }
    return true;
}
bool ApplicationShell::SavePreferences(const ShellView& view, const Submit& submit) {
    if (view.canEditPreferences) return Send(commands::SavePreferences{view.session.generation, PreferencesToSend()}, submit);
    return submit(commands::RoomSettings{view.session.generation, preferences_});
}
void ApplicationShell::LayoutLog(const ShellView& view, const Submit& submit, std::string text) {
    commands::Pad action; action.generation = view.session.generation;
    action.padAction.kind = ControllerRequest::Kind::LayoutLog; action.padAction.log = std::move(text);
    submit(std::move(action));
}
bool ApplicationShell::ChangeLayout(const PadView& pad, const std::optional<LayoutProfile>& layout,
    const ShellView& view, const Submit& submit, const std::string& log) {
    if (!CanEditLayout(view) || !Served(pad)) return false;
    const auto sent = layout.value_or(LayoutProfile{});
    commands::Pad action; action.generation = view.session.generation;
    action.padAction.kind = layout ? ControllerRequest::Kind::Layout : ControllerRequest::Kind::RemoveLayout;
    action.padAction.id = pad.id; action.padAction.buttons = sent.buttons; action.padAction.bound = sent.bound;
    action.padAction.extras = sent.extras; action.padAction.system = sent.system; action.padAction.log = log;
    if (!submit(std::move(action))) { error_ = loc::T("error.queue_failed"); return false; }
    if (layout) UpsertLayout(preferences_.buttonLayouts, {*layout, pad.identity, static_cast<std::int64_t>(std::time(nullptr))});
    else RemoveLayout(preferences_.buttonLayouts, pad.identity);
    preferencesDirty_ = true; saveAt_ = clock_.Now() + .45; error_.clear();
    layoutChanged_ = layout.has_value();
    return true;
}
void ApplicationShell::ChangeBoundButton(const PadView& pad, BoundAction action, unsigned button, const ShellView& view, const Submit& submit) {
    const auto& row = BoundActionRows[action];
    layoutFlash_ = row.id; layoutFlashUntil_ = clock_.Now() + .6;
    // Actions of one group never share a button: the one another acts on now is refused.
    if (const auto taker = BoundActionTaking(pad, action, LayoutButtonMask(static_cast<int>(button), pad.has))) {
        LayoutLog(view, submit, fmt::format("layout for id {}: {} = {} refused (taken by {})", pad.id, row.id, LayoutGlyphs[button], BoundActionRows[*taker].id));
        notice_ = loc::Tf("button_layout.menu_taken", pad.buttonNames[button], loc::T(BoundActionRows[*taker].label));
        noticeTone_ = Tone::Error; noticeUntil_ = clock_.Now() + 4; layoutFlash_.clear();
        return;
    }
    auto layout = CurrentLayout(pad);
    layout.bound[action] = static_cast<int>(button);
    if (layout.bound != pad.bound && ChangeLayout(pad, layout, view, submit,
        fmt::format("layout for id {}: {} = {}", pad.id, row.id, LayoutGlyphs[button]))) {
        notice_ = loc::Tf("button_layout.assigned", loc::T(row.label), pad.buttonNames[button]); noticeTone_ = Tone::Success; noticeUntil_ = clock_.Now() + 4;
    }
}
bool ApplicationShell::ChangeViewFight(const PadView& pad, const std::optional<std::uint32_t>& mask, const std::string& row, const ShellView& view, const Submit& submit) {
    layoutFlash_ = row; layoutFlashUntil_ = clock_.Now() + .6;
    auto layout = CurrentLayout(pad); layout.system[ViewButton] = mask;
    if (layout.system == pad.system || !ChangeLayout(pad, layout, view, submit,
        fmt::format("layout for id {}: View = {}", pad.id, mask ? FightName(*mask) : std::string("game")))) return false;
    const auto name = CopyTargetName(pad, CopiesView);
    notice_ = mask ? loc::Tf("button_layout.assigned", AttackLongName(*mask), name) : loc::Tf("button_layout.view_given_back", name);
    noticeTone_ = mask ? Tone::Success : Tone::Neutral; noticeUntil_ = clock_.Now() + 4;
    return true;
}
void ApplicationShell::ChangeExtraCopy(const PadView& pad, unsigned extra, const std::string& choice, const ShellView& view, const Submit& submit) {
    auto layout = CurrentLayout(pad); layout.extras[extra] = -1;
    for (int target = 0; target < CopyTargetCount; ++target) if (choice == CopyTargetGlyph(target)) layout.extras[extra] = target;
    if (layout.extras == pad.extras) return;
    const auto copy = CopiedButton(layout.extras, extra, pad.has);
    if (!ChangeLayout(pad, layout, view, submit, fmt::format("layout for id {}: {} copies {}", pad.id, ExtraIds[extra], copy ? CopyTargetGlyph(static_cast<int>(*copy)) : "nothing"))) return;
    const auto name = ExtraButtonName(pad, extra);
    notice_ = copy ? loc::Tf("button_layout.extra_set", name, CopyTargetName(pad, static_cast<int>(*copy))) : loc::Tf("button_layout.extra_off", name);
    noticeTone_ = Tone::Success; noticeUntil_ = clock_.Now() + 4;
}
void ApplicationShell::WriteProfile(unsigned slot, const std::optional<LayoutProfile>& profile) {
    preferences_.layoutProfiles[slot] = profile;
    preferencesDirty_ = true; saveAt_ = clock_.Now() + .45; error_.clear();
}
bool ApplicationShell::SaveProfile(unsigned slot, const PadView& pad) {
    if (const auto held = LayoutInUse(pad, preferences_.layoutProfiles).slot) {
        notice_ = loc::Tf("button_layout.save_profile_saved", ProfileName(*held)); noticeTone_ = Tone::Neutral; noticeUntil_ = clock_.Now() + 4;
        return false;
    }
    const bool overwrite = preferences_.layoutProfiles[slot].has_value();
    WriteProfile(slot, CurrentLayout(pad));
    notice_ = loc::Tf(overwrite ? "button_layout.overwritten" : "button_layout.saved_as", ProfileName(slot)); noticeTone_ = Tone::Success; noticeUntil_ = clock_.Now() + 4;
    return true;
}
void ApplicationShell::AnswerProfileWrite(const ShellView& view) {
    // The question can outlive the gate (a match or a room starts while it is open): then it changes nothing.
    // layoutPad_ is the pad as Button layout drew it this frame, Absent once it is gone.
    if (!layoutPad_ || !CanEditLayout(view) || !Served(*layoutPad_)) return;
    const auto slot = dialogContext_.profileSlot;
    if (dialogContext_.profileWrite == DialogContext::ProfileWrite::Overwrite) { SaveProfile(slot, *layoutPad_); return; }
    WriteProfile(slot, {});
    notice_ = loc::Tf("button_layout.deleted", ProfileName(slot)); noticeTone_ = Tone::Neutral; noticeUntil_ = clock_.Now() + 4;
}
void ApplicationShell::LayoutListAction(const MenuAction& action, const PadView& pad, const ShellView& view, const Submit& submit) {
    auto& nav = menu_.navigation;
    const auto item = LayoutListItemOf(action.kind == MenuAction::Shortcut ? nav.Focus() : action.id);
    const auto& profiles = preferences_.layoutProfiles;
    const auto inUse = LayoutInUse(pad, profiles);
    const auto back = [&] { nav.Return(); nav.Focus("layout", ButtonLayoutRows(pad, profiles, true, {})); };
    if (action.kind == MenuAction::Activate && item.slot && !profiles[*item.slot]) {
        if (SaveProfile(*item.slot, pad)) back();
    } else if (action.kind == MenuAction::Activate && (item.preset || item.slot)) {
        const auto layout = LayoutShown(pad, profiles, item);
        const auto name = item.preset ? std::string(loc::T(item.preset->key)) : ProfileName(*item.slot);
        if (!ChangeLayout(pad, layout, view, submit, fmt::format("layout for id {} set to {} {}", pad.id, item.preset ? "preset" : "profile",
            item.preset ? item.preset->id : std::to_string(*item.slot + 1)))) return;
        // A layout is never refused for the buttons it needs: the pad plays without them and says so.
        const auto missing = MissingOnPad(pad, layout);
        notice_ = missing.empty() ? loc::Tf("button_layout.preset_applied", name) : loc::Tf("button_layout.applied_missing", JoinedParts(missing));
        noticeTone_ = Tone::Neutral; noticeUntil_ = clock_.Now() + 4; back();
    } else if (action.kind == MenuAction::Shortcut && item.slot && profiles[*item.slot] &&
        ((action.delta == MenuInput::Fighter && !inUse.slot) || action.delta == MenuInput::Options)) {
        const auto name = ProfileName(*item.slot); const bool overwrite = action.delta == MenuInput::Fighter;
        const auto held = LayoutSummary(pad, profiles[*item.slot]->buttons);
        dialogContext_.profileSlot = *item.slot;
        dialogContext_.profileWrite = overwrite ? DialogContext::ProfileWrite::Overwrite : DialogContext::ProfileWrite::Delete;
        const auto text = overwrite ? loc::Tf("button_layout.overwrite_text", name, LayoutSummary(pad, pad.table), held) :
            loc::Tf(inUse.slot == item.slot ? "button_layout.delete_in_use_text" : "button_layout.delete_text", name, held);
        menu_.ShowNotice(NoticeDialog{text, loc::Tf(overwrite ? "button_layout.overwrite_heading" : "button_layout.delete_heading", name),
            {{loc::T("button_layout.keep_it")}, {loc::T(overwrite ? "button_layout.overwrite" : "button_layout.delete"), NoticeResult::WriteProfile}}, 0, {}, {}, true});
    }
}
MenuAction ApplicationShell::DrawLayoutMenu(const char* title, const std::vector<MenuEntry>& rows, const GameMenu::Detail& detail, const ShellView& view, const Submit& submit) {
    const bool saving = preferencesDirty_ || saveQueued_ || view.settingsPending;
    const auto status = saveFailed_ ? loc::T("common.save_failed") : saving ? loc::T("common.saving") : loc::T("common.saved");
    const bool notice = !notice_.empty() && clock_.Now() < noticeUntil_;
    const auto message = !error_.empty() ? error_ : notice ? notice_ + "\n" + status : std::string(status);
    const auto action = menu_.Draw(title, rows, message.c_str(), detail, 1, {}, {}, false, 100,
        !error_.empty() || saveFailed_ ? Tone::Error : notice ? noticeTone_ : saving ? Tone::Pending : Tone::Neutral);
    AnswerDialog(view, submit);
    return action;
}
bool ApplicationShell::DrawLayoutList(const PadView& pad, const ShellView& view, const Submit& submit) {
    auto& nav = menu_.navigation;
    const auto& profiles = preferences_.layoutProfiles;
    const auto rows = LayoutListRows(pad, profiles);
    menu_.listCard = {}; menu_.listEnabled = true; menu_.ownsBack = true; menu_.customDetail = false;
    menu_.additionalInput = !layoutNeutral_ && !pad.gameplay ? TargetInput(pad) : 0;
    menu_.backHint.clear(); menu_.footerNote.clear(); menu_.typesText = false;
    // On a saved profile X overwrites it with the layout in use (unless a slot holds that already) and Y empties it.
    menu_.shortcutHints = {};
    const auto slot = LayoutListItemOf(nav.Focus()).slot;
    if (slot && profiles[*slot]) {
        std::vector<std::pair<unsigned, std::string>> keys;
        if (!LayoutInUse(pad, profiles).slot) keys.push_back({MenuInput::Fighter, loc::T("button_layout.overwrite")});
        keys.push_back({MenuInput::Options, loc::T("button_layout.delete")});
        menu_.shortcutHints = ShortcutHints(keys);
    }
    const auto action = DrawLayoutMenu(loc::T("button_layout.list_title"), rows, [&](const std::string& id) { DrawLayoutListDetail(pad, profiles, id); }, view, submit);
    if (action.kind == MenuAction::Back) { nav.Return(); nav.Focus("layout", ButtonLayoutRows(pad, profiles, true, {})); }
    else LayoutListAction(action, pad, view, submit);
    return true;
}
bool ApplicationShell::DrawButtonLayout(const ShellView& view, const Submit& submit) {
    auto& nav = menu_.navigation;
    if (nav.Screen() != "button-layout" && nav.Screen() != "button-layout-button" && nav.Screen() != "button-layout-list") {
        if (layoutPad_) {
            CancelLayoutCapture(view, submit);
            menu_.listEnabled = true; menu_.ownsBack = false; menu_.customDetail = false;
            menu_.additionalInput = 0; menu_.listCard = {};
            if (nav.Screen() != "pad-setup") layoutPad_.reset();
        }
        return false;
    }
    if (!layoutPad_) {
        const auto pad = std::find_if(view.pads.begin(), view.pads.end(), [](const PadView& pad) { return pad.gameplay; });
        if (pad == view.pads.end()) return false;
        layoutPad_ = *pad;
    }
    const auto found = std::find_if(view.pads.begin(), view.pads.end(), [&](const PadView& pad) { return Same(pad.identity, layoutPad_->identity); });
    auto pad = found == view.pads.end() ? *layoutPad_ : *found;
    if (found == view.pads.end()) { pad.state = RowState::Absent; pad.held.clear(); pad.picture = "controller_disconnected"; }
    const bool absent = pad.state == RowState::Absent;
    const bool editable = CanEditLayout(view) && Served(pad);
    const auto stored = FindLayout(preferences_.buttonLayouts, pad.identity, ConnectedLayoutPads(view));
    pad.layout = stored.index ? std::make_optional(preferences_.buttonLayouts[*stored.index].buttons) : std::nullopt;
    pad.bound = stored.index ? preferences_.buttonLayouts[*stored.index].bound : DefaultBoundButtons;
    pad.extras = stored.index ? preferences_.buttonLayouts[*stored.index].extras : NoExtraCopies;
    pad.system = stored.index ? preferences_.buttonLayouts[*stored.index].system : SystemFights{};
    if (pad.layout) pad.table = *pad.layout;
    pad.buttonNames = LayoutButtonNames(pad, preferences_.buttonPrompts);
    if (absent) pad.held.clear();
    const bool wasAbsent = layoutAbsent_; layoutAbsent_ = absent;
    if (absent && !wasAbsent) LayoutLog(view, submit, fmt::format("layout editor: '{}' id {} disconnected; editing paused", pad.name, pad.id));
    *layoutPad_ = pad;
    const auto& profiles = preferences_.layoutProfiles;
    if (nav.Screen() == "button-layout-button" && !editable) { nav.Return(); nav.Focus("edit-button", ButtonLayoutRows(pad, profiles, false, LayoutRefused(view))); }
    // The list only edits: when the gate shuts it closes, with any question it asked.
    if (nav.Screen() == "button-layout-list" && !editable) { menu_.CloseNotice(); nav.Return(); nav.Focus("layout", ButtonLayoutRows(pad, profiles, false, LayoutRefused(view))); }
    // Capture waits for every button up, unlike the menu's gate: a held one would be bound.
    if (layoutNeutral_ && pad.held.empty()) layoutNeutral_ = false;
    SetGameplayLayoutPrompts(view);
    if (nav.Screen() == "button-layout-list") return DrawLayoutList(pad, view, submit);
    bool editor = nav.Screen() == "button-layout-button";
    const bool capturing = layoutCapture_.Active();
    const auto boundCapture = BoundActionOfCapture(layoutCaptureFunction_);
    const std::optional<std::uint32_t> captureMask = layoutCaptureFunction_ && !boundCapture ? std::make_optional(LayoutFunctions[*layoutCaptureFunction_].mask) : std::nullopt;
    const auto captureRow = LayoutCaptureRow(layoutCaptureFunction_);
    const LayoutRowMarks marks{capturing ? captureRow : std::string(), clock_.Now() < layoutFlashUntil_ ? layoutFlash_ : std::string()};
    auto rows = editor ? ButtonEditorRows(pad, layoutButton_, editable) : ButtonLayoutRows(pad, profiles,
        editable || ((pad.state == RowState::GameRead || pad.state == RowState::Unmapped) && view.canEditPreferences), LayoutRefused(view), marks);
    if (wasAbsent != absent) nav.Focus(absent ? "layout-absent" : "test", rows);
    menu_.listCard = {};
    if (capturing) {
        const auto left = layoutCapture_.Left(clock_.Now());
        const auto card = boundCapture ? BoundCaptureCard(pad, *boundCapture, left) : LayoutCaptureCard(pad, captureMask, left);
        menu_.listCard = {[card](float width) { return CaptureCardHeight(card, width); }, [card] { DrawCaptureCard(card); }};
    }
    menu_.listEnabled = !capturing; menu_.ownsBack = true; menu_.customDetail = capturing;
    menu_.additionalInput = !capturing && !layoutNeutral_ && !pad.gameplay ? TargetInput(pad) : 0;
    // While a press is captured every pad button binds, so the bar offers
    // only a direction and Escape; each hint is Back (cancel) when clicked.
    menu_.shortcutHints = capturing ? std::vector<LegendHint>{{"dpad", loc::T("common.cancel"), MenuInput::Back}, {"Esc", loc::T("common.cancel"), MenuInput::Back}} : std::vector<LegendHint>{};
    if (capturing) SetMenuPromptBrand(ResolvePrompts(preferences_.buttonPrompts, input::PadXInput, pad.brand), NamesOf(pad.table));
    menu_.backHint = capturing ? loc::T("common.cancel") : "";
    menu_.footerNote.clear(); menu_.typesText = false;
    const auto action = DrawLayoutMenu(loc::T(editor ? "button_layout.button_title" : "button_layout.title"), rows, [&](const std::string&) {
        if (editor) DrawButtonEditorDetail(pad, preferences_.buttonPrompts, layoutButton_);
        else DrawButtonLayoutDetail(pad, preferences_.buttonPrompts, capturing);
    }, view, submit);
    if (capturing) {
        const auto cancel = !editable ? LayoutCancel::State : ImGui::IsKeyPressed(ImGuiKey_Escape, false) ? LayoutCancel::Escape : action.kind == MenuAction::Back ? LayoutCancel::Back : LayoutCancel::None;
        // An attack's capture also takes View (LayoutPress), which no other capture binds.
        const auto press = layoutCapture_.Read(clock_.Now(), pad.held, pad.has, cancel, captureMask.has_value());
        const auto captureName = layoutCaptureFunction_ ? "assign " + captureRow : std::string("pick");
        if (press.cancelled != LayoutCancel::None) {
            LayoutLog(view, submit, fmt::format("layout capture for id {} {} cancelled ({})", pad.id, captureName, CancelName(press.cancelled)));
            nav.Rearm(); layoutNeutral_ = true;
        } else if (press.button) {
            const auto button = *press.button;
            LayoutLog(view, submit, fmt::format("layout capture for id {} {} took {}", pad.id, captureName, CopyTargetGlyph(static_cast<int>(button))));
            layoutNeutral_ = true; nav.Rearm();
            if (button == static_cast<unsigned>(CopiesView)) ChangeViewFight(pad, *captureMask, captureRow, view, submit);
            else if (boundCapture) ChangeBoundButton(pad, *boundCapture, button, view, submit);
            else if (!captureMask) { layoutButton_ = button; nav.Push("button-layout-button"); nav.Focus("bit-lp", ButtonEditorRows(pad, button, true)); }
            else {
                layoutFlash_ = captureRow; layoutFlashUntil_ = clock_.Now() + .6;
                auto layout = CurrentLayout(pad); const auto assigned = Assign(layout.buttons, button, *captureMask, pad.has);
                if (assigned.changed && ChangeLayout(pad, layout, view, submit,
                    fmt::format("layout for id {}: {} = {} ({})", pad.id, LayoutGlyphs[button], FightName(*captureMask), nav.Focus()))) {
                    const auto name = AttackLongName(*captureMask);
                    if (assigned.swapped) {
                        const auto other = *assigned.swapped;
                        LayoutLog(view, submit, fmt::format("layout for id {}: {} = {} (swap)", pad.id, LayoutGlyphs[other], FightName(assigned.old)));
                        notice_ = assigned.old ? loc::Tf("button_layout.swapped", name, pad.buttonNames[button], pad.buttonNames[other], FightName(assigned.old)) :
                            loc::Tf("button_layout.swapped_nothing", name, pad.buttonNames[button], pad.buttonNames[other]);
                    } else notice_ = loc::Tf("button_layout.assigned", name, pad.buttonNames[button]);
                    noticeTone_ = Tone::Success; noticeUntil_ = clock_.Now() + 4;
                }
            }
        } else if (const auto extra = UncopiedExtraHeld(pad)) {
            // An extra button that copies nothing has no press to give; say how to give it one.
            notice_ = loc::Tf("button_layout.extra_uncopied", ExtraButtonName(pad, *extra)); noticeTone_ = Tone::Error; noticeUntil_ = clock_.Now() + 4;
        }
        return true;
    }
    if (action.kind == MenuAction::Back) {
        if (editor) { nav.Return(); nav.Focus("edit-button", ButtonLayoutRows(pad, profiles, editable, LayoutRefused(view))); }
        else {
            const auto missing = MissingAttacks(pad.table, pad.has);
            if (layoutChanged_ && !missing.empty()) {
                std::string names, shortNames;
                for (auto mask : missing) { if (!names.empty()) { names += ", "; shortNames += ", "; } names += AttackLongName(mask); shortNames += FightName(mask); }
                dialogContext_.generation = view.session.generation;
                dialogContext_.log = fmt::format("layout for id {} left with no button for {}", pad.id, shortNames);
                menu_.ShowNotice(NoticeDialog{loc::Tf("button_layout.missing_text", names), loc::T("button_layout.missing_heading"),
                    {{loc::T("button_layout.keep_editing")}, {loc::T("button_layout.leave"), NoticeResult::LeaveButtonLayout}}});
            } else nav.Return();
        }
    } else if (action.kind == MenuAction::Activate && action.id == "setup") BeginPadSetup(pad, view, submit);
    else if (editable && action.kind == MenuAction::Activate && (action.id.compare(0, 3, "fn-") == 0 || BoundActionOfRow(action.id) || action.id == "edit-button")) {
        layoutCaptureFunction_.reset();
        for (unsigned i = 0; i < LayoutFunctions.size(); ++i) if (action.id == std::string("fn-") + LayoutFunctions[i].id) layoutCaptureFunction_ = i;
        if (const auto bound = BoundActionOfRow(action.id)) layoutCaptureFunction_ = BoundActionCapture(*bound);
        layoutCapture_.Begin(clock_.Now(), pad.held);
    } else if (editable && action.kind == MenuAction::Activate && (action.id == "layout" || (action.id == "save-profile" && !FirstFreeProfile(profiles)))) {
        // The list opens on the layout in use, or with every slot used, on the first slot to overwrite.
        nav.Push("button-layout-list");
        nav.Focus(action.id == "save-profile" ? ProfileRowId(0) : LayoutInUseRowId(pad, profiles), LayoutListRows(pad, profiles));
    } else if (editable && action.kind == MenuAction::Activate && action.id == "save-profile") {
        SaveProfile(*FirstFreeProfile(profiles), pad);
    } else if (editable && action.kind == MenuAction::Chosen && ExtraOfRow(action.id)) {
        ChangeExtraCopy(pad, *ExtraOfRow(action.id), action.text, view, submit);
    } else if (editable && action.kind == MenuAction::Activate && action.id == "training-clear") {
        auto layout = CurrentLayout(pad); for (unsigned action = 0; action < BoundActionCount; ++action) if (TrainingClears(action)) layout.bound[action] = -1;
        if (ChangeLayout(pad, layout, view, submit, fmt::format("layout for id {}: Training buttons cleared", pad.id))) {
            nav.Focus("training-record", rows); notice_ = loc::T("button_layout.training_cleared"); noticeTone_ = Tone::Neutral; noticeUntil_ = clock_.Now() + 4;
        }
    } else if (editable && action.kind == MenuAction::Activate && action.id == "training-controls-off") {
        auto layout = CurrentLayout(pad); layout.bound[TrainingControlsButton] = -1;
        if (ChangeLayout(pad, layout, view, submit, fmt::format("layout for id {}: Training controls button off", pad.id))) {
            nav.Focus("training-controls", rows); notice_ = loc::T("button_layout.training_controls_is_off"); noticeTone_ = Tone::Neutral; noticeUntil_ = clock_.Now() + 4;
        }
    } else if (editable && action.kind == MenuAction::Activate && action.id == "training-controls-auto") {
        auto layout = CurrentLayout(pad); layout.bound[TrainingControlsButton] = BoundAuto;
        if (ChangeLayout(pad, layout, view, submit, fmt::format("layout for id {}: Training controls button automatic", pad.id))) {
            nav.Focus("training-controls", rows); notice_ = loc::T("button_layout.training_controls_is_auto"); noticeTone_ = Tone::Neutral; noticeUntil_ = clock_.Now() + 4;
        }
    } else if (editable && action.kind == MenuAction::Activate && action.id == "view-game") {
        if (ChangeViewFight(pad, {}, "view-fight", view, submit)) nav.Focus("view-fight", rows);
    } else if (editable && action.kind == MenuAction::Activate && action.id == "remove") {
        if (ChangeLayout(pad, {}, view, submit, fmt::format("layout for id {} removed", pad.id))) {
            nav.Focus("layout", rows); notice_ = loc::T("button_layout.removed"); noticeTone_ = Tone::Neutral; noticeUntil_ = clock_.Now() + 4;
        }
    } else if (editable && editor) {
        auto layout = CurrentLayout(pad); auto& buttons = layout.buttons;
        if (action.kind == MenuAction::Adjust) for (unsigned i = 0; i < 6; ++i) if (action.id == std::string("bit-") + LayoutFunctions[i].id)
            SetMask(buttons, layoutButton_, buttons[layoutButton_] ^ AttackMasks[i]);
        if (action.kind == MenuAction::Activate && action.id == "clear") { SetMask(buttons, layoutButton_, 0); nav.Focus("bit-lp", rows); }
        if (buttons != pad.table) ChangeLayout(pad, layout, view, submit,
            fmt::format("layout for id {}: {} = {} (by hand)", pad.id, LayoutGlyphs[layoutButton_], FightName(buttons[layoutButton_])));
    }
    return true;
}
} }
