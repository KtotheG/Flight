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
controller, Wi-Fi, NVS and SD are outside this simulator's coverage.
