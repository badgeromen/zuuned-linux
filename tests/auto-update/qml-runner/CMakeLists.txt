cmake_minimum_required(VERSION 3.21)
project(AutoUpdateQmlGate LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(Qt6 6.8 REQUIRED COMPONENTS Gui Quick Qml QuickTest)
# Only a Quick Test runner: the production update QML runs against the QML
# stub UpdateService in stubs/. No app services, network or USB.
add_executable(auto-update-qml main.cpp)
target_link_libraries(auto-update-qml PRIVATE Qt6::Gui Qt6::Quick Qt6::Qml Qt6::QuickTest)
