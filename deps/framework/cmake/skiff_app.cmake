# SPDX-License-Identifier: AGPL-3.0-only
# skiff_app and skiff_app_client: what a program of skiff.app is made with --
# here for the framework's own build, and installed beside its CMake package
# for a program that finds it installed (skiff-frameworkConfig.cmake).
# SKIFF_FRAMEWORK_CANVAS is the framework's: whether it was built with the
# canvas.

# skiff_app(target [SHELL page.html]): a program of skiff.app. Under
# Emscripten it is the page itself (index.html, .js, .wasm): what the page's
# JavaScript calls exported, the page Emscripten makes from SHELL -- which
# says @@SKIFF-PRERENDER@@ where the copy written natively goes. Natively,
# the program that writes it out.
function(skiff_app target)
  cmake_parse_arguments(APP "" "SHELL" "" ${ARGN})
  target_link_libraries(${target} PRIVATE skiff::framework)
  set_target_properties(${target} PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    set_target_properties(${target} PROPERTIES OUTPUT_NAME index SUFFIX .html)
    # What the page's JavaScript calls: its events, and the canvas's where
    # there is one.
    set(exported _main,_malloc,_free,_skiff_web_event,_skiff_loopback_open,_skiff_loopback_begin,_skiff_loopback_next,_skiff_loopback_post,_skiff_loopback_close,_skiff_app_wake,_skiff_app_route,_skiff_app_route_known)
    if(SKIFF_FRAMEWORK_CANVAS)
      string(APPEND exported ,_skiff_canvas_pointer,_skiff_canvas_key,_skiff_canvas_text)
    endif()
    target_link_options(${target} PRIVATE -fexceptions
      -sALLOW_MEMORY_GROWTH=1 -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString
      -sEXPORTED_FUNCTIONS=${exported}
      -sSTACK_SIZE=4194304)
    if(APP_SHELL)
      target_link_options(${target} PRIVATE --shell-file ${APP_SHELL})
      set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${APP_SHELL})
    endif()
  endif()
endfunction()

# skiff_app_client(target): the program built for a page served live -- its
# parts that are the browser's own alone (SKIFF_APP_CLIENT): client.js and
# client.wasm under Emscripten; nothing natively.
function(skiff_app_client target)
  target_link_libraries(${target} PRIVATE skiff::framework)
  set_target_properties(${target} PROPERTIES CXX_STANDARD 26 CXX_SCAN_FOR_MODULES ON)
  if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    set_target_properties(${target} PROPERTIES OUTPUT_NAME client SUFFIX .js)
    target_link_options(${target} PRIVATE -fexceptions
      -sALLOW_MEMORY_GROWTH=1 -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString
      -sEXPORTED_FUNCTIONS=_main,_malloc,_free,_skiff_web_event,_skiff_app_wake
      -sSTACK_SIZE=1048576)
  endif()
endfunction()
