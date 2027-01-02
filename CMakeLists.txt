cmake_minimum_required(VERSION 3.24)

project(PdfStudio
    VERSION 2.6.0
    DESCRIPTION "Modern, high-performance offline-first PDF desktop application"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# MSVC clean warnings and UTF-8 source handling
if(MSVC)
    add_compile_options(/utf-8 /W4 /permissive- /EHsc)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _UNICODE UNICODE)
endif()

# Project-local dependencies defaults
set(PDFAPP_DEPS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps" CACHE PATH "Project-local dependencies directory")
option(PDFSTUDIO_USE_QT5 "Build against Qt 5.15 (used for 32-bit x86 builds)" OFF)

if(PDFSTUDIO_USE_QT5)
    find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Svg PrintSupport Concurrent Network)
    set(QT_TARGET_PREFIX Qt5)
    set(_qt_cmake_dir "${Qt5_DIR}")
else()
    find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Svg PrintSupport Concurrent Network)
    set(QT_TARGET_PREFIX Qt6)
    set(_qt_cmake_dir "${Qt6_DIR}")
endif()
find_package(PDFium REQUIRED)
find_package(QPDF REQUIRED)

# spdlog (project-local header-only mode for zero extra DLL)
add_library(spdlog_header INTERFACE)
target_include_directories(spdlog_header INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/deps/spdlog/include")

# Core library (no UI widgets — testable independently)
add_library(pdfstudio_core STATIC
    src/core/AppPaths.hpp
    src/core/AppPaths.cpp
    src/core/FileSafety.hpp
    src/core/FileSafety.cpp
    src/core/Logger.hpp
    src/core/Logger.cpp
    src/core/PageRangeParser.hpp
    src/core/PageRangeParser.cpp
    src/core/Result.hpp
    src/core/SingleInstance.hpp
    src/core/SingleInstance.cpp
    src/settings/SettingsService.hpp
    src/settings/SettingsService.cpp
    src/engines/pdf/IPdfRenderEngine.hpp
    src/engines/pdf/PdfiumEngine.hpp
    src/engines/pdf/PdfiumEngine.cpp
    src/engines/pdf/IPdfProcessEngine.hpp
    src/engines/pdf/QpdfEngine.hpp
    src/engines/pdf/QpdfEngine.cpp
    src/engines/pdf/PdfOptimizeEngine.hpp
    src/engines/pdf/PdfOptimizeEngine.cpp
    src/engines/pdf/PdfMetadataAndStampEngine.hpp
    src/engines/pdf/PdfMetadataAndStampEngine.cpp
    src/engines/pdf/PdfSecurityEngine.hpp
    src/engines/pdf/PdfSecurityEngine.cpp
    src/engines/pdf/PdfAnnotationEngine.hpp
    src/engines/pdf/PdfAnnotationEngine.cpp
    src/engines/pdf/PdfFormEngine.hpp
    src/engines/pdf/PdfFormEngine.cpp
    src/engines/pdf/PdfTextEditEngine.hpp
    src/engines/pdf/PdfTextEditEngine.cpp
    src/engines/ocr/OcrEngine.hpp
    src/engines/ocr/OcrEngine.cpp
    src/engines/convert/ZipArchive.hpp
    src/engines/convert/ZipArchive.cpp
    src/engines/convert/PdfTextAndLayoutExtractor.hpp
    src/engines/convert/PdfTextAndLayoutExtractor.cpp
    src/engines/convert/PdfDocumentConvertEngine.hpp
    src/engines/convert/PdfDocumentConvertEngine.cpp
    src/engines/image/ImageToPdfWriter.hpp
    src/engines/image/ImageToPdfWriter.cpp
    src/engines/image/PdfImageExporter.hpp
    src/engines/image/PdfImageExporter.cpp
    src/engines/rendering/PageCache.hpp
    src/engines/rendering/PageCache.cpp
    src/engines/rendering/RenderQueue.hpp
    src/engines/rendering/RenderQueue.cpp
    src/services/DocumentManager.hpp
    src/services/DocumentManager.cpp
    src/services/SearchService.hpp
    src/services/SearchService.cpp
)

target_compile_definitions(pdfstudio_core PUBLIC
    POINTERHOLDER_TRANSITION=4
)

target_include_directories(pdfstudio_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(pdfstudio_core PUBLIC
    ${QT_TARGET_PREFIX}::Core
    ${QT_TARGET_PREFIX}::Gui
    ${QT_TARGET_PREFIX}::Concurrent
    ${QT_TARGET_PREFIX}::Network
    PDFium::PDFium
    QPDF::QPDF
    spdlog_header
)

if(WIN32)
    target_link_libraries(pdfstudio_core PUBLIC dwmapi shell32)
    option(PDFSTUDIO_ENABLE_WINRT_OCR "Enable built-in Windows 10/11 Media.Ocr engine" ON)
    if(PDFSTUDIO_ENABLE_WINRT_OCR AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        target_compile_definitions(pdfstudio_core PUBLIC PDFSTUDIO_HAS_WINRT_OCR=1)
        target_link_libraries(pdfstudio_core PUBLIC windowsapp)
    endif()
endif()

# Main Desktop Executable
add_executable(PdfStudio WIN32
    src/main.cpp
    src/settings/ThemeService.hpp
    src/settings/ThemeService.cpp
    src/platform/Platform.hpp
    src/platform/windows/WinPlatform.cpp
    src/ui/Icons.hpp
    src/ui/Icons.cpp
    src/ui/MainWindow.hpp
    src/ui/MainWindow.cpp
    src/ui/PasswordDialog.hpp
    src/ui/PasswordDialog.cpp
    src/ui/SidebarWidget.hpp
    src/ui/SidebarWidget.cpp
    src/ui/ToolTheme.hpp
    src/ui/ToolTheme.cpp
    src/ui/OutputPopup.hpp
    src/ui/OutputPopup.cpp
    src/ui/ToastBanner.hpp
    src/ui/ToastBanner.cpp
    src/modules/home/HomeWidget.hpp
    src/modules/home/HomeWidget.cpp
    src/modules/settings/SettingsWidget.hpp
    src/modules/settings/SettingsWidget.cpp
    src/modules/reader/PdfViewport.hpp
    src/modules/reader/PdfViewport.cpp
    src/modules/reader/AnnotationToolbar.hpp
    src/modules/reader/AnnotationToolbar.cpp
    src/modules/reader/AnnotationsPanel.hpp
    src/modules/reader/AnnotationsPanel.cpp
    src/modules/reader/OutlinePanel.hpp
    src/modules/reader/OutlinePanel.cpp
    src/modules/reader/ReaderToolsPanel.hpp
    src/modules/reader/ReaderToolsPanel.cpp
    src/modules/reader/FormsPanel.hpp
    src/modules/reader/FormsPanel.cpp
    src/modules/reader/SignatureDialog.hpp
    src/modules/reader/SignatureDialog.cpp
    src/modules/reader/LinksDialog.hpp
    src/modules/reader/LinksDialog.cpp
    src/modules/reader/PrintDialog.hpp
    src/modules/reader/PrintDialog.cpp
    src/modules/reader/ThumbnailPanel.hpp
    src/modules/reader/ThumbnailPanel.cpp
    src/modules/reader/SearchBar.hpp
    src/modules/reader/SearchBar.cpp
    src/modules/reader/DocumentTabWidget.hpp
    src/modules/reader/DocumentTabWidget.cpp
    src/modules/reader/ReaderWidget.hpp
    src/modules/reader/ReaderWidget.cpp
    src/modules/image_to_pdf/ImageToPdfWidget.hpp
    src/modules/image_to_pdf/ImageToPdfWidget.cpp
    src/modules/merge_pdf/MergePdfWidget.hpp
    src/modules/merge_pdf/MergePdfWidget.cpp
    src/modules/split_pdf/SplitPdfWidget.hpp
    src/modules/split_pdf/SplitPdfWidget.cpp
    src/modules/page_organizer/PageOrganizerWidget.hpp
    src/modules/page_organizer/PageOrganizerWidget.cpp
    src/modules/pdf_to_images/PdfToImagesWidget.hpp
    src/modules/pdf_to_images/PdfToImagesWidget.cpp
    src/modules/compress_pdf/CompressPdfWidget.hpp
    src/modules/compress_pdf/CompressPdfWidget.cpp
    src/modules/rotate_crop/RotateCropWidget.hpp
    src/modules/rotate_crop/RotateCropWidget.cpp
    src/modules/metadata/MetadataWidget.hpp
    src/modules/metadata/MetadataWidget.cpp
    src/modules/stamp_pdf/StampPdfWidget.hpp
    src/modules/stamp_pdf/StampPdfWidget.cpp
    src/modules/protect_pdf/ProtectPdfWidget.hpp
    src/modules/protect_pdf/ProtectPdfWidget.cpp
    src/modules/convert_pdf/ConvertDocumentWidget.hpp
    src/modules/convert_pdf/ConvertDocumentWidget.cpp
    src/modules/ocr_pdf/OcrPdfWidget.hpp
    src/modules/ocr_pdf/OcrPdfWidget.cpp
    src/modules/edit_text/EditTextWidget.hpp
    src/modules/edit_text/EditTextWidget.cpp
    src/modules/tools/ToolsHubWidget.hpp
    src/modules/tools/ToolsHubWidget.cpp
    assets/resources.qrc
)

if(WIN32)
    target_sources(PdfStudio PRIVATE assets/app.rc)
endif()

target_link_libraries(PdfStudio PRIVATE
    pdfstudio_core
    ${QT_TARGET_PREFIX}::Widgets
    ${QT_TARGET_PREFIX}::Svg
    ${QT_TARGET_PREFIX}::PrintSupport
)

# Copy runtime DLLs (PDFium, QPDF) next to the executable after build
if(WIN32)
    add_custom_command(TARGET PdfStudio POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PDFium_DLL}"
            "$<TARGET_FILE_DIR:PdfStudio>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${QPDF_DLLS}
            "$<TARGET_FILE_DIR:PdfStudio>"
        COMMENT "Copying PDFium and QPDF runtime DLLs"
    )
    if(_qt_cmake_dir)
        get_filename_component(_qt_bin_dir "${_qt_cmake_dir}/../../../bin" ABSOLUTE)
        set(_windeployqt "${_qt_bin_dir}/windeployqt.exe")
        if(EXISTS "${_windeployqt}")
            add_custom_command(TARGET PdfStudio POST_BUILD
                COMMAND "${_windeployqt}" --no-translations --no-opengl-sw --no-system-d3d-compiler
                    "$<TARGET_FILE:PdfStudio>"
                COMMENT "Deploying Qt runtime DLLs via windeployqt"
            )
        endif()
    endif()
endif()

# Unit tests (GoogleTest, project-local)
option(PDFSTUDIO_BUILD_TESTS "Build automated tests" ON)
if(PDFSTUDIO_BUILD_TESTS AND EXISTS "${PDFAPP_DEPS_DIR}/googletest/CMakeLists.txt")
    enable_testing()
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    add_subdirectory("${PDFAPP_DEPS_DIR}/googletest" "${CMAKE_BINARY_DIR}/googletest" EXCLUDE_FROM_ALL)

    add_executable(PdfStudioTests
        tests/unit/test_core.cpp
        tests/unit/test_cache_and_queue.cpp
        tests/unit/test_stage1_tools.cpp
        tests/unit/test_stage2_tools.cpp
        tests/unit/test_stage3.cpp
        tests/unit/test_stage4_convert.cpp
        tests/unit/test_stage5_forms.cpp
        tests/unit/test_stage5_ocr.cpp
        tests/unit/test_stage7_text_edit.cpp
    )
    target_link_libraries(PdfStudioTests PRIVATE
        pdfstudio_core
        GTest::gtest_main
    )
    include(GoogleTest)
    gtest_discover_tests(PdfStudioTests
        DISCOVERY_MODE PRE_TEST
        PROPERTIES ENVIRONMENT "PATH=${PDFAPP_DEPS_DIR}/qt/6.8.2/msvc2022_64/bin;${PDFAPP_DEPS_DIR}/pdfium/bin;${PDFAPP_DEPS_DIR}/qpdf/bin;$ENV{PATH}"
    )

    # Lightweight CLI performance benchmark runner
    add_executable(PdfStudioBench
        benchmarks/BenchRunner.cpp
    )
    target_link_libraries(PdfStudioBench PRIVATE
        pdfstudio_core
    )
    if(WIN32)
        target_link_libraries(PdfStudioBench PRIVATE psapi)
    endif()
endif()
