# The game and Sidecar remain x86. Cargo explicitly builds the shipped helper
# for x64 Windows, independent of the active CMake/MSVC architecture.
option(SF4E_BUILD_IROH_HELPER "Build the bundled x64 Iroh helper" ON)
# Nightly builds trust Ember's staging bridge without an approval
# (rust/sf4-net/src/tournament/builtin.rs). scripts/build-current.ps1 sets it
# for the nightly channel and turns it off for every other.
option(SF4E_STAGING_BRIDGE "Build the helper trusting Ember's staging bridge" OFF)
# Ember's own service in the game's Linked accounts, when not production's:
# a test build for the tournament desk names its nightly bridge here.
set(SF4E_EMBER_SERVICE "" CACHE STRING "Origin of Ember's own service, empty for https://bridge.embernetplay.link")
if(SF4E_EMBER_SERVICE)
    add_compile_definitions(SF4E_EMBER_SERVICE="${SF4E_EMBER_SERVICE}")
endif()
if(WIN32)
    add_library(sf4e_helper_platform STATIC
        "${CMAKE_SOURCE_DIR}/src/platform/HelperProcess.cxx"
        "${CMAKE_SOURCE_DIR}/src/platform/HelperClient.cxx")
    target_compile_features(sf4e_helper_platform PUBLIC cxx_std_11)
    target_compile_definitions(sf4e_helper_platform PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(sf4e_helper_platform PUBLIC bcrypt)

    if(SF4E_BUILD_IROH_HELPER)
        find_program(SF4E_CARGO_EXECUTABLE cargo REQUIRED)
        set(SF4E_HELPER_SOURCE "${CMAKE_SOURCE_DIR}/rust/sf4-net")
        set(SF4E_HELPER_EXECUTABLE "${CMAKE_BINARY_DIR}/sf4-net.exe")
        # rust/vendor holds crates the helper patches in (rust/vendor/README.md).
        file(GLOB_RECURSE SF4E_HELPER_RUST_SOURCES CONFIGURE_DEPENDS "${SF4E_HELPER_SOURCE}/src/*.rs"
            "${CMAKE_SOURCE_DIR}/server/ember/protocol/src/*.rs"
            "${CMAKE_SOURCE_DIR}/rust/vendor/*.rs" "${CMAKE_SOURCE_DIR}/rust/vendor/*/Cargo.toml")
        set(SF4E_HELPER_FEATURE_LIST "")
        if(SF4E_STAGING_BRIDGE)
            list(APPEND SF4E_HELPER_FEATURE_LIST staging-bridge)
        endif()
        # The in-game self-test keeps its Ember ID and services in a folder of
        # its own (SF4E_SELFTEST, docs/design/TOURNAMENT_SELFTEST.md).
        if(SF4E_SELFTEST)
            list(APPEND SF4E_HELPER_FEATURE_LIST selftest)
        endif()
        set(SF4E_HELPER_FEATURES "")
        if(SF4E_HELPER_FEATURE_LIST)
            list(JOIN SF4E_HELPER_FEATURE_LIST "," SF4E_HELPER_FEATURE_NAMES)
            set(SF4E_HELPER_FEATURES --features ${SF4E_HELPER_FEATURE_NAMES})
        endif()
        # The helper is rebuilt only when something it depends on changes, so
        # the features are written to a file it depends on, rewritten only
        # when they change: switching the option rebuilds it.
        set(SF4E_HELPER_FEATURES_FILE "${CMAKE_BINARY_DIR}/sf4-net-features.txt")
        file(CONFIGURE OUTPUT "${SF4E_HELPER_FEATURES_FILE}" CONTENT "${SF4E_HELPER_FEATURES}\n")
        add_custom_command(OUTPUT "${SF4E_HELPER_EXECUTABLE}"
            COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/rust-target"
                "CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS=-C target-feature=+crt-static"
                "${SF4E_CARGO_EXECUTABLE}" build --locked --release --target x86_64-pc-windows-msvc ${SF4E_HELPER_FEATURES}
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_BINARY_DIR}/rust-target/x86_64-pc-windows-msvc/release/sf4-net.exe"
                "${SF4E_HELPER_EXECUTABLE}"
            WORKING_DIRECTORY "${SF4E_HELPER_SOURCE}"
            DEPENDS ${SF4E_HELPER_RUST_SOURCES} "${SF4E_HELPER_SOURCE}/Cargo.toml"
                "${SF4E_HELPER_SOURCE}/Cargo.lock" "${SF4E_HELPER_SOURCE}/rust-toolchain.toml"
                "${CMAKE_SOURCE_DIR}/server/ember/protocol/Cargo.toml"
                "${SF4E_HELPER_SOURCE}/build.rs" "${SF4E_HELPER_SOURCE}/resource.rc" "${CMAKE_SOURCE_DIR}/src/ui/ember.ico"
                "${SF4E_HELPER_FEATURES_FILE}"
            VERBATIM COMMENT "Build the pinned x64 Iroh helper")
        add_custom_target(IrohHelper ALL DEPENDS "${SF4E_HELPER_EXECUTABLE}")
        install(PROGRAMS "${SF4E_HELPER_EXECUTABLE}" DESTINATION ".")
        if(BUILD_TESTING)
            add_executable(HelperProcessTest "${CMAKE_SOURCE_DIR}/src/tests/helper_process_test.cxx")
            target_link_libraries(HelperProcessTest PRIVATE sf4e_product sf4e_helper_platform user32)
            # It reads the log folders it hands the helper (std::filesystem).
            target_compile_features(HelperProcessTest PRIVATE cxx_std_17)
            add_dependencies(HelperProcessTest IrohHelper)
            add_test(NAME HelperProcess COMMAND HelperProcessTest "${SF4E_HELPER_EXECUTABLE}")
            set_tests_properties(HelperProcess PROPERTIES TIMEOUT 90)
            sf4e_test_locks(HelperProcess loopback_udp_ports ember_processes)
            sf4e_test_labels(LABELS unit helper TESTS HelperProcess)
            # The helper's own tests belong to the same gate as the C++ tests,
            # so a build receipt with testsPassed covers them (ledger A-015).
            # A separate target dir keeps the release helper from rebuilding.
            # When the sources changed, Cargo compiles the tests on
            # SF4E_CARGO_TEST_JOBS processors, the number CTest counts for the
            # test. The tests themselves mostly wait on timers, so they keep
            # one thread per processor, as Cargo runs them by default.
            set(SF4E_CARGO_TEST_JOBS 2 CACHE STRING "Concurrent Cargo jobs per registered Rust test suite")
            if(NOT SF4E_CARGO_TEST_JOBS MATCHES "^[1-9][0-9]*$")
                message(FATAL_ERROR "SF4E_CARGO_TEST_JOBS must be a positive integer")
            endif()
            add_test(NAME HelperRust
                COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/rust-test-target"
                    "CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS=-C target-feature=+crt-static"
                    "${SF4E_CARGO_EXECUTABLE}" test --locked -j ${SF4E_CARGO_TEST_JOBS} --target x86_64-pc-windows-msvc ${SF4E_HELPER_FEATURES}
                WORKING_DIRECTORY "${SF4E_HELPER_SOURCE}")
            set_tests_properties(HelperRust PROPERTIES TIMEOUT 1800 PROCESSORS ${SF4E_CARGO_TEST_JOBS})
            sf4e_test_locks(HelperRust loopback_udp_ports ember_processes)
            sf4e_test_labels(LABELS helper rust TESTS HelperRust)
            # The vendored iroh's relay-choice tests, Ember's patch included,
            # and every test named `ember_patch_*` (rust/vendor/README.md), on
            # the toolchain the helper pins.
            file(STRINGS "${SF4E_HELPER_SOURCE}/rust-toolchain.toml" SF4E_HELPER_CHANNEL REGEX "^channel *=")
            string(REGEX REPLACE "^channel *= *\"([^\"]+)\".*" "\\1" SF4E_HELPER_CHANNEL "${SF4E_HELPER_CHANNEL}")
            add_test(NAME IrohPatchRust
                COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/rust-iroh-target"
                    "RUSTUP_TOOLCHAIN=${SF4E_HELPER_CHANNEL}"
                    "${SF4E_CARGO_EXECUTABLE}" test --locked -j ${SF4E_CARGO_TEST_JOBS} --features test-utils --lib -- net_report ember_patch
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/rust/vendor/iroh")
            set_tests_properties(IrohPatchRust PROPERTIES TIMEOUT 1800 PROCESSORS ${SF4E_CARGO_TEST_JOBS})
            sf4e_test_locks(IrohPatchRust loopback_udp_ports)
            sf4e_test_labels(LABELS helper rust TESTS IrohPatchRust)
            # The identity protocol and tournament bridge workspace. The bridge
            # is not shipped to players; its tests still gate the build. The SDK
            # test builds into the same target directory and runs that bridge.
            set(SF4E_EMBER_TARGET_DIR "${CMAKE_BINARY_DIR}/rust-ember-target")
            add_test(NAME EmberRust
                COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${SF4E_EMBER_TARGET_DIR}"
                    "${SF4E_CARGO_EXECUTABLE}" test --locked -j ${SF4E_CARGO_TEST_JOBS}
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/server/ember")
            set_tests_properties(EmberRust PROPERTIES TIMEOUT 1800 PROCESSORS ${SF4E_CARGO_TEST_JOBS})
            sf4e_test_locks(EmberRust bridge_target)
            sf4e_test_labels(LABELS rust TESTS EmberRust)
            find_program(SF4E_NPM_EXECUTABLE NAMES npm.cmd npm REQUIRED)
            find_program(SF4E_NODE_EXECUTABLE NAMES node REQUIRED)
            add_test(NAME BridgeSdk
                COMMAND ${CMAKE_COMMAND} "-DSOURCE=${CMAKE_SOURCE_DIR}"
                    "-DCARGO=${SF4E_CARGO_EXECUTABLE}" "-DNPM=${SF4E_NPM_EXECUTABLE}" "-DNODE=${SF4E_NODE_EXECUTABLE}"
                    "-DEMBER_TARGET=${SF4E_EMBER_TARGET_DIR}" "-DJOBS=${SF4E_CARGO_TEST_JOBS}"
                    -P "${CMAKE_SOURCE_DIR}/cmake/RunSdkTests.cmake")
            set_tests_properties(BridgeSdk PROPERTIES TIMEOUT 1800 PROCESSORS ${SF4E_CARGO_TEST_JOBS})
            sf4e_test_locks(BridgeSdk bridge_target)
            sf4e_test_labels(LABELS sdk TESTS BridgeSdk)
        endif()
    endif()
endif()
