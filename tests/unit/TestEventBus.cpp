#include "GE_Test.h"

#include "core/EventBus.h"

#include <string>
#include <vector>

using namespace ge;

namespace {
struct PingEvent {
    int value = 0;
};
struct OtherEvent {
    std::string text;
};
} // namespace

GE_TEST(eventbus, subscribe_publish_unsubscribe) {
    EventBus bus;
    int sum = 0;
    const auto id = bus.Subscribe<PingEvent>([&](const PingEvent& e) { sum += e.value; });
    const auto id2 = bus.Subscribe<PingEvent>([&](const PingEvent& e) { sum += e.value * 10; });
    GE_CHECK_EQ(bus.HandlerCount<PingEvent>(), static_cast<size_t>(2));
    GE_CHECK_EQ(bus.HandlerCount<OtherEvent>(), static_cast<size_t>(0));

    bus.Publish(PingEvent{3});
    GE_CHECK_EQ(sum, 33);

    bus.Unsubscribe<PingEvent>(id);
    sum = 0;
    bus.Publish(PingEvent{5});
    GE_CHECK_EQ(sum, 50);

    // Different event types don't interfere.
    std::string got;
    bus.Subscribe<OtherEvent>([&](const OtherEvent& e) { got = e.text; });
    bus.Publish(OtherEvent{"hello"});
    GE_CHECK_EQ(got, std::string("hello"));
    GE_CHECK_EQ(sum, 50);

    bus.Unsubscribe<PingEvent>(id2);
    GE_CHECK_EQ(bus.HandlerCount<PingEvent>(), static_cast<size_t>(0));
}

GE_TEST(eventbus, deferred_dispatch) {
    EventBus bus;
    int count = 0;
    bus.Subscribe<PingEvent>([&](const PingEvent&) { ++count; });
    bus.Enqueue(PingEvent{1});
    bus.Enqueue(PingEvent{2});
    GE_CHECK_EQ(count, 0);
    bus.DispatchDeferred();
    GE_CHECK_EQ(count, 2);
    bus.Clear();
    GE_CHECK_EQ(bus.HandlerCount<PingEvent>(), static_cast<size_t>(0));
}
