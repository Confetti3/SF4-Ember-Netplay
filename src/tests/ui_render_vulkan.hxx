#pragma once
// The Vulkan panels' shots for ui_render_test.cxx (through ShootControllers,
// so that file does not grow): Vulkan off with every DXVK row greyed and
// saying why, Vulkan on and in use with a row waiting for a restart, the GPU
// row on a PC with two GPUs and not on one with one (ShellJourney has the
// fallback notice). Every row has a detail, and the detail pane holds it without
// scrolling at each size the sweep draws (1280x800 and 640 wide among them).
#include "ui_render_support.hxx"
#include "../ui/ApplicationShell.hxx"
#include <algorithm>
#include <string>
#include <vector>
namespace {
template<class Draw, class Page>
void ShootVulkan(sf4e::ui::ApplicationShell& shell, sf4e::ui::ShellView& view, const Draw& draw, const Page& page) {
    using namespace sf4e; using namespace ui;
    const auto saved = view;
    std::vector<MenuEntry> rows;
    SetMenuEntriesProbe([&](const std::vector<MenuEntry>& shown) { rows = shown; });
    // Each row of the panel focused in turn: a detail, held by the pane.
    const auto everyRow = [&](const char* panel, bool expectEnabled) {
        page(panel); draw(nullptr, 0, 3);
        const auto ids = rows;
        Require(!ids.empty(), "A Vulkan panel has no rows");
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto& row = rows[i];
            Require(!row.detail.empty(), "A Vulkan row has no detail");
            if (row.id.rfind("dxvk-", 0) == 0 && !row.info && row.adjustable && row.id != "dxvk-latency-tolerance")
                Require(row.enabled == expectEnabled, expectEnabled ? "A DXVK row is greyed while Vulkan is on" : "A DXVK row is not greyed while Vulkan is off");
            if (!expectEnabled && row.id.rfind("dxvk-", 0) == 0 && row.adjustable)
                Require(row.detail.find(loc::T("vulkan.needs_on")) != std::string::npos, "A greyed DXVK row does not say why");
            if (WindowDrawn("Detail")) Require(FindWindow("Detail")->ScrollMax.y < 1, "A Vulkan row's detail does not fit its pane");
            draw(nullptr, MenuInput::Down, 1); draw(nullptr, 0, 2);
        }
    };
    view.canEditPreferences = true;
    // A build that carries no DXVK shows neither Vulkan panel.
    view.dxvk = dxvk::Status{};
    page("tab-system"); draw(nullptr, 0, 3);
    Require(std::none_of(rows.begin(), rows.end(), [](const MenuEntry& r) { return r.id.rfind("tab-system/vulkan", 0) == 0; }), "A build without DXVK shows a Vulkan panel");
    view.dxvk = dxvk::Status{}; view.dxvk.version = "v3.1.1";
    view.preferences.dxvk = netplay::DxvkPreferences{};
    page("tab-system/vulkan"); draw("vulkan-off");
    for (const char* panel : {"tab-system/vulkan", "tab-system/vulkan-options"}) everyRow(panel, false);
    page("tab-system/vulkan-options"); draw("vulkan-options-off");
    // On and in use, with two GPUs and a change that waits for the next start.
    view.dxvk.outcome = dxvk::Outcome::InUse; view.dxvk.version = "v3.1.1";
    view.dxvk.started.enabled = true; view.dxvk.gpus = {"Intel(R) UHD Graphics 770", "NVIDIA GeForce RTX 3070"};
    view.dxvk.userConf = "C:\\Users\\Player\\AppData\\Roaming\\sf4e\\dxvk.user.conf";
    view.dxvk.gameFolderConf = "C:\\Steam\\steamapps\\common\\Super Street Fighter IV - Arcade Edition\\dxvk.conf";
    view.preferences.dxvk.enabled = true; view.preferences.dxvk.hud = netplay::DxvkHud::Fps;
    for (const char* panel : {"tab-system/vulkan", "tab-system/vulkan-options"}) everyRow(panel, true);
    page("tab-system/vulkan"); draw("vulkan-on");
    page("tab-system/vulkan-options"); draw("vulkan-options-on");
    page("tab-system/vulkan"); draw(nullptr, 0, 2);
    Require(std::any_of(rows.begin(), rows.end(), [](const MenuEntry& r) { return r.id == "dxvk-gpu"; }), "Two GPUs and no GPU row");
    // One GPU: nothing to choose.
    view.dxvk.gpus = {"NVIDIA GeForce RTX 3070"}; page("tab-system/vulkan"); draw(nullptr, 0, 2);
    Require(std::none_of(rows.begin(), rows.end(), [](const MenuEntry& r) { return r.id == "dxvk-gpu"; }), "One GPU and a GPU row");
    SetMenuEntriesProbe({});
    view = saved; shell.Navigation().Home(); draw(nullptr, 0, 3);
}
}
