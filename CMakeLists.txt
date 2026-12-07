cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(PROJECT_VER "0.4.0-candidate")
project(airspace_personal)

# Waveshare BSP 2.0.0 calls memcpy without including its declaration.
idf_component_get_property(board waveshare__esp32_p4_wifi6_touch_lcd_7b COMPONENT_LIB)
target_compile_options(${board} PRIVATE -include string.h)
