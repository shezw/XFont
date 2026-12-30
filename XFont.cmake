# Build the pure C11 XFont core (XFP1 pack reader + SFNT/CFF/OpenType + Roman rasterizer)
# and attach it to a target.
function(xfont_attach target)
  set(xfont "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  option(XFONT_LITE "Build lightweight MCU nominal SFNT profile (omits OpenType GSUB/GPOS shaper)" OFF)
  option(XFONT_NO_STDLIB_ALLOC "Disallow fallback libc malloc/realloc/free inside XFont" OFF)

  if(NOT DEFINED XFONT_ROMAN_INCLUDE_DIR)
    if(EXISTS "${xfont}/../roman/include/roman.h")
      set(XFONT_ROMAN_INCLUDE_DIR "${xfont}/../roman/include")
    endif()
  endif()

  set(xfont_sources
    "${xfont}/src/xfont.c"
    "${xfont}/src/source.c"
    "${xfont}/src/sfnt_unicode.c"
    "${xfont}/src/sfnt_core.c"
    "${xfont}/src/sfnt_glyf.c"
    "${xfont}/src/sfnt_cff.c"
    "${xfont}/src/sfnt_raster.c"
  )
  if(NOT XFONT_LITE)
    list(APPEND xfont_sources "${xfont}/src/sfnt_ot.c")
  endif()

  add_library(xfont_core OBJECT ${xfont_sources})
  set_target_properties(xfont_core PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  if(NOT ESP_PLATFORM)
    set_target_properties(xfont_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()
  target_include_directories(xfont_core PRIVATE "${xfont}/include" "${xfont}/src")
  if(XFONT_ROMAN_INCLUDE_DIR)
    target_include_directories(xfont_core PRIVATE "${XFONT_ROMAN_INCLUDE_DIR}")
  endif()
  if(XFONT_LITE)
    target_compile_definitions(xfont_core PRIVATE XFONT_LITE=1)
    target_compile_definitions(${target} PRIVATE XFONT_LITE=1)
  endif()
  if(XFONT_NO_STDLIB_ALLOC)
    target_compile_definitions(xfont_core PRIVATE XFONT_NO_STDLIB_ALLOC=1)
  endif()
  target_compile_options(xfont_core PRIVATE
    $<$<C_COMPILER_ID:Clang,AppleClang,GNU>:-Wall -Wextra -Wpedantic -Werror -fno-math-errno>)

  target_sources(${target} PRIVATE $<TARGET_OBJECTS:xfont_core>)
  target_include_directories(${target} PRIVATE "${xfont}/include")
endfunction()
