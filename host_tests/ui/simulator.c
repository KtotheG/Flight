#include "flight_ui.h"
#include "flight_map.h"
#include "src/drivers/sdl/lv_sdl_mouse.h"
#include "src/drivers/sdl/lv_sdl_window.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
        if (!lv_obj_has_flag(lv_obj_get_child(map, 3), LV_OBJ_FLAG_HIDDEN)) exit(EXIT_FAILURE);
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

static void expect_controls(lv_obj_t *root, bool shown)
{
    const int children[] = {1, 3, 4};
    for (size_t i = 0; i < sizeof children / sizeof *children; ++i) {
        if (lv_obj_has_flag(lv_obj_get_child(root, children[i]), LV_OBJ_FLAG_HIDDEN) == shown) {
            fputs("Controls visibility does not match map mode\n", stderr);
            exit(EXIT_FAILURE);
        }
    }
}

static void expect_detail(lv_obj_t *root, const char *expected)
{
    lv_obj_t *card = lv_obj_get_child(root, 5);
    lv_obj_t *body = lv_obj_get_child(card, 2);
    if (lv_obj_has_flag(card, LV_OBJ_FLAG_HIDDEN) != !expected ||
        lv_obj_has_flag(lv_obj_get_child(root, 4), LV_OBJ_FLAG_HIDDEN) != !!expected ||
        strcmp(lv_label_get_text(lv_obj_get_child(body, 0)), expected ? expected : "")) {
        fputs("Aircraft details and weather visibility disagree with selection\n", stderr);
        exit(EXIT_FAILURE);
    }
}

static void test(simulation *sim)
{
    lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
    expect_controls(root, false);
    lv_obj_t *map = lv_obj_get_child(root, 0);
    lv_obj_t *outer_ring = lv_obj_get_child(map, 6);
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
    lv_obj_t *layer = lv_obj_get_child(map, 3);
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
    lv_obj_t *caption = lv_obj_get_child(root, -4);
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
    sim->tracks[0] = (flight_ui_track){"123456", "SIM300", 0, 0};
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
                                .map_status = "SD unavailable"};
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

    const char *capture_path = getenv("FLIGHT_SIM_SCREENSHOT");
    const char *aerial = getenv("FLIGHT_SIM_AERIAL");
    const char *lights = getenv("FLIGHT_SIM_LIGHTS");
    if (capture_path) {
        static const flight_ui_track photo_tracks[] = {
            {"abcdef", "SIM100", 0, 0}, {"bcdef0", "SIM204", -0.82f, -0.38f}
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
        expect_controls(root, true);
    }
    for (int i = 4; i <= 6; ++i) {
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
    if (!lv_color_eq(lv_obj_get_style_border_color(west_marker, 0), lv_color_hex(0xffc45b))) {
        fputs("Selection highlight did not follow ring color\n", stderr);
        exit(EXIT_FAILURE);
    }
    /* East/west jitter should not move Close out from under the finger when
     * the selected marker is clear of both possible card locations. */
    const float positions[] = {0.17f, 0.19f, -0.19f, -0.17f, 0.19f};
    const int sides[] = {16, 16, 620, 620, 16};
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
    expect_controls(root, true);
    /* The same aircraft is visible with imagery and must disappear when the
       requested Photo view falls back to radar. */
    static const uint8_t full_pixels[FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT * 2];
    static const lv_image_dsc_t full_photo = {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                   .w = FLIGHT_UI_WIDTH, .h = FLIGHT_UI_HEIGHT, .stride = FLIGHT_UI_WIDTH * 2},
        .data = full_pixels, .data_size = sizeof full_pixels
    };
    const flight_ui_track outside = {"abcdef", "SIM100", 1.25f, 0};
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
    puts("SDL pointer workflow passed: range, mode, theme, track details, scroll, expiry, switch, close, five weather tabs, "
         "report scrolling, full-screen map, controls toggle, ICAO keyboard, relocation confirmation/cancel, offline view, and ring colors");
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
    simulation sim = {.tracks = {{"abcdef", "SIM100", 0, 0}, {"bcdef0", "SIM204", 0, 0}}, .view = {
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
    if (testing) {
        test(&sim);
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
