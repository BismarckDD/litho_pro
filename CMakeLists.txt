cmake_minimum_required(VERSION 3.21)

project(LithoProMiniLoop VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(WIN32)
    enable_language(RC)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)

add_library(lithocore
    src/measurementruler.cpp
    src/measurementruler.h
    src/opticalbridge.cpp
    src/opticalbridge.h
    src/processlibrary.cpp
    src/processlibrary.h
    src/processmodel.cpp
    src/processmodel.h
    src/snapshotserialization.cpp
    src/snapshotserialization.h
)
target_link_libraries(lithocore PUBLIC Qt6::Core Qt6::Gui)
target_include_directories(lithocore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_executable(lithopro WIN32
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/opticalpreviewdialog.cpp
    src/opticalpreviewdialog.h
    src/processview3d.cpp
    src/processview3d.h
    src/workflowcanvas.cpp
    src/workflowcanvas.h
    resources.qrc
)
target_link_libraries(lithopro PRIVATE
    lithocore
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
)

# Keep the worker beside the application; the optical engine is independently configured.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/optical")
configure_file(optical/worker.py "${CMAKE_BINARY_DIR}/optical/worker.py" COPYONLY)
if(EXISTS "${CMAKE_SOURCE_DIR}/optical/local-runtime.json")
    configure_file(optical/local-runtime.json "${CMAKE_BINARY_DIR}/optical/local-runtime.json" COPYONLY)
endif()

if(WIN32)
    target_sources(lithopro PRIVATE windows.rc)
    set_target_properties(lithopro PROPERTIES OUTPUT_NAME "LithoPro")

    get_target_property(QT_QMAKE_EXECUTABLE Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(QT_BIN_DIRECTORY "${QT_QMAKE_EXECUTABLE}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${QT_BIN_DIRECTORY}" REQUIRED)
    add_custom_command(TARGET lithopro POST_BUILD
        COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                --no-translations
                --compiler-runtime
                "$<TARGET_FILE:lithopro>"
        COMMENT "Deploying Qt 6 runtime beside LithoPro.exe"
        VERBATIM
    )
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    add_executable(lithocore_tests tests/test_processmodel.cpp)
    target_link_libraries(lithocore_tests PRIVATE lithocore Qt6::Test)
    add_test(NAME lithocore_tests COMMAND lithocore_tests)

    add_executable(processlibrary_tests tests/test_processlibrary.cpp)
    target_link_libraries(processlibrary_tests PRIVATE lithocore Qt6::Test)
    add_test(NAME processlibrary_tests COMMAND processlibrary_tests)

    add_executable(opticalbridge_tests tests/test_opticalbridge.cpp)
    target_link_libraries(opticalbridge_tests PRIVATE lithocore Qt6::Test)
    add_test(NAME opticalbridge_tests COMMAND opticalbridge_tests)

    add_executable(opticalpreview_tests tests/test_opticalpreview.cpp src/opticalpreviewdialog.cpp)
    target_link_libraries(opticalpreview_tests PRIVATE lithocore Qt6::Test Qt6::Widgets)
    add_test(NAME opticalpreview_tests COMMAND opticalpreview_tests)
    set_tests_properties(opticalpreview_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QOffscreenIntegrationPlugin>"
        TIMEOUT 45)

endif()
