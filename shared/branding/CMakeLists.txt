# Artwork and font from myshkinlabs.dev, plus the shared LookAndFeel.
# A product links MyshkinBrand and puts a Source/ProductName.h on its include path.
juce_add_binary_data(MyshkinBrandAssets SOURCES
    Resources/Myshkin2-Regular.ttf
    Resources/cat.png
    Resources/star1.png
    Resources/star2.png
    Resources/star3.png
    Resources/house.png
    Resources/cloud1.png
    Resources/cloud2.png
    Resources/cloud3.png
    Resources/border.png)
set_target_properties(MyshkinBrandAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(MyshkinBrand INTERFACE)
target_sources(MyshkinBrand INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/Brand.cpp)
target_include_directories(MyshkinBrand INTERFACE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../tempolink)
target_link_libraries(MyshkinBrand INTERFACE MyshkinBrandAssets)
