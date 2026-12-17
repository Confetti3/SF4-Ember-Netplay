# The tests of the game libraries and the application, registered after every
# library they link exists (CMakeLists.txt includes this file near its end).
# The registration helpers and the labels are in sf4e_tests.cmake.
if(NOT BUILD_TESTING)
    return()
endif()
sf4e_add_unit_test(NAME CheckpointTransfer SOURCES "src/tests/checkpoint_transfer_test.cxx" STD 17 LIBS nlohmann_json::nlohmann_json bcrypt)
sf4e_add_unit_test(NAME RoomLoadWindow SOURCES "src/tests/room_load_window_test.cxx" STD 17 LIBS nlohmann_json::nlohmann_json LABELS room)
# Includes nlohmann/json, found after sf4e_core_tests.cmake.
sf4e_add_unit_test(NAME TrainingRemoteProtocol SOURCES "src/tests/training_remote_protocol_test.cxx" STD 17
    LIBS nlohmann_json::nlohmann_json LABELS training)
sf4e_add_unit_test(NAME QuickChatPad SOURCES "src/tests/quick_chat_pad_test.cxx" STD 17 TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME HudLayout SOURCES "src/tests/hud_layout_test.cxx" STD 17 LIBS sf4e_hud_layout TIMEOUT 15 LABELS training)
if(WIN32)
    sf4e_add_unit_test(NAME HudBundleCheck SOURCES "src/tests/hud_bundle_check_test.cxx"
        STD 17 LIBS sf4e_hud_bundle_check ZLIB::ZLIB TIMEOUT 30)
    sf4e_add_unit_test(NAME GameThemeGuard SOURCES "src/tests/game_theme_guard_test.cxx"
        STD 17 LIBS sf4e_game_theme_guard TIMEOUT 15)
    sf4e_add_unit_test(NAME TrainingRemoteHud SOURCES "src/tests/training_remote_hud_test.cxx" "src/training/RemoteHud.cxx" STD 17
        LIBS sf4e_hud_layout sf4e_game_themes sf4e_durable_file TIMEOUT 15 LABELS training)
endif()
sf4e_add_unit_test(NAME TrainingCameraRig SOURCES "src/tests/training_camera_rig_test.cxx" STD 17
    LIBS nlohmann_json::nlohmann_json $<$<PLATFORM_ID:Windows>:sf4e_durable_file> LABELS training)
sf4e_add_unit_test(NAME ComboFile SOURCES "src/tests/combo_file_test.cxx" STD 17 LIBS nlohmann_json::nlohmann_json LABELS training)
sf4e_add_unit_test(NAME ComboStore SOURCES "src/tests/combo_store_test.cxx" STD 17
    LIBS nlohmann_json::nlohmann_json $<$<PLATFORM_ID:Windows>:sf4e_durable_file> LABELS training)
sf4e_add_unit_test(NAME ReplayFiles SOURCES "src/tests/replay_files_test.cxx" STD 17
    LIBS nlohmann_json::nlohmann_json $<$<PLATFORM_ID:Windows>:sf4e_durable_file> TIMEOUT 15 LABELS replay)

sf4e_add_unit_test(NAME SteamAccounts SOURCES src/tests/steam_accounts_test.cxx src/common/SteamAccounts.cxx src/common/SteamKeyValues.cxx STD 17 TIMEOUT 15 LABELS replay)

# Links Sidecar's own crash record, so the test runs the production handler.
# It needs spdlog and GGPO, so it stays out of the core-only build.
add_executable(HeapCorruptionCaptureTest "src/tests/heap_corruption_capture_test.cxx" "src/sf4e/sf4e__CrashDiagnostics.cxx" "src/sf4e/sf4e__ImportPatch.cxx")
target_compile_features(HeapCorruptionCaptureTest PRIVATE cxx_std_17)
target_link_libraries(HeapCorruptionCaptureTest PRIVATE sf4e_product spdlog::spdlog ggpo::GGPO "dbghelp" "psapi" "shlwapi")
add_test(NAME HeapCorruptionCapture COMMAND HeapCorruptionCaptureTest)
add_test(NAME HeapCheckSettings COMMAND HeapCorruptionCaptureTest heap-check-settings)
add_test(NAME HeapCheckEnvironment COMMAND HeapCorruptionCaptureTest heap-check-environment)
set_tests_properties(HeapCorruptionCapture PROPERTIES TIMEOUT 90)
sf4e_test_labels(LABELS unit TESTS HeapCorruptionCapture HeapCheckSettings HeapCheckEnvironment)

sf4e_add_unit_test(NAME SteamId SOURCES "src/tests/steam_id_test.cxx" TIMEOUT 15)
sf4e_add_unit_test(NAME SteamAdapter SOURCES "src/tests/steam_adapter_test.cxx" LIBS sf4e_steam TIMEOUT 15)

sf4e_add_unit_test(NAME RoomMessageQueue SOURCES "src/tests/room_message_queue_test.cxx" LIBS sf4e_room_model LABELS room)
sf4e_add_unit_test(NAME EvictedEffects SOURCES "src/tests/evicted_effects_test.cxx" LIBS sf4e_room_model STD 17 LABELS room)
sf4e_add_unit_test(NAME MatchResultOutbox SOURCES "src/tests/match_result_outbox_test.cxx" LIBS sf4e_netplay_core sf4e_room_model TIMEOUT 15 LABELS room)
sf4e_add_unit_test(NAME ParkedIntent SOURCES "src/tests/parked_intent_test.cxx" TIMEOUT 15)

sf4e_add_unit_test(NAME DiscordPresence SOURCES src/tests/discord_presence_test.cxx LIBS sf4e_room_model LABELS room)
include(ExternalProject)
include("${CMAKE_SOURCE_DIR}/cmake/sf4e_x64_subbuild.cmake")
sf4e_x64_subbuild_args(fixture_x64_args "${CMAKE_BINARY_DIR}/discord-bridge-fixture")
ExternalProject_Add(DiscordBridgeFixture
    BUILD_ALWAYS TRUE
    SOURCE_DIR "${CMAKE_SOURCE_DIR}/src/tests/discord-fixture"
    BINARY_DIR "${CMAKE_BINARY_DIR}/discord-bridge-fixture"
    ${fixture_x64_args}
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config Release
    INSTALL_COMMAND "")
add_executable(DiscordBridgeTest src/tests/discord_bridge_test.cxx)
target_link_libraries(DiscordBridgeTest PRIVATE sf4e_product sf4e_helper_platform advapi32)
add_dependencies(DiscordBridgeTest DiscordBridgeFixture)
add_test(NAME DiscordBridge COMMAND DiscordBridgeTest "${CMAKE_BINARY_DIR}/discord-bridge-fixture/Release/DiscordBridgeFixture.exe")
set_tests_properties(DiscordBridge PROPERTIES TIMEOUT 30)
sf4e_test_labels(LABELS discord TESTS DiscordBridge)
# Manual live-Discord check; never part of unattended CTest runs.
add_executable(DiscordSmokeTest src/tests/discord_smoke_test.cxx)
target_link_libraries(DiscordSmokeTest PRIVATE sf4e_product sf4e_helper_platform nlohmann_json::nlohmann_json)

sf4e_add_unit_test(NAME RoomAuthority SOURCES "src/tests/room_authority_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomDelayLimits SOURCES "src/tests/room_delay_limits_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomSnapshot SOURCES "src/tests/room_snapshot_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomSteamProfile SOURCES "src/tests/room_steam_profile_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomCountry SOURCES "src/tests/room_country_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
# Members' missing stages under catalogs the test defines from the fake game's
# (fake_catalog.cxx): one whose copies can lack stages and SF4's rule, whose
# cannot. It must not link sf4e_catalog, so it is registered by hand.
add_executable(RoomMissingStagesTest "src/tests/room_missing_stages_test.cxx" "src/tests/fake_catalog.cxx")
target_link_libraries(RoomMissingStagesTest PRIVATE sf4e_product sf4e_room_model sf4e_selection)
add_test(NAME RoomMissingStages COMMAND RoomMissingStagesTest)
set_tests_properties(RoomMissingStages PROPERTIES TIMEOUT 30)
sf4e_test_labels(LABELS unit room TESTS RoomMissingStages)
sf4e_add_unit_test(NAME RoomQuickChat SOURCES "src/tests/room_quick_chat_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomSets SOURCES "src/tests/room_sets_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomTableCount SOURCES "src/tests/room_table_count_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomWiredOnly SOURCES "src/tests/room_wired_only_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomPingRule SOURCES "src/tests/room_ping_rule_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomTinyFighters SOURCES "src/tests/room_tiny_fighters_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomSkipScenes SOURCES "src/tests/room_skip_scenes_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomBannedStages SOURCES "src/tests/room_banned_stages_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomFriendsHidden SOURCES "src/tests/room_friends_hidden_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomArcade SOURCES "src/tests/room_arcade_test.cxx" LIBS sf4e_room_model LABELS room)
sf4e_add_unit_test(NAME RoomTournament SOURCES "src/tests/room_tournament_test.cxx" LIBS sf4e_room_model LABELS room)
sf4e_add_unit_test(NAME TournamentPlay SOURCES "src/tests/tournament_play_test.cxx" LIBS sf4e_tournament_play LABELS room)
sf4e_add_unit_test(NAME IdentityEvents SOURCES "src/tests/identity_events_test.cxx" "src/session/IdentityEvents.cxx"
    LIBS nlohmann_json::nlohmann_json STD 17 LABELS room)
sf4e_add_unit_test(NAME WatchPlay SOURCES "src/tests/watch_play_test.cxx" LIBS sf4e_watch_play LABELS room)
sf4e_add_unit_test(NAME RoomWatch SOURCES "src/tests/room_watch_test.cxx" LIBS sf4e_room_model LABELS room)
sf4e_add_unit_test(NAME RoomFollow SOURCES "src/tests/room_follow_test.cxx" LIBS sf4e_room_model LABELS room)
sf4e_add_unit_test(NAME PublicRoomFilter SOURCES "src/tests/public_room_filter_test.cxx" LIBS sf4e_room_model STD 17 LABELS room)
sf4e_add_unit_test(NAME QuickJoinFit SOURCES "src/tests/quick_join_fit_test.cxx" LIBS sf4e_room_model STD 17 LABELS room)
sf4e_add_unit_test(NAME RankingRequests SOURCES "src/tests/ranking_requests_test.cxx" STD 17)
sf4e_add_unit_test(NAME LevelRequests SOURCES "src/tests/level_requests_test.cxx" STD 17)
sf4e_add_unit_test(NAME PrivateGames SOURCES "src/tests/private_games_test.cxx" LIBS sf4e_room_model nlohmann_json::nlohmann_json STD 17 LABELS room)
sf4e_add_unit_test(NAME Awards SOURCES "src/tests/awards_test.cxx" STD 17)
sf4e_add_unit_test(NAME CardRequests SOURCES "src/tests/card_requests_test.cxx" STD 17)
sf4e_add_unit_test(NAME ArchiveRequests SOURCES "src/tests/archive_requests_test.cxx" "src/session/TournamentAnswers.cxx" "src/session/ArchiveAnswers.cxx"
    LIBS sf4e_tournament_play sf4e_watch_play nlohmann_json::nlohmann_json STD 17 LABELS replay)
sf4e_add_unit_test(NAME ArchiveSets SOURCES "src/tests/archive_sets_test.cxx" STD 17 LABELS ui replay)
sf4e_add_unit_test(NAME BridgeFlights SOURCES "src/tests/bridge_flights_test.cxx" LIBS sf4e_tournament_play sf4e_watch_play nlohmann_json::nlohmann_json STD 17)
sf4e_add_unit_test(NAME FriendRequests SOURCES "src/tests/friend_requests_test.cxx" LIBS sf4e_room_model nlohmann_json::nlohmann_json STD 17)
sf4e_add_unit_test(NAME PlayerReports SOURCES "src/tests/player_reports_test.cxx" LIBS sf4e_room_model STD 17 LABELS room)
sf4e_add_unit_test(NAME SteamProofs SOURCES "src/tests/steam_proofs_test.cxx" "src/session/TournamentAnswers.cxx"
    LIBS sf4e_room_model sf4e_tournament_play sf4e_watch_play nlohmann_json::nlohmann_json STD 17 LABELS room)
sf4e_add_unit_test(NAME FriendVisits SOURCES "src/tests/friend_visits_test.cxx" STD 17)
sf4e_add_unit_test(NAME AccountRoutes SOURCES "src/tests/account_routes_test.cxx" LIBS sf4e_room_model nlohmann_json::nlohmann_json STD 17)
sf4e_add_unit_test(NAME FriendPresence SOURCES "src/tests/friend_presence_test.cxx" LIBS sf4e_room_model nlohmann_json::nlohmann_json STD 17 LABELS room)
sf4e_add_unit_test(NAME FriendsAnswers SOURCES "src/tests/friends_answers_test.cxx" "src/session/SocialAnswers.cxx" "src/session/TournamentAnswers.cxx"
    LIBS sf4e_room_model sf4e_tournament_play sf4e_watch_play nlohmann_json::nlohmann_json STD 17 LABELS room)
sf4e_add_unit_test(NAME ProfileAnswers SOURCES "src/tests/profile_answers_test.cxx" "src/session/TournamentAnswers.cxx" "src/session/LevelsAnswers.cxx"
    LIBS sf4e_tournament_play sf4e_watch_play nlohmann_json::nlohmann_json STD 17 LABELS room)
sf4e_add_unit_test(NAME Profiles SOURCES "src/tests/profiles_test.cxx" LIBS sf4e_room_model nlohmann_json::nlohmann_json STD 17 LABELS room)
sf4e_add_unit_test(NAME LevelsAnswers SOURCES "src/tests/levels_answers_test.cxx" "src/session/TournamentAnswers.cxx" "src/session/LevelsAnswers.cxx"
    LIBS sf4e_tournament_play sf4e_watch_play nlohmann_json::nlohmann_json LABELS room)
sf4e_add_unit_test(NAME TournamentFuzz SOURCES "src/tests/tournament_fuzz_test.cxx" "src/session/TournamentAnswers.cxx" "src/session/LevelsAnswers.cxx"
    LIBS sf4e_tournament_play sf4e_watch_play nlohmann_json::nlohmann_json TIMEOUT 300 LABELS room)
sf4e_add_unit_test(NAME RoomLifecycle SOURCES "src/tests/room_lifecycle_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomServerOwned SOURCES "src/tests/room_server_owned_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
# Its wire fixtures include the player's preferences as the overlay saves them
# (OverlayPrefs), so it links the game library and saves to a folder of its own.
sf4e_add_unit_test(NAME RoomPrivateGolden SOURCES "src/tests/room_private_golden_test.cxx" STD 17
    LIBS Session sf4e Dimps sf4e_settings sf4e_helper_platform d3d9 TIMEOUT 60 LOCKS ember_runtime LABELS room)
target_compile_definitions(RoomPrivateGoldenTest PRIVATE SF4E_WIRE_FIXTURES="${CMAKE_SOURCE_DIR}/src/tests/fixtures/wire")
sf4e_add_unit_test(NAME RoomSpectatorLock SOURCES "src/tests/room_spectator_lock_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomReadyTimeout SOURCES "src/tests/room_ready_timeout_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME CreatedRules SOURCES "src/tests/created_rules_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME ReadyChime SOURCES "src/tests/ready_chime_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RandomFighter SOURCES "src/tests/random_fighter_test.cxx" LIBS sf4e_room_model sf4e_selection TIMEOUT 15 LABELS room)
sf4e_add_unit_test(NAME TrainingCall SOURCES "src/tests/training_call_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room training)
sf4e_add_unit_test(NAME RoomTrainingFlag SOURCES "src/tests/room_training_flag_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME RoomPostMatchAnswer SOURCES "src/tests/room_post_match_answer_test.cxx" LIBS sf4e_room_model TIMEOUT 30 LABELS room)
add_executable(SessionRecoveryGateTest "src/tests/session_recovery_gate_test.cxx")
target_compile_features(SessionRecoveryGateTest PRIVATE cxx_std_14)
target_link_libraries(SessionRecoveryGateTest PRIVATE sf4e_room_model sf4e_catalog)
if(MSVC)
    target_compile_options(SessionRecoveryGateTest PRIVATE /UNDEBUG)
else()
    target_compile_options(SessionRecoveryGateTest PRIVATE -UNDEBUG)
endif()
add_test(NAME SessionRecoveryGate COMMAND SessionRecoveryGateTest)
sf4e_add_unit_test(NAME CheckpointDecodeWorker SOURCES "src/tests/checkpoint_decode_worker_test.cxx" STD 14 LIBS sf4e_room_model TIMEOUT 30 LABELS room)
sf4e_add_unit_test(NAME SpectatorPolicy SOURCES "src/tests/spectator_policy_test.cxx" LABELS room)
sf4e_add_unit_test(NAME NextBattleRequest SOURCES "src/tests/next_battle_request_test.cxx" STD 14 TIMEOUT 15)
sf4e_add_unit_test(NAME SpectatorSync SOURCES "src/tests/spectator_sync_test.cxx" STD 14 LIBS sf4e_room_model TIMEOUT 15 LABELS room)
sf4e_add_unit_test(NAME GameDisplayConfig SOURCES "src/tests/game_display_config_test.cxx" STD 17)
sf4e_add_unit_test(NAME FrameRateWindow SOURCES "src/tests/frame_rate_window_test.cxx" STD 17)
sf4e_add_unit_test(NAME RenderStreamCheck SOURCES "src/tests/render_stream_check_test.cxx" STD 17)
sf4e_add_unit_test(NAME ExportSoundClock SOURCES "src/tests/export_sound_clock_test.cxx" STD 17)
sf4e_add_unit_test(NAME UltraMusic SOURCES "src/tests/ultra_music_test.cxx" STD 17 LABELS training)

sf4e_add_unit_test(NAME SelectionValue SOURCES "src/tests/selection_value_test.cxx" LIBS nlohmann_json::nlohmann_json TIMEOUT 15)
sf4e_add_unit_test(NAME NativeLoadFacts SOURCES "src/tests/native_load_facts_test.cxx" LIBS nlohmann_json::nlohmann_json STD 17 TIMEOUT 15)
sf4e_add_unit_test(NAME MoveNotation SOURCES "src/tests/move_notation_test.cxx" STD 14 LIBS nlohmann_json::nlohmann_json TIMEOUT 15)
sf4e_add_unit_test(NAME HitBoxes SOURCES "src/tests/hit_boxes_test.cxx" STD 14 TIMEOUT 15)
sf4e_add_unit_test(NAME HitboxOverlay SOURCES "src/tests/hitbox_overlay_test.cxx" STD 14 TIMEOUT 15)
sf4e_add_unit_test(NAME BacFile SOURCES "src/tests/bac_file_test.cxx" STD 14 TIMEOUT 15)
sf4e_add_unit_test(NAME GameFiles SOURCES "src/tests/game_files_test.cxx" STD 17 TIMEOUT 15 LABELS training)
sf4e_add_unit_test(NAME PracticeSettings SOURCES "src/tests/practice_settings_test.cxx" STD 14 LIBS nlohmann_json::nlohmann_json TIMEOUT 15)
sf4e_add_unit_test(NAME TrainingDummyControl SOURCES "src/tests/training_dummy_control_test.cxx" STD 14 LIBS nlohmann_json::nlohmann_json LABELS training)

# imgui for the glyph ranges the catalog coverage check reads, headers only.
add_executable(LocalizationTest "src/tests/localization_test.cxx")
target_link_libraries(LocalizationTest PRIVATE sf4e_product sf4e_localization imgui::imgui)
# EmbeddedFonts.hxx: coverage is checked against the font bytes that ship.
target_include_directories(LocalizationTest PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_test(NAME Localization COMMAND LocalizationTest "${CMAKE_SOURCE_DIR}")
sf4e_add_unit_test(NAME GameLanguage SOURCES "src/tests/game_language_test.cxx" LIBS sf4e_localization TIMEOUT 15)
# The country table against the flag atlas, its index, the catalogs and the
# package inventory, and the copies a build stages beside Sidecar.dll.
add_executable(CountriesTest "src/tests/countries_test.cxx")
target_link_libraries(CountriesTest PRIVATE sf4e_product sf4e_localization nlohmann_json::nlohmann_json)
add_test(NAME Countries COMMAND CountriesTest "${CMAKE_SOURCE_DIR}" "$<TARGET_FILE_DIR:Sidecar>")
# The areas: their table, neighbours and the saved choice.
sf4e_add_unit_test(NAME Area SOURCES "src/tests/area_test.cxx" TIMEOUT 15)

sf4e_add_unit_test(NAME MenuMusic SOURCES "src/tests/menu_music_test.cxx" LIBS sf4e_selection STD 17 TIMEOUT 15)
sf4e_add_unit_test(NAME MenuReload SOURCES "src/tests/menu_reload_test.cxx" STD 17 TIMEOUT 15)
# The music player's one list of the game's tracks.
sf4e_add_unit_test(NAME MusicCatalog SOURCES "src/tests/music_catalog_test.cxx" LIBS sf4e_selection TIMEOUT 15)
sf4e_add_unit_test(NAME MusicPlan SOURCES "src/tests/music_plan_test.cxx" LIBS sf4e_selection TIMEOUT 15)
sf4e_add_unit_test(NAME PanelViews SOURCES "src/tests/panel_views_test.cxx" LABELS ui TIMEOUT 15)
# Ember's own voice: the MP3 reader and what pauses the game's music meanwhile.
sf4e_add_unit_test(NAME MusicOwnPlay SOURCES "src/tests/music_own_play_test.cxx" "src/common/Mp3.cxx" LIBS sf4e_selection STD 17 TIMEOUT 60)
target_compile_definitions(MusicOwnPlayTest PRIVATE "SF4E_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\"")
sf4e_add_unit_test(NAME MusicMove SOURCES "src/tests/music_move_test.cxx" LIBS sf4e_selection STD 17 TIMEOUT 15)
# The own music folder: what is found in it, own ids, My mix with them, and the plan picking them.
sf4e_add_unit_test(NAME MusicFolder SOURCES "src/tests/music_folder_test.cxx" "src/common/MusicFolder.cxx" LIBS sf4e_selection nlohmann_json::nlohmann_json STD 17 TIMEOUT 15)
# The phone remote's Music tab: what it reads and the orders it takes.
sf4e_add_unit_test(NAME RemoteMusic SOURCES "src/tests/remote_music_test.cxx" STD 17 LIBS sf4e_selection nlohmann_json::nlohmann_json LABELS training TIMEOUT 15)

# It takes 2 s alone. Its saves are flushed writes, which take up to ten
# times as long while other tests and builds use the disk.
sf4e_add_unit_test(NAME SettingsStore SOURCES "src/tests/settings_store_test.cxx" LIBS sf4e_settings sf4e_durable_file TIMEOUT 60)
# A read that fails is tried again and writes nothing before one succeeds; a setting that cannot be read
# keeps the file's value; a damaged file is kept aside.
sf4e_add_unit_test(NAME SavedSettings SOURCES "src/tests/saved_settings_test.cxx" LIBS sf4e_ui sf4e_settings sf4e_durable_file STD 17 TIMEOUT 60)
sf4e_add_unit_test(NAME MusicChoicesStore SOURCES "src/tests/music_choices_store_test.cxx" LIBS sf4e_settings sf4e_durable_file TIMEOUT 60)
# Each interface preference loads on its own: a wrong-typed value costs only its own setting.
sf4e_add_unit_test(NAME PlayerPreferencesLoad SOURCES "src/tests/player_preferences_load_test.cxx" LIBS sf4e_settings TIMEOUT 15)
sf4e_add_unit_test(NAME RoomDefaultsPing SOURCES "src/tests/room_defaults_ping_test.cxx" LIBS sf4e_settings STD 17 TIMEOUT 30)
sf4e_add_unit_test(NAME RoomDefaultsTeams SOURCES "src/tests/room_defaults_teams_test.cxx" LIBS sf4e_settings STD 17 TIMEOUT 30)
sf4e_add_unit_test(NAME PublicRoomFilterJson SOURCES "src/tests/public_room_filter_json_test.cxx" LIBS sf4e_settings sf4e_durable_file TIMEOUT 60)
sf4e_add_unit_test(NAME UiPreferencesStore SOURCES "src/tests/ui_preferences_store_test.cxx" LIBS sf4e_settings)
sf4e_add_unit_test(NAME RecordingFileStore SOURCES "src/tests/recording_file_store_test.cxx" LIBS sf4e_settings sf4e_durable_file TIMEOUT 60)

sf4e_add_unit_test(NAME ProblemReport SOURCES "src/tests/problem_report_test.cxx" LIBS sf4e_problem_report TIMEOUT 30)
# A desync's report (docs/design/DESYNC_REPORTS.md): the spool, the courier against a loopback intake and the products'
# reports-on default. The files are the library's, which SFV Ember and SFxT Ember build; SF4 Ember's own build compiles
# them for this test alone.
sf4e_add_unit_test(NAME DesyncCourier SOURCES "src/tests/desync_courier_test.cxx" "src/platform/DesyncReport.cxx"
    "src/platform/DesyncSpool.cxx" "src/platform/DesyncCourier.cxx" "src/platform/ReportsDefault.cxx"
    LIBS sf4e_app_services sf4e_common sf4e_settings ws2_32 TIMEOUT 60)

# The scenario fragments' non-template parts compile on their own; the
# scenarios still run in the order ui_render_test.cxx calls them.
add_executable(UiRenderTest "src/tests/ui_render_test.cxx" "src/tests/ui_render_match_hud.cxx" "src/tests/ui_render_overlay.cxx" "src/ui/lab/UiLabSocial.cxx")
target_compile_definitions(UiRenderTest PRIVATE SF4E_TEST_ASSET_ROOT="${CMAKE_SOURCE_DIR}/assets/selection")
sf4e_add_unit_test(NAME ControllerNavigation SOURCES src/tests/controller_navigation_test.cxx src/tests/controller_navigation_home_test.cxx src/tests/menu_dialog_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME MenuButtons SOURCES src/tests/menu_buttons_test.cxx LIBS sf4e_ui Dimps sf4e_settings STD 17 LABELS ui)
sf4e_add_unit_test(NAME GamepadPrompts SOURCES src/tests/gamepad_prompts_test.cxx LIBS sf4e_ui STD 17 LABELS ui)
sf4e_add_unit_test(NAME ButtonLayout SOURCES src/tests/button_layout_test.cxx LIBS sf4e_settings STD 17)
sf4e_add_unit_test(NAME PadSetup SOURCES src/tests/pad_setup_test.cxx STD 17)
sf4e_add_unit_test(NAME PadSetupMapping SOURCES src/tests/pad_setup_mapping_test.cxx LIBS SDL3::SDL3-static sf4e_settings STD 17)
sf4e_add_unit_test(NAME GamepadSlots SOURCES src/tests/gamepad_slots_test.cxx STD 17)
sf4e_add_unit_test(NAME GamepadRumble SOURCES src/tests/gamepad_rumble_test.cxx STD 17)
sf4e_add_unit_test(NAME ControllersScreen SOURCES src/tests/controllers_screen_test.cxx LIBS sf4e_ui STD 17 LABELS ui)
sf4e_add_unit_test(NAME GamepadSlotsImportPatch SOURCES src/tests/import_patch_test.cxx src/sf4e/sf4e__ImportPatch.cxx STD 17)
sf4e_add_unit_test(NAME DirectInputFilter SOURCES src/tests/directinput_filter_test.cxx LIBS sf4e dxguid STD 17)
sf4e_add_unit_test(NAME ShellJourney SOURCES src/tests/shell_journey_test.cxx src/tests/shell_replay_journey_test.cxx
    src/tests/shell_room_journey_test.cxx src/tests/shell_timing_journey_test.cxx src/tests/shell_follow_journey_test.cxx src/tests/shell_selection_journey_test.cxx
    src/tests/shell_chat_journey_test.cxx src/tests/shell_training_journey_test.cxx src/tests/shell_prompt_journey_test.cxx src/tests/shell_controller_journey_test.cxx src/tests/shell_button_layout_journey_test.cxx
    src/tests/shell_feedback_journey_test.cxx src/tests/shell_selector_journey_test.cxx src/tests/shell_update_journey_test.cxx src/tests/shell_settings_journey_test.cxx
    src/tests/shell_wired_only_journey_test.cxx src/tests/shell_archive_journey_test.cxx
    LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui)
target_compile_definitions(ShellJourneyTest PRIVATE SF4E_CHAT_FILTER_CASES="${CMAKE_SOURCE_DIR}/assets/chat-filter/cases.txt")
# The shell's product rules (Branding::roomFacesArePicks, answersFromInput):
# ProductRules under SF4 Ember's identity, where they are off, and
# ProductRulesOn under a product that turns them on, whose Product() links
# ahead of SF4 Ember's (as UiLabProduct's does).
sf4e_add_unit_test(NAME ProductRules SOURCES src/tests/product_rules_journey_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME ProductRulesOn SOURCES src/tests/product_rules_journey_test.cxx src/tests/product_rules_product.cxx
    LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
# SF4 Ember's mark, as sf4e_product embeds it (sf4e_embed_brand_mark).
target_include_directories(ProductRulesOnTest PRIVATE "${CMAKE_BINARY_DIR}/generated/product")
# A pick's lineup on screen (docs/design/TEAM_SEAT.md): TeamSeat under SF4's
# catalog, whose pick is one fighter and whose seats, rows and captions are as
# they were; TeamSeatOn under a catalog whose pick is a team of two
# (team_seat_catalog.cxx, whose Catalog() links ahead of SF4's) and the
# product whose room faces are picks, as SFxT Ember's are.
sf4e_add_unit_test(NAME TeamSeat SOURCES src/tests/team_seat_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME TeamSeatOn SOURCES src/tests/team_seat_test.cxx src/tests/team_seat_catalog.cxx src/tests/product_rules_product.cxx
    LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
target_include_directories(TeamSeatOnTest PRIVATE "${CMAKE_BINARY_DIR}/generated/product")
# Create's Teams row (create_teams_journey_test.cxx), built as TeamSeat is: under SF4's catalog, which plays no pairs
# (no row), and under the team catalog, whose game plays them (1v1 / 2v2, and what 2v2 needs).
sf4e_add_unit_test(NAME CreateTeams SOURCES src/tests/create_teams_journey_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME CreateTeamsOn SOURCES src/tests/create_teams_journey_test.cxx src/tests/team_seat_catalog.cxx src/tests/product_rules_product.cxx
    LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
target_include_directories(CreateTeamsOnTest PRIVATE "${CMAKE_BINARY_DIR}/generated/product")
# A seat's payload (docs/design/SEAT_PAYLOAD.md) under the team catalog, whose seats
# carry SFxT's colours: its wire form, the authority's checks and every member's match data.
sf4e_add_unit_test(NAME SeatPayload SOURCES src/tests/seat_payload_test.cxx src/tests/team_seat_catalog.cxx STD 17
    LIBS Session sf4e Dimps "d3d9" TIMEOUT 60 LABELS room)
# Tables of pairs (docs/design/PAIR_TABLES.md) under the team catalog, whose game plays them: the room's seats, Ready
# for four and the pair rule, the result and the leave, the wire, and four fighters through the session server.
sf4e_add_unit_test(NAME RoomPairTables SOURCES src/tests/room_pair_tables_test.cxx src/tests/team_seat_catalog.cxx STD 17
    LIBS Session sf4e Dimps "d3d9" TIMEOUT 60 LABELS room)
# The units floor of a team game's Arcade and King of the hill rooms (docs/design/ARCADE_TEAMS.md), under the
# team catalog and the product whose room faces are picks, as TeamSeatOn: where Sit down is offered against the
# room authority's own seating, the rows and presses, and the board as drawn.
sf4e_add_unit_test(NAME RoomArcadeUnits SOURCES src/tests/room_arcade_units_test.cxx src/tests/team_seat_catalog.cxx src/tests/product_rules_product.cxx
    LIBS sf4e_room_model sf4e_ui Dimps TIMEOUT 120 LABELS ui room)
target_include_directories(RoomArcadeUnitsTest PRIVATE "${CMAKE_BINARY_DIR}/generated/product")
sf4e_add_unit_test(NAME IdentityJourney SOURCES src/tests/identity_journey_test.cxx src/tests/discord_connect_journey_test.cxx
    src/tests/builtin_service_journey_test.cxx src/tests/sign_in_site_journey_test.cxx
    LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME WatchJourney SOURCES src/tests/watch_journey_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME PublicRoomsJourney SOURCES src/tests/public_rooms_journey_test.cxx src/tests/public_rooms_setup_journey_test.cxx src/tests/public_rooms_filter_journey_test.cxx
    src/tests/public_rooms_moderation_journey_test.cxx
    LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME RankingsJourney SOURCES src/tests/rankings_journey_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME ProfileJourney SOURCES src/tests/profile_journey_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME RoomPanelNavigation SOURCES src/tests/room_panel_navigation_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME ThemeAtlasReset SOURCES src/tests/theme_atlas_reset_test.cxx LIBS sf4e_ui TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME TableCardShape SOURCES src/tests/table_card_shape_test.cxx TIMEOUT 15 LABELS ui room)
sf4e_add_unit_test(NAME WatchedMatchExit SOURCES src/tests/watched_match_exit_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME LatencyMark SOURCES src/tests/latency_mark_test.cxx LIBS sf4e_ui Dimps TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME ReplayScreenText SOURCES src/tests/replay_screen_text_test.cxx LIBS sf4e_ui Dimps TIMEOUT 15 LABELS ui replay)
sf4e_add_unit_test(NAME NetworkFeedback SOURCES src/tests/network_feedback_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME NativeSelectionAvailability SOURCES src/tests/native_selection_availability_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME WineBuiltin SOURCES src/tests/wine_builtin_test.cxx STD 17)
sf4e_add_unit_test(NAME Win32Cursor SOURCES src/tests/win32_cursor_test.cxx LIBS sf4e_ui LABELS ui)
sf4e_add_unit_test(NAME CountryPicker SOURCES src/tests/country_picker_test.cxx LIBS sf4e_ui TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME V2Layout SOURCES src/tests/v2_layout_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME NameLine SOURCES src/tests/name_line_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME LevelMark SOURCES src/tests/level_mark_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME Inflate SOURCES src/tests/inflate_test.cxx LIBS ZLIB::ZLIB TIMEOUT 15)
sf4e_add_unit_test(NAME GameLettering SOURCES src/tests/game_lettering_test.cxx LIBS sf4e_game_lettering TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME PlayerCard SOURCES src/tests/player_card_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME CardEdit SOURCES src/tests/card_edit_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME FriendsPanel SOURCES src/tests/friends_panel_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME PlayerPage SOURCES src/tests/player_page_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME Notifications SOURCES src/tests/notifications_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME DiscordLink SOURCES src/tests/discord_link_test.cxx STD 17 TIMEOUT 15)
sf4e_add_unit_test(NAME FriendsJourney SOURCES src/tests/friends_journey_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui)
sf4e_add_unit_test(NAME RoomFriendsJourney SOURCES src/tests/room_friends_journey_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME RoomReportJourney SOURCES src/tests/room_report_journey_test.cxx LIBS sf4e_ui Dimps TIMEOUT 30 LABELS ui room)
sf4e_add_unit_test(NAME RoomPoints SOURCES src/tests/room_points_test.cxx LIBS sf4e_ui TIMEOUT 15 LABELS ui room)
sf4e_add_unit_test(NAME AppearanceGrid SOURCES src/tests/appearance_grid_test.cxx TIMEOUT 15 LABELS ui)
sf4e_add_unit_test(NAME MenuSpeech SOURCES src/tests/menu_speech_test.cxx LIBS sf4e_localization STD 17 LABELS ui)
sf4e_add_unit_test(NAME SpeechLinux SOURCES src/tests/speech_linux_test.cxx STD 17)
sf4e_add_unit_test(NAME SpeechWine SOURCES src/tests/speech_wine_test.cxx LIBS sf4e_ui STD 17 SKIP_RETURN_CODE 77)
# The relay runs on the player's Linux host, so its own test needs a Python 3; skipped without one.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME SpeechRelay COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/src/tests/speech_relay_test.py" "${CMAKE_SOURCE_DIR}/src/platform/speech_relay.py")
    sf4e_test_labels(LABELS ui TESTS SpeechRelay)
    # The frame data the phone remote shows: its shape and numbers that cannot be right (docs/development/FRAME_DATA.md).
    add_test(NAME FrameData COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/framedata/validate.py" "${CMAKE_SOURCE_DIR}/assets/framedata/usf4.json")
    add_test(NAME FrameDataScripts COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/src/tests/framedata_scripts_test.py" "${CMAKE_SOURCE_DIR}/scripts/framedata")
    add_test(NAME RemotePage COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/src/tests/remote_page_test.py" "${CMAKE_SOURCE_DIR}/src/training/RemotePage.hxx" "${CMAKE_SOURCE_DIR}/assets/framedata/usf4.json")
    # Needs node; skipped without one.
    add_test(NAME RemotePageSyntax COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/src/tests/remote_page_test.py" "${CMAKE_SOURCE_DIR}/src/training/RemotePage.hxx" --syntax)
    set_tests_properties(RemotePageSyntax PROPERTIES SKIP_RETURN_CODE 77)
    sf4e_test_labels(LABELS training TESTS FrameData FrameDataScripts RemotePage RemotePageSyntax)
endif()
target_link_libraries(UiRenderTest PRIVATE sf4e_product sf4e_catalog sf4e_ui "d3d9" "dbghelp" "psapi")
# The UI lab (src/ui/lab/UiLab.cxx): the shell in a window of its own, for working on layouts.
add_executable(UiLab WIN32 "src/ui/lab/UiLab.cxx" "src/ui/lab/UiLabFixtures.cxx" "src/ui/lab/UiLabSocial.cxx")
target_compile_definitions(UiLab PRIVATE SF4E_LAB_ASSET_ROOT="${CMAKE_SOURCE_DIR}/assets/selection")
target_link_libraries(UiLab PRIVATE sf4e_product sf4e_catalog sf4e_ui "d3d9" "xinput" "shell32")
# The same lab as another product draws it (SFV Ember's look, from its own
# checkout): SF4E_LAB_PRODUCT_SOURCE is that product's identity source (its
# Product(), which links ahead of SF4 Ember's) and SF4E_LAB_PRODUCT_MARK its
# 128 x 128 RGBA mark. Off unless both are set; SF4 Ember's lab is unchanged.
set(SF4E_LAB_PRODUCT_SOURCE "" CACHE FILEPATH "Another product's identity source for UiLabProduct")
set(SF4E_LAB_PRODUCT_MARK "" CACHE FILEPATH "That product's 128x128 RGBA mark")
# The folder UiLabProduct reads its pictures from (its selection art; the menu
# ground, input glyphs and flags are read from its siblings). Empty: SF4 Ember's
# assets/selection. A folder with no fighter pictures draws the shell's
# placeholder, so a product whose art comes from its game never shows SF4's.
set(SF4E_LAB_PRODUCT_ASSET_ROOT "" CACHE PATH "The product's assets/selection folder for UiLabProduct")
if(SF4E_LAB_PRODUCT_SOURCE AND SF4E_LAB_PRODUCT_MARK)
    add_executable(UiLabProduct WIN32 "src/ui/lab/UiLab.cxx" "src/ui/lab/UiLabFixtures.cxx" "src/ui/lab/UiLabSocial.cxx" "${SF4E_LAB_PRODUCT_SOURCE}")
    set(sf4e_lab_product_assets "${CMAKE_SOURCE_DIR}/assets/selection")
    if(SF4E_LAB_PRODUCT_ASSET_ROOT)
        set(sf4e_lab_product_assets "${SF4E_LAB_PRODUCT_ASSET_ROOT}")
    endif()
    target_compile_definitions(UiLabProduct PRIVATE SF4E_LAB_ASSET_ROOT="${sf4e_lab_product_assets}")
    sf4e_hex_bytes("${SF4E_LAB_PRODUCT_MARK}" lab_mark_bytes)
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/generated/lab-product/EmbeddedBrand.hxx" CONTENT
        "#pragma once\nnamespace sf4e { namespace ui { namespace brand {\nconstexpr int Size = 128;\nstatic const unsigned char Pixels[] = {\n${lab_mark_bytes}\n};\n} } }\n")
    target_include_directories(UiLabProduct PRIVATE "${CMAKE_BINARY_DIR}/generated/lab-product" "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(UiLabProduct PRIVATE sf4e_catalog sf4e_ui "d3d9" "xinput" "shell32")
endif()
add_test(NAME UiRender COMMAND UiRenderTest)
# Each sweep takes under a minute with the GPU transforming vertices. The
# budgets cover an adapter without hardware transform, where the CPU does
# it and a sweep takes several minutes.
set_tests_properties(UiRender PROPERTIES TIMEOUT 600)
# Each translation at three sizes, in three runs of a third of the languages
# each. One process rebuilding the atlas texture for every language at every
# size ran the D3D9 driver out of this 32-bit process's address space (each new
# texture size leaves a reservation behind), and no run nears its timeout as
# languages are added.
set(SF4E_UI_RENDER_LOCALE_SHARDS 3)
set(SF4E_UI_RENDER_LOCALE_TESTS)
foreach(shard RANGE 1 ${SF4E_UI_RENDER_LOCALE_SHARDS})
    add_test(NAME UiRenderLocales${shard} COMMAND UiRenderTest)
    set_tests_properties(UiRenderLocales${shard} PROPERTIES TIMEOUT 600
        ENVIRONMENT "SF4E_UI_RENDER_LOCALES=translations:${shard}/${SF4E_UI_RENDER_LOCALE_SHARDS}")
    list(APPEND SF4E_UI_RENDER_LOCALE_TESTS UiRenderLocales${shard})
endforeach()
# The atlas rebuild on its own: every language and scale within the atlas
# budget, then random player text through many rebuilds.
add_test(NAME UiRenderAtlas COMMAND UiRenderTest)
set_tests_properties(UiRenderAtlas PROPERTIES TIMEOUT 300 ENVIRONMENT "SF4E_UI_RENDER_ATLAS_STRESS=150")
# Every fighter's costume and color galleries with the packaged previews,
# English at one size. No game folder: a portrait falls back to the
# original costume's first color, and the game's Random stage tile is not
# checked. A folder in place of "-" keeps each page.
add_test(NAME UiRenderGallery COMMAND UiRenderTest - "${CMAKE_BINARY_DIR}/no-game" "${CMAKE_SOURCE_DIR}/assets/selection")
set_tests_properties(UiRenderGallery PROPERTIES TIMEOUT 600 ENVIRONMENT "SF4E_UI_RENDER_GALLERY=1;SF4E_UI_RENDER_QUICK=1")
# The team seat's shots (ui_render_team_seat.hxx): the render check built with
# the team catalog and that product, which shoots those and nothing else. A
# folder in place of "-" keeps them.
add_executable(UiRenderTeamTest "src/tests/ui_render_test.cxx" "src/tests/ui_render_match_hud.cxx" "src/tests/ui_render_overlay.cxx" "src/ui/lab/UiLabSocial.cxx"
    "src/tests/team_seat_catalog.cxx" "src/tests/product_rules_product.cxx")
target_compile_definitions(UiRenderTeamTest PRIVATE SF4E_TEST_ASSET_ROOT="${CMAKE_SOURCE_DIR}/assets/selection")
target_include_directories(UiRenderTeamTest PRIVATE "${CMAKE_BINARY_DIR}/generated/product")
target_link_libraries(UiRenderTeamTest PRIVATE sf4e_product sf4e_catalog sf4e_ui "d3d9" "dbghelp" "psapi")
add_test(NAME UiRenderTeam COMMAND UiRenderTeamTest)
set_tests_properties(UiRenderTeam PROPERTIES TIMEOUT 300)
add_executable(SelectionArtTest src/tests/selection_art_test.cxx)
target_compile_definitions(SelectionArtTest PRIVATE SF4E_TEST_ASSET_ROOT="${CMAKE_SOURCE_DIR}/assets/selection")
target_link_libraries(SelectionArtTest PRIVATE sf4e_product sf4e_ui ZLIB::ZLIB "d3d9")
add_test(NAME SelectionArt COMMAND SelectionArtTest)
set_tests_properties(SelectionArt PROPERTIES TIMEOUT 60)

sf4e_add_unit_test(NAME NetworkLink SOURCES "src/tests/network_link_test.cxx" LIBS sf4e_common TIMEOUT 30)
sf4e_add_unit_test(NAME HttpPostCancel SOURCES "src/tests/http_post_cancel_test.cxx" STD 17 LIBS sf4e_common ws2_32 TIMEOUT 60)
sf4e_add_unit_test(NAME HttpUpdateMetadata SOURCES "src/tests/http_update_metadata_test.cxx" STD 17 LIBS sf4e_common ws2_32 TIMEOUT 60)

sf4e_add_unit_test(NAME SessionClientTransport SOURCES "src/tests/session_client_transport_test.cxx" STD 17 LIBS Session sf4e Dimps "d3d9" LABELS room)
sf4e_add_unit_test(NAME IrohMatchSession SOURCES "src/tests/iroh_match_session_test.cxx" STD 17 LIBS Session sf4e Dimps "d3d9" LABELS room)
sf4e_add_unit_test(NAME SpectatorRuntime SOURCES "src/tests/spectator_runtime_test.cxx" STD 17 LIBS Session sf4e sf4e_localization Dimps "d3d9" LOCKS ember_runtime LABELS room)
sf4e_add_unit_test(NAME RandomFighterRuntime SOURCES "src/tests/random_fighter_runtime_test.cxx" STD 17 LIBS Session sf4e sf4e_localization Dimps "d3d9" LOCKS ember_runtime LABELS room)
sf4e_add_unit_test(NAME RoomCloseCause SOURCES "src/tests/room_close_cause_test.cxx" STD 17 LIBS Session sf4e sf4e_localization Dimps "d3d9" LOCKS ember_runtime LABELS room)
sf4e_add_unit_test(NAME MatchStripTeams SOURCES "src/tests/match_strip_teams_test.cxx" STD 17 LIBS Session sf4e sf4e_localization Dimps "d3d9" LABELS room)
sf4e_add_unit_test(NAME MatchProblem SOURCES "src/tests/match_problem_test.cxx" STD 17 LIBS Session sf4e Dimps "d3d9")
add_executable(AbortNoticeTest "src/tests/abort_notice_test.cxx")
target_compile_features(AbortNoticeTest PRIVATE cxx_std_17)
target_link_libraries(AbortNoticeTest PRIVATE sf4e_product sf4e_catalog Session sf4e sf4e_localization Dimps "d3d9")
add_test(NAME AbortNotice COMMAND AbortNoticeTest)
set_tests_properties(AbortNotice PROPERTIES TIMEOUT 15 PASS_REGULAR_EXPRESSION "Abort notice passed")
sf4e_test_locks(AbortNotice loopback_udp_ports)
add_executable(PresentationSnapshotTest "src/tests/presentation_snapshot_test.cxx")
target_compile_features(PresentationSnapshotTest PRIVATE cxx_std_17)
target_link_libraries(PresentationSnapshotTest PRIVATE sf4e_product sf4e_catalog Session sf4e sf4e_localization Dimps "d3d9")
add_test(NAME PresentationSnapshot COMMAND PresentationSnapshotTest)
# Its two-thread check keeps both threads busy for three seconds.
set_tests_properties(PresentationSnapshot PROPERTIES TIMEOUT 30 PROCESSORS 2 PASS_REGULAR_EXPRESSION "Presentation snapshot passed")
sf4e_test_locks(PresentationSnapshot ember_runtime)
# The runtime under a game of its own (fake_game.cxx): what a capability the
# game turns off closes, the join refusal's wording, and the Ready check under
# the fake game's catalog (fake_catalog.cxx: 60 fighters and 100 colours,
# more than SF4 has). It links none of SF4 Ember's hooks, its adapter, the
# engine's or SF4's catalog (sf4e, sf4e_sf4_game, Dimps, sf4e_catalog), so
# the runtime's every call into the game has to go through Game() and
# Catalog(), and the room client's desync check through the test's own
# BattleVerifier (fake_session_verification.cxx). The pick labels and pictures
# are SF4's, which sf4e_ui carries; the x64 library build links the fake
# game's (fake_selection.cxx) in their place.
add_executable(RuntimeCapabilitiesTest "src/tests/runtime_capabilities_test.cxx" "src/tests/fake_game.cxx"
    "src/tests/fake_catalog.cxx" "src/tests/fake_session_verification.cxx"
    # The launcher's link, which the runtime takes at its start; SF4 Ember compiles it into sf4e.
    "src/platform/LaunchLink.cxx")
target_compile_features(RuntimeCapabilitiesTest PRIVATE cxx_std_17)
target_link_libraries(RuntimeCapabilitiesTest PRIVATE sf4e_product sf4e_runtime)
add_test(NAME RuntimeCapabilities COMMAND RuntimeCapabilitiesTest)
set_tests_properties(RuntimeCapabilities PROPERTIES TIMEOUT 60 PASS_REGULAR_EXPRESSION "Runtime capabilities tests passed")
sf4e_test_locks(RuntimeCapabilities ember_runtime)
sf4e_test_labels(LABELS unit room training TESTS RuntimeCapabilities)

sf4e_add_unit_test(NAME SessionServerTransportSelection SOURCES "src/tests/session_server_transport_selection_test.cxx" STD 17 LIBS sf4e_iroh_room LABELS room)
sf4e_add_unit_test(NAME SessionServerTransportBarriers SOURCES "src/tests/session_server_transport_barriers_test.cxx" STD 17 LIBS sf4e_iroh_room LABELS room)
sf4e_add_unit_test(NAME SessionServerTransportTerminal SOURCES "src/tests/session_server_transport_terminal_test.cxx" STD 17 LIBS sf4e_iroh_room LABELS room)
sf4e_add_unit_test(NAME SessionServerTransportCommit SOURCES "src/tests/session_server_transport_commit_test.cxx" STD 17 LIBS sf4e_iroh_room LABELS room)
sf4e_add_unit_test(NAME RoomEffectBurst SOURCES "src/tests/room_effect_burst_test.cxx" STD 17 LIBS sf4e_iroh_room LABELS room)
sf4e_add_unit_test(NAME SessionServerTransportDepartures SOURCES "src/tests/session_server_transport_departures_test.cxx" STD 17 LIBS sf4e_iroh_room LABELS room)
# The room model, the room host's status and the session server under game
# catalogs the test defines itself from the fake game's (fake_catalog.cxx). It
# must not link sf4e_catalog, so it is registered here rather than through
# sf4e_add_unit_test, which links it.
add_executable(CatalogRosterTest "src/tests/catalog_roster_test.cxx" "src/tests/fake_catalog.cxx"
    "server/roomhost/RoomHostStatus.cxx")
target_compile_features(CatalogRosterTest PRIVATE cxx_std_17)
target_link_libraries(CatalogRosterTest PRIVATE sf4e_product sf4e_iroh_room)
add_test(NAME CatalogRoster COMMAND CatalogRosterTest)
set_tests_properties(CatalogRoster PROPERTIES TIMEOUT 30)
sf4e_test_labels(LABELS unit room TESTS CatalogRoster)
sf4e_add_unit_test(NAME SessionServerLatency SOURCES "src/tests/session_server_latency_test.cxx" STD 17 LIBS sf4e_iroh_room LABELS room)
sf4e_add_unit_test(NAME MemberLatency SOURCES "src/tests/member_latency_test.cxx" STD 17 LIBS sf4e_iroh_room LABELS room)
sf4e_add_unit_test(NAME SessionServerModeration SOURCES "src/tests/session_server_moderation_test.cxx" "server/roomhost/RoomHostStatus.cxx"
    LIBS sf4e_session_server LABELS room)
sf4e_add_unit_test(NAME RoomHostConfig SOURCES "src/tests/room_host_config_test.cxx" "server/roomhost/RoomHost.cxx" "server/roomhost/RoomHostStatus.cxx"
    "server/roomhost/RoomHostSf4Catalog.cxx"
    STD 17 LIBS sf4e_iroh_room LABELS room)
sf4e_add_unit_test(NAME SessionServerReadyTimeout SOURCES "src/tests/session_server_ready_timeout_test.cxx" LIBS sf4e_session_server LABELS room)
# The session server's start on a stage a fighter lacks, under catalogs the
# test defines from the fake game's, as RoomMissingStages is.
add_executable(SessionServerMissingStagesTest "src/tests/session_server_missing_stages_test.cxx" "src/tests/fake_catalog.cxx")
target_link_libraries(SessionServerMissingStagesTest PRIVATE sf4e_product sf4e_session_server)
add_test(NAME SessionServerMissingStages COMMAND SessionServerMissingStagesTest)
sf4e_test_labels(LABELS unit room TESTS SessionServerMissingStages)
sf4e_add_unit_test(NAME LowerInputLag SOURCES "src/tests/lower_input_lag_test.cxx" LIBS sf4e_session_server LABELS room)
sf4e_add_unit_test(NAME PracticeRoomProjection SOURCES "src/tests/practice_room_projection_test.cxx" LIBS sf4e_session_server LABELS room)
sf4e_add_unit_test(NAME DelayPolicyProjection SOURCES "src/tests/delay_policy_projection_test.cxx" LIBS sf4e_session_server LABELS room)
sf4e_add_unit_test(NAME SessionServerTournament SOURCES "src/tests/session_server_tournament_test.cxx" LIBS sf4e_session_server LABELS room)
sf4e_add_unit_test(NAME SessionServerWatch SOURCES "src/tests/session_server_watch_test.cxx" LIBS sf4e_session_server ZLIB::ZLIB LABELS room)
# The fixture the helper's own test parses too (rust/sf4-net, service/tests/watch.rs).
target_compile_definitions(SessionServerWatchTest PRIVATE SF4E_TEST_FIXTURES="${CMAKE_SOURCE_DIR}/src/tests/fixtures")
# Explicitly invoked host-cost benchmark; not a CTest (see the source).
add_executable(RoomHostBench "src/tests/room_host_bench.cxx")
target_link_libraries(RoomHostBench PRIVATE sf4e_session_server sf4e_catalog)
sf4e_add_unit_test(NAME GgpoUdpValidation SOURCES "src/tests/ggpo_udp_validation_test.cxx" LIBS ggpo::GGPO "ws2_32" TIMEOUT 15 LOCKS loopback_udp_ports LABELS ggpo)
sf4e_add_unit_test(NAME GgpoInputBits SOURCES "src/tests/ggpo_input_bits_test.cxx" TIMEOUT 15 LABELS ggpo)
add_executable(GgpoSpectatorCapacityTest "src/tests/ggpo_spectator_capacity_test.cxx")
target_link_libraries(GgpoSpectatorCapacityTest PRIVATE ggpo::GGPO "ws2_32")
add_test(NAME GgpoSpectatorCapacity COMMAND GgpoSpectatorCapacityTest)
set_tests_properties(GgpoSpectatorCapacity PROPERTIES TIMEOUT 15 PASS_REGULAR_EXPRESSION "GGPO spectator capacity passed")
sf4e_test_locks(GgpoSpectatorCapacity loopback_udp_ports)
sf4e_add_unit_test(NAME GgpoConfirmedFrame SOURCES "src/tests/ggpo_confirmed_frame_test.cxx" LIBS ggpo::GGPO "ws2_32" TIMEOUT 15 LOCKS loopback_udp_ports LABELS ggpo)
sf4e_add_unit_test(NAME GgpoPendingOutput SOURCES "src/tests/ggpo_pending_output_test.cxx" LIBS ggpo::GGPO "ws2_32" TIMEOUT 120 LOCKS loopback_udp_ports LABELS ggpo)
sf4e_add_unit_test(NAME GgpoInputGap SOURCES "src/tests/ggpo_input_gap_test.cxx" LIBS ggpo::GGPO "ws2_32" TIMEOUT 15 LOCKS loopback_udp_ports LABELS ggpo)
sf4e_add_unit_test(NAME GgpoSendFailure SOURCES "src/tests/ggpo_send_failure_test.cxx" LIBS ggpo::GGPO "ws2_32" TIMEOUT 15 LOCKS loopback_udp_ports LABELS ggpo)
add_executable(GgpoSpectatorHandleControlTest "src/tests/ggpo_spectator_handle_control_test.cxx")
target_link_libraries(GgpoSpectatorHandleControlTest PRIVATE ggpo::GGPO "ws2_32")
add_test(NAME GgpoSpectatorHandleControl COMMAND GgpoSpectatorHandleControlTest)
set_tests_properties(GgpoSpectatorHandleControl PROPERTIES TIMEOUT 15 PASS_REGULAR_EXPRESSION "GGPO spectator handle control passed")
sf4e_test_locks(GgpoSpectatorHandleControl loopback_udp_ports)
sf4e_add_unit_test(NAME GgpoDisconnectBeforeInput SOURCES "src/tests/ggpo_disconnect_before_input_test.cxx" LIBS ggpo::GGPO "ws2_32" TIMEOUT 15 LOCKS loopback_udp_ports LABELS ggpo)
sf4e_add_unit_test(NAME GgpoOutageTolerance SOURCES "src/tests/ggpo_outage_tolerance_test.cxx" LIBS ggpo::GGPO "ws2_32" TIMEOUT 45 LOCKS loopback_udp_ports LABELS ggpo)
sf4e_add_unit_test(NAME GgpoSyncRetry SOURCES "src/tests/ggpo_sync_retry_test.cxx" LIBS ggpo::GGPO "ws2_32" TIMEOUT 45 LOCKS loopback_udp_ports LABELS ggpo)
# Rollback correctness under zero and unequal input delays (docs/validation/ZERO_DELAY_AUDIT.md).
# The arguments are P1 delay, P2 delay, one-way ms, jitter ms, drop every N, frames, input hold
# frames and the corrupt-restore control; the plain run is 0/5 under jitter and loss.
sf4e_add_unit_test(NAME GgpoDelayRollback SOURCES "src/tests/ggpo_delay_rollback_test.cxx" LIBS ggpo::GGPO "ws2_32" "winmm" STD 17 TIMEOUT 50 LOCKS loopback_udp_ports LABELS ggpo)
add_test(NAME GgpoDelayRollbackZeroZero COMMAND GgpoDelayRollbackTest 0 0 20 0 0 300 8)
set_tests_properties(GgpoDelayRollbackZeroZero PROPERTIES TIMEOUT 50)
sf4e_test_locks(GgpoDelayRollbackZeroZero loopback_udp_ports)
add_test(NAME GgpoDelayRollbackZeroOne COMMAND GgpoDelayRollbackTest 0 1 40 30 17 300 1)
set_tests_properties(GgpoDelayRollbackZeroOne PROPERTIES TIMEOUT 50)
sf4e_test_locks(GgpoDelayRollbackZeroOne loopback_udp_ports)
add_test(NAME GgpoDelayRollbackFiveZero COMMAND GgpoDelayRollbackTest 5 0 40 30 17 300 1)
set_tests_properties(GgpoDelayRollbackFiveZero PROPERTIES TIMEOUT 50)
sf4e_test_locks(GgpoDelayRollbackFiveZero loopback_udp_ports)
# The control restores a wrong digest and exits 0 only when every frame was confirmed, a restore
# ran and the digests then disagreed with the oracle.
add_test(NAME GgpoDelayRollbackCorruptRestore COMMAND GgpoDelayRollbackTest 0 0 25 0 0 180 8 1)
set_tests_properties(GgpoDelayRollbackCorruptRestore PROPERTIES TIMEOUT 50)
sf4e_test_locks(GgpoDelayRollbackCorruptRestore loopback_udp_ports)
add_executable(GgpoSpectatorBacklogTest "src/tests/ggpo_spectator_backlog_test.cxx")
target_link_libraries(GgpoSpectatorBacklogTest PRIVATE ggpo::GGPO "ws2_32")
add_test(NAME GgpoSpectatorBacklog COMMAND GgpoSpectatorBacklogTest)
set_tests_properties(GgpoSpectatorBacklog PROPERTIES TIMEOUT 120 PASS_REGULAR_EXPRESSION "GGPO spectator backlog passed")
sf4e_test_locks(GgpoSpectatorBacklog loopback_udp_ports)

sf4e_add_unit_test(NAME RollbackDiagnostics SOURCES "src/tests/rollback_diagnostics_test.cxx" LIBS sf4e_common TIMEOUT 15)
sf4e_add_unit_test(NAME StateHash SOURCES "src/tests/state_hash_test.cxx" TIMEOUT 15)
sf4e_add_unit_test(NAME FrameTrace SOURCES "src/tests/frame_trace_test.cxx" STD 14 TIMEOUT 15)

sf4e_add_unit_test(NAME ApplicationServices SOURCES src/tests/application_services_test.cxx LIBS sf4e_app_services sf4e_replay_files)
sf4e_add_unit_test(NAME UpdatePolicy SOURCES src/tests/update_policy_test.cxx LIBS sf4e_app_services sf4e_settings)
sf4e_add_unit_test(NAME EmberUpdate SOURCES src/tests/ember_update_test.cxx LIBS sf4e_app_services nlohmann_json::nlohmann_json ZLIB::ZLIB)

sf4e_add_unit_test(NAME RecoveryController SOURCES src/tests/recovery_controller_test.cxx LIBS sf4e_recovery TIMEOUT 30 LABELS ui)

sf4e_add_unit_test(NAME GameLocator SOURCES src/tests/game_locator_test.cxx src/launcher/GameLocator.cxx src/common/SteamKeyValues.cxx STD 17 TIMEOUT 15)

sf4e_add_unit_test(NAME OverlayPresentation SOURCES src/tests/overlay_presentation_test.cxx STD 17)
sf4e_add_unit_test(NAME NativeMenuLock SOURCES src/tests/native_menu_lock_test.cxx STD 17)
sf4e_add_unit_test(NAME OverlayReset SOURCES src/tests/overlay_reset_test.cxx LIBS Session sf4e Dimps sf4e_helper_platform d3d9 TIMEOUT 30 LOCKS ember_runtime)
sf4e_add_unit_test(NAME OverlayPadCapture SOURCES src/tests/overlay_pad_capture_test.cxx LIBS Session sf4e Dimps sf4e_helper_platform d3d9 TIMEOUT 30 LOCKS ember_runtime)
sf4e_add_unit_test(NAME OverlayLifecycle SOURCES src/tests/overlay_lifecycle_test.cxx STD 17 TIMEOUT 30)
# Its stress test keeps three threads busy throughout.
set_tests_properties(OverlayLifecycle PROPERTIES PROCESSORS 3)
sf4e_add_unit_test(NAME SoundPoolRestore SOURCES src/tests/sound_pool_restore_test.cxx LIBS Session sf4e Dimps sf4e_helper_platform d3d9 TIMEOUT 15)
sf4e_add_unit_test(NAME ModulePin SOURCES src/tests/module_pin_test.cxx STD 17 LIBS ole32 TIMEOUT 15)
# The COM server the test sweeps, beside the test exe so the test finds it by name.
add_library(ComProbeServer SHARED src/tests/com_probe_server.cxx src/tests/com_probe_server.def)
set_target_properties(ComProbeServer PROPERTIES PREFIX "" RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:ModulePinTest>")
add_dependencies(ModulePinTest ComProbeServer)
# Windows PowerShell 5.1, which runs the package's own scripts on players' PCs. A cross build's CTest cannot find
# it; naming it through env keeps the whole command in CTest's list for scripts/import-build.ps1, which runs these
# tests (label windows_host) on Windows.
if(CMAKE_HOST_WIN32)
    set(SF4E_WINDOWS_POWERSHELL powershell.exe)
else()
    set(SF4E_WINDOWS_POWERSHELL /usr/bin/env powershell.exe)
endif()
sf4e_add_unit_test(NAME PackageInstaller SOURCES src/tests/package_installer_test.cxx LIBS sf4e_package_installer shell32)
add_test(NAME UpdaterDownloadValidation COMMAND ${SF4E_WINDOWS_POWERSHELL} -NoProfile -ExecutionPolicy Bypass -File ${CMAKE_SOURCE_DIR}/scripts/test-updater-download-validation.ps1 -Validator $<TARGET_FILE:PackageInstallerTest>)
# The record the network fixtures print, produced by the same header, is what
# the runner's validator is tested against.
add_executable(NetworkCompletionEmitter src/tests/network_completion_emitter.cxx)
target_compile_features(NetworkCompletionEmitter PRIVATE cxx_std_17)
add_test(NAME NetworkCompletion COMMAND ${SF4E_WINDOWS_POWERSHELL} -NoProfile -ExecutionPolicy Bypass -File ${CMAKE_SOURCE_DIR}/scripts/test-network-completion.ps1 -Emitter $<TARGET_FILE:NetworkCompletionEmitter>)
sf4e_add_unit_test(NAME ProgressWindow SOURCES src/tests/progress_window_test.cxx LIBS comctl32 user32 STD 17 TIMEOUT 30)
sf4e_add_unit_test(NAME UpdaterRun SOURCES src/tests/updater_run_test.cxx LIBS sf4e_updater_run STD 17 TIMEOUT 60)
add_test(NAME UpgradeRecoveryPowerShell COMMAND ${SF4E_WINDOWS_POWERSHELL} -NoProfile -ExecutionPolicy Bypass -File ${CMAKE_SOURCE_DIR}/scripts/test-upgrade-recovery.ps1 -NativeFixture $<TARGET_FILE:PackageInstallerTest>)
set_tests_properties(UpgradeRecoveryPowerShell PROPERTIES TIMEOUT 120)
sf4e_test_locks(UpgradeRecoveryPowerShell ember_processes)

# The tests registered above with add_test, which carry no labels from a helper.
sf4e_test_labels(LABELS unit TESTS Localization Countries AbortNotice PresentationSnapshot
    GgpoSpectatorCapacity GgpoSpectatorHandleControl GgpoSpectatorBacklog GgpoDelayRollbackZeroZero
    GgpoDelayRollbackZeroOne GgpoDelayRollbackFiveZero GgpoDelayRollbackCorruptRestore SessionRecoveryGate)
sf4e_test_labels(LABELS ggpo TESTS GgpoSpectatorCapacity GgpoSpectatorHandleControl GgpoSpectatorBacklog
    GgpoDelayRollbackZeroZero GgpoDelayRollbackZeroOne GgpoDelayRollbackFiveZero GgpoDelayRollbackCorruptRestore)
sf4e_test_labels(LABELS room TESTS SessionRecoveryGate)
sf4e_test_labels(LABELS ui TESTS UiRender ${SF4E_UI_RENDER_LOCALE_TESTS} UiRenderAtlas UiRenderGallery UiRenderTeam SelectionArt)
foreach(test UiRender ${SF4E_UI_RENDER_LOCALE_TESTS} UiRenderAtlas UiRenderGallery UiRenderTeam)
    sf4e_test_locks(${test} d3d9_device)
endforeach()
sf4e_test_labels(LABELS script TESTS UpdaterDownloadValidation NetworkCompletion UpgradeRecoveryPowerShell)

# The publisher's PowerShell suites. They mock git, gh, ssh, scp and WSL and write only under TEMP, so
# nothing here builds or publishes. A receipt with testsPassed proves they ran: Invoke-DefaultTests in
# scripts/BuildProvenance.ps1 refuses a run without them, and the fake CTest in
# scripts/test-build-provenance.ps1 names them. The Nightly scripts need PowerShell 7.
find_program(SF4E_PWSH pwsh REQUIRED)
# Git for Windows' bash.exe for the Bash checks of NightlyPaths: never a WSL launcher that may be first on
# PATH, so it is looked for beside git as Get-EmberGitBash does (scripts/BuildEnvironment.ps1). Set
# SF4E_GIT_BASH to use another; the configure fails without one, as the suite does not skip its Bash checks.
if(NOT SF4E_GIT_BASH)
    if(DEFINED ENV{SF4E_GIT_BASH})
        set(_sf4e_bash "$ENV{SF4E_GIT_BASH}")
    else()
        find_program(SF4E_GIT_EXECUTABLE git)
        set(_sf4e_bash "")
        if(SF4E_GIT_EXECUTABLE)
            get_filename_component(_sf4e_dir "${SF4E_GIT_EXECUTABLE}" DIRECTORY)
            foreach(_level RANGE 3)
                if(EXISTS "${_sf4e_dir}/bin/bash.exe")
                    set(_sf4e_bash "${_sf4e_dir}/bin/bash.exe")
                    break()
                endif()
                get_filename_component(_sf4e_dir "${_sf4e_dir}" DIRECTORY)
            endforeach()
        endif()
    endif()
    if(NOT _sf4e_bash OR NOT EXISTS "${_sf4e_bash}")
        message(FATAL_ERROR "NightlyPaths needs Git for Windows' bash.exe: install Git for Windows or set SF4E_GIT_BASH")
    endif()
    set(SF4E_GIT_BASH "${_sf4e_bash}" CACHE FILEPATH "Git for Windows' bash.exe, for the NightlyPaths test" FORCE)
endif()
foreach(suite "BuildProvenance;test-build-provenance.ps1;300" "NightlyPublication;test-nightly-publication.ps1;600"
        "PackageFiles;test-package-files.ps1;300")
    list(GET suite 0 suite_name)
    list(GET suite 1 suite_script)
    list(GET suite 2 suite_timeout)
    add_test(NAME ${suite_name} COMMAND "${SF4E_PWSH}" -NoProfile -File "scripts/${suite_script}"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    set_tests_properties(${suite_name} PROPERTIES TIMEOUT ${suite_timeout})
endforeach()
add_test(NAME NightlyPaths COMMAND "${SF4E_PWSH}" -NoProfile -File scripts/test-nightly-paths.ps1 -BashPath "${SF4E_GIT_BASH}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(NightlyPaths PROPERTIES TIMEOUT 300)
sf4e_test_labels(LABELS publisher script TESTS BuildProvenance NightlyPublication NightlyPaths PackageFiles)

# Tests that need Windows itself rather than Wine: the publisher's PowerShell suites and the Windows PowerShell
# checks (they test the Windows publishing scripts), and programs whose subject Wine implements differently (file
# access that Windows denies, WinHTTP cancel timing, minidump streams, file names and file locks, Media Foundation's
# encoder, which Wine lacks so the test skips, and COM servers registered per user). On the Linux
# build PC (docs/release/LAPTOP_BUILD.md) build-current.ps1 leaves them out, and scripts/import-build.ps1 runs them on
# the Windows PC against the same programs before anything is packaged; the receipt records both runs.
foreach(test BuildProvenance NightlyPublication NightlyPaths PackageFiles UpdaterDownloadValidation NetworkCompletion
        UpgradeRecoveryPowerShell PackageInstaller HttpPostCancel HttpUpdateMetadata HeapCorruptionCapture GameThemes
        ReplayFiles TrainingRemoteHud VideoEncoder ModulePin)
    if(TEST ${test})
        sf4e_test_labels(LABELS windows_host TESTS ${test})
    endif()
endforeach()
