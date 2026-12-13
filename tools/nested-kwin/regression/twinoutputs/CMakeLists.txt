# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.16)
project(pz_twinoutputs LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(Qt6 REQUIRED COMPONENTS Gui)
add_library(twinoutputs SHARED twinoutputs.cpp)
target_link_libraries(twinoutputs PRIVATE Qt6::Gui ${CMAKE_DL_LIBS})
