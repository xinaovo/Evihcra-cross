cmake_minimum_required(VERSION 3.20)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" EVIHCRA_VERSION LIMIT_COUNT 1)
project(Evihcra VERSION ${EVIHCRA_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
option(EVIHCRA_GUI "Build the cross-platform Hello ImGui application" ON)
include(CTest)
configure_file(cmake/version.hpp.in generated/evihcra/version.hpp @ONLY)
set(EVIHCRA_REPOSITORY "https://github.com/xinaovo/Evihcra")
string(TIMESTAMP EVIHCRA_BUILD_DATE "%Y-%m-%d" UTC)
configure_file(cmake/build_info.hpp.in generated/evihcra/build_info.hpp @ONLY)
if(MSVC)
  add_compile_options(/utf-8 /W4 $<$<COMPILE_LANGUAGE:CXX>:/EHsc>)
  add_compile_options($<$<CONFIG:Release>:/O2> $<$<CONFIG:Release>:/Gy> $<$<CONFIG:Release>:/Gw> $<$<CONFIG:Release>:/GL>)
  add_link_options($<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/OPT:ICF> $<$<CONFIG:Release>:/LTCG>)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()
add_library(evihcra_crypto STATIC
  third_party/mbedtls/library/aes.c third_party/mbedtls/library/sha1.c
  third_party/mbedtls/library/sha256.c third_party/mbedtls/library/md.c
  third_party/mbedtls/library/pkcs5.c third_party/mbedtls/library/platform_util.c
  third_party/mbedtls/library/constant_time.c)
target_include_directories(evihcra_crypto PUBLIC third_party/mbedtls/include PRIVATE src/core)
target_compile_definitions(evihcra_crypto PUBLIC MBEDTLS_CONFIG_FILE="crypto_config.h")
add_library(evihcra_core STATIC src/core/codec.cpp src/core/archive.cpp src/core/crypto.cpp src/core/stream.cpp src/core/i18n.cpp)
if(NOT WIN32)
  target_compile_definitions(evihcra_core PRIVATE _FILE_OFFSET_BITS=64)
endif()
target_include_directories(evihcra_core PUBLIC include "${CMAKE_CURRENT_BINARY_DIR}/generated" PRIVATE src/core)
target_link_libraries(evihcra_core PRIVATE evihcra_crypto)
if(WIN32)
  target_compile_definitions(evihcra_core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
  target_link_libraries(evihcra_core PRIVATE bcrypt)
endif()
add_executable(evihcra src/cli/main.cpp)
set_target_properties(evihcra PROPERTIES OUTPUT_NAME evihcra-cli)
target_link_libraries(evihcra PRIVATE evihcra_core)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(evihcra PRIVATE $<$<CONFIG:Release>:-s>)
endif()
if(WIN32)
  enable_language(RC)
  configure_file(src/gui/assets/app_settings/icon.ico generated/app.ico COPYONLY)
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/icon.rc" "101 ICON \"app.ico\"\n")
  set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/generated/icon.rc" PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/app.ico")
  target_sources(evihcra PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/icon.rc")
endif()

if(EVIHCRA_GUI)
  # Hello ImGui (https://github.com/pthom/hello_imgui) provides the portable
  # window, OpenGL/Dear ImGui backend and asset system used by the GUI.
  set(HELLOIMGUI_USE_GLFW3 ON CACHE BOOL "" FORCE)
  set(HELLOIMGUI_HAS_OPENGL3 ON CACHE BOOL "" FORCE)
  set(HELLOIMGUI_DOWNLOAD_GLFW_IF_NEEDED ON CACHE BOOL "" FORCE)
  set(HELLOIMGUI_DOWNLOAD_SDL_IF_NEEDED OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_USE_FREETYPE OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_DOWNLOAD_FREETYPE_IF_NEEDED OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_USE_FREETYPE_PLUTOSVG OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_INSTALL OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_WIN32_AUTO_WINMAIN OFF CACHE BOOL "" FORCE)
  set(HELLOIMGUI_WIN32_NO_CONSOLE ON CACHE BOOL "" FORCE)
  include(FetchContent)
  FetchContent_Declare(hello_imgui
    GIT_REPOSITORY https://github.com/pthom/hello_imgui.git
    GIT_TAG v1.92.901
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE)
  FetchContent_MakeAvailable(hello_imgui)
  hello_imgui_add_app(Evihcra
    src/gui/main.cpp
    src/gui/platform.cpp
    src/gui/file_dialog.cpp
    ASSETS_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/assets")
  if(WIN32)
    target_sources(Evihcra PRIVATE src/gui/win32_entry.cpp)
  endif()
  target_include_directories(Evihcra PRIVATE src/gui)
  target_link_libraries(Evihcra PRIVATE evihcra_core)
  if(WIN32)
    target_link_libraries(Evihcra PRIVATE advapi32 shell32)
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(Evihcra PRIVATE $<$<CONFIG:Release>:-s>)
    add_custom_target(appimage
      COMMAND ${CMAKE_COMMAND} -E env
        "EVIHCRA_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}"
        "EVIHCRA_SKIP_BUILD=1"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_appimage.sh"
      DEPENDS Evihcra evihcra
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
      COMMENT "Building Linux AppImage"
      USES_TERMINAL
      VERBATIM)
  endif()
  if(APPLE)
    target_link_libraries(Evihcra PRIVATE "-framework Cocoa")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(evihcra_core_tests tests/core_tests.cpp)
  target_link_libraries(evihcra_core_tests PRIVATE evihcra_core)
  add_test(NAME core COMMAND evihcra_core_tests)
endif()
