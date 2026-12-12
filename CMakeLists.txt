cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(PROJECT_VER "0.4.4-candidate")
project(airspace_personal)

# Waveshare BSP 2.0.0 calls memcpy without including its declaration.
idf_component_get_property(board waveshare__esp32_p4_wifi6_touch_lcd_7b COMPONENT_LIB)
target_compile_options(${board} PRIVATE -include string.h)

# ESP-Hosted 1.4.7 returns from a FreeRTOS task when the C6 SDIO probe fails.
# Keep the failed task inert and leave the offline UI running.
idf_component_get_property(hosted espressif__esp_hosted COMPONENT_LIB)
idf_component_get_property(hosted_dir espressif__esp_hosted COMPONENT_DIR)
set(sdio_source "${hosted_dir}/host/drivers/transport/sdio/sdio_drv.c")
file(READ "${sdio_source}" sdio_contents)
set(sdio_failure "ESP_LOGE(TAG, \"sdio card init failed\");\n\t\treturn;")
string(FIND "${sdio_contents}" "${sdio_failure}" sdio_failure_offset)
if(sdio_failure_offset LESS 0)
    message(FATAL_ERROR "ESP-Hosted SDIO fault path changed. Recheck the task-return fix.")
endif()
string(REPLACE "${sdio_failure}"
       "ESP_LOGE(TAG, \"sdio card init failed; suspending RX task\");\n\t\tvTaskSuspend(NULL);\n\t\treturn;"
       sdio_contents "${sdio_contents}")
set(sdio_patched "${CMAKE_CURRENT_BINARY_DIR}/flight_sdio_drv.c")
file(CONFIGURE OUTPUT "${sdio_patched}"
     CONTENT "#include \"freertos/FreeRTOS.h\"\n#include \"freertos/task.h\"\n${sdio_contents}" @ONLY)
set_source_files_properties("${sdio_source}" TARGET_DIRECTORY "${hosted}"
                            PROPERTIES HEADER_FILE_ONLY TRUE)
target_sources("${hosted}" PRIVATE "${sdio_patched}")

# Wi-Fi uses SDMMC slot 1. A failed C6 probe must leave the microSD on slot 0
# mounted. The 1.4.7 wrapper otherwise deinitializes both slots at once.
set(sdio_wrapper "${hosted_dir}/host/port/src/sdio_wrapper.c")
file(READ "${sdio_wrapper}" wrapper_contents)
string(REGEX MATCHALL "sdmmc_host_deinit\\(\\)" full_bus_deinit "${wrapper_contents}")
list(LENGTH full_bus_deinit deinit_count)
if(NOT deinit_count EQUAL 2)
    message(FATAL_ERROR "ESP-Hosted card teardown changed. Recheck shared SDMMC isolation.")
endif()
string(REPLACE "sdmmc_host_deinit();" "sdmmc_host_deinit_slot(SDMMC_HOST_SLOT_1);"
       wrapper_contents "${wrapper_contents}")
string(REPLACE "HOSTED_FREE(context->card);" "HOSTED_FREE(context->card);\n\t\tcontext->card = NULL;"
       wrapper_contents "${wrapper_contents}")
string(REPLACE "HOSTED_FREE(card);" "HOSTED_FREE(card);\n\t\tcontext->card = NULL;"
       wrapper_contents "${wrapper_contents}")
set(wrapper_patched "${CMAKE_CURRENT_BINARY_DIR}/flight_sdio_wrapper.c")
file(CONFIGURE OUTPUT "${wrapper_patched}" CONTENT "${wrapper_contents}" @ONLY)
set_source_files_properties("${sdio_wrapper}" TARGET_DIRECTORY "${hosted}"
                            PROPERTIES HEADER_FILE_ONLY TRUE)
target_sources("${hosted}" PRIVATE "${wrapper_patched}")

# Opt-in only for the paired simulator. Never package this build.
if(FLIGHT_FRAME_TRIAL)
    foreach(component IN ITEMS main flight_ui)
        idf_component_get_property(trial_target ${component} COMPONENT_LIB)
        target_compile_definitions(${trial_target} PRIVATE FLIGHT_FRAME_TRIAL=1)
    endforeach()
endif()

# Separate from the live provider fixture. Requires saved simulator credentials.
if(FLIGHT_COMPANION_TRIAL)
    idf_component_get_property(companion_target main COMPONENT_LIB)
    target_compile_definitions(${companion_target} PRIVATE FLIGHT_COMPANION_TRIAL=1)
endif()
if(FLIGHT_COMPANION_TRIAL)
    set(rpc_source "${hosted_dir}/host/drivers/rpc/core/rpc_core.c")
    file(READ "${rpc_source}" rpc_text)
    set(anchor "/* Allocate app struct for response */")
    set(guard [=[
        ctrl_cmd_t key = {.uid = proto_msg->uid, .msg_id = proto_msg->msg_id};
        if (!key.uid || (CALLBACK_AVAILABLE != is_sync_resp_sem_available(key.uid) &&
                         CALLBACK_AVAILABLE != is_async_resp_callback_available(&key))) {
            ESP_LOGW(TAG, "Drop orphan response uid=%lu", (unsigned long)key.uid);
            rpc__free_unpacked(proto_msg, NULL);
            return SUCCESS;
        }
    ]=])
    string(FIND "${rpc_text}" "${anchor}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "ESP-Hosted RPC trial hook not found")
    endif()
    string(REPLACE "${anchor}" "${guard}" rpc_text "${rpc_text}")
    set(rpc_trial "${CMAKE_CURRENT_BINARY_DIR}/trial_rpc_core.c")
    file(CONFIGURE OUTPUT "${rpc_trial}" CONTENT "${rpc_text}" @ONLY)
    set_source_files_properties("${rpc_source}" TARGET_DIRECTORY "${hosted}" PROPERTIES HEADER_FILE_ONLY TRUE)
    target_sources("${hosted}" PRIVATE "${rpc_trial}")
endif()

# IDF maps the project root, leaving the output directory name in generated
# SDIO diagnostics and debug records. Normalize only those translation units.
if(CONFIG_APP_REPRODUCIBLE_BUILD)
    set_property(SOURCE "${sdio_patched}" "${wrapper_patched}"
                 TARGET_DIRECTORY "${hosted}" APPEND PROPERTY COMPILE_OPTIONS
                 "-ffile-prefix-map=${CMAKE_CURRENT_BINARY_DIR}=/FLIGHT_GENERATED")
endif()
