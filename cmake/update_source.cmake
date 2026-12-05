# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
#
# The program updater (sources/updater, dev_doc/updater.md): the GitHub
# repository whose releases this build updates from, and its build number,
# fixed now and compiled in. Without a repository the program has no
# updater: no menu entry, no check, no network access for it.

message(" - update_source")

# an edition that publishes updates names its repository here, in a file
# of its own (cmake/update_source_default.cmake); without it: none
include(${CMAKE_CURRENT_LIST_DIR}/update_source_default.cmake OPTIONAL)

set(QET_UPDATE_REPOSITORY "${QET_UPDATE_REPOSITORY_DEFAULT}" CACHE STRING
  "GitHub repository (owner/name) whose releases this build updates from; empty: no updater")
if(QET_UPDATE_REPOSITORY AND NOT QET_UPDATE_REPOSITORY MATCHES "^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")
  message(FATAL_ERROR "QET_UPDATE_REPOSITORY must be owner/name, not ${QET_UPDATE_REPOSITORY}")
endif()

# The build number: the number of commits of the history built (it grows
# with every commit of master), or QET_UPDATE_BUILD from the environment.
# A shallow clone cannot count: 0, older than every release, as a local
# build without git.
set(_qet_update_build_default 0)
if(NOT "$ENV{QET_UPDATE_BUILD}" STREQUAL "")
  set(_qet_update_build_default "$ENV{QET_UPDATE_BUILD}")
elseif(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
  execute_process(COMMAND ${GIT_EXECUTABLE} -C ${PROJECT_SOURCE_DIR} rev-parse --is-shallow-repository
    OUTPUT_VARIABLE _qet_shallow OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(_qet_shallow STREQUAL "false")
    execute_process(COMMAND ${GIT_EXECUTABLE} -C ${PROJECT_SOURCE_DIR} rev-list --count HEAD
      OUTPUT_VARIABLE _qet_update_build_default OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  endif()
endif()
# not cached: a new commit is a new number at the next configure
set(QET_UPDATE_BUILD "${_qet_update_build_default}")
if(NOT QET_UPDATE_BUILD MATCHES "^[0-9]+$")
  message(FATAL_ERROR "QET_UPDATE_BUILD must be a number, not ${QET_UPDATE_BUILD}")
endif()

configure_file(
  ${CMAKE_CURRENT_LIST_DIR}/qet_update_config.h.in
  ${CMAKE_BINARY_DIR}/generated/qet_update_config.h)

if(QET_UPDATE_REPOSITORY)
  message(STATUS "Updates from https://github.com/${QET_UPDATE_REPOSITORY}/releases, build ${QET_UPDATE_BUILD}")
else()
  message(STATUS "No update source (QET_UPDATE_REPOSITORY): the program updater is off")
endif()

list(APPEND QET_SRC_FILES
  ${QET_DIR}/sources/updater/updatemanifest.cpp
  ${QET_DIR}/sources/updater/updatemanifest.h
  ${QET_DIR}/sources/updater/updater.cpp
  ${QET_DIR}/sources/updater/updater.h)

# The helper that replaces the program while it is not running: standard
# C++ and miniz only (no Qt), so it can run from a copy outside the
# AppImage or the program folder it replaces.
add_executable(qet-updater
  ${CMAKE_CURRENT_LIST_DIR}/../sources/updater/helper/qetupdatermain.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../sources/updater/helper/updateinstall.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../sources/container/miniz/miniz.c)
set_target_properties(qet-updater PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
# it runs from a copy, away from the libraries shipped with QElectroTech:
# the C++ runtime linked in
if(MINGW)
  target_link_options(qet-updater PRIVATE -static)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND NOT APPLE)
  target_link_options(qet-updater PRIVATE -static-libstdc++ -static-libgcc)
endif()
