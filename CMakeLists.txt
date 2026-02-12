cmake_minimum_required(VERSION 3.16)
project(emu09 C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Core emulator library (shared between main exe and tests)
set(EMU09_CORE_SOURCES
    src/cpu.c
    src/bus.c
    src/monitor.c
    src/loader.c
    src/disasm.c
    src/coco.c
    src/devices/uart.c
    src/devices/pia.c
    src/devices/sam.c
    src/devices/vdg.c
    src/devices/keyboard.c
)

add_executable(emu09
    src/main.c
    ${EMU09_CORE_SOURCES}
)

target_include_directories(emu09 PRIVATE src)

if(MSVC)
    target_compile_definitions(emu09 PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(emu09 PRIVATE /W4)
else()
    target_compile_options(emu09 PRIVATE -Wall -Wextra -pedantic)
endif()

# Test target using testy framework
enable_testing()

add_executable(emu09_tests
    test/testy/test_main.c
    test/test_all.c
    test/test_cpu.c
    test/test_bus.c
    test/test_pia.c
    test/test_sam.c
    test/test_loader.c
    ${EMU09_CORE_SOURCES}
)

target_include_directories(emu09_tests PRIVATE src test/testy)

if(MSVC)
    target_compile_definitions(emu09_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(emu09_tests PRIVATE /W4)
else()
    target_compile_options(emu09_tests PRIVATE -Wall -Wextra -pedantic)
endif()

add_test(NAME emu09_tests COMMAND emu09_tests)
