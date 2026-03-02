cmake_minimum_required(VERSION 3.16)
project(lvgl_ddr_fb_demo C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Tell LVGL to include ./lv_conf.h
add_compile_definitions(LV_CONF_INCLUDE_SIMPLE)

# Build LVGL as a static library (default is usually static, but this makes it explicit)
set(BUILD_SHARED_LIBS OFF)

add_subdirectory(lvgl)

add_executable(demo main.c)
target_include_directories(demo PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(demo PRIVATE lvgl pthread)
