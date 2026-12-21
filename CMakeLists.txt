cmake_minimum_required(VERSION 3.21)
project(PZip VERSION 0.1.0 LANGUAGES CXX
        DESCRIPTION "Native archive manager for Perspicio OS")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

option(PZIP_BUILD_TESTS "Compilar os testes automáticos" ON)

find_package(Qt6 6.7 REQUIRED COMPONENTS Core Gui Widgets Qml Quick QuickControls2)
find_package(LibArchive 3.4 REQUIRED)
find_package(ZLIB REQUIRED)
include(GNUInstallDirs)
qt_standard_project_setup(REQUIRES 6.7)
if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()
add_compile_definitions(_GNU_SOURCE)

# ---------- Motor: formatos, segurança e operações (sem interface) ----------
qt_add_library(pzipcore STATIC
    src/core/types.h
    src/core/paths.h src/core/paths.cpp
    src/core/safewriter.h src/core/safewriter.cpp
    src/core/sources.h src/core/sources.cpp
    src/core/libarchive.h src/core/libarchive.cpp
    src/core/sevenzip.h src/core/sevenzip.cpp
    src/core/engine.h src/core/engine.cpp
)
target_include_directories(pzipcore PUBLIC src)
target_compile_options(pzipcore PRIVATE -Wall -Wextra)
target_link_libraries(pzipcore PUBLIC Qt6::Core PRIVATE LibArchive::LibArchive ZLIB::ZLIB)

# ---------- Interface (módulo QML interno) ----------
qt_add_library(pzipui STATIC)
qt_add_qml_module(pzipui
    URI PZip
    VERSION 1.0
    DEPENDENCIES QtQuick
    SOURCES
        src/app/settings.h src/app/settings.cpp
        src/app/entrymodel.h src/app/entrymodel.cpp
        src/app/session.h src/app/session.cpp
        src/ui/draghelper.h src/ui/draghelper.cpp
        src/ui/iconprovider.h src/ui/iconprovider.cpp
    QML_FILES
        qml/Main.qml
        qml/EntryList.qml
        qml/FolderIcon.qml
        qml/ActionButton.qml
        qml/CreateDialog.qml
        qml/ExtractDialog.qml
        qml/PasswordDialog.qml
        qml/ConflictDialog.qml
        qml/ReportDialog.qml
        qml/SettingsDialog.qml
        qml/Pickers.qml
        qml/controls/PasswordField.qml
        qml/controls/OptionSelector.qml
        qml/controls/SettingRow.qml
        qml/controls/SettingSwitch.qml
)
qt_add_resources(pzipui icons
    PREFIX "/pzip/icons"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons"
    FILES assets/icons/pzip.svg
)
target_include_directories(pzipui PUBLIC src PRIVATE src/app src/ui)
target_compile_definitions(pzipui PUBLIC PZIP_VERSION="${PROJECT_VERSION}")
target_compile_options(pzipui PRIVATE -Wall -Wextra)
target_link_libraries(pzipui PUBLIC
    pzipcore Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2)

# ---------- Aplicativo ----------
qt_add_executable(pzip src/main.cpp src/cli.h src/cli.cpp)
target_compile_options(pzip PRIVATE -Wall -Wextra)
target_link_libraries(pzip PRIVATE pzipui pzipuiplugin Qt6::Widgets)

# A aparência (tema, janela Liquid Glass, desfoque do KWin, menus, diálogos) vem do módulo QML
# Perspicio.UI (pacote qml6-module-perspicio-ui), instalado no sistema.

# ---------- Instalação ----------
install(TARGETS pzip RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/pzip.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/org.perspicioos.pzip.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES docs/pzip.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
install(FILES assets/icons/pzip.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

# ---------- Testes ----------
if(PZIP_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
    enable_testing()
    add_subdirectory(tests)
endif()
