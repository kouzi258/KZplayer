add_library(QtMusicAssistantVoiceCore STATIC
    voicemcpclient.cpp voicemcpclient.h voicewav.cpp voicewav.h
    assistantvoiceruntime.cpp assistantvoiceruntime.h)
target_link_libraries(QtMusicAssistantVoiceCore PUBLIC Qt::Core Qt::Multimedia)
target_include_directories(QtMusicAssistantVoiceCore PUBLIC "${PROJECT_SOURCE_DIR}")
set_target_properties(QtMusicAssistantVoiceCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(QtMusicAssistantVoiceCore PRIVATE /utf-8)
endif()
target_link_libraries(QtMusic PRIVATE QtMusicAssistantVoiceCore)
target_compile_definitions(QtMusic PRIVATE QTMUSIC_HAS_ASSISTANT_VOICE=1)

set(QTMUSIC_DEEPSEEK_VOICE_SOURCES
    ${PROJECT_SOURCE_DIR}/plugins/deepseek_voice/deepseekvoiceplugin.cpp
    ${PROJECT_SOURCE_DIR}/plugins/deepseek_voice/deepseekvoiceplugin.h)
add_library(QtMusicDeepSeekVoicePlugin SHARED ${QTMUSIC_DEEPSEEK_VOICE_SOURCES})
target_link_libraries(QtMusicDeepSeekVoicePlugin PRIVATE Qt::Widgets)
target_include_directories(QtMusicDeepSeekVoicePlugin PRIVATE "${PROJECT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(QtMusicDeepSeekVoicePlugin PRIVATE /utf-8)
endif()
set_target_properties(QtMusicDeepSeekVoicePlugin PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app_plugins"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app_plugins"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/app_plugins")
add_custom_command(TARGET QtMusicDeepSeekVoicePlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtMusic>/app_plugins"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:QtMusicDeepSeekVoicePlugin>" "$<TARGET_FILE_DIR:QtMusic>/app_plugins")
add_dependencies(QtMusic QtMusicDeepSeekVoicePlugin)
install(TARGETS QtMusicDeepSeekVoicePlugin RUNTIME DESTINATION app_plugins LIBRARY DESTINATION app_plugins)

if(BUILD_TESTING AND TARGET Qt6::Test)
    qt_add_executable(QtMusicAssistantVoiceTest ${PROJECT_SOURCE_DIR}/tests/assistant_voice/tst_assistantvoice.cpp)
    target_link_libraries(QtMusicAssistantVoiceTest PRIVATE QtMusicAssistantVoiceCore Qt::Test)
    qt_add_executable(QtMusicDeepSeekVoiceTest ${PROJECT_SOURCE_DIR}/tests/plugin_runtime/tst_deepseekvoice.cpp
        ${QTMUSIC_DEEPSEEK_VOICE_SOURCES})
    target_link_libraries(QtMusicDeepSeekVoiceTest PRIVATE Qt::Widgets Qt::Test QtMusicAssistantVoiceCore)
    target_compile_definitions(QtMusicDeepSeekVoiceTest PRIVATE QTMUSIC_VOICE_PLUGIN_PATH="$<TARGET_FILE:QtMusicDeepSeekVoicePlugin>")
    add_dependencies(QtMusicDeepSeekVoiceTest QtMusicDeepSeekVoicePlugin)
    if(TARGET QtMusicDesktopPetTest)
        target_compile_definitions(QtMusicDesktopPetTest PRIVATE QTMUSIC_VOICE_PLUGIN_PATH="$<TARGET_FILE:QtMusicDeepSeekVoicePlugin>")
        add_dependencies(QtMusicDesktopPetTest QtMusicDeepSeekVoicePlugin)
    endif()
    if(MSVC)
        target_compile_options(QtMusicAssistantVoiceTest PRIVATE /utf-8)
        target_compile_options(QtMusicDeepSeekVoiceTest PRIVATE /utf-8)
    endif()
    add_test(NAME QtMusicAssistantVoiceTest COMMAND QtMusicAssistantVoiceTest)
    add_test(NAME QtMusicDeepSeekVoiceTest COMMAND QtMusicDeepSeekVoiceTest)
    add_test(NAME QtMusicDeepSeekVoiceOwnershipCheck COMMAND "${CMAKE_COMMAND}"
        "-DQTMUSIC_SOURCE_DIR=${PROJECT_SOURCE_DIR}" -P "${PROJECT_SOURCE_DIR}/scripts/check_deepseek_voice.cmake")
    set_tests_properties(QtMusicDeepSeekVoiceTest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
