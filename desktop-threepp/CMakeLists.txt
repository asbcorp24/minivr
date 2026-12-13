cmake_minimum_required(VERSION 3.24)
project(MiniVRThreePP LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.7 REQUIRED COMPONENTS Core Gui Widgets Network)
include(FetchContent)
set(THREEPP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(THREEPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(THREEPP_BUILD_EDITOR OFF CACHE BOOL "" FORCE)
set(THREEPP_WITH_AUDIO OFF CACHE BOOL "" FORCE)
set(THREEPP_WITH_VULKAN OFF CACHE BOOL "" FORCE)
FetchContent_Declare(threepp GIT_REPOSITORY https://github.com/markaren/threepp.git GIT_TAG a03dfd57b94ea25e46f4c853dda41755e9c8906c)
FetchContent_MakeAvailable(threepp)
add_executable(MiniVRThreePP main.cpp)
target_link_libraries(MiniVRThreePP PRIVATE threepp::threepp Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network)
if(WIN32)
 target_compile_definitions(MiniVRThreePP PRIVATE NOMINMAX)
endif()
if(MSVC)
 target_compile_options(MiniVRThreePP PRIVATE /utf-8)
endif()

# Deploy from the exact Qt installation selected by CMake, not another kit on PATH.
if(WIN32)
 get_target_property(_qt_qmake Qt6::qmake IMPORTED_LOCATION)
 get_filename_component(_qt_bin "${_qt_qmake}" DIRECTORY)
 execute_process(COMMAND "${_qt_qmake}" -query QT_INSTALL_PLUGINS
  OUTPUT_VARIABLE _qt_plugins OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
 file(TO_CMAKE_PATH "${_qt_plugins}" _qt_plugins)
 file(WRITE "${CMAKE_BINARY_DIR}/qt-bin.txt" "${_qt_bin}\n")
 if(NOT EXISTS "${_qt_plugins}/imageformats/qwebp.dll")
  message(FATAL_ERROR "Qt WebP plugin missing in ${_qt_plugins}/imageformats. Install Qt Image Formats for this exact Qt MSVC kit using Qt MaintenanceTool.")
 endif()
 add_custom_command(TARGET MiniVRThreePP POST_BUILD
  COMMAND "${_qt_bin}/windeployqt.exe" --release --no-translations "$<TARGET_FILE:MiniVRThreePP>"
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MiniVRThreePP>/imageformats"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_qt_plugins}/imageformats/qwebp.dll" "$<TARGET_FILE_DIR:MiniVRThreePP>/imageformats/qwebp.dll"
  VERBATIM)
endif()
