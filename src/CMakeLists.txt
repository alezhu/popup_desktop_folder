set(POPUPDESKTOPFOLDERS_SOURCES
    main.cpp
    App.cpp
    App.h
    AppSettings.h
    DesktopView.cpp
    DesktopView.h
    FolderContents.cpp
    FolderContents.h
    IconCache.cpp
    IconCache.h
    LayoutEngine.cpp
    LayoutEngine.h
    Localization.h
    Log.h
    MainWindow.cpp
    MainWindow.h
    Messages.h
    MouseHook.cpp
    MouseHook.h
    framework.h
    pch.cpp
    pch.h
    PopupBackdrop.cpp
    PopupBackdrop.h
    PopupContextMenu.cpp
    PopupContextMenu.h
    PopupWindow.cpp
    PopupWindow.h
    RoundedRectMask.h
    SettingsDialog.h
    AboutDialog.h
    targetver.h
    VersionHelper.h
    resource.h
    PopupDesktopFolders.rc
)

# The application manifest identity carries the release version, like the
# resource version, so it is generated from VERSION instead of being edited
# by hand on every release.
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/PopupDesktopFolders.manifest.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PopupDesktopFolders.manifest"
    @ONLY)

add_executable(PopupDesktopFolders WIN32
    ${POPUPDESKTOPFOLDERS_SOURCES}
    "${CMAKE_CURRENT_BINARY_DIR}/PopupDesktopFolders.manifest")

target_compile_definitions(PopupDesktopFolders PRIVATE
    _WINDOWS
    VERSION_STRING="${PROJECT_VERSION}"
)

set_target_properties(PopupDesktopFolders PROPERTIES
    OUTPUT_NAME "${APP_EXE_NAME}"
    WIN32_EXECUTABLE TRUE
)

target_include_directories(PopupDesktopFolders PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_precompile_headers(PopupDesktopFolders PRIVATE pch.h)

add_custom_command(TARGET PopupDesktopFolders POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/../locales"
        "$<TARGET_FILE_DIR:PopupDesktopFolders>/locales"
    COMMENT "Copying localization files")

target_link_libraries(PopupDesktopFolders PRIVATE
    kernel32
    user32
    gdi32
    msimg32
    shlwapi
    shell32
    comctl32
    uxtheme
    dwmapi
    ole32
    oleaut32
    uuid
    shcore
    version
)
