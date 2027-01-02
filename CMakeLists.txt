cmake_minimum_required(VERSION 3.25)

# This tells cmake we have goodies in the /cmake folder
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake" "${CMAKE_CURRENT_SOURCE_DIR}/cmake_project")

# Reconfigure all formats when the shared release version changes.
configure_file(VERSION VERSION COPYONLY)
file(READ "${CMAKE_CURRENT_BINARY_DIR}/VERSION" CURRENT_VERSION)
string(REGEX REPLACE "\n+$" "" CURRENT_VERSION "${CURRENT_VERSION}")
if (NOT CURRENT_VERSION MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$")
    message(FATAL_ERROR "VERSION must contain a single major.minor.patch version, got: ${CURRENT_VERSION}")
endif()
string(REGEX MATCH "^[0-9]+" MAJOR_VERSION "${CURRENT_VERSION}")
message(STATUS "Version: ${CURRENT_VERSION}")

# Modern concise way to add dependencies to your project
include (CPM)

# The shared Pamplejuce helper forces a macOS deployment target, which is not
# valid when cross-compiling for iOS. Configure the iOS minimum separately.
if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    if (NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum supported iOS version")
    endif()

    set(CMAKE_XCODE_GENERATE_SCHEME OFF)
else()
    # Configures universal binaries and decides which version of macOS to support
    include(PamplejuceMacOS)
    if (KSH_MACOS_TESTFLIGHT)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version for TestFlight" FORCE)
    endif()
endif()

# Couple tweaks that IMO should be JUCE defaults
include(JUCEDefaults)

set(PROJECT_NAME "KSH")
set(PRODUCT_NAME "KSH")
set(COMPANY_NAME "ofsound")
set(BUNDLE_ID "com.ofsound.ksh")

# iOS ships a containing app with an embedded AUv3 extension. Desktop-only
# formats remain enabled for the normal macOS build.
if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(FORMATS Standalone AUv3)
    set(KSH_COPY_PLUGIN_AFTER_BUILD FALSE)
    set(KSH_BACKGROUND_AUDIO_ENABLED TRUE)
    option(KSH_IOS_ICLOUD_ENABLED "Enable the shared iCloud project library (requires a paid Apple Developer team)" OFF)
    if (NOT DEFINED KSH_IOS_APP_GROUP_ENABLED)
        set(KSH_IOS_APP_GROUP_ENABLED ${KSH_IOS_ICLOUD_ENABLED})
    endif()
    option(KSH_IOS_IPHONE_ONLY "Build the iPhone release without iPad support" OFF)
    if (KSH_IOS_IPHONE_ONLY)
        set(KSH_TARGETED_DEVICE_FAMILY "1")
    else()
        set(KSH_TARGETED_DEVICE_FAMILY "1,2")
    endif()
else()
    option(KSH_COPY_PLUGIN_AFTER_BUILD "Install desktop plugins after building" ON)
    option(KSH_MACOS_TESTFLIGHT "Build a sandboxed Mac standalone for TestFlight" OFF)
    if (KSH_MACOS_TESTFLIGHT)
        set(FORMATS Standalone AUv3)
        set(KSH_COPY_PLUGIN_AFTER_BUILD FALSE)
        set(KSH_MACOS_APP_OPTIONS
            COMPANY_COPYRIGHT "Copyright ofsound"
            PLIST_TO_MERGE [=[<plist version="1.0"><dict>
                <key>LSApplicationCategoryType</key><string>public.app-category.music</string>
            </dict></plist>]=]
            APP_SANDBOX_ENABLED TRUE
            APP_SANDBOX_OPTIONS
                com.apple.security.files.user-selected.read-write
                com.apple.security.files.bookmarks.app-scope
                com.apple.security.network.client
                com.apple.security.network.server)
    else()
        set(FORMATS Standalone AU VST3 AUv3)
    endif()
    set(KSH_BACKGROUND_AUDIO_ENABLED FALSE)
    set(KSH_TARGETED_DEVICE_FAMILY "1,2")
endif()

# Force JUCE to work with sccache
# instruct MSVC to embed debug info (/Z7) instead of emitting a .pdb
set(CMAKE_POLICY_DEFAULT_CMP0141        NEW      CACHE STRING "" FORCE)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT Embedded CACHE STRING "" FORCE)

# For simplicity, the name of the CMake project is also the name of the target
project(${PROJECT_NAME} VERSION ${CURRENT_VERSION})

# JUCE packs Audio Unit versions into a signed integer with one byte each for minor and patch.
if (PROJECT_VERSION_MAJOR GREATER 32767 OR PROJECT_VERSION_MINOR GREATER 255 OR PROJECT_VERSION_PATCH GREATER 255)
    message(FATAL_ERROR "VERSION cannot be represented as an Audio Unit version: ${PROJECT_VERSION}")
endif()

# Log build environment info (after project() so compiler info is available)
include(PamplejuceLog)

# JUCE is setup as a submodule in the /JUCE folder
# Locally, you must run `git submodule update --init --recursive` once
# and later `git submodule update --remote --merge` to keep it up to date
# On GitHub Actions, this is done as a part of actions/checkout.
if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    # JUCE forwards this value to juceaide, which runs on the build Mac.
    set(ksh_ios_deployment_target "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "")
    add_subdirectory(JUCE)
    if (ksh_ios_deployment_target STREQUAL "$CACHE{CMAKE_OSX_DEPLOYMENT_TARGET}")
        unset(CMAKE_OSX_DEPLOYMENT_TARGET)
    else()
        set(CMAKE_OSX_DEPLOYMENT_TARGET "${ksh_ios_deployment_target}")
    endif()
    unset(ksh_ios_deployment_target)
else()
    add_subdirectory(JUCE)
endif()

# Only the regular desktop build uses the CLAP wrapper.
if (NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT KSH_MACOS_TESTFLIGHT)
    add_subdirectory(modules/clap-juce-extensions EXCLUDE_FROM_ALL)
endif()

# Cached UI blurs and selection glows.
add_subdirectory(modules/melatonin_blur EXCLUDE_FROM_ALL)

# See `docs/CMake API.md` in the JUCE repo for all config options
set(KSH_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon.png")
if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    # iOS applies its own mask. The desktop icon has transparent outer padding
    # that JUCE would flatten onto white when generating the iOS asset catalog.
    set(KSH_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon-ios.png")
endif()

set(KSH_IOS_PROJECT_OPTIONS)

if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    if (NOT KSH_IOS_IPHONE_ONLY)
        # Ask iPadOS to use its full-screen compatibility mode for the standalone app.
        list(APPEND KSH_IOS_PROJECT_OPTIONS REQUIRES_FULL_SCREEN TRUE)
    endif()
    configure_file("${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios-projects.plist.in" "${CMAKE_CURRENT_BINARY_DIR}/ios-projects.plist" COPYONLY)
    file(READ "${CMAKE_CURRENT_BINARY_DIR}/ios-projects.plist" KSH_IOS_PROJECT_PLIST)
    list(APPEND KSH_IOS_PROJECT_OPTIONS PLIST_TO_MERGE "${KSH_IOS_PROJECT_PLIST}")
    list(APPEND KSH_IOS_PROJECT_OPTIONS ICLOUD_PERMISSIONS_ENABLED ${KSH_IOS_ICLOUD_ENABLED})
elseif (CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND KSH_MACOS_APP_OPTIONS DOCUMENT_EXTENSIONS kshproject)
endif()

set(KSH_APPLE_BUILD_NUMBER "" CACHE STRING "Integer build number for App Store Connect archives")
set(KSH_BUNDLE_BUILD_VERSION "${PROJECT_VERSION}")
if (NOT KSH_APPLE_BUILD_NUMBER STREQUAL "")
    if (NOT (CMAKE_SYSTEM_NAME STREQUAL "iOS" OR KSH_MACOS_TESTFLIGHT)
        OR NOT KSH_APPLE_BUILD_NUMBER MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "KSH_APPLE_BUILD_NUMBER must be a positive integer for an iOS or macOS TestFlight build")
    endif()
    set(KSH_BUNDLE_BUILD_VERSION "${KSH_APPLE_BUILD_NUMBER}")
endif()

set(ksh_plugin_options
    VERSION "${PROJECT_VERSION}"
    BUILD_VERSION "${KSH_BUNDLE_BUILD_VERSION}"
    ${KSH_IOS_PROJECT_OPTIONS}
    ${KSH_MACOS_APP_OPTIONS}
    # Icons for the standalone app
    ICON_BIG "${KSH_APP_ICON}"

    COMPANY_NAME "${COMPANY_NAME}"

    # On macOS, plugins are copied to /Users/yourname/Library/Audio/Plug-Ins/.
    COPY_PLUGIN_AFTER_BUILD ${KSH_COPY_PLUGIN_AFTER_BUILD}

    # The standalone app publishes a virtual MIDI output on iOS. JUCE requires
    # the audio background mode for that endpoint to be created successfully.
    BACKGROUND_AUDIO_ENABLED ${KSH_BACKGROUND_AUDIO_ENABLED}
    TARGETED_DEVICE_FAMILY ${KSH_TARGETED_DEVICE_FAMILY}
    IPHONE_SCREEN_ORIENTATIONS
        UIInterfaceOrientationPortrait
        UIInterfaceOrientationLandscapeLeft
        UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS
        UIInterfaceOrientationPortrait
        UIInterfaceOrientationPortraitUpsideDown
        UIInterfaceOrientationLandscapeLeft
        UIInterfaceOrientationLandscapeRight


    PLUGIN_MANUFACTURER_CODE Osnd
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE)

juce_add_plugin("${PROJECT_NAME}"
    ${ksh_plugin_options}
    BUNDLE_ID "${BUNDLE_ID}"
    PLUGIN_CODE Ksh1
    FORMATS "${FORMATS}"

    IS_SYNTH FALSE
    IS_MIDI_EFFECT TRUE
    # Live treats VST3 "Fx" + audio inputs as post-instrument audio FX; Fx|Instrument loads like Cthulhu/Scaler.
    VST3_CATEGORIES Fx Instrument

    PRODUCT_NAME "${PRODUCT_NAME}")

# Keep Ksh1 and its bundle IDs stable for existing MIDI FX sessions.
# Both extensions ship inside the one KSH app on Xcode builds.
set(ksh_extensions KSH_AUv3 KSHInstrument_AUv3)
if (APPLE)
    set(ksh_instrument_formats AUv3)
    if (NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT KSH_MACOS_TESTFLIGHT)
        list(APPEND ksh_instrument_formats AU)
    endif()
    juce_add_plugin(KSHInstrument
        ${ksh_plugin_options}
        BUNDLE_ID "${BUNDLE_ID}.instrument"
        PLUGIN_CODE Ksh2
        FORMATS ${ksh_instrument_formats}
        IS_SYNTH TRUE
        IS_MIDI_EFFECT FALSE
        AU_EXPORT_PREFIX KSH_InstrumentAU
        PRODUCT_NAME "KSH")

    # Xcode archives both static libraries in the same UninstalledProducts
    # directory. JUCE derives their default filenames from the public product name.
    set_target_properties(KSHInstrument PROPERTIES
        OUTPUT_NAME KSHInstrument_SharedCode
        XCODE_ATTRIBUTE_PRODUCT_NAME KSHInstrument_SharedCode)

    # The MIDI wrappers share a JUCE target with the standalone, VST3 and
    # CLAP. Rename only the Audio Units before CMake copies/signs the plists.
    set(ksh_midi_name "KSH MIDI")

    # Existing per-format build commands should always produce the pair.
    foreach (format AU AUv3)
        if (TARGET KSHInstrument_${format})
            set_target_properties(KSH_${format} PROPERTIES
                OUTPUT_NAME "${ksh_midi_name}" XCODE_ATTRIBUTE_PRODUCT_NAME "${ksh_midi_name}")
            get_target_property(plist KSH_${format} MACOSX_BUNDLE_INFO_PLIST)
            set(component AudioComponents.0)
            if (format STREQUAL "AUv3")
                set(component NSExtension.NSExtensionAttributes.AudioComponents.0)
            endif()
            foreach (key CFBundleName CFBundleDisplayName CFBundleExecutable ${component}.description)
                execute_process(COMMAND /usr/bin/plutil -replace "${key}" -string "${ksh_midi_name}" "${plist}"
                    COMMAND_ERROR_IS_FATAL ANY)
            endforeach()
            execute_process(COMMAND /usr/bin/plutil -replace "${component}.name" -string "${COMPANY_NAME}: ${ksh_midi_name}" "${plist}"
                COMMAND_ERROR_IS_FATAL ANY)
            add_dependencies(KSH_${format} KSHInstrument_${format})
            set_target_properties(KSHInstrument_${format} PROPERTIES FOLDER "Targets" XCODE_GENERATE_SCHEME ON)
        endif()
    endforeach()
    if (TARGET KSHInstrument_AUv3)
        # JUCE appends a suffix to the AUv2 bundle ID. App extensions may
        # have only one segment after the standalone ID, including for signing.
        set(instrument_extension_id "${BUNDLE_ID}.instrumentAUv3")
        set_property(TARGET KSHInstrument_AUv3 PROPERTY XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${instrument_extension_id}")
        get_target_property(instrument_plist KSHInstrument_AUv3 MACOSX_BUNDLE_INFO_PLIST)
        execute_process(COMMAND /usr/bin/plutil -replace CFBundleIdentifier -string "${instrument_extension_id}" "${instrument_plist}"
            COMMAND_ERROR_IS_FATAL ANY)

        add_dependencies(KSH_Standalone KSHInstrument_AUv3)
        set_property(TARGET KSH_Standalone PROPERTY XCODE_EMBED_APP_EXTENSIONS "${ksh_extensions}")
    endif()
endif()

if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(ksh_privacy_manifest "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/PrivacyInfo.xcprivacy")
elseif (KSH_MACOS_TESTFLIGHT)
    set(ksh_privacy_manifest "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/PrivacyInfo.xcprivacy")
endif()
if (ksh_privacy_manifest)
    set_source_files_properties("${ksh_privacy_manifest}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    foreach (target KSH_Standalone ${ksh_extensions})
        if (TARGET ${target})
            target_sources(${target} PRIVATE "${ksh_privacy_manifest}")
        endif()
    endforeach()
endif()

# This lets us use our code in both the JUCE targets and our Test target
# Without running into ODR violations
add_library(SharedCode INTERFACE)

if (NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT KSH_MACOS_TESTFLIGHT)
    clap_juce_extensions_plugin(TARGET "${PROJECT_NAME}"
        CLAP_ID "${BUNDLE_ID}"
        CLAP_FEATURES midi-effect)
endif()

include(IconBundleGuard)

# Enable fast math, C++20 and a few other target defaults
include(SharedCodeDefaults)


# Manually list all .h and .cpp files for the plugin
# If you are like me, you'll use globs for your sanity.
# Just ensure you employ CONFIGURE_DEPENDS so the build system picks up changes
# If you want to appease the CMake gods and avoid globs, manually add files like so:
# set(SourceFiles Source/PluginEditor.h Source/PluginProcessor.h Source/PluginEditor.cpp Source/PluginProcessor.cpp)
file(GLOB_RECURSE SourceFiles CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/source/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/source/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/source/engine/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/source/engine/*.h")
# Include these implementations in existing Xcode projects when they regenerate.
set(KSH_EXPLICIT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/source/ui/KshProjectBrowser.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/source/ui/KshStepPager.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/source/ui/KshScaleInspector.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/source/platform/KshScalePresetLibrary.cpp")
list(REMOVE_ITEM SourceFiles ${KSH_EXPLICIT_SOURCES})
target_sources(SharedCode INTERFACE ${SourceFiles} ${KSH_EXPLICIT_SOURCES})
if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    enable_language(OBJCXX)
    set(KSH_IOS_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/source/platform/KshIOSProjectLibrary.mm"
        "${CMAKE_CURRENT_SOURCE_DIR}/source/platform/KshIOSFileDrop.mm"
        "${CMAKE_CURRENT_SOURCE_DIR}/source/platform/KshIOSSafeArea.mm")
    set_source_files_properties(${KSH_IOS_SOURCES} PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_sources(SharedCode INTERFACE ${KSH_IOS_SOURCES})
    target_compile_definitions(SharedCode INTERFACE KSH_IOS_ICLOUD_ENABLED=$<BOOL:${KSH_IOS_ICLOUD_ENABLED}>
        KSH_IOS_APP_GROUP_ENABLED=$<BOOL:${KSH_IOS_APP_GROUP_ENABLED}>)
    # JUCE compiles the standalone device backend into KSH's shared library.
    # Skip the synchronous hardware rate sweep before the first window appears.
    # Keep common interface rates for saved setups. iOS negotiates the actual
    # rate on open, and AUv3 rendering continues to use the host's rate.
    target_compile_definitions(KSH PRIVATE
        JUCE_IOS_AUDIO_EXPLICIT_SAMPLERATES=8000,11025,12000,16000,22050,24000,32000,44100,48000,88200,96000,176400,192000)
    # Both device families and the AUv3 use the same container, independent of
    # the extension's bundle ID. JUCE's generated iCloud entitlements use that ID.
    if (KSH_IOS_ICLOUD_ENABLED OR KSH_IOS_APP_GROUP_ENABLED)
        set(ksh_entitlements "${CMAKE_CURRENT_BINARY_DIR}/KSH_Library.entitlements")
        if (KSH_IOS_ICLOUD_ENABLED)
            configure_file(packaging/ios-projects.entitlements "${ksh_entitlements}" COPYONLY)
        else()
            file(WRITE "${ksh_entitlements}" "<plist version=\"1.0\"><dict/></plist>")
        endif()
        if (KSH_IOS_APP_GROUP_ENABLED)
            execute_process(COMMAND /usr/libexec/PlistBuddy
                -c "Add :com.apple.security.application-groups array"
                -c "Add :com.apple.security.application-groups:0 string group.com.ofsound.ksh"
                "${ksh_entitlements}" COMMAND_ERROR_IS_FATAL ANY)
        endif()
        foreach (format KSH_Standalone ${ksh_extensions})
            if (TARGET "${format}")
                set_target_properties("${format}" PROPERTIES
                    XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${ksh_entitlements}")
            endif()
        endforeach()
    endif()
elseif (CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    enable_language(OBJCXX)
    set(KSH_MAC_PROJECT_FILES "${CMAKE_CURRENT_SOURCE_DIR}/source/platform/KshMacProjectFiles.mm")
    set_source_files_properties(${KSH_MAC_PROJECT_FILES} PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_sources(SharedCode INTERFACE ${KSH_MAC_PROJECT_FILES})
endif()


# Adds a BinaryData target for embedding assets into the binary
include(KshAssets)


# The desktop helper assigns plugin schemes to the macOS AudioPluginHost. On
# iOS, generate the app and extension schemes without that executable.
if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
    foreach (target KSH_Standalone ${ksh_extensions})
        if (TARGET "${target}")
            set_target_properties("${target}" PROPERTIES
                FOLDER "Targets"
                XCODE_GENERATE_SCHEME ON)
        endif()
    endforeach()
else()
    include(XcodePrettify)
endif()

# This is where you can set preprocessor definitions for JUCE and your plugin
target_compile_definitions(SharedCode
    INTERFACE

    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0

    # Uncomment if you are paying for a an Indie/Pro license or releasing under GPLv3
    # JUCE_DISPLAY_SPLASH_SCREEN=0

    # lets the app known if we're Debug or Release
    CMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
    VERSION="${PROJECT_VERSION}"
    KSH_BUILD_NUMBER="${KSH_APPLE_BUILD_NUMBER}"

    # JucePlugin_Name is for some reason doesn't use the nicer PRODUCT_NAME
    PRODUCT_NAME_WITHOUT_VERSION="KSH"
)


# Link to any other modules you added (with juce_add_module) here!
# Usually JUCE modules must have PRIVATE visibility
# See https://github.com/juce-framework/JUCE/blob/master/docs/CMake%20API.md#juce_add_module
# However, with Pamplejuce, you'll link modules to SharedCode with INTERFACE visibility
# This allows the JUCE plugin targets and the Tests target to link against it
# Shared engine dependencies
CPMAddPackage("gh:nlohmann/json@3.11.3")

# Lock-free SPSC queue for realtime-safe audio -> message thread handoff
CPMAddPackage(NAME readerwriterqueue
    GITHUB_REPOSITORY cameron314/readerwriterqueue
    VERSION 1.0.6
    OPTIONS "CMAKE_POLICY_VERSION_MINIMUM 3.10")

target_link_libraries(SharedCode
    INTERFACE
    Assets
    melatonin_blur
    nlohmann_json::nlohmann_json
    readerwriterqueue
    juce_audio_utils
    juce_audio_processors
    juce_dsp
    juce_gui_basics
    juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# Link the JUCE plugin targets our SharedCode target
target_link_libraries("${PROJECT_NAME}" PRIVATE SharedCode)
if (TARGET KSHInstrument)
    target_link_libraries(KSHInstrument PRIVATE SharedCode)
endif()

include(KshStandaloneLink)
if (APPLE AND KSH_ABLETON_LINK_SOURCE_DIR AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    enable_language(OBJCXX)
endif()

if (TARGET "${PROJECT_NAME}_Standalone")
    ksh_configure_standalone_link("${PROJECT_NAME}_Standalone")
    # Publish the same Documents directory in Finder and Files. Only the
    # containing app advertises the library, even when both AUv3s access it.
    if (CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR (CMAKE_SYSTEM_NAME STREQUAL "iOS" AND KSH_IOS_ICLOUD_ENABLED))
        get_target_property(ksh_standalone_plist "${PROJECT_NAME}_Standalone" MACOSX_BUNDLE_INFO_PLIST)
        set(ksh_cloud_plist "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icloud-library.plist")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ksh_cloud_plist}")
        execute_process(COMMAND /usr/libexec/PlistBuddy -c "Merge '${ksh_cloud_plist}'" "${ksh_standalone_plist}"
                        COMMAND_ERROR_IS_FATAL ANY)
    endif()
    # Record the reviewed export compliance answer for standard App Store builds.
    if ((CMAKE_SYSTEM_NAME STREQUAL "iOS")
        OR (CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND KSH_MACOS_TESTFLIGHT AND NOT KSH_ABLETON_LINK_SOURCE_DIR))
        get_target_property(ksh_standalone_plist "${PROJECT_NAME}_Standalone" MACOSX_BUNDLE_INFO_PLIST)
        execute_process(COMMAND /usr/libexec/PlistBuddy -c "Add :ITSAppUsesNonExemptEncryption bool false"
                        "${ksh_standalone_plist}" COMMAND_ERROR_IS_FATAL ANY)
    endif()
    if (KSH_MACOS_TESTFLIGHT OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
        set(ksh_symbol_targets "${PROJECT_NAME}" "${PROJECT_NAME}_Standalone")
        if (TARGET KSHInstrument_AUv3)
            list(APPEND ksh_symbol_targets KSHInstrument ${ksh_extensions})
        endif()
        set_target_properties(${ksh_symbol_targets} PROPERTIES
            XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS YES
            XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym")
    endif()
    target_compile_features("${PROJECT_NAME}_Standalone" PRIVATE cxx_std_23)
    target_compile_definitions("${PROJECT_NAME}_Standalone"
        PRIVATE
            JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    target_sources("${PROJECT_NAME}_Standalone"
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/standalone/StandaloneApp.cpp")
    if (CMAKE_SYSTEM_NAME STREQUAL "iOS")
        target_sources("${PROJECT_NAME}_Standalone" PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/standalone/StandaloneAudioSession.mm"
            "${CMAKE_CURRENT_SOURCE_DIR}/standalone/StandaloneIPhoneWindow.mm"
            "${CMAKE_CURRENT_SOURCE_DIR}/standalone/StandaloneIOSMidi.mm")
        set_source_files_properties(standalone/StandaloneAudioSession.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
        if (NOT KSH_IOS_IPHONE_ONLY)
            enable_language(Swift)
            # Isolate Swift from the JUCE wrapper's C++ compiler and linker flags.
            add_library(KshIPadWindow STATIC
                "${CMAKE_CURRENT_SOURCE_DIR}/standalone/StandaloneIPadWindow.swift")
            set_target_properties(KshIPadWindow PROPERTIES Swift_LANGUAGE_VERSION 5
                XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS YES)
            # SwiftUI supplies its internal frameworks through its own linkage.
            target_compile_options(KshIPadWindow PRIVATE
                "SHELL:-Xfrontend -disable-autolink-framework -Xfrontend SwiftUICore"
                "SHELL:-Xfrontend -disable-autolink-framework -Xfrontend UIUtilities")
            target_link_libraries("${PROJECT_NAME}_Standalone" PRIVATE KshIPadWindow)
            target_compile_definitions("${PROJECT_NAME}_Standalone" PRIVATE KSH_IPAD_SYSTEM_OVERLAYS)
            # Xcode may expand TOOLCHAIN_DIR to the Metal toolchain on CI.
            set_target_properties("${PROJECT_NAME}_Standalone" PROPERTIES
                LINKER_LANGUAGE CXX
                XCODE_ATTRIBUTE_LIBRARY_SEARCH_PATHS "$(inherited) \"$(DEVELOPER_DIR)/Toolchains/XcodeDefault.xctoolchain/usr/lib/swift/$(PLATFORM_NAME)\"")
            if (NOT CMAKE_GENERATOR STREQUAL "Xcode")
                execute_process(COMMAND xcrun --find swiftc
                    OUTPUT_VARIABLE KSH_SWIFT_COMPILER_PATH OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
                get_filename_component(KSH_SWIFT_BIN "${KSH_SWIFT_COMPILER_PATH}" DIRECTORY)
                set(KSH_SWIFT_PLATFORM iphoneos)
                if (CMAKE_OSX_SYSROOT MATCHES "[Ii][Pp]hone[Ss]imulator")
                    set(KSH_SWIFT_PLATFORM iphonesimulator)
                endif()
                target_link_directories("${PROJECT_NAME}_Standalone" PRIVATE
                    "${KSH_SWIFT_BIN}/../lib/swift/${KSH_SWIFT_PLATFORM}")
            endif()
        endif()
    endif()
endif()

# IPP support (SIMD DSP) — not needed for KSH
# include(PamplejuceIPP)

# Tests and benchmarks are desktop executables. Keeping them out of the iOS
# project avoids non-app targets that Xcode cannot sign or run on an iPad.
if (NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    include(Tests)
    option(KSH_BUILD_BENCHMARKS "Build the desktop benchmarks" ON)
    if (KSH_BUILD_BENCHMARKS)
        include(Benchmarks)
    endif()
endif()

# Output some config for CI (like our PRODUCT_NAME)
include(GitHubENV)
