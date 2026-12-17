# Mac Wrapped: the AXTUI front end. The data engine is ../src/engine.js (Node).
cmake_minimum_required(VERSION 3.20)
project(mac_wrapped LANGUAGES C CXX)

set(AXTUI_DIR "$ENV{HOME}/Desktop/x/AXTUI" CACHE PATH "Path to the AXTUI source tree")
set(AXTUI_BUILD_DESKTOP OFF CACHE BOOL "" FORCE)
set(AXTUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(AXTUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${AXTUI_DIR} axtui EXCLUDE_FROM_ALL)

add_executable(mac-wrapped-ui main.cpp credentials.cpp report.cpp type.cpp slides.cpp screens.cpp)
target_link_libraries(mac-wrapped-ui PRIVATE axtui "-framework Security")
target_compile_definitions(mac-wrapped-ui PRIVATE MW_ENGINE="${CMAKE_CURRENT_SOURCE_DIR}/../src/engine.js")
axtui_defaults(mac-wrapped-ui)
