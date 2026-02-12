cmake_minimum_required(VERSION 3.16)
project(emu09 C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(emu09
    src/main.c
    src/cpu.c
    src/bus.c
    src/monitor.c
    src/loader.c
    src/disasm.c
    src/devices/uart.c
)

target_include_directories(emu09 PRIVATE src)

if(MSVC)
    target_compile_definitions(emu09 PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(emu09 PRIVATE /W4)
else()
    target_compile_options(emu09 PRIVATE -Wall -Wextra -pedantic)
endif()
