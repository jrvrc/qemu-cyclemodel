# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.16)
project(cyclemodel_silkit_sc LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# SystemC (3.x provides SystemC::systemc; older packages use SystemC_LIBRARIES;
# a plain installation can be found through SYSTEMC_HOME).
find_package(SystemCLanguage CONFIG QUIET)
if(TARGET SystemC::systemc)
    set(SYSTEMC_TARGET SystemC::systemc)
else()
    find_package(SystemC QUIET)
    if(SystemC_FOUND)
        if(SystemC_INCLUDE_DIRS)
            include_directories(${SystemC_INCLUDE_DIRS})
        endif()
        set(SYSTEMC_TARGET ${SystemC_LIBRARIES})
    elseif(DEFINED ENV{SYSTEMC_HOME})
        include_directories($ENV{SYSTEMC_HOME}/include)
        link_directories($ENV{SYSTEMC_HOME}/lib)
        set(SYSTEMC_TARGET systemc)
    else()
        message(FATAL_ERROR
            "SystemC not found. Install it so find_package(SystemCLanguage) works, "
            "or set SYSTEMC_HOME to an installation prefix.")
    endif()
endif()

# SIL Kit (5.x provides SilKit::SilKit or SilKit::silkit; fall back to SILKIT_ROOT).
find_package(SilKit CONFIG QUIET)
if(TARGET SilKit::SilKit)
    set(SILKIT_TARGET SilKit::SilKit)
elseif(TARGET SilKit::silkit)
    set(SILKIT_TARGET SilKit::silkit)
elseif(DEFINED ENV{SILKIT_ROOT})
    include_directories($ENV{SILKIT_ROOT}/include)
    link_directories($ENV{SILKIT_ROOT}/lib)
    set(SILKIT_TARGET SilKit)
else()
    message(FATAL_ERROR
        "SIL Kit not found. Install it so find_package(SilKit) works, "
        "or set SILKIT_ROOT to an installation prefix.")
endif()

add_library(cyclemodel_silkit_sc STATIC src/silkit_sc_bridge.cpp)
target_include_directories(cyclemodel_silkit_sc PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(cyclemodel_silkit_sc PUBLIC ${SILKIT_TARGET} ${SYSTEMC_TARGET})

add_executable(cyclemodel_sc_demo src/demo_sc_main.cpp)
target_link_libraries(cyclemodel_sc_demo PRIVATE cyclemodel_silkit_sc)