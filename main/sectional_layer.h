#pragma once
#include "flight_map.h"
#include "flight_ui.h"

/* FC-25 FAA VFR Sectional layer. Called by the application while holding the
 * display lock, after wx_layer_update(). Fetches only while the Sectional
 * toggle is on; failures keep the previous composite and never abort.
 * map is the HOME viewport. While following, the chart is re-fetched around the
 * follow view (flight_layer_anchor_update) and the home chart stays pinned. */
void sectional_layer_update(flight_ui *ui, const flight_map *map, uint32_t generation,
                            bool online, bool following);
