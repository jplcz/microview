# SPDX-FileCopyrightText: 2026 Jarosław Pelczar
#
# SPDX-License-Identifier: BSD-2-Clause

cmake_minimum_required(VERSION 3.20)
project(jplcz_microview VERSION 0.2.0 LANGUAGES CXX)

# The oldest releases of the dependencies that work.
set(JPLCZ_MICROVIEW_RELOCO_VERSION 0.16.0)
set(JPLCZ_MICROVIEW_MICROFMT_VERSION 0.11.0)
set(JPLCZ_MICROVIEW_STRUCTO_VERSION 0.13.0)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(JPLCZ_MICROVIEW_IS_TOP_LEVEL ON)
else()
    set(JPLCZ_MICROVIEW_IS_TOP_LEVEL OFF)
endif()
set(JPLCZ_MICROVIEW_DEVELOPMENT_DEFAULT ${JPLCZ_MICROVIEW_IS_TOP_LEVEL})

option(JPLCZ_MICROVIEW_BUILD_TESTS "Build the test suite" ${JPLCZ_MICROVIEW_DEVELOPMENT_DEFAULT})
option(JPLCZ_MICROVIEW_BUILD_EXAMPLES "Build the examples" ${JPLCZ_MICROVIEW_DEVELOPMENT_DEFAULT})
option(JPLCZ_MICROVIEW_BUILD_FUZZERS "Build the fuzz harnesses (see docs/fuzzing.md)" OFF)
option(JPLCZ_MICROVIEW_ENABLE_STRICT_WARNINGS "Build tests and examples with strict warnings"
    ${JPLCZ_MICROVIEW_DEVELOPMENT_DEFAULT})
option(JPLCZ_MICROVIEW_ENABLE_WERROR "Treat warnings as errors in tests and examples"
    ${JPLCZ_MICROVIEW_DEVELOPMENT_DEFAULT})
option(JPLCZ_MICROVIEW_BUILD_SHARED
    "Also build microview as a shared library (jplcz_microview::shared), and the tests against it" OFF)
option(JPLCZ_MICROVIEW_INSTALL "Install the headers, docs and the CMake package" ${JPLCZ_MICROVIEW_IS_TOP_LEVEL})
option(JPLCZ_MICROVIEW_INSTALL_HEADERS_ONLY
    "With JPLCZ_MICROVIEW_INSTALL, install only the headers (for a parent build that exports everything itself)" OFF)

include(GNUInstallDirs)
set(JPLCZ_MICROVIEW_INSTALL_CMAKEDIR "${CMAKE_INSTALL_DATADIR}/cmake/jplcz_microview" CACHE STRING
    "Where the CMake package files are installed, relative to the prefix")

# Optional backends that need an external library. AUTO: enabled when the library is found.
set(JPLCZ_MICROVIEW_WITH_NCURSES AUTO CACHE STRING "Build the ncurses backend target: ON, OFF or AUTO")
set(JPLCZ_MICROVIEW_WITH_SDL2 AUTO CACHE STRING "Build the SDL2 backend target: ON, OFF or AUTO")
set(JPLCZ_MICROVIEW_WITH_SDL3 AUTO CACHE STRING "Build the SDL3 backend target: ON, OFF or AUTO")
foreach(_backend NCURSES SDL2 SDL3)
    set_property(CACHE JPLCZ_MICROVIEW_WITH_${_backend} PROPERTY STRINGS ON OFF AUTO)
endforeach()

# ---- dependencies: jplcz_reloco, jplcz_microfmt and jplcz_structo ----------------------------------------------
#
# Each comes from a local checkout when JPLCZ_MICROVIEW_<NAME>_SOURCE_DIR is set (as a cache variable or in the
# environment), otherwise from its Git repository, at the release named above or JPLCZ_MICROVIEW_<NAME>_GIT_TAG. A parent project that already provides the target keeps its own.
include(FetchContent)

function(jplcz_microview_dependency name upper repository)
    set(JPLCZ_MICROVIEW_${upper}_SOURCE_DIR "" CACHE PATH "Local ${name} checkout to use instead of fetching it")
    if(NOT JPLCZ_MICROVIEW_${upper}_SOURCE_DIR AND DEFINED ENV{JPLCZ_MICROVIEW_${upper}_SOURCE_DIR})
        set(JPLCZ_MICROVIEW_${upper}_SOURCE_DIR "$ENV{JPLCZ_MICROVIEW_${upper}_SOURCE_DIR}" CACHE PATH
            "Local ${name} checkout to use instead of fetching it" FORCE)
    endif()
    set(tag "v${JPLCZ_MICROVIEW_${upper}_VERSION}")
    if(DEFINED ENV{JPLCZ_MICROVIEW_${upper}_GIT_TAG}) # CI follows the dependencies' master
        set(tag "$ENV{JPLCZ_MICROVIEW_${upper}_GIT_TAG}")
    endif()
    set(JPLCZ_MICROVIEW_${upper}_GIT_TAG "${tag}" CACHE STRING "Git tag or commit of ${name} to fetch")
    if(JPLCZ_MICROVIEW_${upper}_SOURCE_DIR)
        FetchContent_Declare(${name} SOURCE_DIR "${JPLCZ_MICROVIEW_${upper}_SOURCE_DIR}")
    else()
        FetchContent_Declare(${name} GIT_REPOSITORY "${repository}" GIT_TAG "${JPLCZ_MICROVIEW_${upper}_GIT_TAG}")
    endif()
endfunction()

if(NOT TARGET jplcz_reloco::reloco)
    jplcz_microview_dependency(jplcz_reloco RELOCO "https://github.com/jplcz/reloco.git")
    set(JPLCZ_RELOCO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(JPLCZ_RELOCO_BUILD_HEADER_CHECKS OFF CACHE BOOL "" FORCE)
    set(JPLCZ_RELOCO_ENABLE_STRICT_WARNINGS OFF CACHE BOOL "" FORCE)
    # An installed microview needs reloco installed beside it, with its docs in its own folder (GNUInstallDirs'
    # CMAKE_INSTALL_DOCDIR is microview's by now).
    set(JPLCZ_RELOCO_INSTALL_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/jplcz_reloco" CACHE STRING "")
    set(JPLCZ_RELOCO_INSTALL ${JPLCZ_MICROVIEW_INSTALL} CACHE BOOL "" FORCE)
    set(JPLCZ_RELOCO_INSTALL_HEADERS_ONLY ${JPLCZ_MICROVIEW_INSTALL_HEADERS_ONLY} CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(jplcz_reloco)
endif()

if(NOT TARGET jplcz_microfmt::microfmt)
    jplcz_microview_dependency(jplcz_microfmt MICROFMT "https://github.com/jplcz/microfmt.git")
    set(JPLCZ_MICROFMT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(JPLCZ_MICROFMT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(JPLCZ_MICROFMT_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
    set(JPLCZ_MICROFMT_BUILD_HEADER_CHECKS OFF CACHE BOOL "" FORCE)
    set(JPLCZ_MICROFMT_CHECK_NO_STD_TYPES OFF CACHE BOOL "" FORCE)
    set(JPLCZ_MICROFMT_INSTALL_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/jplcz_microfmt" CACHE STRING "")
    set(JPLCZ_MICROFMT_INSTALL ${JPLCZ_MICROVIEW_INSTALL} CACHE BOOL "" FORCE)
    set(JPLCZ_MICROFMT_INSTALL_HEADERS_ONLY ${JPLCZ_MICROVIEW_INSTALL_HEADERS_ONLY} CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(jplcz_microfmt)
endif()

if(NOT TARGET jplcz_structo::structo)
    jplcz_microview_dependency(jplcz_structo STRUCTO "https://github.com/jplcz/structo.git")
    set(JPLCZ_STRUCTO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(JPLCZ_STRUCTO_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(JPLCZ_STRUCTO_BUILD_HEADER_CHECKS OFF CACHE BOOL "" FORCE)
    set(JPLCZ_STRUCTO_CHECK_NO_STD_TYPES OFF CACHE BOOL "" FORCE)
    set(JPLCZ_STRUCTO_ENABLE_STRICT_WARNINGS OFF CACHE BOOL "" FORCE)
    set(JPLCZ_STRUCTO_INSTALL_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/jplcz_structo" CACHE STRING "")
    set(JPLCZ_STRUCTO_INSTALL ${JPLCZ_MICROVIEW_INSTALL} CACHE BOOL "" FORCE)
    set(JPLCZ_STRUCTO_INSTALL_HEADERS_ONLY ${JPLCZ_MICROVIEW_INSTALL_HEADERS_ONLY} CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(jplcz_structo)
endif()

# ---- the library ------------------------------------------------------------------------------------------------

add_library(jplcz_microview INTERFACE)
add_library(jplcz_microview::microview ALIAS jplcz_microview)
target_compile_features(jplcz_microview INTERFACE cxx_std_17)
target_include_directories(jplcz_microview INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(jplcz_microview INTERFACE jplcz_reloco::reloco jplcz_microfmt::microfmt jplcz_structo::structo)

# ---- optional backends ------------------------------------------------------------------------------------------

set(JPLCZ_MICROVIEW_BACKENDS "")

if(NOT JPLCZ_MICROVIEW_WITH_NCURSES STREQUAL "OFF")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(JPLCZ_MICROVIEW_NCURSESW QUIET IMPORTED_TARGET ncursesw)
    endif()
    if(TARGET PkgConfig::JPLCZ_MICROVIEW_NCURSESW)
        add_library(jplcz_microview_ncurses INTERFACE)
        target_link_libraries(jplcz_microview_ncurses INTERFACE jplcz_microview PkgConfig::JPLCZ_MICROVIEW_NCURSESW)
    else()
        set(CURSES_NEED_WIDE TRUE)
        find_package(Curses QUIET)
        if(CURSES_FOUND)
            add_library(jplcz_microview_ncurses INTERFACE)
            target_include_directories(jplcz_microview_ncurses INTERFACE ${CURSES_INCLUDE_DIRS})
            target_link_libraries(jplcz_microview_ncurses INTERFACE jplcz_microview ${CURSES_LIBRARIES})
        endif()
    endif()
    if(TARGET jplcz_microview_ncurses)
        add_library(jplcz_microview::ncurses ALIAS jplcz_microview_ncurses)
        list(APPEND JPLCZ_MICROVIEW_BACKENDS ncurses)
    elseif(JPLCZ_MICROVIEW_WITH_NCURSES STREQUAL "ON")
        message(FATAL_ERROR "JPLCZ_MICROVIEW_WITH_NCURSES is ON but ncursesw was not found")
    endif()
endif()

foreach(_sdl SDL2 SDL3)
    string(TOLOWER ${_sdl} _lower)
    if(NOT JPLCZ_MICROVIEW_WITH_${_sdl} STREQUAL "OFF")
        find_package(${_sdl} CONFIG QUIET)
        if(TARGET ${_sdl}::${_sdl})
            add_library(jplcz_microview_${_lower} INTERFACE)
            add_library(jplcz_microview::${_lower} ALIAS jplcz_microview_${_lower})
            target_link_libraries(jplcz_microview_${_lower} INTERFACE jplcz_microview ${_sdl}::${_sdl})
            list(APPEND JPLCZ_MICROVIEW_BACKENDS ${_lower})
        elseif(JPLCZ_MICROVIEW_WITH_${_sdl} STREQUAL "ON")
            message(FATAL_ERROR "JPLCZ_MICROVIEW_WITH_${_sdl} is ON but ${_sdl} was not found")
        endif()
    endif()
endforeach()

if(JPLCZ_MICROVIEW_IS_TOP_LEVEL)
    message(STATUS "microview backends with external libraries: ${JPLCZ_MICROVIEW_BACKENDS}")
endif()

# ---- the shared library -----------------------------------------------------------------------------------------

# Header-only by default; this compiles the .ipp definitions once into a shared object. Its users get
# MICROVIEW_SHARED, so their headers only declare: every class's vtable and type info live in the library.
if(JPLCZ_MICROVIEW_BUILD_SHARED)
    add_library(jplcz_microview_shared SHARED src/microview_shared.cpp)
    add_library(jplcz_microview::shared ALIAS jplcz_microview_shared)
    target_link_libraries(jplcz_microview_shared PUBLIC jplcz_microview)
    # RELOCO_ENABLE_EXPORT gives reloco::type_id one identity across the library boundary, so a reloco::any made on
    # one side is recognised on the other (item model values); it must match in the library and its users: PUBLIC.
    target_compile_definitions(jplcz_microview_shared PUBLIC MICROVIEW_SHARED RELOCO_ENABLE_EXPORT
        PRIVATE MICROVIEW_SHARED_BUILD)
    set_target_properties(jplcz_microview_shared PROPERTIES
        OUTPUT_NAME jplcz_microview
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    if(TARGET jplcz_microview_ncurses)
        target_link_libraries(jplcz_microview_shared PRIVATE jplcz_microview_ncurses)
        target_compile_definitions(jplcz_microview_shared PRIVATE MICROVIEW_SHARED_WITH_NCURSES)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_options(jplcz_microview_shared PRIVATE -Wl,--no-undefined)
    endif()
endif()

# ---- warnings for our own targets -------------------------------------------------------------------------------

function(jplcz_microview_warnings target)
    if(JPLCZ_MICROVIEW_ENABLE_STRICT_WARNINGS AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
            -Wnon-virtual-dtor -Woverloaded-virtual)
    endif()
    if(JPLCZ_MICROVIEW_ENABLE_WERROR AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE -Werror)
    endif()
endfunction()

# ---- fuzzing ----------------------------------------------------------------------------------------------------

if(JPLCZ_MICROVIEW_BUILD_FUZZERS)
    enable_testing()
    add_subdirectory(fuzz)
endif()

# ---- tests ------------------------------------------------------------------------------------------------------

if(JPLCZ_MICROVIEW_BUILD_TESTS)
    enable_testing()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_FOUND)
        add_test(NAME jplcz_microview_no_floats
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-no-floats.py"
                --include-dir "${CMAKE_CURRENT_SOURCE_DIR}/include")
    endif()
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
    include(GoogleTest)

    set(JPLCZ_MICROVIEW_TEST_SOURCES
        tests/test_ansi.cpp
        tests/test_application.cpp
        tests/test_canvas.cpp
        tests/test_controls.cpp
        tests/test_damage.cpp
        tests/test_framebuffer.cpp
        tests/test_geometry_style.cpp
        tests/test_psf.cpp
        tests/test_views.cpp
        tests/test_features.cpp
        tests/test_io.cpp
        tests/test_terminal.cpp
        tests/test_gallery.cpp
        tests/test_editing.cpp
        tests/test_pty.cpp
        tests/test_testing.cpp
        tests/test_bindings.cpp
        tests/test_layout.cpp
        tests/test_table.cpp
        tests/test_help.cpp
        tests/test_dashboard.cpp
        tests/test_dialogs.cpp
        tests/test_editor_features.cpp
        tests/test_syntax.cpp
        tests/test_line_chart.cpp
        tests/test_desktop_state.cpp
        tests/test_more_features.cpp
        tests/test_model.cpp
        tests/test_model_views.cpp
        tests/test_proxy.cpp
    tests/test_tree_model.cpp
    tests/test_cells.cpp
    tests/test_selection.cpp
    tests/test_view_json.cpp
    tests/test_object.cpp
    tests/test_accessibility.cpp
    tests/test_view_reload.cpp
    tests/test_inspector.cpp
    tests/test_autocomplete.cpp
    tests/test_grid.cpp
    tests/test_image.cpp
    tests/test_links.cpp
    tests/test_markdown.cpp
    tests/test_bindings_data.cpp
        tests/test_navigation.cpp
        tests/test_widgets.cpp)
    add_executable(jplcz_microview_tests ${JPLCZ_MICROVIEW_TEST_SOURCES})
    target_link_libraries(jplcz_microview_tests PRIVATE jplcz_microview GTest::gtest_main)
    jplcz_microview_warnings(jplcz_microview_tests)
    gtest_discover_tests(jplcz_microview_tests)

    # The same tests against the shared library: every definition and vtable must come from it.
    if(JPLCZ_MICROVIEW_BUILD_SHARED)
        jplcz_microview_warnings(jplcz_microview_shared)
        add_executable(jplcz_microview_shared_tests ${JPLCZ_MICROVIEW_TEST_SOURCES})
        target_link_libraries(jplcz_microview_shared_tests PRIVATE jplcz_microview_shared GTest::gtest_main)
        jplcz_microview_warnings(jplcz_microview_shared_tests)
        gtest_discover_tests(jplcz_microview_shared_tests TEST_PREFIX "shared.")
    endif()

    add_executable(jplcz_microview_structo_tests tests/test_structo.cpp)
    target_link_libraries(jplcz_microview_structo_tests PRIVATE jplcz_microview GTest::gtest_main)
    jplcz_microview_warnings(jplcz_microview_structo_tests)
    if(DEFINED jplcz_structo_SOURCE_DIR AND EXISTS "${jplcz_structo_SOURCE_DIR}/examples/fonts/terminus_8x16_font.hpp")
        target_include_directories(jplcz_microview_structo_tests PRIVATE "${jplcz_structo_SOURCE_DIR}/examples")
        target_compile_definitions(jplcz_microview_structo_tests PRIVATE MICROVIEW_TEST_STRUCTO_FONT=1)
    endif()
    gtest_discover_tests(jplcz_microview_structo_tests)

    # The coroutine layer needs C++20.
    add_executable(jplcz_microview_coroutine_tests tests/test_coroutine.cpp)
    target_link_libraries(jplcz_microview_coroutine_tests PRIVATE jplcz_microview GTest::gtest_main)
    set_target_properties(jplcz_microview_coroutine_tests PROPERTIES
        CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    jplcz_microview_warnings(jplcz_microview_coroutine_tests)
    gtest_discover_tests(jplcz_microview_coroutine_tests)

    # Every header compiles on its own, without exceptions or RTTI, in each standard.
    foreach(_std 17 20 23)
        add_library(jplcz_microview_header_check_cxx${_std} OBJECT tests/compile_all_headers.cpp)
        target_link_libraries(jplcz_microview_header_check_cxx${_std} PRIVATE jplcz_microview)
        # SDL2 and SDL3 cannot share a translation unit: SDL3 gets its own check below.
        foreach(_lower IN LISTS JPLCZ_MICROVIEW_BACKENDS)
            if(NOT _lower STREQUAL "sdl3")
                target_link_libraries(jplcz_microview_header_check_cxx${_std} PRIVATE jplcz_microview_${_lower})
                string(TOUPPER ${_lower} _upper)
                target_compile_definitions(jplcz_microview_header_check_cxx${_std} PRIVATE
                    MICROVIEW_TEST_HAS_${_upper}=1)
            endif()
        endforeach()
        set_target_properties(jplcz_microview_header_check_cxx${_std} PROPERTIES
            CXX_STANDARD ${_std} CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
            target_compile_options(jplcz_microview_header_check_cxx${_std} PRIVATE -fno-exceptions -fno-rtti)
        endif()
        jplcz_microview_warnings(jplcz_microview_header_check_cxx${_std})
    endforeach()
    if(TARGET jplcz_microview_sdl3)
        add_library(jplcz_microview_header_check_sdl3 OBJECT tests/compile_sdl3_header.cpp)
        target_link_libraries(jplcz_microview_header_check_sdl3 PRIVATE jplcz_microview_sdl3)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
            target_compile_options(jplcz_microview_header_check_sdl3 PRIVATE -fno-exceptions -fno-rtti)
        endif()
        jplcz_microview_warnings(jplcz_microview_header_check_sdl3)
    endif()
endif()

# ---- examples ---------------------------------------------------------------------------------------------------

if(JPLCZ_MICROVIEW_BUILD_EXAMPLES)
    function(jplcz_microview_example name source)
        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE ${ARGN})
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
            target_compile_options(${name} PRIVATE -fno-exceptions -fno-rtti)
        endif()
        jplcz_microview_warnings(${name})
    endfunction()

    if(UNIX)
        jplcz_microview_example(microview_demo_terminal examples/demo_terminal.cpp jplcz_microview)
        jplcz_microview_example(microview_demo_serial examples/demo_serial.cpp jplcz_microview)
        jplcz_microview_example(microview_demo_gallery examples/demo_gallery.cpp jplcz_microview)
    endif()
    if(UNIX)
        jplcz_microview_example(microview_demo_structo_uart examples/demo_structo_uart.cpp jplcz_microview)
    endif()
    if(TARGET jplcz_microview_ncurses)
        jplcz_microview_example(microview_demo_ncurses examples/demo_ncurses.cpp jplcz_microview_ncurses)
    endif()
    if(TARGET jplcz_microview_sdl2)
        jplcz_microview_example(microview_demo_sdl2 examples/demo_sdl.cpp jplcz_microview_sdl2)
        target_compile_definitions(microview_demo_sdl2 PRIVATE MICROVIEW_DEMO_SDL=2)
    endif()
    if(TARGET jplcz_microview_sdl3)
        jplcz_microview_example(microview_demo_sdl3 examples/demo_sdl.cpp jplcz_microview_sdl3)
        target_compile_definitions(microview_demo_sdl3 PRIVATE MICROVIEW_DEMO_SDL=3)
    endif()
    # structo's example fonts (Terminus and others, some 900 characters each), when structo was built from source:
    # the SDL demos' default font. An installed structo has no examples, and the demos then need a .psf.
    if(DEFINED jplcz_structo_SOURCE_DIR AND EXISTS "${jplcz_structo_SOURCE_DIR}/examples/fonts/terminus_8x16_font.hpp")
        foreach(_demo microview_demo_sdl2 microview_demo_sdl3)
            if(TARGET ${_demo})
                target_include_directories(${_demo} PRIVATE "${jplcz_structo_SOURCE_DIR}/examples")
                target_compile_definitions(${_demo} PRIVATE MICROVIEW_DEMO_STRUCTO_FONT=1)
            endif()
        endforeach()
    endif()
endif()

# ---- install ----------------------------------------------------------------------------------------------------
#
# The package exports jplcz_microview::microview. The optional backend targets (ncurses, sdl2, sdl3) are
# not exported: jplcz_microviewConfig.cmake makes each one when the consumer's build finds its library, so an
# installed microview never pins a library version or path.

if(JPLCZ_MICROVIEW_INSTALL)
    include(CMakePackageConfigHelpers)
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
        COMPONENT Development)
    if(NOT JPLCZ_MICROVIEW_INSTALL_HEADERS_ONLY)
        install(TARGETS jplcz_microview EXPORT jplcz_microviewTargets
            INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
        install(EXPORT jplcz_microviewTargets FILE jplcz_microviewTargets.cmake NAMESPACE jplcz_microview::
            DESTINATION "${JPLCZ_MICROVIEW_INSTALL_CMAKEDIR}" COMPONENT Development)
        set_target_properties(jplcz_microview PROPERTIES EXPORT_NAME microview)
        configure_package_config_file("${CMAKE_CURRENT_SOURCE_DIR}/cmake/jplcz_microviewConfig.cmake.in"
            "${CMAKE_CURRENT_BINARY_DIR}/jplcz_microviewConfig.cmake"
            INSTALL_DESTINATION "${JPLCZ_MICROVIEW_INSTALL_CMAKEDIR}"
            NO_SET_AND_CHECK_MACRO NO_CHECK_REQUIRED_COMPONENTS_MACRO)
        write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/jplcz_microviewConfigVersion.cmake"
            VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
        install(FILES "${CMAKE_CURRENT_BINARY_DIR}/jplcz_microviewConfig.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/jplcz_microviewConfigVersion.cmake"
            DESTINATION "${JPLCZ_MICROVIEW_INSTALL_CMAKEDIR}" COMPONENT Development)
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/README.md" "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
            "${CMAKE_CURRENT_SOURCE_DIR}/CHANGELOG.md" DESTINATION "${CMAKE_INSTALL_DOCDIR}" COMPONENT Documentation)
        install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/docs/" DESTINATION "${CMAKE_INSTALL_DOCDIR}/docs"
            COMPONENT Documentation)
    endif()
endif()
