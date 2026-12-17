# One emulator run checked against recorded results; portable (no shell or
# Python), used by CTest on Windows, Linux and macOS. Invoked as
#   cmake -DEXE=... -DARGS="a|b|@WORK@/x" -DWORK=dir [checks] -P run_case.cmake
# ARGS separates arguments with '|'; @WORK@ expands to WORK, a scratch
# directory that is emptied first. Setup (optional):
#   ENV            '|'-separated NAME=VALUE pairs for the run (@WORK@ expands)
#   CONFIG_FILE    a settings file to write first, from CONFIG_LINES ('|'-separated),
#                  saved as Windows Notepad does: UTF-8 byte order mark, CRLF line ends
# Checks (all optional):
#   EXPECT_CODE    exit status (default 0)
#   EXPECT_STDOUT  file whose bytes stdout must equal exactly
#   STDOUT_MATCH   regular expression stdout must match
#   STDERR_MATCH   '|'-free list of regular expressions (';'-separated) stderr must match
#   EXPECT_FRAMES  file of "frame N HASH" lines that stderr's frame lines must equal
#   EXPECT_FILE / EXPECT_SHA256   a file the run writes and its SHA-256
#   EXPECT_TREE    ';'-separated relative paths that must be exactly the contents of WORK/data
cmake_minimum_required(VERSION 3.21)

if(NOT EXE OR NOT WORK)
  message(FATAL_ERROR "run_case.cmake needs EXE and WORK")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

string(REPLACE "@WORK@" "${WORK}" args "${ARGS}")
string(REPLACE "|" ";" args "${args}")
set(env "")
if(ENV)
  string(REPLACE "@WORK@" "${WORK}" env "${ENV}")
  string(REPLACE "|" ";" env "${env}")
  set(env "${CMAKE_COMMAND};-E;env;${env}")
endif()
if(CONFIG_FILE)
  string(REPLACE "@WORK@" "${WORK}" config "${CONFIG_FILE}")
  string(ASCII 239 187 191 bom)
  string(ASCII 13 cr)
  string(REPLACE "|" "${cr}\n" lines "${CONFIG_LINES}")
  get_filename_component(config_dir "${config}" DIRECTORY)
  file(MAKE_DIRECTORY "${config_dir}")
  file(WRITE "${config}" "${bom}${lines}${cr}\n")
endif()
execute_process(COMMAND ${env} "${EXE}" ${args}
                OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE code)

set(problems "")
if(NOT DEFINED EXPECT_CODE)
  set(EXPECT_CODE 0)
endif()
if(NOT code STREQUAL EXPECT_CODE)
  string(APPEND problems "exit status ${code}, expected ${EXPECT_CODE}\n")
endif()
if(EXPECT_STDOUT)
  file(READ "${EXPECT_STDOUT}" want)
  if(NOT out STREQUAL want)
    string(APPEND problems "stdout differs from ${EXPECT_STDOUT}\n--- got ---\n${out}--- expected ---\n${want}")
  endif()
endif()
if(STDOUT_MATCH AND NOT out MATCHES "${STDOUT_MATCH}")
  string(APPEND problems "stdout does not match ${STDOUT_MATCH}\n")
endif()
foreach(re IN LISTS STDERR_MATCH)
  if(NOT err MATCHES "${re}")
    string(APPEND problems "stderr does not match ${re}\n")
  endif()
endforeach()
if(EXPECT_FRAMES)
  file(STRINGS "${EXPECT_FRAMES}" want_frames)
  string(REGEX MATCHALL "frame [0-9]+ [0-9a-f]+" got_frames "${err}")
  if(NOT got_frames STREQUAL want_frames)
    string(APPEND problems "frame hashes differ\n  got      ${got_frames}\n  expected ${want_frames}\n")
  endif()
endif()
if(EXPECT_FILE)
  string(REPLACE "@WORK@" "${WORK}" produced "${EXPECT_FILE}")
  if(NOT EXISTS "${produced}")
    string(APPEND problems "${produced} was not written\n")
  elseif(EXPECT_SHA256)
    file(SHA256 "${produced}" sum)
    if(NOT sum STREQUAL EXPECT_SHA256)
      string(APPEND problems "${produced} SHA-256 ${sum}, expected ${EXPECT_SHA256}\n")
    endif()
  endif()
endif()
if(DEFINED EXPECT_TREE)
  file(GLOB_RECURSE tree LIST_DIRECTORIES true RELATIVE "${WORK}/data" "${WORK}/data/*")
  list(SORT tree)
  set(want_tree ${EXPECT_TREE})
  list(SORT want_tree)
  if(NOT tree STREQUAL want_tree)
    string(APPEND problems "data directory holds '${tree}', expected '${want_tree}'\n")
  endif()
endif()

if(problems)
  message(FATAL_ERROR "${EXE} ${args}\n${problems}--- stderr ---\n${err}")
endif()
file(REMOVE_RECURSE "${WORK}")
