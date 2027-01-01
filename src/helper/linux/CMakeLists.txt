find_package(PkgConfig REQUIRED)
pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0 gio-2.0)
find_package(LibLZMA REQUIRED)

set(HELPER_SRCS
    main.cpp
    job.cpp
    restorejob.cpp
    ventoyinstalljob.cpp
    writejob.cpp
)

add_executable(helper ${HELPER_SRCS})
target_include_directories(helper PRIVATE
    ${CMAKE_SOURCE_DIR}/src/lib
    ${LIBLZMA_INCLUDE_DIRS}
)
target_link_libraries(helper PRIVATE
    PkgConfig::GLIB
    isomd5
    ${LIBLZMA_LIBRARIES}
)
if(MEDIAWRITER_LZMA_LIMIT)
    target_compile_definitions(helper PRIVATE MEDIAWRITER_LZMA_LIMIT=${MEDIAWRITER_LZMA_LIMIT})
endif()

install(TARGETS helper DESTINATION ${CMAKE_INSTALL_FULL_LIBEXECDIR}/mediawriter)
