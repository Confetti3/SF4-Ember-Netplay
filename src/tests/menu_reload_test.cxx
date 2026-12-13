#include "../common/MenuReload.hxx"

#include "test_support.hxx"

using namespace sf4e::music;
using Call = MenuReload::Call;

namespace {
void WaitsForTheMainMenu() {
    MenuReload reload;
    CHECK(reload.Tick(true, true, 0) == Call::None && !reload.Busy());
    reload.Ask();
    CHECK(reload.Tick(true, false, 10) == Call::None && reload.Busy() && !reload.Loading());
    CHECK(reload.Tick(true, true, 20) == Call::Reload && reload.Loading());
    CHECK(reload.Tick(true, true, 30) == Call::Play && reload.Loading());
    reload.Played();
    CHECK(!reload.Loading() && !reload.Busy() && reload.Tick(true, true, 40) == Call::None);
}

void LeavingOrUnboundEndsTheLoad() {
    MenuReload left;
    left.Ask();
    CHECK(left.Tick(true, true, 0) == Call::Reload);
    CHECK(left.Tick(true, false, 1) == Call::None && !left.Loading());
    MenuReload unbound;
    unbound.Ask();
    CHECK(unbound.Tick(false, true, 0) == Call::None && !unbound.Busy());
    unbound.Ask();
    CHECK(unbound.Tick(true, true, 0) == Call::Reload);
    CHECK(unbound.Tick(false, true, 1) == Call::None && !unbound.Busy());
}

void FallsBackOnceThenGivesUp() {
    MenuReload reload;
    reload.Ask();
    CHECK(reload.Tick(true, true, 1000) == Call::Reload);
    CHECK(reload.Tick(true, true, 1000 + MenuReload::PatienceMs - 1) == Call::Play);
    CHECK(reload.Tick(true, true, 1000 + MenuReload::PatienceMs) == Call::FallBack && reload.Loading());
    CHECK(reload.Tick(true, true, 1000 + MenuReload::PatienceMs + 1) == Call::Play);
    CHECK(reload.Tick(true, true, 1000 + 2 * MenuReload::PatienceMs) == Call::GiveUp && !reload.Loading());
    CHECK(reload.Tick(true, true, 1000 + 2 * MenuReload::PatienceMs + 1) == Call::None);
}

void ANewAskStartsAfresh() {
    MenuReload reload;
    reload.Ask();
    CHECK(reload.Tick(true, true, 0) == Call::Reload);
    CHECK(reload.Tick(true, true, MenuReload::PatienceMs) == Call::FallBack);
    // A change asked during a load waits for it to end.
    reload.Ask();
    CHECK(reload.Tick(true, true, MenuReload::PatienceMs + 1) == Call::Play);
    reload.Played();
    CHECK(reload.Tick(true, true, 50000) == Call::Reload);
    CHECK(reload.Tick(true, true, 50000 + MenuReload::PatienceMs) == Call::FallBack);
}
}

int main() {
    WaitsForTheMainMenu();
    LeavingOrUnboundEndsTheLoad();
    FallsBackOnceThenGivesUp();
    ANewAskStartsAfresh();
    return 0;
}
