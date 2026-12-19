#include "flight_ui.h"
#include "flight_map.h"
#include "src/drivers/sdl/lv_sdl_mouse.h"
#include "src/drivers/sdl/lv_sdl_window.h"
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    flight_ui *ui;
    flight_ui_view view;
    flight_ui_action action;
    unsigned value;
    unsigned events;
    char text[16];
    char selected_id[7];
    flight_ui_track tracks[2];
} simulation;

static void project_fixture(simulation *sim, unsigned range_tenths_nm)
{
    flight_map map;
    if (!flight_map_init(&map, 40639160, -73763940, range_tenths_nm) ||
        !flight_map_project(&map, 40.63916, -74.045,
                            &sim->tracks[1].east, &sim->tracks[1].north)) {
        fputs("Could not project the fixed aircraft fixture\n", stderr);
        exit(EXIT_FAILURE);
    }
}

static uint8_t teardown_photo[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT * 3];
static const lv_image_dsc_t edge_dsc_teardown = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB888,
               .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 3},
    .data = teardown_photo, .data_size = sizeof teardown_photo
};
extern unsigned flight_ui_test_night_builds(const flight_ui *ui);

static void dispatch(flight_ui_action action, unsigned value, const char *text, void *context)
{
    simulation *sim = context;
    sim->action = action;
    sim->value = value;
    ++sim->events;
    snprintf(sim->text, sizeof sim->text, "%s", text ? text : "");
    if (action == FLIGHT_UI_RANGE) {
        lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
        lv_obj_t *map = lv_obj_get_child(root, 0);
        if (!lv_obj_has_flag(lv_obj_get_child(map, 4), LV_OBJ_FLAG_HIDDEN)) exit(EXIT_FAILURE);
        sim->view.rain = NULL;
        sim->view.rain_status = NULL;
        project_fixture(sim, value);
    } else if (action == FLIGHT_UI_WEATHER) {
        const char *const reports[] = {
            "Fixture METAR sample", "Fixture TAF sample",
            "ATIS unavailable", "ASOS unavailable", "AWOS unavailable"
        };
        sim->view.weather = reports[value];
    } else if (action == FLIGHT_UI_TRACK) {
        snprintf(sim->selected_id, sizeof sim->selected_id, "%s", text);
        sim->view.selected_id = sim->selected_id;
        sim->view.detail = !text[0] ? NULL : !strcmp(text, "abcdef") ?
            "SIM100   |   5,200 ft\nPosition 3 s old   |   0.0 NM from home\n"
            "Ground speed   218 kt\nTrack   087 deg   |   Heading unknown\n"
            "Vertical rate   +600 ft/min\nSquawk   1243\n"
            "Registration   Unknown\nAircraft type   Unknown\nOperator   Unknown" :
            "SIM204   |   Altitude unavailable";
    } else if (action == FLIGHT_UI_FOLLOW_STOP) {
        sim->view.follow = NULL;
        sim->view.follow_id = NULL;
        sim->view.follow_waiting = false;
        sim->view.follow_last_valid = false;
        sim->view.trail = NULL;
        sim->view.trail_points = 0;
    } else if (action == FLIGHT_UI_RELOCATE) {
        sim->view.location = "Home setup requested (simulated)";
    }
    flight_ui_render(sim->ui, &sim->view);
}

static uint32_t test_tick;
static bool deterministic_clock;

static uint32_t test_clock(void)
{
    return test_tick;
}

static void pump(void)
{
    for (int i = 0; i < 4; ++i) {
        if (deterministic_clock) test_tick += 12;
        else SDL_Delay(12);
        lv_timer_handler();
    }
}

static SDL_Window *sim_window(void)
{
    SDL_Window *window = SDL_GetKeyboardFocus();
    return window ? window : SDL_GetWindowFromID(1);
}

static void capture(const char *path)
{
    SDL_Renderer *renderer = SDL_GetRenderer(sim_window());
    SDL_Surface *image = SDL_CreateRGBSurfaceWithFormat(
        0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!image || SDL_RenderReadPixels(renderer, NULL, image->format->format,
                                       image->pixels, image->pitch) ||
        SDL_SaveBMP(image, path)) {
        fprintf(stderr, "Screenshot failed: %s\n", SDL_GetError());
        exit(EXIT_FAILURE);
    }
    SDL_FreeSurface(image);
}

static void pointer_button(int x, int y, Uint32 type)
{
    SDL_Window *window = sim_window();
    SDL_Event event = {0};
    event.button.windowID = SDL_GetWindowID(window);
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
    event.type = type;
    SDL_PushEvent(&event);
    pump();
}

static void click(int x, int y)
{
    pointer_button(x, y, SDL_MOUSEBUTTONDOWN);
    pointer_button(x, y, SDL_MOUSEBUTTONUP);
}

static void scroll_report(int start_y)
{
    SDL_Event event = {0};
    event.button.windowID = SDL_GetWindowID(sim_window());
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 810;
    event.button.y = start_y;
    event.type = SDL_MOUSEBUTTONDOWN;
    SDL_PushEvent(&event);
    pump();
    for (int y = start_y - 25; y >= start_y - 150; y -= 25) {
        event = (SDL_Event){0};
        event.type = SDL_MOUSEMOTION;
        event.motion.windowID = SDL_GetWindowID(sim_window());
        event.motion.state = SDL_BUTTON_LMASK;
        event.motion.x = 810;
        event.motion.y = y;
        SDL_PushEvent(&event);
        pump();
    }
    event = (SDL_Event){0};
    event.type = SDL_MOUSEBUTTONUP;
    event.button.windowID = SDL_GetWindowID(sim_window());
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 810;
    event.button.y = start_y - 150;
    SDL_PushEvent(&event);
    pump();
}

static void expect(simulation *sim, flight_ui_action action, unsigned value,
                   const char *text, unsigned count)
{
    if (sim->events != count || sim->action != action || sim->value != value ||
        strcmp(sim->text, text)) {
        fprintf(stderr, "Expected %d/%u/%s (#%u), got %d/%u/%s (#%u)\n",
                action, value, text, count, sim->action, sim->value, sim->text, sim->events);
        exit(EXIT_FAILURE);
    }
}

static void expect_controls_at(lv_obj_t *root, bool shown, int line)
{
    const int children[] = {1, 3, 4};
    for (size_t i = 0; i < sizeof children / sizeof *children; ++i) {
        if (lv_obj_has_flag(lv_obj_get_child(root, children[i]), LV_OBJ_FLAG_HIDDEN) == shown) {
            fprintf(stderr, "Controls visibility does not match map mode (line %d)\n", line);
            exit(EXIT_FAILURE);
        }
    }
}
#define expect_controls(root, shown) expect_controls_at((root), (shown), __LINE__)

static void expect_detail(lv_obj_t *root, const char *expected)
{
    lv_obj_t *card = lv_obj_get_child(root, 5);
    lv_obj_t *body = lv_obj_get_child(card, 2);
    if (lv_obj_has_flag(card, LV_OBJ_FLAG_HIDDEN) != !expected ||
        (expected && !lv_obj_has_flag(lv_obj_get_child(root, 4), LV_OBJ_FLAG_HIDDEN)) ||
        strcmp(lv_label_get_text(lv_obj_get_child(body, 0)), expected ? expected : "")) {
        fputs("Aircraft details and weather visibility disagree with selection\n", stderr);
        exit(EXIT_FAILURE);
    }
}

enum { ICON_SAMPLE = 48 };

static void read_aircraft(int center_x, int center_y, uint32_t pixels[ICON_SAMPLE][ICON_SAMPLE])
{
    SDL_Rect area = {center_x - ICON_SAMPLE / 2, center_y - ICON_SAMPLE / 2,
                     ICON_SAMPLE, ICON_SAMPLE};
    SDL_Renderer *renderer = SDL_GetRenderer(sim_window());
    if (SDL_RenderReadPixels(renderer, &area, SDL_PIXELFORMAT_ARGB8888, pixels,
                             ICON_SAMPLE * sizeof(uint32_t))) {
        fprintf(stderr, "Could not read aircraft pixels: %s\n", SDL_GetError());
        exit(EXIT_FAILURE);
    }
}

static bool airplane_pixel(uint32_t color)
{
    return ((color >> 16) & 255) >= 210 && ((color >> 8) & 255) >= 210 && (color & 255) >= 210;
}

static void test_marker_bearings(simulation *sim)
{
    static const unsigned ranges[] = {10, 25, 50, 100, 250, 300, 400, 500, 1000};
    static const unsigned spans[] = {40, 40, 40, 40, 25, 21, 16, 13, 12};
    static const char *const names[] = {"1", "2.5", "5", "10", "25", "30", "40", "50", "100"};
    const char *capture_dir = getenv("FLIGHT_SIM_AIRCRAFT_DIR");
    lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
    lv_obj_t *map = lv_obj_get_child(root, 0);
    lv_obj_t *sweep = lv_obj_get_child_by_type(map, -1, &lv_obj_class);
    lv_obj_add_flag(sweep, LV_OBJ_FLAG_HIDDEN);
    if (!lv_obj_has_flag(lv_obj_get_child(root, 3), LV_OBJ_FLAG_HIDDEN)) click(950, 570);
    flight_ui_set_ring_color(sim->ui, FLIGHT_RING_WHITE);
    flight_ui_track track = {.id = "abcdef", .label = "SIM100", .true_heading_known = true};
    sim->view = (flight_ui_view){.tracks = &track, .track_count = 1,
                               .location = "Tucson simulator", .status = "Simulated aircraft"};
    lv_obj_t *marker = lv_obj_get_child_by_type(map, 0, &lv_button_class);
    int hit_width = lv_obj_get_width(marker), hit_height = lv_obj_get_height(marker);
    uint32_t pixels[ICON_SAMPLE][ICON_SAMPLE], north[ICON_SAMPLE][ICON_SAMPLE];
    uint32_t reference_north[ICON_SAMPLE][ICON_SAMPLE];
    for (size_t i = 0; i < sizeof ranges / sizeof *ranges; ++i) {
        flight_map projection;
        if (!flight_map_init(&projection, 32222600, -110974700, ranges[i]) ||
            !flight_map_project(&projection, 32.2226, -110.9727, &track.east, &track.north))
            exit(EXIT_FAILURE);
        flight_ui_restore(sim->ui, ranges[i], false, 0);
        track.true_heading_deg = 0;
        track.ground_track_known = true;
        track.ground_track_deg = 0;
        flight_ui_render(sim->ui, &sim->view);
        pump();
        int x = FLIGHT_UI_WIDTH / 2 + (int)(track.east * FLIGHT_UI_HEIGHT / 2);
        int y = FLIGHT_UI_HEIGHT / 2 - (int)(track.north * FLIGHT_UI_HEIGHT / 2);
        read_aircraft(x, y, north);
        if (ranges[i] == 250) memcpy(reference_north, north, sizeof reference_north);
        if (capture_dir) {
            char path[256];
            snprintf(path, sizeof path, "%s/range-%s.bmp", capture_dir, names[i]);
            capture(path);
        }
        int top = ICON_SAMPLE, bottom = -1;
        unsigned widest = 0;
        for (int row = 0; row < ICON_SAMPLE; ++row) {
            unsigned width = 0;
            for (int col = 0; col < ICON_SAMPLE; ++col) width += airplane_pixel(north[row][col]);
            if (width) {
                if (top == ICON_SAMPLE) top = row;
                bottom = row;
                if (width > widest) widest = width;
            }
        }
        lv_area_t bounds;
        lv_obj_get_coords(marker, &bounds);
        if (abs(bottom - top + 1 - (int)spans[i]) > 3 || widest < spans[i] / 2 ||
            bounds.x1 + hit_width / 2 != x || bounds.y1 + 26 != y ||
            lv_obj_get_width(marker) != hit_width || lv_obj_get_height(marker) != hit_height ||
            hit_width < 44 || hit_height < 44) {
            fprintf(stderr, "Aircraft silhouette, anchor or touch target failed at %s NM (height %d, width %u)\n",
                    names[i], bottom - top + 1, widest);
            exit(EXIT_FAILURE);
        }
        track.true_heading_deg = 0;
        track.ground_track_known = true;
        track.ground_track_deg = 90;
        flight_ui_render(sim->ui, &sim->view);
        pump();
        read_aircraft(x, y, pixels);
        unsigned reference = 0, overlap = 0, unchanged = 0;
        for (int row = 1; row < ICON_SAMPLE; ++row) {
            for (int col = 1; col < ICON_SAMPLE; ++col) {
                if (!airplane_pixel(north[row][col])) continue;
                ++reference;
                overlap += airplane_pixel(pixels[col][ICON_SAMPLE - row]);
                unchanged += airplane_pixel(pixels[row][col]);
            }
        }
        if (overlap * 10 < reference * 7 || overlap <= unchanged) {
            fprintf(stderr, "Aircraft did not rotate clockwise at %s NM (%u/%u, unchanged %u)\n",
                    names[i], overlap, reference, unchanged);
            exit(EXIT_FAILURE);
        }
        if (capture_dir) {
            char path[256];
            snprintf(path, sizeof path, "%s/rotate-%s.bmp", capture_dir, names[i]);
            capture(path);
        }
    }
    /* The smallest visual aircraft still uses the full touch target. */
    unsigned before = sim->events;
    click(FLIGHT_UI_WIDTH / 2 + 32, FLIGHT_UI_HEIGHT / 2 + 9);
    expect(sim, FLIGHT_UI_TRACK, 0, "abcdef", before + 1);
    click(950, 570);
    track.true_heading_known = false;
    track.ground_track_deg = 180;
    flight_ui_restore(sim->ui, 250, false, 0);
    flight_ui_render(sim->ui, &sim->view);
    pump();
    lv_obj_t *name = lv_obj_get_child(marker, 0);
    if (strcmp(lv_label_get_text(name), "SIM100")) exit(EXIT_FAILURE);
    int x = FLIGHT_UI_WIDTH / 2 + (int)(track.east * FLIGHT_UI_HEIGHT / 2);
    int y = FLIGHT_UI_HEIGHT / 2 - (int)(track.north * FLIGHT_UI_HEIGHT / 2);
    read_aircraft(x, y, pixels);
    unsigned matched = 0, reference = 0;
    for (int row = 1; row < ICON_SAMPLE; ++row) {
        for (int col = 1; col < ICON_SAMPLE; ++col) {
            if (!airplane_pixel(reference_north[row][col])) continue;
            ++reference;
            matched += airplane_pixel(pixels[ICON_SAMPLE - row][ICON_SAMPLE - col]);
        }
    }
    if (!reference || matched * 10 < reference * 7) {
        fputs("Ground track did not rotate the airplane when heading was missing\n", stderr);
        exit(EXIT_FAILURE);
    }
    /* A nonzero heading must still rotate the marker when track is unavailable. */
    track.ground_track_known = false;
    track.true_heading_known = true;
    track.true_heading_deg = 180;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    read_aircraft(x, y, pixels);
    matched = 0;
    for (int row = 1; row < ICON_SAMPLE; ++row) {
        for (int col = 1; col < ICON_SAMPLE; ++col) {
            if (airplane_pixel(reference_north[row][col]))
                matched += airplane_pixel(pixels[ICON_SAMPLE - row][ICON_SAMPLE - col]);
        }
    }
    if (matched * 10 < reference * 7) {
        fputs("Heading fallback did not rotate the airplane\n", stderr);
        exit(EXIT_FAILURE);
    }
    track.true_heading_known = false;
    flight_ui_set_ring_color(sim->ui, FLIGHT_RING_AMBER);
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (strcmp(lv_label_get_text(name), "SIM100 ?")) exit(EXIT_FAILURE);
    /* Use the brightest possible photo and its night rendering. The
       palette fill and the black outline must survive both backgrounds. */
    static uint16_t bright[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT];
    memset(bright, 255, sizeof bright);
    const lv_image_dsc_t backing = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 2},
        .data = (const uint8_t *)bright, .data_size = sizeof bright
    };
    sim->view.photo = &backing;
    flight_ui_restore(sim->ui, 250, true, 0);
    for (unsigned dark = 0; dark <= 1; ++dark) {
        sim->view.darkness = dark ? LV_OPA_90 : LV_OPA_TRANSP;
        flight_ui_render(sim->ui, &sim->view);
        pump();
        read_aircraft(x, y, pixels);
        const uint32_t center = pixels[ICON_SAMPLE / 2][ICON_SAMPLE / 2];
        bool dark_outline = false;
        for (int dx = 3; dx <= 5; ++dx) {
            uint32_t edge = pixels[ICON_SAMPLE / 2 - 7][ICON_SAMPLE / 2 + dx];
            if ((edge & 0xffffffu) < 0x181818u) dark_outline = true;
        }
        if (((center >> 16) & 255) < 210 || ((center >> 8) & 255) < 150 ||
            (center & 255) > 130 || (dark == 0 && !dark_outline)) {
            fputs("Aircraft color or outline lost contrast against the photo\n", stderr);
            exit(EXIT_FAILURE);
        }
    }
    sim->view.photo = NULL;
    flight_ui_render(sim->ui, &sim->view);
    lv_obj_remove_flag(sweep, LV_OBJ_FLAG_HIDDEN);
    sim->view.tracks = sim->tracks;
    sim->view.track_count = 2;
}

static void test(simulation *sim)
{
    lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
    expect_controls(root, false);
    lv_obj_t *map = lv_obj_get_child(root, 0);
    lv_obj_t *outer_ring = lv_obj_get_child(map, 7);
    lv_obj_t *west_marker = lv_obj_get_child(map, -1);
    lv_area_t ring_before, ring_after, marker_before, marker_after;
    lv_obj_get_coords(outer_ring, &ring_before);
    lv_obj_get_coords(west_marker, &marker_before);
    const char *range_25_capture = getenv("FLIGHT_SIM_RADAR_25");
    const char *range_50_capture = getenv("FLIGHT_SIM_RADAR_50");
    if (range_25_capture) capture(range_25_capture);
    /* Weather radar can be enabled directly from the bare map. */
    lv_obj_t *rain_button = lv_obj_get_child(root, 7);
    lv_obj_t *rain_label = lv_obj_get_child(rain_button, 0);
    if (!lv_obj_is_visible(rain_button) ||
        strcmp(lv_label_get_text(rain_label), "Weather radar\nOff"))
        exit(EXIT_FAILURE);
    /* Exercise the precipitation controls with a bounded synthetic overlay. */
    static uint32_t rain_pixels[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT];
    static const lv_image_dsc_t rain = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 4},
        .data_size = sizeof rain_pixels, .data = (const uint8_t *)rain_pixels
    };
    lv_obj_t *layer = lv_obj_get_child(map, 4);
    click(800, 570);
    if (!flight_ui_rain_enabled(sim->ui) || sim->events ||
        strcmp(lv_label_get_text(rain_label), "Weather radar\nOn (45%)"))
        exit(EXIT_FAILURE);
    expect_controls(root, false);
    click(950, 570);
    expect_controls(root, true);
    lv_obj_t *mode_label = lv_obj_get_child(lv_obj_get_child(lv_obj_get_child(root, 3), 1), 0);
    if (strcmp(lv_label_get_text(mode_label), "Map: Radar")) exit(EXIT_FAILURE);
    sim->view.rain = &rain;
    sim->view.map_status = FLIGHT_PHOTO_CREDIT " | NASA VIIRS";
    sim->view.rain_status = "RainViewer.com | Radar 23:59 UTC | STALE | Blank may mean no coverage";
    flight_ui_render(sim->ui, &sim->view);
    pump();
    /* Keep the timestamp between map credit and the movable inspector. */
    /* The restyle appends four chrome children (top bar, bottom bar, banner, legend). */
    lv_obj_t *caption = lv_obj_get_child(root, -12);
    lv_area_t bounds, credit;
    lv_obj_get_coords(caption, &bounds);
    lv_obj_get_coords(lv_obj_get_child(root, 2), &credit);
    if (!lv_obj_is_visible(caption) || !lv_obj_check_type(caption, &lv_label_class) ||
        strcmp(lv_label_get_text(caption), sim->view.rain_status) ||
        bounds.y1 <= credit.y2 || bounds.y2 >= 112 || bounds.x2 >= 620) {
        fprintf(stderr, "Radar caption outside safe strip y=%d..%d credit ends %d\n",
                bounds.y1, bounds.y2, credit.y2);
        exit(EXIT_FAILURE);
    }
    if (lv_obj_has_flag(layer, LV_OBJ_FLAG_HIDDEN) || lv_image_get_src(layer) != &rain)
        exit(EXIT_FAILURE);
    click(800, 570);
    if (lv_obj_get_style_image_opa(layer, 0) != 191 ||
        strcmp(lv_label_get_text(rain_label), "Weather radar\nOn (75%)"))
        exit(EXIT_FAILURE);
    click(85, 570);
    if (!lv_obj_has_flag(layer, LV_OBJ_FLAG_HIDDEN)) exit(EXIT_FAILURE);
    click(800, 570);
    if (flight_ui_rain_enabled(sim->ui) || lv_image_get_src(layer) ||
        strcmp(lv_label_get_text(rain_label), "Weather radar\nOff"))
        exit(EXIT_FAILURE);
    expect(sim, FLIGHT_UI_RANGE, 300, "", 1);
    lv_obj_get_coords(outer_ring, &ring_after);
    lv_obj_get_coords(west_marker, &marker_after);
    int width = FLIGHT_UI_WIDTH < FLIGHT_UI_HEIGHT ? FLIGHT_UI_WIDTH : FLIGHT_UI_HEIGHT;
    int west_25 = (FLIGHT_UI_WIDTH - marker_before.x1 - marker_before.x2 - 1) / 2;
    int west_50 = (FLIGHT_UI_WIDTH - marker_after.x1 - marker_after.x2 - 1) / 2;
    if (ring_before.x2 - ring_before.x1 + 1 != width ||
        ring_before.y2 - ring_before.y1 + 1 != width ||
        ring_before.x1 != ring_after.x1 || ring_before.x2 != ring_after.x2 ||
        ring_before.y1 != ring_after.y1 || ring_before.y2 != ring_after.y2 ||
        west_50 <= 0 || abs(5 * west_25 - 6 * west_50) > 6) {
        fputs("Range change must reproject aircraft and keep the largest ring fixed\n", stderr);
        exit(EXIT_FAILURE);
    }
    if (range_50_capture) {
        click(950, 570);
        capture(range_50_capture);
        click(950, 570);
    }
    click(205, 570);
    expect(sim, FLIGHT_UI_MODE, 1, "", 2);
    if (flight_ui_rain_enabled(sim->ui) || strcmp(lv_label_get_text(mode_label), "Map: Photo"))
        exit(EXIT_FAILURE);
    click(310, 570);
    expect(sim, FLIGHT_UI_THEME, 1, "", 3);
    /* A refresh can reuse a marker slot while a finger is down. */
    flight_ui_track original = sim->tracks[0];
    pointer_button(512, 300, SDL_MOUSEBUTTONDOWN);
    sim->tracks[0] = (flight_ui_track){.id = "123456", .label = "SIM300"};
    flight_ui_render(sim->ui, &sim->view);
    pointer_button(512, 300, SDL_MOUSEBUTTONUP);
    expect(sim, FLIGHT_UI_THEME, 1, "", 3);
    pointer_button(512, 300, SDL_MOUSEBUTTONDOWN);
    sim->view.track_count = 0;
    flight_ui_render(sim->ui, &sim->view);
    sim->view.track_count = 2;
    sim->tracks[0] = original;
    flight_ui_render(sim->ui, &sim->view);
    pointer_button(512, 300, SDL_MOUSEBUTTONUP);
    expect(sim, FLIGHT_UI_THEME, 1, "", 3);
    /* The same aircraft remains selectable across ordinary redraws. */
    pointer_button(512, 300, SDL_MOUSEBUTTONDOWN);
    flight_ui_render(sim->ui, &sim->view);
    pointer_button(512, 300, SDL_MOUSEBUTTONUP);
    expect(sim, FLIGHT_UI_TRACK, 0, "abcdef", 4);
    expect_detail(root, sim->view.detail);
    char long_detail[1024] = {0};
    for (unsigned i = 0; i < 30; ++i) strcat(long_detail, "Test aircraft detail line\n");
    sim->view.detail = long_detail;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    scroll_report(390);
    lv_obj_t *card = lv_obj_get_child(root, 5);
    lv_obj_t *body = lv_obj_get_child(card, 2);
    if (lv_obj_get_scroll_y(body) < 50) {
        fputs("Aircraft details did not scroll\n", stderr);
        exit(EXIT_FAILURE);
    }
    /* Even a stale detail string cannot survive loss of its matching marker. */
    sim->view.track_count = 0;
    flight_ui_render(sim->ui, &sim->view);
    expect_detail(root, NULL);
    sim->view.track_count = 2;
    sim->view.selected_id = NULL;
    sim->view.detail = NULL;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    expect_detail(root, NULL);
    for (unsigned i = 0; i < 5; ++i) {
        click(670 + 72 * i, 236);
        expect(sim, FLIGHT_UI_WEATHER, i, "", 5 + i);
    }
    char long_report[1024] = {0};
    for (unsigned i = 0; i < 30; ++i)
        strcat(long_report, "Test weather report line\n");
    sim->view.weather = long_report;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    scroll_report(515);
    lv_area_t viewport;
    lv_obj_get_coords(map, &viewport);
    if (viewport.x1 != 0 || viewport.y1 != 0 ||
        viewport.x2 != FLIGHT_UI_WIDTH - 1 || viewport.y2 != FLIGHT_UI_HEIGHT - 1) {
        fputs("Map does not cover the framebuffer\n", stderr);
        exit(EXIT_FAILURE);
    }
    lv_obj_t *sidebar = lv_obj_get_child(root, 4);
    lv_obj_t *report = lv_obj_get_child(sidebar, -1);
    if (lv_obj_get_scroll_y(report) < 50) {
        fputs("Weather report did not scroll\n", stderr);
        exit(EXIT_FAILURE);
    }
    sim->view.weather = "AWOS unavailable";
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_get_scroll_y(report) != 0) {
        fputs("Shorter report is still scrolled out of view\n", stderr);
        exit(EXIT_FAILURE);
    }
    click(667, 178);
    /* Touch the LVGL keyboard itself to enter QWER. */
    for (unsigned i = 0; i < 4; ++i) click(487 + 46 * i, 377);
    click(919, 182);
    expect(sim, FLIGHT_UI_STATION, 0, "QWER", 10);
    click(495, 570);
    click(353, 340);
    expect(sim, FLIGHT_UI_STATION, 0, "QWER", 10);
    click(495, 570);
    click(637, 340);
    expect(sim, FLIGHT_UI_RELOCATE, 0, "", 11);
    sim->view = (flight_ui_view){.status = "Network unavailable",
                                .map_status = "Onboard map cache unavailable"};
    flight_ui_render(sim->ui, &sim->view);
    click(512, 300);
    expect(sim, FLIGHT_UI_RELOCATE, 0, "", 11);
    click(950, 570);
    expect_controls(root, false);
    click(950, 570);
    expect_controls(root, true);
    click(950, 570);
    expect_controls(root, false);
    static const uint8_t tiny_pixel[] = {0, 0, 0};
    static const lv_image_dsc_t tiny_photo = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB888,
                   .w = 1, .h = 1, .stride = 3},
        .data = tiny_pixel, .data_size = sizeof tiny_pixel
    };
    sim->view.photo = &tiny_photo;
    flight_ui_render(sim->ui, &sim->view);
    lv_obj_t *photo = lv_obj_get_child(map, 0);
    lv_obj_t *status = lv_obj_get_child(root, 2);
    if (lv_image_get_src(photo) || strcmp(lv_label_get_text(status), "Full-resolution photo unavailable")) {
        fputs("Undersized imagery did not fall back to radar\n", stderr);
        exit(EXIT_FAILURE);
    }

    /* Imagery that is not on screen must never be credited. */
    flight_ui_view saved_view = sim->view;
    sim->view.photo = NULL;
    sim->view.map_status = FLIGHT_PHOTO_CREDIT " | NASA VIIRS";
    flight_ui_render(sim->ui, &sim->view);
    if (strstr(lv_label_get_text(status), "Sentinel") || strstr(lv_label_get_text(status), "Copernicus")) {
        fputs("Fallback map status credits imagery that is not shown\n", stderr);
        exit(EXIT_FAILURE);
    }
    /* Night lights are upsampled smoothly once: a hard 8x8 block edge must not survive as a step. */
    {
        char lights_path[64], lights_file[48];
        snprintf(lights_file, sizeof lights_file, "/tmp/flight_sim_lights_%d.png", (int)getpid());
        snprintf(lights_path, sizeof lights_path, "S:%s", lights_file);
        /* 128x75 RGBA PNG: black field with a hard-edged white 32x35 block (generated once, 6 KiB budget). */
        static const uint8_t lights_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x4b,
    0x08, 0x06, 0x00, 0x00, 0x00, 0xb8, 0x11, 0x8f, 0xbc, 0x00, 0x00, 0x00,
    0xaa, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0xed, 0xdd, 0xc1, 0x09, 0xc0,
    0x30, 0x0c, 0x04, 0xc1, 0xbb, 0x90, 0xfe, 0x5b, 0x96, 0xab, 0x08, 0x26,
    0xf6, 0x4c, 0x07, 0x32, 0x8b, 0x5e, 0x02, 0x37, 0xc9, 0x84, 0x6b, 0x3d,
    0x9e, 0x40, 0x00, 0x08, 0x00, 0x01, 0x20, 0x00, 0x04, 0x80, 0x00, 0x10,
    0x00, 0x02, 0x40, 0x00, 0x08, 0x00, 0x01, 0x20, 0x00, 0x04, 0x80, 0x00,
    0x10, 0x00, 0x02, 0x40, 0x00, 0x08, 0x80, 0x53, 0xbc, 0x7f, 0x1f, 0x60,
    0x66, 0xef, 0x49, 0x63, 0x5b, 0x1b, 0x00, 0x01, 0x20, 0x00, 0x04, 0x80,
    0x00, 0x10, 0x00, 0x02, 0x40, 0x00, 0x08, 0x00, 0x01, 0x20, 0x00, 0x04,
    0x80, 0x00, 0x10, 0x00, 0x02, 0x40, 0x00, 0x08, 0x00, 0x01, 0x20, 0x00,
    0x04, 0x80, 0x00, 0x10, 0x00, 0x02, 0x40, 0x00, 0x08, 0x00, 0x01, 0x20,
    0x00, 0x04, 0x80, 0x00, 0x10, 0x00, 0x02, 0x40, 0x00, 0x08, 0x00, 0x01,
    0xf0, 0x91, 0xc6, 0xb7, 0x71, 0x36, 0x00, 0x02, 0x40, 0x00, 0x08, 0x00,
    0x01, 0x20, 0x00, 0x04, 0x80, 0x00, 0x10, 0x00, 0x02, 0x40, 0x00, 0x08,
    0x00, 0x01, 0x20, 0x00, 0x04, 0x80, 0x00, 0x10, 0x00, 0x02, 0x40, 0x00,
    0x9c, 0x60, 0x01, 0x69, 0xc4, 0x05, 0x95, 0x5f, 0xa2, 0x44, 0xbf, 0x00,
    0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82
        };
        FILE *file = fopen(lights_file, "wb");
        if (!file || fwrite(lights_png, sizeof lights_png, 1, file) != 1 || fclose(file)) {
            fputs("Could not write the lights fixture\n", stderr);
            exit(EXIT_FAILURE);
        }
        sim->view.lights = lights_path;
        flight_ui_render(sim->ui, &sim->view);
        /* The lights layer is moved to the foreground at creation, so find it by its smoothed buffer. */
        const lv_image_dsc_t *smooth = NULL;
        for (uint32_t i = 0; i < lv_obj_get_child_count(map); ++i) {
            lv_obj_t *child = lv_obj_get_child(map, (int32_t)i);
            if (!lv_obj_check_type(child, &lv_image_class)) continue;
            const void *src = lv_image_get_src(child);
            if (src && lv_image_src_get_type(src) == LV_IMAGE_SRC_VARIABLE &&
                ((const lv_image_dsc_t *)src)->header.w == FLIGHT_UI_WIDTH &&
                ((const lv_image_dsc_t *)src)->header.h == FLIGHT_UI_HEIGHT &&
                ((const lv_image_dsc_t *)src)->header.cf == LV_COLOR_FORMAT_ARGB8888 &&
                lv_image_get_blend_mode(child) == LV_BLEND_MODE_ADDITIVE)
                smooth = src;
        }
        remove(lights_file);
        if (!smooth || lv_image_src_get_type(smooth) != LV_IMAGE_SRC_VARIABLE ||
            smooth->header.w != FLIGHT_UI_WIDTH || smooth->header.h != FLIGHT_UI_HEIGHT) {
            fputs("Night lights were not upsampled to the map size\n", stderr);
            exit(EXIT_FAILURE);
        }
        const uint8_t *row = smooth->data + 300 * smooth->header.stride;
        int largest_step = 0;
        for (int x = 1; x < FLIGHT_UI_WIDTH; ++x) {
            int step = abs((int)row[x * 4] - (int)row[(x - 1) * 4]);
            if (step > largest_step) largest_step = step;
        }
        if (row[50 * 4] != 0 || row[512 * 4] < 240 || largest_step < 4 || largest_step > 32) {
            fprintf(stderr, "Night lights are not smooth: edge %d, outside %u, inside %u\n",
                    largest_step, row[50 * 4], row[512 * 4]);
            exit(EXIT_FAILURE);
        }
    }
    /* Night composite keeps the day photo's edge detail: a hard vertical edge in the day image must
       still be a strong step on the night screen. The old black-overlay night dimmed it to ~16 %. */
    {
        static uint8_t edge_photo[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT * 3];
        for (int y = 0; y < FLIGHT_UI_HEIGHT; ++y)
            for (int x = 0; x < FLIGHT_UI_WIDTH; ++x) {
                uint8_t v = x < 800 ? 50 : 210; /* stored B,G,R */
                uint8_t *p = edge_photo + ((size_t)y * FLIGHT_UI_WIDTH + x) * 3;
                p[0] = p[1] = p[2] = v;
            }
        static const lv_image_dsc_t edge_dsc = {
            .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB888,
                       .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 3},
            .data = edge_photo, .data_size = sizeof edge_photo
        };
        flight_ui_restore(sim->ui, 250, true, 1);
        sim->view.photo = &edge_dsc;
        sim->view.lights = NULL;
        sim->view.darkness = 237;
        sim->view.lights_opacity = 235;
        flight_ui_render(sim->ui, &sim->view);
        pump();
        /* Row 40 is above the range rings and labels. */
        uint32_t line[64];
        SDL_Rect area = {800 - 32, 40, 64, 1};
        SDL_Renderer *renderer = SDL_GetRenderer(sim_window());
        if (SDL_RenderReadPixels(renderer, &area, SDL_PIXELFORMAT_ARGB8888, line, sizeof line)) {
            fputs("Could not read night composite pixels\n", stderr);
            exit(EXIT_FAILURE);
        }
        int left = 0, right = 0;
        for (int i = 8; i < 28; ++i) left += (int)((line[i] >> 16) & 255) + (int)((line[i] >> 8) & 255) + (int)(line[i] & 255);
        for (int i = 36; i < 56; ++i) right += (int)((line[i] >> 16) & 255) + (int)((line[i] >> 8) & 255) + (int)(line[i] & 255);
        const int step = (right - left) / 20 / 3;
        /* Night must also read as night: the dark side stays dim and blue-shifted. */
        const int dark_r = (int)((line[16] >> 16) & 255), dark_b = (int)(line[16] & 255);
        if (step < 45 || dark_b <= dark_r || left / 60 > 90) {
            fprintf(stderr, "Night composite lost day edge detail or night look: step %d, dark R %d B %d, left %d\n",
                    step, dark_r, dark_b, left / 60);
            exit(EXIT_FAILURE);
        }
        printf("Night composite edge step %d (day edge 160), dark side R %d B %d\n", step, dark_r, dark_b);
        /* Returning to day shows the plain photo again. */
        sim->view.darkness = 0;
        sim->view.lights_opacity = 0;
        flight_ui_render(sim->ui, &sim->view);
        pump();
        if (SDL_RenderReadPixels(renderer, &area, SDL_PIXELFORMAT_ARGB8888, line, sizeof line) ||
            ((line[16] >> 16) & 255) < 45 || ((line[16] >> 16) & 255) > 55) {
            fputs("Day photo was not restored after night\n", stderr);
            exit(EXIT_FAILURE);
        }
    }
    /* A failed night composite build is latched: a JPEG that ends partway through must not be
       decoded and re-allocated on every render; a changed input allows one new attempt. */
    {
        static const uint8_t truncated_jpeg[] = {
0xff,0xd8,0xff,0xe0,0x00,0x10,0x4a,0x46,0x49,0x46,0x00,0x01,0x01,0x00,0x00,0x01,0x00,0x01,0x00,0x00,0xff,0xdb,0x00,0x43,0x00,0x50,0x37,0x3c,0x46,0x3c,0x32,0x50,0x46,0x41,0x46,0x5a,0x55,0x50,0x5f,0x78,0xc8,0x82,0x78,0x6e,0x6e,0x78,0xf5,0xaf,0xb9,0x91,0xc8,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xdb,0x00,0x43,0x01,0x55,0x5a,0x5a,0x78,0x69,0x78,0xeb,0x82,0x82,0xeb,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xc0,0x00,0x11,0x08,0x02,0x58,0x04,0x00,0x03,0x01,0x22,0x00,0x02,0x11,0x01,0x03,0x11,0x01,0xff,0xc4,0x00,0x1f,0x00,0x00,0x01,0x05,0x01,0x01,0x01,0x01,0x01,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0xff,0xc4,0x00,0xb5,0x10,0x00,0x02,0x01,0x03,0x03,0x02,0x04,0x03,0x05,0x05,0x04,0x04,0x00,0x00,0x01,0x7d,0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa,0xff,0xc4,0x00,0x1f,0x01,0x00,0x03,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0xff,0xc4,0x00,0xb5,0x11,0x00,0x02,0x01,0x02,0x04,0x04,0x03,0x04,0x07,0x05,0x04,0x04,0x00,0x01,0x02,0x77,0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa,0xff,0xda,0x00,0x0c,0x03,0x01,0x00,0x02,0x11,0x03,0x11,0x00,0x3f,0x00,0x65,0x14,0x51,0x48,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a,0x28,0xa0,0x02,0x8a

        };
        char trunc_file[64], trunc_path[72];
        snprintf(trunc_file, sizeof trunc_file, "/tmp/flight_sim_trunc_%d.jpg", (int)getpid());
        snprintf(trunc_path, sizeof trunc_path, "S:%s", trunc_file);
        FILE *file = fopen(trunc_file, "wb");
        if (!file || fwrite(truncated_jpeg, sizeof truncated_jpeg, 1, file) != 1 || fclose(file)) {
            fputs("Could not write the truncated JPEG fixture\n", stderr);
            exit(EXIT_FAILURE);
        }
        flight_ui_restore(sim->ui, 250, true, 1);
        sim->view.photo = trunc_path;
        sim->view.lights = NULL;
        sim->view.darkness = 237;
        sim->view.lights_opacity = 0;
        const unsigned before = flight_ui_test_night_builds(sim->ui);
        for (int i = 0; i < 5; ++i) {
            flight_ui_render(sim->ui, &sim->view);
            pump();
        }
        const unsigned attempts = flight_ui_test_night_builds(sim->ui) - before;
        lv_obj_t *photo_widget = lv_obj_get_child(map, 0);
        const bool fallback = lv_image_get_src(photo_widget) &&
                              lv_image_src_get_type(lv_image_get_src(photo_widget)) == LV_IMAGE_SRC_FILE;
        sim->view.darkness = 200; /* an input change allows exactly one new attempt */
        flight_ui_render(sim->ui, &sim->view);
        flight_ui_render(sim->ui, &sim->view);
        const unsigned after_change = flight_ui_test_night_builds(sim->ui) - before - attempts;
        remove(trunc_file);
        if (attempts != 1 || after_change != 1 || !fallback) {
            fprintf(stderr, "Failed night build not latched: attempts %u, after change %u, fallback %d\n",
                    attempts, after_change, fallback);
            exit(EXIT_FAILURE);
        }
        printf("Night composite failure latch: %u attempt over 5 renders, %u after input change\n",
               attempts, after_change);
    }
    /* Teardown while the night composite buffer is live (the photo widget points at it). */
    {
        flight_ui_restore(sim->ui, 250, true, 1);
        sim->view.photo = &edge_dsc_teardown;
        sim->view.lights = NULL;
        sim->view.darkness = 237;
        flight_ui_render(sim->ui, &sim->view);
        pump();
        flight_ui *fresh = flight_ui_create(lv_screen_active(), dispatch, sim);
        if (!fresh) exit(EXIT_FAILURE);
        flight_ui_restore(fresh, 250, true, 1);
        flight_ui_view v = sim->view;
        flight_ui_render(fresh, &v);
        flight_ui_destroy(fresh); /* ASAN catches a use-after-free of the photo widget here */
    }
    sim->view = saved_view;
    flight_ui_render(sim->ui, &sim->view);

    const char *capture_path = getenv("FLIGHT_SIM_SCREENSHOT");
    const char *aerial = getenv("FLIGHT_SIM_AERIAL");
    const char *lights = getenv("FLIGHT_SIM_LIGHTS");
    if (capture_path) {
        static const flight_ui_track photo_tracks[] = {
            {.id = "abcdef", .label = "SIM100", .true_heading_deg = 40, .true_heading_known = true},
            {.id = "bcdef0", .label = "SIM204", .east = -0.82f, .north = -0.38f,
             .ground_track_deg = 260, .ground_track_known = true}
        };
        sim->view.tracks = photo_tracks;
        sim->view.track_count = sizeof photo_tracks / sizeof *photo_tracks;
        sim->view.traffic = "2 simulated aircraft";
        sim->view.weather = "AWOS unavailable\nSimulator fixture";
        const char *range_env = getenv("FLIGHT_SIM_RANGE");
        unsigned radius = range_env ? (unsigned)atoi(range_env) : 25;
        flight_ui_restore(sim->ui, radius * 10, true, 1);
        sim->view.status = "Photo fixture from public imagery";
        sim->view.location = "New York area";
        sim->view.map_status = FLIGHT_PHOTO_CREDIT " | NASA VIIRS";
        sim->view.photo = aerial;
        sim->view.lights = lights;
        bool twilight = getenv("FLIGHT_SIM_TWILIGHT") != NULL;
        sim->view.darkness = twilight ? 100 : 0;
        sim->view.lights_opacity = twilight ? 88 : 0;
        if (aerial) {
            lv_image_header_t header;
            if (lv_image_decoder_get_info(aerial, &header) != LV_RESULT_OK ||
                header.w != FLIGHT_UI_WIDTH || header.h != FLIGHT_UI_HEIGHT) exit(EXIT_FAILURE);
        }
        if (lights) {
            lv_image_header_t header;
            unsigned scale = radius == 10 ? 8 : radius == 25 ? 4 : radius == 50 ? 2 : 1;
            if (lv_image_decoder_get_info(lights, &header) != LV_RESULT_OK ||
                header.w != FLIGHT_UI_WIDTH / scale ||
                header.h != FLIGHT_UI_HEIGHT / scale) exit(EXIT_FAILURE);
        }
        flight_ui_render(sim->ui, &sim->view);
        pump();
        if (aerial && (!lv_image_get_src(photo) || lv_obj_has_flag(photo, LV_OBJ_FLAG_HIDDEN))) {
            fputs("Native-resolution photo is not visible\n", stderr);
            exit(EXIT_FAILURE);
        }
        expect_controls(root, false);
        capture(capture_path);
        click(512, 300);
        expect(sim, FLIGHT_UI_TRACK, 0, "abcdef", 12);
        expect_detail(root, sim->view.detail);
        click(940, 144);
        expect(sim, FLIGHT_UI_TRACK, 0, "", 13);
        /* A plane tap shows only the details panel; controls stay hidden. */
        expect_controls(root, false);
    }
    for (int i = 5; i <= 7; ++i) { /* +1: FC-25 sectional sits after the rain layer */
        if (lv_obj_has_flag(lv_obj_get_child(map, i), LV_OBJ_FLAG_HIDDEN)) {
            fputs("Range rings must remain visible with the satellite imagery\n", stderr);
            exit(EXIT_FAILURE);
        }
    }
    if (!capture_path) click(950, 570);
    unsigned events_before = sim->events;
    click(668, 570);
    static const uint32_t colors[] = {0xffffff, 0x55eaff, 0x8cff7e, 0xffc45b};
    for (unsigned color = 0; color < FLIGHT_RING_COLOR_COUNT; ++color) {
        click(343 + 112 * color, 295);
        expect(sim, FLIGHT_UI_RING_COLOR, color, "", events_before + color + 1);
        if (!lv_color_eq(lv_obj_get_style_border_color(outer_ring, 0), lv_color_hex(colors[color]))) {
            fputs("Ring color choice did not update the map\n", stderr);
            exit(EXIT_FAILURE);
        }
    }
    /* D16: "Use custom" applies the HSV picker (defaults to white) and clears presets. */
    click(362, 545);
    expect(sim, FLIGHT_UI_RING_RGB, 0xffffff, "", events_before + FLIGHT_RING_COLOR_COUNT + 1);
    flight_ui_set_ring_rgb(sim->ui, 0x3366cc);
    if (!lv_color_eq(lv_obj_get_style_border_color(outer_ring, 0), lv_color_hex(0x3366cc))) {
        fputs("Custom ring color did not update the map\n", stderr);
        exit(EXIT_FAILURE);
    }
    flight_ui_set_ring_color(sim->ui, FLIGHT_RING_AMBER);
    if (!lv_color_eq(lv_obj_get_style_border_color(outer_ring, 0), lv_color_hex(colors[FLIGHT_RING_AMBER]))) {
        fputs("Preset after custom color did not restore the map\n", stderr);
        exit(EXIT_FAILURE);
    }
    const char *settings_capture = getenv("FLIGHT_SIM_RING_SETTINGS");
    if (settings_capture) capture(settings_capture);
    click(671, 345);
    click(950, 570);
    expect_controls(root, false);
    const char *rings_capture = getenv("FLIGHT_SIM_RING_MAP");
    if (rings_capture) capture(rings_capture);
    flight_ui_set_ring_color(sim->ui, FLIGHT_RING_CYAN);
    if (!lv_color_eq(lv_obj_get_style_border_color(outer_ring, 0), lv_color_hex(colors[FLIGHT_RING_CYAN])))
        exit(EXIT_FAILURE);
    flight_ui_set_ring_color(sim->ui, FLIGHT_RING_COLOR_COUNT);
    if (!lv_color_eq(lv_obj_get_style_border_color(outer_ring, 0), lv_color_hex(colors[FLIGHT_RING_WHITE])))
        exit(EXIT_FAILURE);
    /* Open from the bare map, change tracks, move east and close on the left. */
    flight_ui_restore(sim->ui, 250, false, 0);
    flight_ui_set_ring_color(sim->ui, FLIGHT_RING_CYAN);
    project_fixture(sim, 250);
    sim->view = (flight_ui_view){.tracks = sim->tracks, .track_count = 2,
        .location = "New York area", .status = "Simulator fixture",
        .traffic = "Simulator   |   oldest position 5 s\n2 positions\nSynthetic data"};
    flight_ui_render(sim->ui, &sim->view);
    pump();
    events_before = sim->events;
    click(512, 300);
    expect(sim, FLIGHT_UI_TRACK, 0, "abcdef", events_before + 1);
    expect_detail(root, sim->view.detail);
    if (lv_obj_get_scroll_y(body)) exit(EXIT_FAILURE);
    const char *detail_capture = getenv("FLIGHT_SIM_DETAIL");
    pump();
    if (detail_capture) capture(detail_capture);
    click(512 - west_25, 300);
    expect(sim, FLIGHT_UI_TRACK, 0, "bcdef0", events_before + 2);
    expect_detail(root, sim->view.detail);
    sim->tracks[1].east = 0.8f;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_get_x(card) != 16 || !lv_obj_has_state(west_marker, LV_STATE_CHECKED))
        exit(EXIT_FAILURE);
    flight_ui_set_ring_color(sim->ui, FLIGHT_RING_AMBER);
    pump();
    uint32_t selection_pixels[ICON_SAMPLE][ICON_SAMPLE];
    read_aircraft(752, 300, selection_pixels);
    unsigned amber = 0;
    for (int dx = 14; dx <= 16; ++dx) {
        uint32_t color = selection_pixels[ICON_SAMPLE / 2][ICON_SAMPLE / 2 + dx];
        if (((color >> 16) & 255) >= 215 && ((color >> 8) & 255) >= 150 &&
            (color & 255) <= 130) ++amber;
    }
    if (!amber || lv_obj_get_style_border_width(west_marker, 0) != 0) {
        fputs("Selection must use an accent halo without a rectangular border\n", stderr);
        exit(EXIT_FAILURE);
    }
    /* East/west jitter should not move Close out from under the finger when
     * the selected marker is clear of both possible card locations. */
    /* Right by default; left only when the plane would be under the right panel. */
    /* Marker half-width is 47 px: overlap begins above east 61/300;
     * return hysteresis ends at 45/300. Exercise both sides of each threshold. */
    const float positions[] = {0.30f, 0.20f, 0.14f, -0.19f, 0.20f, 0.30f};
    const int sides[] = {16, 16, 620, 620, 620, 16};
    for (size_t i = 0; i < sizeof positions / sizeof positions[0]; ++i) {
        sim->tracks[1].east = positions[i];
        flight_ui_render(sim->ui, &sim->view);
        pump();
        if (lv_obj_get_x(card) != sides[i]) {
            fprintf(stderr, "Inspector changed sides incorrectly at east %.2f\n", positions[i]);
            exit(EXIT_FAILURE);
        }
    }
    /* Previous-range photo positions must not retain a hidden selection. */
    float edge = (float)FLIGHT_UI_WIDTH / FLIGHT_UI_HEIGHT;
    if (!flight_ui_in_view(edge, 1, true) || flight_ui_in_view(edge + 0.01f, 0, true) ||
        flight_ui_in_view(0, -1.01f, true) || flight_ui_in_view(0.9f, 0.9f, false))
        exit(EXIT_FAILURE);
    pointer_button(340, 145, SDL_MOUSEBUTTONDOWN);
    sim->tracks[1].east = 0.17f;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    sim->tracks[1].east = -0.19f;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_get_x(card) != 16) { fputs("Close moved during press\n", stderr); exit(EXIT_FAILURE); }
    pointer_button(340, 145, SDL_MOUSEBUTTONUP);
    expect(sim, FLIGHT_UI_TRACK, 0, "", events_before + 3);
    expect_detail(root, NULL);
    expect_controls(root, false);
    /* The same aircraft is visible with imagery and must disappear when the
       requested Photo view falls back to radar. */
    static const uint8_t full_pixels[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT * 2];
    static const lv_image_dsc_t full_photo = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 2},
        .data = full_pixels, .data_size = sizeof full_pixels
    };
    const flight_ui_track outside = {.id = "abcdef", .label = "SIM100", .east = 1.25f};
    sim->view = (flight_ui_view){.photo = &full_photo, .tracks = &outside, .track_count = 1,
                                .selected_id = outside.id, .detail = "Selected fixture"};
    flight_ui_restore(sim->ui, 250, true, 0);
    bool selected_visible = flight_ui_render(sim->ui, &sim->view);
    pump();
    lv_obj_t *outside_marker = lv_obj_get_child_by_type(map, 0, &lv_button_class);
    if (!selected_visible || lv_obj_has_flag(photo, LV_OBJ_FLAG_HIDDEN) ||
        !outside_marker || lv_obj_has_flag(outside_marker, LV_OBJ_FLAG_HIDDEN)) {
        fputs("Photo view did not show aircraft within the rectangular map\n", stderr);
        exit(EXIT_FAILURE);
    }
    sim->view.photo = &tiny_photo;
    selected_visible = flight_ui_render(sim->ui, &sim->view);
    pump();
    if (selected_visible || !lv_obj_has_flag(photo, LV_OBJ_FLAG_HIDDEN) ||
        !lv_obj_has_flag(outside_marker, LV_OBJ_FLAG_HIDDEN)) {
        fputs("Radar fallback displayed an aircraft outside the range circle\n", stderr);
        exit(EXIT_FAILURE);
    }
    test_marker_bearings(sim);
    puts("SDL pointer workflow passed: range, mode, theme, track details, scroll, expiry, switch, close, five weather tabs, "
         "report scrolling, full-screen map, controls toggle, ICAO keyboard, relocation confirmation/cancel, offline view, and ring colors");
}


/* Restyle (2026-12-14): chrome, category symbols, legend, alerts, tap-to-open panel. */
static flight_ui_track restyle_tracks[10];

static void restyle_view(simulation *sim)
{
    static const struct { const char *id, *label, *cat; float e, n, hdg; bool emergency; } f[] = {
        {"abcdef", "SWA1423", "A3", 0.30f, 0.22f, 75, false},
        {"a1b2c3", "N172SP", "A1", -0.42f, 0.38f, 300, false},
        {"b2c3d4", "UAL88", "A5", 0.05f, -0.55f, 200, false},
        {"c3d4e5", "VIPER1", "A6", -0.62f, -0.18f, 20, false},
        {"d4e5f6", "LIFE2", "A7", 0.62f, -0.30f, 135, false},
        {"e5f6a7", "GLIDE", "B1", -0.18f, 0.70f, 250, false},
        {"f6a7b8", "DRONE7", "B6", 0.48f, 0.58f, 0, false},
        {"a7b8c9", "TUG12", "C1", -0.05f, 0.05f, 90, false},
        {"b8c9d0", "AAL2207", "A3", -0.70f, 0.45f, 160, true},
        {"c9d0e1", "TOWER", "C3", 0.80f, 0.15f, 0, false},
    };
    for (size_t i = 0; i < 10; ++i)
        restyle_tracks[i] = (flight_ui_track){.id = f[i].id, .label = f[i].label, .category = f[i].cat,
            .east = f[i].e, .north = f[i].n, .ground_track_deg = f[i].hdg, .ground_track_known = true,
            .emergency = f[i].emergency};
    sim->view = (flight_ui_view){.tracks = restyle_tracks, .track_count = 10,
        .status = "Wi-Fi connected", .location = "Home 32.22260, -110.97470",
        .traffic = "adsb.fi | oldest position 3s\n10 positions", .weather = "Fixture METAR sample",
        .map_status = "Photo unavailable", .wifi = "Wi-Fi connected  192.168.1.42",
        .updated = "Updated 2 s ago", .clock = "14:52 MST"};
}

static void restyle_click_track(size_t i)
{
    click(FLIGHT_UI_WIDTH / 2 + (int)(restyle_tracks[i].east * FLIGHT_UI_HEIGHT / 2),
          FLIGHT_UI_HEIGHT / 2 - (int)(restyle_tracks[i].north * FLIGHT_UI_HEIGHT / 2));
}

static void fail(const char *why)
{
    fprintf(stderr, "Restyle: %s\n", why);
    exit(EXIT_FAILURE);
}

static void test_restyle(simulation *sim, const char *shots)
{
    lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
    /* Root tail: top bar, bottom bar, banner, legend, find panel, follow chip. */
    lv_obj_t *topbar = lv_obj_get_child(root, -6), *bottom = lv_obj_get_child(root, -5);
    lv_obj_t *banner = lv_obj_get_child(root, -4), *legend = lv_obj_get_child(root, -3);
    lv_obj_t *find = lv_obj_get_child(root, -2), *chip = lv_obj_get_child(root, -1);
    char path[512];
    if (!lv_obj_has_flag(lv_obj_get_child(root, 3), LV_OBJ_FLAG_HIDDEN)) click(950, 550);
    flight_ui_restore(sim->ui, 250, false, 0);
    restyle_view(sim);
    flight_ui_render(sim->ui, &sim->view);
    pump();
    /* Keith's rule: full-width map by default; no side panel until a plane is tapped. */
    if (!lv_obj_has_flag(lv_obj_get_child(root, 4), LV_OBJ_FLAG_HIDDEN) ||
        !lv_obj_has_flag(lv_obj_get_child(root, 5), LV_OBJ_FLAG_HIDDEN))
        fail("side panel visible without a selection");
    if (lv_obj_has_flag(topbar, LV_OBJ_FLAG_HIDDEN) || lv_obj_has_flag(bottom, LV_OBJ_FLAG_HIDDEN) ||
        !lv_obj_has_flag(legend, LV_OBJ_FLAG_HIDDEN) || !lv_obj_has_flag(banner, LV_OBJ_FLAG_HIDDEN))
        fail("chrome visibility");
    if (strcmp(lv_label_get_text(lv_obj_get_child(bottom, 0)), sim->view.wifi) ||
        strcmp(lv_label_get_text(lv_obj_get_child(bottom, 1)), sim->view.updated) ||
        strcmp(lv_label_get_text(lv_obj_get_child(bottom, 2)), sim->view.clock) ||
        strcmp(lv_label_get_text(lv_obj_get_child(bottom, 3)), "RANGE 25 NM"))
        fail("bottom status bar text");
    if (shots) { snprintf(path, sizeof path, "%s/a-full-map.bmp", shots); capture(path); }
    unsigned before = sim->events;
    lv_obj_t *card = lv_obj_get_child(root, 5);
    /* Owner rule: a plane tap shows ONLY the details panel, on the right by default. */
    restyle_click_track(1);
    expect(sim, FLIGHT_UI_TRACK, 0, "a1b2c3", before + 1);
    sim->view.detail = "N172SP   |   Cessna 172 (C172)   |   4,500 ft\nPosition 2 s old   |   9.1 NM from home\n"
                       "Ground speed   112 kt\nTrack   300 deg\nVertical rate   +300 ft/min\nSquawk   1200\n"
                       "Registration   N172SP\nAircraft type   C172\nOperator   Unknown";
    flight_ui_render(sim->ui, &sim->view);
    pump();
    expect_detail(root, sim->view.detail);
    expect_controls(root, false);
    lv_obj_t *selected_marker = NULL;
    for (int32_t i = 0; i < (int32_t)lv_obj_get_child_count(lv_obj_get_child(root, 0)); ++i) {
        lv_obj_t *child = lv_obj_get_child(lv_obj_get_child(root, 0), i);
        if (lv_obj_check_type(child, &lv_button_class) && lv_obj_has_state(child, LV_STATE_CHECKED)) {
            if (selected_marker) fail("more than one highlighted plane");
            selected_marker = child;
        }
    }
    if (!selected_marker || strcmp(lv_label_get_text(lv_obj_get_child(selected_marker, 0)), "N172SP"))
        fail("highlight ring is not on the plane whose details are shown");
    if (lv_obj_get_x(card) != 620) fail("panel must default to the right side");
    if (shots) { pump(); snprintf(path, sizeof path, "%s/b-plane-selected.bmp", shots); capture(path); }
    /* Refresh the title without changing selection, including the hex fallback. */
    lv_obj_t *title = lv_obj_get_child(card, 0);
    restyle_tracks[1].label = "";
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (strcmp(lv_label_get_text(title), "AIRCRAFT  /  a1b2c3")) fail("missing callsign fallback");
    restyle_tracks[1].label = "NEW172";
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (strcmp(lv_label_get_text(title), "AIRCRAFT  /  NEW172")) fail("same-ID callsign refresh");
    restyle_tracks[1].label = "N172SP";
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (strcmp(lv_label_get_text(title), "AIRCRAFT  /  N172SP")) fail("same-ID changed callsign");
    /* The marker's lower label overlaps the card although its center is above it. */
    restyle_tracks[1].east = 0.62f;
    restyle_tracks[1].north = 0.72f;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_get_x(card) != 16) fail("panel obscures aircraft label above card");
    restyle_tracks[1].east = -0.42f;
    restyle_tracks[1].north = 0.38f;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_get_x(card) != 620) fail("panel did not return right after clear");
    if (sim->events != before + 1) fail("refresh changed selection");
    /* Tapping empty map closes the panel. */
    click(560, 150);
    expect(sim, FLIGHT_UI_TRACK, 0, "", before + 2);
    expect_detail(root, NULL);
    click(560, 150);
    if (sim->events != before + 2) fail("empty-map tap without a selection must not emit");
    /* A plane that would sit under the right panel opens the panel on the left. */
    restyle_click_track(4);
    expect(sim, FLIGHT_UI_TRACK, 0, "d4e5f6", before + 3);
    sim->view.detail = "LIFE2   |   Rotorcraft";
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_get_x(card) != 16) fail("panel must move left when the plane is under it");
    expect_controls(root, false);
    click(560, 150);
    expect(sim, FLIGHT_UI_TRACK, 0, "", before + 4);
    expect_detail(root, NULL);
    expect_controls(root, false);
    before += 2;
    /* The range control opens the legend; a preset there sets the range. */
    click(820, 15);
    if (lv_obj_has_flag(legend, LV_OBJ_FLAG_HIDDEN)) fail("legend did not open");
    pump();
    if (shots) { snprintf(path, sizeof path, "%s/c-legend.bmp", shots); capture(path); }
    click(74, 459);
    expect(sim, FLIGHT_UI_RANGE, 10, "", before + 3);
    if (!lv_obj_has_flag(legend, LV_OBJ_FLAG_HIDDEN)) fail("legend stayed open after a range pick");
    if (strcmp(lv_label_get_text(lv_obj_get_child(bottom, 3)), "RANGE 1 NM")) fail("range text");
    flight_ui_restore(sim->ui, 250, false, 0);
    restyle_view(sim);
    /* Legend and settings never stack: opening one closes the other. */
    click(820, 15);
    if (lv_obj_has_flag(legend, LV_OBJ_FLAG_HIDDEN)) fail("legend did not reopen");
    click(960, 15);
    if (!lv_obj_has_flag(legend, LV_OBJ_FLAG_HIDDEN)) fail("settings opened behind the legend");
    if (lv_obj_has_flag(lv_obj_get_child(root, -9), LV_OBJ_FLAG_HIDDEN)) fail("settings did not open");
    click(820, 15);
    if (lv_obj_has_flag(legend, LV_OBJ_FLAG_HIDDEN) || !lv_obj_has_flag(lv_obj_get_child(root, -9), LV_OBJ_FLAG_HIDDEN))
        fail("legend must close settings");
    /* FIND (above settings) closes settings; settings closes FIND. */
    click(960, 15);
    click(487, 15);
    if (lv_obj_has_flag(find, LV_OBJ_FLAG_HIDDEN) || !lv_obj_has_flag(lv_obj_get_child(root, -9), LV_OBJ_FLAG_HIDDEN))
        fail("FIND must close settings");
    click(960, 15);
    if (!lv_obj_has_flag(find, LV_OBJ_FLAG_HIDDEN) || lv_obj_has_flag(lv_obj_get_child(root, -9), LV_OBJ_FLAG_HIDDEN))
        fail("settings must close FIND");
    click(960, 15);
    /* Alert toggles. */
    click(572, 15);
    expect(sim, FLIGHT_UI_ALERTS, 2, "", before + 4);
    click(572, 15);
    expect(sim, FLIGHT_UI_ALERTS, 3, "", before + 5);
    sim->view.alert = "EMERGENCY  AAL2207  SQUAWK 7700";
    sim->view.alert_emergency = true;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_has_flag(banner, LV_OBJ_FLAG_HIDDEN) || strcmp(lv_label_get_text(banner), sim->view.alert))
        fail("emergency banner");
    if (shots) { snprintf(path, sizeof path, "%s/d-emergency-banner.bmp", shots); capture(path); }
    click(648, 15);
    expect(sim, FLIGHT_UI_ALERTS, 1, "", before + 6);
    flight_ui_render(sim->ui, &sim->view);
    if (!lv_obj_has_flag(banner, LV_OBJ_FLAG_HIDDEN)) fail("EMRG off must hide the emergency banner");
    click(648, 15);
    sim->view.alert = NULL;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    /* Feature 2: altitude filter from the legend, shown in the bottom bar. */
    unsigned base = sim->events;
    click(820, 15);
    click(24 + 2 * 108 + 50, 30 + 486 + 23);
    expect(sim, FLIGHT_UI_ALT_FILTER, 2, "", base + 1);
    if (!lv_obj_has_flag(legend, LV_OBJ_FLAG_HIDDEN) ||
        strcmp(lv_label_get_text(lv_obj_get_child(bottom, 3)), "RANGE 25 NM  |  ALT < 10k ft"))
        fail("altitude filter selection");
    flight_ui_set_alt_filter(sim->ui, 0);
    if (strcmp(lv_label_get_text(lv_obj_get_child(bottom, 3)), "RANGE 25 NM")) fail("altitude filter reset");
    /* Feature 3: find by callsign, then follow with a trail. */
    click(487, 15);
    if (lv_obj_has_flag(find, LV_OBJ_FLAG_HIDDEN)) fail("find panel did not open");
    lv_textarea_set_text(lv_obj_get_child(find, 1), "swa1423");
    pump();
    click(520, 100);
    expect(sim, FLIGHT_UI_FIND, 0, "SWA1423", base + 2);
    if (!lv_obj_has_flag(find, LV_OBJ_FLAG_HIDDEN)) fail("find panel stayed open");
    static float trail[24][2];
    for (int i = 0; i < 24; ++i) {
        trail[i][0] = -0.55f + i * (0.85f / 23) ;
        trail[i][1] = -0.35f + 0.57f * (i / 23.0f) * (i / 23.0f);
    }
    restyle_click_track(0);
    expect(sim, FLIGHT_UI_TRACK, 0, "abcdef", base + 3);
    sim->view.detail = "SWA1423   |   Boeing 737-800 (B738)   |   11,300 ft\nPosition 1 s old   |   9.2 NM from home\n"
                       "Ground speed   286 kt\nTrack   075 deg\nVertical rate   +1,800 ft/min\nSquawk   4521\n"
                       "Registration   N8642E\nAircraft type   B738\nOperator   Unknown";
    sim->view.follow = "FOLLOWING  SWA1423";
    sim->view.follow_id = "abcdef";
    sim->view.trail = &trail[0][0];
    sim->view.trail_points = 24;
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_has_flag(chip, LV_OBJ_FLAG_HIDDEN)) fail("follow chip hidden");
    if (shots) { pump(); snprintf(path, sizeof path, "%s/f-follow-trail.bmp", shots); capture(path); }

    click(700, 520);
    expect(sim, FLIGHT_UI_TRACK, 0, "", base + 4);
    flight_ui_render(sim->ui, &sim->view);
    pump();
    if (lv_obj_has_flag(chip, LV_OBJ_FLAG_HIDDEN)) fail("closing details incorrectly stopped follow");
    click(40, 46);
    expect(sim, FLIGHT_UI_FOLLOW_STOP, 0, "", base + 5);
    pump();
    if (!lv_obj_has_flag(chip, LV_OBJ_FLAG_HIDDEN)) fail("explicit Stop did not hide follow chip");
    /* First-boot setup card: a map child that ignores taps and hides with NULL. */
    restyle_view(sim);
    sim->view.track_count = 0; /* first boot: no Wi-Fi yet, so no traffic */
    sim->view.wifi = "Setup network on";
    sim->view.setup = "FIRST-TIME SETUP\n1.  On your phone, join Wi-Fi  Airspace-Setup-1A2B\n     password  48213067\n"
                      "2.  The setup page opens (or browse to http://192.168.4.1)\n"
                      "3.  Enter your Wi-Fi and home location, then Save.\n"
                      "You can also use Wi-Fi and Set home location under Controls.";
    flight_ui_render(sim->ui, &sim->view);
    lv_obj_t *map_obj = lv_obj_get_child(root, 0), *setup = NULL;
    for (uint32_t i = 0; i < lv_obj_get_child_count(map_obj); ++i) {
        lv_obj_t *child = lv_obj_get_child(map_obj, (int32_t)i);
        if (lv_obj_check_type(child, &lv_label_class) && !strncmp(lv_label_get_text(child), "FIRST-TIME SETUP", 16)) setup = child;
    }
    if (!setup || lv_obj_has_flag(setup, LV_OBJ_FLAG_HIDDEN)) fail("setup card shows on first boot");
    if (lv_obj_has_flag(setup, LV_OBJ_FLAG_CLICKABLE)) fail("setup card must not swallow taps");
    if (!strstr(lv_label_get_text(setup), "48213067")) fail("setup card shows the SoftAP password");
    if (shots) { pump(); snprintf(path, sizeof path, "%s/g-setup-screen.bmp", shots); capture(path); }
    sim->view.setup = NULL;
    flight_ui_render(sim->ui, &sim->view);
    if (!lv_obj_has_flag(setup, LV_OBJ_FLAG_HIDDEN)) fail("setup card hides after setup");
    puts("Restyle workflow passed: full-width default, tap-to-open panel, empty-map close, legend, "
         "range preset, alert toggles, emergency banner, bottom status bar, altitude filter, find, follow trail, setup card");
}


/* Regression: start following an offscreen aircraft; the animation must not
 * resurrect an old label in a reused marker slot. Missing reports hold camera; only Stop returns Home. */
static void test_follow_offscreen(simulation *sim)
{
    /* A full-screen weather raster must share the basemap's follow-camera
     * translation and return to its home alignment when follow ends. */
    static uint32_t rain_pixels[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT];
    static const lv_image_dsc_t rain_dsc = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT,
                   .stride = FLIGHT_UI_WIDTH * (int)sizeof(uint32_t)},
        .data = (const uint8_t *)rain_pixels,
        .data_size = sizeof rain_pixels
    };
    restyle_view(sim);
    flight_ui_restore(sim->ui, 250, false, 0);
    /* The restyle follow-trail check ends follow, and the camera then eases
     * back toward home over subsequent frames. Let it settle so the baseline
     * below is the true home alignment, not a mid-return position. */
    for (unsigned i = 0; i < 48; ++i) pump();
    sim->view.rain = &rain_dsc;
    sim->view.rain_status = "RainViewer.com | Fixture raster";
    flight_ui_render(sim->ui, &sim->view);
    click(800, 552); /* enable the independent weather-radar layer */
    if (!flight_ui_rain_enabled(sim->ui)) fail("weather raster did not enable");
    flight_ui_render(sim->ui, &sim->view);
    lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
    lv_obj_t *map = lv_obj_get_child(root, 0);
    lv_obj_t *rain = NULL;
    for (uint32_t i = 0; i < lv_obj_get_child_count(map); ++i) {
        lv_obj_t *child = lv_obj_get_child(map, (int32_t)i);
        if (lv_obj_check_type(child, &lv_image_class) &&
            lv_image_get_src(child) == &rain_dsc) {
            rain = child;
            break;
        }
    }
    if (!rain) fail("weather raster fixture not attached");
    lv_obj_update_layout(map);
    const int home_x = lv_obj_get_x(rain), home_y = lv_obj_get_y(rain);
    if (!lv_obj_is_visible(rain))
        fail("weather raster initial home visibility");
    sim->view.selected_id = "abcdef";
    sim->view.detail = "follow fixture";
    sim->view.follow = "FOLLOWING SWA1423";
    sim->view.follow_id = "abcdef";
    restyle_tracks[0].east = 1.4f;
    restyle_tracks[0].north = 0.2f;
    restyle_tracks[1].id = "123abc";
    restyle_tracks[1].label = "NEWTRACK";
    restyle_tracks[1].east = 1.5f;
    restyle_tracks[1].north = 0.2f;
    if (!flight_ui_render(sim->ui, &sim->view)) fail("offscreen follow selection lost");
    for (unsigned i = 0; i < 48; ++i) pump();
    float e, n;
    flight_ui_get_view(sim->ui, &e, &n);
    if (fabsf(e - 1.4f) > 0.01f || fabsf(n - 0.2f) > 0.01f)
        fail("follow camera did not reach offscreen aircraft");
    int expected_dx, expected_dy;
    flight_view_layer_shift(e, n, &expected_dx, &expected_dy);
    if (lv_obj_get_x(rain) != home_x + expected_dx ||
        lv_obj_get_y(rain) != home_y + expected_dy)
        fail("weather raster diverged from follow-camera translation");
    map = lv_obj_get_child(root, 0);
    bool fresh = false;
    for (uint32_t i = 0; i < lv_obj_get_child_count(map); ++i) {
        lv_obj_t *obj = lv_obj_get_child(map, (int32_t)i);
        if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) || !lv_obj_check_type(obj, &lv_button_class)) continue;
        lv_obj_t *label = lv_obj_get_child(obj, 0);
        if (label && lv_obj_check_type(label, &lv_label_class) &&
            !strcmp(lv_label_get_text(label), "NEWTRACK")) fresh = true;
    }
    if (!fresh) fail("panned-in aircraft has stale or missing identity");
    /* Close the information panel and omit the followed aircraft. Last
       coordinates are not fresh markers; camera and Stop remain available. */
    sim->view.selected_id = NULL;
    sim->view.detail = NULL;
    sim->view.track_count = 0;
    sim->view.follow = "FOLLOW abcdef | STALE / WAITING";
    sim->view.follow_waiting = true;
    sim->view.follow_last_valid = true;
    sim->view.follow_last_east = 1.4f;
    sim->view.follow_last_north = 0.2f;
    flight_ui_render(sim->ui, &sim->view);
    for (unsigned i = 0; i < 48; ++i) pump();
    flight_ui_get_view(sim->ui, &e, &n);
    if (fabsf(e - 1.4f) > 0.01f || fabsf(n - 0.2f) > 0.01f)
        fail("missing target reset camera instead of holding last report");
    lv_obj_t *chip = lv_obj_get_child(root, -1);
    if (lv_obj_has_flag(chip, LV_OBJ_FLAG_HIDDEN) ||
        !strstr(lv_label_get_text(chip), "STALE"))
        fail("missing target lacks stale label or Stop");
    /* Same ID returns outside the old viewport. Keep the panel closed. */
    sim->view.track_count = 2;
    sim->view.follow = "FOLLOWING SWA1423";
    sim->view.follow_waiting = false;
    restyle_tracks[0].east = 2.3f;
    restyle_tracks[0].north = 0.4f;
    flight_ui_render(sim->ui, &sim->view);
    for (unsigned i = 0; i < 48; ++i) pump();
    flight_ui_get_view(sim->ui, &e, &n);
    if (fabsf(e - 2.3f) > 0.01f || fabsf(n - 0.4f) > 0.01f)
        fail("reacquired target not centered");
    /* Stop during another dropout, then deliver a late same-ID track. */
    sim->view.track_count = 0;
    sim->view.follow = "FOLLOW abcdef | STALE / WAITING";
    sim->view.follow_waiting = true;
    sim->view.follow_last_east = 2.3f;
    sim->view.follow_last_north = 0.4f;
    flight_ui_render(sim->ui, &sim->view);
    unsigned events = sim->events;
    click(40, 46);
    expect(sim, FLIGHT_UI_FOLLOW_STOP, 0, "", events + 1);
    sim->view.track_count = 2;
    flight_ui_render(sim->ui, &sim->view);
    for (unsigned i = 0; i < 48; ++i) pump();
    flight_ui_get_view(sim->ui, &e, &n);
    if (fabsf(e) > 0.01f || fabsf(n) > 0.01f)
        fail("late reply relocked follow after explicit Stop");
    if (lv_obj_get_x(rain) != home_x || lv_obj_get_y(rain) != home_y)
        fail("weather raster did not return to home alignment");
    puts("Follow panel close, stale hold, same-ID reacquisition and Stop/late reply PASS");
    sim->view.rain = NULL;
    sim->view.rain_status = NULL;
}

/* ---- Follow view sequence (host simulator, simulated traffic) ----
 * FLIGHT_SIM_FOLLOW_DIR=<dir> [FLIGHT_SIM_FOLLOW_PHOTO=1] [FLIGHT_SIM_AERIAL=...] [FLIGHT_SIM_LIGHTS=...]
 * Writes frame-%04d.bmp. Timeline (30 fps):
 *   0-2 s home view; 2 s follow SWA1423; plane flies east-north-east past the outer ring
 *   and on to ~3x the starting radius while the map pans with it; ~13 s the plane leaves
 *   the feed and operator explicitly ends follow, then the view eases back home. */
static void follow_sequence(simulation *sim, const char *dir)
{
    const int fps = 30, total = 18 * fps;
    const bool photo = getenv("FLIGHT_SIM_FOLLOW_PHOTO") != NULL;
    static flight_ui_track tracks[10];
    static float trail[FLIGHT_UI_TRAIL_POINTS][2];
    size_t trail_n = 0;
    restyle_view(sim);
    memcpy(tracks, sim->view.tracks, sizeof tracks);
    sim->view.tracks = tracks;
    flight_ui_restore(sim->ui, 250, photo, photo ? 1 : 0);
    if (photo) {
        sim->view.photo = getenv("FLIGHT_SIM_AERIAL");
        sim->view.lights = getenv("FLIGHT_SIM_LIGHTS");
        sim->view.map_status = FLIGHT_PHOTO_CREDIT " | NASA VIIRS";
        sim->view.darkness = 0;
    }
    const float e0 = -0.35f, n0 = -0.25f, e1 = 2.75f, n1 = 0.55f;
    const int follow_start = 2 * fps, follow_end = 13 * fps;
    char path[512];
    for (int f = 0; f < total; ++f) {
        const bool following = f >= follow_start && f < follow_end;
        /* Position updates once per second, like the feed; motion between is not invented. */
        const int step = f / fps;
        float t = (step * fps - follow_start) / (float)(follow_end - follow_start);
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        const float pe = e0 + (e1 - e0) * t;
        const float pn = n0 + (n1 - n0) * t + 0.12f * sinf(t * 6.0f);
        tracks[0].east = pe;
        tracks[0].north = pn;
        tracks[0].ground_track_deg = 78;
        if (following && (f % fps == 0 || trail_n == 0)) {
            if (f == follow_start) trail_n = 0;
            if (trail_n < FLIGHT_UI_TRAIL_POINTS) {
                trail[trail_n][0] = pe;
                trail[trail_n][1] = pn;
                trail_n++;
            }
        }
        if (f == follow_start) {
            sim->view.selected_id = "abcdef";
            sim->view.detail = "SWA1423   |   Boeing 737-800 (B738)   |   31,000 ft\nPosition 1 s old\n"
                               "Ground speed   441 kt\nTrack   078 deg\nSquawk   4521";
        }
        if (f == follow_end) {
            /* Simulated explicit Stop at sequence end, not a feed-loss policy. */
            sim->view.selected_id = NULL;
            sim->view.detail = NULL;
            memmove(&tracks[0], &tracks[1], sizeof tracks[0] * 9);
            sim->view.track_count = 9;
        }
        sim->view.follow = following ? "FOLLOWING  SWA1423" : NULL;
        sim->view.follow_id = "abcdef";
        sim->view.trail = following && trail_n ? &trail[0][0] : NULL;
        sim->view.trail_points = following ? trail_n : 0;
        flight_ui_render(sim->ui, &sim->view);
        for (int k = 0; k < 3; ++k) {
            lv_tick_inc(1000 / fps / 3 + (k == 0));
            lv_timer_handler();
        }
        lv_refr_now(NULL);
        snprintf(path, sizeof path, "%s/frame-%04d.bmp", dir, f);
        capture(path);
        if (f % fps == 0) {
            float ve, vn;
            flight_ui_get_view(sim->ui, &ve, &vn);
            printf("t=%2ds follow=%d plane=(%.2f, %.2f) view=(%.3f, %.3f)\n", f / fps, following, pe, pn, ve, vn);
        }
    }
    float ve, vn;
    flight_ui_get_view(sim->ui, &ve, &vn);
    if (fabsf(ve) > 0.01f || fabsf(vn) > 0.01f) fail("view did not return home after follow ended");
    puts("Follow view sequence done; view returned home");
}


/* FC-23/FC-25 layer evidence (host simulator). FLIGHT_SIM_LAYERS_DIR=<dir>.
 * Grid and airport samples are LIVE Open-Meteo / aviationweather.gov responses for
 * Tucson fetched 2026-12-17 ~01:25 MST (wx_live_fixture.inc). Cloud and precipitation
 * were 0-2 % / 0 mm live, so a clearly labelled synthetic cloud/precip pattern is
 * added for those two layers only. Sectional, when FLIGHT_SIM_SECTIONAL=<image>,
 * is a home-centred composite of live FAA VFR sectional tiles. Traffic is simulated. */
#include "wx_live_fixture.inc"
static void layers_sequence(simulation *sim, const char *dir)
{
    char path[512];
    restyle_view(sim);
    flight_ui_restore(sim->ui, 250, false, 0);
    static flight_ui_wx_cell cells[FLIGHT_UI_WX_CELLS];
    memcpy(cells, live_cells, sizeof live_cells);
    flight_ui_set_wx_grid(sim->ui, live_cells, sizeof live_cells / sizeof live_cells[0]);
    flight_ui_set_wx_airports(sim->ui, live_airports, sizeof live_airports / sizeof live_airports[0]);
    flight_ui_render(sim->ui, &sim->view);
    pump();
    click(950, 552); /* open Controls: shows the LAYERS card */
    pump();
    {
        lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
        lv_obj_t *tb = lv_obj_get_child(root, 3);
        fprintf(stderr, "toolbar hidden=%d children=%u\n", lv_obj_has_flag(tb, LV_OBJ_FLAG_HIDDEN), (unsigned)lv_obj_get_child_count(tb));
        for (uint32_t i = 0; i < lv_obj_get_child_count(tb); ++i) {
            lv_obj_t *c = lv_obj_get_child(tb, (int32_t)i);
            lv_area_t ar; lv_obj_get_coords(c, &ar);
            fprintf(stderr, "  tb child %u [%d,%d %dx%d] hidden=%d\n", i, ar.x1, ar.y1, (int)lv_area_get_width(&ar), (int)lv_area_get_height(&ar), lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN));
        }
    }
    snprintf(path, sizeof path, "%s/layers-0-controls.bmp", dir);
    capture(path);
    flight_ui_set_wx_status(sim->ui, "Open-Meteo.com | aviationweather.gov | live samples 01:25 MST");
    for (unsigned i = 0; i < 2; ++i) { click(16 + 76 + (int)i * 87 + 41, 482 + 22); pump(); }
    snprintf(path, sizeof path, "%s/layers-1-wind-cloudlive.bmp", dir);
    capture(path);
    for (unsigned i = 0; i < 2; ++i) { click(16 + 76 + (int)i * 87 + 41, 482 + 22); pump(); }
    for (size_t i = 0; i < sizeof cells / sizeof cells[0]; ++i) {
        cells[i].cloud_pct = (float)((i * 37) % 100);
        cells[i].precip_mm = (i % 3 == 0) ? 0.4f * (float)(i % 7) : 0.0f;
    }
    flight_ui_set_wx_grid(sim->ui, cells, sizeof cells / sizeof cells[0]);
    flight_ui_set_wx_status(sim->ui, "Wind/Temp/Airports: live | Cloud/Precip: SYNTHETIC demo pattern");
    flight_ui_set_wx_layers(sim->ui, FLIGHT_WX_LAYER_WIND | FLIGHT_WX_LAYER_CLOUD | FLIGHT_WX_LAYER_PRECIP |
                                        FLIGHT_WX_LAYER_TEMP | FLIGHT_WX_LAYER_CATEGORY);
    flight_ui_render(sim->ui, &sim->view);
    pump();
    snprintf(path, sizeof path, "%s/layers-2-all-controls-open.bmp", dir);
    capture(path);
    click(950, 552); /* close Controls */
    pump();
    snprintf(path, sizeof path, "%s/layers-3-all-home.bmp", dir);
    capture(path);
    const char *sec = getenv("FLIGHT_SIM_SECTIONAL");
    if (sec) {
        flight_ui_set_sectional(sim->ui, sec, 0, 0);
        flight_ui_set_wx_layers(sim->ui, FLIGHT_WX_LAYER_SECTIONAL | FLIGHT_WX_LAYER_CATEGORY);
        pump();
        snprintf(path, sizeof path, "%s/layers-4-sectional-home.bmp", dir);
        capture(path);
    }
    sim->view.selected_id = "abcdef";
    sim->view.detail = "follow fixture";
    sim->view.follow = "FOLLOWING SWA1423";
    sim->view.follow_id = "abcdef";
    restyle_tracks[0].east = 1.2f;
    restyle_tracks[0].north = 0.5f;
    flight_ui_render(sim->ui, &sim->view);
    for (unsigned i = 0; i < 90; ++i) pump();
    float e, n;
    flight_ui_get_view(sim->ui, &e, &n);
    printf("follow view %.3f %.3f\n", e, n);
    snprintf(path, sizeof path, "%s/layers-5-follow.bmp", dir);
    capture(path);
    flight_ui_set_wx_layers(sim->ui, FLIGHT_WX_LAYER_WIND | FLIGHT_WX_LAYER_TEMP | FLIGHT_WX_LAYER_CATEGORY |
                                        (sec ? FLIGHT_WX_LAYER_SECTIONAL : 0));
    flight_ui_render(sim->ui, &sim->view);
    pump();
    snprintf(path, sizeof path, "%s/layers-6-follow-wind-temp-airports.bmp", dir);
    capture(path);
}

/* ---- FC-26 follow polish (2026-12-17) ------------------------------------------ */

static lv_obj_t *find_detail_panel(void)
{
    lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        lv_obj_t *obj = lv_obj_get_child(root, (int32_t)i);
        if (lv_obj_get_width(obj) == 388 && lv_obj_get_height(obj) == 416 && lv_obj_get_y(obj) == 112)
            return obj;
    }
    return NULL;
}

static lv_obj_t *find_map_image(const void *src)
{
    lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
    lv_obj_t *map = lv_obj_get_child(root, 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(map); ++i) {
        lv_obj_t *child = lv_obj_get_child(map, (int32_t)i);
        if (lv_obj_check_type(child, &lv_image_class) && lv_image_get_src(child) == src) return child;
    }
    return NULL;
}

/* Advance one 30 fps video frame exactly like follow_sequence. */
static void follow_frame(simulation *sim)
{
    flight_ui_render(sim->ui, &sim->view);
    for (int k = 0; k < 3; ++k) {
        const uint32_t ms = 1000 / 30 / 3 + (k == 0);
        if (deterministic_clock) test_tick += ms; /* --test drives LVGL from test_clock */
        else lv_tick_inc(ms);
        lv_timer_handler();
    }
    lv_refr_now(NULL);
}

static void read_rect(int x, int y, int w, int h, uint32_t *out)
{
    SDL_Renderer *renderer = SDL_GetRenderer(sim_window());
    SDL_Rect rect = {x, y, w, h};
    if (SDL_RenderReadPixels(renderer, &rect, SDL_PIXELFORMAT_ARGB8888, out, w * 4)) {
        fprintf(stderr, "read pixels failed: %s\n", SDL_GetError());
        exit(EXIT_FAILURE);
    }
}

/* Regression (PR #75 video): while following, the camera eases the followed
 * marker back to the centre after each one-second feed update, so the marker
 * crossed the panel's column for a few frames and the side rule flipped the
 * details panel left/right every second. The panel must stay visible, on one
 * side, and pixel-identical across follow frames. */
static void test_follow_panel_steady(simulation *sim)
{
    /* Compare the card inset by its corner radius: the rounded corners show the
     * moving map by design. Reference is the first settled frame (after 1 s). */
    enum { FPS = 30, SECONDS = 10, INSET = 8, PW = 388 - 2 * INSET, PH = 416 - 2 * INSET };
    static uint32_t first[PW * PH], now[PW * PH];
    static flight_ui_track tracks[10];
    restyle_view(sim);
    flight_ui_restore(sim->ui, 250, false, 0);
    for (unsigned i = 0; i < 48; ++i) pump();
    memcpy(tracks, sim->view.tracks, sizeof tracks);
    sim->view.tracks = tracks;
    /* Start with the plane east of centre, under the right-hand panel column,
     * exactly the case that used to send the panel left. */
    tracks[0].east = 0.55f;
    tracks[0].north = 0.05f;
    sim->view.selected_id = "abcdef";
    sim->view.detail = "SWA1423   |   Boeing 737-800 (B738)   |   31,000 ft\nPosition 1 s old\n"
                       "Ground speed   441 kt\nTrack   078 deg\nSquawk   4521";
    sim->view.follow = "FOLLOWING  SWA1423";
    sim->view.follow_id = "abcdef";
    lv_obj_t *panel = find_detail_panel();
    if (!panel) fail("detail panel not found");
    int side = -1, flips = 0, changed_frames = 0;
    for (int f = 0; f < SECONDS * FPS; ++f) {
        const int step = f / FPS; /* position jumps once per second, like the feed */
        tracks[0].east = 0.55f + 0.28f * (float)step;
        tracks[0].north = 0.05f + 0.03f * (float)step;
        follow_frame(sim);
        lv_obj_update_layout(panel);
        if (lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN)) fail("detail panel hidden during follow");
        const int x = lv_obj_get_x(panel);
        if (x != 16 && x != 620) fail("detail panel off its columns");
        if (side >= 0 && x != side) ++flips;
        side = x;
        if (f < FPS) continue;
        read_rect(x + INSET, 112 + INSET, PW, PH, f == FPS ? first : now);
        if (f > FPS && memcmp(first, now, sizeof now)) ++changed_frames;
    }
    if (flips) {
        fprintf(stderr, "detail panel changed side %d times\n", flips);
        fail("detail panel flipped sides while following");
    }
    if (changed_frames) {
        fprintf(stderr, "detail panel pixels changed in %d frames\n", changed_frames);
        fail("detail panel flickered while following");
    }
    float e, n;
    flight_ui_get_view(sim->ui, &e, &n);
    if (fabsf(e - tracks[0].east) > 0.05f) fail("follow camera did not track the plane");
    sim->view.selected_id = NULL;
    sim->view.detail = NULL;
    sim->view.follow = NULL;
    for (int f = 0; f < 60; ++f) follow_frame(sim);
    restyle_view(sim);
    puts("Follow details panel steady: one side and visible over 300 frames, pixel-identical over 270");
}


/* Follow A moves the camera away from selected B. The viewport exception is
 * for A only, not a global permission to retain offscreen detail cards. */
static void test_follow_clips_other_detail(simulation *sim)
{
    static flight_ui_track tracks[] = {
        {.id = "abcdef", .label = "FOLLOW-A", .east = 1.4f, .north = 0.2f},
        {.id = "123abc", .label = "NEARBY-B", .east = 1.5f, .north = 0.2f}
    };
    restyle_view(sim);
    flight_ui_restore(sim->ui, 250, false, 0);
    for (unsigned i = 0; i < 48; ++i) pump();
    sim->view.tracks = tracks;
    sim->view.track_count = sizeof tracks / sizeof tracks[0];
    sim->view.follow = "FOLLOWING FOLLOW-A";
    sim->view.follow_id = tracks[0].id;
    sim->view.selected_id = tracks[1].id;
    sim->view.detail = "Nearby B fixture";
    flight_ui_render(sim->ui, &sim->view);
    for (unsigned i = 0; i < 48; ++i) pump();
    lv_obj_t *panel = find_detail_panel();
    float east, north;
    flight_ui_get_view(sim->ui, &east, &north);
    if (!panel || !flight_ui_in_view(tracks[1].east - east, tracks[1].north - north, false) ||
        !flight_ui_render(sim->ui, &sim->view) || lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN))
        fail("nearby B details not visible before leaving follow viewport");
    tracks[0].east = 3.3f;
    flight_ui_render(sim->ui, &sim->view);
    for (unsigned i = 0; i < 48; ++i) pump();
    flight_ui_get_view(sim->ui, &east, &north);
    if (fabsf(east - tracks[0].east) > 0.01f ||
        flight_ui_in_view(tracks[1].east - east, tracks[1].north - north, false))
        fail("fixture did not move Follow A far enough to clip B");
    if (flight_ui_render(sim->ui, &sim->view) || !lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN))
        fail("selected B details stayed open after B left Follow A viewport");

    sim->view.selected_id = tracks[0].id;
    sim->view.detail = "Followed A fixture";
    if (!flight_ui_render(sim->ui, &sim->view) || lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN))
        fail("followed A details no longer accessible");
    tracks[0].east = 5.3f;
    if (!flight_ui_render(sim->ui, &sim->view) || lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN))
        fail("followed A details closed while the camera was catching up");
    unsigned events = sim->events;
    click(40, 46);
    expect(sim, FLIGHT_UI_FOLLOW_STOP, 0, "", events + 1);
    for (unsigned i = 0; i < 48; ++i) pump();
    flight_ui_get_view(sim->ui, &east, &north);
    if (fabsf(east) > 0.01f || fabsf(north) > 0.01f ||
        flight_ui_render(sim->ui, &sim->view) || !lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN))
        fail("Stop did not restore Home and normal clipping of A");
    restyle_view(sim);
    puts("Follow A keeps its details and Stop; other selected B clips out PASS");
}

/* Rain and sectional rasters fetched around a follow anchor are placed at that
 * anchor: they line up with the home projection for any view, the previous
 * raster hands over without moving, and both return to home alignment. */
static void test_follow_anchored_layers(simulation *sim)
{
    static uint32_t pixels[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT];
    static const lv_image_dsc_t rain_dsc = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 4},
        .data = (const uint8_t *)pixels, .data_size = sizeof pixels};
    static const lv_image_dsc_t sec_dsc = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 4},
        .data = (const uint8_t *)pixels, .data_size = sizeof pixels};
    restyle_view(sim);
    flight_ui_restore(sim->ui, 250, false, 0);
    for (unsigned i = 0; i < 48; ++i) pump();
    if (!flight_ui_rain_enabled(sim->ui)) click(800, 552);
    if (!flight_ui_rain_enabled(sim->ui)) fail("weather raster did not enable");
    sim->view.rain = &rain_dsc;
    sim->view.rain_status = "RainViewer.com | Fixture raster";
    flight_ui_set_wx_layers(sim->ui, FLIGHT_WX_LAYER_SECTIONAL);
    const float anchors[][2] = {{0, 0}, {0.9f, 0.1f}, {1.5f, 0.2f}, {2.6f, 0.4f}};
    sim->view.selected_id = "abcdef";
    sim->view.detail = "follow fixture";
    sim->view.follow = "FOLLOWING SWA1423";
    sim->view.follow_id = "abcdef";
    restyle_tracks[0].east = 2.6f;
    restyle_tracks[0].north = 0.4f;
    for (unsigned k = 0; k < sizeof anchors / sizeof *anchors; ++k) {
        sim->view.rain_anchor_east = anchors[k][0];
        sim->view.rain_anchor_north = anchors[k][1];
        flight_ui_set_sectional(sim->ui, &sec_dsc, anchors[k][0], anchors[k][1]);
        for (int f = 0; f < 20; ++f) {
            follow_frame(sim);
            lv_obj_t *rain = find_map_image(&rain_dsc), *sec = find_map_image(&sec_dsc);
            if (!rain || !sec || !lv_obj_is_visible(rain) || !lv_obj_is_visible(sec))
                fail("anchored rasters not shown while following");
            float ve, vn;
            int dx, dy, bx, by;
            flight_ui_get_view(sim->ui, &ve, &vn);
            flight_view_anchored_shift(ve, vn, anchors[k][0], anchors[k][1], &dx, &dy);
            flight_view_layer_shift(ve, vn, &bx, &by);
            lv_obj_update_layout(rain);
            if (lv_obj_get_x(rain) != dx || lv_obj_get_y(rain) != dy ||
                lv_obj_get_x(sec) != dx || lv_obj_get_y(sec) != dy)
                fail("anchored raster misaligned with the follow view");
            /* Composite pixel (0,0) shows home pixel (-shift(anchor)): fixed offset from the basemap. */
            int ax, ay;
            flight_view_layer_shift(anchors[k][0], anchors[k][1], &ax, &ay);
            if (dx != bx - ax || dy != by - ay) fail("anchored raster drifted from the basemap");
        }
    }
    /* Follow ends: home rasters return to exact home alignment. */
    sim->view.selected_id = NULL;
    sim->view.detail = NULL;
    sim->view.follow = NULL;
    sim->view.rain_anchor_east = sim->view.rain_anchor_north = 0;
    flight_ui_set_sectional(sim->ui, &sec_dsc, 0, 0);
    for (int f = 0; f < 90; ++f) follow_frame(sim);
    lv_obj_t *rain = find_map_image(&rain_dsc), *sec = find_map_image(&sec_dsc);
    lv_obj_update_layout(rain);
    if (!rain || !sec || lv_obj_get_x(rain) != 0 || lv_obj_get_y(rain) != 0 ||
        lv_obj_get_x(sec) != 0 || lv_obj_get_y(sec) != 0)
        fail("rasters did not return to home alignment");
    flight_ui_set_sectional(sim->ui, NULL, 0, 0);
    flight_ui_set_wx_layers(sim->ui, 0);
    sim->view.rain = NULL;
    sim->view.rain_status = NULL;
    click(800, 552);
    flight_ui_render(sim->ui, &sim->view);
    restyle_view(sim);
    puts("Follow anchored rain + sectional rasters aligned at every anchor and returned home");
}

/* FC-26 verification video (host simulator). FLIGHT_SIM_POLISH_DIR=<dir>
 * FLIGHT_SIM_CHART=<raw BGRA> FLIGHT_SIM_CHART_GEOM="x0 y0 w h" (home-screen pixels
 * of the chart's top-left and its size). The chart is a mosaic of LIVE FAA VFR
 * Sectional tiles (zoom 9, fetched 2026-12-17) wider than the screen; each
 * emulated fetch crops the 1024x600 window for the requested anchor, exactly
 * what the firmware builds for flight_map_offset(). Rain cells and wind are
 * SYNTHETIC (geo-fixed) so their alignment can be seen. Fetches land after a
 * fixed latency; the previous raster stays at its own anchor meanwhile. */
typedef struct {
    float east, north; /* anchor of the shown raster */
    float want_east, want_north, pend_east, pend_north;
    int pending_at, changed_at;
    bool have;
} sim_layer;

static void sim_layer_step(sim_layer *l, bool following, float ve, float vn, float threshold,
                           int frame, int latency)
{
    const bool exact = frame - l->changed_at >= FLIGHT_LAYER_EXACT_S * 30;
    if (flight_layer_anchor_update(following, ve, vn, threshold, exact, &l->want_east, &l->want_north))
        l->changed_at = frame;
    if (l->pending_at < 0 && (!l->have || l->want_east != l->east || l->want_north != l->north)) {
        l->pend_east = l->want_east;
        l->pend_north = l->want_north;
        l->pending_at = frame + latency;
    }
}

static bool sim_layer_lands(sim_layer *l, int frame)
{
    if (l->pending_at < 0 || frame < l->pending_at) return false;
    l->east = l->pend_east;
    l->north = l->pend_north;
    l->pending_at = -1;
    l->have = true;
    return true;
}

static void paint_chart(uint32_t *dst, const uint32_t *chart, int x0, int y0, int w, int h,
                        float ae, float an)
{
    int sx, sy;
    flight_view_layer_shift(ae, an, &sx, &sy);
    for (int y = 0; y < FLIGHT_UI_HEIGHT; ++y) {
        const int cy = y - sy - y0;
        for (int x = 0; x < FLIGHT_UI_WIDTH; ++x) {
            const int cx = x - sx - x0;
            dst[y * FLIGHT_UI_WIDTH + x] = cx >= 0 && cx < w && cy >= 0 && cy < h ? chart[cy * w + cx] : 0;
        }
    }
}

static void paint_rain(uint32_t *dst, float ae, float an)
{
    static const float cells[][3] = {{0.9f, 0.55f, 0.22f}, {1.6f, -0.35f, 0.30f}, {2.4f, 0.75f, 0.25f},
                                     {3.1f, 0.10f, 0.28f}, {-0.5f, 0.6f, 0.18f}, {0.3f, -0.6f, 0.2f}};
    int sx, sy;
    flight_view_layer_shift(ae, an, &sx, &sy);
    for (int y = 0; y < FLIGHT_UI_HEIGHT; ++y) {
        for (int x = 0; x < FLIGHT_UI_WIDTH; ++x) {
            /* home-relative point under this raster pixel */
            const float e = (x - sx - FLIGHT_UI_WIDTH / 2.0f) / 300.0f;
            const float n = (FLIGHT_UI_HEIGHT / 2.0f - (y - sy)) / 300.0f;
            float v = 0;
            for (unsigned i = 0; i < sizeof cells / sizeof *cells; ++i) {
                const float de = (e - cells[i][0]) / cells[i][2], dn = (n - cells[i][1]) / cells[i][2];
                v += expf(-(de * de + dn * dn));
            }
            uint32_t c = 0;
            if (v > 0.75f) c = 0xd0e8c000u;      /* yellow core */
            else if (v > 0.45f) c = 0xb028c850u; /* green */
            else if (v > 0.25f) c = 0x8020a060u; /* light green */
            dst[y * FLIGHT_UI_WIDTH + x] = c;
        }
    }
}

static void wx_cells_for(flight_ui_wx_cell *cells, size_t *count, float ae, float an)
{
    size_t n = 0;
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 13; ++c) {
            const float e = ae - 3.41f + c * (6.83f / 12), no = an - 2.0f + r * (4.0f / 7);
            cells[n++] = (flight_ui_wx_cell){.east = e, .north = no, .wind_valid = true,
                .wind_kt = 12 + 6 * sinf(e * 0.9f), .wind_from_deg = 250 + 25 * cosf(no + e * 0.4f),
                .temp_valid = true, .temp_f = 61 - 3 * no + e};
        }
    }
    *count = n;
}

static void follow_polish_sequence(simulation *sim, const char *dir)
{
    const char *chart_path = getenv("FLIGHT_SIM_CHART"), *geom = getenv("FLIGHT_SIM_CHART_GEOM");
    int x0 = 0, y0 = 0, cw = 0, ch = 0;
    if (!chart_path || !geom || sscanf(geom, "%d %d %d %d", &x0, &y0, &cw, &ch) != 4 || cw <= 0 || ch <= 0)
        fail("FLIGHT_SIM_CHART and FLIGHT_SIM_CHART_GEOM required");
    uint32_t *chart = malloc((size_t)cw * ch * 4);
    FILE *file = fopen(chart_path, "rb");
    if (!chart || !file || fread(chart, 4, (size_t)cw * ch, file) != (size_t)cw * ch) fail("chart read");
    fclose(file);
    enum { N = FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT };
    /* Sectional: pinned home slot + ping-pong follow slot; rain: ping-pong. */
    uint32_t *sec_home = malloc(N * 4), *sec_away[2] = {malloc(N * 4), malloc(N * 4)};
    uint32_t *rain_buf[2] = {malloc(N * 4), malloc(N * 4)};
    if (!sec_home || !sec_away[0] || !sec_away[1] || !rain_buf[0] || !rain_buf[1]) fail("oom");
    static lv_image_dsc_t sec_dsc[3], rain_dsc[2];
    for (int i = 0; i < 3; ++i)
        sec_dsc[i] = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
            .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 4},
            .data = (const uint8_t *)(i == 0 ? sec_home : sec_away[i - 1]), .data_size = N * 4};
    for (int i = 0; i < 2; ++i)
        rain_dsc[i] = (lv_image_dsc_t){.header = sec_dsc[0].header, .data = (const uint8_t *)rain_buf[i],
                                       .data_size = N * 4};
    const int fps = 30, total = 18 * fps, follow_start = 2 * fps, follow_end = 13 * fps;
    static flight_ui_track tracks[10];
    static float trail[FLIGHT_UI_TRAIL_POINTS][2];
    static flight_ui_wx_cell cells[FLIGHT_UI_WX_CELLS];
    size_t trail_n = 0, cell_count = 0;
    restyle_view(sim);
    memcpy(tracks, sim->view.tracks, sizeof tracks);
    sim->view.tracks = tracks;
    flight_ui_restore(sim->ui, 250, false, 0);
    for (unsigned i = 0; i < 24; ++i) pump();
    if (!flight_ui_rain_enabled(sim->ui)) click(800, 552);
    if (!flight_ui_rain_enabled(sim->ui)) fail("rain did not enable");
    flight_ui_set_wx_airports(sim->ui, live_airports, sizeof live_airports / sizeof live_airports[0]);
    flight_ui_set_wx_layers(sim->ui, FLIGHT_WX_LAYER_SECTIONAL | FLIGHT_WX_LAYER_WIND | FLIGHT_WX_LAYER_CATEGORY);
    flight_ui_set_wx_status(sim->ui, "SIM: Sectional = live FAA tiles | rain, wind = synthetic | airports = live METAR");
    sim->view.rain_status = "SIM: synthetic rain cells, re-fetched around the follow view";
    /* Home rasters are already loaded before the video starts. */
    paint_chart(sec_home, chart, x0, y0, cw, ch, 0, 0);
    paint_rain(rain_buf[0], 0, 0);
    wx_cells_for(cells, &cell_count, 0, 0);
    flight_ui_set_wx_grid(sim->ui, cells, cell_count);
    sim_layer sec = {.pending_at = -1, .have = true}, rain = {.pending_at = -1, .have = true},
              wx = {.pending_at = -1, .have = true};
    float away_east = 0, away_north = 0;
    bool have_away = false;
    unsigned away_which = 0, rain_which = 0;
    const lv_image_dsc_t *sec_shown = &sec_dsc[0];
    float sec_shown_e = 0, sec_shown_n = 0;
    sim->view.rain = &rain_dsc[0];
    flight_ui_set_sectional(sim->ui, sec_shown, 0, 0);
    const float e0 = -0.35f, n0 = -0.25f, e1 = 2.75f, n1 = 0.55f;
    unsigned worst_gap = 0;
    char path[512];
    for (int f = 0; f < total; ++f) {
        const bool following = f >= follow_start && f < follow_end;
        const int step = f / fps;
        float t = (step * fps - follow_start) / (float)(follow_end - follow_start);
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        const float pe = e0 + (e1 - e0) * t;
        const float pn = n0 + (n1 - n0) * t + 0.12f * sinf(t * 6.0f);
        tracks[0].east = pe;
        tracks[0].north = pn;
        tracks[0].ground_track_deg = 78;
        if (following && (f % fps == 0 || trail_n == 0)) {
            if (f == follow_start) trail_n = 0;
            if (trail_n < FLIGHT_UI_TRAIL_POINTS) {
                trail[trail_n][0] = pe;
                trail[trail_n][1] = pn;
                trail_n++;
            }
        }
        if (f == follow_start) {
            sim->view.selected_id = "abcdef";
            sim->view.detail = "SWA1423   |   Boeing 737-800 (B738)   |   31,000 ft\nPosition 1 s old\n"
                               "Ground speed   441 kt\nTrack   078 deg\nSquawk   4521";
        }
        if (f == follow_end) {
            sim->view.selected_id = NULL;
            sim->view.detail = NULL;
            memmove(&tracks[0], &tracks[1], sizeof tracks[0] * 9);
            sim->view.track_count = 9;
        }
        sim->view.follow = following ? "FOLLOWING  SWA1423" : NULL;
        sim->view.follow_id = "abcdef";
        sim->view.trail = following && trail_n ? &trail[0][0] : NULL;
        sim->view.trail_points = following ? trail_n : 0;

        /* Emulated layer fetches around the follow view (the firmware's policy). */
        /* Anchor on the camera target (firmware: flight_ui_get_view_target()). The
         * target is the followed plane as rendered last frame. */
        float ve, vn, te, tn;
        flight_ui_get_view(sim->ui, &ve, &vn);
        flight_ui_get_view_target(sim->ui, &te, &tn);
        sim_layer_step(&sec, following, te, tn, FLIGHT_LAYER_RECENTER_RADII, f, 24);
        sim_layer_step(&rain, following, te, tn, FLIGHT_LAYER_RECENTER_RADII, f, 15);
        sim_layer_step(&wx, following, te, tn, FLIGHT_WX_RECENTER_RADII, f, 30);
        if (sim_layer_lands(&sec, f) && (sec.east != 0 || sec.north != 0)) {
            away_which ^= 1;
            paint_chart(sec_away[away_which], chart, x0, y0, cw, ch, sec.east, sec.north);
            lv_image_cache_drop(&sec_dsc[1 + away_which]);
            away_east = sec.east;
            away_north = sec.north;
            have_away = true;
        }
        if (sim_layer_lands(&rain, f)) {
            rain_which ^= 1;
            paint_rain(rain_buf[rain_which], rain.east, rain.north);
            lv_image_cache_drop(&rain_dsc[rain_which]);
            sim->view.rain = &rain_dsc[rain_which];
            sim->view.rain_anchor_east = rain.east;
            sim->view.rain_anchor_north = rain.north;
        }
        if (sim_layer_lands(&wx, f)) {
            wx_cells_for(cells, &cell_count, wx.east, wx.north);
            flight_ui_set_wx_grid(sim->ui, cells, cell_count);
        }
        /* Show the slot leaving the smaller uncovered strip (firmware rule). */
        const unsigned home_gap = flight_view_anchor_gap(ve, vn, 0, 0);
        const unsigned away_gap = have_away ? flight_view_anchor_gap(ve, vn, away_east, away_north) : ~0u;
        if (away_gap < home_gap) {
            sec_shown = &sec_dsc[1 + away_which];
            sec_shown_e = away_east;
            sec_shown_n = away_north;
        } else {
            sec_shown = &sec_dsc[0];
            sec_shown_e = sec_shown_n = 0;
        }
        flight_ui_set_sectional(sim->ui, sec_shown, sec_shown_e, sec_shown_n);
        if (!following && ve == 0 && vn == 0) have_away = false;

        follow_frame(sim);
        flight_ui_get_view(sim->ui, &ve, &vn);
        const unsigned gap = flight_view_anchor_gap(ve, vn, sec_shown_e, sec_shown_n);
        if (gap > worst_gap) worst_gap = gap;
        snprintf(path, sizeof path, "%s/frame-%04d.bmp", dir, f);
        capture(path);
        if (f % fps == 0)
            printf("t=%2ds follow=%d plane=(%.2f, %.2f) view=(%.3f, %.3f) sectional@(%.3f, %.3f) rain@(%.3f, %.3f) "
                   "wx@(%.2f, %.2f) gap=%u px\n", f / fps, following, pe, pn, ve, vn, sec_shown_e, sec_shown_n,
                   sim->view.rain_anchor_east, sim->view.rain_anchor_north, wx.east, wx.north, gap);
    }
    float ve, vn;
    flight_ui_get_view(sim->ui, &ve, &vn);
    if (fabsf(ve) > 0.01f || fabsf(vn) > 0.01f) fail("view did not return home after follow ended");
    printf("Follow polish sequence done; worst uncovered sectional strip %u px of %u\n", worst_gap, (unsigned)N);
    flight_ui_set_sectional(sim->ui, NULL, 0, 0);
    sim->view.rain = NULL;
    flight_ui_render(sim->ui, &sim->view);
    lv_refr_now(NULL);
    free(chart);
    free(sec_home);
    free(sec_away[0]);
    free(sec_away[1]);
    free(rain_buf[0]);
    free(rain_buf[1]);
}


/* Regression (PR #81 video: "it jumps"): feed positions arrive once per second, and the
 * old camera eased toward each new position, lurching at the start of every second and
 * nearly stopping before the next. In steady follow the camera must pan at a nearly
 * constant per-frame speed, every layer must translate by exactly the camera shift
 * (basemap/photo, night lights, sectional, rain), and the followed marker must stay
 * pinned at the screen centre. */
static lv_obj_t *find_marker_label(const char *prefix)
{
    lv_obj_t *map = lv_obj_get_child(lv_obj_get_child(lv_screen_active(), 0), 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(map); ++i) {
        lv_obj_t *child = lv_obj_get_child(map, (int32_t)i);
        if (!lv_obj_check_type(child, &lv_button_class) || lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) continue;
        lv_obj_t *label = lv_obj_get_child(child, 0);
        if (label && lv_obj_check_type(label, &lv_label_class) && !strncmp(lv_label_get_text(label), prefix, strlen(prefix)))
            return child;
    }
    return NULL;
}

static void test_follow_smooth_pan(simulation *sim)
{
    enum { FPS = 30, SECONDS = 12, START = 3 };
    static uint32_t pixels[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT];
    static const lv_image_dsc_t rain_dsc = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 4},
        .data = (const uint8_t *)pixels, .data_size = sizeof pixels};
    static const lv_image_dsc_t sec_dsc = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 4},
        .data = (const uint8_t *)pixels, .data_size = sizeof pixels};
    static flight_ui_track tracks[10];
    restyle_view(sim);
    flight_ui_restore(sim->ui, 250, false, 0);
    for (unsigned i = 0; i < 48; ++i) pump();
    memcpy(tracks, sim->view.tracks, sizeof tracks);
    sim->view.tracks = tracks;
    if (!flight_ui_rain_enabled(sim->ui)) click(800, 552);
    sim->view.rain = &rain_dsc;
    sim->view.rain_status = "RainViewer.com | Fixture raster";
    sim->view.rain_anchor_east = 0.3f;
    sim->view.rain_anchor_north = -0.1f;
    flight_ui_set_wx_layers(sim->ui, FLIGHT_WX_LAYER_SECTIONAL);
    flight_ui_set_sectional(sim->ui, &sec_dsc, 0.2f, 0.05f);
    sim->view.selected_id = "abcdef";
    sim->view.detail = "follow fixture";
    sim->view.follow = "FOLLOWING SWA1423";
    sim->view.follow_id = "abcdef";
    lv_obj_t *map = lv_obj_get_child(lv_obj_get_child(lv_screen_active(), 0), 0);
    lv_obj_t *photo = NULL, *lights = NULL;
    for (uint32_t i = 0; i < lv_obj_get_child_count(map); ++i) {
        lv_obj_t *c = lv_obj_get_child(map, (int32_t)i);
        if (!lv_obj_check_type(c, &lv_image_class)) continue;
        if (!photo) photo = c; else if (!lights) lights = c;
    }
    int step[SECONDS * FPS];
    int prev_sx = 0, prev_sy = 0, checked = 0, worst_centre = 0;
    for (int f = 0; f < SECONDS * FPS; ++f) {
        const int sec = f / FPS; /* one-second feed steps */
        const float t = (float)sec / (float)SECONDS;
        tracks[0].east = -0.35f + 3.1f * t;
        tracks[0].north = -0.25f + 0.8f * t + 0.12f * sinf(t * 6.0f);
        follow_frame(sim);
        float ve, vn;
        int sx, sy, ax, ay, dx, dy;
        flight_ui_get_view(sim->ui, &ve, &vn);
        flight_view_layer_shift(ve, vn, &sx, &sy);
        lv_obj_update_layout(map);
        if (f >= START * FPS) {
            step[checked++] = abs(sx - prev_sx) + abs(sy - prev_sy);
            /* Every layer moves by the same whole-pixel camera shift. */
            flight_view_layer_shift(0.3f, -0.1f, &ax, &ay);
            lv_obj_t *rain = find_map_image(&rain_dsc), *sec = find_map_image(&sec_dsc);
            flight_view_layer_shift(0.2f, 0.05f, &dx, &dy);
            if (!rain || !sec || lv_obj_get_x_aligned(rain) != sx - ax || lv_obj_get_y_aligned(rain) != sy - ay ||
                lv_obj_get_x_aligned(sec) != sx - dx || lv_obj_get_y_aligned(sec) != sy - dy)
                fail("rain/sectional raster did not pan in lockstep with the follow camera");
            if (photo && (lv_obj_get_x_aligned(photo) != sx || lv_obj_get_y_aligned(photo) != sy))
                fail("basemap did not pan in lockstep with the follow camera");
            if (lights && (lv_obj_get_x_aligned(lights) != sx || lv_obj_get_y_aligned(lights) != sy))
                fail("night lights did not pan in lockstep with the follow camera");
            lv_obj_t *mk = find_marker_label("SWA1423");
            if (!mk) fail("followed marker missing");
            lv_area_t a;
            lv_obj_get_coords(mk, &a);
            const int mx = abs((a.x1 + a.x2) / 2 - FLIGHT_UI_WIDTH / 2);
            if (mx > worst_centre) worst_centre = mx;
        }
        prev_sx = sx;
        prev_sy = sy;
    }
    /* Per-frame speed vs the average. Lurching shows as steps several times the
     * average right after each feed update and ~0 later in the second. */
    double sum = 0;
    for (int i = 0; i < checked; ++i) sum += step[i];
    const double avg = sum / checked;
    int spikes = 0, stalls = 0, max_step = 0;
    for (int i = 0; i < checked; ++i) {
        if (step[i] > max_step) max_step = step[i];
        if (step[i] > 2.0 * avg + 1) ++spikes;
        if (step[i] == 0) ++stalls;
    }
    printf("Follow smooth pan: avg step %.2f px, max %d px, spikes %d, stalled frames %d/%d, marker centre offset <= %d px\n",
           avg, max_step, spikes, stalls, checked, worst_centre);
    if (avg < 0.5) fail("follow camera barely moved");
    if (spikes) fail("follow camera lurched (1 Hz stop-and-go steps)");
    if (stalls > checked / 4) fail("follow camera stalled between feed updates");
    if (worst_centre > 3) fail("followed marker did not stay centred while panning");
    sim->view.selected_id = NULL;
    sim->view.detail = NULL;
    sim->view.follow = NULL;
    sim->view.rain = NULL;
    sim->view.rain_status = NULL;
    sim->view.rain_anchor_east = sim->view.rain_anchor_north = 0;
    flight_ui_set_sectional(sim->ui, NULL, 0, 0);
    flight_ui_set_wx_layers(sim->ui, 0);
    if (flight_ui_rain_enabled(sim->ui)) click(800, 552);
    for (int f = 0; f < 90; ++f) follow_frame(sim);
    restyle_view(sim);
}

int main(int argc, char **argv)
{
    lv_init();
    bool testing = argc == 2 && strcmp(argv[1], "--test") == 0;
    lv_sdl_window_create(FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    if (testing) {
        deterministic_clock = true;
        test_tick = lv_tick_get();
        lv_tick_set_cb(test_clock);
    }
    lv_sdl_mouse_create();
    simulation sim = {.tracks = {
        {.id = "abcdef", .label = "SIM100", .true_heading_deg = 40, .true_heading_known = true},
        {.id = "bcdef0", .label = "SIM204", .ground_track_deg = 260, .ground_track_known = true},
    }, .view = {
        .status = "Simulator fixture",
        .location = "Fixture home",
        .traffic = "2 simulated aircraft",
        .weather = "Fixture METAR sample",
        .map_status = "Photo unavailable",
        .track_count = 2
    }};
    sim.view.tracks = sim.tracks;
    project_fixture(&sim, 250);
    sim.ui = flight_ui_create(lv_screen_active(), dispatch, &sim);
    if (!sim.ui) return EXIT_FAILURE;
    flight_ui_restore(sim.ui, 250, false, 0);
    flight_ui_render(sim.ui, &sim.view);
    pump();
    const char *restyle_shots = getenv("FLIGHT_SIM_RESTYLE_DIR");
    if (!testing && restyle_shots) {
        test_restyle(&sim, restyle_shots);
        flight_ui_destroy(sim.ui);
        lv_deinit();
        return EXIT_SUCCESS;
    }
    const char *follow_dir = getenv("FLIGHT_SIM_FOLLOW_DIR");
    if (!testing && follow_dir) {
        follow_sequence(&sim, follow_dir);
        flight_ui_destroy(sim.ui);
        lv_deinit();
        return EXIT_SUCCESS;
    }
    const char *polish_dir = getenv("FLIGHT_SIM_POLISH_DIR");
    if (!testing && polish_dir) {
        /* The SDL driver drives LVGL from the wall clock, so lv_tick_inc() in the
         * sequence is ignored and 33 ms animation timers fired only every other
         * captured frame (every second frame identical: 15 fps judder in the video).
         * Drive LVGL from the simulated 30 fps clock instead. */
        deterministic_clock = true;
        test_tick = lv_tick_get();
        lv_tick_set_cb(test_clock);
        follow_polish_sequence(&sim, polish_dir);
        flight_ui_destroy(sim.ui);
        lv_deinit();
        return EXIT_SUCCESS;
    }
    const char *layers_dir = getenv("FLIGHT_SIM_LAYERS_DIR");
    if (!testing && layers_dir) {
        layers_sequence(&sim, layers_dir);
        flight_ui_destroy(sim.ui);
        lv_deinit();
        return EXIT_SUCCESS;
    }
    if (testing) {
        test(&sim);
        test_restyle(&sim, NULL);
        test_follow_offscreen(&sim);
        test_follow_panel_steady(&sim);
        test_follow_clips_other_detail(&sim);
        test_follow_anchored_layers(&sim);
        test_follow_smooth_pan(&sim);
        flight_ui_destroy(sim.ui);
        lv_deinit();
        return EXIT_SUCCESS;
    }
    while (SDL_GetWindowFromID(1)) {
        lv_timer_handler();
        SDL_Delay(5);
    }
    return EXIT_SUCCESS;
}
