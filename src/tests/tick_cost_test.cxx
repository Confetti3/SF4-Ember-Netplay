#include "../common/TickCost.hxx"
#include <iostream>
#include "test_support.hxx"

int main() {
    sf4e::TickCost cost;
    CHECK(cost.longestMs == 0.0 && cost.slow == 0);
    // Work within a quarter frame is not slow; the bound itself is not either.
    cost.Add(0.4);
    cost.Add(sf4e::TickCost::SlowMs);
    CHECK(cost.longestMs == sf4e::TickCost::SlowMs && cost.slow == 0);
    cost.Add(11.5);
    cost.Add(4.1);
    cost.Add(1.0);
    CHECK(cost.longestMs == 11.5 && cost.slow == 2);
    // A new window starts from nothing.
    cost = {};
    CHECK(cost.longestMs == 0.0 && cost.slow == 0);
    std::cout << "Tick cost passed\n";
    return 0;
}
