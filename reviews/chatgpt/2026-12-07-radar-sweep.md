# Radar sweep and bolder rings

Ring borders are 3 px with their existing dark outline. The same selected color applies to the beam and its fading 60° trail on radar and satellite maps. The beam completes a clockwise revolution in six seconds. The LVGL timer limits invalidation to the bounds of the previous and current sweep. The overlay is transparent, accepts no input, and stays beneath aircraft markers. There are no new saved settings.

- The 1024×600 SDL touch regression passed. A second simulator run used native Tucson imagery and captured a six-second MP4 at 25 fps. Pixel sampling at a fixed distance from the center confirmed clockwise progression and a brighter trail near the beam than farther behind it.
- Both Waveshare 7B ESP32-P4 variants compiled, passed the app partition check, and packaged successfully. Approximate app flash sizes were 0x15ae00 bytes (early) and 0x15b4f0 bytes (rev3).
- Physical display smoothness and responsiveness under Wi-Fi and SD activity await board validation.
