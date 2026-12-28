# FindQPDF.cmake — locates project-local pinned QPDF (Apache-2.0)

set(_qpdf_root "${PDFAPP_DEPS_DIR}/qpdf")

find_path(QPDF_INCLUDE_DIR
    NAMES qpdf/QPDF.hh
    PATHS "${_qpdf_root}/include"
    NO_DEFAULT_PATH
)

find_library(QPDF_LIBRARY
    NAMES qpdf
    PATHS "${_qpdf_root}/lib"
    NO_DEFAULT_PATH
)

file(GLOB QPDF_DLLS "${_qpdf_root}/bin/qpdf*.dll")

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(QPDF
    REQUIRED_VARS QPDF_INCLUDE_DIR QPDF_LIBRARY QPDF_DLLS
)

if(QPDF_FOUND AND NOT TARGET QPDF::QPDF)
    add_library(QPDF::QPDF SHARED IMPORTED)
    list(GET QPDF_DLLS 0 _first_dll)
    set_target_properties(QPDF::QPDF PROPERTIES
        IMPORTED_LOCATION "${_first_dll}"
        IMPORTED_IMPLIB "${QPDF_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${QPDF_INCLUDE_DIR}"
    )
endif()
