#include "freshness_flush.h"
#include "lvgl.h"

#include <assert.h>
#include <stdio.h>

static flight_flush_tracker tracker;
static unsigned callback_count;
static unsigned last_callback_count;
static int64_t now_us = 500;

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    assert(area && pixels);
    ++callback_count;
    if (lv_display_flush_is_last(display)) ++last_callback_count;
    now_us += 100;
    lv_display_flush_ready(display);
}

static void observe_flush(lv_event_t *event)
{
    if (!lv_display_flush_is_last(lv_event_get_current_target(event))) return;
    if (lv_event_get_code(event) == LV_EVENT_FLUSH_START)
        flight_flush_start(&tracker, now_us);
    else
        flight_flush_finish(&tracker, now_us);
}

int main(void)
{
    lv_init();
    /* A small partial buffer forces multiple callback invocations per refresh. */
    static uint32_t pixels[640];
    lv_display_t *display = lv_display_create(64, 64);
    assert(display);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, pixels, NULL, sizeof pixels, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    lv_display_add_event_cb(display, observe_flush, LV_EVENT_FLUSH_START, NULL);
    lv_display_add_event_cb(display, observe_flush, LV_EVENT_FLUSH_FINISH, NULL);

    flight_flush_arm(&tracker, now_us);
    lv_refr_now(display);
    flight_flush_observation observed;
    assert(flight_flush_take(&tracker, &observed));
    assert(callback_count > 1 && last_callback_count == 1);
    assert(observed.submitted_us == 500);
    assert(observed.last_callback_started_us == now_us - 100);
    assert(observed.last_callback_returned_us == now_us);
    assert(!flight_flush_take(&tracker, &observed));

    /* A later submission before the next flush cancels the observation. */
    flight_flush_arm(&tracker, now_us);
    flight_flush_arm(&tracker, 0);
    lv_obj_invalidate(lv_display_get_screen_active(display));
    lv_refr_now(display);
    assert(last_callback_count == 2);
    assert(!flight_flush_take(&tracker, &observed));

    /* An empty refresh neither completes the observation nor logs a flush. */
    flight_flush_arm(&tracker, now_us);
    lv_refr_now(display);
    assert(last_callback_count == 2);
    assert(!flight_flush_take(&tracker, &observed));
    puts("LVGL flush timing passed: actual final callback, one observation, supersession and empty refresh");
    lv_deinit();
}
