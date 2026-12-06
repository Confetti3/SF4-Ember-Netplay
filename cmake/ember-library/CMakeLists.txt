# Ember's game-neutral code, compiled as a game outside this repository
# compiles its own: C++20, /W4 /permissive- /utf-8, the DLL CRT. SFV Ember
# (x64) and Street Fighter X Tekken (x86) build the library from here, and
# SF4 Ember's own build does not read this folder. The library plan is
# sfv-ember's docs/design/EMBER_LIBRARY.md (section 6, "Library on V", and
# section 7).
#
# A game adds this folder from its own project and links the targets:
#   ember_neutral       the neutral set (a static library)
#   ember_runtime       the runtime, which reaches its game through sf4e__GameAdapter.hxx
#   ember_sdl_pads      the SDL pad source, for the mod that reads pads
#   ember_d3d9_art      the Direct3D 9 picture uploader (ui/SelectionArtD3D9), for a
#                       Direct3D 9 game that draws Ember's shell in its own process
#   ember_launcher      launcher.cxx and the recovery window (Launcher.exe's code)
#   ember_updater       updater.cxx (Updater.exe's code)
#   ember_runtime_test  the runtime's test under the fake game (tests/fake_*.cxx)
# The x64 helper (sf4-net.exe) is not a target here: a game includes
# cmake/ember_iroh_helper.cmake and calls ember_add_iroh_helper (see that file).
# It takes the architecture of the project that adds it. Before adding it, the
# game sets EMBER_APP_VERSION (required), and EMBER_SERVICE, EMBER_ACCOUNT_SERVICE
# and EMBER_PACKAGE_INVENTORY as its product needs; afterwards EMBER_ACCOUNT_ORIGIN
# is its to hand to its product table. The game finds the packages the library
# links (fmt, ggpo, imgui, nlohmann_json, spdlog, ZLIB, SDL3, CLI11) itself too:
# their imported targets are not global. cmake/ember-x64-probe is SFV Ember's
# entry, which names these targets with the _x64 suffix it has always used and
# is the x64 check scripts/probe-x64.ps1 runs.
#
# The neutral set is every source in the library's folders except SF4's side
# (the plan's section 1.2), listed below with the reason for each group of
# files. A new file is therefore neutral until it is listed here, so it has to
# build for every game. Every neutral header is also compiled on its own, so
# a header that needs an include it does not make, or that holds only on one
# architecture, fails here.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
# SFV's flags, plus /WX so that a warning fails the library's build instead of passing
# unread. The packages' own headers are not Ember's to fix.
add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus /WX "$<$<NOT:$<CXX_COMPILER_ID:Clang>>:/external:anglebrackets>" "$<$<NOT:$<CXX_COMPILER_ID:Clang>>:/external:W0>")
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)

find_package(fmt CONFIG REQUIRED)
find_package(ggpo CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(ZLIB REQUIRED)

get_filename_component(EMBER_SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../src" ABSOLUTE)

# The library's folders. launcher/ and training/ hold more of SF4 than of the
# library, so only their neutral parts are named. The launcher program itself
# (launcher.cxx, the recovery window and updater.cxx) is built further down.
file(GLOB_RECURSE _ember_files CONFIGURE_DEPENDS RELATIVE "${EMBER_SOURCE_ROOT}"
    "${EMBER_SOURCE_ROOT}/common/*" "${EMBER_SOURCE_ROOT}/netplay/*" "${EMBER_SOURCE_ROOT}/platform/*"
    "${EMBER_SOURCE_ROOT}/session/*" "${EMBER_SOURCE_ROOT}/ui/*" "${EMBER_SOURCE_ROOT}/launcher/update/*")
list(APPEND _ember_files
    launcher/RunningGameFocus.hxx launcher/WindowForward.hxx launcher/GameLocator.cxx launcher/GameLocator.hxx launcher/LaunchSteps.hxx
    launcher/netplay/netplay_persist.cxx launcher/netplay/netplay_persist.hxx
    discord/BridgeServer.hxx discord/Presence.hxx discord/Ticket.hxx
    training/FrameMeter.hxx training/HitBoxes.hxx training/MoveInputs.hxx training/PracticeSettings.hxx
    training/RecordingBank.hxx training/RecordingFile.hxx training/RecordingTypes.hxx
    training/TrainingSession.hxx training/DummyReply.hxx training/TrainingCommands.hxx training/LabCore.hxx)

set(EMBER_SF4_SIDE
    # Selection: SF4's roster, stages, installed content and packaged art.
    common/FighterCatalog.cxx common/FighterCatalog.hxx common/StageCatalog.cxx common/StageCatalog.hxx
    common/StageValue.hxx common/InstalledContent.cxx common/InstalledContent.hxx
    common/Sf4SelectionAssetPath.cxx
    # Music: SF4's banks as the music player lists them (music::Tracks, which
    # a game defines once), and what plays in place of SF4's own music players
    # (sf4e__Music: the menu's, a battle's cue players, a fighter's theme from
    # a move) and on Ember's own voice, MP3s through minimp3 (sf4e__MusicVoice).
    # The choices, the plan, the requests and the own music folder are neutral.
    common/Sf4MusicCatalog.cxx common/LiveTrack.hxx common/MoveTheme.hxx common/OwnPlay.hxx
    common/PauseTell.hxx common/MusicTickPlan.hxx common/MenuReload.hxx common/Mp3.cxx common/Mp3.hxx
    ui/FighterSelector.cxx ui/FighterSelector.hxx ui/AppearanceGallery.cxx ui/AppearanceGallery.hxx
    ui/Sf4SelectionLabels.cxx ui/Sf4SelectionArt.cxx
    ui/SelectionArtD3D9.cxx ui/SelectionArtD3D9.hxx
    # Language, display and pads: the game's files and its pad layer.
    common/GameLanguage.cxx common/GameLanguage.hxx
    common/GameDisplayConfig.hxx common/DirectInputState.hxx
    common/GamepadBrand.hxx common/ControllerView.hxx common/TrainingStage.hxx
    # Layouts of the 32-bit engine's keyboard list and replay recorder, held
    # by static_asserts that only the 32-bit game meets (section 7).
    common/KeyboardSlots.hxx common/ReplayRecorder.hxx
    # Replays and rollback state: the Battle Log format, its files and the
    # engine's mementos.
    common/ReplayExport.hxx common/InPlaceReplays.hxx common/NativeMatchResult.hxx
    common/NativeMenuLock.hxx common/RollbackAudit.hxx common/AfterimageMemento.hxx
    common/VfxObjectMemento.hxx common/HudMementoQueue.hxx common/MementoGuards.hxx
    platform/ReplayFiles.cxx platform/ReplayFiles.hxx platform/ReplayArchiveIndex.hxx
    platform/ReplayArchivePass.hxx platform/ReplayArchiveWorker.hxx platform/ReplayImportWorker.hxx
    platform/ReplayNotes.hxx platform/ReplayPath.hxx platform/ReplayRecordingWorker.hxx
    platform/ReplaySender.hxx platform/ReplaySetPack.hxx platform/ReplaySets.hxx
    # The Steam accounts whose saves hold the game's replays (SteamAccounts::SaveFolders).
    common/SteamAccounts.cxx common/SteamAccounts.hxx
    # Platform: the game's picture, display settings and custom content.
    platform/FrameGrab.cxx platform/FrameGrab.hxx platform/GameDisplaySettings.cxx
    platform/GameDisplaySettings.hxx platform/CustomContentFiles.cxx platform/CustomContentFiles.hxx
    # Training's pages only SF4's lab fills (TrainingPanelSf4: the dummy's
    # settings, typed replies' moves list, Combo check), its camera panel and
    # its phone remote (with the HUD editor the remote serves). The lab's
    # controls, HUD and Data panel are neutral (TrainingFeatures).
    ui/TrainingPanelSf4.cxx ui/TrainingPanelSf4.hxx
    ui/CameraPanel.cxx ui/CameraPanel.hxx ui/TrainingRemote.cxx ui/TrainingRemote.hxx
    # In-game themes: SF4's theme folders, its battle HUD's files and their
    # checks (game::Themes, SettingsFeatures::gameThemes).
    platform/GameThemes.cxx platform/GameThemes.hxx platform/GameThemeGuard.cxx platform/GameThemeGuard.hxx
    platform/HudBundleCheck.cxx platform/HudBundleCheck.hxx platform/HudLayout.cxx platform/HudLayout.hxx
    platform/HudTextures.cxx platform/HudTextures.hxx common/HudPictureGuard.hxx
    # SF4's engine facts: Cody's knife, the video export's sound clock, the
    # battle's render command buffer and its merged stream's check.
    common/CodyKnife.hxx common/ExportSoundClock.hxx common/BattleBufferEdit.hxx common/RenderStreamCheck.hxx
    # SF4's menu backdrop pictures. The backdrop itself (ui/MenuBackdrop), its
    # rules, the catalog every game names its pictures in and the launcher's
    # frame decoder are neutral: a game's launcher that starts the decoder
    # links Media Foundation, delay-loaded, as ember_launcher does below.
    common/Sf4MovieFrames.cxx common/Sf4MovieFrames.hxx
    # The UI lab runs the shell on Direct3D 9 with SF4's selector and Training
    # panel (section 7); SFV gets a Direct3D 11 lab of its own.
    ui/lab/UiLab.cxx)

# The launcher's recovery window, on Direct3D 9: built into the launcher's
# library below, not the neutral one, so the game's own code never links
# Direct3D 9.
set(EMBER_LAUNCHER_UI
    ui/RecoverySurface.cxx ui/RecoverySurface.hxx ui/RecoveryController.cxx)

# SelectionArt's Direct3D 9 uploader. It is a library of its own, not part of the
# neutral set: SFV draws on Direct3D 11 and has no use for it, and a Direct3D 9
# game (Street Fighter X Tekken) that draws the shell in its own process, as
# SF4 Ember does through its own build, links it from here. It calls the device
# through its COM interface only, so it needs no import library, and the
# launcher's recovery window takes it from here too. SelectionArt.hxx names
# ImGui's types, so the game that links it finds imgui itself, as for the others.
set(EMBER_D3D9_ART
    ui/SelectionArtD3D9.cxx ui/SelectionArtD3D9.hxx)

# The controller layers' SDL pad source and the XInput layer's thread
# (common/XInputLayerThread; its slots, common/XInputLayer, are neutral):
# built into their own library below, which only a game's mod links, so
# nothing else of the library needs SDL.
set(EMBER_SDL
    common/SdlPadSource.cxx common/SdlPadSource.hxx
    common/XInputLayerThread.cxx common/XInputLayerThread.hxx)

set(EMBER_NOT_FOR_WINDOWS
    # The Linux room host's helper client; Windows builds HelperClient.cxx.
    platform/HelperClientPosix.cxx)

# A file named in a list but gone from the tree is a stale entry: stop.
foreach(_file IN LISTS EMBER_SF4_SIDE EMBER_NOT_FOR_WINDOWS EMBER_LAUNCHER_UI EMBER_D3D9_ART EMBER_SDL)
    if(NOT EXISTS "${EMBER_SOURCE_ROOT}/${_file}")
        message(FATAL_ERROR "ember-library: '${_file}' is listed but is not in src/")
    endif()
endforeach()

# Sources as they are; each header as a translation unit of its own.
function(ember_library_units files out_var)
    set(units "")
    foreach(file IN LISTS files)
        if(file MATCHES "\\.(cxx|cpp)$")
            list(APPEND units "${EMBER_SOURCE_ROOT}/${file}")
        elseif(file MATCHES "\\.(hxx|h)$")
            string(REPLACE "/" "__" unit "${file}")
            set(unit "${CMAKE_CURRENT_BINARY_DIR}/header-units/${unit}.cxx")
            file(CONFIGURE OUTPUT "${unit}" CONTENT "#include \"${EMBER_SOURCE_ROOT}/${file}\"\n")
            list(APPEND units "${unit}")
        endif()
    endforeach()
    set(${out_var} "${units}" PARENT_SCOPE)
endfunction()

set(_ember_neutral "${_ember_files}")
list(REMOVE_ITEM _ember_neutral ${EMBER_SF4_SIDE} ${EMBER_NOT_FOR_WINDOWS} ${EMBER_LAUNCHER_UI} ${EMBER_D3D9_ART} ${EMBER_SDL})
ember_library_units("${_ember_neutral}" _ember_neutral_units)
list(LENGTH _ember_neutral_units _neutral_count)
message(STATUS "ember-library: ${_neutral_count} neutral units")

# What the library's build generates, as SF4 Ember's does: the locale
# catalogs, fonts, chat filter lists and speech relay script, and the
# source revision the logs and problem reports name.
include("${CMAKE_CURRENT_LIST_DIR}/../sf4e_locales.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../sf4e_fonts.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../sf4e_chat_filter.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../sf4e_speech_relay.cmake")
execute_process(COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${EMBER_SOURCE_ROOT}"
    "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/identity/BuildIdentity.hxx"
    -P "${CMAKE_CURRENT_LIST_DIR}/../sf4e_build_identity.cmake" COMMAND_ERROR_IS_FATAL ANY)

add_library(ember_neutral STATIC ${_ember_neutral_units})
# Ember's Win32 backend (ui/backends), which a game's overlay uses in place
# of the package's: the pads reach the menu through the runtime's controller
# sample, never through ImGui's own XInput reads, as in SF4 Ember's build.
set_source_files_properties("${EMBER_SOURCE_ROOT}/ui/backends/imgui_impl_win32.cpp" PROPERTIES
    COMPILE_DEFINITIONS IMGUI_IMPL_WIN32_DISABLE_GAMEPAD)
# The locale ids (generated/public) are part of the library's headers, as
# sf4e_localization gives them in SF4 Ember's build.
target_include_directories(ember_neutral PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/identity" PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated/public")
# Each product's build names its own version: a game that builds the library
# from here sets EMBER_APP_VERSION before it adds this folder.
if(NOT DEFINED EMBER_APP_VERSION)
    message(FATAL_ERROR "ember-library: set EMBER_APP_VERSION (the product's version) before adding this folder")
endif()
# Only the files that name the version get it, so a version bump recompiles
# them alone instead of every file of the three libraries (a define on a
# target changes every compile command in it, which no compiler cache serves).
set_property(SOURCE
    "${EMBER_SOURCE_ROOT}/launcher/launcher.cxx"
    "${EMBER_SOURCE_ROOT}/launcher/update/github_release_client.cxx"
    "${EMBER_SOURCE_ROOT}/platform/ApplicationServices.cxx"
    "${EMBER_SOURCE_ROOT}/platform/ReportWorkflow.cxx"
    APPEND PROPERTY COMPILE_DEFINITIONS "SF4E_APP_VERSION=\"${EMBER_APP_VERSION}\"")
target_link_libraries(ember_neutral PRIVATE
    fmt::fmt ggpo::GGPO imgui::imgui nlohmann_json::nlohmann_json spdlog::spdlog ZLIB::ZLIB)
# The SDL pad source (common/SdlPadSource), with SDL linked statically as in
# SF4 Ember's build: SFV Ember's controller layer links it, and SFxT Ember's
# links the XInput layer's thread from here too.
find_package(SDL3 CONFIG REQUIRED)
ember_library_units("${EMBER_SDL}" _ember_sdl_units)
add_library(ember_sdl_pads STATIC ${_ember_sdl_units})
target_link_libraries(ember_sdl_pads PUBLIC ember_neutral SDL3::SDL3-static)

# The Direct3D 9 picture uploader, for a game that draws on Direct3D 9.
ember_library_units("${EMBER_D3D9_ART}" _ember_d3d9_art_units)
add_library(ember_d3d9_art STATIC ${_ember_d3d9_art_units})
target_link_libraries(ember_d3d9_art PUBLIC ember_neutral imgui::imgui)

# The product's package inventory (common/PackageInventory.hxx): a game that
# ships its own package names its file before it adds this folder; without
# one the library compiles SF4 Ember's.
set(EMBER_PACKAGE_INVENTORY "" CACHE FILEPATH "The product's package inventory, in PackageInventory.inc's form (empty: SF4 Ember's)")
if(EMBER_PACKAGE_INVENTORY)
    if(NOT EXISTS "${EMBER_PACKAGE_INVENTORY}")
        message(FATAL_ERROR "EMBER_PACKAGE_INVENTORY names '${EMBER_PACKAGE_INVENTORY}', which does not exist")
    endif()
    target_compile_definitions(ember_neutral PUBLIC "EMBER_PACKAGE_INVENTORY=\"${EMBER_PACKAGE_INVENTORY}\"")
endif()

# Ember's own service (ui/IdentityPanel.hxx SF4E_EMBER_SERVICE): Linked
# accounts, public rooms and rankings use the bridge at this origin. Each game
# has a bridge and database of its own (SFV Ember's: docs/design/SFV_BRIDGE.md),
# apart from SF4 Ember's https://bridge.embernetplay.link, which SF4 Ember's
# own build keeps (sf4e_helper.cmake) and never reads this folder for. The
# game names its origin, as a cache variable, before it adds this folder.
# PUBLIC, so every unit that includes IdentityPanel.hxx sees the same origin.
set(EMBER_SERVICE "" CACHE STRING "Origin of the product's own Ember bridge (required)")
if(NOT EMBER_SERVICE MATCHES "^https?://[a-z0-9.-]+(:[0-9]+)?$")
    message(FATAL_ERROR "ember-library: set EMBER_SERVICE to the product's bridge origin such as https://<host>, got '${EMBER_SERVICE}'")
endif()
target_compile_definitions(ember_neutral PUBLIC "SF4E_EMBER_SERVICE=\"${EMBER_SERVICE}\"")

# The account service (common/ProductIdentity.hxx accountService): the bridge
# that keeps the player's friend list, requests, blocks, appear offline and
# friend code across Ember's games. The default is SF4 Ember's production
# bridge, so one friend list serves every game. The library reads it only from
# the product's table, which the game's own build fills from
# EMBER_ACCOUNT_ORIGIN, handed to it here (SFV Ember's sfve_product defines
# SF4E_ACCOUNT_SERVICE from it). A test build names a staging or local bridge
# here, and an empty value makes EMBER_SERVICE serve both, with friends on
# SFV's own bridge (its kit's FRIENDS=sfv).
set(EMBER_ACCOUNT_SERVICE "https://bridge.embernetplay.link" CACHE STRING
    "Origin of the bridge that keeps the player's friends across Ember's games (empty: EMBER_SERVICE serves both)")
if(EMBER_ACCOUNT_SERVICE AND NOT EMBER_ACCOUNT_SERVICE MATCHES "^https?://[a-z0-9.-]+(:[0-9]+)?$")
    message(FATAL_ERROR "EMBER_ACCOUNT_SERVICE must be an origin such as https://<host>, or empty, got '${EMBER_ACCOUNT_SERVICE}'")
endif()
# The game's own bridge named again is no account service apart.
set(ember_account_service "${EMBER_ACCOUNT_SERVICE}")
if(ember_account_service STREQUAL EMBER_SERVICE)
    set(ember_account_service "")
endif()
set(EMBER_ACCOUNT_ORIGIN "${ember_account_service}" PARENT_SCOPE)

# The runtime (sf4e_runtime), compiled as a game outside this repository builds it, and the
# runtime's test under the fake game (RuntimeCapabilitiesTest) linked against
# it; scripts/probe-x64.ps1 runs the test. It links with nothing of SF4's
# side: the game's language, pick labels, pictures and replay archive are the
# fake game's (section 9 of sfv-ember's EMBER_LIBRARY.md), and so are its catalog
# and its packaged selection files (fake_catalog.cxx, fake_selection.cxx: step 5).
# Only the product identity is still SF4's.
include("${CMAKE_CURRENT_LIST_DIR}/../sf4e_runtime_sources.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../sf4e_product.cmake")
list(FILTER SF4E_RUNTIME_SOURCES INCLUDE REGEX "\\.cxx$")
list(TRANSFORM SF4E_RUNTIME_SOURCES PREPEND "${EMBER_SOURCE_ROOT}/" OUTPUT_VARIABLE _ember_runtime_units)
add_library(ember_runtime STATIC ${_ember_runtime_units})
target_include_directories(ember_runtime PRIVATE "${EMBER_SOURCE_ROOT}/common"
    "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_BINARY_DIR}/generated/identity")
target_link_libraries(ember_runtime PUBLIC ember_neutral
    fmt::fmt ggpo::GGPO imgui::imgui nlohmann_json::nlohmann_json spdlog::spdlog ZLIB::ZLIB
    Kernel32 ws2_32 Shlwapi pathcch shell32 Bcrypt iphlpapi winmm ole32 windowscodecs)

# The test's game (fake_*.cxx: a game adapter, catalog, desync check, pick labels and
# pictures with nothing of SF4's) is compiled into the test alone, so a game
# that links the library defines its own Game() and Catalog() with no second
# one beside them.
add_executable(ember_runtime_test
    "${EMBER_SOURCE_ROOT}/tests/runtime_capabilities_test.cxx"
    "${EMBER_SOURCE_ROOT}/tests/fake_game.cxx"
    "${EMBER_SOURCE_ROOT}/tests/fake_session_verification.cxx"
    "${EMBER_SOURCE_ROOT}/tests/fake_selection.cxx"
    "${EMBER_SOURCE_ROOT}/tests/fake_catalog.cxx")
sf4e_add_product_identity(ember_runtime_test)
target_include_directories(ember_runtime_test PRIVATE "${EMBER_SOURCE_ROOT}/common")
target_link_libraries(ember_runtime_test PRIVATE ember_runtime)

# The launcher and updater programs (launcher.cxx, updater.cxx) and the
# launcher's recovery window, as libraries: a game builds Launcher.exe and
# Updater.exe from them with its product identity, its launch steps
# (launcher/LaunchSteps.hxx), its catalog and its pick labels and pictures,
# as SF4 Ember's build does with its own. They hold each program's entry
# point, so each goes into one executable only.
find_package(CLI11 CONFIG REQUIRED)
set(_ember_launcher_ui ${EMBER_LAUNCHER_UI})
list(FILTER _ember_launcher_ui INCLUDE REGEX "\\.cxx$")
list(TRANSFORM _ember_launcher_ui PREPEND "${EMBER_SOURCE_ROOT}/")
add_library(ember_launcher STATIC "${EMBER_SOURCE_ROOT}/launcher/launcher.cxx" ${_ember_launcher_ui})
target_compile_definitions(ember_launcher PRIVATE UNICODE _UNICODE)
target_include_directories(ember_launcher PRIVATE "${EMBER_SOURCE_ROOT}/common" "${EMBER_SOURCE_ROOT}/launcher"
    "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_BINARY_DIR}/generated/identity")
target_link_libraries(ember_launcher PUBLIC ember_neutral ember_d3d9_art
    CLI11::CLI11 fmt::fmt imgui::imgui nlohmann_json::nlohmann_json spdlog::spdlog ZLIB::ZLIB
    d3d9 dinput8 dxguid shlwapi pathcch version dbghelp bcrypt shell32 ole32 oleaut32 user32 gdi32 ws2_32
    winhttp iphlpapi winmm windowscodecs comctl32
    # The video export's encoder (platform/VideoLinkServe.cxx), which runs in
    # the launcher's own process, loaded only when it is used, as in SF4
    # Ember's build (cmake/sf4e_video.cmake).
    mfplat mfreadwrite mfuuid mmdevapi d3d11 dxgi delayimp)
target_link_options(ember_launcher INTERFACE "/DELAYLOAD:mfplat.dll" "/DELAYLOAD:mfreadwrite.dll"
    "/DELAYLOAD:MMDevAPI.dll" "/DELAYLOAD:d3d11.dll" "/DELAYLOAD:dxgi.dll")
add_library(ember_updater STATIC "${EMBER_SOURCE_ROOT}/launcher/updater.cxx")
target_link_libraries(ember_updater PUBLIC ember_neutral nlohmann_json::nlohmann_json ZLIB::ZLIB
    bcrypt pathcch shell32 comctl32 user32)

# clang-cl (the cross build, cmake/cross) raises warnings under /W4 that
# MSVC's /W4 does not, and the library builds with /WX. Those that fire in the
# library's own files are turned off by name on its targets, after /W4 (a
# target's options come after its folder's); MSVC builds see none of this.
# Each is a style point of the library's code: a braced initializer for a
# struct with more members, a signed value compared with size_t, a variable
# only assigned, an unused private field or function, initializers not in
# declaration order, a range-for copying a JSON value, missing braces around
# a sub-aggregate, a statement indented as if it were inside the line above,
# and && mixed with || without parentheses.
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    foreach(_target ember_neutral ember_runtime ember_sdl_pads ember_d3d9_art ember_launcher ember_updater ember_runtime_test)
        target_compile_options(${_target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:-Wno-missing-field-initializers;-Wno-sign-compare;-Wno-unused-but-set-variable;-Wno-unused-private-field;-Wno-unused-function;-Wno-reorder-ctor;-Wno-range-loop-construct;-Wno-missing-braces;-Wno-misleading-indentation;-Wno-logical-op-parentheses>")
    endforeach()
endif()
