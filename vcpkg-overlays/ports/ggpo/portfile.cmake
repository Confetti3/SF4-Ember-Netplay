vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO adanducci/ggpo
    REF c88b667
    SHA512 340b908deef907549e9ab2a08f97310ebd27717f80f9c63eb9d202adfc9307e2f59a080553bc91aea77c3e44022433ad6c3c26e2191b7a2e1d8c64b30fc6ad5c
    PATCHES
        "install-cmake-export.patch"
        "reject-invalid-udp-messages.patch"
        "confirmed-frame-accessor.patch"
        "spectator-poll-capacity.patch"
        "cache-log-config.patch"
        "pending-output-disconnect.patch"
        "disconnect-before-input.patch"
        "spectator-handle-control.patch"
        "input-gap-disconnect.patch"
        "fast-quality-report.patch"
        "stalled-input-repair.patch"
        "init-round-trip-time.patch"
        "assert-handler.patch"
        "spectator-catch-up.patch"
        "sync-retry-timer.patch"
        "event-queue-size.patch"
        "bound-input-decoding.patch"
        "ignored-inputs.patch"
        "n-player-prediction.patch"
        "send-errors.patch"
        "spectator-outage-window.patch"
        "team-stream.patch"
        "mesh-progress.patch"
)

# clang (the laptop's cross build) rejects the extra class qualification of this
# constructor declaration; MSVC accepts either spelling.
vcpkg_replace_string("${SOURCE_PATH}/src/lib/ggpo/network/udp_proto.h" "UdpProtocol::Event(Type t" "Event(Type t")

# One canonical policy is compiled by both GGPO and the portable tests.
configure_file("${CMAKE_CURRENT_LIST_DIR}/input-repair.h"
    "${SOURCE_PATH}/src/lib/ggpo/network/input-repair.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/input-bits.h"
    "${SOURCE_PATH}/src/lib/ggpo/network/input-bits.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/send-errors.h"
    "${SOURCE_PATH}/src/lib/ggpo/network/send-errors.h" COPYONLY)

vcpkg_cmake_configure(
    SOURCE_PATH ${SOURCE_PATH}
    OPTIONS
        ${FEATURE_OPTIONS}
        -DGGPO_BUILD_SDK=ON
        -DGGPO_BUILD_VECTORWAR=OFF
)

vcpkg_cmake_install()
vcpkg_cmake_config_fixup()
vcpkg_fixup_pkgconfig()
vcpkg_copy_pdbs()

file(REMOVE_RECURSE ${CURRENT_PACKAGES_DIR}/debug/include)

# Handle copyright
file(INSTALL ${SOURCE_PATH}/LICENSE DESTINATION ${CURRENT_PACKAGES_DIR}/share/${PORT} RENAME copyright)
