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
        project_fixture(sim, value);
    } else if (action == FLIGHT_UI_WEATHER) {
        const char *const reports[] = {
            "Fixture METAR sample", "Fixture TAF sample",
            "ATIS unavailable", "ASOS unavailable", "AWOS unavailable"
        };
        sim->view.weather = reports[value];
    } else if (action == FLIGHT_UI_TRACK) {
        sim->view.traffic = "Fixture aircraft SIM100\nAltitude 5200 ft";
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

static void scroll_report(void)
{
    SDL_Event event = {0};
    event.button.windowID = SDL_GetWindowID(sim_window());
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 810;
    event.button.y = 515;
    event.type = SDL_MOUSEBUTTONDOWN;
    SDL_PushEvent(&event);
    pump();
    for (int y = 490; y >= 365; y -= 25) {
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
    event.button.y = 365;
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

static void expect_bearing_pixels(int nose_x, int nose_y)
{
    enum { SAMPLE_RADIUS = 7, SAMPLE_WIDTH = 2 * SAMPLE_RADIUS + 1 };
    uint32_t pixels[SAMPLE_WIDTH][SAMPLE_WIDTH];
    /* The test aircraft stays at the map origin. Sample the icon, not its
       label or widget metadata, to check the actual composed framebuffer. */
    SDL_Rect patch = {FLIGHT_UI_WIDTH / 2 - SAMPLE_RADIUS,
                      FLIGHT_UI_HEIGHT / 2 - SAMPLE_RADIUS,
                      SAMPLE_WIDTH, SAMPLE_WIDTH};
    SDL_Renderer *renderer = SDL_GetRenderer(sim_window());
    if (SDL_RenderReadPixels(renderer, &patch, SDL_PIXELFORMAT_ARGB8888, pixels, sizeof pixels[0])) {
        fprintf(stderr, "Could not read marker pixels: %s\n", SDL_GetError());
        exit(EXIT_FAILURE);
    }
    static const int axes[][2] = {{0, 0}, {0, -7}, {7, 0}, {0, 7}, {-7, 0}};
    for (size_t i = 0; i < sizeof axes / sizeof *axes; ++i) {
        int x = axes[i][0], y = axes[i][1];
        uint32_t rgb = pixels[y + SAMPLE_RADIUS][x + SAMPLE_RADIUS] & 0x00ffffffu;
        bool white = ((rgb >> 16) & 255) >= 145 && ((rgb >> 8) & 255) >= 190 && (rgb & 255) >= 235;
        if (white != (i == 0 || (x == nose_x && y == nose_y))) {
            fprintf(stderr, "Bearing (%d, %d) at pixel (%d, %d): %06x\n",
                    nose_x, nose_y, x, y, (unsigned)rgb);
            exit(EXIT_FAILURE);
        }
    }
}

static void test_marker_bearings(simulation *sim)
{
    flight_ui_track at_home = {.id = "abcdef", .label = "SIM100"};
    sim->view.tracks = &at_home;
    sim->view.track_count = 1;
    /* Reuse the same marker and position to exercise direction repaint. */
    const struct {
        float heading, track;
        bool heading_known, track_known;
        int nose_x, nose_y;
    } cases[] = {
        {90, 180, true, true, 7, 0},  /* True heading takes precedence. */
        {90, 180, false, true, 0, 7}, /* Only ground track is available. */
        {0, 270, true, true, 0, -7},  /* Zero is valid north. */
        {360, 270, true, true, -7, 0}, /* Invalid heading falls back. */
        {359.8f, 90, true, true, 0, -7}, /* Rounding wraps north. */
        {0, 0, false, false, 0, 0},   /* Unknown becomes a centered dot. */
        {360, -1, true, true, 0, 0}, /* Invalid directions also use a dot. */
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        at_home.true_heading_deg = cases[i].heading;
        at_home.ground_track_deg = cases[i].track;
        at_home.true_heading_known = cases[i].heading_known;
        at_home.ground_track_known = cases[i].track_known;
        flight_ui_render(sim->ui, &sim->view);
        pump();
        expect_bearing_pixels(cases[i].nose_x, cases[i].nose_y);
    }
    sim->view.tracks = sim->tracks;
    sim->view.track_count = 2;
}

static void test(simulation *sim)
{
    lv_obj_t *root = lv_obj_get_child(lv_screen_active(), 0);
    expect_controls(root, false);
    lv_obj_t *map = lv_obj_get_child(root, 0);
    lv_obj_t *outer_ring = lv_obj_get_child(map, 5);
    lv_obj_t *west_marker = lv_obj_get_child(map, -1);
    lv_area_t ring_before, ring_after, marker_before, marker_after;
    lv_obj_get_coords(outer_ring, &ring_before);
    lv_obj_get_coords(west_marker, &marker_before);
    const char *range_25_capture = getenv("FLIGHT_SIM_RADAR_25");
    const char *range_50_capture = getenv("FLIGHT_SIM_RADAR_50");
    if (range_25_capture) capture(range_25_capture);
    click(950, 570);
    expect_controls(root, true);
    click(85, 570);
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
    scroll_report();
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
        expect_controls(root, true);
    }
    for (int i = 3; i <= 5; ++i) {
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
    test_marker_bearings(sim);
    puts("SDL pointer workflow passed: range, mode, theme, track, bearing pixels, five weather tabs, "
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
