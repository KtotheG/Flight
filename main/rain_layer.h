#pragma once
#include "flight_map.h"
#include "flight_ui.h"

/* Called by the application while holding the display lock, before rendering. */
/* map is the HOME viewport; while view->follow is set the raster is re-fetched
 * around the follow view and published with view->rain_anchor_east/north. */
void rain_layer_update(flight_ui_view *view, const flight_ui *ui, bool enabled,
                       const flight_map *map, uint32_t generation, int64_t now, bool online);
