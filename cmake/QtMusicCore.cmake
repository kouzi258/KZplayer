add_library(QtMusicMusicCommandCore STATIC
    music_commands/musiccommandexecutor.h
    music_commands/musiccommandparser.cpp
    music_commands/musiccommandcatalog.cpp
    music_commands/toolreadmes.qrc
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
    music_assistant/spokenplan.cpp music_assistant/spokenplan.h
    music_assistant/spokenlibrary.cpp music_assistant/spokenlibrary.h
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
    user_data/applicationpaths.h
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
    library_core/librarydatabase.cpp
    library_core/librarydatabase_p.h
    library_core/libraryschema.cpp
    library_core/legacyimport.cpp
    library_core/remotecatalogwriter.cpp
    library_core/audioformats.h
    library_core/localfilescan.cpp
    library_core/localfilescan_p.h
    library_core/librarymvstore.cpp library_core/librarymvstore.h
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

add_library(QtMusicMvStreamCore STATIC
    lan_connection/lanmvclient.cpp lan_connection/lanmvclient.h
    library_core/mvlibrarybridge.cpp library_core/mvlibrarybridge.h)
target_link_libraries(QtMusicMvStreamCore PUBLIC QtMusicLibraryCore QtMusicMediaCacheCore QtMusicLanConnectionCore Qt::Network)
target_include_directories(QtMusicMvStreamCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(QtMusicMvStreamCore PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(QtMusicPlaybackStateCore STATIC
    playback_state/playbackstatestore.cpp playback_state/playbackstatestore.h
    playback_state/playbacksessionruntime.cpp playback_state/playbacksessionruntime.h)
target_link_libraries(QtMusicPlaybackStateCore PUBLIC Qt::Core Qt::Sql)
target_include_directories(QtMusicPlaybackStateCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(QtMusicPlaybackStateCore PRIVATE /utf-8)
endif()

# These libraries can be linked into an Android shared application library as
# well as the desktop executable. Do not pull Widgets or a playback engine here.
foreach(core_target IN ITEMS
        QtMusicMusicCommandCore QtMusicAssistantChatCore QtMusicUserDataCore
        QtMusicLanConnectionCore QtMusicAccountSyncCore QtMusicLibraryCore
        QtMusicMusicTools QtMusicLanLibraryCore QtMusicUserTaskCore
        QtMusicMediaResolutionCore QtMusicMediaCacheCore QtMusicMvStreamCore
        QtMusicPlaybackStateCore)
    target_compile_features(${core_target} PUBLIC cxx_std_17)
    set_target_properties(${core_target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        target_compile_options(${core_target} PRIVATE /utf-8)
    endif()
endforeach()
