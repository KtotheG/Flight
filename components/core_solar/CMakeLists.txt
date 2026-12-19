# ESP-IDF component. Not yet compiled against ESP-IDF.
idf_component_register(
    SRCS "core_solar.c"
    INCLUDE_DIRS "include"
    REQUIRES core_location)
