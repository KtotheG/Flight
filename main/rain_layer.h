#pragma once
#include "flight_map.h"
#include "flight_ui.h"

/* Called by the application while holding the display lock, before rendering. */
void rain_layer_update(flight_ui_view *view, bool enabled, const flight_map *map,
                       uint32_t generation, int64_t now, bool online);
