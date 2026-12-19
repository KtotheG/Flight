# ESP-IDF component. (Host tests build these sources via host_tests/core/CMakeLists.txt.)
# NOTE: not yet compiled against ESP-IDF — see reviews/grok evidence note.
idf_component_register(
    SRCS "core_location.c" "core_location_nvs.c"
    INCLUDE_DIRS "include"
    REQUIRES nvs_flash)
