# Schrammel OJD as a WCLAP, see circuit-forge/cmake/circuit-forge.cmake for the two configurations. It needs the submodules
# Ext/JBPluginBase with its Ext/json and Ext/Resvg4JUCE with its Ext/resvg, and Rust for the latter.
cmake_minimum_required(VERSION 3.25)
project(schrammel-ojd-wclap VERSION 0.9.9 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CIRCUIT_FORGE "${CMAKE_CURRENT_LIST_DIR}/../../circuit-forge" CACHE PATH "circuit-forge checkout")

# The name is also the tag of the saved state
set(CIRCUIT_FORGE_JUCE_DEFINITIONS
    JucePlugin_Name="OJD" JucePlugin_Desc="OJD" JucePlugin_Manufacturer="Schrammel"
    JucePlugin_VersionString="${PROJECT_VERSION}" JucePlugin_VersionCode=0x909 JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=0
    JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0 JucePlugin_EditorRequiresKeyboardFocus=0)
include("${CIRCUIT_FORGE}/cmake/circuit-forge-juce.cmake")

set(ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
set(SRC "${ROOT}/Source")
set(BASE "${ROOT}/Ext/JBPluginBase")
set(RESVG "${ROOT}/Ext/Resvg4JUCE")
set(BUNDLE "${CMAKE_BINARY_DIR}/schrammel-ojd.wclap")

# The module needs its header only. assets/ has the two that JUCE draws, as the original's JUCE 9 would
set(ART "${ROOT}/BinaryResources")
circuit_forge_binary_data(BINARY_DATA BinaryData "${ART}/Graphics/background.svg" "${ART}/Graphics/backside.svg"
    "${ART}/Graphics/pedalHousing.svg" "${CMAKE_CURRENT_LIST_DIR}/assets/knob.svg" "${ART}/Graphics/slideKnob.svg"
    "${ART}/Graphics/hpLpBackground.svg" "${ART}/Graphics/bypassBackground.svg" "${ART}/Graphics/ledOn.svg"
    "${ART}/Graphics/ledOff.svg" "${CMAKE_CURRENT_LIST_DIR}/assets/settings-option.svg" "${ART}/Graphics/slideSwitchShadow.png"
    "${ART}/Graphics/pedalHousingShadow.png" "${ART}/Graphics/shadowOverlay.png" "${ART}/Fonts/SourceCodePro-Regular.ttf")
list(GET BINARY_DATA 1 BINARY_DATA_HEADER)

# PluginBase's preset manager, changed in two ways: names are legal file names, typed or from a state (preset_name.h), and the
# menu loads a preset only if another one was chosen, not whenever it is filled, which undid a changed bypass
function(change old new)
    string(FIND "${source}" "${old}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "PresetManager.cpp has changed: ${old}")
    endif()
    string(REPLACE "${old}" "${new}" source "${source}")
    set(source "${source}" PARENT_SCOPE)
endfunction()

file(READ "${BASE}/jb_plugin_base/Presets/PresetManager.cpp" source)
change("#include \"../jb_plugin_base.h\"" "#include <jb_plugin_base/jb_plugin_base.h>\n#include <preset_name.h>")
change("= editor.getText();" "= ojd_preset::fromUser (editor.getText(), StateAndPresetManager::presetDirectory);")
change("= parameters.state.getProperty (presetNameID, \"\");"
    "= ojd_preset::makeLegal (parameters.state.getProperty (presetNameID, \"\").toString());")
change("auto presetName = presetMenu.getText();"
    "auto presetName = presetMenu.getText();\n        if (presetName == manager.currentPresetName)\n            return;")
if(NOT CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    # Without the calls into the menu, which would bring widgets and image decoders into the module
    change("if (presetManagerComponent != nullptr)" "if (false)")
endif()
if(CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    string(APPEND source "\n#include <jb_plugin_base/Presets/SettingsManager.cpp>\n")
endif()
set(BASE_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/PresetManager.cpp")
file(CONFIGURE OUTPUT "${BASE_SOURCE}" CONTENT "${source}" @ONLY)

add_library(ojd_processor OBJECT "${SRC}/OJDProcessor.cpp" "${SRC}/OJDParameters.cpp" "${BASE_SOURCE}"
    "${BINARY_DATA_HEADER}")
target_include_directories(ojd_processor PUBLIC "${CMAKE_CURRENT_LIST_DIR}" "${SRC}" "${BASE}" "${BASE}/Ext/json/include" "${RESVG}/Modules"
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(ojd_processor PUBLIC DONT_SET_USING_JUCE_NAMESPACE=1 JB_INCLUDE_JSON=1 JB_HAS_GIT_VERSION=1 OJD_NO_NETWORK=1
    $<$<NOT:$<STREQUAL:${CIRCUIT_FORGE_VARIANT},editor>>:OJD_HEADLESS=1>)
target_compile_options(ojd_processor PRIVATE -w)
target_link_libraries(ojd_processor PUBLIC circuit_forge_juce)

if(CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    # The SVG renderer. rustup's cargo takes the version from resvg/rust-toolchain.toml
    find_program(CARGO cargo HINTS "$ENV{CARGO_HOME}/bin" "$ENV{HOME}/.cargo/bin" REQUIRED)
    set(RUST_TARGET wasm32-unknown-unknown)
    set(CARGO_FOLDER "$ENV{CARGO_HOME}")
    if(NOT CARGO_FOLDER)
        set(CARGO_FOLDER "$ENV{HOME}/.cargo")
    endif()
    get_filename_component(PORT "${ROOT}" ABSOLUTE)
    # Messages name source files, without the builder's folders
    set(RUST_FLAGS "-C target-feature=+simd128 --remap-path-prefix=${CARGO_FOLDER}=cargo --remap-path-prefix=${PORT}=.")
    set(RESVG_LIBRARY "${CMAKE_CURRENT_BINARY_DIR}/resvg/${RUST_TARGET}/release/libresvg_wclap.a")
    file(GLOB_RECURSE RUST_SOURCES "${RESVG}/Ext/resvg/crates/c-api/lib.rs" "${RESVG}/Ext/resvg/crates/resvg/src/*.rs"
        "${RESVG}/Ext/resvg/crates/usvg/src/*.rs" "${RESVG}/Ext/resvg/crates/svgtypes/src/*.rs")
    add_custom_command(OUTPUT "${RESVG_LIBRARY}"
        COMMAND ${CMAKE_COMMAND} -E env "RUSTFLAGS=${RUST_FLAGS}" "${CARGO}" build --quiet --release --locked
            --target ${RUST_TARGET} --target-dir "${CMAKE_CURRENT_BINARY_DIR}/resvg"
        DEPENDS ${RUST_SOURCES} "${CMAKE_CURRENT_LIST_DIR}/resvg/src/lib.rs" "${CMAKE_CURRENT_LIST_DIR}/resvg/Cargo.toml"
            "${CMAKE_CURRENT_LIST_DIR}/resvg/Cargo.lock" "${CMAKE_CURRENT_LIST_DIR}/resvg/rust-toolchain.toml"
        WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/resvg" VERBATIM)
    add_custom_target(resvg_library DEPENDS "${RESVG_LIBRARY}")

    # The commit and branch on the pedal's back
    execute_process(COMMAND ${CMAKE_COMMAND} -DOUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/generated -P "${BASE}/CMake/gitVersion.cmake"
        WORKING_DIRECTORY "${ROOT}" COMMAND_ERROR_IS_FATAL ANY)

    set(FONTS "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans.ttf" "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans-Bold.ttf")
    circuit_forge_binary_data(WEB_FONTS WebFonts ${FONTS})
    add_executable(ojd_editor editor.cpp "${SRC}/OJDPedalComponent.cpp" "${SRC}/OJDAudioProcessorEditor.cpp"
        "${RESVG}/Modules/Resvg4JUCE/Resvg4JUCE.cpp" "${CMAKE_CURRENT_BINARY_DIR}/generated/gitVersion.cpp" ${BINARY_DATA} ${WEB_FONTS})
    target_include_directories(ojd_editor PRIVATE "${RESVG}/Ext/resvg/crates/c-api")
    target_compile_options(ojd_editor PRIVATE -w)
    add_dependencies(ojd_editor resvg_library)
    target_link_libraries(ojd_editor PRIVATE ojd_processor "${RESVG_LIBRARY}")
    circuit_forge_editor(ojd_editor BUNDLE "${BUNDLE}" PAGE "${CMAKE_CURRENT_LIST_DIR}/index.html")
else()
    add_executable(ojd_module module.cpp "${CIRCUIT_FORGE}/modules/wclap_juce/plugin.cpp")
    target_link_libraries(ojd_module PRIVATE ojd_processor)
    circuit_forge_module(ojd_module BUNDLE "${BUNDLE}")
    add_custom_command(TARGET ojd_module POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${ROOT}/LICENSE" "${BUNDLE}/LICENSE" VERBATIM)
endif()
