cmake_minimum_required(VERSION 3.18)
project(XFont LANGUAGES C)

get_filename_component(cx "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(XFONT_CXC "${cx}/cxc/build/cxc2" CACHE FILEPATH "Host CX compiler")
set(XFONT_RUNTIME "${cx}/cxc0/runtime" CACHE PATH "CX runtime headers")
option(XFONT_HARFBUZZ "Build the optional live shaping backend" OFF)
option(XFONT_TOOLS "Build the host packer and integration test" OFF)

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/xfont.inc"
  COMMAND "${XFONT_CXC}" emit-c "${CMAKE_CURRENT_SOURCE_DIR}/src/xfont.cx"
          --root "${CMAKE_CURRENT_SOURCE_DIR}/src" --shared --no-heap
          --freestanding --no-type-table -o "${CMAKE_CURRENT_BINARY_DIR}/xfont.inc"
  DEPENDS src/xfont.cx "${XFONT_CXC}" VERBATIM)
add_library(xfont STATIC c/xfont.c "${CMAKE_CURRENT_BINARY_DIR}/xfont.inc")
target_compile_features(xfont PUBLIC c_std_11)
target_include_directories(xfont PUBLIC c PRIVATE "${XFONT_RUNTIME}" "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(xfont PRIVATE CX_FREESTANDING)
set_target_properties(xfont PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(XFONT_HARFBUZZ OR XFONT_TOOLS)
  find_package(Freetype REQUIRED)
  find_package(harfbuzz CONFIG QUIET)
  if(NOT TARGET harfbuzz::harfbuzz)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HB REQUIRED IMPORTED_TARGET harfbuzz)
    add_library(harfbuzz::harfbuzz ALIAS PkgConfig::HB)
  endif()
  add_library(xfont_hb STATIC c/xfont_hb.c c/live.c)
  target_compile_features(xfont_hb PUBLIC c_std_11)
  target_include_directories(xfont_hb PUBLIC c)
  target_link_libraries(xfont_hb PUBLIC harfbuzz::harfbuzz Freetype::Freetype)
  set_target_properties(xfont_hb PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

if(XFONT_TOOLS)
  add_executable(xfont-pack tools/pack.c)
  target_link_libraries(xfont-pack PRIVATE xfont xfont_hb)
  add_executable(xfont-check tests/parity.c)
  target_link_libraries(xfont-check PRIVATE xfont xfont_hb)
endif()

if(XFONT_TOOLS)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/live-example.c"
    COMMAND "${XFONT_CXC}" emit-c "${CMAKE_CURRENT_SOURCE_DIR}/examples/live.cx"
            --root "${CMAKE_CURRENT_SOURCE_DIR}/src" -o "${CMAKE_CURRENT_BINARY_DIR}/live-example.c"
    DEPENDS examples/live.cx src/xfont/live.cx src/xfont.cx "${XFONT_CXC}" VERBATIM)
  add_executable(xfont-live "${CMAKE_CURRENT_BINARY_DIR}/live-example.c")
  target_include_directories(xfont-live PRIVATE "${XFONT_RUNTIME}")
  target_link_libraries(xfont-live PRIVATE xfont_hb)
endif()
