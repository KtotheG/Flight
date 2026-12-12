// Include the production implementation to observe private marker draw events.
#include "../../components/flight_ui/flight_ui.c"
#include "flight_data.h"
#include "flight_map.h"
#include "src/drivers/sdl/lv_sdl_window.h"
#include <assert.h>
#include <curl/curl.h>
#include <stdlib.h>
#include <time.h>

static char body[256 * 1024];
static size_t used;
static bool drawn[FLIGHT_UI_TRACKS], hooked[FLIGHT_UI_TRACKS];
static long long flush_utc, flush_mono;

static long long ms(clockid_t clock)
{
    struct timespec ts;
    if (clock_gettime(clock, &ts)) abort();
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

static void marker_event(lv_event_t *event)
{
    *(bool *)lv_event_get_user_data(event) = true;
}

static void flush_event(lv_event_t *event)
{
    if (lv_display_flush_is_last(lv_event_get_target(event))) {
        flush_utc = ms(CLOCK_REALTIME);
        flush_mono = ms(CLOCK_MONOTONIC);
    }
}

static size_t append(char *ptr, size_t size, size_t count, void *context)
{
    (void)context;
    size_t n = size * count;
    if (n > sizeof body - used) return 0;
    memcpy(body + used, ptr, n);
    used += n;
    return n;
}

static void fixture(int frame, long long epoch)
{
    // Baseline, identical replay, then a new snapshot with one old position.
    long long now = epoch + (frame == 2 ? 4000 : 0);
    used = snprintf(body, sizeof body,
        "{\"now\":%lld,\"ac\":["
        "{\"hex\":\"abcdef\",\"lat\":33.45,\"lon\":-112.07,\"seen_pos\":0.5},"
        "{\"hex\":\"abcdee\",\"lat\":33.52,\"lon\":-112.10,\"seen_pos\":%d},"
        "{\"hex\":\"aaaaaa\",\"lat\":33.46,\"lon\":-112.07,\"seen_pos\":61}]}",
        now, frame == 2 ? 11 : 7);
}

int main(int argc, char **argv)
{
    bool live = argc == 2 && !strcmp(argv[1], "--live");
    bool replay = argc == 2 && !strcmp(argv[1], "--replay");
    if (argc > 1 && !live && !replay) return 2;
    flight_map map;
    assert(flight_map_init(&map, 33448400, -112074000, 250));
    char url[128];
    snprintf(url, sizeof url, "https://opendata.adsb.fi/api/v3/lat/33.44840/lon/-112.07400/dist/%u",
             flight_map_traffic_radius_nm(&map));
    CURL *http = curl_easy_init();
    assert(http);
    curl_easy_setopt(http, CURLOPT_URL, url);
    curl_easy_setopt(http, CURLOPT_USERAGENT, "AirspacePersonal/0.4 research");
    curl_easy_setopt(http, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(http, CURLOPT_WRITEFUNCTION, append);
    curl_easy_setopt(http, CURLOPT_FRESH_CONNECT, 1L);
    lv_init();
    lv_display_t *display = lv_sdl_window_create(1024, 600);
    lv_display_add_event_cb(display, flush_event, LV_EVENT_FLUSH_FINISH, NULL);
    flight_ui *ui = flight_ui_create(lv_screen_active(), NULL, NULL);
    flight_ui_restore(ui, 250, false, 0);
    flight_traffic previous = {0};
    flight_aircraft last[FLIGHT_UI_TRACKS];
    size_t last_count = 0;
    long long start = 0, epoch = ms(CLOCK_REALTIME) - 5000;
    printf("# %s adsb.fi https://adsb.fi %s\n", live ? "live" : replay ? "offline replay" : "fixture", url);
    for (int frame = 0; replay || frame < (live ? 31 : 3); ++frame) {
        if (live && start) {
            long long due = start + 4000;
            struct timespec until = {due / 1000, (due % 1000) * 1000000};
            if (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, NULL)) return 1;
        }
        start = ms(CLOCK_MONOTONIC);
        used = 0;
        if (live) {
            CURLcode result = curl_easy_perform(http);
            long status = 0;
            curl_easy_getinfo(http, CURLINFO_RESPONSE_CODE, &status);
            if (result != CURLE_OK || status != 200) {
                fprintf(stderr, "Attempt %d HTTP %ld curl %s\n", frame+1, status, curl_easy_strerror(result));
                return 1;
            }
        } else if (replay) {
            if (!fgets(body, sizeof body, stdin)) return ferror(stdin) || !frame;
            used = strlen(body);
        } else fixture(frame, epoch);
        long long receipt = ms(CLOCK_MONOTONIC), utc = ms(CLOCK_REALTIME);
        flight_traffic next;
        flight_traffic_query query = {utc / 1000, 33.4484, -112.074};
        if (flight_traffic_parse_near(&next, body, used, &query) == FLIGHT_PARSE_INVALID ||
            !next.provider_time_known) return 1;
        long long parsed = ms(CLOCK_MONOTONIC);
        strcpy(next.provider, "adsb.fi");
        next.received_mono_ms = receipt;
        next.has_mono_clock = true;
        if (!flight_traffic_accept_snapshot(&next, &previous)) return 1;
        previous = next;
        flight_traffic_sample_clock(&next, ms(CLOCK_MONOTONIC));
        flight_traffic_expire(&next, ms(CLOCK_REALTIME)/1000, FLIGHT_POSITION_STALE_S);
        flight_ui_track tracks[FLIGHT_UI_TRACKS];
        flight_aircraft *source[FLIGHT_UI_TRACKS];
        size_t count = 0;
        for (size_t i = 0; i < next.count && count < FLIGHT_UI_TRACKS; ++i) {
            flight_aircraft *a = &next.aircraft[i];
            float east, north;
            if (!flight_map_project(&map, a->latitude, a->longitude, &east, &north)) continue;
            source[count] = a;
            tracks[count++] = (flight_ui_track){a->hex, *a->callsign ? a->callsign : a->hex, east, north};
        }
        flight_ui_view view = {.tracks=tracks, .track_count=count, .traffic="adsb.fi https://adsb.fi"};
        flight_ui_render(ui, &view);
        for (size_t i = 0; i < count; ++i) {
            if (ui->track[i].button && !hooked[i]) {
                lv_obj_add_event_cb(ui->track[i].button, marker_event, LV_EVENT_DRAW_MAIN_END, &drawn[i]);
                hooked[i] = true;
            }
        }
        memset(drawn, 0, sizeof drawn);
        flush_utc = 0;
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(display);
        assert(flush_utc);
        if (replay) {
            assert(count && drawn[0]);
            size_t markers = 0;
            for (size_t i = 0; i < count; ++i) markers += drawn[i];
            printf("T %lld %lld %zu %lld %lld\n", (long long)next.provider_now_ms,
                   (long long)source[0]->position_time_ms, markers,
                   parsed - receipt, flush_mono - receipt);
            continue;
        }
        printf("F %d %lld %lld %lld %lld %lld %lld %zu %zu\n", frame, start, receipt, utc,
               (long long)next.provider_now_ms, flush_mono, flush_utc, used, next.count);
        flight_aircraft current[FLIGHT_UI_TRACKS];
        size_t n = 0;
        for (size_t i = 0; i < count; ++i) if (drawn[i]) {
            flight_aircraft *a = source[i];
            current[n++] = *a;
            long long delta = 0;
            size_t j = 0;
            while (j < last_count && strcmp(last[j].hex, a->hex)) ++j;
            if (j < last_count) delta = a->position_time_ms - last[j].position_time_ms;
            printf("P %lld %lld %d %lld\n", (long long)(next.provider_now_ms - a->position_time_ms),
                   flush_utc - a->position_time_ms, j < last_count, delta);
            if (!live) assert(delta == (frame == 2 && i == 0 ? 4000 : 0));
        }
        if (!live) assert(n == 2 && next.count == 2);
        memcpy(last, current, n * sizeof *last);
        last_count = n;
        fflush(stdout);
    }
    curl_easy_cleanup(http);
    return 0;
}
