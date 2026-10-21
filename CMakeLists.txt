cmake_minimum_required(VERSION 3.19)
project(QtMusic LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets LinguistTools Sql Network)
find_package(Qt6 6.5 QUIET COMPONENTS Multimedia)
option(BUILD_TESTING "Build test targets (requires the local test sources)" OFF)
include(CTest)
if(BUILD_TESTING)
    add_test(
        NAME QtMusicExecutionBaselineCheck
        COMMAND
            "${CMAKE_COMMAND}"
            "-DQTMUSIC_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_execution_baseline.cmake"
    )
endif()
if(BUILD_TESTING)
    find_package(Qt6 6.5 QUIET COMPONENTS Test)
endif()

# Try to find VLC-Qt (wrapper for libVLC). On Windows you may need to install/build VLC-Qt
# and ensure its config file is on CMAKE_PREFIX_PATH or provide paths to the package.
find_package(VLCQt COMPONENTS Core Widgets QUIET)
if(NOT VLCQt_FOUND)
    message(STATUS "VLC-Qt not found via find_package(VLCQt). Will attempt to find libVLC later or you can set CMAKE_PREFIX_PATH to VLC-Qt installation.")
endif()

qt_standard_project_setup()

# Ensure auto-generation of ui_*.h files and moc files
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

add_library(QtMusicMusicCommandCore STATIC
    music_commands/musiccommandexecutor.h
    music_commands/musiccommandparser.cpp
    music_commands/musiccommandcatalog.cpp
    music_commands/musiccommandruntime.cpp
    music_commands/musiccommandjournal.cpp
    music_commands/musiccommandclient.cpp
    music_commands/videocommandexecutor.cpp
    music_commands/videocommandexecutor.h
    interface/IMvPlayerService.h
)
target_link_libraries(QtMusicMusicCommandCore PUBLIC Qt::Core)
target_include_directories(QtMusicMusicCommandCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(QtMusicMusicCommandCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(QtMusicMusicCommandCore PRIVATE /utf-8)
endif()
if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicMusicCommandParserTest tests/music_commands/tst_musiccommandparser.cpp)
    target_link_libraries(QtMusicMusicCommandParserTest PRIVATE QtMusicMusicCommandCore Qt::Test)
    add_test(NAME QtMusicMusicCommandParserTest COMMAND QtMusicMusicCommandParserTest)
    qt_add_executable(QtMusicMusicCommandRuntimeTest tests/music_commands/tst_musiccommandruntime.cpp)
    target_link_libraries(QtMusicMusicCommandRuntimeTest PRIVATE QtMusicMusicCommandCore Qt::Test)
    add_test(NAME QtMusicMusicCommandRuntimeTest COMMAND QtMusicMusicCommandRuntimeTest)
    qt_add_executable(QtMusicVideoCommandExecutorTest tests/music_commands/tst_videocommandexecutor.cpp)
    target_link_libraries(QtMusicVideoCommandExecutorTest PRIVATE QtMusicMusicCommandCore Qt::Test)
    add_test(NAME QtMusicVideoCommandExecutorTest COMMAND QtMusicVideoCommandExecutorTest)
    if(MSVC)
        target_compile_options(QtMusicMusicCommandParserTest PRIVATE /utf-8)
        target_compile_options(QtMusicMusicCommandRuntimeTest PRIVATE /utf-8)
        target_compile_options(QtMusicVideoCommandExecutorTest PRIVATE /utf-8)
    endif()
endif()

add_library(QtMusicAssistantChatCore STATIC
    music_assistant/assistantchatruntime.cpp music_assistant/assistantchatruntime.h
    music_assistant/chathistorystore.cpp music_assistant/chathistorystore.h
    music_assistant/assistant.qrc)
target_link_libraries(QtMusicAssistantChatCore PUBLIC QtMusicMusicCommandCore Qt::Network Qt::Sql)
target_include_directories(QtMusicAssistantChatCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(QtMusicAssistantChatCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(QtMusicAssistantChatCore PRIVATE /utf-8)
endif()
if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicAssistantChatTest tests/music_assistant/tst_assistantchat.cpp)
    target_link_libraries(QtMusicAssistantChatTest PRIVATE QtMusicAssistantChatCore Qt::Test)
    if(MSVC)
        target_compile_options(QtMusicAssistantChatTest PRIVATE /utf-8)
    endif()
    add_test(NAME QtMusicAssistantChatTest COMMAND QtMusicAssistantChatTest)
endif()

add_library(QtMusicUserDataCore STATIC
    user_data/userdatabootstrap.cpp
    user_data/userdatabootstrap.h
    user_data/userdatatypes.h
    user_data/userdataruntimecontext.cpp
    user_data/userdataruntimecontext.h
)

target_link_libraries(QtMusicUserDataCore
    PUBLIC
        Qt::Core
        Qt::Sql
)

target_include_directories(QtMusicUserDataCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

set_target_properties(QtMusicUserDataCore PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

add_library(QtMusicLanConnectionCore STATIC
    lan_connection/lanconnectiontypes.h
    lan_connection/lancatalogclient.cpp
    lan_connection/lancatalogclient.h
    lan_connection/lancredentialstore.cpp
    lan_connection/lancredentialstore.h
    lan_connection/landiscoverysource.h
    lan_connection/manualdiscoverysource.cpp
    lan_connection/manualdiscoverysource.h
    lan_connection/windowsdnssdsource.cpp
    lan_connection/windowsdnssdsource.h
    lan_connection/lanconnectionservice.cpp
    lan_connection/lanconnectionservice.h
    lan_connection/pinnedrequestpolicy.cpp
    lan_connection/pinnedrequestpolicy.h
    interface/ILanConnectionService.h
)

target_link_libraries(QtMusicLanConnectionCore
    PUBLIC Qt::Core Qt::Network
)
if(WIN32)
    target_link_libraries(QtMusicLanConnectionCore PRIVATE Crypt32 Dnsapi)
endif()
target_include_directories(QtMusicLanConnectionCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(QtMusicLanConnectionCore PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(QtMusicAccountSyncCore STATIC
    account_sync/accountcredentialstore.cpp
    account_sync/accountcredentialstore.h
    account_sync/accountsessionruntime.cpp
    account_sync/accountsessionruntime.h
    account_sync/userdatasyncruntime.cpp
    account_sync/userdatasyncruntime.h
    account_sync/serveradministrationruntime.cpp
    account_sync/serveradministrationruntime.h
    account_sync/musicuploadruntime.cpp
    account_sync/musicuploadruntime.h
    account_sync/musictagruntime.cpp
    account_sync/musictagruntime.h
    interface/AccountSyncTypes.h
    interface/IAccountSessionService.h
    interface/IUserDataSyncService.h
    interface/IServerAdministrationService.h
    interface/IMusicUploadService.h
    interface/IMusicTagService.h
)

target_link_libraries(QtMusicAccountSyncCore
    PUBLIC Qt::Core Qt::Network QtMusicLanConnectionCore QtMusicLibraryCore
)
if(WIN32)
    target_link_libraries(QtMusicAccountSyncCore PRIVATE Crypt32)
endif()
target_include_directories(QtMusicAccountSyncCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(QtMusicAccountSyncCore PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(QtMusicLibraryCore STATIC
    library_core/musicplaylistcommands.cpp
    library_core/musicplaylistcommands.h
    library_core/librarycore.cpp
    library_core/librarycore.h
    library_core/librarymvstore.cpp library_core/librarymvstore.h
    library_core/mvlibrarybridge.cpp library_core/mvlibrarybridge.h
    interface/IMvLibraryService.h
    library_core/libraryuserdatacoordinator.cpp
    library_core/libraryuserdatacoordinator.h
    library_core/libraryusersyncstore.cpp
    library_core/libraryusersyncstore.h
    library_core/libraryprojectionadapter.cpp
    library_core/libraryprojectionadapter.h
    library_core/libraryplaylistbridge.cpp
    library_core/libraryplaylistbridge.h
    library_core/librarytypes.h
    library_core/remotecatalogprojection.cpp
    library_core/remotecatalogprojection.h
    library_core/remotecatalogtypes.h
)

add_library(QtMusicMusicTools STATIC
    music_commands/musictoolservice.cpp music_commands/musictoolservice.h)
target_link_libraries(QtMusicMusicTools PUBLIC QtMusicMusicCommandCore QtMusicLibraryCore QtMusicLanConnectionCore Qt::Network)
target_include_directories(QtMusicMusicTools PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicMusicToolsTest tests/music_commands/tst_musictools.cpp)
    target_link_libraries(QtMusicMusicToolsTest PRIVATE QtMusicMusicTools QtMusicAssistantChatCore Qt::Test Qt::Sql)
    add_test(NAME QtMusicMusicToolsTest COMMAND QtMusicMusicToolsTest)
endif()

target_link_libraries(QtMusicLibraryCore
    PUBLIC
        Qt::Core
        Qt::Sql
    PRIVATE
        Qt::Gui
)

target_include_directories(QtMusicLibraryCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

set_target_properties(QtMusicLibraryCore PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

add_library(QtMusicLanLibraryCore STATIC
    lan_connection/lanlibraryruntime.cpp
    lan_connection/lanlibraryruntime.h
    interface/ILanLibraryService.h
)

target_link_libraries(QtMusicLanLibraryCore
    PUBLIC
        Qt::Core
        QtMusicLanConnectionCore
        QtMusicLibraryCore
)

target_include_directories(QtMusicLanLibraryCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

set_target_properties(QtMusicLanLibraryCore PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

add_library(QtMusicUserTaskCore STATIC
    task_core/usertasktypes.h
    task_core/usertaskstore.cpp
    task_core/usertaskstore.h
    task_core/usertaskexecutor.cpp
    task_core/usertaskexecutor.h
    task_core/usertaskruntime.cpp
    task_core/usertaskruntime.h
)

target_link_libraries(QtMusicUserTaskCore
    PUBLIC
        Qt::Core
        Qt::Sql
        QtMusicLibraryCore
)

target_include_directories(QtMusicUserTaskCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

set_target_properties(QtMusicUserTaskCore PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

add_library(QtMusicMediaResolutionCore STATIC
    httpmediaprobe.cpp
    httpmediaprobe.h
    mediasourceresolver.cpp
    mediasourceresolver.h
    playablemedia.h
    playbackqueue.h
    lan_connection/ilanrepresentationclient.h
    lan_connection/lanrepresentationclient.cpp
    lan_connection/lanrepresentationclient.h
)

target_link_libraries(QtMusicMediaResolutionCore
    PUBLIC
        Qt::Core
        Qt::Network
        QtMusicLanConnectionCore
)

target_include_directories(
    QtMusicMediaResolutionCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

set_target_properties(
    QtMusicMediaResolutionCore
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
)

add_library(QtMusicMediaCacheCore STATIC
    media_cache/mediacacheconfig.cpp
    media_cache/mediacacheconfig.h
    media_cache/mediacachetypes.h
    media_cache/mediacachekey.cpp
    media_cache/mediacachekey.h
    media_cache/httpbyterange.cpp
    media_cache/httpbyterange.h
    media_cache/chunklayout.cpp
    media_cache/chunklayout.h
    media_cache/memorychunkcache.cpp
    media_cache/memorychunkcache.h
    media_cache/cachemanifest.cpp
    media_cache/cachemanifest.h
    media_cache/diskchunkstore.cpp
    media_cache/diskchunkstore.h
    media_cache/cacheindex.cpp
    media_cache/cacheindex.h
    media_cache/remoterangefetcher.cpp
    media_cache/remoterangefetcher.h
    media_cache/mediacacheworker.cpp
    media_cache/mediacacheworker.h
    media_cache/loopbackstreamserver.cpp
    media_cache/loopbackstreamserver.h
    media_cache/mediacachegateway.cpp
    media_cache/mediacachegateway.h
    media_cache/cachejanitor.cpp
    media_cache/cachejanitor.h
)

target_link_libraries(QtMusicMediaCacheCore
    PUBLIC
        Qt::Core
        Qt::Sql
        Qt::Network
        QtMusicLanConnectionCore
)

target_include_directories(
    QtMusicMediaCacheCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

set_target_properties(QtMusicMediaCacheCore PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

add_library(QtMusicIconRuntime STATIC
    duotoneiconrenderer.cpp
    duotoneiconrenderer.h
    themediconbutton.cpp
    themediconbutton.h
)

target_link_libraries(QtMusicIconRuntime
    PUBLIC
        Qt::Core
        Qt::Gui
        Qt::Widgets
)

target_include_directories(QtMusicIconRuntime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(QtMusicIconRuntime PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

add_library(QtMusicAudioOutputCore STATIC
    audio_output/audiooutputtypes.h
    audio_output/iaudiooutputbackend.h
    audio_output/iaudiooutputsessionswitcher.h
    audio_output/audiooutputsettingsstore.cpp
    audio_output/audiooutputsettingsstore.h
    audio_output/audiooutputcontroller.cpp
    audio_output/audiooutputcontroller.h
    interface/IAudioOutputService.h
)

target_link_libraries(QtMusicAudioOutputCore
    PUBLIC
        Qt::Core
)

target_include_directories(
    QtMusicAudioOutputCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

set_target_properties(QtMusicAudioOutputCore PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

add_library(QtMusicStyleRuntime STATIC
    themescenebackdrop.cpp
    themescenebackdrop.h
    themehelper.cpp
    themehelper.h
    themeruntime.cpp
    themeruntime.h
    themeawarewidget.cpp
    themeawarewidget.h
)

target_link_libraries(QtMusicStyleRuntime
    PUBLIC
        QtMusicIconRuntime
        Qt::Core
        Qt::Gui
        Qt::Widgets
)

target_include_directories(QtMusicStyleRuntime PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(QtMusicStartupUi STATIC
    startup/startupsplash.cpp
    startup/startupsplash.h
    startup/startup.qrc)
target_link_libraries(QtMusicStartupUi PUBLIC Qt::Widgets QtMusicStyleRuntime)
target_include_directories(QtMusicStartupUi PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(QtMusicStartupUi PRIVATE /utf-8)
endif()
if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicStartupSplashTest tests/ui/tst_startupsplash.cpp)
    target_link_libraries(QtMusicStartupSplashTest PRIVATE
        QtMusicStartupUi QtMusicUserDataCore QtMusicLibraryCore Qt::Test)
    if(MSVC)
        target_compile_options(QtMusicStartupSplashTest PRIVATE /utf-8)
    endif()
    add_test(NAME QtMusicStartupSplashTest COMMAND QtMusicStartupSplashTest)
    set_tests_properties(QtMusicStartupSplashTest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

set(SOURCES
    main.cpp
    playablemedia.h
    playbackbackend.h
    vlcplaybackbackend.cpp
    vlcplaybackbackend.h
    vlceventmailbox.cpp
    vlceventmailbox.h
    vlceventbridge.cpp
    vlceventbridge.h
    vlcruntime.cpp
    vlcruntime.h
    mediametadatareader.cpp
    mediametadatareader.h
    playbackhistory.cpp
    playbackhistory.h
    playbackcoordinator.cpp
    playbackcoordinator.h
    playbackcoordinatorruntime.cpp
    playbackrecoverycontroller.cpp
    playbackrecoverycontroller.h
    audio_output/vlcaudiooutputadapter.cpp
    audio_output/vlcaudiooutputadapter.h
    audio_output/playbackaudiooutputsessionswitcher.cpp
    audio_output/playbackaudiooutputsessionswitcher.h
    audio_output/audiooutputhotplugmonitor.cpp
    audio_output/audiooutputhotplugmonitor.h
    audio_analysis/audioanalysisframe.h
    audio_analysis/pcmframequeue.cpp
    audio_analysis/pcmframequeue.h
    audio_analysis/audioframeanalyzer.cpp
    audio_analysis/audioframeanalyzer.h
    audio_analysis/vlcanalysistap.cpp
    audio_analysis/vlcanalysistap.h
    audio_analysis/audioanalysisworker.cpp
    audio_analysis/audioanalysisworker.h
    audio_analysis/audioanalysisbus.cpp
    audio_analysis/audioanalysisbus.h
    audio_analysis/audioanalysisruntime.cpp
    audio_analysis/audioanalysisruntime.h
    audio_analysis/musicvisualizationbridge.cpp
    audio_analysis/musicvisualizationbridge.h
    media_cache/nexttrackprefetcher.cpp
    media_cache/nexttrackprefetcher.h
    playbackqueue.cpp
    playbackqueue.h
    playbackqueuemapper.cpp
    playbackqueuemapper.h
    lyricstimeline.cpp
    lyricstimeline.h
    ambientbackgroundwidget.cpp
    ambientbackgroundwidget.h
    vinylrecordwidget.cpp
    vinylrecordwidget.h
    audiohorizonwidget.cpp
    audiohorizonwidget.h
    immersivelyricsview.cpp
    immersivelyricsview.h
    immersiveplaybackpage.cpp
    immersiveplaybackpage.h
    runtimeconfig.cpp
    runtimeconfig.h
    library_core/libraryscancontroller.cpp
    library_core/libraryscancontroller.h
    pluginadminmodel.cpp
    pluginadminmodel.h
    pluginconfigmanager.cpp
    pluginconfigmanager.h
    plugincore.cpp
    plugincore.h
    plugincorepaths.cpp
    plugincorepaths.h
    plugineventbus.cpp
    plugineventbus.h
    capabilitybindingplanner.cpp
    capabilitybindingplanner.h
    dependencygraphalgorithms.cpp
    dependencygraphalgorithms.h
    plugincontrolpage.cpp
    plugincontrolpage.h
    plugindependencyresolver.cpp
    plugindependencyresolver.h
    pluginhotreloadwatcher.cpp
    pluginhotreloadwatcher.h
    pluginloadcache.cpp
    pluginloadcache.h
    pluginmanager.cpp
    pluginmanager_transaction.cpp
    pluginmanager.h
    plugincapability.cpp
    plugincapability.h
    plugincapabilityregistry.cpp
    plugincapabilityregistry.h
    pluginmetadata.h
    pluginmetadatareader.cpp
    pluginmetadatareader.h
    pluginlifecyclesupervisor.cpp
    pluginlifecyclesupervisor.h
    pluginpersistentstate.cpp
    pluginpersistentstate.h
    pluginwidgethost.cpp
    pluginwidgethost.h
    qtmusic.cpp
    qtmusic.h
    qtmusicshell.cpp
    qtmusicshell.h
    qtmusic_helpers.h
    qtmusic_favorites.cpp
    qtmusic_library.cpp
    qtmusic_navigation.cpp
    qtmusic_import.cpp
    qtmusic_playback.cpp
    qtmusic_hostmedia.cpp
    qtmusic.ui
    downloadpage.cpp
    downloadpage.h
    downloadruntime.cpp
    downloadruntime.h
    hostmediaactionsadapter.cpp
    hostmediaactionsadapter.h
    playlistpluginmessages.cpp
    playlistpluginmessages.h
    playlist_module/playliststore.h
    commonpage.cpp
    commonpage.h
    btform.cpp
    btform.h
    music.cpp
    music.h
    musiclist.cpp
    musiclist.h
    recbox.cpp
    recbox.h
    recboxitem.cpp
    recboxitem.h
    volumetool.cpp
    volumetool.h
    musicslider.cpp
    musicslider.h
    listitembox.cpp
    listitembox.h
    interface/PluginEvents.h
    interface/PluginCapabilities.h
    interface/HostMediaTrack.h
    interface/IHostMediaActions.h
    interface/IHostCapabilityProvider.h
    interface/IPlaylistLibrary.h
    interface/PlaylistLibraryTypes.h
    interface/IPluginWidgetPresentation.h
    interface/IPluginLifecycleParticipant.h
)

qt_add_executable(QtMusic
    WIN32 MACOSX_BUNDLE
    ${SOURCES}
    images.qrc
)

qt_add_translations(
    TARGETS QtMusic
    TS_FILES QtMusic_zh_CN.ts
)

target_link_libraries(QtMusic
    PRIVATE
        QtMusicMusicCommandCore
        QtMusicMusicTools
        QtMusicAssistantChatCore
        Qt::Core
        Qt::Gui
        Qt::Widgets
        Qt::Sql
        Qt::Network
        QtMusicMediaResolutionCore
        QtMusicMediaCacheCore
        QtMusicStyleRuntime
        QtMusicStartupUi
        QtMusicAudioOutputCore
        QtMusicUserDataCore
        QtMusicLibraryCore
        QtMusicUserTaskCore
        QtMusicLanConnectionCore
        QtMusicLanLibraryCore
        QtMusicAccountSyncCore
)

target_include_directories(QtMusic PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

set(QTMUSIC_LAN_PLUGIN_SOURCES
    plugins/lan_library/lanlibraryplugin.cpp
    plugins/lan_library/lanlibraryplugin.h
    plugins/lan_library/lanlibrarypage.cpp
    plugins/lan_library/lanlibrarypage.h
    plugins/lan_library/lanlibrarypage.ui
    plugins/lan_library/lanlibrarymodel.cpp
    plugins/lan_library/lanlibrarymodel.h)

if(BUILD_TESTING AND TARGET Qt6::Test)
    function(add_qtmusic_plugin_runtime_test target)
        qt_add_executable(${target} ${ARGN})
        target_link_libraries(${target} PRIVATE Qt::Core Qt::Test)
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME ${target} COMMAND ${target})
    endfunction()

    function(add_qtmusic_metadata_fixture target metadata_json)
        set(fixture_dir
            "${CMAKE_CURRENT_BINARY_DIR}/plugin_runtime_fixtures/${target}")
        file(MAKE_DIRECTORY "${fixture_dir}")
        file(WRITE "${fixture_dir}/metadata.json" "${metadata_json}")
        file(WRITE "${fixture_dir}/${target}.cpp"
            "#include <QObject>\n"
            "class ${target} final : public QObject\n"
            "{\n"
            "    Q_OBJECT\n"
            "    Q_PLUGIN_METADATA(IID \"org.qtmusic.tests.MetadataFixture/1.0\" FILE \"metadata.json\")\n"
            "};\n"
            "#include \"${target}.moc\"\n")
        add_library(${target} MODULE "${fixture_dir}/${target}.cpp")
        target_link_libraries(${target} PRIVATE Qt::Core)
        set_target_properties(${target} PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY "${fixture_dir}"
            RUNTIME_OUTPUT_DIRECTORY "${fixture_dir}")
    endfunction()

    set(qtmusic_valid_metadata [=[
{
  "id": "test.structured",
  "name": "Structured metadata fixture",
  "requires": [
    {
      "capability": "host.media-actions",
      "version": ">=1.0 <2.0",
      "required": true
    },
    {
      "capability": "host.optional-preview",
      "version": "^1.0",
      "required": false
    },
    {
      "capability": "host.optional-preview",
      "version": "1.1",
      "required": false
    }
  ],
  "provides": [
    {
      "capability": "music.lan-source",
      "version": "1.4.2"
    }
  ],
  "dependencies": ["legacy.plugin"],
  "capabilities": ["legacy.feature"]
}
]=])
    set(qtmusic_duplicate_required_metadata [=[
{
  "id": "test.duplicate-required",
  "requires": [
    {
      "capability": "host.media-actions",
      "version": ">=1.0 <2.0",
      "required": true
    },
    {
      "capability": "host.media-actions",
      "version": ">=1.1 <2.0",
      "required": true
    }
  ]
}
]=])
    set(qtmusic_duplicate_optional_metadata [=[
{
  "id": "test.duplicate-optional",
  "requires": [
    {
      "capability": "host.preview",
      "version": "1.0",
      "required": false
    },
    {
      "capability": "host.preview",
      "version": "1.1",
      "required": false
    }
  ]
}
]=])
    set(qtmusic_duplicate_provide_metadata [=[
{
  "id": "test.duplicate-provide",
  "provides": [
    {
      "capability": "music.lan-source",
      "version": "1.0.0"
    },
    {
      "capability": "music.lan-source",
      "version": "2.0.0"
    }
  ]
}
]=])
    set(qtmusic_invalid_required_metadata [=[
{
  "id": "test.invalid-required",
  "requires": [
    {
      "capability": "host.media-actions",
      "version": "^2.0",
      "required": true
    }
  ]
}
]=])
    set(qtmusic_invalid_provide_metadata [=[
{
  "id": "test.invalid-provide",
  "provides": [
    {
      "capability": "music.lan-source",
      "version": "2.0.0-beta.1"
    }
  ]
}
]=])

    add_qtmusic_metadata_fixture(
        QtMusicValidMetadataFixture "${qtmusic_valid_metadata}")
    add_qtmusic_metadata_fixture(
        QtMusicInvalidRequiredMetadataFixture
        "${qtmusic_invalid_required_metadata}")
    add_qtmusic_metadata_fixture(
        QtMusicInvalidProvideMetadataFixture
        "${qtmusic_invalid_provide_metadata}")
    add_qtmusic_metadata_fixture(
        QtMusicDuplicateRequiredMetadataFixture
        "${qtmusic_duplicate_required_metadata}")
    add_qtmusic_metadata_fixture(
        QtMusicDuplicateOptionalMetadataFixture
        "${qtmusic_duplicate_optional_metadata}")
    add_qtmusic_metadata_fixture(
        QtMusicDuplicateProvideMetadataFixture
        "${qtmusic_duplicate_provide_metadata}")

    add_qtmusic_plugin_runtime_test(
        QtMusicPluginMetadataTest
        tests/plugin_runtime/tst_pluginmetadata.cpp
        plugincapability.cpp
        plugincapability.h
        pluginmetadatareader.cpp
        pluginmetadatareader.h
        pluginmetadata.h
    )
    target_compile_definitions(QtMusicPluginMetadataTest PRIVATE
        QTMUSIC_VALID_METADATA_PLUGIN="$<TARGET_FILE:QtMusicValidMetadataFixture>"
        QTMUSIC_INVALID_REQUIRED_METADATA_PLUGIN="$<TARGET_FILE:QtMusicInvalidRequiredMetadataFixture>"
        QTMUSIC_INVALID_PROVIDE_METADATA_PLUGIN="$<TARGET_FILE:QtMusicInvalidProvideMetadataFixture>"
        QTMUSIC_DUPLICATE_REQUIRED_METADATA_PLUGIN="$<TARGET_FILE:QtMusicDuplicateRequiredMetadataFixture>"
        QTMUSIC_DUPLICATE_OPTIONAL_METADATA_PLUGIN="$<TARGET_FILE:QtMusicDuplicateOptionalMetadataFixture>"
        QTMUSIC_DUPLICATE_PROVIDE_METADATA_PLUGIN="$<TARGET_FILE:QtMusicDuplicateProvideMetadataFixture>")
    add_dependencies(QtMusicPluginMetadataTest
        QtMusicValidMetadataFixture
        QtMusicInvalidRequiredMetadataFixture
        QtMusicInvalidProvideMetadataFixture
        QtMusicDuplicateRequiredMetadataFixture
        QtMusicDuplicateOptionalMetadataFixture
        QtMusicDuplicateProvideMetadataFixture)

    add_qtmusic_plugin_runtime_test(
        QtMusicPluginDependencyResolverTest
        tests/plugin_runtime/tst_plugindependencyresolver.cpp
        plugincapability.cpp
        plugincapability.h
        plugincapabilityregistry.cpp
        plugincapabilityregistry.h
        capabilitybindingplanner.cpp
        capabilitybindingplanner.h
        dependencygraphalgorithms.cpp
        dependencygraphalgorithms.h
        plugindependencyresolver.cpp
        plugindependencyresolver.h
        pluginmetadata.h
    )

    add_qtmusic_plugin_runtime_test(
        QtMusicPluginLifecycleSupervisorTest
        tests/plugin_runtime/tst_pluginlifecyclesupervisor.cpp
        tests/plugin_runtime/fakepluginlifecycle.h
        pluginlifecyclesupervisor.cpp
        pluginlifecyclesupervisor.h
        interface/IPluginLifecycleParticipant.h
    )

    add_qtmusic_plugin_runtime_test(
        QtMusicPluginLoadCacheTest
        tests/plugin_runtime/tst_pluginloadcache.cpp
        pluginloadcache.cpp
        pluginloadcache.h
    )

    qt_add_executable(
        QtMusicPluginWidgetHostTest
        tests/plugin_runtime/tst_pluginwidgethost.cpp
        pluginwidgethost.cpp
        pluginwidgethost.h
        btform.cpp
        btform.h
    )
    target_link_libraries(QtMusicPluginWidgetHostTest
        PRIVATE Qt::Core Qt::Test Qt::Widgets QtMusicStyleRuntime)
    target_include_directories(QtMusicPluginWidgetHostTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicPluginWidgetHostTest
             COMMAND QtMusicPluginWidgetHostTest)
    set_tests_properties(QtMusicPluginWidgetHostTest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    function(add_qtmusic_transaction_fixture target version fail_init fail_start)
        set(metadata "${CMAKE_CURRENT_BINARY_DIR}/plugin_runtime_fixtures/${target}.json")
        file(WRITE "${metadata}" "{\"id\":\"test.transaction\",\"name\":\"Transaction fixture\",\"version\":\"${version}\",\"defaultEnabled\":true,\"provides\":[{\"capability\":\"test.output\",\"version\":\"1.0.0\"}]}")
        add_library(${target} MODULE tests/plugin_runtime/fixtures/transactionplugin.cpp)
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(${target} PRIVATE Qt::Widgets Qt::Network Qt::Sql)
        target_compile_definitions(${target} PRIVATE
            FIXTURE_METADATA="${metadata}" FIXTURE_VERSION="${version}"
            FIXTURE_FAIL_INIT=${fail_init} FIXTURE_FAIL_START=${fail_start})
        set_target_properties(${target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/plugin_runtime_fixtures/transactions"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/plugin_runtime_fixtures/transactions")
    endfunction()
    add_qtmusic_transaction_fixture(QtMusicTransactionV1 "1.0.0" 0 0)
    add_qtmusic_transaction_fixture(QtMusicTransactionV2 "2.0.0" 0 0)
    add_qtmusic_transaction_fixture(QtMusicTransactionFailInit "2.0.0" 1 0)
    add_qtmusic_transaction_fixture(QtMusicTransactionFailStart "2.0.0" 0 1)
    set(QTMUSIC_PLUGIN_MANAGER_TEST_SOURCES
        pluginmanager.cpp pluginmanager.h pluginmanager_transaction.cpp
        pluginloadcache.cpp pluginmetadatareader.cpp pluginpersistentstate.cpp
        pluginhotreloadwatcher.cpp pluginhotreloadwatcher.h plugincorepaths.cpp
        plugindependencyresolver.cpp capabilitybindingplanner.cpp dependencygraphalgorithms.cpp
        plugincapability.cpp plugincapabilityregistry.cpp
        pluginlifecyclesupervisor.cpp pluginlifecyclesupervisor.h
        pluginwidgethost.cpp pluginwidgethost.h btform.cpp btform.h)
    add_qtmusic_plugin_runtime_test(QtMusicPluginManagerTransactionTest
        tests/plugin_runtime/tst_pluginmanagertransaction.cpp
        ${QTMUSIC_PLUGIN_MANAGER_TEST_SOURCES})
    target_link_libraries(QtMusicPluginManagerTransactionTest PRIVATE
        QtMusicStyleRuntime Qt::Widgets Qt::Network Qt::Sql)
    target_compile_definitions(QtMusicPluginManagerTransactionTest PRIVATE
        FIXTURE_V1="$<TARGET_FILE:QtMusicTransactionV1>"
        FIXTURE_V2="$<TARGET_FILE:QtMusicTransactionV2>"
        FIXTURE_FAIL_INIT_PATH="$<TARGET_FILE:QtMusicTransactionFailInit>"
        FIXTURE_FAIL_START_PATH="$<TARGET_FILE:QtMusicTransactionFailStart>")
    add_dependencies(QtMusicPluginManagerTransactionTest QtMusicTransactionV1
        QtMusicTransactionV2 QtMusicTransactionFailInit QtMusicTransactionFailStart)
    set_tests_properties(QtMusicPluginManagerTransactionTest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    function(add_qtmusic_lan_upgrade_fixture target metadata fail_start)
        add_library(${target} MODULE ${QTMUSIC_LAN_PLUGIN_SOURCES})
        target_include_directories(${target} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/plugins/lan_library")
        target_link_libraries(${target} PRIVATE Qt::Widgets Qt::Network Qt::Sql QtMusicIconRuntime)
        target_compile_definitions(${target} PRIVATE
            QTMUSIC_LAN_PLUGIN_METADATA_FILE="${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin_runtime/fixtures/${metadata}"
            QTMUSIC_LAN_TEST_FAIL_START=${fail_start})
        set_target_properties(${target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/plugin_runtime_fixtures/lan"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/plugin_runtime_fixtures/lan")
    endfunction()
    add_qtmusic_lan_upgrade_fixture(QtMusicLanLibraryPluginV1 lanlibraryplugin-v1.json 0)
    add_qtmusic_lan_upgrade_fixture(QtMusicLanLibraryPluginV2 lanlibraryplugin-v2.json 0)
    add_qtmusic_lan_upgrade_fixture(QtMusicLanLibraryPluginV2FailStart lanlibraryplugin-v2.json 1)
    add_qtmusic_lan_upgrade_fixture(QtMusicLanLibraryPluginV2Incompatible lanlibraryplugin-v2-incompatible.json 0)
    add_qtmusic_lan_upgrade_fixture(QtMusicLanLibraryPluginV2Missing lanlibraryplugin-v2-missing.json 0)
    add_qtmusic_plugin_runtime_test(QtMusicLanPluginUpgradeTest
        tests/plugin_runtime/tst_lanpluginupgrade.cpp
        plugincontrolpage.cpp plugincontrolpage.h pluginadminmodel.cpp pluginadminmodel.h
        ${QTMUSIC_PLUGIN_MANAGER_TEST_SOURCES})
    target_link_libraries(QtMusicLanPluginUpgradeTest PRIVATE
        QtMusicLanLibraryCore QtMusicStyleRuntime Qt::Widgets Qt::Network Qt::Sql)
    target_compile_definitions(QtMusicLanPluginUpgradeTest PRIVATE
        ADMIN_PLUGIN_PATH="$<TARGET_FILE:QtMusicAdminPlugin>"
        LAN_FIXTURE_V1="$<TARGET_FILE:QtMusicLanLibraryPluginV1>"
        LAN_FIXTURE_V2="$<TARGET_FILE:QtMusicLanLibraryPluginV2>"
        LAN_FIXTURE_FAIL_START="$<TARGET_FILE:QtMusicLanLibraryPluginV2FailStart>"
        LAN_FIXTURE_INCOMPATIBLE="$<TARGET_FILE:QtMusicLanLibraryPluginV2Incompatible>"
        LAN_FIXTURE_MISSING="$<TARGET_FILE:QtMusicLanLibraryPluginV2Missing>")
    add_dependencies(QtMusicLanPluginUpgradeTest QtMusicAdminPlugin QtMusicLanLibraryPluginV1
        QtMusicLanLibraryPluginV2 QtMusicLanLibraryPluginV2FailStart
        QtMusicLanLibraryPluginV2Incompatible QtMusicLanLibraryPluginV2Missing)
    set_tests_properties(QtMusicLanPluginUpgradeTest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    function(add_qtmusic_lan_test target source)
        qt_add_executable(${target} ${source})
        target_link_libraries(${target}
            PRIVATE Qt::Core Qt::Network Qt::Test QtMusicLanConnectionCore)
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME ${target} COMMAND ${target})
    endfunction()

    qt_add_executable(QtMusicLanLibraryLifecycleTest
        plugineventbus.cpp plugineventbus.h
        tests/plugin_runtime/tst_lanlibrarylifecycle.cpp
        plugins/lan_library/lanlibraryplugin.cpp
        plugins/lan_library/lanlibraryplugin.h
        plugins/lan_library/lanlibrarypage.cpp
        plugins/lan_library/lanlibrarypage.h
        plugins/lan_library/lanlibrarypage.ui
        plugins/lan_library/lanlibrarymodel.cpp)
    target_link_libraries(QtMusicLanLibraryLifecycleTest PRIVATE
        QtMusicLanLibraryCore QtMusicIconRuntime Qt::Widgets Qt::Network Qt::Sql Qt::Test)
    target_include_directories(QtMusicLanLibraryLifecycleTest PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/plugins/lan_library")
    add_test(NAME QtMusicLanLibraryLifecycleTest COMMAND QtMusicLanLibraryLifecycleTest)
    set_tests_properties(QtMusicLanLibraryLifecycleTest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_qtmusic_lan_test(
        QtMusicLanCredentialTest
        tests/lan_connection/tst_lancredentialstore.cpp)
    add_qtmusic_lan_test(
        QtMusicLanDiscoveryTest
        tests/lan_connection/tst_landiscovery.cpp)
    add_qtmusic_lan_test(
        QtMusicLanConnectionTest
        tests/lan_connection/tst_lanconnectionservice.cpp)
    add_qtmusic_lan_test(
        QtMusicPinnedRequestPolicyTest
        tests/lan_connection/tst_pinnedrequestpolicy.cpp)
    add_qtmusic_lan_test(
        QtMusicLanCatalogTest
        tests/lan_connection/tst_lancatalogclient.cpp)

    qt_add_executable(QtMusicAccountCredentialStoreTest
        tests/account_sync/tst_accountcredentialstore.cpp)
    target_link_libraries(QtMusicAccountCredentialStoreTest
        PRIVATE Qt::Core Qt::Test QtMusicAccountSyncCore)
    target_include_directories(QtMusicAccountCredentialStoreTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicAccountCredentialStoreTest
        COMMAND QtMusicAccountCredentialStoreTest)

    qt_add_executable(QtMusicAccountSessionRuntimeTest
        tests/account_sync/tst_accountsessionruntime.cpp)
    target_link_libraries(QtMusicAccountSessionRuntimeTest
        PRIVATE Qt::Core Qt::Network Qt::Test QtMusicAccountSyncCore)
    target_include_directories(QtMusicAccountSessionRuntimeTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicAccountSessionRuntimeTest
        COMMAND QtMusicAccountSessionRuntimeTest)

    qt_add_executable(QtMusicUserDataSyncRuntimeTest
        tests/account_sync/tst_userdatasyncruntime.cpp)
    target_link_libraries(QtMusicUserDataSyncRuntimeTest
        PRIVATE Qt::Core Qt::Network Qt::Sql Qt::Test
                QtMusicAccountSyncCore QtMusicLibraryCore)
    target_include_directories(QtMusicUserDataSyncRuntimeTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicUserDataSyncRuntimeTest
        COMMAND QtMusicUserDataSyncRuntimeTest)

    qt_add_executable(QtMusicAccountSyncEndToEndTest
        tests/account_sync/tst_accountsynce2e.cpp)
    target_link_libraries(QtMusicAccountSyncEndToEndTest
        PRIVATE Qt::Core Qt::Network Qt::Sql Qt::Test
                QtMusicAccountSyncCore QtMusicLibraryCore)
    target_include_directories(QtMusicAccountSyncEndToEndTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicAccountSyncEndToEndTest
        COMMAND QtMusicAccountSyncEndToEndTest)

    qt_add_executable(QtMusicMusicUploadRuntimeTest
        tests/account_sync/tst_musicuploadruntime.cpp)
    target_link_libraries(QtMusicMusicUploadRuntimeTest
        PRIVATE Qt::Core Qt::Network Qt::Test QtMusicAccountSyncCore)
    target_include_directories(QtMusicMusicUploadRuntimeTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicMusicUploadRuntimeTest
        COMMAND QtMusicMusicUploadRuntimeTest)

    qt_add_executable(QtMusicMailboxProjectionTest
        tests/plugin_runtime/tst_mailboxprojection.cpp)
    target_link_libraries(QtMusicMailboxProjectionTest
        PRIVATE Qt::Core Qt::Network Qt::Sql Qt::Test
                QtMusicAccountSyncCore QtMusicLibraryCore)
    target_include_directories(QtMusicMailboxProjectionTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicMailboxProjectionTest
        COMMAND QtMusicMailboxProjectionTest)

    qt_add_executable(
        QtMusicLanRepresentationResolutionTest
        tests/lan_connection/tst_lanrepresentationresolution.cpp)
    target_link_libraries(QtMusicLanRepresentationResolutionTest
        PRIVATE Qt::Core Qt::Network Qt::Test
                QtMusicLanConnectionCore QtMusicMediaResolutionCore)
    target_include_directories(QtMusicLanRepresentationResolutionTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicLanRepresentationResolutionTest
        COMMAND QtMusicLanRepresentationResolutionTest)

    qt_add_executable(
        QtMusicLanLibraryModelTest
        tests/lan_connection/tst_lanlibrarymodel.cpp
        plugins/lan_library/lanlibrarymodel.cpp
        plugins/lan_library/lanlibrarymodel.h
        interface/ILanLibraryService.h
    )
    target_link_libraries(QtMusicLanLibraryModelTest
        PRIVATE Qt::Core Qt::Test)
    target_include_directories(QtMusicLanLibraryModelTest
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(
        NAME QtMusicLanLibraryModelTest
        COMMAND QtMusicLanLibraryModelTest)

    find_program(QTMUSIC_NODE_EXECUTABLE NAMES node node.exe)
    if(QTMUSIC_NODE_EXECUTABLE)
        qt_add_executable(
            QtMusicLanConnectionIntegrationTest
            tests/lan_connection/tst_lanconnectionintegration.cpp
            tests/lan_connection/lan_server_process.cpp
            tests/lan_connection/lan_server_process.h
        )
        target_link_libraries(QtMusicLanConnectionIntegrationTest
            PRIVATE
                Qt::Core
                Qt::Network
                Qt::Test
                QtMusicLanConnectionCore
                QtMusicMediaCacheCore
                QtMusicMediaResolutionCore
        )
        target_include_directories(QtMusicLanConnectionIntegrationTest
            PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(
            NAME QtMusicLanConnectionIntegrationTest
            COMMAND QtMusicLanConnectionIntegrationTest)
        set_tests_properties(
            QtMusicLanConnectionIntegrationTest
            PROPERTIES
                TIMEOUT 180
                ENVIRONMENT
                    "QTMUSIC_TEST_NODE=${QTMUSIC_NODE_EXECUTABLE};QTMUSIC_TEST_LAN_SERVER_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/QtMusicServerFastify"
        )
    else()
        message(STATUS
            "Node.js not found - independent LAN process acceptance test is unavailable")
    endif()

    function(add_qtmusic_cache_test target)
        qt_add_executable(${target} ${ARGN})
        target_link_libraries(${target}
            PRIVATE
                Qt::Core
                Qt::Test
                QtMusicMediaCacheCore
        )
        target_include_directories(
            ${target}
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}"
        )
        add_test(NAME ${target} COMMAND ${target})
    endfunction()

    add_qtmusic_cache_test(
        QtMusicMediaCacheKeyTest
        tests/media_cache/tst_mediacachekey.cpp
    )
    add_qtmusic_cache_test(
        QtMusicHttpByteRangeTest
        tests/media_cache/tst_httpbyterange.cpp
    )
    add_qtmusic_cache_test(
        QtMusicChunkLayoutTest
        tests/media_cache/tst_chunklayout.cpp
    )
    add_qtmusic_cache_test(
        QtMusicMemoryChunkCacheTest
        tests/media_cache/tst_memorychunkcache.cpp
    )
    add_qtmusic_cache_test(
        QtMusicCacheManifestTest
        tests/media_cache/tst_cachemanifest.cpp
    )
    add_qtmusic_cache_test(
        QtMusicDiskChunkStoreTest
        tests/media_cache/tst_diskchunkstore.cpp
    )
    add_qtmusic_cache_test(
        QtMusicCacheIndexTest
        tests/media_cache/tst_cacheindex.cpp
    )
    add_qtmusic_cache_test(
        QtMusicRemoteRangeFetcherContractTest
        tests/media_cache/tst_remoterangefetcher_contract.cpp
    )
    add_qtmusic_cache_test(
        QtMusicMediaCacheWorkerContractTest
        tests/media_cache/tst_mediacacheworker_contract.cpp
    )
    add_qtmusic_cache_test(
        QtMusicLoopbackStreamServerTest
        tests/media_cache/tst_loopbackstreamserver.cpp
    )
    add_qtmusic_cache_test(
        QtMusicMediaCacheGatewayTest
        tests/media_cache/tst_mediacachegateway.cpp
    )
    add_qtmusic_cache_test(
        QtMusicOfflineCacheFallbackTest
        tests/media_cache/tst_offlinecachefallback.cpp
    )
    add_qtmusic_cache_test(
        QtMusicNextTrackPrefetcherTest
        tests/media_cache/tst_nexttrackprefetcher.cpp
        media_cache/nexttrackprefetcher.cpp
        media_cache/nexttrackprefetcher.h
    )
    target_link_libraries(
        QtMusicNextTrackPrefetcherTest
        PRIVATE
            QtMusicMediaResolutionCore
    )
    add_qtmusic_cache_test(
        QtMusicCacheJanitorTest
        tests/media_cache/tst_cachejanitor.cpp
    )

    qt_add_executable(
        QtMusicUserDataRuntimeContextTest
        tests/user_data/tst_userdataruntimecontext.cpp
    )
    target_link_libraries(
        QtMusicUserDataRuntimeContextTest
        PRIVATE
            Qt::Core
            Qt::Test
            QtMusicUserDataCore
    )
    target_include_directories(
        QtMusicUserDataRuntimeContextTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicUserDataRuntimeContextTest
        COMMAND QtMusicUserDataRuntimeContextTest
    )

    qt_add_executable(
        QtMusicUserDataBootstrapTest
        tests/user_data/tst_userdatabootstrap.cpp
    )
    target_link_libraries(
        QtMusicUserDataBootstrapTest
        PRIVATE
            Qt::Core
            Qt::Sql
            Qt::Test
            QtMusicUserDataCore
    )
    target_include_directories(
        QtMusicUserDataBootstrapTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicUserDataBootstrapTest
        COMMAND QtMusicUserDataBootstrapTest
    )

    qt_add_executable(
        QtMusicUserDataWriteGateTest
        tests/user_data/tst_userdatawritegate.cpp
        playlist_module/playliststore.cpp
        playlist_module/playliststore.h
    )
    target_link_libraries(
        QtMusicUserDataWriteGateTest
        PRIVATE
            Qt::Core
            Qt::Sql
            Qt::Test
            QtMusicUserDataCore
    )
    target_include_directories(
        QtMusicUserDataWriteGateTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicUserDataWriteGateTest
        COMMAND QtMusicUserDataWriteGateTest
    )

    qt_add_executable(
        QtMusicLibraryCoreTest
        tests/library_core/tst_librarycore.cpp
    )
    qt_add_executable(QtMusicLibraryMvStoreTest tests/library_core/tst_librarymvstore.cpp)
    target_link_libraries(QtMusicLibraryMvStoreTest PRIVATE QtMusicLibraryCore Qt::Core Qt::Sql Qt::Test)
    if(MSVC)
        target_compile_options(QtMusicLibraryMvStoreTest PRIVATE /utf-8)
    endif()
    add_test(NAME QtMusicLibraryMvStoreTest COMMAND QtMusicLibraryMvStoreTest)
    target_link_libraries(
        QtMusicLibraryCoreTest
        PRIVATE
            Qt::Core
            Qt::Sql
            Qt::Test
            QtMusicLibraryCore
    )
    target_include_directories(
        QtMusicLibraryCoreTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicLibraryCoreTest
        COMMAND QtMusicLibraryCoreTest
    )

    qt_add_executable(
        QtMusicLibraryUserSyncStoreTest
        tests/library_core/tst_libraryusersyncstore.cpp
    )
    target_link_libraries(
        QtMusicLibraryUserSyncStoreTest
        PRIVATE
            Qt::Core
            Qt::Sql
            Qt::Test
            QtMusicLibraryCore
    )
    target_include_directories(
        QtMusicLibraryUserSyncStoreTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicLibraryUserSyncStoreTest
        COMMAND QtMusicLibraryUserSyncStoreTest
    )

    qt_add_executable(
        QtMusicRemoteCatalogProjectionTest
        tests/library_core/tst_remotecatalogprojection.cpp
    )
    target_link_libraries(
        QtMusicRemoteCatalogProjectionTest
        PRIVATE
            Qt::Core
            Qt::Sql
            Qt::Test
            QtMusicLibraryCore
    )
    target_include_directories(
        QtMusicRemoteCatalogProjectionTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicRemoteCatalogProjectionTest
        COMMAND QtMusicRemoteCatalogProjectionTest
    )

    qt_add_executable(
        QtMusicUserTaskCoreTest
        tests/task_core/tst_usertaskcore.cpp
    )
    target_link_libraries(
        QtMusicUserTaskCoreTest
        PRIVATE
            Qt::Core
            Qt::Sql
            Qt::Test
            QtMusicUserTaskCore
    )
    target_include_directories(
        QtMusicUserTaskCoreTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicUserTaskCoreTest
        COMMAND QtMusicUserTaskCoreTest
    )

    qt_add_executable(
        QtMusicVlcEventMailboxTest
        tests/playback/tst_vlceventmailbox.cpp
        vlceventmailbox.cpp
        vlceventmailbox.h
    )
    target_link_libraries(
        QtMusicVlcEventMailboxTest
        PRIVATE
            Qt::Core
            Qt::Test
    )
    target_include_directories(
        QtMusicVlcEventMailboxTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicVlcEventMailboxTest
        COMMAND QtMusicVlcEventMailboxTest
    )

    qt_add_executable(
        QtMusicPlaybackRecoveryControllerTest
        tests/playback/tst_playbackrecoverycontroller.cpp
        playbackrecoverycontroller.cpp
        playbackrecoverycontroller.h
    )
    target_link_libraries(
        QtMusicPlaybackRecoveryControllerTest
        PRIVATE
            Qt::Core
            Qt::Test
    )
    target_include_directories(
        QtMusicPlaybackRecoveryControllerTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicPlaybackRecoveryControllerTest
        COMMAND QtMusicPlaybackRecoveryControllerTest
    )

    qt_add_executable(
        QtMusicAudioOutputSettingsStoreTest
        tests/audio_output/tst_audiooutputsettingsstore.cpp
    )
    target_link_libraries(
        QtMusicAudioOutputSettingsStoreTest
        PRIVATE
            Qt::Core
            Qt::Test
            QtMusicAudioOutputCore
    )
    target_include_directories(
        QtMusicAudioOutputSettingsStoreTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicAudioOutputSettingsStoreTest
        COMMAND QtMusicAudioOutputSettingsStoreTest
    )

    qt_add_executable(
        QtMusicAudioOutputControllerTest
        tests/audio_output/tst_audiooutputcontroller.cpp
    )
    target_link_libraries(
        QtMusicAudioOutputControllerTest
        PRIVATE
            Qt::Core
            Qt::Test
            QtMusicAudioOutputCore
    )
    target_include_directories(
        QtMusicAudioOutputControllerTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicAudioOutputControllerTest
        COMMAND QtMusicAudioOutputControllerTest
    )

    qt_add_executable(
        QtMusicPlaybackAudioOutputSwitchTest
        tests/playback/tst_playbackaudiooutputswitch.cpp
        playbackbackend.h
        playbackcoordinator.cpp
        playbackcoordinator.h
        playbackrecoverycontroller.cpp
        playbackrecoverycontroller.h
        playbackqueue.cpp
        playbackqueue.h
        media_cache/nexttrackprefetcher.cpp
        media_cache/nexttrackprefetcher.h
    )
    target_link_libraries(
        QtMusicPlaybackAudioOutputSwitchTest
        PRIVATE
            Qt::Core
            Qt::Gui
            Qt::Test
            QtMusicMediaResolutionCore
            QtMusicMediaCacheCore
            QtMusicAudioOutputCore
    )
    target_include_directories(
        QtMusicPlaybackAudioOutputSwitchTest
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(
        NAME QtMusicPlaybackAudioOutputSwitchTest
        COMMAND QtMusicPlaybackAudioOutputSwitchTest
    )

    find_package(
        Python3
        COMPONENTS Interpreter
        QUIET
    )
    if(Python3_Interpreter_FOUND)
        add_qtmusic_cache_test(
            QtMusicMediaCacheIntegrationTest
            tests/media_cache/tst_mediacacheintegration.cpp
            tests/media_cache/fakerangeoriginprocess.cpp
            tests/media_cache/fakerangeoriginprocess.h
        )
        set_tests_properties(
            QtMusicMediaCacheIntegrationTest
            PROPERTIES
                TIMEOUT 120
                ENVIRONMENT
                    "QTMUSIC_TEST_PYTHON=${Python3_EXECUTABLE};QTMUSIC_TEST_RANGE_ORIGIN=${CMAKE_CURRENT_SOURCE_DIR}/tests/media_cache/fake_range_origin.py"
        )
    else()
        message(STATUS
            "Python 3 not found - external Range origin integration test is unavailable"
        )
    endif()
elseif(BUILD_TESTING)
    message(WARNING
        "Qt6::Test not found - media cache tests are unavailable"
    )
endif()

if(TARGET Qt6::Multimedia)
    target_compile_definitions(QtMusic PRIVATE HAVE_QT_MULTIMEDIA)
    target_link_libraries(QtMusic PRIVATE Qt::Multimedia)
else()
    message(STATUS
        "Qt6 Multimedia not found - audio output hot-plug notifications use fallback refresh triggers"
    )
endif()

add_library(QtMusicPlaylistPlugin SHARED
    plugins/playlist/playlistplugin.cpp
    plugins/playlist/playlistplugin.h
    plugins/playlist/playlistplugin.json
    playlistmodulepage.cpp
    playlistmodulepage.h
    playlistpluginmessages.cpp
    playlistpluginmessages.h
    playlist_module/playliststore.cpp
    playlist_module/playliststore.h
    vlcruntime.cpp
    vlcruntime.h
    mediametadatareader.cpp
    mediametadatareader.h
    music.cpp
    music.h
    listitembox.cpp
    listitembox.h
)

target_link_libraries(QtMusicPlaylistPlugin
    PRIVATE
        Qt::Core
        Qt::Gui
        Qt::Widgets
        Qt::Sql
        QtMusicIconRuntime
        QtMusicUserDataCore
)

target_include_directories(QtMusicPlaylistPlugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

set(QTMUSIC_MV_PLAYER_SOURCES
    plugins/mv_player/mvplayerplugin.cpp
    plugins/mv_player/mvplayerplugin.h
    plugins/mv_player/mvplayerplugin.json
    plugins/mv_player/mvplayerpage.cpp
    plugins/mv_player/mvcatalogwidget.cpp
    plugins/mv_player/mvcatalogwidget.h
    plugins/mv_player/mvplayerpage.h
    plugins/mv_player/mvvideobackend.cpp
    plugins/mv_player/mvvideobackend.h
)
add_library(QtMusicMvPlayerPlugin SHARED ${QTMUSIC_MV_PLAYER_SOURCES})
target_link_libraries(QtMusicMvPlayerPlugin PRIVATE Qt::Core Qt::Gui Qt::Widgets)
target_include_directories(QtMusicMvPlayerPlugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(QtMusicMvPlayerPlugin PRIVATE /utf-8)
endif()

set(QTMUSIC_DESKTOP_PET_SOURCES
    plugins/desktop_pet/petchatbubble.cpp
    plugins/desktop_pet/petchatbubble.h
    widgets/musiclineedit.cpp
    widgets/musiclineedit.h
    plugins/desktop_pet/petchatpopup.cpp
    plugins/desktop_pet/petchatpopup.h
    plugins/desktop_pet/desktoppetplugin.cpp
    plugins/desktop_pet/desktoppetplugin.h
    plugins/desktop_pet/desktoppetwindow.cpp
    plugins/desktop_pet/desktoppetwindow.h
    plugins/desktop_pet/stickerpopup.cpp
    plugins/desktop_pet/stickerpopup.h
    plugins/desktop_pet/petanimation.cpp
    plugins/desktop_pet/petanimation.h
    plugins/desktop_pet/desktoppet.qrc
)
add_library(QtMusicDesktopPetPlugin SHARED ${QTMUSIC_DESKTOP_PET_SOURCES})
target_link_libraries(QtMusicDesktopPetPlugin PRIVATE Qt::Core Qt::Gui Qt::Widgets QtMusicMusicCommandCore)
target_include_directories(QtMusicDesktopPetPlugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicDesktopPetTest
        tests/plugin_runtime/tst_desktoppet.cpp
        ${QTMUSIC_DESKTOP_PET_SOURCES}
        plugineventbus.cpp pluginconfigmanager.cpp plugincorepaths.cpp
    )
    target_link_libraries(QtMusicDesktopPetTest PRIVATE Qt::Widgets Qt::Test QtMusicUserDataCore QtMusicMusicCommandCore QtMusicStyleRuntime)
    target_include_directories(QtMusicDesktopPetTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(QtMusicDesktopPetTest PRIVATE
        QTMUSIC_DESKTOP_PET_PLUGIN_PATH="$<TARGET_FILE:QtMusicDesktopPetPlugin>")
    add_dependencies(QtMusicDesktopPetTest QtMusicDesktopPetPlugin)
    add_test(NAME QtMusicDesktopPetTest COMMAND QtMusicDesktopPetTest)
    set_tests_properties(QtMusicDesktopPetTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(QtMusicMusicVisualizationBridgeTest
        tests/audio_analysis/tst_musicvisualizationbridge.cpp
        audio_analysis/musicvisualizationbridge.cpp
        audio_analysis/audioanalysisbus.cpp
        plugineventbus.cpp
    )
    target_link_libraries(QtMusicMusicVisualizationBridgeTest PRIVATE Qt::Core Qt::Test)
    target_include_directories(QtMusicMusicVisualizationBridgeTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicMusicVisualizationBridgeTest COMMAND QtMusicMusicVisualizationBridgeTest)

    if(WIN32
       AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/VLC/lib/libvlc.lib"
       AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/VLC/lib/libvlccore.lib")
        qt_add_executable(QtMusicAudioAnalysisRuntimeTest
            tests/audio_analysis/tst_audioanalysisruntime.cpp
            plugins/visualizer/visualizeronsetdetector.cpp
            plugins/visualizer/visualizeronsetdetector.h
            audio_analysis/musicvisualizationbridge.cpp
            audio_analysis/musicvisualizationbridge.h
            plugineventbus.cpp
            plugineventbus.h
            playbackbackend.h
            vlcplaybackbackend.cpp
            vlcplaybackbackend.h
            vlceventbridge.cpp
            vlceventbridge.h
            vlceventmailbox.cpp
            vlceventmailbox.h
            audio_analysis/audioanalysisruntime.cpp
            audio_analysis/audioanalysisruntime.h
            audio_analysis/audioanalysisbus.cpp
            audio_analysis/audioanalysisbus.h
            audio_analysis/audioanalysisworker.cpp
            audio_analysis/audioanalysisworker.h
            audio_analysis/audioframeanalyzer.cpp
            audio_analysis/audioframeanalyzer.h
            audio_analysis/pcmframequeue.cpp
            audio_analysis/pcmframequeue.h
            audio_analysis/vlcanalysistap.cpp
            audio_analysis/vlcanalysistap.h
            vlcruntime.cpp
            vlcruntime.h
        )
        target_link_libraries(QtMusicAudioAnalysisRuntimeTest PRIVATE
            Qt::Core
            Qt::Test
            "${CMAKE_CURRENT_SOURCE_DIR}/VLC/lib/libvlc.lib"
            "${CMAKE_CURRENT_SOURCE_DIR}/VLC/lib/libvlccore.lib"
        )
        target_include_directories(QtMusicAudioAnalysisRuntimeTest PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
            "${CMAKE_CURRENT_SOURCE_DIR}/VLC"
        )
        set_target_properties(QtMusicAudioAnalysisRuntimeTest PROPERTIES
            WIN32_EXECUTABLE FALSE)
        add_test(NAME QtMusicAudioAnalysisRuntimeTest COMMAND QtMusicAudioAnalysisRuntimeTest)
    endif()
endif()

set(QTMUSIC_VISUALIZER_SOURCES
    plugins/visualizer/visualizerplugin.cpp
    plugins/visualizer/visualizerplugin.h
    plugins/visualizer/visualizerplugin.json
    plugins/visualizer/visualizerwidget.cpp
    plugins/visualizer/visualizerwidget.h
    plugins/visualizer/visualizeronsetdetector.cpp
    plugins/visualizer/visualizeronsetdetector.h
)
add_library(QtMusicVisualizerPlugin SHARED ${QTMUSIC_VISUALIZER_SOURCES})
target_link_libraries(QtMusicVisualizerPlugin PRIVATE Qt::Core Qt::Gui Qt::Widgets)
target_include_directories(QtMusicVisualizerPlugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicVisualizerTest
        tests/plugin_runtime/tst_visualizer.cpp
        pluginwidgethost.cpp pluginwidgethost.h btform.cpp btform.h
        immersiveplaybackpage.cpp immersiveplaybackpage.h
        immersivelyricsview.cpp immersivelyricsview.h
        ambientbackgroundwidget.cpp ambientbackgroundwidget.h
        vinylrecordwidget.cpp vinylrecordwidget.h
        audiohorizonwidget.cpp audiohorizonwidget.h
        musicslider.cpp musicslider.h
        audio_analysis/audioframeanalyzer.cpp
        audio_analysis/audioframeanalyzer.h
        ${QTMUSIC_VISUALIZER_SOURCES}
        plugineventbus.cpp pluginconfigmanager.cpp plugincorepaths.cpp
        images.qrc
    )
    target_link_libraries(QtMusicVisualizerTest PRIVATE Qt::Widgets Qt::Test QtMusicUserDataCore QtMusicStyleRuntime)
    target_include_directories(QtMusicVisualizerTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    set_target_properties(QtMusicVisualizerTest PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(QtMusicVisualizerTest PRIVATE
        QTMUSIC_VISUALIZER_PLUGIN_PATH="$<TARGET_FILE:QtMusicVisualizerPlugin>")
    add_dependencies(QtMusicVisualizerTest QtMusicVisualizerPlugin)
    add_test(NAME QtMusicVisualizerTest COMMAND QtMusicVisualizerTest)
    set_tests_properties(QtMusicVisualizerTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_library(QtMusicThemeSwitcherPlugin SHARED
    plugins/theme_switcher/themeswitcherplugin.cpp
    plugins/theme_switcher/themeswitcherplugin.h
    plugins/theme_switcher/themeswitcherplugin.json
)

target_link_libraries(QtMusicThemeSwitcherPlugin
    PRIVATE
        Qt::Core
        Qt::Gui
        Qt::Widgets
)

target_include_directories(QtMusicThemeSwitcherPlugin PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicThemeSceneTest
        tests/ui/tst_themescene.cpp
        plugins/theme_switcher/themeswitcherplugin.cpp
        plugins/theme_switcher/themeswitcherplugin.h
        images.qrc)
    target_include_directories(QtMusicThemeSceneTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(QtMusicThemeSceneTest PRIVATE QtMusicStyleRuntime Qt::Widgets Qt::Test)
    set_target_properties(QtMusicThemeSceneTest PROPERTIES WIN32_EXECUTABLE FALSE)
    add_test(NAME QtMusicThemeSceneTest COMMAND QtMusicThemeSceneTest)
    set_tests_properties(QtMusicThemeSceneTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

set(QTMUSIC_UPLOAD_PLUGIN_SOURCES
    plugins/upload/uploadplugin.cpp
    plugins/upload/uploadplugin.h
    plugins/upload/uploadplugin.json
    plugins/upload/uploadmodulepage.cpp
    plugins/upload/uploadmodulepage.h
    interface/IMusicUploadService.h
    interface/IMusicTagService.h
    interface/IHostCapabilityProvider.h
    interface/IPluginWidget.h
    interface/IPluginWidgetPresentation.h
    interface/PluginCapabilities.h
)
add_library(QtMusicUploadPlugin SHARED ${QTMUSIC_UPLOAD_PLUGIN_SOURCES})

target_link_libraries(QtMusicUploadPlugin
    PRIVATE
        Qt::Core
        Qt::Gui
        Qt::Widgets
)

target_include_directories(QtMusicUploadPlugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/upload"
)

set(QTMUSIC_MAILBOX_PLUGIN_SOURCES
    plugins/mailbox/mailboxplugin.cpp
    plugins/mailbox/mailboxplugin.h
    plugins/mailbox/mailboxplugin.json
    plugins/mailbox/mailboxmodulepage.cpp
    plugins/mailbox/mailboxmodulepage.h
    interface/AccountSyncTypes.h
    interface/IHostCapabilityProvider.h
    interface/IUserDataSyncService.h
    interface/IPluginWidget.h
    interface/IPluginWidgetPresentation.h
    interface/PluginCapabilities.h
)
add_library(QtMusicMailboxPlugin SHARED ${QTMUSIC_MAILBOX_PLUGIN_SOURCES})

set(QTMUSIC_ONLINE_PLUGIN_SOURCES
    plugins/online_music/accountpanel.cpp
    plugins/online_music/accountpanel.h
    plugins/online_music/onlinemusicplugin.cpp
    plugins/online_music/onlinemusicplugin.h
    plugins/online_music/onlinemusicplugin.json
    plugins/online_music/onlinemusicpage.cpp
    plugins/online_music/onlinemusicpage.h
    interface/HostMediaTrack.h
    interface/IHostMediaActions.h
    interface/IHostCapabilityProvider.h
    interface/ILanLibraryService.h
    interface/IAccountSessionService.h
    interface/IUserDataSyncService.h
    interface/PluginCapabilities.h
    interface/FavoritePresentation.h
)
add_library(QtMusicOnlineMusicPlugin SHARED ${QTMUSIC_ONLINE_PLUGIN_SOURCES})

target_link_libraries(QtMusicOnlineMusicPlugin
    PRIVATE
        Qt::Core
        Qt::Gui
        Qt::Widgets
        QtMusicIconRuntime
)

target_include_directories(QtMusicOnlineMusicPlugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/online_music"
)

set(QTMUSIC_ADMIN_PLUGIN_SOURCES
    plugins/admin/adminplugin.cpp
    plugins/admin/adminplugin.h
    plugins/admin/adminplugin.json
    plugins/admin/adminpage.cpp
    plugins/admin/adminpage.h
    interface/IServerAdministrationService.h
    interface/IMusicTagService.h
    interface/IHostCapabilityProvider.h
    interface/IPluginWidget.h
    interface/IPluginWidgetPresentation.h
    interface/PluginCapabilities.h
)
add_library(QtMusicAdminPlugin SHARED ${QTMUSIC_ADMIN_PLUGIN_SOURCES})
target_link_libraries(QtMusicAdminPlugin
    PRIVATE Qt::Core Qt::Gui Qt::Widgets)
target_include_directories(QtMusicAdminPlugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/admin")

if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicLyricsTimelineTest
        tests/lyrics/tst_lyricstimeline.cpp
        lyricstimeline.cpp
        lyricstimeline.h)
    target_link_libraries(QtMusicLyricsTimelineTest PRIVATE Qt::Core Qt::Test)
    target_include_directories(QtMusicLyricsTimelineTest PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicLyricsTimelineTest COMMAND QtMusicLyricsTimelineTest)

    qt_add_executable(QtMusicImmersivePlaybackLayoutTest
        tests/ui/tst_immersiveplaybacklayout.cpp
        immersiveplaybackpage.cpp
        immersiveplaybackpage.h
        immersivelyricsview.cpp
        immersivelyricsview.h
        ambientbackgroundwidget.cpp
        ambientbackgroundwidget.h
        vinylrecordwidget.cpp
        vinylrecordwidget.h
        audiohorizonwidget.cpp
        audiohorizonwidget.h
        musicslider.cpp
        musicslider.h)
    target_link_libraries(QtMusicImmersivePlaybackLayoutTest PRIVATE
        QtMusicStyleRuntime Qt::Widgets Qt::Test)
    target_include_directories(QtMusicImmersivePlaybackLayoutTest PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicImmersivePlaybackLayoutTest
        COMMAND QtMusicImmersivePlaybackLayoutTest)
    set_tests_properties(QtMusicImmersivePlaybackLayoutTest PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(QtMusicOnlineBridgeTest
        plugineventbus.cpp plugineventbus.h
        tests/plugin_runtime/tst_onlinebridge.cpp
        ${QTMUSIC_ONLINE_PLUGIN_SOURCES})
    target_link_libraries(QtMusicOnlineBridgeTest PRIVATE Qt::Widgets Qt::Test QtMusicIconRuntime)
    target_include_directories(QtMusicOnlineBridgeTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicOnlineBridgeTest COMMAND QtMusicOnlineBridgeTest)
    set_tests_properties(QtMusicOnlineBridgeTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(QtMusicFavoritePresentationTest
        tests/ui/tst_favoritepresentation.cpp
        interface/FavoritePresentation.h)
    target_link_libraries(QtMusicFavoritePresentationTest PRIVATE Qt::Core Qt::Test)
    target_include_directories(QtMusicFavoritePresentationTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicFavoritePresentationTest COMMAND QtMusicFavoritePresentationTest)

    qt_add_executable(QtMusicAdminPluginTest
        tests/plugin_runtime/tst_adminplugin.cpp
        ${QTMUSIC_ADMIN_PLUGIN_SOURCES})
    target_link_libraries(QtMusicAdminPluginTest PRIVATE Qt::Widgets Qt::Test)
    target_include_directories(QtMusicAdminPluginTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicAdminPluginTest COMMAND QtMusicAdminPluginTest)
    set_tests_properties(QtMusicAdminPluginTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(QtMusicUploadPluginTest
        tests/plugin_runtime/tst_uploadplugin.cpp
        ${QTMUSIC_UPLOAD_PLUGIN_SOURCES})
    target_link_libraries(QtMusicUploadPluginTest PRIVATE Qt::Widgets Qt::Test)
    target_include_directories(QtMusicUploadPluginTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicUploadPluginTest COMMAND QtMusicUploadPluginTest)
    set_tests_properties(QtMusicUploadPluginTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(QtMusicTagRuntimeTest
        tests/plugin_runtime/tst_musictagruntime.cpp)
    target_link_libraries(QtMusicTagRuntimeTest PRIVATE
        Qt::Core Qt::Network Qt::Test QtMusicAccountSyncCore)
    target_include_directories(QtMusicTagRuntimeTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicTagRuntimeTest COMMAND QtMusicTagRuntimeTest)
    set_tests_properties(QtMusicTagRuntimeTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(QtMusicTagModerationUiTest
        tests/plugin_runtime/tst_tagmoderationui.cpp
        plugins/upload/uploadmodulepage.cpp
        plugins/upload/uploadmodulepage.h
        plugins/admin/adminpage.cpp
        plugins/admin/adminpage.h
        interface/IMusicUploadService.h
        interface/IMusicTagService.h
        interface/IServerAdministrationService.h)
    target_link_libraries(QtMusicTagModerationUiTest PRIVATE Qt::Widgets Qt::Test)
    target_include_directories(QtMusicTagModerationUiTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(QtMusicTagModerationUiTest PRIVATE
        QTMUSIC_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicTagModerationUiTest COMMAND QtMusicTagModerationUiTest)
    set_tests_properties(QtMusicTagModerationUiTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    qt_add_executable(QtMusicMailboxPluginTest
        tests/plugin_runtime/tst_mailboxplugin.cpp
        ${QTMUSIC_MAILBOX_PLUGIN_SOURCES})
    target_link_libraries(QtMusicMailboxPluginTest PRIVATE Qt::Widgets Qt::Test)
    target_include_directories(QtMusicMailboxPluginTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME QtMusicMailboxPluginTest COMMAND QtMusicMailboxPluginTest)
    set_tests_properties(QtMusicMailboxPluginTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_library(QtMusicLanLibraryPlugin SHARED
    ${QTMUSIC_LAN_PLUGIN_SOURCES}
    plugins/lan_library/lanlibraryplugin.json
    interface/HostMediaTrack.h
    interface/IHostMediaActions.h
    interface/IHostCapabilityProvider.h
    interface/ILanLibraryService.h
    interface/PluginCapabilities.h
)

target_link_libraries(QtMusicLanLibraryPlugin
    PRIVATE
        QtMusicIconRuntime
        Qt::Core
        Qt::Gui
        Qt::Widgets
)

target_include_directories(QtMusicLanLibraryPlugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/lan_library"
)

target_link_libraries(QtMusicMailboxPlugin
    PRIVATE
        Qt::Core
        Qt::Gui
        Qt::Widgets
)

target_include_directories(QtMusicMailboxPlugin PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/mailbox"
)

set(QTMUSIC_MUSIC_ASSISTANT_SOURCES
    plugins/music_assistant/musicassistantplugin.cpp
    plugins/music_assistant/musicassistantplugin.h
    plugins/music_assistant/commandterminalpanel.cpp
    plugins/music_assistant/commandterminalpanel.h
    plugins/music_assistant/feedbackterminalpanel.cpp
    plugins/music_assistant/feedbackterminalpanel.h
    widgets/musiclineedit.cpp
    widgets/musiclineedit.h
)
add_library(QtMusicMusicAssistantPlugin SHARED ${QTMUSIC_MUSIC_ASSISTANT_SOURCES})
target_link_libraries(QtMusicMusicAssistantPlugin PRIVATE Qt::Widgets QtMusicMusicCommandCore)
if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicMusicAssistantTest
        tests/plugin_runtime/tst_musicassistant.cpp ${QTMUSIC_MUSIC_ASSISTANT_SOURCES})
    target_link_libraries(QtMusicMusicAssistantTest PRIVATE Qt::Widgets Qt::Test QtMusicMusicCommandCore)
    target_compile_definitions(QtMusicMusicAssistantTest PRIVATE
        QTMUSIC_MUSIC_ASSISTANT_PLUGIN_PATH="$<TARGET_FILE:QtMusicMusicAssistantPlugin>")
    add_dependencies(QtMusicMusicAssistantTest QtMusicMusicAssistantPlugin)
    add_qtmusic_plugin_runtime_test(QtMusicMusicCommandCapabilityTest
        tests/plugin_runtime/tst_musiccommandcapability.cpp ${QTMUSIC_PLUGIN_MANAGER_TEST_SOURCES})
    target_link_libraries(QtMusicMusicCommandCapabilityTest PRIVATE
        QtMusicMusicCommandCore QtMusicStyleRuntime Qt::Widgets Qt::Network Qt::Sql)
    target_compile_definitions(QtMusicMusicCommandCapabilityTest PRIVATE
        QTMUSIC_MUSIC_ASSISTANT_PLUGIN_PATH="$<TARGET_FILE:QtMusicMusicAssistantPlugin>")
    add_dependencies(QtMusicMusicCommandCapabilityTest QtMusicMusicAssistantPlugin)
    set_tests_properties(QtMusicMusicCommandCapabilityTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_test(NAME QtMusicMusicAssistantTest COMMAND QtMusicMusicAssistantTest)
    set_tests_properties(QtMusicMusicAssistantTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

set_target_properties(
    QtMusicMusicAssistantPlugin
    QtMusicPlaylistPlugin
    QtMusicMvPlayerPlugin
    QtMusicVisualizerPlugin
    QtMusicDesktopPetPlugin
    QtMusicThemeSwitcherPlugin
    QtMusicUploadPlugin
    QtMusicMailboxPlugin
    QtMusicOnlineMusicPlugin
    QtMusicAdminPlugin
    QtMusicLanLibraryPlugin
    PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app_plugins"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app_plugins"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app_plugins"
)

add_custom_command(TARGET QtMusicPlaylistPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicPlaylistPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying playlist plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicMusicAssistantPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicMusicAssistantPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
)

add_custom_command(TARGET QtMusicMvPlayerPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicMvPlayerPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying MV player plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicDesktopPetPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicDesktopPetPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying desktop pet plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicVisualizerPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicVisualizerPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying visualizer plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicThemeSwitcherPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicThemeSwitcherPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying theme switcher plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicUploadPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicUploadPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying upload plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicMailboxPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicMailboxPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying mailbox plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicOnlineMusicPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicOnlineMusicPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying online music plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicAdminPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicAdminPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying administrator plugin to QtMusic app_plugins directory"
)

add_custom_command(TARGET QtMusicLanLibraryPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicLanLibraryPlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMENT "Copying LAN library plugin to QtMusic app_plugins directory"
)

add_dependencies(
    QtMusic
    QtMusicMusicAssistantPlugin
    QtMusicVisualizerPlugin
    QtMusicDesktopPetPlugin
    QtMusicPlaylistPlugin
    QtMusicMvPlayerPlugin
    QtMusicThemeSwitcherPlugin
    QtMusicUploadPlugin
    QtMusicMailboxPlugin
    QtMusicOnlineMusicPlugin
    QtMusicAdminPlugin
    QtMusicLanLibraryPlugin
)

# Optional MyLog integration.
if(TARGET Qt6::Multimedia)
    add_subdirectory(assistant_voice)
endif()

set(MYLOG_ROOT "${CMAKE_SOURCE_DIR}/Thired-party/MyLog")
set(MYLOG_INCLUDE_DIR "${MYLOG_ROOT}/include")
set(MYLOG_LIB_DIR "${MYLOG_ROOT}/lib")
set(MYLOG_BIN_DIR "${MYLOG_ROOT}/bin")

if(EXISTS "${MYLOG_INCLUDE_DIR}/m_mylog.h")
    message(STATUS "Found MyLog headers at: ${MYLOG_INCLUDE_DIR}")
    target_include_directories(QtMusic PRIVATE "${MYLOG_INCLUDE_DIR}")

    find_library(MYLOG_LIBRARY NAMES mylog PATHS "${MYLOG_LIB_DIR}" NO_DEFAULT_PATH)
    if(MYLOG_LIBRARY)
        message(STATUS "Found MyLog library: ${MYLOG_LIBRARY}")
        target_link_libraries(QtMusic PRIVATE ${MYLOG_LIBRARY})
    else()
        message(WARNING "MyLog headers found but mylog.lib not found in ${MYLOG_LIB_DIR}")
    endif()

    file(GLOB MYLOG_DLLS "${MYLOG_BIN_DIR}/*.dll")
    if(MYLOG_DLLS)
        add_custom_command(TARGET QtMusic POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MYLOG_DLLS} $<TARGET_FILE_DIR:QtMusic>
            COMMENT "Copying MyLog DLLs to output directory"
        )
    endif()
else()
    message(STATUS "MyLog not found at ${MYLOG_INCLUDE_DIR}, building without external MyLog")
endif()

# If the project contains a local VLC SDK, use it.
set(VLC_LOCAL_DIR "${CMAKE_SOURCE_DIR}/VLC")
if(EXISTS "${VLC_LOCAL_DIR}")
    message(STATUS "Using local VLC directory: ${VLC_LOCAL_DIR}")

    target_include_directories(QtMusic PRIVATE "${VLC_LOCAL_DIR}")
    target_include_directories(QtMusicPlaylistPlugin PRIVATE "${VLC_LOCAL_DIR}")
    target_include_directories(QtMusicMvPlayerPlugin PRIVATE "${VLC_LOCAL_DIR}")

    find_path(LIBVLC_INCLUDE_DIR NAMES vlc.h PATHS "${VLC_LOCAL_DIR}/vlc" NO_DEFAULT_PATH)
    if(LIBVLC_INCLUDE_DIR)
        message(STATUS "Found libVLC headers at: ${LIBVLC_INCLUDE_DIR}")
    else()
        message(WARNING "libVLC headers not found in ${VLC_LOCAL_DIR}/vlc")
    endif()

    find_library(LIBVLC_LIBRARY NAMES libvlc vlc PATHS "${VLC_LOCAL_DIR}/lib" NO_DEFAULT_PATH)
    find_library(LIBVLCCORE_LIBRARY NAMES libvlccore vlccore PATHS "${VLC_LOCAL_DIR}/lib" NO_DEFAULT_PATH)
    if(LIBVLC_LIBRARY AND LIBVLCCORE_LIBRARY)
        message(STATUS "Found libVLC library: ${LIBVLC_LIBRARY}")
        message(STATUS "Found libVLCcore library: ${LIBVLCCORE_LIBRARY}")
        target_link_libraries(QtMusic PRIVATE ${LIBVLC_LIBRARY} ${LIBVLCCORE_LIBRARY})
        target_link_libraries(QtMusicPlaylistPlugin PRIVATE ${LIBVLC_LIBRARY} ${LIBVLCCORE_LIBRARY})
        target_link_libraries(QtMusicMvPlayerPlugin PRIVATE ${LIBVLC_LIBRARY} ${LIBVLCCORE_LIBRARY})
    elseif(LIBVLC_LIBRARY)
        message(STATUS "Found libVLC library: ${LIBVLC_LIBRARY}")
        target_link_libraries(QtMusic PRIVATE ${LIBVLC_LIBRARY})
        target_link_libraries(QtMusicPlaylistPlugin PRIVATE ${LIBVLC_LIBRARY})
        target_link_libraries(QtMusicMvPlayerPlugin PRIVATE ${LIBVLC_LIBRARY})
    else()
        message(STATUS "libVLC .lib not found; VLC playback runtime remains unresolved")
    endif()

    if(TARGET QtMusicStartupSplashTest AND LIBVLC_LIBRARY)
        target_sources(QtMusicStartupSplashTest PRIVATE vlcruntime.cpp vlcruntime.h)
        target_include_directories(QtMusicStartupSplashTest PRIVATE "${VLC_LOCAL_DIR}")
        target_link_libraries(QtMusicStartupSplashTest PRIVATE ${LIBVLC_LIBRARY})
        target_compile_definitions(QtMusicStartupSplashTest PRIVATE QTMUSIC_STARTUP_TEST_VLC=1)
    endif()

    if(BUILD_TESTING AND TARGET Qt6::Test AND LIBVLC_LIBRARY)
        qt_add_executable(QtMusicMvPlayerTest
            tests/plugin_runtime/tst_mvplayer.cpp
            listitembox.cpp listitembox.h
            ${QTMUSIC_MV_PLAYER_SOURCES}
        )
        target_include_directories(QtMusicMvPlayerTest PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}" "${VLC_LOCAL_DIR}")
        target_link_libraries(QtMusicMvPlayerTest PRIVATE
            Qt::Core Qt::Gui Qt::Widgets Qt::Test Qt::Network QtMusicIconRuntime ${LIBVLC_LIBRARY})
        set_target_properties(QtMusicMvPlayerTest PROPERTIES WIN32_EXECUTABLE FALSE)
        target_compile_definitions(QtMusicMvPlayerTest PRIVATE
            MV_PLAYER_PLUGIN_PATH="$<TARGET_FILE:QtMusicMvPlayerPlugin>"
            MV_PLAYER_TEST_VLC_DIR="${VLC_LOCAL_DIR}")
        if(MSVC)
            target_compile_options(QtMusicMvPlayerTest PRIVATE /utf-8)
        endif()
        add_dependencies(QtMusicMvPlayerTest QtMusicMvPlayerPlugin)
        qt_add_executable(QtMusicPluginLayoutAuditTest
            tests/ui/tst_pluginlayoutaudit.cpp
            plugins/admin/adminpage.cpp plugins/admin/adminpage.h
            plugins/upload/uploadmodulepage.cpp plugins/upload/uploadmodulepage.h
            plugins/mailbox/mailboxmodulepage.cpp plugins/mailbox/mailboxmodulepage.h
            plugins/online_music/onlinemusicpage.cpp plugins/online_music/onlinemusicpage.h
            plugins/online_music/accountpanel.cpp plugins/online_music/accountpanel.h
            plugins/lan_library/lanlibrarypage.cpp plugins/lan_library/lanlibrarypage.h
            plugins/lan_library/lanlibrarymodel.cpp plugins/lan_library/lanlibrarymodel.h
            plugins/mv_player/mvplayerpage.cpp plugins/mv_player/mvplayerpage.h
            plugins/mv_player/mvcatalogwidget.cpp plugins/mv_player/mvcatalogwidget.h
            plugins/mv_player/mvvideobackend.cpp plugins/mv_player/mvvideobackend.h
            pluginconfigmanager.cpp plugincorepaths.cpp images.qrc)
        target_include_directories(QtMusicPluginLayoutAuditTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${VLC_LOCAL_DIR}")
        target_link_libraries(QtMusicPluginLayoutAuditTest PRIVATE QtMusicStyleRuntime QtMusicLibraryCore
            QtMusicMusicCommandCore QtMusicIconRuntime Qt::Widgets Qt::Test Qt::Network ${LIBVLC_LIBRARY})
        target_compile_definitions(QtMusicPluginLayoutAuditTest PRIVATE
            QTMUSIC_UI_PLUGIN_DIR="$<TARGET_FILE_DIR:QtMusicPlaylistPlugin>"
            QTMUSIC_UI_PLUGIN_PREFIX="${CMAKE_SHARED_LIBRARY_PREFIX}"
            QTMUSIC_UI_PLUGIN_SUFFIX="${CMAKE_SHARED_LIBRARY_SUFFIX}")
        if(MSVC)
            target_compile_options(QtMusicPluginLayoutAuditTest PRIVATE /utf-8)
        endif()
        set_target_properties(QtMusicPluginLayoutAuditTest PROPERTIES WIN32_EXECUTABLE FALSE)
        add_dependencies(QtMusicPluginLayoutAuditTest QtMusicPlaylistPlugin QtMusicThemeSwitcherPlugin
            QtMusicMusicAssistantPlugin QtMusicDesktopPetPlugin QtMusicVisualizerPlugin)
        add_test(NAME QtMusicPluginLayoutAuditTest COMMAND QtMusicPluginLayoutAuditTest
            -o "${CMAKE_CURRENT_BINARY_DIR}/QtMusicPluginLayoutAuditTest-result.txt,txt")
        set_tests_properties(QtMusicPluginLayoutAuditTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        if(TARGET QtMusicMusicCommandCapabilityTest)
            target_compile_definitions(QtMusicMusicCommandCapabilityTest PRIVATE
                QTMUSIC_MV_PLAYER_PLUGIN_PATH="$<TARGET_FILE:QtMusicMvPlayerPlugin>")
            add_dependencies(QtMusicMusicCommandCapabilityTest QtMusicMvPlayerPlugin)
        endif()
        add_test(NAME QtMusicMvPlayerTest COMMAND QtMusicMvPlayerTest
            -o "${CMAKE_CURRENT_BINARY_DIR}/QtMusicMvPlayerTest-result.txt,txt")
        if(WIN32)
            set_tests_properties(QtMusicMvPlayerTest PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=windows")
        else()
            set_tests_properties(QtMusicMvPlayerTest PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        endif()
    endif()

    if(BUILD_TESTING AND LIBVLC_LIBRARY)
        qt_add_executable(QtMusicVlcPlaybackEndTest
            tests/playback/tst_vlcplaybackendend.cpp
            playbackbackend.h
            vlcplaybackbackend.cpp vlcplaybackbackend.h
            vlceventbridge.cpp vlceventbridge.h
            vlceventmailbox.cpp vlceventmailbox.h
            vlcruntime.cpp vlcruntime.h
        )
        target_include_directories(QtMusicVlcPlaybackEndTest PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}" "${VLC_LOCAL_DIR}")
        target_link_libraries(QtMusicVlcPlaybackEndTest PRIVATE
            Qt::Core Qt::Test QtMusicAudioOutputCore ${LIBVLC_LIBRARY})
        add_test(NAME QtMusicVlcPlaybackEndTest COMMAND QtMusicVlcPlaybackEndTest)
    endif()

    file(GLOB VLC_DLLS "${VLC_LOCAL_DIR}/*.dll")
    if(VLC_DLLS)
        add_custom_command(TARGET QtMusic POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${VLC_DLLS} $<TARGET_FILE_DIR:QtMusic>
            COMMENT "Copying VLC DLLs to output directory"
        )
    endif()

    set(VLC_PLUGINS_DIR "${VLC_LOCAL_DIR}/plugins")
    if(EXISTS "${VLC_PLUGINS_DIR}")
        add_custom_command(TARGET QtMusic POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E remove_directory "$<TARGET_FILE_DIR:QtMusic>/plugins"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${VLC_PLUGINS_DIR}" "$<TARGET_FILE_DIR:QtMusic>/plugins"
            COMMENT "Copying VLC plugins to output directory"
        )
    else()
        message(WARNING "VLC plugins directory not found at ${VLC_PLUGINS_DIR}")
    endif()
endif()

include(GNUInstallDirs)

install(TARGETS QtMusic
    BUNDLE  DESTINATION .
        RUNTIME DESTINATION .
        LIBRARY DESTINATION .
)

install(TARGETS QtMusicPlaylistPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

install(TARGETS QtMusicVisualizerPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

install(TARGETS QtMusicMvPlayerPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

install(TARGETS QtMusicThemeSwitcherPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

install(TARGETS QtMusicDesktopPetPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

install(TARGETS QtMusicMusicAssistantPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)
install(FILES plugins/desktop_pet/assets/LICENSE-WHALE-GIRL
              plugins/desktop_pet/assets/NOTICE.md
        DESTINATION licenses/desktop_pet)

install(TARGETS QtMusicUploadPlugin QtMusicMailboxPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

install(TARGETS QtMusicOnlineMusicPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

install(TARGETS QtMusicAdminPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

install(TARGETS QtMusicLanLibraryPlugin
    RUNTIME DESTINATION app_plugins
    LIBRARY DESTINATION app_plugins
)

qt_generate_deploy_app_script(
    TARGET QtMusic
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})

install(CODE [[
    set(_flat_bin_dir "${CMAKE_INSTALL_PREFIX}/bin")
    if(EXISTS "${_flat_bin_dir}")
        file(GLOB _flat_files LIST_DIRECTORIES false "${_flat_bin_dir}/*")
        foreach(_flat_file IN LISTS _flat_files)
            file(COPY "${_flat_file}" DESTINATION "${CMAKE_INSTALL_PREFIX}")
        endforeach()
    endif()
]])
