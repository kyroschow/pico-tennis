# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.0)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.0)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================

# pico-tennis firmware: the console (Pico 2 W: game, VGA, sound) and the two remotes (Pico W).
# The browser half of the project is in web/.
#
# ################## BEGIN AI-GENERATED CODE ##################
# build/ is for the remotes (Pico W, RP2040 + CYW43 radio). firmware/CMakeLists.txt
# builds the console (Pico 2 W) in a nested pico2_w build inside it.
set(PICO_BOARD pico2_w CACHE STRING "Board type")

cmake_minimum_required(VERSION 3.13)

# Emit compile_commands.json for IntelliSense
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Pull in the Pico SDK (must be before project)
include(pico_sdk_import.cmake)

project(pico_tennis C CXX ASM)

pico_sdk_init()

add_subdirectory(firmware)
# ################### END AI-GENERATED CODE ###################
