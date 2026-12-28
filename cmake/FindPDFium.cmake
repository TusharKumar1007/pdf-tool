# FindPDFium.cmake — locates project-local pinned PDFium (BSD-3-Clause / Apache-2.0)

set(_pdfium_root "${PDFAPP_DEPS_DIR}/pdfium")

find_path(PDFium_INCLUDE_DIR
    NAMES fpdfview.h
    PATHS "${_pdfium_root}/include"
    NO_DEFAULT_PATH
)

find_library(PDFium_LIBRARY
    NAMES pdfium.dll.lib pdfium
    PATHS "${_pdfium_root}/lib"
    NO_DEFAULT_PATH
)

find_file(PDFium_DLL
    NAMES pdfium.dll
    PATHS "${_pdfium_root}/bin"
    NO_DEFAULT_PATH
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(PDFium
    REQUIRED_VARS PDFium_INCLUDE_DIR PDFium_LIBRARY PDFium_DLL
)

if(PDFium_FOUND AND NOT TARGET PDFium::PDFium)
    add_library(PDFium::PDFium SHARED IMPORTED)
    set_target_properties(PDFium::PDFium PROPERTIES
        IMPORTED_LOCATION "${PDFium_DLL}"
        IMPORTED_IMPLIB "${PDFium_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${PDFium_INCLUDE_DIR}"
    )
endif()
