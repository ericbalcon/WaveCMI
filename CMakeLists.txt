cmake_minimum_required(VERSION 3.22)

# Must be set before project(): Eric's Intel Mac runs Catalina 10.15 — never raise above 10.13.
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version" FORCE)
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()

project(WaveCMI VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/utf-8)
endif()

option(WAVECMI_TESTS_ONLY "Build only the engine test (no JUCE)" OFF)

add_executable(EngineTest tests/EngineTest.cpp)
target_include_directories(EngineTest PRIVATE Source)
if(WAVECMI_TESTS_ONLY)
  return()
endif()

if(DEFINED JUCE_SOURCE_DIR AND EXISTS "${JUCE_SOURCE_DIR}/CMakeLists.txt")
  add_subdirectory(${JUCE_SOURCE_DIR} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(WaveCMI
  COMPANY_NAME "TripperMusic"
  COMPANY_WEBSITE "https://erictrippermusic.com"
  BUNDLE_ID com.trippermusic.wavecmi
  PLUGIN_MANUFACTURER_CODE Trpm
  PLUGIN_CODE Wcmi
  FORMATS AU VST3 Standalone
  PRODUCT_NAME "WaveCMI"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  VST3_CATEGORIES Instrument Synth Sampler
  NEEDS_WEB_BROWSER TRUE
  NEEDS_WEBVIEW2 TRUE
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "WaveCMI can sample from your audio input (Page 8).")

juce_add_binary_data(WaveCMIData SOURCES ui/index.html resources/defaults.json resources/reg0.raw resources/reg1.raw resources/reg2.raw resources/reg3.raw resources/reg4.raw resources/reg5.raw resources/reg6.raw resources/reg7.raw)

target_sources(WaveCMI PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(WaveCMI PRIVATE Source)
target_compile_definitions(WaveCMI PUBLIC
  JUCE_WEB_BROWSER=1
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0
  JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
target_link_libraries(WaveCMI PRIVATE WaveCMIData
  juce::juce_audio_utils juce::juce_audio_formats juce::juce_gui_extra
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

option(WAVECMI_HOST_TEST "Build the VST3 host test" OFF)
if(WAVECMI_HOST_TEST)
  juce_add_console_app(HostTest PRODUCT_NAME "HostTest")
  target_sources(HostTest PRIVATE tests/HostTest.cpp)
  target_compile_definitions(HostTest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(HostTest PRIVATE juce::juce_audio_processors juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
