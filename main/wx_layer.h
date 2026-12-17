#pragma once
#include "flight_map.h"
#include "flight_ui.h"

/* FC-23: called by the application while holding the display lock, before rendering.
 * Starts/feeds a low-priority worker that fetches the Open-Meteo grid and the
 * aviationweather.gov METAR categories only while one of those layers is enabled.
 * A failed fetch keeps the previous samples (marked stale) and never aborts. */
void wx_layer_update(flight_ui *ui, const flight_map *map, uint32_t generation, int64_t now,
                     bool online);
