cmake_minimum_required(VERSION 4.3.4 FATAL_ERROR)

include(${CMAKE_CURRENT_LIST_DIR}/cmake/import-std.cmake)
# C++26 for every library this build makes, not only for its own targets:
# splice takes the build's standard, and knot (the state a page carries)
# is C++26's.
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_EXTENSIONS OFF)

# skiff-framework: skiff, skiff-widgets and what nearly every program
# written with them does, as one library (skiff.app) -- the tree mounted on
# the page in a browser, over the copy written when the program was built;
# drawn on a canvas by skiff's scene where the program says so; written out
# as HTML natively. A program is its tree, its model's parts and what it
# adds: SKIFF_APP(page, Hooks) (include/skiff/app.h). The site (site/) is
# one such program.
#
# skiff-widgets (and skiff through it) comes from cmake-everywhere: from this
# build where it is already in it, else from the revision named below.
if(NOT COMMAND cme_declare_port AND NOT CMAKE_PROJECT_TOP_LEVEL_INCLUDES)
  set(CMAKE_PROJECT_TOP_LEVEL_INCLUDES ${CMAKE_CURRENT_LIST_DIR}/cmake/get_cme.cmake)
endif()

project(skiff_framework VERSION 0.1.0 LANGUAGES CXX)

# The scene/page bridge used by this host, before widgets ask for skiff.
# A copy installed on the machine is taken when it is this revision: one
# installed by cmake-everywhere says which it is, and another is refused
# before anything of it is read.
if(COMMAND cme_declare_port AND NOT TARGET skiff::skiff)
  cme_declare_port(NAME skiff PROVIDES skiff
    GITHUB_REPOSITORY j4niwzis/skiff
    GIT_TAG 8ca3e9ec27356592186070be9db17f0de4cc96c6
    VERSION 0.1.0)
endif()

# Platform services are usable without the model runner or a native window.
add_library(skiff_framework_services STATIC)
add_library(skiff::services ALIAS skiff_framework_services)
target_sources(skiff_framework_services PUBLIC FILE_SET CXX_MODULES FILES
  src/services/net.cc src/services/storage.cc)
if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  target_sources(skiff_framework_services PUBLIC FILE_SET CXX_MODULES FILES src/services/fibers_web.cc)
  target_link_options(skiff_framework_services INTERFACE -sFETCH -lidbfs.js)
endif()
set_target_properties(skiff_framework_services PROPERTIES EXPORT_NAME services CXX_STANDARD 26)
target_compile_features(skiff_framework_services PUBLIC cxx_std_26)

option(SKIFF_FRAMEWORK_BROWSER_TESTS "Build browser bridge, HTTP and persistence checks" OFF)
if(SKIFF_FRAMEWORK_BROWSER_TESTS AND CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  find_program(skiff_browser_node NAMES node nodejs REQUIRED)
  add_custom_target(skiff_browser_bridge
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test/browser_bridge.py"
      --compiler "${CMAKE_CXX_COMPILER}" --node "${skiff_browser_node}"
    VERBATIM)
  add_executable(skiff_browser_net_lifecycle test/browser_net_lifecycle.cc)
  target_link_libraries(skiff_browser_net_lifecycle PRIVATE skiff::services)
  target_link_options(skiff_browser_net_lifecycle PRIVATE -fexceptions -pthread -sEXIT_RUNTIME=1 -sALLOW_MEMORY_GROWTH=1)
  set_target_properties(skiff_browser_net_lifecycle PROPERTIES OUTPUT_NAME net-lifecycle SUFFIX .js
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/browser-check" CXX_STANDARD 26)
  add_executable(skiff_browser_fibers test/fibers_web.cc)
  target_link_libraries(skiff_browser_fibers PRIVATE skiff::services)
  target_link_options(skiff_browser_fibers PRIVATE -fexceptions -pthread -sASYNCIFY -sASYNCIFY_STACK_SIZE=1048576
    -sEXIT_RUNTIME=1 -sALLOW_MEMORY_GROWTH=1)
  set_target_properties(skiff_browser_fibers PROPERTIES OUTPUT_NAME fibers SUFFIX .js
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/browser-check" CXX_STANDARD 26)
  add_executable(skiff_browser_services test/browser_services.cc)
  target_link_libraries(skiff_browser_services PRIVATE skiff::services)
  if(TARGET skiff::skiff)
    target_link_libraries(skiff_browser_services PRIVATE skiff::skiff)
    target_compile_definitions(skiff_browser_services PRIVATE SKIFF_TEST_IMAGES)
  endif()
  target_link_options(skiff_browser_services PRIVATE -fexceptions -pthread -sASYNCIFY -sASYNCIFY_STACK_SIZE=1048576 -sEXIT_RUNTIME=1
    -sALLOW_MEMORY_GROWTH=1 -sFORCE_FILESYSTEM=1 -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString
    -sEXPORTED_FUNCTIONS=_main,_malloc,_free)
  set_target_properties(skiff_browser_services PROPERTIES OUTPUT_NAME services SUFFIX .js
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/browser-check" CXX_STANDARD 26)
endif()

# What is built: skiff.app (the page, or the page written out) and the
# window (skiff.platform.window, below). A program that only wants the
# window -- mux -- says SKIFF_FRAMEWORK_APP OFF, and nothing of skiff.app's
# own (skiff.ui, the page) is asked for.
# The native window: skiff's scene in a window of the system's (SDL3), drawn
# by Skia -- on the GPU through GL where there is a GL, in software into the
# window's own pixels where there is not -- with the system's input, dialogs
# and clipboard. skiff.platform.window (src/platform/), for the platforms that
# have one.
#
# Each platform is a cmake-everywhere platform feature: on for the platform a
# build is for, never asked for and never refused, and naming what that
# platform needs and nothing else -- a build for Android brings the window's
# Android pieces and SDL, one for the browser none of it. A platform not
# among them gets no window: skiff.app alone (the page, or the page written
# out).
set(skiff_framework_window_platforms linux windows macos android)
if(COMMAND cme_port_feature)
  foreach(platform IN LISTS skiff_framework_window_platforms)
    cme_port_feature(skiff-framework ${platform} SUMMARY "skiff.platform.window: a window of the system's, through SDL3" DEPENDS sdl3)
  endforeach()
  cme_port_feature(skiff-framework wasm SUMMARY "skiff.app on the page, and on a canvas")
endif()
if(COMMAND cme_platform_features)
  cme_platform_features(skiff_framework_platform)
elseif(ANDROID)
  set(skiff_framework_platform android)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  set(skiff_framework_platform wasm)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(skiff_framework_platform linux)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  set(skiff_framework_platform macos)
elseif(WIN32)
  set(skiff_framework_platform windows)
else()
  string(TOLOWER "${CMAKE_SYSTEM_NAME}" skiff_framework_platform)
endif()
# On for a program that takes the framework (mux); off for the framework's own
# build (the site), which writes a page and needs no window -- nor SDL, nor Skia.
set(skiff_framework_window_default ON)
if(PROJECT_IS_TOP_LEVEL)
  set(skiff_framework_window_default OFF)
endif()
option(SKIFF_FRAMEWORK_WINDOW "skiff.platform.window, where this build's platform has one" ${skiff_framework_window_default})
set(skiff_framework_has_window OFF)
if(SKIFF_FRAMEWORK_WINDOW AND (skiff_framework_platform IN_LIST skiff_framework_window_platforms OR skiff_framework_platform STREQUAL "wasm"))
  set(skiff_framework_has_window ON)
endif()

option(SKIFF_FRAMEWORK_APP "skiff.app: the page, and the page written out" ON)

if(SKIFF_FRAMEWORK_APP)
  # The canvas -- the whole tree drawn by skiff's scene instead of the page's
  # elements (skiff.app.canvas) -- is a feature: a frontend has no need of
  # one, and without it skiff's scene is not built at all (but where the
  # window needs it). Asked for as the feature (COMPONENTS canvas), or by
  # hand (SKIFF_FRAMEWORK_CANVAS); the framework's own build (the site) has it.
  if(COMMAND cme_port_feature)
    cme_port_feature(skiff-framework canvas SUMMARY "skiff.app.canvas: the tree drawn by skiff's scene on a canvas, instead of the page")
  endif()
  set(skiff_framework_canvas_default ${PROJECT_IS_TOP_LEVEL})
  if(DEFINED CME_FEATURES_skiff-framework AND "canvas" IN_LIST CME_FEATURES_skiff-framework)
    set(skiff_framework_canvas_default ON)
  endif()
  option(SKIFF_FRAMEWORK_CANVAS "skiff.app with the canvas: the tree drawn by skiff's scene, where the program says so" ${skiff_framework_canvas_default})
  if(SKIFF_FRAMEWORK_CANVAS)
    set(skiff_framework_canvas ${CMAKE_CURRENT_SOURCE_DIR}/src/canvas.cc)
  else()
    set(skiff_framework_canvas ${CMAKE_CURRENT_SOURCE_DIR}/src/canvas_off.cc)
  endif()
  if(NOT TARGET skiff::ui)
    # The backends skiff.ui mounts on: the page, and the scene where there is
    # a canvas or a window -- without Skia, by default: in a browser its
    # stand-in draws on the canvas.
    if(SKIFF_FRAMEWORK_CANVAS OR skiff_framework_has_window)
      set(SKIFF_UI ON CACHE BOOL "" FORCE)
    else()
      set(SKIFF_UI OFF CACHE BOOL "" FORCE)
    endif()
    set(SKIFF_WEB ON CACHE BOOL "" FORCE)
    # Skia where a program asks for it (-DSKIFF_SKIA=ON): writing a page out
    # needs none.
    if(NOT DEFINED SKIFF_SKIA)
      set(SKIFF_SKIA OFF CACHE BOOL "")
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
      set(SKIFF_SKIA OFF CACHE BOOL "" FORCE)
      # No threads: a page served as files (GitHub Pages) cannot say the
      # headers shared memory needs.
      set(SKIFF_EMSCRIPTEN_THREADS OFF CACHE BOOL "" FORCE)
    endif()
  endif()
  # The network -- what a program asks of it, declared in its model and run
  # by the framework, in the browser and natively (skiff.app.net) -- is a
  # feature: it reads answers with knot, and natively (served) needs OpenSSL.
  # Asked for as the feature (COMPONENTS net), or by hand
  # (SKIFF_FRAMEWORK_NET); the framework's own build has it.
  if(COMMAND cme_port_feature)
    cme_port_feature(skiff-framework net SUMMARY "skiff.app.net: requests declared in the model, run with retries, in the browser and natively" DEPENDS knot)
  endif()
  set(skiff_framework_net_default ${PROJECT_IS_TOP_LEVEL})
  if(DEFINED CME_FEATURES_skiff-framework AND "net" IN_LIST CME_FEATURES_skiff-framework)
    set(skiff_framework_net_default ON)
  endif()
  option(SKIFF_FRAMEWORK_NET "skiff.app.net: requests declared in the model, run with retries" ${skiff_framework_net_default})
  if(SKIFF_FRAMEWORK_NET)
    set(skiff_framework_net ${CMAKE_CURRENT_SOURCE_DIR}/src/net.cc)
  else()
    set(skiff_framework_net ${CMAKE_CURRENT_SOURCE_DIR}/src/net_off.cc)
  endif()

  # Storage -- parts of the model kept in the browser (skiff.app.store),
  # through knot -- is a feature as well; the framework's own build has it.
  if(COMMAND cme_port_feature)
    cme_port_feature(skiff-framework store SUMMARY "skiff.app.store: parts of the model kept in the browser's storage" DEPENDS knot)
  endif()
  set(skiff_framework_store_default ${PROJECT_IS_TOP_LEVEL})
  if(DEFINED CME_FEATURES_skiff-framework AND "store" IN_LIST CME_FEATURES_skiff-framework)
    set(skiff_framework_store_default ON)
  endif()
  option(SKIFF_FRAMEWORK_STORE "skiff.app.store: parts of the model kept in the browser's storage" ${skiff_framework_store_default})
  if(SKIFF_FRAMEWORK_STORE)
    set(skiff_framework_store ${CMAKE_CURRENT_SOURCE_DIR}/src/store.cc)
  else()
    set(skiff_framework_store ${CMAKE_CURRENT_SOURCE_DIR}/src/store_off.cc)
  endif()

  # Live -- the page served by the program itself, the tree and a model for
  # each browser kept on the server and the page a stream appended to as it
  # moves (skiff.app.serve) -- is a feature too: it needs Boost (Asio, Beast)
  # and a program that is only written out or only a page asks for none of
  # it. Asked for as the feature (COMPONENTS live), or by hand
  # (SKIFF_FRAMEWORK_LIVE); the framework's own build has it. Natively only.
  if(COMMAND cme_port_feature)
    cme_port_feature(skiff-framework live SUMMARY "skiff.app.serve: the page served live, its tree kept on the server, with no script")
  endif()
  set(skiff_framework_live_default ${PROJECT_IS_TOP_LEVEL})
  if(DEFINED CME_FEATURES_skiff-framework AND "live" IN_LIST CME_FEATURES_skiff-framework)
    set(skiff_framework_live_default ON)
  endif()
  option(SKIFF_FRAMEWORK_LIVE "skiff.app served live (program serve [port]), through Boost.Beast" ${skiff_framework_live_default})
  set(skiff_framework_serve ${CMAKE_CURRENT_SOURCE_DIR}/src/serve_off.cc)
  if(SKIFF_FRAMEWORK_LIVE AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    if(NOT TARGET Boost::beast)
      if(COMMAND cme_find_package)
        # Asked before skiff is (Boost's PFR, as a module): one ask of
        # Boost with all of it, or cmake-everywhere asks for a second run.
        cme_find_package(Boost COMPONENTS asio beast pfr[modules] REQUIRED)
      else()
        find_package(Boost REQUIRED COMPONENTS asio beast)
      endif()
    endif()
    set(skiff_framework_serve ${CMAKE_CURRENT_SOURCE_DIR}/src/serve.cc)
    set(skiff_framework_serves ON)
    # The network asked from the server: Beast, secured by OpenSSL.
    if(SKIFF_FRAMEWORK_NET)
      if(NOT TARGET OpenSSL::SSL)
        if(COMMAND cme_find_package)
          cme_find_package(OpenSSL REQUIRED)
        else()
          find_package(OpenSSL REQUIRED)
        endif()
      endif()
      set(skiff_framework_serve ${skiff_framework_serve} ${CMAKE_CURRENT_SOURCE_DIR}/src/net_native.cc)
      set(skiff_framework_net_secured ON)
    else()
      set(skiff_framework_serve ${skiff_framework_serve} ${CMAKE_CURRENT_SOURCE_DIR}/src/net_native_off.cc)
    endif()
  endif()

  if(COMMAND cme_declare_port AND NOT TARGET skiff::ui)
    cme_declare_port(
      NAME skiff-widgets
      PROVIDES skiff-widgets skiff_widgets
      GITHUB_REPOSITORY j4niwzis/skiff-widgets
      GIT_TAG eb795f57c2399c0b9ef8cb6075c4e3e75c8e7baa
      VERSION 0.1.0
    )
  endif()
  if(NOT TARGET skiff::ui)
    find_package(skiff-widgets 0.1.0 REQUIRED)
  endif()
  # SSR -- the page written out with the model it was written with, read
  # back in the browser (skiff.app.carry), and what is to come of it -- is a
  # feature: a program that is a page in the browser alone (a frontend, no
  # server, nothing written out) asks for none of it, and needs nothing of
  # knot. Asked for as the feature (COMPONENTS ssr), or by hand
  # (SKIFF_FRAMEWORK_SSR); the framework's own build (the site) has it.
  if(COMMAND cme_port_feature)
    cme_port_feature(skiff-framework ssr SUMMARY "server-side rendering: the model travels with the page, through knot" DEPENDS knot)
  endif()
  set(skiff_framework_ssr_default ${PROJECT_IS_TOP_LEVEL})
  if(DEFINED CME_FEATURES_skiff-framework AND "ssr" IN_LIST CME_FEATURES_skiff-framework)
    set(skiff_framework_ssr_default ON)
  endif()
  option(SKIFF_FRAMEWORK_SSR "skiff.app with server-side rendering: the model written into the page, through knot" ${skiff_framework_ssr_default})
  if(SKIFF_FRAMEWORK_SSR OR SKIFF_FRAMEWORK_NET OR SKIFF_FRAMEWORK_STORE)
    if(COMMAND cme_declare_port AND NOT TARGET knot)
      cme_declare_port(NAME knot PROVIDES knot
        GITHUB_REPOSITORY j4niwzis/knot
        GIT_TAG b40e838e9b39a1c49740f0bf49d0c942e27bf78f
        LICENSE AGPL-3.0-only)
    endif()
    if(NOT TARGET knot)
      find_package(knot REQUIRED)
    endif()
  endif()
  if(SKIFF_FRAMEWORK_SSR)
    set(skiff_framework_carry ${CMAKE_CURRENT_SOURCE_DIR}/src/carry_ssr.cc)
  else()
    set(skiff_framework_carry ${CMAKE_CURRENT_SOURCE_DIR}/src/carry.cc)
  endif()

  # Under Emscripten every unit -- the std module CMake makes among them -- is
  # compiled with exceptions, or the std module is not one they can load: said
  # where the build is configured (CMAKE_CXX_FLAGS), not after.
  if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten" AND NOT CMAKE_CXX_FLAGS MATCHES "-fexceptions")
    message(FATAL_ERROR "skiff-framework under Emscripten: configure with -DCMAKE_CXX_FLAGS=\"-fexceptions -mmutable-globals\"")
  endif()

  add_library(skiff_framework STATIC)
  add_library(skiff::framework ALIAS skiff_framework)
  target_sources(skiff_framework PUBLIC FILE_SET CXX_MODULES FILES ${CMAKE_CURRENT_SOURCE_DIR}/src/app.cc ${CMAKE_CURRENT_SOURCE_DIR}/src/route.cc ${CMAKE_CURRENT_SOURCE_DIR}/src/timer.cc ${skiff_framework_store} ${skiff_framework_carry} ${skiff_framework_canvas} ${skiff_framework_net} ${skiff_framework_serve})
  target_include_directories(skiff_framework PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                                                $<INSTALL_INTERFACE:include>)
  set_target_properties(skiff_framework PROPERTIES EXPORT_NAME framework CXX_STANDARD 26)
  target_compile_features(skiff_framework PUBLIC cxx_std_26)
  target_link_libraries(skiff_framework PUBLIC skiff::ui)
  target_link_libraries(skiff_framework PUBLIC skiff_framework_services)
  if(SKIFF_FRAMEWORK_SSR OR SKIFF_FRAMEWORK_NET OR SKIFF_FRAMEWORK_STORE)
    target_link_libraries(skiff_framework PUBLIC knot)
  endif()
  if(skiff_framework_net_secured)
    target_link_libraries(skiff_framework PUBLIC OpenSSL::SSL OpenSSL::Crypto)
  endif()
  if(skiff_framework_serves)
    target_link_libraries(skiff_framework PUBLIC Boost::asio Boost::beast)
  endif()
endif()

if(skiff_framework_has_window)
  # Its windowing systems said, not found: on Linux both X11 and Wayland,
  # each built from cmake-everywhere's ports where the machine has none.
  if(skiff_framework_platform STREQUAL "linux")
    find_package(SDL3 REQUIRED COMPONENTS x11 wayland)
  else()
    find_package(SDL3 REQUIRED)
  endif()
  # chevron: the clipboard writes what it offers as HTML with its escaping
  # (chevron.escape). The program's where it has it (mux), else asked for.
  if(NOT TARGET chevron)
    if(COMMAND cme_declare_port)
      cme_declare_port(NAME chevron PROVIDES chevron
        GITHUB_REPOSITORY j4niwzis/chevron
        GIT_TAG e0bf8985c23d0de5d20d1581244210ddac602c86
        VERSION 0.2
        LICENSE AGPL-3.0-only
        TARGETS chevron)
      cme_options(chevron "CHEVRON_TESTS OFF")
    endif()
    find_package(chevron 0.2 REQUIRED)
  endif()
  # skiff's scene with Skia, and skiff-widgets: the program's where it has
  # them (mux), else asked for here.
  if(NOT TARGET skiff::widgets)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
      set(SKIFF_SKIA ON CACHE BOOL "" FORCE)
    endif()
    if(COMMAND cme_declare_port)
      cme_declare_port(
        NAME skiff-widgets
        PROVIDES skiff-widgets skiff_widgets
        GITHUB_REPOSITORY j4niwzis/skiff-widgets
        GIT_TAG eb795f57c2399c0b9ef8cb6075c4e3e75c8e7baa
        VERSION 0.1.0
      )
    endif()
    find_package(skiff-widgets 0.1.0 REQUIRED)
  endif()
  # Source overlays, by platform: for foo.cc, a foo_<platform>.cc replaces it
  # on that platform (one may name several: foo_linux_windows_macos.cc), and
  # only this platform's enter the build -- no source says #if about one.
  set(skiff_framework_overlay_platforms ${skiff_framework_window_platforms} wasm)
  list(JOIN skiff_framework_overlay_platforms "|" skiff_framework_platform_names)
  set(skiff_framework_overlay "_(${skiff_framework_platform_names})(_(${skiff_framework_platform_names}))*\\.cc$")
  file(GLOB skiff_framework_platform_all CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/*.cc")
  set(skiff_framework_platform_sources)
  foreach(source IN LISTS skiff_framework_platform_all)
    get_filename_component(name "${source}" NAME)
    if(name MATCHES "${skiff_framework_overlay}")
      if(name MATCHES "_${skiff_framework_platform}(_|\\.cc$)")
        list(APPEND skiff_framework_platform_sources "${source}")
      endif()
      continue()
    endif()
    get_filename_component(stem "${source}" NAME_WE)
    file(GLOB overlays "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/${stem}_*.cc")
    set(replaced FALSE)
    foreach(overlay IN LISTS overlays)
      get_filename_component(overlay_name "${overlay}" NAME)
      string(REGEX REPLACE "(_(${skiff_framework_platform_names}))+\\.cc$" ".cc" common "${overlay_name}")
      if(common STREQUAL name AND overlay_name MATCHES "_${skiff_framework_platform}(_|\\.cc$)")
        set(replaced TRUE)
      endif()
    endforeach()
    if(NOT replaced)
      list(APPEND skiff_framework_platform_sources "${source}")
    endif()
  endforeach()
  if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    list(FILTER skiff_framework_platform_sources EXCLUDE REGEX "/window_(input|canvas|toasts)\\.cc$")
  endif()
  add_library(skiff_framework_window STATIC)
  add_library(skiff::window ALIAS skiff_framework_window)
  target_sources(skiff_framework_window PUBLIC FILE_SET CXX_MODULES FILES ${skiff_framework_platform_sources})
  set_target_properties(skiff_framework_window PROPERTIES EXPORT_NAME window CXX_STANDARD 26)
  target_compile_features(skiff_framework_window PUBLIC cxx_std_26)
  target_link_libraries(skiff_framework_window PUBLIC SDL3::SDL3 skiff::skiff skiff::widgets splice chevron skiff_framework_services)
  if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    add_library(skiff_framework_browser STATIC)
    add_library(skiff::browser ALIAS skiff_framework_browser)
    target_sources(skiff_framework_browser PUBLIC FILE_SET CXX_MODULES FILES src/browser/browser.cc)
    target_compile_features(skiff_framework_browser PUBLIC cxx_std_26)
    set_target_properties(skiff_framework_browser PROPERTIES EXPORT_NAME browser CXX_STANDARD 26)
    target_link_libraries(skiff_framework_browser PUBLIC skiff_framework_window skiff::mirror skiff_framework_services)
    target_link_options(skiff_framework_browser INTERFACE -sASYNCIFY -sFORCE_FILESYSTEM=1
      -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString)
  endif()
  message(STATUS "skiff-framework: the window, for ${skiff_framework_platform}")
endif()

# skiff.app in a window (SKIFF_APP_WINDOW): the program's tree shown by the
# window, where the build has the window and the scene.
if(SKIFF_FRAMEWORK_APP AND SKIFF_FRAMEWORK_CANVAS AND skiff_framework_has_window AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  add_library(skiff_framework_app_window STATIC)
  add_library(skiff::app_window ALIAS skiff_framework_app_window)
  target_sources(skiff_framework_app_window PUBLIC FILE_SET CXX_MODULES FILES ${CMAKE_CURRENT_SOURCE_DIR}/src/app_window.cc)
  set_target_properties(skiff_framework_app_window PROPERTIES EXPORT_NAME app_window CXX_STANDARD 26)
  target_compile_features(skiff_framework_app_window PUBLIC cxx_std_26)
  target_link_libraries(skiff_framework_app_window PUBLIC skiff::framework skiff::window)
endif()

# skiff.platform.page: the program's scene laid out and painted by an HTML
# engine embedded and called directly -- Blitz (Stylo, Taffy, Vello): no
# JavaScript, no browser, nothing of Skia -- through skiff.mirror, on
# skiff.web's document as Blitz's (skiff's SKIFF_WEB_DOM=blitz, built with
# cargo). What it is for is measuring the engine against skiff's own layout
# and painting.
option(SKIFF_FRAMEWORK_PAGE "Build skiff.platform.page" OFF)
if(SKIFF_FRAMEWORK_PAGE AND TARGET skiff_framework_window)
  add_library(skiff_framework_page STATIC)
  add_library(skiff::page ALIAS skiff_framework_page)
  set_target_properties(skiff_framework_page PROPERTIES EXPORT_NAME page CXX_STANDARD 26)
  target_compile_features(skiff_framework_page PUBLIC cxx_std_26)
  target_sources(skiff_framework_page PUBLIC FILE_SET CXX_MODULES FILES ${CMAKE_CURRENT_SOURCE_DIR}/src/page/page.cc
                                                                        ${CMAKE_CURRENT_SOURCE_DIR}/src/page/hooks.cc)
  target_link_libraries(skiff_framework_page PUBLIC skiff_framework_window skiff::mirror)
  message(STATUS "skiff-framework: the page, through Blitz")
endif()

include(${CMAKE_CURRENT_LIST_DIR}/cmake/skiff_app.cmake)

# The framework's own checks, natively: the state a page carries. Off for
# a build that only installs it -- one for a board, whose programs are
# linked with what the board's own build gives them.
option(SKIFF_FRAMEWORK_TESTS "Build the framework's own checks" ${PROJECT_IS_TOP_LEVEL})
if(SKIFF_FRAMEWORK_TESTS AND skiff_framework_has_window AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  enable_testing()
  add_executable(skiff_framework_dialogs_test test/dialogs_lifecycle.cc)
  set_target_properties(skiff_framework_dialogs_test PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  target_link_libraries(skiff_framework_dialogs_test PRIVATE skiff::window)
  add_test(NAME dialogs_lifecycle COMMAND skiff_framework_dialogs_test)
endif()

if(SKIFF_FRAMEWORK_TESTS AND SKIFF_FRAMEWORK_APP AND SKIFF_FRAMEWORK_SSR AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  enable_testing()
  add_executable(skiff_framework_state_test test/state.cc)
  set_target_properties(skiff_framework_state_test PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  target_link_libraries(skiff_framework_state_test PRIVATE skiff::framework)
  add_test(NAME state COMMAND skiff_framework_state_test)
endif()

# Routes read from paths and kept with the model (test/route.cc).
if(SKIFF_FRAMEWORK_TESTS AND SKIFF_FRAMEWORK_APP AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  enable_testing()
  add_executable(skiff_framework_route_test test/route.cc)
  set_target_properties(skiff_framework_route_test PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  target_link_libraries(skiff_framework_route_test PRIVATE skiff::framework)
  add_test(NAME route COMMAND skiff_framework_route_test)
  add_executable(skiff_framework_timer_test test/timer.cc)
  set_target_properties(skiff_framework_timer_test PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  target_link_libraries(skiff_framework_timer_test PRIVATE skiff::framework)
  add_test(NAME timer COMMAND skiff_framework_timer_test)
  add_executable(skiff_framework_switch_test test/switch.cc)
  set_target_properties(skiff_framework_switch_test PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  target_link_libraries(skiff_framework_switch_test PRIVATE skiff::framework)
  add_test(NAME switch COMMAND skiff_framework_switch_test)
  add_executable(skiff_framework_todo_live_test test/todo_live.cc)
  set_target_properties(skiff_framework_todo_live_test PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  target_link_libraries(skiff_framework_todo_live_test PRIVATE skiff::framework)
  add_test(NAME todo_live COMMAND skiff_framework_todo_live_test)
endif()

# The network's runner, with a transport of the test's own (test/net.cc).
if(SKIFF_FRAMEWORK_TESTS AND SKIFF_FRAMEWORK_APP AND SKIFF_FRAMEWORK_NET AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  enable_testing()
  add_executable(skiff_framework_net_test test/net.cc)
  set_target_properties(skiff_framework_net_test PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  target_link_libraries(skiff_framework_net_test PRIVATE skiff::framework)
  add_test(NAME net COMMAND skiff_framework_net_test)
endif()
# And natively, through Beast, against a server of the test's own.
if(SKIFF_FRAMEWORK_TESTS AND skiff_framework_net_secured)
  add_executable(skiff_framework_net_native_test test/net_native_main.cc)
  target_sources(skiff_framework_net_native_test PRIVATE FILE_SET CXX_MODULES FILES test/net_native.cc)
  set_target_properties(skiff_framework_net_native_test PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  target_link_libraries(skiff_framework_net_native_test PRIVATE skiff::framework)
  add_test(NAME net_native COMMAND skiff_framework_net_native_test)
endif()

# A page alone (test/page.cc): words and a canvas of the page's own, with or
# without the canvas feature -- what a frontend builds.
if(SKIFF_FRAMEWORK_TESTS AND SKIFF_FRAMEWORK_APP AND NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
  enable_testing()
  add_executable(skiff_framework_page_test test/page.cc)
  skiff_app(skiff_framework_page_test)
  add_test(NAME page COMMAND skiff_framework_page_test)
  set_tests_properties(page PROPERTIES PASS_REGULAR_EXPRESSION "A page, and a canvas in it.*<canvas class=\"skiff-canvas\"")
endif()

option(SKIFF_FRAMEWORK_SITE "Build skiff's site, a program of skiff.app" ${PROJECT_IS_TOP_LEVEL})
# The site is a canvas's too (its scene tab): built where there is one.
if(NOT SKIFF_FRAMEWORK_APP OR NOT SKIFF_FRAMEWORK_CANVAS)
  set(SKIFF_FRAMEWORK_SITE OFF)
endif()
if(SKIFF_FRAMEWORK_SITE)
  add_subdirectory(site)
endif()

# ---- Installing it ----
# The libraries this build made -- the platform services, the window, and
# skiff.app with what goes with it, where each was built -- with their C++
# module interface units (a consumer compiles its own binary interfaces of
# them), an export of them as skiff::<name>, skiff.app's headers and its
# skiff_app(), and a CMake package that finds what they link again:
# find_package(skiff-framework), as mux has it.
#
# Off unless asked for: an export of a library needs what it links to be
# installed already. Linked from this build directory -- skiff, its widgets
# and the rest fetched and compiled here, as the site's build has them --
# it is a library whose dependencies exist nowhere else, and install(EXPORT)
# refuses it ("requires target ... that is not in any export set").
option(SKIFF_FRAMEWORK_INSTALL "Install skiff-framework and its CMake package (what it links installed already)" OFF)
if(SKIFF_FRAMEWORK_INSTALL)
  include(GNUInstallDirs)
  include(CMakePackageConfigHelpers)
  set(skiff_framework_installed)
  foreach(target IN ITEMS skiff_framework_services skiff_framework skiff_framework_window
                          skiff_framework_app_window skiff_framework_page skiff_framework_browser)
    if(TARGET ${target})
      list(APPEND skiff_framework_installed ${target})
    endif()
  endforeach()
  install(TARGETS ${skiff_framework_installed}
    EXPORT skiffFrameworkTargets
    FILE_SET CXX_MODULES DESTINATION ${CMAKE_INSTALL_LIBDIR}/skiff-framework/modules
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
  install(EXPORT skiffFrameworkTargets
    NAMESPACE skiff::
    CXX_MODULES_DIRECTORY modules
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/skiff-framework)
  if(TARGET skiff_framework)
    install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(FILES cmake/skiff_app.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/skiff-framework)
  endif()

  # What they link, found again the way this build found it.
  set(skiff_framework_config "include(CMakeFindDependencyMacro)\n")
  if(TARGET skiff_framework OR TARGET skiff_framework_window)
    # skiff::widgets and skiff::ui; skiff itself through them.
    string(APPEND skiff_framework_config "find_dependency(skiff-widgets 0.1.0)\n")
  endif()
  if(TARGET skiff_framework_window)
    string(APPEND skiff_framework_config
      "find_dependency(SDL3)\n"
      "find_dependency(chevron 0.2)\n"
      "find_dependency(splice)\n")
  endif()
  if(TARGET skiff_framework AND (SKIFF_FRAMEWORK_SSR OR SKIFF_FRAMEWORK_NET OR SKIFF_FRAMEWORK_STORE))
    string(APPEND skiff_framework_config "find_dependency(knot)\n")
  endif()
  if(skiff_framework_net_secured)
    string(APPEND skiff_framework_config "find_dependency(OpenSSL)\n")
  endif()
  if(skiff_framework_serves)
    string(APPEND skiff_framework_config "find_dependency(Boost COMPONENTS asio beast)\n")
  endif()
  string(APPEND skiff_framework_config
    "include(\"\${CMAKE_CURRENT_LIST_DIR}/skiffFrameworkTargets.cmake\")\n")
  if(TARGET skiff_framework)
    # skiff_app(), and what it reads of how the framework was built.
    if(SKIFF_FRAMEWORK_CANVAS)
      set(skiff_framework_canvas_built ON)
    else()
      set(skiff_framework_canvas_built OFF)
    endif()
    string(APPEND skiff_framework_config
      "if(NOT DEFINED SKIFF_FRAMEWORK_CANVAS)\n"
      "  set(SKIFF_FRAMEWORK_CANVAS ${skiff_framework_canvas_built})\n"
      "endif()\n"
      "include(\"\${CMAKE_CURRENT_LIST_DIR}/skiff_app.cmake\")\n")
  endif()
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/skiff-frameworkConfig.cmake" "${skiff_framework_config}")
  # And which version it is: find_package(skiff-framework 0.1.0) -- mux's --
  # passes over a config file that does not say, as one of no version.
  write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/skiff-frameworkConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/skiff-frameworkConfig.cmake"
                "${CMAKE_CURRENT_BINARY_DIR}/skiff-frameworkConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/skiff-framework)
endif()
