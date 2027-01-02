#
# The library jobs, built into the PodBox Installer.
#
# database_pb, artcache_pb and soundscan are each compiled, as their own
# Makefiles compile them, into one object whose only global symbol is the
# job's entry point, the tool's main() renamed. Their stand-ins for the
# firmware (stubs.c) and their copies of the same firmware files would
# otherwise clash: soundscan's allocator is not the other two's, and all
# three define sim_root_dir. Kept apart this way, each runs exactly the code
# its own build ran.
#
# PODBOX_SIMDIR names a configured Classic simulator build, whose autoconf.h,
# generated headers and Makefile variables the sources compile against, and
# whose codecs soundscan loads. podbox_jobs(<target>) adds the three objects
# to <target>.
#
# All files in this archive are subject to the GNU General Public License.
# See the file COPYING in the source tree root for full license agreement.
#

set(PODBOX_SIMDIR "" CACHE PATH "A configured simulator build for the jobs")
if(NOT EXISTS "${PODBOX_SIMDIR}/autoconf.h")
    message(FATAL_ERROR "PODBOX_SIMDIR must name a configured simulator build"
        " (tools/configure --type=s, then make codecs). Got: '${PODBOX_SIMDIR}'")
endif()

set(PB_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
get_filename_component(PB_ROOT ${PB_ROOT} ABSOLUTE)
set(PB_APPS ${PB_ROOT}/apps-ipod)
set(PB_FIRM ${PB_ROOT}/firmware)
set(PB_RBC ${PB_ROOT}/lib/rbcodec)
set(PB_LIB ${PB_ROOT}/tools/podboxlib)

# What the simulator build's Makefile says about the target
file(STRINGS ${PODBOX_SIMDIR}/Makefile _pb_vars REGEX "^export TARGET(_ID|_INC)?=")
foreach(_line ${_pb_vars})
    string(REGEX REPLACE "^export ([A-Z_]+)=(.*)$" "\\1;\\2" _kv "${_line}")
    list(GET _kv 0 _k)
    list(GET _kv 1 _v)
    set(PB_SIM_${_k} "${_v}")
endforeach()
string(REPLACE "$(FIRMDIR)" "${PB_FIRM}" PB_SIM_TARGET_INC "${PB_SIM_TARGET_INC}")
string(REPLACE "-I" "" PB_SIM_TARGET_INC "${PB_SIM_TARGET_INC}")
separate_arguments(PB_SIM_TARGET_INC)
string(REPLACE "-D" "" PB_SIM_TARGET "${PB_SIM_TARGET}")

set(PB_DEFINES SIMULATOR ${PB_SIM_TARGET} TARGET_ID=${PB_SIM_TARGET_ID}
    UNICODE32 HAVE_UTF8_NORMALIZE)
set(PB_INCLUDES ${PB_APPS}/sim/include ${PODBOX_SIMDIR} ${PODBOX_SIMDIR}/lang
    ${PB_SIM_TARGET_INC}
    ${PB_FIRM} ${PB_FIRM}/export ${PB_FIRM}/drivers ${PB_FIRM}/include
    ${PB_FIRM}/kernel/include ${PB_APPS}/api ${PB_APPS}
    ${PB_RBC} ${PB_RBC}/dsp ${PB_RBC}/codecs ${PB_RBC}/metadata
    ${PB_ROOT}/lib/fixedpoint ${PB_ROOT}/lib/skin_parser)

file(GLOB PB_METADATA ${PB_RBC}/metadata/*.c)
if(WIN32)
    set(PB_OSFILE ${PB_FIRM}/target/hosted/filesystem-win32.c)
else()
    set(PB_OSFILE ${PB_FIRM}/target/hosted/filesystem-unix.c)
endif()

# What all three compile of the firmware and the library code
set(PB_COMMON
    ${PB_ROOT}/lib/fixedpoint/fixedpoint.c
    ${PB_METADATA}
    ${PB_ROOT}/uisimulator/common/filesystem-sim.c
    ${PB_FIRM}/common/strlcpy.c
    ${PB_FIRM}/common/strmemccpy.c
    ${PB_FIRM}/common/strcasestr.c
    ${PB_FIRM}/common/unicode.c
    ${PB_FIRM}/common/nfc.c
    ${PB_FIRM}/common/crc32.c
    ${PB_FIRM}/common/itoa_buf.c
    ${PB_OSFILE})

set(PB_DATABASE
    ${PB_APPS}/database/tagcache.c
    ${PB_APPS}/metadata/art_name.c
    ${PB_APPS}/database/libfile.c
    ${PB_APPS}/database/path_key.c
    ${PB_APPS}/database/db_spoken.c
    ${PB_APPS}/database/db_spoken_names.c
    ${PB_APPS}/database/db_names.c
    ${PB_APPS}/database/db_featured_parse.c
    ${PB_APPS}/database/db_episode.c
    ${PB_APPS}/database/unreadable.c
    ${PB_APPS}/system/collate.c
    ${PB_APPS}/system/strutil.c
    ${PB_FIRM}/buflib_mempool.c
    ${PB_FIRM}/common/pathfuncs.c
    ${PB_LIB}/pb_player.c
    ${PB_LIB}/pb_volume.c
    ${PB_LIB}/pb_stop.c)

set(PB_ARTCACHE ${PB_DATABASE}
    ${PB_APPS}/metadata/art_cache.c
    ${PB_APPS}/metadata/albumart.c
    ${PB_APPS}/draw/image_load.c
    ${PB_APPS}/draw/jpeg_load.c
    ${PB_APPS}/draw/png_load.c
    ${PB_APPS}/draw/gif_load.c
    ${PB_APPS}/draw/webp_load.c
    ${PB_APPS}/draw/resize.c
    ${PB_APPS}/draw/bmp.c
    ${PB_APPS}/draw/palette_extract.c
    ${PB_APPS}/draw/color.c
    ${PB_APPS}/draw/img_filter.c
    ${PB_APPS}/files/byte_stream.c
    ${PB_APPS}/files/inflate.c
    ${PB_APPS}/files/path_list.c
    ${PB_APPS}/files/book_index.c
    ${PB_APPS}/files/video_index.c
    ${PB_APPS}/files/video_class.c
    ${PB_APPS}/files/zip_member.c
    ${PB_APPS}/database/db_featured.c
    ${PODBOX_SIMDIR}/apps-ipod/bitmaps/native/podboxnoart.c)

set(PB_SOUNDSCAN
    ${PB_APPS}/audio/codecs.c
    ${PB_APPS}/audio/track_decode.c
    ${PB_APPS}/audio/beat_hops.c
    ${PB_APPS}/audio/beat_track.c
    ${PB_APPS}/audio/beat_probe.c
    ${PB_APPS}/audio/chroma.c
    ${PB_APPS}/audio/spectrum_meter.c
    ${PB_APPS}/database/path_key.c
    ${PB_APPS}/database/db_spoken_names.c
    ${PB_APPS}/database/sound_index.c
    ${PB_FIRM}/common/pathfuncs.c
    ${PB_LIB}/pb_player.c
    ${PB_LIB}/pb_volume.c
    ${PB_LIB}/pb_stop.c)

# The warnings the Makefiles pass, for the same reasons given there
set(PB_WARN -Wall -Wextra -Wno-unused-result -Wno-unused-parameter
    -Wno-pointer-sign -Wno-override-init)
if(WIN32)
    list(APPEND PB_WARN -Wno-format)
endif()

# One job: its sources compiled as an object library, then partially linked
# into one object that exports ENTRY alone.
function(podbox_job NAME ENTRY TOOLDIR MAINFILE)
    set(_srcs ${ARGN})
    set(_lib pbjob_${NAME})
    add_library(${_lib} OBJECT ${TOOLDIR}/${MAINFILE} ${TOOLDIR}/stubs.c
        ${_srcs} ${PB_COMMON})
    set_property(TARGET ${_lib} PROPERTY C_STANDARD 11)
    set_property(TARGET ${_lib} PROPERTY C_EXTENSIONS ON)
    set_property(TARGET ${_lib} PROPERTY POSITION_INDEPENDENT_CODE ON)
    # The tool's own folder first: soundscan's core_alloc.h is found by it
    target_include_directories(${_lib} PRIVATE ${TOOLDIR} ${PB_LIB} ${PB_INCLUDES})
    target_compile_definitions(${_lib} PRIVATE ${PB_DEFINES})
    target_compile_options(${_lib} PRIVATE ${PB_WARN} -O2)
    # main() becomes the entry; only in this job's own main file
    set_source_files_properties(${TOOLDIR}/${MAINFILE}
        PROPERTIES COMPILE_DEFINITIONS main=${ENTRY})

    set(_all ${CMAKE_CURRENT_BINARY_DIR}/${_lib}-all.o)
    set(_out ${CMAKE_CURRENT_BINARY_DIR}/${_lib}.o)
    if(APPLE)
        # ld64 keeps only the exported symbol global in a -r link. Through
        # the compiler driver, one -arch per architecture links each and
        # joins them, as a universal build's objects need.
        set(_arch)
        foreach(_a ${CMAKE_OSX_ARCHITECTURES})
            list(APPEND _arch -arch ${_a})
        endforeach()
        add_custom_command(OUTPUT ${_out}
            COMMAND ${CMAKE_C_COMPILER} -r -nostdlib ${_arch}
                    -Wl,-exported_symbol,_${ENTRY}
                    -o ${_out} $<TARGET_OBJECTS:${_lib}>
            DEPENDS ${_lib} $<TARGET_OBJECTS:${_lib}>
            COMMAND_EXPAND_LISTS VERBATIM)
    else()
        # strutil.c and the metadata readers each carry string_option(),
        # which the Makefiles' final link allows: so does this one
        add_custom_command(OUTPUT ${_out}
            COMMAND ${CMAKE_C_COMPILER} -r -nostdlib -Wl,-z,muldefs
                    -o ${_all} $<TARGET_OBJECTS:${_lib}>
            COMMAND ${CMAKE_OBJCOPY} --keep-global-symbol=${ENTRY}
                    ${_all} ${_out}
            DEPENDS ${_lib} $<TARGET_OBJECTS:${_lib}>
            COMMAND_EXPAND_LISTS VERBATIM)
    endif()
    set(PB_JOB_OBJECTS ${PB_JOB_OBJECTS} ${_out} PARENT_SCOPE)
endfunction()

set(PB_JOB_OBJECTS)
podbox_job(database pb_job_database ${PB_ROOT}/tools/database_pb database_pb.c
    ${PB_DATABASE})
podbox_job(artcache pb_job_artcache ${PB_ROOT}/tools/artcache_pb artcache_pb.c
    ${PB_ARTCACHE})
podbox_job(soundscan pb_job_soundscan ${PB_ROOT}/tools/soundscan soundscan.c
    ${PB_ROOT}/tools/soundscan/lc.c ${PB_SOUNDSCAN})
target_compile_definitions(pbjob_database PRIVATE DBTOOL)
target_compile_definitions(pbjob_artcache PRIVATE DBTOOL)

# pathfuncs.c with its two volume-naming functions renamed, so pb_volume.c's
# name the volume for the player chosen at run time (see podboxlib.make). A
# source file's defines hold for every target in the directory, so soundscan
# takes pb_volume.c too: it stores no volume name, and the default is the
# Classic's.
set_source_files_properties(${PB_FIRM}/common/pathfuncs.c
    PROPERTIES COMPILE_DEFINITIONS
    "get_volume_name=pb_fw_get_volume_name;make_volume_root=pb_fw_make_volume_root")

# soundscan loads the codecs from a codecs folder beside the executable.
# They are the simulator build's, unless PODBOX_CODECDIR names others: the
# macOS build's, joined from one build per architecture.
set(PODBOX_CODECDIR "${PODBOX_SIMDIR}/lib/rbcodec/codecs" CACHE PATH
    "The folder of host codecs to ship")
file(GLOB PB_CODECS ${PODBOX_CODECDIR}/*.codec)
list(FILTER PB_CODECS EXCLUDE REGEX "/vtx\\.codec$")

function(podbox_jobs TARGET)
    set_source_files_properties(${PB_JOB_OBJECTS} PROPERTIES
        EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(${TARGET} PRIVATE ${PB_JOB_OBJECTS})
    if(UNIX)
        target_link_libraries(${TARGET} m ${CMAKE_DL_LIBS})
    endif()
    if(NOT PB_CODECS)
        message(FATAL_ERROR "No codecs in ${PODBOX_CODECDIR}: run make codecs"
            " in the simulator build")
    endif()
    # Beside the executable: inside the bundle on macOS, and in the
    # AppImage's folder on Linux, whose usr/bin the executable runs from
    set(_dirs $<TARGET_FILE_DIR:${TARGET}>/codecs)
    if(UNIX AND NOT APPLE)
        list(APPEND _dirs ${CMAKE_BINARY_DIR}/AppImage-${TARGET}/usr/bin/codecs)
    endif()
    foreach(_d ${_dirs})
        add_custom_command(TARGET ${TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory ${_d}
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PB_CODECS} ${_d}
            VERBATIM)
    endforeach()
endfunction()
