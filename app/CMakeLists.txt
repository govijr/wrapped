# Mac Wrapped: the AXTUI front end. The data engine is ../src/engine.js (Node).
cmake_minimum_required(VERSION 3.20)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../package.json" MW_PACKAGE)
string(JSON MW_VERSION GET "${MW_PACKAGE}" version)
project(mac_wrapped VERSION ${MW_VERSION} LANGUAGES C CXX)

set(AXTUI_DIR "$ENV{AXTUI_DIR}" CACHE PATH "Local AXTUI source tree. Empty downloads the pinned commit")
set(MW_ENGINE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../src/engine.js" CACHE STRING "Engine used when the launcher doesn't set MW_ENGINE")
set(AXTUI_BUILD_DESKTOP OFF CACHE BOOL "" FORCE)
set(AXTUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(AXTUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
if(NOT AXTUI_DIR)
  include(FetchContent)
  FetchContent_Declare(axtui_source
    GIT_REPOSITORY https://github.com/govijr/TUITron.git
    GIT_TAG 1d67ba2df050782b764a03c723d4c0208a74b612  # 0.2.0; AXTUI has no release tags yet
    GIT_SUBMODULES ""
    SOURCE_SUBDIR do-not-add)  # added below, the same way as a local tree
  FetchContent_MakeAvailable(axtui_source)
  set(axtui_tree "${axtui_source_SOURCE_DIR}")
else()
  set(axtui_tree "${AXTUI_DIR}")
endif()
add_subdirectory(${axtui_tree} axtui EXCLUDE_FROM_ALL)

add_executable(mac-wrapped-ui main.cpp credentials.cpp report.cpp type.cpp slides.cpp screens.cpp)
target_link_libraries(mac-wrapped-ui PRIVATE axtui "-framework Security")
target_compile_definitions(mac-wrapped-ui PRIVATE MW_ENGINE="${MW_ENGINE_PATH}" MW_VERSION="${MW_VERSION}")
axtui_defaults(mac-wrapped-ui)
