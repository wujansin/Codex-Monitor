cmake_minimum_required(VERSION 3.21)
project(CodexMonitorHost C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(CODEX_BUILD_TESTS "Build protocol and event adapter tests" ON)
option(CODEX_ENABLE_HID "Enable HIDAPI-backed Windows device commands when available" ON)
option(CODEX_USE_CJSON "Use cJSON when it is available for JSONL parsing" ON)
set(HIDAPI_ROOT "" CACHE PATH "Optional HIDAPI installation prefix")
set(CJSON_ROOT "" CACHE PATH "Optional cJSON installation prefix")

add_library(codex_core STATIC
    protocol.c
    event_adapter.c
    codex_monitor.c
)
target_include_directories(codex_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

set(CODEX_HAVE_CJSON_VALUE 0)
if(CODEX_USE_CJSON)
    find_path(CJSON_INCLUDE_DIR NAMES cjson/cJSON.h cJSON.h
              HINTS ${CJSON_ROOT}/include)
    find_library(CJSON_LIBRARY NAMES cjson cJSON
                 HINTS ${CJSON_ROOT}/lib ${CJSON_ROOT}/lib64)
    if(CJSON_INCLUDE_DIR AND CJSON_LIBRARY)
        set(CODEX_HAVE_CJSON_VALUE 1)
        target_include_directories(codex_core PRIVATE ${CJSON_INCLUDE_DIR})
        target_link_libraries(codex_core PUBLIC ${CJSON_LIBRARY})
    else()
        message(STATUS "cJSON not found; using bounded fallback JSONL parser for offline builds")
    endif()
endif()
target_compile_definitions(codex_core PUBLIC CODEX_HAVE_CJSON=${CODEX_HAVE_CJSON_VALUE})

set(CODEX_HAVE_HIDAPI_VALUE 0)
set(HIDAPI_INCLUDE_DIRS "")
set(HIDAPI_LIBRARIES "")
if(CODEX_ENABLE_HID)
    find_package(hidapi CONFIG QUIET)
    if(TARGET hidapi::hidapi)
        set(CODEX_HAVE_HIDAPI_VALUE 1)
        set(HIDAPI_LIBRARIES hidapi::hidapi)
    else()
        find_path(HIDAPI_INCLUDE_DIR NAMES hidapi/hidapi.h hidapi.h
                  HINTS ${HIDAPI_ROOT}/include)
        find_library(HIDAPI_LIBRARY NAMES hidapi hidapi-libusb hidapi-hidraw
                     HINTS ${HIDAPI_ROOT}/lib ${HIDAPI_ROOT}/lib64)
        if(HIDAPI_INCLUDE_DIR AND HIDAPI_LIBRARY)
            set(CODEX_HAVE_HIDAPI_VALUE 1)
            set(HIDAPI_INCLUDE_DIRS ${HIDAPI_INCLUDE_DIR})
            set(HIDAPI_LIBRARIES ${HIDAPI_LIBRARY})
        endif()
    endif()
endif()
if(NOT CODEX_HAVE_HIDAPI_VALUE)
    message(STATUS "HIDAPI not found; device commands will report unavailable, simulation remains buildable")
endif()

add_executable(codex_monitor
    main.c
    usb_hid.c
    process_runner.c
)
target_include_directories(codex_monitor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${HIDAPI_INCLUDE_DIRS})
target_compile_definitions(codex_monitor PRIVATE CODEX_HAVE_HIDAPI=${CODEX_HAVE_HIDAPI_VALUE})
target_link_libraries(codex_monitor PRIVATE codex_core ${HIDAPI_LIBRARIES})

if(WIN32)
    target_compile_definitions(codex_monitor PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

include(CTest)
if(BUILD_TESTING AND CODEX_BUILD_TESTS)
    add_executable(test_protocol ../Tests/test_protocol.c)
    target_link_libraries(test_protocol PRIVATE codex_core)
    target_include_directories(test_protocol PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME protocol COMMAND test_protocol)

    add_executable(test_event_adapter ../Tests/test_event_adapter.c)
    target_link_libraries(test_event_adapter PRIVATE codex_core)
    target_include_directories(test_event_adapter PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME event_adapter COMMAND test_event_adapter)

    add_executable(test_monitor ../Tests/test_monitor.c)
    target_link_libraries(test_monitor PRIVATE codex_core)
    target_include_directories(test_monitor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME codex_monitor COMMAND test_monitor)
endif()
