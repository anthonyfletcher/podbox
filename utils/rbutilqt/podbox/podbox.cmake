#
# The PodBox Installer: Rockbox Utility built with PODBOX_INSTALLER on,
# which brands it and adds the files in this folder. Included at the end of
# rbutilqt/CMakeLists.txt, where its targets all exist.
#
# All files in this archive are subject to the GNU General Public License.
# See the file COPYING in the source tree root for full license agreement.
#

# Included from rbutilqt/CMakeLists.txt: CMAKE_CURRENT_SOURCE_DIR is still
# rbutilqt/, and CMAKE_CURRENT_LIST_DIR is this folder.
set(PODBOX_DIR ${CMAKE_CURRENT_LIST_DIR})
set(RBUTIL_DIR ${CMAKE_CURRENT_SOURCE_DIR})

# The define reaches every file that has a PodBox hook, through rbbase's
# PUBLIC definitions.
target_compile_definitions(rbbase PUBLIC PODBOX_INSTALLER)

# h2_btfile's extraction, for the H2's Bluetooth file
add_library(h2btfile STATIC ${RBUTIL_DIR}/../../tools/h2_btfile/h2_btfile.c)
target_compile_definitions(h2btfile PRIVATE H2_BTFILE_LIB)
target_include_directories(h2btfile PUBLIC ${RBUTIL_DIR}/../../tools/h2_btfile)
set_property(TARGET h2btfile PROPERTY C_STANDARD 11)
set_property(TARGET h2btfile PROPERTY C_EXTENSIONS ON)

target_sources(RockboxUtility PRIVATE
    ${PODBOX_DIR}/podboxh2.cpp
    ${PODBOX_DIR}/podboxh2.h
    ${PODBOX_DIR}/podboxinstalltab.cpp
    ${PODBOX_DIR}/podboxinstalltab.h
    ${PODBOX_DIR}/podboxjobs.cpp
    ${PODBOX_DIR}/podboxjobs.h
    ${PODBOX_DIR}/podboxlibrary.cpp
    ${PODBOX_DIR}/podboxlibrary.h
    ${PODBOX_DIR}/podboxlists.cpp
    ${PODBOX_DIR}/podboxlists.h
    ${PODBOX_DIR}/podboxmain.cpp
    ${PODBOX_DIR}/podboxmain.h
    ${PODBOX_DIR}/podboxstyle.cpp
    ${PODBOX_DIR}/podboxstyle.h
    ${PODBOX_DIR}/podboxurl.h
    ${PODBOX_DIR}/podboxversion.cpp
    ${PODBOX_DIR}/podboxversion.h
    ${PODBOX_DIR}/podbox.qrc
    )
target_include_directories(RockboxUtility PRIVATE ${PODBOX_DIR})
# The forms these files include are upstream's, in rbutilqt/ and gui/.
set_property(TARGET RockboxUtility APPEND PROPERTY AUTOUIC_SEARCH_PATHS
    ${RBUTIL_DIR} ${RBUTIL_DIR}/gui)
target_link_libraries(RockboxUtility h2btfile)

# The library jobs: the desktop tools' code, built in
include(${RBUTIL_DIR}/../../tools/podboxlib/podboxlib.cmake)
podbox_jobs(RockboxUtility)

# English with PodBox's names (main.cpp loads it). The qrc is copied next to
# the generated .qm, as the translations' own qrc is.
qt6_add_translation(PODBOX_QM_FILES ${PODBOX_DIR}/lang/podbox_en.ts)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/podbox-lang.qrc
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${PODBOX_DIR}/lang/podbox-lang.qrc
            ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS ${PODBOX_QM_FILES} ${PODBOX_DIR}/lang/podbox-lang.qrc
    )
target_sources(RockboxUtility PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/podbox-lang.qrc)

# The program's own name and icon, in place of Rockbox Utility's. macOS
# keeps the executable's name: its deploy step finds the bundle by it.
if(NOT APPLE)
    set_target_properties(RockboxUtility PROPERTIES OUTPUT_NAME PodBoxInstaller)
endif()
get_target_property(_rbutil_sources RockboxUtility SOURCES)
list(REMOVE_ITEM _rbutil_sources
    ${RBUTIL_DIR}/rbutilqt.rc
    ${RBUTIL_DIR}/icons/rbutilqt.icns)
set_property(TARGET RockboxUtility PROPERTY SOURCES ${_rbutil_sources})
if(WIN32)
    target_sources(RockboxUtility PRIVATE ${PODBOX_DIR}/podbox.rc)
endif()
if(APPLE)
    target_sources(RockboxUtility PRIVATE ${PODBOX_DIR}/icons/podbox.icns)
    set_source_files_properties(${PODBOX_DIR}/icons/podbox.icns
        PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(RockboxUtility
        PROPERTIES MACOSX_BUNDLE_INFO_PLIST ${PODBOX_DIR}/Info.plist)
endif()

deploy_qt(TARGET RockboxUtility
    QTBINDIR ${QT_BINDIR}
    ICONFILE ${PODBOX_DIR}/icons/podbox-app-icon.svg
    DESKTOPFILE ${PODBOX_DIR}/PodBoxInstaller.desktop
    DMGBUILDCFG ${RBUTIL_DIR}/dmgbuild.cfg
    EXECUTABLES ipodpatcher-bin sansapatcher-bin
    )

add_executable(test_podboxversion
    ${PODBOX_DIR}/podboxversion.cpp
    ${PODBOX_DIR}/podboxversion.h
    ${PODBOX_DIR}/test/test-podboxversion.cpp)
target_link_libraries(test_podboxversion Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Test)
target_include_directories(test_podboxversion PRIVATE ${PODBOX_DIR})
qtest_discover_tests(test_podboxversion)
set_property(TARGET test_podboxversion PROPERTY AUTOMOC ON)
