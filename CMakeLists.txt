cmake_minimum_required(VERSION 3.16)
project(oxygram VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
# NetBSD: keep rpaths to /usr/pkg/qt6/lib and /usr/local/lib after install
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Td REQUIRED)
option(OXYGRAM_STATIC_TDLIB "Link TDLib statically" OFF)

add_executable(oxygram
    src/main.cpp
    src/tdclient.h src/tdclient.cpp
    src/mainwindow.h src/mainwindow.cpp
    src/settingsdialog.h src/settingsdialog.cpp
    src/appearance.h src/appearance.cpp
    src/chatpresentation.h src/chatpresentation.cpp
    src/mediapicker.h src/mediapicker.cpp
)
if(OXYGRAM_STATIC_TDLIB)
    set(tdjson_target Td::TdJsonStatic)
else()
    set(tdjson_target Td::TdJson)
endif()
target_link_libraries(oxygram PRIVATE Qt6::Widgets ${tdjson_target})

install(TARGETS oxygram RUNTIME DESTINATION bin)
