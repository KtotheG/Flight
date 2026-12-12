#ifndef FLIGHT_RADAR_PIXELS_H
#define FLIGHT_RADAR_PIXELS_H

#include "flight_radar_tiles.h"

#define FLIGHT_RADAR_CANVAS_BYTES (4U * FLIGHT_MAP_WIDTH * FLIGHT_MAP_HEIGHT)
#define FLIGHT_RADAR_RGBA_BYTES (4U * 256U * 256U)

/* Paint one tile into an unpublished, tightly packed 1024x600 straight BGRA
 * canvas (LVGL ARGB8888 on little-endian P4). Input is a distinct, decoded
 * 256x256 straight RGBA buffer. Caller verifies both buffer sizes and tile
 * identity, then publishes only after the entire timestamped mask succeeds.
 * No blending, allocation or network access. Up to 1024 bytes of X lookup. */
bool flight_radar_paint(uint8_t *canvas, const flight_radar_plan *plan,
                        unsigned i, const uint8_t *rgba);

#endif
