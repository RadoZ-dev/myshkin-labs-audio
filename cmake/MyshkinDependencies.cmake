# Shared setup for every Myshkin Labs product: JUCE and the branding.
# Included by the top-level CMakeLists.txt and by each product folder, so each product
# can also be built on its own (cmake -S starlooper -B build-starlooper).
include_guard(GLOBAL)
include(FetchContent)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE is downloaded automatically. To use a local copy: -DJUCE_LOCAL_DIR=C:/path/to/JUCE
if(NOT TARGET juce::juce_core)
    if(JUCE_LOCAL_DIR)
        add_subdirectory(${JUCE_LOCAL_DIR} ${CMAKE_BINARY_DIR}/_deps/juce-local)
    else()
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 9.0.5
            GIT_SHALLOW ON)
        FetchContent_MakeAvailable(JUCE)
    endif()
endif()

# Myshkin Labs look: font, artwork, colours, LookAndFeel (shared/branding)
if(NOT TARGET MyshkinBrand)
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../shared/branding ${CMAKE_BINARY_DIR}/_shared/branding)
endif()
