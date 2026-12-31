cmake_minimum_required(VERSION 3.19)

if(NOT DEFINED QTMUSIC_SOURCE_DIR)
    message(FATAL_ERROR "QTMUSIC_SOURCE_DIR is required")
endif()

cmake_path(ABSOLUTE_PATH QTMUSIC_SOURCE_DIR
           NORMALIZE
           OUTPUT_VARIABLE project_root)

function(assert_tree_no_match relative_root pattern)
    cmake_path(ABSOLUTE_PATH relative_root
               BASE_DIRECTORY "${project_root}"
               NORMALIZE
               OUTPUT_VARIABLE search_root)
    file(GLOB_RECURSE candidate_files LIST_DIRECTORIES false
         "${search_root}/*")
    # These are binary art / archives. Do not copy animation data into CMake
    # strings for a source-code check. Keep unknown file types in scope.
    list(FILTER candidate_files EXCLUDE REGEX "[.](png|apng|gif|webp|jpe?g|ico|7z|zip|mp4|woff2?|ttf)$")
    foreach(candidate IN LISTS candidate_files)
        file(READ "${candidate}" contents)
        if(contents MATCHES "${pattern}")
            file(RELATIVE_PATH matching_file "${project_root}" "${candidate}")
            string(REPLACE "\\" "/" matching_file "${matching_file}")
            message(FATAL_ERROR
                    "Forbidden architecture pattern '${pattern}' in ${matching_file}")
        endif()
    endforeach()
endfunction()

function(assert_file_no_match relative_path pattern)
    cmake_path(ABSOLUTE_PATH relative_path
               BASE_DIRECTORY "${project_root}"
               NORMALIZE
               OUTPUT_VARIABLE candidate)
    if(NOT EXISTS "${candidate}")
        return()
    endif()
    file(READ "${candidate}" contents)
    if(contents MATCHES "${pattern}")
        file(RELATIVE_PATH matching_file "${project_root}" "${candidate}")
        string(REPLACE "\\" "/" matching_file "${matching_file}")
        message(FATAL_ERROR
                "Forbidden architecture pattern '${pattern}' in ${matching_file}")
    endif()
endfunction()

assert_tree_no_match(
    "plugins"
    "CREATE[ \\t\\r\\n]+TABLE[ \\t\\r\\n]+IF[ \\t\\r\\n]+NOT[ \\t\\r\\n]+EXISTS[ \\t\\r\\n]+inbox_messages")
assert_tree_no_match(
    "QtMusicServerFastify/src/modules"
    "userForToken\\(")
assert_tree_no_match(
    "QtMusicServerFastify/src/modules"
    "query[^;]*user_id")
assert_file_no_match("authsession.cpp" "auth/token")
assert_file_no_match("interface/IHttpClientManager.h" "setToken")
assert_file_no_match("plugincore.cpp" "Authorization")

function(assert_plugin_default relative_path expected_id expected_enabled)
    set(path "${project_root}/${relative_path}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "Missing plugin metadata: ${relative_path}")
    endif()

    file(READ "${path}" metadata_json)
    string(JSON plugin_id ERROR_VARIABLE id_error
           GET "${metadata_json}" id)
    string(JSON default_enabled ERROR_VARIABLE enabled_error
           GET "${metadata_json}" defaultEnabled)
    if(id_error OR enabled_error)
        message(FATAL_ERROR "Invalid plugin metadata: ${relative_path}")
    endif()
    if(NOT plugin_id STREQUAL expected_id)
        message(FATAL_ERROR
                "Unexpected plugin id in ${relative_path}: ${plugin_id}")
    endif()
    if(NOT "${default_enabled}" STREQUAL "${expected_enabled}")
        message(FATAL_ERROR
                "Unexpected default activation for ${plugin_id}: ${default_enabled}")
    endif()
endfunction()

assert_plugin_default(
    "plugins/online_music/onlinemusicplugin.json"
    "qt_music.online_music" ON)
assert_plugin_default(
    "plugins/upload/uploadplugin.json"
    "qt_music.upload" ON)
assert_plugin_default(
    "plugins/mailbox/mailboxplugin.json"
    "qt_music.mailbox" ON)
assert_plugin_default(
    "plugins/admin/adminplugin.json"
    "qt_music.admin" ON)

# Prune the top-level output / SDK trees before recursion. In development
# these can contain hundreds of thousands of generated files.
file(GLOB root_entries RELATIVE "${project_root}" "${project_root}/*")
file(GLOB lifecycle_sources LIST_DIRECTORIES false
     "${project_root}/*.cpp" "${project_root}/*.h")
foreach(entry IN LISTS root_entries)
    if(IS_DIRECTORY "${project_root}/${entry}" AND
       NOT entry MATCHES "^(build|output|tests|VLC|Thired-party|QtMusicServerFastify|[.]git)$")
        file(GLOB_RECURSE sources LIST_DIRECTORIES false
             "${project_root}/${entry}/*.cpp" "${project_root}/${entry}/*.h")
        list(APPEND lifecycle_sources ${sources})
    endif()
endforeach()
list(FILTER lifecycle_sources EXCLUDE REGEX "/(build|tests|VLC|Thired-party|QtMusicServerFastify|[.]git)/")
list(SORT lifecycle_sources)
set(production_cpp ${lifecycle_sources})
list(FILTER production_cpp INCLUDE REGEX "[.]cpp$")

set(playback_coordinator_constructions 0)
set(media_cache_gateway_constructions 0)
set(media_cache_gateway_files "")
set(legacy_ddl_files "")
set(library_reconcile_call_files "")

foreach(source IN LISTS production_cpp)
    file(READ "${source}" contents)
    file(RELATIVE_PATH relative_path "${project_root}" "${source}")
    string(REPLACE "\\" "/" relative_path "${relative_path}")

    string(REGEX MATCHALL
           "new[ \t\r\n]+PlaybackCoordinator[ \t\r\n]*\\("
           playback_matches "${contents}")
    list(LENGTH playback_matches playback_count)
    math(EXPR playback_coordinator_constructions
         "${playback_coordinator_constructions} + ${playback_count}")

    string(REGEX MATCHALL
           "new[ \t\r\n]+MediaCacheGateway[ \t\r\n]*\\("
           cache_matches "${contents}")
    list(LENGTH cache_matches cache_count)
    if(cache_count GREATER 0)
        math(EXPR media_cache_gateway_constructions
             "${media_cache_gateway_constructions} + ${cache_count}")
        list(APPEND media_cache_gateway_files "${relative_path}")
    endif()

    if(contents MATCHES "CREATE[ \t\r\n]+TABLE"
       OR contents MATCHES "ALTER[ \t\r\n]+TABLE")
        list(APPEND legacy_ddl_files "${relative_path}")
    endif()

    if(contents MATCHES "->[ \t\r\n]*reconcileRoot[ \t\r\n]*\\(")
        list(APPEND library_reconcile_call_files "${relative_path}")
    endif()
endforeach()

if(NOT playback_coordinator_constructions EQUAL 1)
    message(FATAL_ERROR
            "Expected one production PlaybackCoordinator construction, found ${playback_coordinator_constructions}")
endif()

set(allowed_media_cache_gateway_files
    "lan_connection/lanmvclient.cpp"
    "playbackcoordinatorruntime.cpp")
list(SORT media_cache_gateway_files)
if(NOT media_cache_gateway_constructions EQUAL 2
   OR NOT media_cache_gateway_files STREQUAL allowed_media_cache_gateway_files)
    message(FATAL_ERROR
            "MediaCacheGateway ownership escaped the audio/MV runtimes: ${media_cache_gateway_files}")
endif()

set(allowed_legacy_ddl_files
    "library_core/libraryschema.cpp"
    "library_core/musicplaylistcommands.cpp"
    "media_cache/cacheindex.cpp"
    "music_assistant/chathistorystore.cpp"
    "playback_state/playbackstatestore.cpp"
    "playlist_module/playliststore.cpp"
    "qtmusic_library.cpp"
    "task_core/usertaskstore.cpp")
list(SORT legacy_ddl_files)
list(SORT allowed_legacy_ddl_files)
if(NOT legacy_ddl_files STREQUAL allowed_legacy_ddl_files)
    message(FATAL_ERROR
            "Legacy SQL DDL locations changed. Expected '${allowed_legacy_ddl_files}', found '${legacy_ddl_files}'")
endif()

if(NOT library_reconcile_call_files STREQUAL
       "task_core/usertaskexecutor.cpp")
    message(FATAL_ERROR
            "Library reconciliation escaped its scan controller: ${library_reconcile_call_files}")
endif()

file(GLOB_RECURSE server_typescript LIST_DIRECTORIES false
     "${project_root}/QtMusicServerFastify/src/*.ts")
set(server_ddl_files "")
foreach(source IN LISTS server_typescript)
    file(READ "${source}" contents)
    if(contents MATCHES "CREATE[ \t\r\n]+TABLE"
       OR contents MATCHES "ALTER[ \t\r\n]+TABLE")
        file(RELATIVE_PATH relative_path "${project_root}" "${source}")
        string(REPLACE "\\" "/" relative_path "${relative_path}")
        list(APPEND server_ddl_files "${relative_path}")
    endif()
endforeach()

if(NOT server_ddl_files STREQUAL
       "QtMusicServerFastify/src/catalog/sqlite/sqliteMediaCatalogRepository.ts;QtMusicServerFastify/src/modules/representations/sqliteRepresentationRepository.ts;QtMusicServerFastify/src/security/sqlite/sqliteDeviceRepository.ts;QtMusicServerFastify/src/storage/mysql/schema.ts")
    message(FATAL_ERROR
            "Server SQL DDL escaped its frozen schema file: ${server_ddl_files}")
endif()

file(READ "${project_root}/main.cpp" main_contents)
string(FIND "${main_contents}"
       "UserDataBootstrap userDataBootstrap"
       user_data_bootstrap_position)
string(FIND "${main_contents}" "LibraryCore libraryCore" library_core_position)
string(FIND "${main_contents}" "libraryCore.open" library_open_position)
string(FIND "${main_contents}"
       "QtMusic w(activeLibraryCore,"
       main_window_position)
if(user_data_bootstrap_position EQUAL -1
   OR library_core_position EQUAL -1
   OR library_open_position EQUAL -1
   OR main_window_position EQUAL -1
   OR NOT user_data_bootstrap_position LESS library_core_position
   OR NOT library_core_position LESS library_open_position
   OR NOT library_open_position LESS main_window_position)
    message(FATAL_ERROR
            "UserDataBootstrap and LibraryCore must open before the QtMusic window")
endif()

set(legacy_write_gate_files
    "music.cpp"
    "musiclist.cpp"
    "qtmusic_library.cpp"
    "playlist_module/playliststore.cpp")
foreach(relative_path IN LISTS legacy_write_gate_files)
    file(READ "${project_root}/${relative_path}" contents)
    if(NOT contents MATCHES "UserDataRuntimeContext")
        message(FATAL_ERROR
                "Legacy database writer has no recovery-mode gate: ${relative_path}")
    endif()
endforeach()

file(READ "${project_root}/CMakeLists.txt" cmake_contents)
file(READ "${project_root}/cmake/QtMusicCore.cmake" shared_core_contents)
string(APPEND cmake_contents "\n${shared_core_contents}")
string(REGEX MATCHALL "QtMusicUserDataCore" user_data_core_references
       "${cmake_contents}")
list(LENGTH user_data_core_references user_data_core_reference_count)
if(user_data_core_reference_count LESS 6)
    message(FATAL_ERROR
            "QtMusicUserDataCore is not registered and shared by its host/plugin/test owners")
endif()

string(REGEX MATCHALL "QtMusicLibraryCore" library_core_references
       "${cmake_contents}")
list(LENGTH library_core_references library_core_reference_count)
if(library_core_reference_count LESS 4)
    message(FATAL_ERROR
            "QtMusicLibraryCore is not registered and shared by host/test owners")
endif()

string(REGEX MATCHALL "QtMusicUserTaskCore" user_task_core_references
       "${cmake_contents}")
list(LENGTH user_task_core_references user_task_core_reference_count)
if(user_task_core_reference_count LESS 4)
    message(FATAL_ERROR
            "QtMusicUserTaskCore is not registered and shared by host/test owners")
endif()

file(READ "${project_root}/downloadruntime.cpp" download_runtime_contents)
if(download_runtime_contents MATCHES "QNetworkAccessManager"
   OR download_runtime_contents MATCHES "QNetworkReply"
   OR download_runtime_contents MATCHES "bearerToken"
   OR download_runtime_contents MATCHES "Authorization")
    message(FATAL_ERROR
            "DownloadRuntime bypassed the host cache or credential boundary")
endif()

file(READ "${project_root}/plugins/playlist/playlistplugin.cpp" playlist_plugin_contents)
if(NOT playlist_plugin_contents MATCHES "PluginCapabilities::PlaylistLibrary")
    message(FATAL_ERROR
            "Playlist plugin no longer consumes the host LibraryCore capability")
endif()

file(GLOB_RECURSE lan_plugin_files LIST_DIRECTORIES false
     "${project_root}/plugins/lan_library/*")
set(lan_plugin_contents "")
foreach(source IN LISTS lan_plugin_files)
    file(READ "${source}" contents)
    string(APPEND lan_plugin_contents "\n${contents}")
endforeach()

if(lan_plugin_contents MATCHES "QNetworkAccessManager"
   OR lan_plugin_contents MATCHES "QNetworkReply"
   OR lan_plugin_contents MATCHES "PlaybackCoordinator"
   OR lan_plugin_contents MATCHES "MediaCacheGateway"
   OR lan_plugin_contents MATCHES "TranscodeAdapter"
   OR lan_plugin_contents MATCHES "[Ff][Ff][Mm][Pp][Ee][Gg]"
   OR lan_plugin_contents MATCHES "CREATE[ \t\r\n]+TABLE"
   OR lan_plugin_contents MATCHES "ALTER[ \t\r\n]+TABLE"
   OR lan_plugin_contents MATCHES "bearerToken"
   OR lan_plugin_contents MATCHES "Authorization"
   OR lan_plugin_contents MATCHES "libvlc")
    message(FATAL_ERROR
            "LAN library plugin bypassed a host-owned infrastructure boundary")
endif()

if(NOT lan_plugin_contents MATCHES "PluginCapabilities::LanLibrary"
   OR NOT lan_plugin_contents MATCHES "hostMediaActions")
    message(FATAL_ERROR
            "LAN library plugin no longer consumes the LAN and media-action host capabilities")
endif()

set(lan_acceptance_files
    "tests/lan_connection/lan_server_process.h"
    "tests/lan_connection/lan_server_process.cpp"
    "tests/lan_connection/tst_lanconnectionintegration.cpp"
    "QtMusicServerFastify/scripts/smokeLanConnection.ts")
foreach(relative_path IN LISTS lan_acceptance_files)
    if(NOT EXISTS "${project_root}/${relative_path}")
        message(FATAL_ERROR
                "LAN independent-process acceptance asset is missing: ${relative_path}")
    endif()
endforeach()

if(NOT EXISTS "${project_root}/QtMusicServerFastify/scripts/smokeTranscoding.ts"
   OR NOT EXISTS "${project_root}/tests/lan_connection/tst_lanrepresentationresolution.cpp")
    message(FATAL_ERROR
            "Media representation smoke or client resolution contract is missing")
endif()

if(NOT cmake_contents MATCHES "QtMusicLanConnectionIntegrationTest")
    message(FATAL_ERROR
            "LAN independent-process acceptance test is no longer registered with CTest")
endif()

file(READ "${project_root}/QtMusicServerFastify/package.json" server_package_json)
string(JSON lan_smoke_command ERROR_VARIABLE lan_smoke_error
       GET "${server_package_json}" scripts "smoke:lan")
if(lan_smoke_error OR NOT lan_smoke_command STREQUAL
                         "tsx scripts/smokeLanConnection.ts")
    message(FATAL_ERROR
            "Server package no longer exposes the expected smoke:lan acceptance command")
endif()

string(JSON transcode_smoke_command ERROR_VARIABLE transcode_smoke_error
       GET "${server_package_json}" scripts "smoke:transcoding")
if(transcode_smoke_error OR NOT transcode_smoke_command STREQUAL
                              "tsx scripts/smokeTranscoding.ts")
    message(FATAL_ERROR
            "Server package no longer exposes the expected smoke:transcoding command")
endif()

file(READ "${project_root}/pluginmanager.h" manager_header)
if(NOT manager_header MATCHES "resolvedCapabilities"
   OR NOT manager_header MATCHES "failedSourceDigest"
   OR NOT manager_header MATCHES "pluginDiagnosticsChanged")
    message(FATAL_ERROR "Plugin manager lifecycle diagnostics are incomplete")
endif()
file(GLOB_RECURSE plugin_sources "${project_root}/plugins/*.cpp" "${project_root}/plugins/*.h")
set(supervisor_owners 0)
foreach(source IN LISTS lifecycle_sources)
    file(READ "${source}" contents)
    if(source IN_LIST plugin_sources AND contents MATCHES "PluginLifecycleSupervisor")
        message(FATAL_ERROR "Plugin must not own or access the lifecycle supervisor: ${source}")
    endif()
    if(contents MATCHES "new[ \t\r\n]+PluginLifecycleSupervisor"
       AND NOT source STREQUAL "${project_root}/pluginmanager.cpp")
        message(FATAL_ERROR "Only PluginManager may construct the lifecycle supervisor: ${source}")
    endif()
    if(contents MATCHES "new[ \t\r\n]+PluginLifecycleSupervisor")
        math(EXPR supervisor_owners "${supervisor_owners} + 1")
    endif()
endforeach()
if(NOT supervisor_owners EQUAL 1)
    message(FATAL_ERROR "Expected one lifecycle supervisor owner")
endif()
string(FIND "${cmake_contents}" "add_library(\${target} MODULE \${QTMUSIC_LAN_PLUGIN_SOURCES})" fixture_source_use)
string(FIND "${cmake_contents}" "add_library(QtMusicLanLibraryPlugin SHARED\n    \${QTMUSIC_LAN_PLUGIN_SOURCES}" production_source_use)
if(fixture_source_use LESS 0 OR production_source_use LESS 0)
    message(FATAL_ERROR "LAN upgrade fixtures must share the production plugin sources")
endif()
message(STATUS "QtMusic execution baseline check passed")
