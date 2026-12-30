cmake_minimum_required(VERSION 3.16)
project(emu09 C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Find SDL2 (optional — via vcpkg or system)
find_package(SDL2 CONFIG QUIET)

# Core emulator library (shared between main exe and tests)
set(EMU09_CORE_SOURCES
    src/cpu.c
    src/bus.c
    src/monitor.c
    src/loader.c
    src/romfind.c
    src/throttle.c
    src/disasm.c
    src/coco.c
    src/state.c
    src/devices/uart.c
    src/devices/pia.c
    src/devices/sam.c
    src/devices/vdg.c
    src/devices/keyboard.c
    src/devices/fdc.c
    src/devices/cassette.c
    src/devices/sound.c
    src/devices/printer.c
)

if(SDL2_FOUND)
    list(APPEND EMU09_CORE_SOURCES src/devices/sdl_display.c)
endif()

add_executable(emu09
    src/main.c
    ${EMU09_CORE_SOURCES}
)

target_include_directories(emu09 PRIVATE src)

if(SDL2_FOUND)
    target_compile_definitions(emu09 PRIVATE EMU09_SDL)
    target_link_libraries(emu09 PRIVATE
        $<TARGET_NAME_IF_EXISTS:SDL2::SDL2main>
        $<IF:$<TARGET_EXISTS:SDL2::SDL2>,SDL2::SDL2,SDL2::SDL2-static>
    )
    message(STATUS "SDL2 found — building with SDL2 display")
else()
    message(STATUS "SDL2 not found — building with ANSI terminal display only")
endif()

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
    test/test_romfind.c
    test/test_cassette.c
    test/test_disasm.c
    test/test_6309.c
    test/test_sound.c
    test/test_coco.c
    test/test_state.c
    test/test_printer.c
    test/test_keyboard.c
    test/test_throttle.c
    test/test_fdc.c
    ${EMU09_CORE_SOURCES}
)

target_include_directories(emu09_tests PRIVATE src test/testy)

if(SDL2_FOUND)
    target_compile_definitions(emu09_tests PRIVATE EMU09_SDL)
    target_link_libraries(emu09_tests PRIVATE
        $<TARGET_NAME_IF_EXISTS:SDL2::SDL2main>
        $<IF:$<TARGET_EXISTS:SDL2::SDL2>,SDL2::SDL2,SDL2::SDL2-static>
    )
endif()

if(MSVC)
    target_compile_definitions(emu09_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(emu09_tests PRIVATE /W4)
else()
    target_compile_options(emu09_tests PRIVATE -Wall -Wextra -pedantic)
endif()

add_test(NAME emu09_tests COMMAND emu09_tests)
