cmake_minimum_required(VERSION 3.26)
project(ImageExplorerProfessional VERSION 0.4.6 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

option(IEP_ENABLE_IPO "Enable interprocedural optimization for Release builds" OFF)
if(IEP_ENABLE_IPO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT IEP_IPO_SUPPORTED OUTPUT IEP_IPO_ERROR LANGUAGES CXX)
    if(NOT IEP_IPO_SUPPORTED)
        message(FATAL_ERROR "Release IPO/LTO was requested but is unavailable: ${IEP_IPO_ERROR}")
    endif()
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    message(STATUS "IEP Release IPO/LTO enabled")
else()
    message(STATUS "IEP Release IPO/LTO disabled")
endif()

option(IEP_BUILD_TESTS "Build the native regression tests" ON)
find_package(Qt6 6.12.1 REQUIRED COMPONENTS Core Gui Widgets Concurrent)
find_package(unofficial-sqlite3 CONFIG REQUIRED)
find_package(Tesseract REQUIRED)
find_package(GIF REQUIRED)
find_package(Leptonica REQUIRED)

add_library(iep_core
    src/core/FileScanner.cpp
    src/core/AnimatedGif.cpp
    src/core/ImageSheet.cpp
    src/core/EditProject.cpp
    src/core/ImageDecoder.cpp
    src/core/ImageMetadataReader.cpp
    src/core/ImageSimilarity.cpp
    src/core/Database.cpp
    src/core/SafeFileOps.cpp
    src/core/QuarantineReserve.cpp
    src/core/SessionJournal.cpp
    src/core/PreviewAdjustments.cpp
    src/core/PreviewCache.cpp
    src/core/OcrEngine.cpp
)
target_include_directories(iep_core PUBLIC include ${Tesseract_INCLUDE_DIRS} ${Leptonica_INCLUDE_DIRS})
target_link_libraries(iep_core PUBLIC GIF::GIF Qt6::Core Qt6::Gui unofficial::sqlite3::sqlite3 Tesseract::libtesseract ${Leptonica_LIBRARIES})
if(WIN32)
    # Native EXIF/IPTC/XMP access through the Windows Imaging Component.
    target_link_libraries(iep_core PUBLIC windowscodecs ole32 propsys)
endif()
target_compile_definitions(iep_core PUBLIC IEP_VERSION="0.4.6" QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII)
if(IEP_BUILD_TESTS)
    # Deterministic Windows file-operation fault injection is test-only.
    target_compile_definitions(iep_core PUBLIC IEP_ENABLE_TEST_HOOKS)
endif()

if(MSVC)
    target_compile_options(iep_core PRIVATE /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus /Zc:preprocessor)
    target_compile_definitions(iep_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
else()
    target_compile_options(iep_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

add_executable(ImageExplorerProfessional WIN32
    src/app/AssetListModel.cpp
    src/app/main.cpp
    src/app/MainWindow.cpp
    src/app/MainWindowUi.cpp
    src/app/ImageTools.cpp
    src/app/PreviewCanvas.cpp
    include/iep/app/MainWindow.h
    include/iep/app/PreviewCanvas.h
    include/iep/app/AssetListModel.h
)
target_link_libraries(ImageExplorerProfessional PRIVATE iep_core Qt6::Widgets Qt6::Concurrent)
if(MSVC)
    target_compile_options(ImageExplorerProfessional PRIVATE /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus /Zc:preprocessor)
    target_link_options(ImageExplorerProfessional PRIVATE /OPT:REF /OPT:ICF)
endif()

# Small offline utility used by CI to compare the actual C++ window screenshot
# with the original Python 0.4.5 reference. It is not deployed with the product.
add_executable(iep_ui_compare tools/ui_compare.cpp)
target_link_libraries(iep_ui_compare PRIVATE Qt6::Core Qt6::Gui)
if(MSVC)
    target_compile_options(iep_ui_compare PRIVATE /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus /Zc:preprocessor)
endif()

if(IEP_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.12.1 REQUIRED COMPONENTS Test)

    add_executable(iep_native_tests
        tests/test_core.cpp
        src/app/AssetListModel.cpp
        include/iep/app/AssetListModel.h
    )
    target_link_libraries(iep_native_tests PRIVATE iep_core Qt6::Test Qt6::Concurrent)
    add_dependencies(iep_native_tests ImageExplorerProfessional)
    if(MSVC)
        target_compile_options(iep_native_tests PRIVATE /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus)
    endif()

    # Deploy deterministic OCR fixtures next to the test executable. QtTest must
    # not synthesize text with system fonts because hosted Windows runners differ.
    add_custom_command(TARGET iep_native_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:iep_native_tests>/tests/fixtures"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/ocr-pages.tif"
            "$<TARGET_FILE_DIR:iep_native_tests>/tests/fixtures/ocr-pages.tif"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/two-pages.tif"
            "$<TARGET_FILE_DIR:iep_native_tests>/tests/fixtures/two-pages.tif"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/ocr_en.png"
            "$<TARGET_FILE_DIR:iep_native_tests>/tests/fixtures/ocr_en.png"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/ocr_ru.png"
            "$<TARGET_FILE_DIR:iep_native_tests>/tests/fixtures/ocr_ru.png"
        VERBATIM
    )

    add_test(NAME iep_native_core COMMAND iep_native_tests)
    set_tests_properties(iep_native_core PROPERTIES TIMEOUT 120)

    add_executable(iep_catalog_benchmark
        tests/test_catalog_benchmark.cpp
        src/app/AssetListModel.cpp
        include/iep/app/AssetListModel.h
    )
    target_link_libraries(iep_catalog_benchmark PRIVATE iep_core Qt6::Test Qt6::Concurrent)
    add_dependencies(iep_catalog_benchmark ImageExplorerProfessional)
    if(MSVC)
        target_compile_options(iep_catalog_benchmark PRIVATE /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus)
    endif()
    add_test(NAME iep_catalog_100k COMMAND iep_catalog_benchmark)
    set_tests_properties(iep_catalog_100k PROPERTIES TIMEOUT 180 LABELS "performance")

    # UI parity smoke test: instantiate the complete 0.4.5-compatible workspace
    # in offscreen mode and capture a deterministic screenshot for review.
    add_executable(iep_ui_smoke_tests
        tests/test_ui.cpp
        src/app/AssetListModel.cpp
        src/app/MainWindow.cpp
        src/app/MainWindowUi.cpp
        src/app/ImageTools.cpp
        src/app/PreviewCanvas.cpp
        include/iep/app/MainWindow.h
        include/iep/app/PreviewCanvas.h
        include/iep/app/AssetListModel.h
    )
    target_link_libraries(iep_ui_smoke_tests PRIVATE iep_core Qt6::Test Qt6::Widgets Qt6::Concurrent)
    if(MSVC)
        target_compile_options(iep_ui_smoke_tests PRIVATE /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus)
    endif()
    add_dependencies(iep_ui_smoke_tests ImageExplorerProfessional)
    add_test(NAME iep_ui_layout COMMAND iep_ui_smoke_tests)
    set_tests_properties(iep_ui_layout PROPERTIES
        TIMEOUT 90
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        LABELS "ui;regression"
    )
endif()

install(TARGETS ImageExplorerProfessional RUNTIME DESTINATION .)
