# Shared setup for every Myshkin Labs product: JUCE, Ableton Link and the branding.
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

# Ableton Link (only GuitaRack uses it). To use a local copy: -DLINK_LOCAL_DIR=C:/path/to/link
macro(myshkin_use_ableton_link)
    if(NOT TARGET Ableton::Link)
        if(LINK_LOCAL_DIR)
            set(link_SOURCE_DIR ${LINK_LOCAL_DIR})
        else()
            FetchContent_Declare(link
                GIT_REPOSITORY https://github.com/Ableton/link.git
                GIT_TAG Link-4.1.1
                GIT_SHALLOW ON
                GIT_SUBMODULES modules/asio-standalone
                SOURCE_SUBDIR do-not-add)          # only fetch; configured below
            FetchContent_MakeAvailable(link)
        endif()
        include(${link_SOURCE_DIR}/AbletonLinkConfig.cmake)
    endif()
endmacro()

# Myshkin Labs look: font, artwork, colours, LookAndFeel (shared/branding)
if(NOT TARGET MyshkinBrand)
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../shared/branding ${CMAKE_BINARY_DIR}/_shared/branding)
endif()
