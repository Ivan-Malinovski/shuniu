#include "receiver/state_queue.h"
#include <assert.h>
#include <string.h>
struct snapshot { unsigned source, mask; };
STATE_QUEUE(test, struct snapshot, 5, 3)
#define ZMK_SPLIT_BLE_PERIPHERAL_COUNT 2
#define POSITION_STATE_DATA_LEN 16
#include "receiver/split_queue.h"
static void reconnect(void) {
    struct split_queue q = {0};
    struct split_frame frame;
    uint8_t keys[POSITION_STATE_DATA_LEN] = {128};
    for (unsigned i = 0; i < 32; ++i) split_put(&q, i % 2, keys);
    for (unsigned side = 0; side < 2; ++side) {
        split_put(&q, side, NULL);
        split_put(&q, side, keys); // same key immediately down again
    }
    for (unsigned i = 0; i < 32; ++i)
        assert(split_get(&q, &frame) && frame.source == i % 2 && frame.keys[0] == 128);
    unsigned seen = 0;
    for (int i = 0; i < 4; ++i) {
        assert(split_get(&q, &frame));
        unsigned bit = 1u << frame.source;
        if (frame.keys[0]) { assert(seen & bit); seen |= bit << 2; }
        else seen |= bit;
    }
    assert(seen == 15 && !split_get(&q, &frame));
    // Each burst stalls the consumer, then ends with both halves detached.
    for (unsigned burst = 0; burst < 10000; ++burst) {
        for (unsigned i = 0; i < 100; ++i) {
            keys[0] = (uint8_t)(burst + i);
            split_put(&q, i % 2, i % 13 ? keys : NULL);
        }
        split_put(&q, 0, NULL); split_put(&q, 1, NULL);
        unsigned last[2] = {1,1}, count = 0;
        while (split_get(&q, &frame)) {
            assert(++count <= 36 && frame.source < 2);
            last[frame.source] = frame.keys[0];
        }
        assert(!last[0] && !last[1]);
    }
}
int main(void) {
    reconnect();
    struct test q = {0};
    struct snapshot out;
    for (unsigned i = 0; i < 5; i++) test_put(&q, 0, (struct snapshot){0, 63});
    test_put(&q, 0, (struct snapshot){0, 0}); // six key releases, stalled consumer
    test_put(&q, 1, (struct snapshot){1, 128});
    test_put(&q, 1, (struct snapshot){1, 0}); // other half disconnected
    for (int i = 0; i < 5; i++) assert(test_get(&q, &out) && out.mask == 63);
    assert(test_get(&q, &out) && out.source == 0 && !out.mask);
    assert(test_get(&q, &out) && out.source == 1 && !out.mask);
    assert(!test_get(&q, &out));
    for (unsigned i = 0; i < 3; i++) test_put(&q, i, (struct snapshot){i, 1});
    test_sync(&q); // USB suspend or submit error
    test_put(&q, 2, (struct snapshot){2, 0});
    test_put(&q, 0, (struct snapshot){0, 0});
    unsigned seen = 0;
    while (test_get(&q, &out)) {
        assert(out.mask == (out.source == 1));
        seen |= 1u << out.source;
    }
    assert(seen == 7);
    test_sync(&q);
    seen = 0;
    for (unsigned i = 0; i < 3; i++) {
        assert(test_get(&q, &out));
        seen |= 1u << out.source;
        test_put(&q, 0, (struct snapshot){0, i});
    }
    assert(seen == 7); // Busy keyboard cannot starve the mouse release.
}
