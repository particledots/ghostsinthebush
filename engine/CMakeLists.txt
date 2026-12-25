# The Ghost Bush audio engine. Plain C++17, no JUCE, no plugin code.

find_package(Threads REQUIRED)
add_library(ghostbush_engine STATIC src/Engine.cpp)
target_include_directories(ghostbush_engine PUBLIC include)
target_compile_features(ghostbush_engine PUBLIC cxx_std_17)
target_link_libraries(ghostbush_engine PUBLIC Threads::Threads)
if(NOT MSVC)
    # -ffp-contract=off: the same sums on Apple Silicon as on Intel
    target_compile_options(ghostbush_engine PRIVATE -O3 -Wall -Wextra -ffp-contract=off -fno-math-errno)
endif()

if(GHOSTBUSH_BUILD_TESTS)
    add_executable(ghostbush_engine_test tests/engine_test.cpp tests/approved/approved_scenes.cpp)
    target_link_libraries(ghostbush_engine_test PRIVATE ghostbush_engine)
    if(NOT MSVC)
        target_compile_options(ghostbush_engine_test PRIVATE -O2 -ffp-contract=off)
    endif()
    target_compile_definitions(ghostbush_engine_test PRIVATE GHOSTBUSH_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_test(NAME engine COMMAND ghostbush_engine_test)
endif()
