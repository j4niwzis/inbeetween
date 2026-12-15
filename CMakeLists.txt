cmake_minimum_required(VERSION 4.3.4)
include(cmake/import-std.cmake)
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT COMMAND cme_declare_port AND NOT CMAKE_PROJECT_TOP_LEVEL_INCLUDES)
  set(CMAKE_PROJECT_TOP_LEVEL_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/cmake/get_cme.cmake")
endif()
project(Inbetween LANGUAGES C CXX)

cme_declare_port(NAME skiff-framework PROVIDES skiff-framework skiff_framework
  GITHUB_REPOSITORY j4niwzis/skiff-framework
  GIT_TAG 2d3dc66e8aa666971324661bd932b4a5d92f3700
  VERSION 0.1.0)
if(EMSCRIPTEN)
  set(native OFF)
  cme_options(skiff "SKIFF_UI OFF" "SKIFF_SKIA OFF" "SKIFF_WEB ON" "SKIFF_EMSCRIPTEN_THREADS OFF")
else()
  set(native ON)
  cme_options(skiff "SKIFF_UI ON" "SKIFF_WEB ON" "SKIFF_WEB_DOM memory"
    "SKIFF_SKIA ON" "SKIFF_SKIA_COMPONENTS fontmgr-directory")
endif()
cme_options(skiff-framework "SKIFF_FRAMEWORK_APP ON" "SKIFF_FRAMEWORK_SITE OFF"
  "SKIFF_FRAMEWORK_CANVAS ${native}" "SKIFF_FRAMEWORK_WINDOW ${native}"
  "SKIFF_FRAMEWORK_LIVE OFF" "SKIFF_FRAMEWORK_NET OFF" "SKIFF_FRAMEWORK_STORE OFF"
  "SKIFF_FRAMEWORK_SSR OFF" "SKIFF_FRAMEWORK_TESTS OFF")
find_package(skiff-framework 0.1.0 REQUIRED)

add_library(arm STATIC)
target_sources(arm PUBLIC FILE_SET CXX_MODULES FILES src/arm.cc)
add_executable(inbetween)
target_link_libraries(inbetween PRIVATE arm)
target_sources(inbetween PRIVATE FILE_SET CXX_MODULES FILES ui/editor.cc ui/controls.cc ui/page.cc)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(inbetween PRIVATE -fconstexpr-steps=100000000)
endif()
enable_testing()
if(EMSCRIPTEN)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  find_program(NODE_EXECUTABLE NAMES node nodejs REQUIRED)
  target_sources(inbetween PRIVATE ui/browser.cc)
  target_link_libraries(inbetween PRIVATE skiff::framework)
  set_target_properties(inbetween PROPERTIES OUTPUT_NAME runtime SUFFIX .js)
  target_link_options(inbetween PRIVATE -fexceptions -sALLOW_MEMORY_GROWTH=1
    -sSTACK_SIZE=4194304 -sINITIAL_MEMORY=33554432 -sENVIRONMENT=web
    -sSINGLE_FILE=1 -sSINGLE_FILE_BINARY_ENCODE=0
    -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString
    -sEXPORTED_FUNCTIONS=_main,_malloc,_free,_skiff_web_event,_skiff_app_wake,_skiff_app_route,_skiff_app_route_known)
  add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/Inbetween-02.html"
    COMMAND "${NODE_EXECUTABLE}" --check "$<TARGET_FILE:inbetween>"
    COMMAND "${Python3_EXECUTABLE}" tools/pack.py "$<TARGET_FILE:inbetween>" "${CMAKE_BINARY_DIR}/Inbetween-02.html"
    DEPENDS inbetween tools/pack.py ui/editor.css WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" VERBATIM)
  add_custom_target(web ALL DEPENDS "${CMAKE_BINARY_DIR}/Inbetween-02.html")
else()
  target_compile_definitions(inbetween PRIVATE IB_DESKTOP=1)
  target_sources(inbetween PRIVATE ui/desktop.cc)
  target_sources(inbetween PRIVATE FILE_SET CXX_MODULES FILES ui/scene.cc tests/scene.cc)
  target_link_libraries(inbetween PRIVATE skiff::app_window)
  add_executable(render src/render.cc)
  target_link_libraries(render PRIVATE arm)
  add_test(NAME editor-scene COMMAND inbetween --check-scene)
endif()
