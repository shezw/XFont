cmake_minimum_required(VERSION 3.18)
project(XFont LANGUAGES C)

get_filename_component(cx "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(XFONT_CXC "${cx}/cxc/build/cxc2" CACHE FILEPATH "Host CX compiler")
set(XFONT_RUNTIME "${cx}/cxc0/runtime" CACHE PATH "CX runtime headers")
option(XFONT_HARFBUZZ "Build the optional live shaping backend" OFF)
option(XFONT_TOOLS "Build the host packer and integration test" OFF)
option(XFONT_BROWSER "Build Unicode fallback and reusable glyph runs with ICU" OFF)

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

if(XFONT_HARFBUZZ OR XFONT_TOOLS OR XFONT_BROWSER)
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

if(XFONT_BROWSER)
  find_package(ICU REQUIRED COMPONENTS uc i18n)
  include(cmake/SystemFonts.cmake)
  add_library(xfont_browser STATIC c/browser.c c/browser_cx.c c/source.c c/face.c c/axes.c c/color.c)
  target_compile_features(xfont_browser PUBLIC c_std_11)
  target_link_libraries(xfont_browser PUBLIC xfont_hb PRIVATE ICU::uc ICU::i18n)
  if(XFONT_SYSTEM)
    target_link_libraries(xfont_browser PRIVATE xfont_system)
    target_compile_definitions(xfont_browser PRIVATE XF_SYSTEM_ENABLED=1)
  endif()
  set_target_properties(xfont_browser PROPERTIES POSITION_INDEPENDENT_CODE ON)
  if(XFONT_TOOLS)
    add_executable(xfont-browser-check tests/browser.c)
    target_link_libraries(xfont-browser-check PRIVATE xfont_browser)
    add_executable(xfont-face-check tests/faces.c)
    target_link_libraries(xfont-face-check PRIVATE xfont_browser)
    add_executable(xfont-color-check tests/color.c)
    target_link_libraries(xfont-color-check PRIVATE xfont_browser)
    if(XFONT_SYSTEM)
      add_executable(xfont-system-check tests/system.c)
      target_link_libraries(xfont-system-check PRIVATE xfont_browser xfont_system)
    endif()
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/browser-example.c"
      COMMAND "${XFONT_CXC}" emit-c "${CMAKE_CURRENT_SOURCE_DIR}/examples/browser.cx"
              --root "${CMAKE_CURRENT_SOURCE_DIR}/src" -o "${CMAKE_CURRENT_BINARY_DIR}/browser-example.c"
      DEPENDS examples/browser.cx src/xfont/browser.cx src/xfont.cx "${XFONT_CXC}" VERBATIM)
    add_executable(xfont-browser "${CMAKE_CURRENT_BINARY_DIR}/browser-example.c")
    target_include_directories(xfont-browser PRIVATE "${XFONT_RUNTIME}")
    target_link_libraries(xfont-browser PRIVATE xfont_browser)
  endif()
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
