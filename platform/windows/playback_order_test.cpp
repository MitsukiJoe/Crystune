#include "PlaybackOrder.h"

#include "TestChecks.h"
#include <set>

int main() {
    PlaybackOrder order(7);
    order.reset(4);
    CHECK(order.current() == 0);
    CHECK(order.move(1, true) && order.current() == 1);
    CHECK(order.move(-1, true) && order.current() == 0);
    CHECK(order.move(-1, true) && order.current() == 3);
    CHECK(!order.select(4));
    CHECK(order.select(2) && order.current() == 2);

    order.setShuffled(true);
    CHECK(order.current() == 2);
    std::set<size_t> visited{order.current()};
    for (int i = 0; i < 3; ++i) {
        CHECK(order.move(1, false));
        visited.insert(order.current());
    }
    CHECK(visited.size() == 4);
    CHECK(!order.advance(false));
    const size_t previous = order.current();
    CHECK(order.advance(true));
    CHECK(order.current() != previous);

    order.reset(1);
    CHECK(order.current() == 0);
    CHECK(order.advance(true));
    CHECK(order.current() == 0);

    order.reset(0);
    CHECK(order.empty());
    CHECK(!order.move(1, true));
    CHECK(!order.advance(true));
}
