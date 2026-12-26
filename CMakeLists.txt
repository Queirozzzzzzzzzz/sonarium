cmake_minimum_required(VERSION 3.22)
project(Sonarium VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(SONARIUM_ASAN "Build with AddressSanitizer" OFF)
if(SONARIUM_ASAN)
    add_compile_options(/fsanitize=address /Zi)
    add_link_options(/INCREMENTAL:NO /DEBUG /STACK:16777216) # variables do not share stack space here
endif()
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/Zc:__cplusplus;/MP>")

include(cmake/Juce.cmake)

# Factory sounds and artwork are compiled into the executables.
file(GLOB_RECURSE SONARIUM_ASSETS CONFIGURE_DEPENDS assets/factory/*.wav assets/factory/*.json assets/art/*.svg assets/demo/*.json assets/templates/*.json assets/presets/*.json assets/vocals/*.json assets/vocals/*.z docs/GUIDE.md)
juce_add_binary_data(sonarium_assets NAMESPACE assets HEADER_NAME SonariumAssets.h SOURCES ${SONARIUM_ASSETS})

# Everything that does not draw: model, commands, persistence, audio engine.
file(GLOB_RECURSE SONARIUM_CORE_SOURCES CONFIGURE_DEPENDS
    src/shared/*.cpp src/core/*.cpp src/commands/*.cpp src/project/*.cpp
    src/audio/*.cpp src/midi/*.cpp src/ai/*.cpp src/app/*.cpp src/vocals/*.cpp)
add_library(sonarium_core STATIC ${SONARIUM_CORE_SOURCES})
target_include_directories(sonarium_core PUBLIC src)
target_compile_options(sonarium_core PRIVATE /W4)
target_compile_definitions(sonarium_core PUBLIC SONARIUM_VERSION="${PROJECT_VERSION}")
target_link_libraries(sonarium_core PUBLIC sonarium_juce PRIVATE sonarium_assets)

# The interface, as a library so that tests can drive it without a window.
file(GLOB_RECURSE SONARIUM_UI_SOURCES CONFIGURE_DEPENDS src/modules/*.cpp src/ui/*.cpp)
add_library(sonarium_ui STATIC ${SONARIUM_UI_SOURCES})
target_compile_options(sonarium_ui PRIVATE /W4)
target_link_libraries(sonarium_ui PUBLIC sonarium_core)

if(EXISTS "${CMAKE_SOURCE_DIR}/assets/icon.png")
    set(SONARIUM_ICON ICON_BIG "${CMAKE_SOURCE_DIR}/assets/icon.png")
endif()
juce_add_gui_app(Sonarium
    PRODUCT_NAME "Sonarium"
    COMPANY_NAME "Sonarium"
    BUNDLE_ID "app.sonarium.desktop"
    VERSION ${PROJECT_VERSION}
    ${SONARIUM_ICON})
target_sources(Sonarium PRIVATE src/Main.cpp)
target_compile_options(Sonarium PRIVATE /W4)
target_link_libraries(Sonarium PRIVATE sonarium_ui)

juce_add_console_app(SonariumCli PRODUCT_NAME "SonariumCli" VERSION ${PROJECT_VERSION})
target_sources(SonariumCli PRIVATE src/cli/Main.cpp)
target_link_libraries(SonariumCli PRIVATE sonarium_core)

enable_testing()

# Two small VST3 plugins for the hosting tests. Off by default: they compile JUCE a second time.
option(SONARIUM_TEST_PLUGINS "Build the VST3 plugins used by the plugin tests" OFF)
if(SONARIUM_TEST_PLUGINS)
    foreach(kind Synth Gain)
        string(COMPARE EQUAL ${kind} Synth is_synth)
        juce_add_plugin(Test${kind} PRODUCT_NAME "Sonarium Test ${kind}" COMPANY_NAME "Sonarium" BUNDLE_ID "app.sonarium.test${kind}"
            PLUGIN_MANUFACTURER_CODE Snrm PLUGIN_CODE T${is_synth}st FORMATS VST3 IS_SYNTH ${is_synth} NEEDS_MIDI_INPUT ${is_synth}
            VST3_AUTO_MANIFEST FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
        target_sources(Test${kind} PRIVATE tests/plugin/TestPlugin.cpp)
        target_compile_definitions(Test${kind} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
        target_link_libraries(Test${kind} PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
    endforeach()
endif()

file(GLOB SONARIUM_TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
juce_add_console_app(SonariumTests PRODUCT_NAME "SonariumTests")
target_sources(SonariumTests PRIVATE ${SONARIUM_TEST_SOURCES})
target_link_libraries(SonariumTests PRIVATE sonarium_ui)
target_link_options(SonariumTests PRIVATE /STACK:16777216) # tests keep many whole sessions as local variables
# One entry per category, so that ctest can run them in parallel.
foreach(category Commands Project Midi Engine Devices Render Realtime Session Plugins Fuzz Ui Vocals)
    add_test(NAME ${category} COMMAND SonariumTests ${category})
    set_tests_properties(${category} PROPERTIES ENVIRONMENT "SONARIUM_DATA=${CMAKE_BINARY_DIR}/test-data/${category}")
endforeach()
