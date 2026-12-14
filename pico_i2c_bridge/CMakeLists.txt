cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.2.0-a4)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================

set(PICO_BOARD pico CACHE STRING "Board type")

include(pico_sdk_import.cmake)

project(pico_i2c_bridge C CXX ASM)

pico_sdk_init()

add_executable(pico_i2c_bridge
    src/main.c
    src/bridge.c
    src/i2c_bitbang.c
    src/slip.c
    src/usb_descriptors.c
)

target_include_directories(pico_i2c_bridge PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)

target_link_libraries(pico_i2c_bridge PRIVATE
    pico_stdlib
    pico_unique_id
    tinyusb_device
    tinyusb_board
)

target_compile_options(pico_i2c_bridge PRIVATE -Wall -Wextra -Wno-unused-parameter)

pico_set_program_name(pico_i2c_bridge "REGO600 I2C bridge")
pico_set_program_version(pico_i2c_bridge "0.1")

# USB is ours (TinyUSB CDC with our own protocol), no stdio on it
pico_enable_stdio_usb(pico_i2c_bridge 0)
pico_enable_stdio_uart(pico_i2c_bridge 0)

pico_add_extra_outputs(pico_i2c_bridge)
