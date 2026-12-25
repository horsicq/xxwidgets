# Put an application's PO catalogs where xxwidgets_tr_directory() finds them.
#   xxwidgets_stage_translations(<target> [FOLDER translations] CATALOGS a.po b.po ...)
# They are copied beside the program after each link, or into the Resources of
# a macOS bundle. Installing them (share/<application>/<folder>) is left to the
# application.
function(xxwidgets_stage_translations target)
    cmake_parse_arguments(ARG "" "FOLDER" "CATALOGS" ${ARGN})
    if(NOT ARG_FOLDER)
        set(ARG_FOLDER translations)
    endif()
    if(NOT ARG_CATALOGS)
        return()
    endif()
    get_target_property(_bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND _bundle)
        set(_destination "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/${ARG_FOLDER}")
    else()
        set(_destination "$<TARGET_FILE_DIR:${target}>/${ARG_FOLDER}")
    endif()
    # A changed catalog relinks the program, which copies it again.
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${ARG_CATALOGS})
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_destination}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${ARG_CATALOGS} "${_destination}"
        VERBATIM)
endfunction()
