cmake_minimum_required(VERSION 3.16)

project(DesktopLLMHelper VERSION 0.1.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "DesktopLLMHelper is supported only on Windows.")
endif()

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

# Вся логика приложения собирается в статическую библиотеку, чтобы ее могли использовать тесты.
add_library(DesktopLLMHelperCore STATIC
        apptheme.cpp
        apptheme.h
        chatmarkdown.cpp
        chatmarkdown.h
        chatwindow.cpp
        chatwindow.h
        clipboardutils.cpp
        clipboardutils.h
        configstore.cpp
        configstore.h
        fontselectbox.cpp
        fontselectbox.h
        hotkeymanager.cpp
        hotkeymanager.h
        llmapi.cpp
        llmapi.h
        llmrequest.cpp
        llmrequest.h
        mainwindow.cpp
        mainwindow.h
        mainwindow.ui
        markdownview.cpp
        markdownview.h
        modelinfo.h
        modellistloader.cpp
        modellistloader.h
        modelselectbox.cpp
        modelselectbox.h
        modelsetupwidget.cpp
        modelsetupwidget.h
        providertemplates.cpp
        providertemplates.h
        providerswidget.cpp
        providerswidget.h
        screenutils.h
        searchableselectbox.cpp
        searchableselectbox.h
        tasktabbar.cpp
        tasktabbar.h
        tasktemplates.cpp
        tasktemplates.h
        taskwidget.cpp
        taskwidget.h
        taskwidget.ui
        taskwindow.cpp
        taskwindow.h
)

target_link_libraries(DesktopLLMHelperCore
        PUBLIC
        Qt6::Widgets
        Qt6::Network
        user32
        crypt32
)

target_include_directories(DesktopLLMHelperCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(MSVC)
    # Для MSVC: обеспечить корректное значение __cplusplus
    target_compile_options(DesktopLLMHelperCore PUBLIC "/permissive-" "/Zc:__cplusplus")
else()
    target_compile_options(DesktopLLMHelperCore PRIVATE -Wall -Wextra)
endif()

qt_add_executable(DesktopLLMHelper
        MANUAL_FINALIZATION
        main.cpp
        resources/app.rc
        resources/resources.qrc
)

target_link_libraries(DesktopLLMHelper PRIVATE DesktopLLMHelperCore)

set_target_properties(DesktopLLMHelper PROPERTIES
        WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS DesktopLLMHelper
        BUNDLE DESTINATION .
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

qt_finalize_executable(DesktopLLMHelper)

option(DESKTOPLLMHELPER_BUILD_TESTS "Build unit tests" ON)
if(DESKTOPLLMHELPER_BUILD_TESTS)
    find_package(Qt6 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        enable_testing()
        add_subdirectory(tests)
    else()
        message(STATUS "Qt6::Test not found, unit tests are disabled.")
    endif()
endif()
