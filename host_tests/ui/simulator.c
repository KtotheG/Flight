#include "flight_ui.h"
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
} simulation;

static void dispatch(flight_ui_action action, unsigned value, const char *text, void *context)
{
    simulation *sim = context;
    sim->action = action;
    sim->value = value;
    ++sim->events;
    snprintf(sim->text, sizeof sim->text, "%s", text ? text : "");
    if (action == FLIGHT_UI_WEATHER) {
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

static void pump(void)
{
    for (int i = 0; i < 4; ++i) {
        SDL_Delay(12);
        lv_timer_handler();
    }
}

static void click(int x, int y)
{
    SDL_Window *window = SDL_GetKeyboardFocus();
    if (!window) window = SDL_GetWindowFromID(1);
    SDL_Event event = {0};
    event.button.windowID = SDL_GetWindowID(window);
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
    event.type = SDL_MOUSEBUTTONDOWN;
    SDL_PushEvent(&event);
    pump();
    event.type = SDL_MOUSEBUTTONUP;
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

static void test(simulation *sim)
{
    click(85, 570);
    expect(sim, FLIGHT_UI_RANGE, 50, "", 1);
    click(205, 570);
    expect(sim, FLIGHT_UI_MODE, 1, "", 2);
    click(310, 570);
    expect(sim, FLIGHT_UI_THEME, 1, "", 3);
    click(312, 296);
    expect(sim, FLIGHT_UI_TRACK, 0, "abcdef", 4);
    for (unsigned i = 0; i < 5; ++i) {
        click(670 + 72 * i, 236);
        expect(sim, FLIGHT_UI_WEATHER, i, "", 5 + i);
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
    click(312, 296);
    expect(sim, FLIGHT_UI_RELOCATE, 0, "", 11);
    puts("SDL pointer workflow passed: range, mode, theme, track, five weather tabs, "
         "ICAO keyboard, relocation confirmation/cancel, and offline view");
}

int main(int argc, char **argv)
{
    static const flight_ui_track tracks[] = {{"abcdef", "SIM100", 0, 0}};
    lv_init();
    lv_sdl_window_create(FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_sdl_mouse_create();
    simulation sim = {.view = {
        .status = "Simulator fixture",
        .location = "Fixture home",
        .traffic = "1 simulated aircraft",
        .weather = "Fixture METAR sample",
        .map_status = "Photo unavailable",
        .tracks = tracks, .track_count = 1
    }};
    sim.ui = flight_ui_create(lv_screen_active(), dispatch, &sim);
    if (!sim.ui) return EXIT_FAILURE;
    flight_ui_render(sim.ui, &sim.view);
    pump();
    if (argc == 2 && strcmp(argv[1], "--test") == 0) {
        test(&sim);
        flight_ui_destroy(sim.ui);
        lv_deinit();
        return EXIT_SUCCESS;
    }
    for (;;) {
        lv_timer_handler();
        SDL_Delay(5);
    }
}
