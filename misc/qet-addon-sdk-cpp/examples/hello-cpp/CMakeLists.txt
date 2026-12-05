# Copyright 2006-2026 The QElectroTech Team
# This file is part of QElectroTech, GPL-2.0-or-later.
#
# The C++ reference add-on. Build on its own:
#   cmake -S . -B build -DCMAKE_PREFIX_PATH=<Qt>
#   cmake --build build
# then put hello-cpp (hello-cpp.exe) next to qet-addon.json and add the
# folder in Add-ons > Manage add-ons > Developer.
cmake_minimum_required(VERSION 3.16)
project(qet_addon_hello_cpp LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT TARGET Qt::Network)
  find_package(Qt6 REQUIRED COMPONENTS Core Network)
endif()
add_executable(hello-cpp main.cpp)
target_include_directories(hello-cpp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../include)
target_link_libraries(hello-cpp PRIVATE Qt::Core Qt::Network)
