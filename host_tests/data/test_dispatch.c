#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

static unsigned calls, weather;
static bool signaled, during_map;
static bool *display_wake = &signaled;
#define uxSemaphoreGetCount(signal) (*(signal))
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
    if (during_map) signaled = true;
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

static bool lock_available, selected_visible;
static char selected[7];
static unsigned renders, unlocks, queued;
static int commands;
static unsigned uxQueueMessagesWaiting(int queue) { assert(queue == commands); return queued; }
static bool bsp_display_lock(unsigned timeout) { assert(timeout == 100); return lock_available; }
static void bsp_display_unlock(void) { ++unlocks; }
#define rain_layer_update(...) ((void)0)
#define wx_layer_update(...) ((void)0)
#define sectional_layer_update(...) ((void)0)
#define flight_ui_restore(...) ((void)0)
#define flight_ui_set_ring_color(...) ((void)0)
/* D16 custom accent branch in the production render block. */
static unsigned ring_rgb;
#define FLIGHT_COLOR_CUSTOM_FLAG 0x1000000u
#define FLIGHT_COLOR_RGB_MASK 0xffffffu
#define flight_ui_set_ring_rgb(...) ((void)0)
/* Restyle alert toggles in the production render block. */
#define flight_ui_set_alerts(...) ((void)0)
#define flight_ui_set_alt_filter(...) ((void)0)
#define flight_ui_render(...) (++renders, selected_visible)

#include "pending.inc"

static bool render(void)
{
#include "render.inc"
}

int main(void)
{
    for (unsigned mask = 0; mask < 512; ++mask) {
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
            selected[0] = 'a';
            selected_visible = monotonic % 2 == 0;
            bool rendered = render();
            assert((selected[0] != 0) == (!lock_available || selected_visible));
            assert(rendered == lock_available && renders == rendered && unlocks == renders);
            /* Aircraft publication after the snapshot or during a flash-cache lookup.
               wait_for_display consumes this signal on the next iteration. */
            signaled = !monotonic && (mask & 128);
            during_map = !monotonic && (mask & 256) && !image_due;
            bool postpone = signaled || (during_map && located && !nearest_due);
            do {
#include "dispatch.inc"
            } while (0);
            assert(calls == (unsigned)(online && rendered && !queued && !postpone));
            if (!monotonic && (mask & 128)) assert(signaled);
        }
        assert(online ? weather >= 2 : weather == 0);
    }
    puts("Foreground dispatch passed 512 states over six draws each");
}
