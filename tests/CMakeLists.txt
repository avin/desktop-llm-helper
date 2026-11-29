function(desktopllmhelper_add_test name)
    qt_add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE DesktopLLMHelperCore Qt6::Test)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${name} COMMAND ${name})
    # Тесты окон работают без рабочего стола; DLL Qt берутся из установки Qt.
    set_tests_properties(${name} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            TIMEOUT 120)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
        set_tests_properties(${name} PROPERTIES
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}")
    endif()
endfunction()

desktopllmhelper_add_test(tst_llmapi tst_llmapi.cpp)
desktopllmhelper_add_test(tst_configstore tst_configstore.cpp)
desktopllmhelper_add_test(tst_llmrequest tst_llmrequest.cpp fakehttpserver.h)
desktopllmhelper_add_test(tst_chatwindow tst_chatwindow.cpp fakehttpserver.h)
desktopllmhelper_add_test(tst_tasktemplates tst_tasktemplates.cpp)
# Сквозной тест на реальном рабочем столе (SendInput, буфер обмена, хуки). Без
# DESKTOPLLMHELPER_DESKTOP_TESTS=1 все проверки пропускаются.
desktopllmhelper_add_test(tst_desktop tst_desktop.cpp fakehttpserver.h)
set_tests_properties(tst_desktop PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
