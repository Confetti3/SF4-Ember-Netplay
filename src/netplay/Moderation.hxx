#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// What the interface sees of moderation (docs/design/MODERATION.md, "Client"):
// the player's standing on public rooms, read when a room refuses them for a
// moderator's case, the answer to the last moderation request the public
// rooms panel sent, and the answer to the last report of another player
// (PlayerReports.hxx). The bridge's types are ember_protocol::moderation and
// ember_protocol::moderation_people.
namespace sf4e { namespace netplay { namespace moderation {

// The code of conduct the conduct.* strings say: ember_protocol::moderation::CONDUCT_VERSION
// of the bridges this client was built with. A newer one is a newer client.
constexpr std::uint32_t ConductVersion = 1;
// The longest reason a case carries (MAX_REASON_BYTES).
constexpr std::size_t MaxReasonBytes = 512;

enum class Kind { Warning, Mute, Timeout, Ban };

// One case as the player it is about sees it.
struct Case {
	std::uint64_t id = 0;
	Kind kind = Kind::Warning;
	// The moderator's reason, in their words.
	std::string reason;
	// When it ends (Unix seconds); 0 when it never ends by itself.
	std::uint64_t until = 0;
};

// The player's cases in force, each absent when there is none: the ban or
// timeout keeping them out, the oldest warning not yet acknowledged, and the
// mute that ends last.
struct Standing {
	std::optional<Case> barred, warning, muted;
};

// The answer to a moderation request (Command::Op::ModerationStanding,
// ConductAccept or WarningAcknowledge): `request` is its identity
// (Command::request), `failure` the helper's code when it was refused, and
// `standing` what a standing read found.
struct Answer {
	std::uint64_t request = 0;
	std::string failure;
	Standing standing;
};

// Why a player reports another, as ember_protocol::moderation::ReasonCode
// lists it; reports::Reasons gives each its words.
enum class ReportReason : std::uint8_t { Hate, Harassment, Name, Spam, Cheating, Other };

// The answer to a report (Command::Op::PlayerReport): `request` is its
// identity, `failure` the helper's code when it was refused, empty when the
// bridge took it.
struct ReportAnswer {
	std::uint64_t request = 0;
	std::string failure;
};

} } }
