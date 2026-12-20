#include "ApplicationShell.hxx"
#include "VulkanRows.hxx"
#include "../common/Localization.hxx"

namespace sf4e { namespace ui {
// The player turned Vulkan on and this start draws with Direct3D 9 instead
// (sf4e__Dxvk.cxx): said once, with the reason. A notice already open waits.
void ApplicationShell::TellVulkanFallback(const ShellView& v) {
    if (vulkanFallbackTold_ || menu_.NoticeOpen()) return;
    const auto text = VulkanFallbackNotice(v.dxvk);
    if (text.empty()) return;
    vulkanFallbackTold_ = true;
    menu_.ShowNotice(text, loc::T("player.vulkan"));
}
} }
