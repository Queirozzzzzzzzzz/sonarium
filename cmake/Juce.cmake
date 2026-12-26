# Fetches the pinned JUCE release once into .deps/ and wraps the modules we use in one static
# library, so that they compile a single time for the app, the CLI and the tests.
set(SONARIUM_JUCE_TAG 9.0.7)
set(SONARIUM_JUCE_COMMIT ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a)
set(SONARIUM_JUCE_DIR "${CMAKE_SOURCE_DIR}/.deps/juce-src" CACHE PATH "JUCE source folder")

if(NOT EXISTS "${SONARIUM_JUCE_DIR}/CMakeLists.txt")
    find_package(Git REQUIRED)
    message(STATUS "Downloading JUCE ${SONARIUM_JUCE_TAG}")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -c advice.detachedHead=false clone --depth 1
                --branch ${SONARIUM_JUCE_TAG} https://github.com/juce-framework/JUCE.git "${SONARIUM_JUCE_DIR}"
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${SONARIUM_JUCE_DIR}" rev-parse HEAD
        OUTPUT_VARIABLE juce_head OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    if(NOT juce_head STREQUAL SONARIUM_JUCE_COMMIT)
        message(FATAL_ERROR "JUCE tag ${SONARIUM_JUCE_TAG} is ${juce_head}, expected ${SONARIUM_JUCE_COMMIT}")
    endif()
endif()

# Opening a WASAPI device asks the driver about every format for up to 64 channels at every sample
# rate. Some drivers need 7 seconds for that. Sonarium plays stereo, so 8 channels at the device's
# own rate are plenty, and a shared device has the channels that Windows mixes for it anyway.
set(wasapi "${SONARIUM_JUCE_DIR}/modules/juce_audio_devices/native/juce_WASAPI_windows.cpp")
file(READ "${wasapi}" wasapi_source)
string(REPLACE "static_cast<int> (AudioChannelSet::maxChannelsOfNamedLayout);\n        const auto fallbackNumChannels" "8; // Sonarium\n        const auto fallbackNumChannels" wasapi_patched "${wasapi_source}")
string(REPLACE "            for (auto rate : rates)\n                for (auto const& sampleFormat: formatsToTry)" "            for (auto rate : { defaultSampleRate }) // Sonarium\n                for (auto const& sampleFormat: formatsToTry)" wasapi_patched "${wasapi_patched}")
if(NOT wasapi_patched MATCHES "return fallbackNumChannels; // Sonarium")
    string(REPLACE "const auto fallbackNumChannels = defaultNumChannels;" "const auto fallbackNumChannels = defaultNumChannels;\n        if (! isExclusiveMode (deviceMode)) return fallbackNumChannels; // Sonarium" wasapi_patched "${wasapi_patched}")
endif()
if(NOT wasapi_patched STREQUAL wasapi_source)
    file(WRITE "${wasapi}" "${wasapi_patched}")
elseif(NOT wasapi_source MATCHES "// Sonarium")
    message(WARNING "The WASAPI patch no longer applies to this JUCE version")
endif()

# With this option Direct2D hands the outline of every shape to the Windows thread pool. For the small
# redraws of meters and playheads, waking a dozen threads cost 1.6 processor cores and saved nothing.
set(directx "${SONARIUM_JUCE_DIR}/modules/juce_graphics/native/juce_DirectX_windows.cpp")
file(READ "${directx}" directx_source)
string(REPLACE "D2D1_DEVICE_CONTEXT_OPTIONS_ENABLE_MULTITHREADED_OPTIMIZATIONS" "D2D1_DEVICE_CONTEXT_OPTIONS_NONE /* Sonarium */" directx_patched "${directx_source}")
if(NOT directx_patched STREQUAL directx_source)
    file(WRITE "${directx}" "${directx_patched}")
elseif(NOT directx_source MATCHES "/\\* Sonarium \\*/")
    message(WARNING "The Direct2D patch no longer applies to this JUCE version")
endif()

add_subdirectory("${SONARIUM_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)

add_library(sonarium_juce STATIC)
target_link_libraries(sonarium_juce
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_cryptography
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags)
target_compile_definitions(sonarium_juce
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_ASIO=1
        JUCE_PLUGINHOST_VST3=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_MODAL_LOOPS_PERMITTED=0
        JUCE_STANDALONE_APPLICATION=1
        JUCE_REPORT_APP_USAGE=0
        _CRT_SECURE_NO_WARNINGS
        NOMINMAX
    INTERFACE
        $<TARGET_PROPERTY:sonarium_juce,COMPILE_DEFINITIONS>)
target_include_directories(sonarium_juce INTERFACE $<TARGET_PROPERTY:sonarium_juce,INCLUDE_DIRECTORIES>)
set_target_properties(sonarium_juce PROPERTIES POSITION_INDEPENDENT_CODE ON)
