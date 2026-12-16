cmake_minimum_required(VERSION 3.19)
project(fooyin_discogs VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(BUILD_TESTING "Build unit tests" ON)

find_package(Fooyin REQUIRED)
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Widgets Network)

# Discogs logic with no fooyin dependency, so it can be unit tested on its own.
add_library(discogs_core STATIC
    src/core/models.cpp
    src/core/formatter.cpp
    src/core/fields.cpp
    src/core/matcher.cpp
    src/core/mapping.cpp
)
set_target_properties(discogs_core PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
target_include_directories(discogs_core PUBLIC src)
target_link_libraries(discogs_core PUBLIC Qt6::Core)

create_fooyin_plugin(discogs
    JSON_IN discogs.json.in
    DEPENDS Fooyin::Core Fooyin::Gui Fooyin::Utils Qt6::Widgets Qt6::Network discogs_core
    SOURCES
        src/discogsplugin.cpp
        src/discogsplugin.h
        src/client.cpp
        src/client.h
        src/settings.cpp
        src/settings.h
        src/settingsdialog.cpp
        src/settingsdialog.h
        src/taggerdialog.cpp
        src/taggerdialog.h
        src/trackadapter.cpp
        src/trackadapter.h
)
target_include_directories(discogs PRIVATE src)

# cmake --build build --target package_plugin  ->  installable .fyplugin archive
create_fooyin_plugin_bundle(discogs NAME fooyin-discogs FILES README.md COPYING)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    add_executable(discogs_tests tests/tst_core.cpp)
    target_link_libraries(discogs_tests PRIVATE discogs_core Qt6::Test)
    add_test(NAME core COMMAND discogs_tests)
endif()
