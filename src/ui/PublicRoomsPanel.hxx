#pragma once
#include "ShellAction.hxx"
#include "IdentityPanel.hxx"
#include "MenuNavigation.hxx"
#include "ModerationGate.hxx"
#include "../netplay/PlayerReports.hxx"
#include "../netplay/PublicRoomFilterMatch.hxx"
#include "../netplay/PublicRooms.hxx"
#include "../netplay/QuickJoinFit.hxx"
#include "../netplay/TableSetup.hxx"
#include "../netplay/TournamentStatus.hxx"
#include "../common/RoomRules.hxx"
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace sf4e { namespace ui {
struct ShellView;
enum class Tone;

// The bridge's public rooms: the list to browse, and the one step from a
// create or a pressed room to joining it. A request for a ticket or a new room
// is answered with an admission, which the panel joins with at once. It needs
// the Ember ID and a service the player trusts, which the Ember ID panel
// selects, so it works from the service it is given. A room link names its own
// service and room: the panel asks that service for that room's ticket, like a
// pressed room, once the Ember ID has answered and the service is one the
// player trusts, and shows that service's list until the player leaves.
// The list is shown sorted (rooms that can be joined first, then those in the
// player's own area, then those next to it)
// and filtered by the player's saved filter (netplay::publicrooms::RoomFilter,
// which the caller holds and passes in), and refreshes itself while the screen
// is open and idle.
class PublicRoomsPanel {
public:
    using Submit = std::function<bool(ShellAction)>;
    // What the room being opened is: one joined from the list or a link, or one just created.
    enum class OpenKind { Join, Create };
    // What a room's card shows besides the room: nothing, its ticket being asked
    // for, or the room being opened (the pr-opening card).
    enum class CardPhase { Idle, Joining, Opening };
    // The list is asked for again this long after the last answer, and this long
    // after one that failed.
    static constexpr double AutoRefreshSeconds = 15, ErrorBackoffSeconds = 30;
    // The filters page, which Select on the list's Filters row opens: it is part of
    // browsing, so leaving the list for it asks for nothing again.
    static constexpr const char* FiltersScreen = "public-filters";
    // The notice above the rooms that ranked play needs a Discord account; Select opens Connect Discord.
    static constexpr const char* RankedNoticeRow = "pr-ranked";
    // The areas page, which Select on the filters page's Area row opens: each area a switch, and Near me.
    static constexpr const char* AreasScreen = "public-filter-areas";
    // The list, its filters pages, and the moderation gate's screens in front of its door.
    static bool Owns(const std::string& screen) {
        return screen == "public-rooms" || screen == FiltersScreen || screen == AreasScreen || ModerationGate::Owns(screen);
    }
    // What the filters pages say beside the filter: the player's own area (HomeArea), whether any listed room
    // names one (AreasListed), whether the player has a class for Quick join to look near, and whether the
    // filter can be changed.
    struct FilterContext {
        Area home = Area::None;
        bool areasListed = false;
        bool ownClass = false;
        bool enabled = false;
    };
    static FilterContext FilterContextOf(const ShellView& view);
    // The player Quick join looks for: FilterHome and their class (netplay::publicrooms::SeekerBand) by
    // their own standing on the listed service once it has loaded (rankings::Status::OwnStanding), none
    // before then or when the player asked for any class (PlayerPreferences::quickJoinAnyClass, `anyClass`).
    static netplay::publicrooms::Seeker SeekerOf(const ShellView& view, bool anyClass);
    // The filters page's rows: the four values that Left and Right step, Quick join's choice of
    // class (`anyClass`, which is no part of the filter), then Clear filters.
    static std::vector<MenuEntry> FilterRows(const netplay::publicrooms::RoomFilter& filter, bool anyClass, const FilterContext& context);
    // The areas page's rows: Near me, each area as a switch in the table's order, then Show every area.
    // The arguments are FilterRows'.
    static std::vector<MenuEntry> AreaRows(const netplay::publicrooms::RoomFilter& filter, const FilterContext& context);
    // A refused request or a failed refresh, by its stable code, in words.
    static std::string FailureText(const std::string& code);
    // The player's own area (Settings, a pick or Automatic from Windows, also while it is
    // hidden from others), whose rooms and its neighbours' are near; None while neither is set.
    static Area HomeArea(const ShellView& view);
    // Whether any listed room names an area. A service that does not list areas, or rooms whose
    // creators all hid theirs, leave Near me nothing to tell apart.
    static bool AreasListed(const ShellView& view);
    // The area the filter's Near me works from: HomeArea while some listed room names an area,
    // else None, where Near me is not offered and lists every room.
    static Area FilterHome(const ShellView& view);
    // The lowest and highest class of a listed room's members, as its card and detail show them: none
    // while the player turned class emblems off (PlayerPreferences::classEmblems) or no member has one.
    static std::optional<netplay::publicrooms::ClassSpan> ShownClasses(const ShellView& view, const netplay::publicrooms::Room& room);
    // How long ago a list was heard from its service, `seconds` ago.
    static std::string UpdatedText(double seconds);
    // The setup card's line: the step while the setup runs, why it stopped once
    // it failed, empty otherwise. The row's value and the painted card both use it.
    static std::string SetupLine(const PublicSetupView& setup);
    // Every frame, before the rows: asks for the list on entering the screen
    // and now and then while it stays, sends what is waiting, and joins with an
    // admission that arrives. `bridge` is the usable service, empty without
    // one; `identityPending` says the Ember ID is still being asked about.
    void Update(const ShellView& view, const std::string& screen, const std::string& bridge, bool identityPending,
                const Submit& submit, double now);
    // A room link opened from the browser, or pasted. `direct`: the player was
    // free when it arrived, so it asks for the room by itself once on this
    // screen; otherwise it waits as a row until the player chooses it.
    void OpenLink(const std::string& bridge, const std::string& room, bool direct);
    // `bridge` and `identityPending` as for Update; `setup` is where the Ember ID
    // panel's one-press setup stands, which the setup card shows; `listWidth` is
    // the width of the list in pixels, which decides how tall a room's card is;
    // `filter` is which rooms are listed. `unranked`: this player's public games would not count for rank and points,
    // which count only between two Ember IDs each with a Discord account linked (IdentityPanel::Discord says None);
    // it puts the notice that ranked play needs Discord above the rooms, where Select opens Connect Discord.
    std::vector<MenuEntry> Rows(const ShellView& view, const std::string& bridge, bool identityPending, const PublicSetupView& setup,
                                float listWidth, const netplay::publicrooms::RoomFilter& filter, bool unranked = false) const;
    // True when the row was the panel's own.
    bool Activate(const MenuAction& action, MenuNavigation& navigation);
    // Left or Right on one of the filter rows changes `filter` (the Area row steps All and Near me;
    // a switch row, on the areas page too, takes Right as on, Left as off); true when the action was a filter row's. Clear
    // filters, on the page or as the empty list's card, resets it too and is also
    // reported as the panel's own (the filter alone: it leaves `anyClass`, Quick join's choice, as it is,
    // which the Quick join row changes). `home` is FilterHome.
    static bool ChangeFilter(const MenuAction& action, Area home, netplay::publicrooms::RoomFilter& filter, bool& anyClass);
    // The Options button or key (Y, T) asks for the list again; true when it was the panel's own.
    bool Shortcut(const MenuAction& action, const ShellView& view);
    // The screen shows a list that Options can refresh.
    bool Refreshable(const ShellView& view) const;
    // The room Quick join would ask for: the one that fits `seeker` best (PickQuickJoin) among the rooms of
    // singles with a free seat (QuickJoinCandidate) that were not refused this visit and `filter` lists. None
    // when no room fits.
    std::optional<netplay::publicrooms::QuickJoinPick> QuickPick(const ShellView& view, const netplay::publicrooms::Seeker& seeker,
        const netplay::publicrooms::RoomFilter& filter) const;
    // Asks for a room's ticket, as pressing its row does, and says while it waits when Quick join's
    // pick is not near the player's class (`pick.widened`); false while a request is waiting.
    bool Join(const netplay::publicrooms::QuickJoinPick& pick);
    // Gives up waiting for the ticket or room in flight: its answer joins nothing.
    void Abandon();
    // Opens a public room: the new room's admission is joined when it arrives.
    // The service opens it with `charter`'s delay policy; `rules` go with the
    // new room's join, for the runtime to set on its tables, and so does the
    // rest of `charter`: its type, its seat rules and how many tables it plays
    // at (netplay::CreatedRules).
    void Create(const std::string& name, int capacity, const netplay::TableSetup& tables, const room::Charter& charter);
    // A create or ticket request is waiting to be sent or answered, or for the
    // moderation gate to let it go again.
    bool Busy() const { return pending_.has_value() || gate_.Active(); }
    // What a pending request or refresh says on `screen`, and the list's own
    // state once nothing else has anything to say: `status` is what other
    // reports left, and only an empty one takes the list's text.
    bool Status(const ShellView& view, const std::string& screen, std::string& status, Tone& tone, double now,
                const netplay::publicrooms::RoomFilter& filter) const;
    // What the panel has to say, once, wherever the player is.
    bool TakeSaid(std::string& text);
    // The screen the moderation gate opens, once.
    bool TakeScreen(std::string& screen) { return gate_.TakeScreen(screen); }
    const ModerationGate& Gate() const { return gate_; }
    // The shell is hidden: an admission that arrives meanwhile must not join
    // later, so the request in flight is abandoned. A room link nobody has
    // followed yet is kept: it is the player's, until followed or replaced.
    // The room the player is in or opening is kept too.
    void Conceal();
    // A link that goes on by itself is waiting to be asked for.
    bool FollowingLink() const { return link_ && link_->direct; }
    // That link waits for the player's choice instead: they are busy now.
    void HoldLink() { if (link_) link_->direct = false; }
    // The public room this PC is opening or in, from the admission it joined
    // with until the room ends; empty kind when it is not in one.
    std::optional<OpenKind> OpeningKind() const { return current_ ? std::optional<OpenKind>(current_->kind) : std::nullopt; }
    // That room's page link, for sharing; empty when there is none.
    std::string RoomLink() const;
    // That room as a report names it, while its bridge takes reports; none otherwise.
    std::optional<netplay::reports::Room> ReportRoom() const;
    // The room being opened or in, as its card shows it; null when there is none.
    const netplay::publicrooms::Room* CurrentRoom() const { return current_ ? &current_->room : nullptr; }
    // The phase of the card for row `id`: Opening for pr-opening, Joining for the
    // room whose ticket is pending, Idle for any other.
    CardPhase PhaseOf(const std::string& id) const;
    // How long `room` has been open as of `now` (the interface clock), from the
    // bridge's own times; negative when it sent none.
    double OpenSeconds(const ShellView& view, const netplay::publicrooms::Room& room, double now) const;
    // The shell opened some other room itself: whatever this panel joined is not it.
    void ForgetCurrent() { current_.reset(); }
private:
    // The one create or ticket request the panel will act on. It is identified
    // by Command::request, which the panel picks when it sends it; the runtime
    // answers under that identity and a newer request supersedes an older one.
    // The panel joins only an answer to the request it holds, so dropping it
    // (hiding the shell, leaving the screen) abandons whatever was in flight.
    struct Pending {
        netplay::tournament::Command command;
        bool sent = false;
        double sentAt = 0;
        // A create's chosen tables, and the room it is created as.
        std::optional<netplay::TableSetup> createdRules;
        room::Charter createdCharter;
        // Quick join's ticket for a room not near the player's class (QuickJoinPick::widened):
        // the wait says why that room.
        bool widened = false;
    };
    // The room joined with an admission, kept while it is being opened and while
    // the player is in it. `seen`: the session has left Idle for it. `reports`:
    // its bridge takes players' reports (Admission::reports).
    struct Current {
        std::string bridge, roomId;
        OpenKind kind = OpenKind::Join;
        netplay::publicrooms::Room room;
        bool seen = false, reports = false;
        double at = 0;
    };
    void Begin(netplay::tournament::Command command);
    void AskForLink(const ShellView& view, bool identityPending);
    void Joined(const ShellView& view, const Submit& submit, const Pending& done, double now);
    void Say(std::string text) { said_ = std::move(text); }
    // Asks for the list again for the player: Updating... shows while it is in flight.
    void Refresh() { wantList_ = true; manualRefresh_ = true; said_.clear(); }

    std::string bridge_, lastScreen_, said_, listError_;
    // The service the last finished refresh listed; the list on screen is for it only when it is the current one.
    std::string loadedFor_;
    // The service a trusted room link named, in place of the selected one on
    // these screens until the player leaves them.
    std::string service_;
    struct Link {
        std::string bridge, room;
        bool direct = false;
    };
    std::optional<Link> link_;
    bool wantList_ = false;
    std::optional<Pending> pending_;
    // A create or ticket refused at moderation's door, held while the gate takes
    // the player through it, and asked for again once it lets them.
    std::optional<Pending> held_;
    ModerationGate gate_;
    // The newest identity given to a request; it only grows.
    std::uint64_t lastRequest_ = 0;
    // Rooms that refused this PC while it was on the screen (full, locked, banned):
    // Quick join skips them until the player leaves.
    std::set<std::string> refused_;
    // The refresh count last seen, and the interface time of the list that advanced
    // it without error; the next refresh the panel asks for by itself is due at nextAuto_.
    std::uint64_t listedSeen_ = 0;
    double listedAt_ = 0, nextAuto_ = 0;
    // The service was usable on the last frame the screen was open: the list is asked for as soon as it becomes so.
    bool hadService_ = false;
    // The player asked for the refresh in flight (not the panel by itself).
    bool manualRefresh_ = false;
    std::optional<Current> current_;
};
} }
