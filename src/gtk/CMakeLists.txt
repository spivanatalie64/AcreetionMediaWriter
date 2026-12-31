find_package(PkgConfig REQUIRED)

option(MW_GTK4 "Build the GTK4 variant of the Linux frontend instead of GTK3" OFF)

if(MW_GTK4)
    pkg_check_modules(GTK REQUIRED IMPORTED_TARGET gtk4)
else()
    pkg_check_modules(GTK REQUIRED IMPORTED_TARGET gtk+-3.0)
endif()
pkg_check_modules(SOUP REQUIRED IMPORTED_TARGET libsoup-3.0)
pkg_check_modules(JSONGLIB REQUIRED IMPORTED_TARGET json-glib-1.0)

find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)

set(GTK_RESOURCE_C ${CMAKE_CURRENT_BINARY_DIR}/mediawriter-resources.c)
add_custom_command(
    OUTPUT ${GTK_RESOURCE_C}
    COMMAND ${GLIB_COMPILE_RESOURCES}
        --sourcedir=${CMAKE_CURRENT_SOURCE_DIR}
        --generate-source
        --target=${GTK_RESOURCE_C}
        ${CMAKE_CURRENT_SOURCE_DIR}/mediawriter.gresource.xml
    DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/mediawriter.gresource.xml
        ${CMAKE_SOURCE_DIR}/src/app/data/assets/metadata.json
        ${CMAKE_SOURCE_DIR}/src/app/data/assets/releases.json
        ${CMAKE_SOURCE_DIR}/src/Images/Logo_Transparent.png
    VERBATIM
)

set(GTK_SRCS
    main.cpp
    releases.cpp
    drives.cpp
    window.cpp
    ${GTK_RESOURCE_C}
)

add_executable(mediawriter ${GTK_SRCS})
target_include_directories(mediawriter PRIVATE ${CMAKE_SOURCE_DIR}/src/lib)
target_compile_definitions(mediawriter PRIVATE
    MEDIAWRITER_VERSION="${MEDIAWRITER_VERSION}"
    LOCALEDIR="${CMAKE_INSTALL_FULL_LOCALEDIR}"
)
target_link_libraries(mediawriter PRIVATE
    PkgConfig::GTK
    PkgConfig::SOUP
    PkgConfig::JSONGLIB
    isomd5
)

# Build gettext .mo files from the existing .po translations so the GTK UI
# gets the same translations the Qt frontend had. The Qt catalogs carry
# msgctxt (e.g. "CancelDialog|Cancel") while the GTK code uses plain
# gettext(), so strip_contexts.py generates a context-free copy first.
find_program(MSGFMT msgfmt)
find_package(Python3 COMPONENTS Interpreter)
if(MSGFMT AND Python3_Interpreter_FOUND)
    file(GLOB MW_PO_FILES ${CMAKE_SOURCE_DIR}/po/mediawriter_*.po)
    set(MW_MO_FILES)
    foreach(po ${MW_PO_FILES})
        get_filename_component(po_name ${po} NAME_WE)
        string(REPLACE "mediawriter_" "" lang ${po_name})
        string(REPLACE "-" "_" lang ${lang})
        set(plain_po ${CMAKE_CURRENT_BINARY_DIR}/locale/${lang}/mediawriter-plain.po)
        set(mo_file ${CMAKE_CURRENT_BINARY_DIR}/locale/${lang}/LC_MESSAGES/mediawriter.mo)
        add_custom_command(
            OUTPUT ${mo_file}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/locale/${lang}/LC_MESSAGES
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/po/strip_contexts.py ${po} ${plain_po}
            COMMAND ${MSGFMT} -o ${mo_file} ${plain_po}
            DEPENDS ${po} ${CMAKE_SOURCE_DIR}/po/strip_contexts.py
        )
        list(APPEND MW_MO_FILES ${mo_file})
    endforeach()
    add_custom_target(mediawriter-translations ALL DEPENDS ${MW_MO_FILES})
    add_dependencies(mediawriter mediawriter-translations)
    install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/locale/
        DESTINATION ${CMAKE_INSTALL_FULL_LOCALEDIR}
    )
endif()

install(TARGETS mediawriter DESTINATION ${CMAKE_INSTALL_FULL_BINDIR})
install(DIRECTORY ${CMAKE_SOURCE_DIR}/src/app/data/icons/hicolor/
    DESTINATION ${CMAKE_INSTALL_FULL_DATADIR}/icons/hicolor
)
install(FILES ${CMAKE_SOURCE_DIR}/src/app/data/org.acreetionos.MediaWriter.desktop
    DESTINATION ${CMAKE_INSTALL_FULL_DATADIR}/applications
)
install(FILES ${CMAKE_SOURCE_DIR}/src/app/data/org.acreetionos.MediaWriter.metainfo.xml
    DESTINATION ${CMAKE_INSTALL_FULL_DATADIR}/metainfo
)
install(FILES ${CMAKE_SOURCE_DIR}/src/app/data/org.acreetionos.MediaWriter.policy
    DESTINATION ${CMAKE_INSTALL_FULL_DATADIR}/polkit-1/actions
)
