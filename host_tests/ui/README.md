# Flight touchscreen simulator

Install a C compiler, CMake, and SDL2 development headers. Check out LVGL tag
`v9.3.0` at a path of your choice.

```sh
cmake -S host_tests/ui -B build/simulator -DLVGL_DIR=/path/to/lvgl
cmake --build build/simulator --parallel
ctest --test-dir build/simulator --output-on-failure
./build/simulator/flight_simulator
```

The 1024×600 SDL window runs the same LVGL widgets and callbacks as the board.
The runner supplies labeled fixtures. The automated workflow sends SDL pointer
events, including touches on the LVGL keyboard. The LCD, physical touch
controller, Wi-Fi, NVS and the onboard-flash map cache are outside this simulator's coverage.

Tap a marker to inspect its position and aircraft details. The panel moves to
the left for an eastern marker. Drag inside the details to scroll. Close clears
the selection and restores the airport panel. Done hides the controls while
keeping the selected marker highlighted. Settings changes the ring, sweep and
selection color together.

To capture the synthetic aircraft detail view during the pointer test, run

```sh
SDL_VIDEODRIVER=dummy FLIGHT_SIM_DETAIL=detail.bmp ./build/simulator/flight_simulator --test
```

The simulator withdraws a track to test expiry handling in the UI. It supplies
fixture text directly, so this test does not verify provider fields or timing.
