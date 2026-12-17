# Pyro-32 emulator and virtual platform: portable build for Windows 10/11
# (MSVC, clang-cl, MinGW-w64), Linux and macOS. See BUILDING.md.
#
#   cmake -S . -B build                      configure (SDL3 frontend if SDL3 is found)
#   cmake --build build --config Release     pyro32emu, pyro32-run, pyro32-sdl
#   ctest --test-dir build -C Release        device tests and headless smoke runs
#
# The guest toolchain (pyro32/cc.py, the SDK) is Python and is not built here.
cmake_minimum_required(VERSION 3.21)
project(Pyro VERSION 0.1.0 LANGUAGES C)

set(PYRO_SDL3_VERSION 3.4.14)
option(PYRO_SDL "Build the SDL3 frontend pyro32-sdl" ON)
option(PYRO_FETCH_SDL3 "Download and build SDL3 ${PYRO_SDL3_VERSION} when no installed SDL3 is found" OFF)
option(PYRO_PACKAGE "Configure standalone SDK and emulator archives" OFF)
option(PYRO_WARNINGS_AS_ERRORS "Treat compiler warnings as errors (CI)" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# ---- compiler settings shared by every target ----
add_library(pyro_options INTERFACE)
if(MSVC)
  # /utf-8: sources are UTF-8. The _CRT_* defines silence "use the _s variant" advice for ISO C calls.
  target_compile_options(pyro_options INTERFACE /W3 /utf-8 $<$<BOOL:${PYRO_WARNINGS_AS_ERRORS}>:/WX>)
  target_compile_definitions(pyro_options INTERFACE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
else()
  target_compile_options(pyro_options INTERFACE -Wall -Wextra -Wpedantic
                         $<$<BOOL:${PYRO_WARNINGS_AS_ERRORS}>:-Werror>)
endif()

# Windows: UTF-8 code page and long paths for every executable (emu/windows/pyro.manifest).
function(pyro_executable name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE pyro_options)
  if(WIN32)
    if(MSVC)
      target_sources(${name} PRIVATE emu/windows/pyro.manifest)
    else()
      target_sources(${name} PRIVATE emu/windows/pyro.rc)
    endif()
  endif()
endfunction()

# ---- libraries ----
# CPU core and host OS layer: no devices, no display.
if(WIN32)
  set(PYRO_HOST emu/host_win32.c)
else()
  set(PYRO_HOST emu/host_posix.c)
endif()
add_library(pyro_core STATIC emu/pyro32.c ${PYRO_HOST})
target_include_directories(pyro_core PUBLIC emu)
target_link_libraries(pyro_core PRIVATE pyro_options)

# Platform ABI v1 devices and the debugger, shared by both runners.
add_library(pyro_platform STATIC emu/platform.c emu/debug.c)
# The audio extension (docs/AUDIO_SPEC.md) is developed on the audio branch. When its
# sources are present it is part of the platform and gets its device test.
set(PYRO_HAVE_AUDIO OFF)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/emu/audio.c")
  set(PYRO_HAVE_AUDIO ON)
  target_sources(pyro_platform PRIVATE emu/audio.c)
endif()
target_link_libraries(pyro_platform PUBLIC pyro_core PRIVATE pyro_options)

# ---- executables ----
pyro_executable(pyro32emu emu/main.c)                     # bare CPU, tb.sv-compatible traces
target_link_libraries(pyro32emu PRIVATE pyro_core)

pyro_executable(pyro32-run emu/run.c emu/frontend_headless.c)   # headless platform
target_link_libraries(pyro32-run PRIVATE pyro_platform)

set(PYRO_HAVE_SDL OFF)
if(PYRO_SDL)
  if(PYRO_PACKAGE)
    # Packages use the pinned static dependency so no SDL DLL or dylib is needed.
    set(PYRO_FETCH_SDL3 ON)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
  else()
    find_package(SDL3 CONFIG QUIET)
  endif()
  if(NOT SDL3_FOUND AND PYRO_FETCH_SDL3)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
      URL https://github.com/libsdl-org/SDL/releases/download/release-${PYRO_SDL3_VERSION}/SDL3-${PYRO_SDL3_VERSION}.tar.gz
      URL_HASH SHA256=30d4aa2b3037718142b32dffd4e72f917ebb6cc5227150e7bb9c45efb2153aeb)
    FetchContent_MakeAvailable(SDL3)
    set(SDL3_FOUND ON)
  endif()
  if(TARGET SDL3::SDL3)
    set(PYRO_HAVE_SDL ON)
    pyro_executable(pyro32-sdl emu/run.c emu/frontend_sdl.c)
    target_link_libraries(pyro32-sdl PRIVATE pyro_platform SDL3::SDL3)
    if(WIN32)   # put SDL3.dll next to the executable when SDL3 is a shared library
      set(dlls $<TARGET_RUNTIME_DLLS:pyro32-sdl>)   # empty for a static SDL3
      add_custom_command(TARGET pyro32-sdl POST_BUILD
        COMMAND "$<$<BOOL:${dlls}>:${CMAKE_COMMAND};-E;copy_if_different;${dlls};$<TARGET_FILE_DIR:pyro32-sdl>>"
        COMMAND_EXPAND_LISTS)
    endif()
  else()
    message(WARNING "SDL3 not found: pyro32-sdl will not be built. Install SDL3 (see BUILDING.md), "
                    "point CMake at it with -DSDL3_DIR=... or CMAKE_PREFIX_PATH, or configure with "
                    "-DPYRO_FETCH_SDL3=ON to download and build SDL3 ${PYRO_SDL3_VERSION}.")
  endif()
endif()

install(TARGETS pyro32emu pyro32-run RUNTIME DESTINATION bin)
if(PYRO_HAVE_SDL)
  install(TARGETS pyro32-sdl RUNTIME DESTINATION bin)
endif()

if(PYRO_PACKAGE)
  include(cmake/StandalonePackage.cmake)
endif()

# ---- tests ----
include(CTest)
if(BUILD_TESTING)
  add_executable(platform_devices_test emu/platform_devices_test.c)
  target_link_libraries(platform_devices_test PRIVATE pyro_platform pyro_options)
  add_test(NAME devices COMMAND platform_devices_test)

  add_executable(device_test emu/device_test.c)
  target_link_libraries(device_test PRIVATE pyro_core pyro_options)
  add_test(NAME core-devices COMMAND device_test)

  if(PYRO_HAVE_AUDIO)
    add_executable(audio_test emu/audio_test.c)
    target_link_libraries(audio_test PRIVATE pyro_platform pyro_options)
    add_test(NAME audio-devices COMMAND audio_test)
  endif()

  # Headless runs of prebuilt demo images (emu/tests/images, built from emu/demos
  # by emu/tests/make_images.py) against results recorded in emu/tests/expected.
  set(T ${CMAKE_CURRENT_SOURCE_DIR}/emu/tests)
  function(pyro_case name exe args)
    add_test(NAME ${name} COMMAND ${CMAKE_COMMAND}
      -DEXE=$<TARGET_FILE:${exe}> "-DARGS=${args}" -DWORK=${CMAKE_CURRENT_BINARY_DIR}/case-${name}
      ${ARGN} -P ${T}/run_case.cmake)
  endfunction()
  set(run pyro32-run)
  pyro_case(console-hello ${run} "${T}/images/hello.hex" -DEXPECT_STDOUT=${T}/expected/hello.out)
  pyro_case(ram-64m ${run} "--ram|64M|${T}/images/hello.hex" -DEXPECT_STDOUT=${T}/expected/hello.out)
  pyro_case(ram-too-small ${run} "--ram|8M|${T}/images/hello.hex" -DEXPECT_CODE=2)
  pyro_case(timer-virtual ${run} "${T}/images/clock.hex" -DEXPECT_STDOUT=${T}/expected/clock.out)
  pyro_case(keyboard-script ${run} "--key|2:a|--key|3:+up|--key|5:-up|--key|6:escape|${T}/images/keys.hex"
            -DEXPECT_STDOUT=${T}/expected/keys.out)
  pyro_case(framebuffer-hashes ${run}
            "--max-frames|4|--frame-hash|--key|1:+right|--dump-frame|3:@WORK@/plasma3.png|${T}/images/plasma.hex"
            -DEXPECT_FRAMES=${T}/expected/plasma.frames -DEXPECT_FILE=@WORK@/plasma3.png
            -DEXPECT_SHA256=7d6401e211caf5b479a60cb2b5d0fe7b91e3159993ec8da6c59378ba211bdcbf)
  pyro_case(storage-roundtrip ${run} "--data-dir|@WORK@/data|--iwad|${T}/data/test.wad|${T}/images/files.hex"
            -DEXPECT_STDOUT=${T}/expected/files.out -DEXPECT_TREE=demo)
  pyro_case(storage-readonly ${run} "${T}/images/files.hex" -DEXPECT_CODE=1 "-DSTDOUT_MATCH=mkdir -30")
  pyro_case(debug-null-page ${run} "--debug|${T}/images/crash.hex" -DEXPECT_CODE=3
            "-DSTDERR_MATCH=null page;unit0\\.depth")
  pyro_case(usage-error ${run} "--no-such-option" -DEXPECT_CODE=2 "-DSTDERR_MATCH=unknown option")
  pyro_case(missing-image ${run} "${T}/images/does-not-exist.hex" -DEXPECT_CODE=2 "-DSTDERR_MATCH=cannot load")
  # Per-user storage: PYRO32_HOME stands in for %APPDATA%, ~/Library/... or ~/.local/share.
  pyro_case(user-data ${run} "--user-data|data|--iwad|${T}/data/test.wad|${T}/images/files.hex"
            "-DENV=PYRO32_HOME=@WORK@" -DEXPECT_STDOUT=${T}/expected/files.out -DEXPECT_TREE=demo
            "-DSTDERR_MATCH=guest storage in")
  pyro_case(user-data-name ${run} "--user-data|../escape|${T}/images/hello.hex" "-DENV=PYRO32_HOME=@WORK@"
            -DEXPECT_CODE=2 "-DSTDERR_MATCH=needs a name")
  # The headless runner never reads a settings file, so its runs depend on the command line only.
  pyro_case(run-ignores-config ${run} "${T}/images/hello.hex" "-DENV=PYRO32_HOME=@WORK@"
            -DCONFIG_FILE=@WORK@/pyro32-sdl.cfg "-DCONFIG_LINES=no-such-setting"
            -DEXPECT_STDOUT=${T}/expected/hello.out)
  if(PYRO_HAVE_SDL)
    # Same frames through the SDL3 frontend with SDL's offscreen video driver. PYRO32_HOME
    # keeps a developer's own pyro32-sdl.cfg out of the tests; PYRO32_NO_DIALOGS keeps
    # error dialogs away even if a video driver is available.
    set(sdl_env "SDL_VIDEO_DRIVER=dummy|PYRO32_NO_DIALOGS=1|PYRO32_HOME=@WORK@/home")
    pyro_case(sdl-dummy-video pyro32-sdl "--virtual|--max-frames|4|--frame-hash|--key|1:+right|${T}/images/plasma.hex"
              "-DENV=${sdl_env}" -DEXPECT_FRAMES=${T}/expected/plasma.frames)
    # Settings file (BOM, CRLF, comments, relative path) combined with the command line,
    # and fullscreen with integer scaling under the dummy driver.
    pyro_case(sdl-config pyro32-sdl "--key|1:+right" "-DENV=${sdl_env}"
              -DCONFIG_FILE=@WORK@/home/pyro32-sdl.cfg
              "-DCONFIG_LINES=# test settings|virtual|--max-frames 4|  frame-hash|fullscreen|integer-scale|scale 3|console  console copy.txt|image ${T}/images/plasma.hex"
              -DEXPECT_FRAMES=${T}/expected/plasma.frames "-DEXPECT_FILE=@WORK@/home/console copy.txt")
    pyro_case(sdl-config-error pyro32-sdl "${T}/images/plasma.hex" "-DENV=${sdl_env}"
              -DCONFIG_FILE=@WORK@/home/pyro32-sdl.cfg "-DCONFIG_LINES=virtual|fullscreen yes"
              -DEXPECT_CODE=2 "-DSTDERR_MATCH=pyro32-sdl.cfg line 2: this setting takes no value")
    pyro_case(sdl-no-config pyro32-sdl "--no-config|--virtual|--max-frames|4|--frame-hash|--key|1:+right|${T}/images/plasma.hex"
              "-DENV=${sdl_env}" -DCONFIG_FILE=@WORK@/home/pyro32-sdl.cfg "-DCONFIG_LINES=no-such-setting"
              -DEXPECT_FRAMES=${T}/expected/plasma.frames)
  endif()
endif()
