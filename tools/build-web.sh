#!/usr/bin/env bash
# Run from the project root with the Emscripten SDK environment active.
set -euo pipefail
out="$PWD/build/sk"
deps="$PWD/deps"
mkdir -p "$out"
stdpath=${STDMODULE:-"$(em-config CACHE)/sysroot/share/libc++/v1/std.cppm"}
flags=(-std=c++26 -O1 -fexceptions -DSKIFF_ERASED_WALKS -DSKIFF_RUNTIME_MODEL -DSKIFF_UI_ON_PAGE=1
 -fconstexpr-steps=100000000 -Wno-reserved-module-identifier -Wno-unused-command-line-argument -fprebuilt-module-path="$out" -I"$deps/framework/include")
objects=()
rebuild=0
module_build(){
  local file=$1 name bmi
  name=$(awk '/^export module /{gsub(/;/,"",$3);gsub(/:/,"-",$3);print $3;exit}' "$file")
  test -n "$name"
  bmi="$out/$name.pcm"
  if [[ ! -s $bmi || $file -nt $bmi || $rebuild == 1 ]];then
    rebuild=1
    echo "$name"
    em++ "${flags[@]}" -x c++-module --precompile "$file" -o "$bmi"
  fi
  objects+=("$bmi.o")
}
module_build "$stdpath"
for f in held overloaded fields_packs erased_call variant remap bytes splice;do module_build "$deps/splice/src/$f.cc";done
for f in aggregate/packs model/{core,places,effects,schema,model} model core layout bind/{kinds,frames,walk,takes,ops,press,runtime,entry,target} bind web/{dom,memory,css,blitz} web;do module_build "$deps/skiff/src/$f.cc";done
for f in theme web ui/ui;do module_build "$deps/widgets/src/$f.cc";done
for f in route timer store_off carry canvas_off net_off serve_off app;do module_build "$deps/framework/src/$f.cc";done
for obj in "${objects[@]}";do
  if [[ ! -s $obj || ${obj%.o} -nt $obj ]];then
    em++ "${flags[@]}" -Wno-unused-command-line-argument -c "${obj%.o}" -o "$obj"
  fi
done
if [[ ! -s $out/dom.o || $deps/skiff/src/web/dom_em.cc -nt $out/dom.o || $rebuild == 1 ]];then
 em++ "${flags[@]}" -c "$deps/skiff/src/web/dom_em.cc" -o "$out/dom.o"
fi
if [[ ${1:-} == --modules ]];then exit 0;fi
if [[ $rebuild == 1 || ! -s $out/page.o || ui/page.cc -nt $out/page.o || ui/editor.hpp -nt $out/page.o ]];then
  em++ "${flags[@]}" -c ui/page.cc -o "$out/page.o"
fi
em++ -std=c++20 -O2 -c ui/browser.cc -o "$out/browser.o"
em++ -std=c++20 -O3 -c src/arm.cpp -o "$out/arm.o"
em++ -O1 -fexceptions "$out/page.o" "$out/browser.o" "$out/dom.o" "$out/arm.o" "${objects[@]}" \
 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=4194304 -sINITIAL_MEMORY=33554432 \
 -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString -sENVIRONMENT=web -sSINGLE_FILE=1 -sSINGLE_FILE_BINARY_ENCODE=0 \
 -sEXPORTED_FUNCTIONS=_main,_malloc,_free,_skiff_web_event,_skiff_app_wake,_skiff_app_route,_skiff_app_route_known \
 -o "$out/runtime.js"
python3 tools/pack.py
