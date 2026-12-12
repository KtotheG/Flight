#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

static unsigned calls, weather;
static bool nearest_due, image_due;
static bool refresh_nearest(int saved, int tick, int now)
{
    assert(saved && tick == now);
    if (!nearest_due) return false;
    nearest_due = false;
    ++calls;
    return true;
}
static bool refresh_map(int *map, int tick, bool enabled)
{
    assert(map && tick >= 0);
    if (!enabled || !image_due) return false;
    ++calls;
    return true; /* Persistently missing cache entry. */
}
static void refresh_weather(int tick, int now)
{
    assert(tick == now);
    ++weather;
    ++calls;
}

static bool lock_available;
static unsigned renders, unlocks, queued;
static int commands;
static unsigned uxQueueMessagesWaiting(int queue) { assert(queue == commands); return queued; }
static bool bsp_display_lock(unsigned timeout) { assert(timeout == 100); return lock_available; }
static void bsp_display_unlock(void) { ++unlocks; }
#define rain_layer_update(...) ((void)0)
#define flight_ui_restore(...) ((void)0)
#define flight_ui_set_ring_color(...) ((void)0)
#define flight_ui_render(...) (++renders)

static bool render(void)
{
#include "render.inc"
}

int main(void)
{
    for (unsigned mask = 0; mask < 128; ++mask) {
        bool located = mask & 1, online = mask & 2, defer_image = mask & 4;
        nearest_due = mask & 8;
        image_due = mask & 16;
        weather = 0;
        int saved = 1, map = 0;
        for (int monotonic = 0; monotonic < 6; ++monotonic) {
            int now = monotonic;
            calls = renders = unlocks = 0;
            lock_available = monotonic || !(mask & 32);
            queued = !monotonic && (mask & 64);
            bool rendered = render();
            assert(rendered == lock_available && renders == rendered && unlocks == renders);
            do {
#include "dispatch.inc"
            } while (0);
            assert(calls == (unsigned)(online && rendered && !queued));
        }
        assert(online ? weather >= 2 : weather == 0);
    }
    puts("Foreground dispatch passed 128 states over six draws each");
}
