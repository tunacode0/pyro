# SPDX-License-Identifier: GPL-3.0-only
# Install only the standalone toolchain and explicitly licensed runtime inputs.
if(NOT PYRO_HAVE_SDL OR NOT TARGET SDL3::SDL3-static OR NOT IS_DIRECTORY "${sdl3_SOURCE_DIR}")
  message(FATAL_ERROR "PYRO_PACKAGE needs the pinned static SDL3 build with PYRO_SDL enabled")
endif()

install(FILES sdk/pyro.py sdk/asm.py DESTINATION sdk)
install(FILES
  pyro32/cc.py pyro32/opt.py pyro32/isa.py pyro32/layout.py pyro32/wide.py
  pyro32/word_memory.py pyro32/toolchain.py
  pyro32/search.c pyro32/env.c pyro32/empty_env.c pyro32/abort.c pyro32/scan.c
  pyro32/format.c pyro32/parse.c pyro32/io.c pyro32/heap.c pyro32/trig.c
  pyro32/fp.c pyro32/runtime.c pyro32/memory.c pyro32/strings.c pyro32/error.c
  DESTINATION pyro32)
install(DIRECTORY sdk/include DESTINATION sdk FILES_MATCHING PATTERN "*.h")
install(DIRECTORY pyro32/include DESTINATION pyro32 FILES_MATCHING PATTERN "*.h")
install(FILES LICENSING.md CREDITS.md docs/PACKAGES.md DESTINATION .)
install(FILES docs/THIRD_PARTY.md DESTINATION docs)
set(PYRO_PACKAGE_REVISION "local build" CACHE STRING "Source revision recorded in the package")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/SOURCE.txt"
  "Pyro revision: ${PYRO_PACKAGE_REVISION}\nhttps://github.com/tunacode0/pyro\n"
  "SDL release: ${PYRO_SDL3_VERSION}\nhttps://github.com/libsdl-org/SDL/releases/tag/release-${PYRO_SDL3_VERSION}\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/SOURCE.txt" DESTINATION .)
install(FILES LICENSES/GPL-3.0-only.txt LICENSES/MIT.txt DESTINATION LICENSES)
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(sdl_notices "${CMAKE_CURRENT_BINARY_DIR}/SDL3-COMPONENTS.txt")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/sdl_notices.py"
  "${sdl3_SOURCE_DIR}" "${sdl_notices}" COMMAND_ERROR_IS_FATAL ANY)
install(FILES "${sdl3_SOURCE_DIR}/LICENSE.txt" DESTINATION LICENSES/SDL3)
install(FILES "${sdl_notices}" DESTINATION LICENSES/SDL3 RENAME COMPONENTS.txt)
install(FILES
  "${sdl3_SOURCE_DIR}/src/hidapi/LICENSE.txt"
  "${sdl3_SOURCE_DIR}/src/hidapi/LICENSE-bsd.txt"
  "${sdl3_SOURCE_DIR}/src/hidapi/LICENSE-gpl3.txt"
  "${sdl3_SOURCE_DIR}/src/hidapi/LICENSE-orig.txt"
  DESTINATION LICENSES/SDL3/hidapi)
install(FILES "${sdl3_SOURCE_DIR}/src/video/yuv2rgb/LICENSE" DESTINATION LICENSES/SDL3/yuv2rgb)

set(CPACK_PACKAGE_NAME pyro-sdk-emulator)
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
string(TOLOWER "${CMAKE_SYSTEM_NAME}" package_os)
set(package_arch "${CMAKE_SYSTEM_PROCESSOR}")
if(CMAKE_GENERATOR_PLATFORM)
  set(package_arch "${CMAKE_GENERATOR_PLATFORM}")
elseif(APPLE AND CMAKE_OSX_ARCHITECTURES)
  set(package_arch "${CMAKE_OSX_ARCHITECTURES}")
endif()
string(TOLOWER "${package_arch}" package_arch)
if(package_arch MATCHES "^(amd64|x64)$" OR (WIN32 AND NOT package_arch AND CMAKE_SIZEOF_VOID_P EQUAL 8))
  set(package_arch x86_64)
endif()
set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${CPACK_PACKAGE_VERSION}-${package_os}-${package_arch}")
if(WIN32)
  set(CPACK_GENERATOR ZIP)
else()
  set(CPACK_GENERATOR TGZ)
endif()
include(CPack)
