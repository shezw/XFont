# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
function(xfont_enable_otsvg target)
  set(src "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src")
  # No system Cairo, GLib or zlib headers in the host text engine. In
  # particular, the host can use its own private Cairo and PNG libraries.
  if(NOT TARGET xfont_svg)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(XF_RSVG REQUIRED IMPORTED_TARGET librsvg-2.0>=2.48 cairo)
    find_package(ZLIB REQUIRED)
    find_package(EXPAT REQUIRED)
    add_library(xfont_svg SHARED "${src}/svg_render.c" "${src}/svg_index.c")
    target_compile_features(xfont_svg PRIVATE c_std_11)
    target_link_libraries(xfont_svg PRIVATE PkgConfig::XF_RSVG ZLIB::ZLIB EXPAT::EXPAT)
    set_target_properties(xfont_svg PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
  endif()
  target_compile_definitions(${target} PRIVATE XF_OTSVG=1)
  target_include_directories(${target} PRIVATE "${src}")
  target_sources(${target} PRIVATE "${src}/otsvg.c")
  target_link_libraries(${target} PRIVATE xfont_svg)
endfunction()
