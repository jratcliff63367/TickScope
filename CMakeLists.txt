cmake_minimum_required(VERSION 3.16)
project(TickScope VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(TS_STATIC "Static Linux executables" OFF)
if(TS_STATIC)
  add_link_options(-static -s)
endif()
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# The header-only target compiles instrumentation away and has no link dependency.
add_library(Headers INTERFACE)
add_library(TickScope::Headers ALIAS Headers)
target_compile_features(Headers INTERFACE cxx_std_17)
target_include_directories(Headers INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/public>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

add_library(TickScope STATIC src/TickScope.cpp)
add_library(TickScope::TickScope ALIAS TickScope)
target_link_libraries(TickScope PUBLIC Headers)
target_compile_definitions(TickScope PUBLIC TICKSCOPE_ENABLED=1)

set(sdkTargets Headers TickScope)
set(publicHeaders include/public/tickscope/TickScope.h)
set(TICKSCOPE_HAS_STREAM OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(TICKSCOPE_HAS_STREAM ON)
    find_package(Threads REQUIRED)
    add_library(TickStream STATIC src/TickStream.cpp)
    add_library(TickScope::TickStream ALIAS TickStream)
    target_include_directories(TickStream PRIVATE include/private)
    target_link_libraries(TickStream PUBLIC TickScope Threads::Threads)
    list(APPEND sdkTargets TickStream)
    list(APPEND publicHeaders include/public/tickscope/TickStream.h)
endif()

# Explicit allowlist. No network helper, generated page or test header is installed.
set(configDir "${CMAKE_INSTALL_LIBDIR}/cmake/TickScope")
install(TARGETS ${sdkTargets} EXPORT TickScopeTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES ${publicHeaders} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/tickscope)
install(EXPORT TickScopeTargets NAMESPACE TickScope:: DESTINATION ${configDir})
configure_package_config_file(cmake/TickScopeConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/TickScopeConfig.cmake" INSTALL_DESTINATION ${configDir})
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/TickScopeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/TickScopeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/TickScopeConfigVersion.cmake" DESTINATION ${configDir})

if(NOT TICKSCOPE_HAS_STREAM)
    return()
endif()
add_executable(TickScopeArena examples/Arena.cpp)
target_link_libraries(TickScopeArena PRIVATE Headers Threads::Threads)
add_executable(TickScopeArenaProfile examples/Arena.cpp)
target_link_libraries(TickScopeArenaProfile PRIVATE TickStream)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS viewer/index.html)
file(READ viewer/index.html HTML)
configure_file(viewer/Page.h.in Page.h @ONLY)
add_executable(TickScopeViewer src/Viewer.cpp)
target_include_directories(TickScopeViewer PRIVATE include/private ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(TickScopeViewer PRIVATE Threads::Threads)
enable_testing()
add_executable(TickScopeTests tests/Tests.cpp tests/Off.cpp)
target_link_libraries(TickScopeTests PRIVATE TickStream)
add_test(NAME Recorder COMMAND TickScopeTests)
add_executable(TickScopeBench tests/Bench.cpp)
target_link_libraries(TickScopeBench PRIVATE TickScope)
add_test(NAME CompareBuilds COMMAND ${CMAKE_COMMAND} -DDIR=$<TARGET_FILE_DIR:TickScopeArena> -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/compare.cmake)
add_test(NAME InstalledConsumer COMMAND ${CMAKE_COMMAND}
    -DBUILD_TREE=${CMAKE_CURRENT_BINARY_DIR} -DCONSUMER=${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/InstalledConsumer.cmake)
