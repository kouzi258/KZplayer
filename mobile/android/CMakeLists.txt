find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2)

qt_add_executable(QtMusicMobile main.cpp mobilesession.cpp mobilesession.h
    mobilelibrary.cpp mobilelibrary.h mobilelistmodel.cpp mobilelistmodel.h
    mobileplayer.cpp mobileplayer.h)
target_compile_features(QtMusicMobile PRIVATE cxx_std_17)
target_include_directories(QtMusicMobile PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(QtMusicMobile PRIVATE Qt::Quick Qt::QuickControls2 QtMusicAccountSyncCore
    QtMusicLanConnectionCore QtMusicLibraryCore QtMusicUserDataCore)
target_sources(QtMusicMobile PRIVATE
    ../../platform/android/androidcredentialcipher.cpp
    ../../platform/android/androidcredentialcipher.h
    ../../platform/android/androidcredentialstores.cpp
    ../../platform/android/androidcredentialstores.h)
if(MSVC)
    target_compile_options(QtMusicMobile PRIVATE /utf-8)
endif()

qt_add_qml_module(QtMusicMobile
    URI QtMusic.Mobile VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES qml/Main.qml qml/ServerPage.qml qml/AccountPage.qml
              qml/ActionButton.qml qml/InputField.qml qml/LibraryPage.qml
              qml/PlaylistsPage.qml qml/InboxPage.qml qml/SettingsPage.qml
              qml/SheetDialog.qml qml/EmptyState.qml qml/StartupFailure.qml qml/PageHeading.qml
              qml/MiniPlayer.qml qml/PlayerSheet.qml qml/PlaybackSettings.qml)
qt_add_resources(QtMusicMobile mobile_theme_tokens
    PREFIX "/mobile/themes" BASE "${PROJECT_SOURCE_DIR}/styles/themes"
    FILES "${PROJECT_SOURCE_DIR}/styles/themes/studio_light.json"
          "${PROJECT_SOURCE_DIR}/styles/themes/stage_dark.json")
qt_add_resources(QtMusicMobile mobile_illustrations
    PREFIX "/scenes" BASE "${PROJECT_SOURCE_DIR}/styles/scenes"
    FILES "${PROJECT_SOURCE_DIR}/styles/scenes/lake-sunset.png"
          "${PROJECT_SOURCE_DIR}/styles/scenes/lake-nocturne.png")

if(ANDROID)
    set_target_properties(QtMusicMobile PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/package"
        QT_ANDROID_MIN_SDK_VERSION 29
        QT_ANDROID_PACKAGE_NAME "com.qtmusic.mobile"
        QT_ANDROID_VERSION_CODE 1
        QT_ANDROID_VERSION_NAME "0.1.0")
endif()
