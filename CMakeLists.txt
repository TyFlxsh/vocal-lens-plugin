cmake_minimum_required(VERSION 3.22)
project(VocalLens VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")      # Microsoft's runtime inside the plug-in: not every computer has it installed

set(JUCE_DIR "" CACHE PATH "Folder of a JUCE 9.0.7 checkout")
if(NOT EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Set JUCE_DIR to a JUCE 9.0.7 checkout: -DJUCE_DIR=<folder>")
endif()
add_subdirectory("${JUCE_DIR}" juce EXCLUDE_FROM_ALL)

juce_add_plugin(VocalLens
    COMPANY_NAME "VocalLens"
    BUNDLE_ID com.vocallens.plugin
    PLUGIN_MANUFACTURER_CODE Vcln      # these two identify the plug-in inside saved projects: never change them
    PLUGIN_CODE Vln1
    FORMATS VST3
    PRODUCT_NAME "VocalLens"
    VST3_CATEGORIES Fx Analyzer
    COPY_PLUGIN_AFTER_BUILD FALSE)

option(VL_WITH_WINDOW "Leave the window out while only the engine is being built" ON)
file(GLOB VL_SOURCES CONFIGURE_DEPENDS src/*.cpp src/engine/*.cpp)
file(GLOB VL_WINDOW CONFIGURE_DEPENDS src/ui/*.cpp)      # needs only Coach.h, Studio.h and what Chain.cpp says about them, so the window can be built and drawn without the engine
file(GLOB VL_FONTS CONFIGURE_DEPENDS assets/fonts/*.ttf)
if(VL_FONTS)
    juce_add_binary_data(VocalLensAssets SOURCES ${VL_FONTS})
    target_link_libraries(VocalLens PRIVATE VocalLensAssets)
endif()

target_sources(VocalLens PRIVATE ${VL_SOURCES})
if(VL_WITH_WINDOW AND VL_WINDOW)
    target_sources(VocalLens PRIVATE ${VL_WINDOW})
    target_compile_definitions(VocalLens PUBLIC VL_WITH_WINDOW=1)
endif()
target_include_directories(VocalLens PUBLIC src)
target_compile_definitions(VocalLens PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_PLUGINHOST_VST3=1
    JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0)
target_link_libraries(VocalLens
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Opens other plug-ins to see what they are, in a process of its own. Lies inside the plug-in's folder.
juce_add_console_app(VocalLensScan PRODUCT_NAME VocalLensScan)
target_sources(VocalLensScan PRIVATE tools/Scan.cpp)
target_compile_definitions(VocalLensScan PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(VocalLensScan PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
add_dependencies(VocalLens_VST3 VocalLensScan)
add_custom_command(TARGET VocalLens_VST3 POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "$<TARGET_FILE:VocalLensScan>" "$<TARGET_FILE_DIR:VocalLens_VST3>/../Resources/VocalLensScan.exe")

# Console programs: EngineTests checks the sound, Snapshots draws the window to pictures.
enable_testing()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/EngineTests.cpp")
    juce_add_console_app(EngineTests PRODUCT_NAME EngineTests)
    target_sources(EngineTests PRIVATE tests/EngineTests.cpp)
    target_compile_definitions(EngineTests PRIVATE VL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(EngineTests PRIVATE VocalLens juce::juce_audio_utils juce::juce_dsp)
    add_test(NAME engine COMMAND EngineTests)
endif()
juce_add_console_app(ChainTests PRODUCT_NAME ChainTests)
target_sources(ChainTests PRIVATE tests/ChainTests.cpp src/engine/Chain.cpp)
target_include_directories(ChainTests PRIVATE src)
target_compile_definitions(ChainTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ChainTests PRIVATE juce::juce_dsp juce::juce_recommended_config_flags)
add_test(NAME chain COMMAND ChainTests)
# By hand: learns plug-ins that are installed on this computer.
juce_add_console_app(RealPlugins PRODUCT_NAME RealPlugins)
target_sources(RealPlugins PRIVATE tests/RealPlugins.cpp)
target_compile_definitions(RealPlugins PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(RealPlugins PRIVATE VocalLens juce::juce_audio_utils juce::juce_dsp)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/Snapshots.cpp")
    juce_add_console_app(Snapshots PRODUCT_NAME Snapshots)
    target_sources(Snapshots PRIVATE tests/Snapshots.cpp src/engine/Chain.cpp ${VL_WINDOW})
    target_include_directories(Snapshots PRIVATE src)
    target_compile_definitions(Snapshots PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(Snapshots PRIVATE juce::juce_gui_basics juce::juce_dsp juce::juce_recommended_config_flags)
    if(VL_FONTS)
        target_link_libraries(Snapshots PRIVATE VocalLensAssets)
    endif()
endif()
