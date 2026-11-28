cmake_minimum_required(VERSION 3.22)
project(OverdubStudio VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "")

add_subdirectory(JUCE)

set(OVERDUB_ICON "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png")
    set(OVERDUB_ICON ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png")
endif()

juce_add_gui_app(Overdub
    ${OVERDUB_ICON}
    VERSION 0.2.0
    DOCUMENT_EXTENSIONS overdub
    PRODUCT_NAME "Overdub Studio"
    BUNDLE_ID "com.overdubstudio.app"
    COMPANY_NAME "Overdub Studio"
    BUNDLE_COPYRIGHT "Copyright (c) Overdub Studio. Third-party software: see Acknowledgements."
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Overdub Studio records audio from your inputs."
    HARDENED_RUNTIME_ENABLED TRUE
    # what the hardened runtime must still allow: recording, and hosting third-party Audio Unit / VST3 plug-ins (unsigned code, other developers' signatures)
    HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input com.apple.security.cs.disable-library-validation com.apple.security.cs.allow-unsigned-executable-memory com.apple.security.cs.allow-jit)

target_sources(Overdub PRIVATE src/Main.cpp)
if(APPLE)
    target_sources(Overdub PRIVATE src/MacWindow.mm src/StemModel.mm src/NativeMenu.mm)
    target_link_libraries(Overdub PRIVATE "-framework CoreML" "-framework PDFKit" "-framework AVFoundation" "-framework CoreMedia" sqlite3)
    # the SwiftUI parts of the interface (src/swiftui): built with swiftc into a static library and hosted inside the JUCE window
    execute_process(COMMAND xcrun --show-sdk-path OUTPUT_VARIABLE OVERDUB_SDK OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND xcrun --find swiftc OUTPUT_VARIABLE OVERDUB_SWIFTC OUTPUT_STRIP_TRAILING_WHITESPACE)
    get_filename_component(OVERDUB_SWIFT_BIN "${OVERDUB_SWIFTC}" DIRECTORY)
    set(OVERDUB_SWIFT_ARCH "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    if(CMAKE_OSX_ARCHITECTURES)
        list(GET CMAKE_OSX_ARCHITECTURES 0 OVERDUB_SWIFT_ARCH)
    endif()
    set(OVERDUB_SWIFT_OS "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if(NOT OVERDUB_SWIFT_OS)
        set(OVERDUB_SWIFT_OS 12.0)
    endif()
    set(OVERDUB_SWIFT_DIR "${CMAKE_BINARY_DIR}/swiftui")
    file(GLOB OVERDUB_SWIFT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/swiftui/*.swift")
    add_custom_command(OUTPUT "${OVERDUB_SWIFT_DIR}/libOverdubUI.a" "${OVERDUB_SWIFT_DIR}/OverdubUI-Swift.h"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${OVERDUB_SWIFT_DIR}"
        COMMAND "${OVERDUB_SWIFTC}" -emit-library -static -parse-as-library -module-name OverdubUI -O
                -target ${OVERDUB_SWIFT_ARCH}-apple-macos${OVERDUB_SWIFT_OS} -sdk "${OVERDUB_SDK}"
                -emit-objc-header -emit-objc-header-path "${OVERDUB_SWIFT_DIR}/OverdubUI-Swift.h"
                -o "${OVERDUB_SWIFT_DIR}/libOverdubUI.a" ${OVERDUB_SWIFT_SOURCES}
        DEPENDS ${OVERDUB_SWIFT_SOURCES} VERBATIM)
    add_custom_target(OverdubUI DEPENDS "${OVERDUB_SWIFT_DIR}/libOverdubUI.a")
    add_dependencies(Overdub OverdubUI)
    target_include_directories(Overdub PRIVATE "${OVERDUB_SWIFT_DIR}")
    target_link_libraries(Overdub PRIVATE "${OVERDUB_SWIFT_DIR}/libOverdubUI.a" "-framework SwiftUI"
        "-L${OVERDUB_SDK}/usr/lib/swift" "-L${OVERDUB_SWIFT_BIN}/../lib/swift/macosx" "-Wl,-rpath,/usr/lib/swift")
    add_custom_command(TARGET Overdub POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" "$<TARGET_BUNDLE_DIR:Overdub>/Contents/Resources/THIRD_PARTY_NOTICES.md")
    # the compiled Demucs model (see models/): copied into the app bundle's Resources
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/models/htdemucs.mlmodelc)
        add_custom_command(TARGET Overdub POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/models/htdemucs.mlmodelc
                    "$<TARGET_BUNDLE_DIR:Overdub>/Contents/Resources/htdemucs.mlmodelc")
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/models/basicpitch.mlmodelc)
        add_custom_command(TARGET Overdub POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/models/basicpitch.mlmodelc
                    "$<TARGET_BUNDLE_DIR:Overdub>/Contents/Resources/basicpitch.mlmodelc")
    endif()
endif()

target_include_directories(Overdub PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/signalsmith-stretch
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/linear/include)

target_compile_definitions(Overdub PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_AU=$<IF:$<PLATFORM_ID:Darwin>,1,0>
    JUCE_PLUGINHOST_VST3=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Overdub,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Overdub,JUCE_VERSION>")

target_link_libraries(Overdub PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_gui_extra
    juce::juce_dsp
    juce::juce_video
    juce::juce_recommended_config_flags)
