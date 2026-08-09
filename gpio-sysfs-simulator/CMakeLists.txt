cmake_minimum_required(VERSION 3.22.0)
project(gpio-sysfs-simulator)
enable_testing()

find_package(PkgConfig REQUIRED)
pkg_search_module(FUSE REQUIRED IMPORTED_TARGET fuse3>=3.18)

find_package(spdlog REQUIRED)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(${PROJECT_NAME}
    src/main.cpp
    src/driver.cpp
)
target_link_libraries(${PROJECT_NAME} PUBLIC
    PkgConfig::FUSE
    spdlog::spdlog
)
target_compile_definitions(${PROJECT_NAME} PUBLIC _FILE_OFFSET_BITS=64)

install(TARGETS ${PROJECT_NAME})

find_package(GTest REQUIRED)
add_executable(test_driver src/test_driver.cpp src/driver.cpp)
target_link_libraries(test_driver GTest::gtest_main)
add_test(NAME test_driver COMMAND test_driver)
