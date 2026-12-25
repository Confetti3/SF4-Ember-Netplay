# The music player's System media source (src/platform/SystemMedia.hxx): the
# Windows media controls, on a thread of their own. Every Windows Runtime call
# is looked up at run time, so the sidecar still loads on Wine and Proton and
# on a Windows without them. Its model (src/common/SystemMediaModel.hxx) is
# plain code, for the tests.
add_library(sf4e_system_media STATIC "src/platform/SystemMedia.cxx" "src/platform/SystemMedia.hxx" "src/common/SystemMediaModel.hxx")
target_compile_features(sf4e_system_media PUBLIC cxx_std_17)
target_link_libraries(sf4e_system_media PRIVATE spdlog::spdlog windowscodecs ole32)
# The music player's rows for it, which read only the model.
target_sources(sf4e_ui PRIVATE "src/ui/SystemMediaRows.cxx" "src/ui/SystemMediaRows.hxx")
if(BUILD_TESTING)
    # The model with a fake session: no media app is needed.
    sf4e_add_unit_test(NAME SystemMedia SOURCES "src/tests/system_media_test.cxx" STD 17 TIMEOUT 15)
endif()
