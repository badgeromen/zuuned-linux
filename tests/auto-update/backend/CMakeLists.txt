cmake_minimum_required(VERSION 3.21)
project(AutoUpdateGate LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network Qml Test)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
# The production updater sources against a loopback fake GitHub: no app,
# no QML engine, no USB, no internet.
add_executable(update-backend backend.cpp
    ${ROOT}/src/update/UpdateLogic.cpp ${ROOT}/src/update/UpdateLogic.h
    ${ROOT}/src/update/UpdateRelaunch.cpp ${ROOT}/src/update/UpdateRelaunch.h
    ${ROOT}/src/update/UpdateService.cpp ${ROOT}/src/update/UpdateService.h)
target_include_directories(update-backend PRIVATE ${ROOT}/src/update)
target_compile_definitions(update-backend PRIVATE ZUUNED_PROJECT_VERSION="0.3.0")
target_link_libraries(update-backend PRIVATE Qt6::Core Qt6::Network Qt6::Qml Qt6::Test gcrypt)
option(AUTO_UPDATE_SANITIZE "Build with AddressSanitizer and UBSan" OFF)
if(AUTO_UPDATE_SANITIZE)
    target_compile_options(update-backend PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
    target_link_options(update-backend PRIVATE -fsanitize=address,undefined)
endif()
