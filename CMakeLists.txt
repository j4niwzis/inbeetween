cmake_minimum_required(VERSION 4.3.4)
include(cmake/import-std.cmake)
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT COMMAND cme_declare_port AND NOT CMAKE_PROJECT_TOP_LEVEL_INCLUDES)
  set(CMAKE_PROJECT_TOP_LEVEL_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/cmake/get_cme.cmake")
endif()
project(Inbetween LANGUAGES C CXX)

# Older Clang builds lose range adaptor operators across libstdc++ modules.
include(CheckCXXSymbolExists)
check_cxx_symbol_exists(__GLIBCXX__ "version" inbetween_libstdcxx)
if(inbetween_libstdcxx AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 23.1.4)
  message(FATAL_ERROR "Clang with libstdc++ requires 23.1.4 or newer")
endif()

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

include(cmake/eigen.cmake)
add_library(arm STATIC)
target_sources(arm PRIVATE src/projection.cc src/contraction.cc)
target_link_libraries(arm PRIVATE Eigen3::Eigen)
target_sources(arm PUBLIC FILE_SET CXX_MODULES FILES
  src/math.cc src/timeline.cc src/simulation.cc src/time.cc src/geometry.cc src/skeleton.cc src/garment.cc
  src/snapshot.cc src/lifetime.cc src/arena.cc src/workers.cc src/frame.cc
  src/raster.cc src/tensor.cc src/graph.cc src/expression.cc src/bend.cc src/arm.cc)
add_executable(inbetween)
target_link_libraries(inbetween PRIVATE arm)
target_sources(inbetween PRIVATE FILE_SET CXX_MODULES FILES ui/editor.cc ui/controls.cc ui/page.cc)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(inbetween PRIVATE -fconstexpr-steps=100000000)
endif()
enable_testing()
add_executable(simulation_test tests/simulation.cc)
target_link_libraries(simulation_test PRIVATE arm)
add_test(NAME simulation COMMAND simulation_test)
add_executable(timeline_test tests/timeline.cc)
target_link_libraries(timeline_test PRIVATE arm)
add_test(NAME timeline COMMAND timeline_test)
add_executable(frame_test tests/frame.cc)
target_link_libraries(frame_test PRIVATE arm)
add_test(NAME frame COMMAND frame_test)
set_tests_properties(frame PROPERTIES TIMEOUT 30)
add_executable(tensor_test tests/tensor.cc)
target_link_libraries(tensor_test PRIVATE arm)
add_test(NAME tensor COMMAND tensor_test)
if(EMSCRIPTEN)
  target_compile_definitions(arm PUBLIC IB_SINGLE_THREAD=1)
  option(INBETWEEN_WASM_SIMD "Enable WebAssembly SIMD for projection and tensor products" ON)
  if(INBETWEEN_WASM_SIMD)
    # The web preset uses -O1. Enable SLP in the Eigen kernels.
    set_property(SOURCE src/projection.cc src/contraction.cc APPEND PROPERTY COMPILE_OPTIONS -msimd128
      "$<$<CONFIG:RelWithDebInfo>:-O2>")
    target_link_options(arm INTERFACE -msimd128)
  endif()
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  find_program(NODE_EXECUTABLE NAMES node nodejs REQUIRED)
  target_sources(inbetween PRIVATE ui/web_main.cc)
  target_sources(inbetween PRIVATE FILE_SET CXX_MODULES FILES ui/browser.cc)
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
  find_package(Threads REQUIRED)
  target_link_libraries(arm PUBLIC Threads::Threads)
  target_compile_definitions(inbetween PRIVATE IB_DESKTOP=1)
  target_sources(inbetween PRIVATE ui/desktop_main.cc)
  target_sources(inbetween PRIVATE FILE_SET CXX_MODULES FILES ui/scene.cc tests/scene.cc ui/desktop.cc)
  target_link_libraries(inbetween PRIVATE skiff::app_window)
  add_executable(arena_test tests/arena.cc)
  target_link_libraries(arena_test PRIVATE arm)
  add_test(NAME arena COMMAND arena_test)
  set_tests_properties(arena PROPERTIES TIMEOUT 30)
  add_executable(fusion_bench EXCLUDE_FROM_ALL tools/bench/fusion.cc)
  target_link_libraries(fusion_bench PRIVATE arm)
  add_executable(frame_bench EXCLUDE_FROM_ALL tools/bench/frame.cc)
  target_link_libraries(frame_bench PRIVATE arm)
  add_executable(core_test tests/core.cc)
  target_link_libraries(core_test PRIVATE arm)
  add_test(NAME core COMMAND core_test)
  add_executable(expression_test tests/expression.cc)
  target_link_libraries(expression_test PRIVATE arm)
  add_test(NAME expression COMMAND expression_test)
  add_executable(render src/render.cc)
  target_sources(render PRIVATE FILE_SET CXX_MODULES FILES src/cli.cc)
  target_link_libraries(render PRIVATE arm)
  foreach(invalid IN ITEMS "24x" "-1" "1;nan" "1;90;inf" "0;90;0;0;8" "0;90;0;0;1;2")
    string(REPLACE ";" "-" case_name "${invalid}")
    add_test(NAME "render-invalid-${case_name}" COMMAND render ${invalid})
    set_tests_properties("render-invalid-${case_name}" PROPERTIES WILL_FAIL TRUE)
  endforeach()
  add_test(NAME editor-scene COMMAND inbetween --check-scene)
endif()
