cmake_minimum_required(VERSION 3.16)
project(holo_player VERSION 1.0.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows socket library
if(WIN32)
    find_library(WS2_32_LIB ws2_32)
    if(NOT WS2_32_LIB)
        set(WS2_32_LIB ws2_32)
    endif()
endif()

# Source files
set(SOURCES
    src/main.cpp
    src/audio_engine.cpp
    src/track_scanner.cpp
    src/discovery.cpp
    src/control_server.cpp
    src/stream_server.cpp
    src/config.cpp
)

set(HEADERS
    include/audio_engine.h
    include/track_scanner.h
    include/discovery.h
    include/control_server.h
    include/stream_server.h
    include/config.h
)

# miniaudio (single-header audio library, VLC-style)
# Place miniaudio.h + miniaudio.c in third_party/ and this will pick them up automatically
if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/miniaudio.h"
   AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/miniaudio.c")
    message(STATUS "[cmake] miniaudio found in third_party/")
    set(SOURCES ${SOURCES} third_party/miniaudio.c)
else()
    message(STATUS "[cmake] miniaudio NOT found — audio will be stub-only")
    message(STATUS "[cmake] Download from: https://github.com/mackron/miniaudio")
    message(STATUS "[cmake] Place miniaudio.h and miniaudio.c in third_party/ then re-run cmake")
endif()

add_executable(holo_player ${SOURCES} ${HEADERS})

target_include_directories(holo_player PRIVATE include third_party)

if(MSVC)
    target_link_libraries(holo_player PRIVATE ${WS2_32_LIB})
    target_compile_options(holo_player PRIVATE /W4 /O2 /EHsc)
elseif(WIN32)
    # MinGW on Windows
    target_link_libraries(holo_player PRIVATE ${WS2_32_LIB})
    target_compile_options(holo_player PRIVATE -Wall -Wextra -O2)
else()
    target_link_libraries(holo_player PRIVATE pthread)
    target_compile_options(holo_player PRIVATE -Wall -Wextra -O2 -pthread)
endif()