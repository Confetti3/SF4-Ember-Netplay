#include "../common/Localization.hxx"
#include "../common/ProductIdentity.hxx"
#include "../launcher/update/UpdaterArguments.hxx"
#include "../netplay/Awards.hxx"
#include "../ui/Theme.hxx"
#include "EmbeddedFonts.hxx"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <cstdlib>
#include <regex>

// ImGui's own copy, private to this test, to read the embedded fonts' cmaps.
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <imstb_truetype.h>

#include "test_support.hxx"

using sf4e::loc::Locale;

static std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file.good());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static std::set<unsigned> Placeholders(const std::string& value) {
    std::set<unsigned> result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '{' || i + 1 >= value.size() || value[i + 1] == '{') continue;
        std::size_t end = i + 1;
        unsigned index = 0;
        bool any = false;
        while (end < value.size() && value[end] >= '0' && value[end] <= '9') {
            any = true; index = index * 10 + unsigned(value[end++] - '0');
        }
        if (any && end < value.size() && (value[end] == '}' || value[end] == ':')) result.insert(index);
    }
    return result;
}

static std::vector<unsigned> Codepoints(const std::string& text) {
    std::vector<unsigned> result;
    for (std::size_t i = 0; i < text.size();) {
        unsigned char first = static_cast<unsigned char>(text[i++]);
        unsigned value = first; int remaining = 0;
        if ((first & 0xe0) == 0xc0) { value = first & 0x1f; remaining = 1; }
        else if ((first & 0xf0) == 0xe0) { value = first & 0x0f; remaining = 2; }
        else if ((first & 0xf8) == 0xf0) { value = first & 0x07; remaining = 3; }
        for (int n = 0; n < remaining; ++n) {
            CHECK(i < text.size()); const auto next = static_cast<unsigned char>(text[i++]);
            CHECK((next & 0xc0) == 0x80); value = (value << 6) | (next & 0x3f);
        }
        result.push_back(value);
    }
    return result;
}

static bool HasGlyph(const unsigned char* font, unsigned codepoint) {
    stbtt_fontinfo info;
    CHECK(stbtt_InitFont(&info, font, stbtt_GetFontOffsetForIndex(font, 0)));
    return stbtt_FindGlyphIndex(&info, static_cast<int>(codepoint)) != 0;
}

// Whether the atlas a locale builds can draw a codepoint, judged by the font
// bytes that ship: a codepoint in Inter's baked ranges that both Inter weights
// have, or one the embedded font for the locale's script has.
static bool Covered(Locale locale, unsigned codepoint) {
    namespace fonts = sf4e::ui::fonts;
    for (const ImWchar* range = sf4e::ui::UiGlyphRanges; range[0] && range[1]; range += 2)
        if (codepoint >= range[0] && codepoint <= range[1] &&
            HasGlyph(fonts::Body, codepoint) && HasGlyph(fonts::Heading, codepoint)) return true;
    for (const auto& font : fonts::ScriptFonts)
        if (font.script == sf4e::loc::ScriptOf(locale)) return HasGlyph(font.data, codepoint);
    return false;
}

int main(int argc, char** argv) {
    using namespace sf4e::loc;
    {
        // Merged CJK glyphs are sized by the fonts' line spans, so both must
        // parse from the bytes that ship and sit in the range the cap expects.
        namespace ui = sf4e::ui;
        const float inter = ui::FontLineSpanEm(ui::fonts::Body, sizeof(ui::fonts::Body));
        CHECK(inter > 1.f && inter < 1.5f);
        CHECK(ui::FontLineSpanEm(ui::fonts::Heading, sizeof(ui::fonts::Heading)) > 1.f);
        for (const auto& font : ui::fonts::ScriptFonts) {
            const float span = ui::FontLineSpanEm(font.data, font.bytes);
            CHECK(span > 0.f);
            const float ratio = span / inter;
            CHECK(ratio >= 1.15f && ratio <= 1.25f);
        }
        // Unreadable data reads as 0, and a truncated table never reads past the end.
        CHECK(ui::FontLineSpanEm(nullptr, 0) == 0.f);
        CHECK(ui::FontLineSpanEm(ui::fonts::Body, 8) == 0.f);
        CHECK(ui::FontLineSpanEm(ui::fonts::Body, 200) == 0.f);
        const unsigned char garbage[16] = {1, 2, 3};
        CHECK(ui::FontLineSpanEm(garbage, sizeof(garbage)) == 0.f);
    }
    CHECK(ResolveLocale("en", "", {"pt-BR"}) == Locale::En);
    CHECK(ResolveLocale("pt-BR", "JPN", {"en-US"}) == Locale::PtBR);
    CHECK(ResolveLocale("es-419", "", {}) == Locale::Es419);
    CHECK(ResolveLocale("auto", "", {"xx-XX", "es-MX", "en-US"}) == Locale::Es419);
    CHECK(ResolveLocale("auto", "", {"PT_br"}) == Locale::PtBR);
    CHECK(ResolveLocale("auto", "", {"EN-us"}) == Locale::En);
    CHECK(ResolveLocale("invalid", "", {"xx-XX", "pt-PT"}) == Locale::PtBR);
    CHECK(ResolveLocale("auto", "", {}) == Locale::En);
    // The game's language leads, except ENG, which the game also uses for
    // every language it lacks.
    CHECK(ResolveLocale("auto", "BRA", {"en-US"}) == Locale::PtBR);
    CHECK(ResolveLocale("auto", "ENG", {"pt-BR"}) == Locale::PtBR);
    CHECK(ResolveLocale("auto", "XYZ", {"pt-BR"}) == Locale::PtBR);
    // One Spanish in the game: Latin American Windows keeps es-419.
    CHECK(ResolveLocale("auto", "SPA", {"es-MX"}) == Locale::Es419);
    CHECK(ResolveLocale("auto", "SPA", {"en-US", "es-419"}) == Locale::Es419);
    // Spanish regions: the primary subtag alone is not enough.
    CHECK(ResolveLocale("auto", "", {"es-US"}) == Locale::Es419);
    CHECK(ResolveLocale("auto", "", {"esx-MX"}) == Locale::En);
    CHECK(ResolveLocale("auto", "", {"e"}) == Locale::En);
    CHECK(ResolveLocale("auto", "", {"es-ES"}) == Locale::EsES);
    CHECK(ResolveLocale("auto", "", {"es"}) == Locale::EsES);
    CHECK(ResolveLocale("auto", "", {"es-GQ"}) == Locale::EsES);
    CHECK(ResolveLocale("auto", "SPA", {"en-US"}) == Locale::EsES);
    CHECK(ResolveLocale("auto", "SPA", {}) == Locale::EsES);
    // Every USF4 language but English selects its catalog.
    const std::pair<const char*, Locale> games[] = {{"JPN", Locale::Ja}, {"FRA", Locale::Fr}, {"ITA", Locale::It},
        {"GER", Locale::De}, {"SPA", Locale::EsES}, {"KOR", Locale::Ko}, {"RUS", Locale::Ru}, {"POL", Locale::Pl},
        {"DUT", Locale::Nl}, {"CHI", Locale::ZhHans}, {"CZE", Locale::Cs}, {"BRA", Locale::PtBR}};
    for (const auto& game : games) CHECK(ResolveLocale("auto", game.first, {"en-US"}) == game.second);
    // The game's single Chinese is Simplified; it serves every Chinese Windows.
    CHECK(ResolveLocale("auto", "", {"zh-TW"}) == Locale::ZhHans);
    CHECK(ResolveLocale("auto", "", {"zh-Hant-HK"}) == Locale::ZhHans);
    CHECK(ResolveLocale("auto", "", {"zh-CN"}) == Locale::ZhHans);
    CHECK(ResolveLocale("auto", "", {"ja-JP"}) == Locale::Ja);
    CHECK(ResolveLocale("auto", "", {"fr-CA"}) == Locale::Fr);
    CHECK(ResolveLocale("auto", "", {"nl-BE"}) == Locale::Nl);
    CHECK(ResolveLocale("auto", "", {"xx-XX", "de-AT", "ru-RU"}) == Locale::De);
    CHECK(ScriptOf(Locale::Ru) == sf4e::loc::Script::Cyrillic && ScriptOf(Locale::Ko) == sf4e::loc::Script::Korean);
    for (int i = 0; i < static_cast<int>(Locale::Count); ++i) {
        const auto locale = static_cast<Locale>(i);
        CHECK(ResolveLocale(Tag(locale), "", {}) == locale);
        CHECK(ResolveLocale("auto", "", {Tag(locale)}) == locale);
    }
    CHECK(ValidPreference("auto") && ValidPreference("en") && ValidPreference("pt-BR") && ValidPreference("es-419"));
    CHECK(!ValidPreference("PT-br") && !ValidPreference("") && !ValidPreference("xx") && !ValidPreference("zh"));
    CHECK(Active() == Locale::En);

    // Cycling visits every tag in table order in both directions and wraps at "auto".
    std::string_view preference = "auto";
    for (int i = 0; i < static_cast<int>(Locale::Count); ++i) {
        preference = NextPreference(preference, 1);
        CHECK(preference == Tag(static_cast<Locale>(i)));
    }
    CHECK(NextPreference(preference, 1) == "auto");
    CHECK(NextPreference("en", -1) == "auto");
    CHECK(NextPreference("auto", -1) == Tag(static_cast<Locale>(static_cast<int>(Locale::Count) - 1)));
    CHECK(NextPreference("xx", 1) == "en");

    Catalog parsed;
    std::string error;
    CHECK(testing::ParsePo("# comment\nmsgid \"one\"\nmsgstr \"line 1\\n\"\n\"line \\\"2\\\" \\\\\"\n", parsed, error));
    CHECK(parsed["one"] == "line 1\nline \"2\" \\");
    CHECK(!testing::ParsePo("msgid \"cut\"\n", parsed, error));
    CHECK(!testing::ParsePo("msgctxt \"x\"\nmsgid \"a\"\nmsgstr \"b\"\n", parsed, error));
    CHECK(!testing::ParsePo("msgid \"same\"\nmsgstr \"a\"\n\nmsgid \"same\"\nmsgstr \"b\"\n", parsed, error));
    // A trailing backslash leaves the literal unterminated, it is not an escaped quote.
    CHECK(!testing::ParsePo("msgid \"a\"\nmsgstr \"cut\\\"\n", parsed, error));

    CHECK(argc >= 2);
    const auto root = std::filesystem::path(argv[1]);
    constexpr std::size_t count = static_cast<std::size_t>(Locale::Count);
    Catalog catalogs[count];
    for (std::size_t i = 0; i < count; ++i) {
        const auto locale = static_cast<Locale>(i);
        const auto source = Read(root / "locales" / (std::string(Tag(locale)) + ".po"));
        CHECK(testing::ParsePo(source, catalogs[i], error));
        CHECK(!catalogs[i].empty());
        for (const auto& entry : catalogs[i]) CHECK(!entry.first.empty() && !entry.second.empty());
    }
    for (std::size_t i = 1; i < count; ++i) {
        CHECK(catalogs[i].size() == catalogs[0].size());
        for (const auto& entry : catalogs[0]) {
            if (!catalogs[i].count(entry.first)) {
                std::cerr << Tag(static_cast<Locale>(i)) << " lacks " << entry.first << '\n'; std::exit(1);
            }
            CHECK(Placeholders(entry.second) == Placeholders(catalogs[i][entry.first]));
        }
    }
    // The supporter's heart: its words are in every catalog (the same two keys, the about line keeping its {0} and ending on the heart's words).
    CHECK(catalogs[0].at("card.supporter") == "Ember supporter" && catalogs[0].at("card.about_supporter") == "{0} \xC2\xB7 Ember supporter");
    for (std::size_t i = 0; i < count; ++i) {
        const auto& words = catalogs[i].at("card.supporter");
        const auto& about = catalogs[i].at("card.about_supporter");
        CHECK(!words.empty() && about.compare(0, 3, "{0}") == 0 && about.size() > words.size() && about.compare(about.size() - words.size(), words.size(), words) == 0);
    }
    // Channel warnings and go-back offers have localized prose in every
    // non-English catalog. Product channel names may be shared across locales.
    for (std::size_t i = 1; i < count; ++i) {
        CHECK(catalogs[i]["updates.channel.nightly_detail"] != catalogs[0]["updates.channel.nightly_detail"]);
        CHECK(catalogs[i]["services.go_back_available"] != catalogs[0]["services.go_back_available"]);
        const auto& beta = catalogs[i]["updates.channel.prerelease"];
        CHECK(catalogs[i]["updates.channel_detail"].find(beta) != std::string::npos);
    }
    // Both the dump row and final consent state the actual risk, in English.
    for (const auto* key : {"reports.dump_detail", "reports.dump_warning"})
        for (const auto* exposure : {"private memory", "credentials", "invitations", "paths", "identifiers"})
            CHECK(catalogs[0].at(key).find(exposure) != std::string::npos);
    // What leaves the PC, and where to stop it, is translated in every other
    // catalog: a consent the player cannot read is no consent.
    for (const auto* key : {"reports.dump_detail", "reports.dump_warning", "replays.share", "replays.share_detail"})
        for (std::size_t i = 1; i < count; ++i)
            CHECK(!catalogs[i].at(key).empty() && catalogs[i].at(key) != catalogs[0].at(key));
    CHECK(catalogs[0].at("reports.dump_detail").find("not shown in the text preview") != std::string::npos);
    CHECK(catalogs[0].at("reports.dump_warning").find("not text-previewed") != std::string::npos);
    // Updater.exe has no catalog: what it shows when the launcher passed no
    // text is the English catalog's (ASCII, so compared as bytes).
    const auto english = [](const wchar_t* text) {
        std::string bytes;
        for (; *text; ++text) bytes += static_cast<char>(*text);
        return bytes;
    };
    CHECK(catalogs[0].at("services.installing") == english(sf4e::launcher::DefaultUpdaterStatus));
    for (const auto& step : sf4e::launcher::InstallerSteps) CHECK(catalogs[0].at(step.nameKey) == english(step.english));
    for (const auto& notice : sf4e::launcher::UpdaterNotices) CHECK(catalogs[0].at(notice.key) == english(notice.english));
    for (std::size_t i = 0; i < count; ++i) {
        const auto locale = static_cast<Locale>(i);
        std::vector<unsigned> text = Codepoints(NativeName(locale));
        for (const auto& entry : catalogs[i]) for (const auto codepoint : Codepoints(entry.second)) text.push_back(codepoint);
        for (const auto codepoint : text) {
            if (codepoint < 0x20 || Covered(locale, codepoint)) continue;
            std::cerr << Tag(locale) << " uses U+" << std::hex << codepoint << " that its fonts lack; "
                "run scripts/subset-cjk-fonts.py for CJK catalogs\n";
            std::exit(1);
        }
    }

    // An instruction that sends the player to a control names it with the words
    // the control's own label uses. Polish, Czech and Russian inflect the label
    // inside a sentence, and French and German phrase the connection check
    // without naming the row.
    {
        struct Reference { const char* label; std::vector<const char*> uses; std::vector<Locale> exempt; };
        const std::vector<Locale> inflected = {Locale::Pl, Locale::Cs, Locale::Ru};
        const std::vector<Reference> references = {
            {"home.settings", {"room.controller_required", "room.reject.name_taken", "public.failure.name_taken"}, inflected},
            {"screen.public_rooms", {"runtime.public_room_connection_failed", "runtime.room_unreachable"}, inflected},
            {"screen.player", {"room.controller_required"}, inflected},
            // Where Connect Discord is, as the door's two refusals that ask for it name it.
            {"home.settings", {"public.failure.discord_required", "public.failure.account_required"}, inflected},
            {"settings.tab.online", {"public.failure.discord_required", "public.failure.account_required"}, inflected},
            {"home.fighter_select", {"runtime.selection_unavailable", "runtime.ready.stage_unavailable",
                "runtime.ready.fighter_unavailable"}, inflected},
            {"connection.check", {"room.apply_recommendation.check_first"}, {Locale::Pl, Locale::Cs, Locale::Ru, Locale::Fr, Locale::De}},
            {"room.abandon_result", {"room.result_unresolved.detail"}, inflected},
            // Where to turn speech back on, as Settings names the tab and the row.
            {"settings.tab.accessibility", {"speech.crashed_off"}, inflected},
            {"speech.setting", {"speech.crashed_off"}, inflected},
            // German says the value with the label's own word. The other catalogs word it without the value's label.
            {"common.on", {"speech.crashed_off"}, {Locale::Cs, Locale::Es419, Locale::EsES, Locale::Fr, Locale::It, Locale::Ko,
                Locale::Nl, Locale::Pl, Locale::PtBR, Locale::Ru}},
        };
        for (const auto& reference : references)
            for (std::size_t i = 0; i < count; ++i) {
                const auto locale = static_cast<Locale>(i);
                if (std::find(reference.exempt.begin(), reference.exempt.end(), locale) != reference.exempt.end()) continue;
                const auto& label = catalogs[i][reference.label];
                for (const auto* use : reference.uses)
                    if (catalogs[i][use].find(label) == std::string::npos) {
                        std::cerr << Tag(locale) << ": " << use << " does not name \"" << label << "\" (" << reference.label << ")\n";
                        std::exit(1);
                    }
            }
        // A row and the screen it opens are one thing to the player.
        for (std::size_t i = 0; i < count; ++i) CHECK(catalogs[i]["room.settings"] == catalogs[i]["screen.room_settings"]);
    }
    // The room's error ids and the session client's stand in the catalogs, so a
    // failure the client reports is a sentence and never an internal code.
    for (const char* id : {"runtime.room_request_failed", "runtime.build_mismatch", "runtime.build_mismatch_update", "room.catching_up", "room.control_recovering"})
        for (std::size_t i = 0; i < count; ++i) CHECK(catalogs[i].count(id));

    // Names, room names and chat are drawn by the embedded fonts whatever the
    // interface language, so each script font holds the characters people type.
    {
        const auto has = [&](sf4e::loc::Script script, unsigned codepoint) {
            for (const auto& font : sf4e::ui::fonts::ScriptFonts)
                if (font.script == script) return HasGlyph(font.data, codepoint);
            return false;
        };
        // Chinese names, Japanese names in kanji and kana, Korean names in Hangul.
        for (const unsigned codepoint : {0x5F20u, 0x4F1Fu, 0x738Bu, 0x674Eu, 0x5218u})
            CHECK(has(sf4e::loc::Script::SimplifiedChinese, codepoint));
        for (const unsigned codepoint : {0x7530u, 0x4E2Du, 0x592Au, 0x90CEu, 0x82B1u, 0x5B50u, 0x3042u, 0x30A2u, 0x30FCu})
            CHECK(has(sf4e::loc::Script::Japanese, codepoint));
        for (const unsigned codepoint : {0xAE40u, 0xBBFCu, 0xC218u, 0xC774u, 0xBC15u, 0xD55Cu})
            CHECK(has(sf4e::loc::Script::Korean, codepoint));
    }

    std::string sources;
    for (const auto& item : std::filesystem::recursive_directory_iterator(root / "src")) {
        if (!item.is_regular_file()) continue;
        const auto extension = item.path().extension().string();
        if (extension == ".cxx" || extension == ".hxx" || extension == ".cpp" || extension == ".h")
            sources += Read(item.path());
    }
    // The award ids are joined from pieces by the table's macros and looked up by family (AwardIconName), so no source holds
    // them whole: the table's own are what the code reads.
    for (const auto& family : sf4e::netplay::awards::Catalog) {
        const auto note = [&](const std::string& id) { sources += "\"" + id + "\""; };
        note(family.name);
        note(std::string("award.") + family.id + ".icon");
        for (std::size_t i = 0; i < family.count; ++i) { note(family.levels[i].title); note(family.levels[i].how); }
    }
    const std::regex lookup("\\b(?:T|Tf)\\(\\s*\"([^\"]+)\"");
    for (std::sregex_iterator it(sources.begin(), sources.end(), lookup), end; it != end; ++it) {
        const auto id = (*it)[1].str();
        if (id == "missing.test.id") continue;
        if (!catalogs[0].count(id)) { std::cerr << "Missing catalog id: " << id << '\n'; std::exit(1); }
    }
    // Texts only a game's own code shows: SFV's selection screen draws the Tiny
    // fighters Size row from the library's catalogs (EMBER_LIBRARY.md section 59),
    // its product names its project page, and its desync reporter tells a match
    // the two copies' game data ended before frame 0. SFxT's shell names its
    // windowed Borderless detail and shows the notice while Ember starts. No
    // literal of theirs is in this repository's sources.
    const std::set<std::string> shownByGames = {"selection.size", "selection.size.normal", "selection.size.tiny", "selection.stage_banned",
        "about.project", "about.project_detail", "runtime.game_data_differs", "runtime.game_data_differs_fighter",
        "player.borderless_detail_window", "runtime.ember_starting",
        "replays.menu.title", "replays.menu.playback", "replays.menu.practice", "replays.menu.frame",
        "replays.menu.back", "replays.menu.forward", "replays.menu.jump", "replays.menu.mark_a",
        "replays.menu.mark_b", "replays.menu.clear", "replays.menu.p1", "replays.menu.p2",
        "replays.menu.resume", "replays.menu.click", "replays.menu.pad_legend", "replays.menu.keys_legend"};
    for (const auto& entry : catalogs[0])
        CHECK(shownByGames.count(entry.first) || sources.find("\"" + entry.first + "\"") != std::string::npos);

    int value = 7;
    const auto args = fmt::make_format_args(value);
    CHECK(detail::Format("{0} frames", "connection.frames", args) == "7 frames");
    CHECK(detail::Format("broken {", "connection.frames", args) == "7 frames");
    CHECK(DisplayText(Locale::PtBR).find("Idioma") != std::string::npos);
    CHECK(DisplayText(Locale::Ja).find("settings.language") == std::string::npos);
    SetActive(Locale::PtBR); CHECK(std::string(T("settings.language")) == "Idioma");
    SetActive(Locale::Es419); CHECK(std::string(T("settings.language")) == "Idioma");
    SetActive(Locale::En); CHECK(std::string(T("missing.test.id")) == "missing.test.id");
    // Lookups share one key per thread: a long missing id echoes itself, and a
    // shorter id after it still finds its own text.
    {
        const char* longMissing = "missing.test.id.longer.than.any.small.string.buffer.and.any.catalog.id";
        SetActive(Locale::PtBR);
        CHECK(T(longMissing) == longMissing);
        CHECK(std::string(T("settings.language")) == "Idioma");
        CHECK(T(longMissing) == longMissing);
        SetActive(Locale::En);
    }
    CHECK(std::string(Tag(Locale::PtBR)) == "pt-BR" && std::string(NativeName(Locale::Es419)) == "Español (Latinoamérica)");
    // A product's overlays (ember::ProductIdentity::localeOverlays): a
    // translation it gives wins, its English replaces the shared text in each
    // locale it gives none for, and one msgid the shared catalog lacks refuses
    // the whole overlay.
    {
        std::string error;
        const ember::LocaleOverlay overlays[] = {
            {"en", "msgid \"app.name\"\nmsgstr \"Other Ember\"\n\nmsgid \"settings.language\"\nmsgstr \"Tongue\"\n"},
            {"pt-BR", "msgid \"settings.language\"\nmsgstr \"Lingua\"\n"},
            {nullptr, nullptr}};
        CHECK(testing::LayerOverlays(overlays, error));
        SetActive(Locale::En); CHECK(std::string(T("app.name")) == "Other Ember");
        SetActive(Locale::De); CHECK(std::string(T("app.name")) == "Other Ember");
        SetActive(Locale::PtBR); CHECK(std::string(T("settings.language")) == "Lingua");
        SetActive(Locale::Es419); CHECK(std::string(T("settings.language")) == "Tongue");
        CHECK(DisplayText(Locale::Ja).find("Other Ember") != std::string::npos);
        const ember::LocaleOverlay unknown[] = {
            {"en", "msgid \"app.name\"\nmsgstr \"Other Ember\"\n\nmsgid \"no.such.id\"\nmsgstr \"x\"\n"}, {nullptr, nullptr}};
        CHECK(!testing::LayerOverlays(unknown, error) && error.find("no.such.id") != std::string::npos);
        const ember::LocaleOverlay twice[] = {{"en", ""}, {"en", ""}, {nullptr, nullptr}};
        CHECK(!testing::LayerOverlays(twice, error));
        SetActive(Locale::De); CHECK(std::string(T("app.name")) == "SF4 Ember Netplay");
        CHECK(testing::LayerOverlays(ember::Product().localeOverlays, error));
        SetActive(Locale::En);
    }
    // French and Brazilian Portuguese count 0 in the singular; English does not.
    CHECK(SingularCount(1) && !SingularCount(0) && !SingularCount(2));
    SetActive(Locale::Fr); CHECK(SingularCount(0) && SingularCount(1) && !SingularCount(2));
    SetActive(Locale::PtBR); CHECK(SingularCount(0) && !SingularCount(2));
    SetActive(Locale::De); CHECK(!SingularCount(0) && SingularCount(1));
    SetActive(Locale::En);
    std::cout << "Localization resolution, parser, catalogs and formatting passed\n";
}
