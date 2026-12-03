# The x64 Iroh helper (rust/sf4-net, sf4-net.exe) for any game that builds the
# library: SF4 Ember's own build (sf4e_helper.cmake), SFV Ember and Street Fighter
# X Tekken. The game and its mod are x86 or x64 as the game is; Cargo builds the
# helper for x64 Windows in every case, independent of the active CMake
# architecture and compiler, from the library's own checkout (this file's
# folder's parent), so a consumer needs no copy of the build script.
#
#   include("<library>/cmake/ember_iroh_helper.cmake")
#   ember_add_iroh_helper(IrohHelper OUTPUT "${CMAKE_BINARY_DIR}/sf4-net.exe")
#   add_dependencies(<game's package target> IrohHelper)    # and ship OUTPUT beside the mod
#
#   OUTPUT     the program's path (required); the Cargo target and the features
#              file go in WORK_DIR
#   WORK_DIR   where Cargo builds (default: the current binary folder)
#   FEATURES   Cargo features of rust/sf4-net: staging-bridge (trust Ember's
#              staging bridge without an approval), selftest
#
# It needs cargo on the PATH and the x86_64-pc-windows-msvc target of the toolchain
# rust/sf4-net/rust-toolchain.toml pins. The target is added to ALL, so a build of
# everything builds it; a consumer that does not want it leaves this file out.
function(ember_add_iroh_helper target)
    cmake_parse_arguments(PARSE_ARGV 1 helper "" "OUTPUT;WORK_DIR" "FEATURES")
    if(NOT helper_OUTPUT)
        message(FATAL_ERROR "ember_add_iroh_helper: OUTPUT is required")
    endif()
    if(NOT helper_WORK_DIR)
        set(helper_WORK_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    endif()
    get_filename_component(library "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    find_program(EMBER_CARGO_EXECUTABLE cargo REQUIRED)
    set(source "${library}/rust/sf4-net")
    # rust/vendor holds crates the helper patches in (rust/vendor/README.md).
    file(GLOB_RECURSE rust_sources CONFIGURE_DEPENDS "${source}/src/*.rs"
        "${library}/server/ember/protocol/src/*.rs"
        "${library}/rust/vendor/*.rs" "${library}/rust/vendor/*/Cargo.toml")
    set(features "")
    if(helper_FEATURES)
        list(JOIN helper_FEATURES "," names)
        set(features --features ${names})
    endif()
    # The helper is rebuilt only when something it depends on changes, so the
    # features are written to a file it depends on, rewritten only when they
    # change: switching one rebuilds it.
    set(features_file "${helper_WORK_DIR}/sf4-net-features.txt")
    file(CONFIGURE OUTPUT "${features_file}" CONTENT "${features}\n")
    add_custom_command(OUTPUT "${helper_OUTPUT}"
        COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${helper_WORK_DIR}/rust-target"
            "CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS=-C target-feature=+crt-static"
            "${EMBER_CARGO_EXECUTABLE}" build --locked --release --target x86_64-pc-windows-msvc ${features}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${helper_WORK_DIR}/rust-target/x86_64-pc-windows-msvc/release/sf4-net.exe" "${helper_OUTPUT}"
        WORKING_DIRECTORY "${source}"
        DEPENDS ${rust_sources} "${source}/Cargo.toml" "${source}/Cargo.lock" "${source}/rust-toolchain.toml"
            "${library}/server/ember/protocol/Cargo.toml"
            "${source}/build.rs" "${source}/resource.rc" "${library}/src/ui/ember.ico" "${features_file}"
        VERBATIM COMMENT "Build the pinned x64 Iroh helper")
    add_custom_target(${target} ALL DEPENDS "${helper_OUTPUT}")
endfunction()
