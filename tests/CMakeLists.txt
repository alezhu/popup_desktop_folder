set(TESTS_SOURCES
    TestMain.cpp
    TestHarness.h
    LayoutEngineTests.h
    AppSettingsTests.h
    LocalizationTests.h
    FolderContentsTests.h
    IconCacheTests.h
    RoundedRectMaskTests.h
    "${CMAKE_SOURCE_DIR}/src/LayoutEngine.cpp"
    "${CMAKE_SOURCE_DIR}/src/FolderContents.cpp"
    "${CMAKE_SOURCE_DIR}/src/IconCache.cpp"
    "${CMAKE_SOURCE_DIR}/src/DesktopView.cpp"
)

add_executable(PopupDesktopFoldersTests ${TESTS_SOURCES})

target_compile_definitions(PopupDesktopFoldersTests PRIVATE
    _CONSOLE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_include_directories(PopupDesktopFoldersTests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

# Output directory: bin/tests/<ARCH>/<CONFIG>/
if(CMAKE_CONFIGURATION_TYPES)
    foreach(OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES})
        string(TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIG_UPPER)
        set_target_properties(PopupDesktopFoldersTests PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIG_UPPER} "${CMAKE_SOURCE_DIR}/bin/tests/${ARCH_DIR}/${OUTPUTCONFIG}"
        )
    endforeach()
elseif(CMAKE_BUILD_TYPE)
    set_target_properties(PopupDesktopFoldersTests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin/tests/${ARCH_DIR}/${CMAKE_BUILD_TYPE}"
    )
endif()

target_link_libraries(PopupDesktopFoldersTests PRIVATE
    kernel32
    user32
    gdi32
    shlwapi
    shell32
    comctl32
    ole32
)

# Register CTest test
add_test(NAME PopupDesktopFoldersTests COMMAND PopupDesktopFoldersTests)
