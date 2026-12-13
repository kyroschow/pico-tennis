# firmware/ — the tennis project's Pico targets.
#
#   tennis_console      Pico 2 W: Bluetooth LE central for the remotes, the
#                       game, VGA drawing and DAC sound
#   tennis_remote_p1/2  Pico W: MPU6050 + serve button + haptic motor,
#                       Bluetooth LE peripheral
#
# Every image lands in build/firmware/<target>.elf, so VS Code's Run/Flash/
# Debug work the same way for all three: pick the target in the CMake status
# bar (tools/load.sh knows which chip each one is).
#
# The two kinds of board need different PICO_BOARD settings, and the SDK
# allows one per build directory. So the main build (build/, pico_w, what VS
# Code configures) builds the remotes, and builds the console in a nested
# pico2_w build (build/console-pico2w/) through ExternalProject. One
# `cmake --build build` builds all three. The console's images are copied to
# build/firmware/ next to the remotes'.
#
# Starts from Hunter Adams' and Bruce Land's demos (VGA_Graphics,
# Bluetooth/GATT_Server and GATT_Client, Sensors/MPU6050_IMU_Demo, Lab 1 DDS).

# ################## BEGIN AI-GENERATED CODE ##################
# Shared by every target: the packet format, the GATT database, the BTstack
# configuration, protothreads
set(TENNIS_COMMON ${CMAKE_CURRENT_LIST_DIR}/common)
# The game, in plain C (also built on the laptop by test/run.sh)
set(TENNIS_GAME ${CMAKE_CURRENT_LIST_DIR}/game)

if (NOT PICO_CYW43_SUPPORTED)
    message(FATAL_ERROR "pico-tennis needs wireless boards (pico_w for the remotes, pico2_w for the console); "
                        "got PICO_BOARD=${PICO_BOARD}")
endif()

if (PICO_PLATFORM MATCHES "rp2350")
    # ======================== console (Pico 2 W) ========================
    add_executable(tennis_console)

    # Optimize at -O3, as in the labs. target_compile_options() puts it after the
    # build type's -Og/-O2 on the command line, so it wins even in a Debug build.
    target_compile_options(tennis_console PRIVATE -O3)

    # must match with pio filename and executable name from above
    pico_generate_pio_header(tennis_console ${CMAKE_CURRENT_LIST_DIR}/console/VGA/hsync.pio)
    pico_generate_pio_header(tennis_console ${CMAKE_CURRENT_LIST_DIR}/console/VGA/vsync.pio)
    pico_generate_pio_header(tennis_console ${CMAKE_CURRENT_LIST_DIR}/console/VGA/rgb.pio)

    target_sources(tennis_console PRIVATE
            ${CMAKE_CURRENT_LIST_DIR}/console/console.c
            ${CMAKE_CURRENT_LIST_DIR}/console/render.c
            ${CMAKE_CURRENT_LIST_DIR}/console/racket_track.c
            ${CMAKE_CURRENT_LIST_DIR}/console/racket_stream.c
            ${CMAKE_CURRENT_LIST_DIR}/console/sound.c
            ${CMAKE_CURRENT_LIST_DIR}/console/VGA/vga16_graphics_v3.c
            ${TENNIS_GAME}/physics.c
            ${TENNIS_GAME}/movement.c
            ${TENNIS_GAME}/sim.c
            ${TENNIS_GAME}/pose.c
            )

    target_include_directories(tennis_console PRIVATE
            ${CMAKE_CURRENT_LIST_DIR}/console
            ${TENNIS_COMMON}
            ${TENNIS_GAME}
            )

    # printf goes to both the UART and USB. USB stdio also lets picotool
    # reboot the console into BOOTSEL for flashing.
    pico_enable_stdio_usb(tennis_console 1)
    pico_enable_stdio_uart(tennis_console 1)

    # The console is the central (btstack_config.h), and takes the attribute
    # handles from the remotes' GATT database instead of discovering them
    target_compile_definitions(tennis_console PRIVATE TENNIS_BLE_CENTRAL=1)
    pico_btstack_make_gatt_header(tennis_console PRIVATE ${TENNIS_COMMON}/tennis.gatt)

    target_link_libraries(tennis_console PRIVATE
            pico_cyw43_arch_none
            pico_btstack_ble
            pico_btstack_cyw43
            pico_stdlib
            pico_multicore
            pico_sync
            pico_bootsel_via_double_reset
            hardware_pio
            hardware_dma
            hardware_spi
            hardware_irq
            hardware_timer
            hardware_sync
            )

    pico_add_extra_outputs(tennis_console)
else()
    # ======================== remotes (Pico W) ========================
    # Both remotes run the same code; only PLAYER_ID differs, so flash
    # tennis_remote_p1 to one board and tennis_remote_p2 to the other.
    function(tennis_remote TARGET PLAYER)
        add_executable(${TARGET})
        target_compile_options(${TARGET} PRIVATE -O3)

        target_sources(${TARGET} PRIVATE
                ${CMAKE_CURRENT_LIST_DIR}/remote/remote.c
                ${CMAKE_CURRENT_LIST_DIR}/remote/mpu6050.c
                ${CMAKE_CURRENT_LIST_DIR}/remote/imu_filter.c
                ${CMAKE_CURRENT_LIST_DIR}/remote/swing_detect.c
                )

        target_include_directories(${TARGET} PRIVATE
                ${TENNIS_COMMON}
                ${CMAKE_CURRENT_LIST_DIR}/remote
                )

        target_compile_definitions(${TARGET} PRIVATE PLAYER_ID=${PLAYER})
        pico_btstack_make_gatt_header(${TARGET} PRIVATE ${TENNIS_COMMON}/tennis.gatt)

        # printf goes to both the UART and USB, so plugging a remote into the laptop
        # shows its link/IMU status without a debug probe. USB stdio also lets
        # picotool reboot it into BOOTSEL for flashing.
        pico_enable_stdio_usb(${TARGET} 1)
        pico_enable_stdio_uart(${TARGET} 1)

        target_link_libraries(${TARGET} PRIVATE
                pico_cyw43_arch_none
                pico_btstack_ble
                pico_btstack_cyw43
                pico_stdlib
                pico_multicore
                pico_sync
                pico_bootsel_via_double_reset
                hardware_i2c
                hardware_pwm
                hardware_irq
                hardware_sync
                )

        pico_add_extra_outputs(${TARGET})
    endfunction()

    tennis_remote(tennis_remote_p1 1)
    tennis_remote(tennis_remote_p2 2)

    # For VS Code's one debug config (.vscode/launch.json), keyed by the build
    # target picked in the status bar: next to each image, an OpenOCD target
    # file and the chip's register map (SVD)
    function(tennis_debug_files TARGET CHIP)
        string(TOUPPER ${CHIP} CHIP_UPPER)
        file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/${TARGET}.openocd.cfg "source [find target/${CHIP}.cfg]\n")
        configure_file(${PICO_SDK_PATH}/src/${CHIP}/hardware_regs/${CHIP_UPPER}.svd
                       ${CMAKE_CURRENT_BINARY_DIR}/${TARGET}.svd COPYONLY)
    endfunction()
    tennis_debug_files(tennis_remote_p1 rp2040)
    tennis_debug_files(tennis_remote_p2 rp2040)
    tennis_debug_files(tennis_console rp2350)

    # ======================== console, nested pico2_w build ========================
    # internal_console_build runs the nested build; tennis_console (below) is
    # the one to pick in VS Code: it also copies the images next to the remotes'.
    include(ExternalProject)
    set(TENNIS_CONSOLE_BUILD ${CMAKE_BINARY_DIR}/console-pico2w)
    ExternalProject_Add(internal_console_build
            SOURCE_DIR ${CMAKE_SOURCE_DIR}
            BINARY_DIR ${TENNIS_CONSOLE_BUILD}
            CMAKE_GENERATOR ${CMAKE_GENERATOR}
            CMAKE_ARGS
                -DPICO_BOARD=pico2_w
                -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
                -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
            BUILD_COMMAND ${CMAKE_COMMAND} --build ${TENNIS_CONSOLE_BUILD} --target tennis_console
            INSTALL_COMMAND ""
            # Let the nested build decide what's out of date
            BUILD_ALWAYS ON
            BUILD_BYPRODUCTS ${TENNIS_CONSOLE_BUILD}/firmware/tennis_console.elf
            )

    # `tennis_console` in this build: the nested build, then its images copied
    # next to the remotes' (build/firmware/tennis_console.elf/.uf2)
    add_custom_target(tennis_console ALL
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${TENNIS_CONSOLE_BUILD}/firmware/tennis_console.elf
                    ${TENNIS_CONSOLE_BUILD}/firmware/tennis_console.uf2
                    ${TENNIS_CONSOLE_BUILD}/firmware/tennis_console.dis
                    ${CMAKE_CURRENT_BINARY_DIR}
            # One compile database with both builds' files, for the editor
            # (.vscode/c_cpp_properties.json, .clangd): build/merged/
            COMMAND ${CMAKE_COMMAND}
                    -DIN1=${CMAKE_BINARY_DIR}/compile_commands.json
                    -DIN2=${TENNIS_CONSOLE_BUILD}/compile_commands.json
                    -DOUT=${CMAKE_BINARY_DIR}/merged/compile_commands.json
                    -P ${CMAKE_CURRENT_LIST_DIR}/cmake/merge_compile_commands.cmake
            DEPENDS internal_console_build
            COMMENT "Console (Pico 2 W) images -> build/firmware/"
            )
endif()
# ################### END AI-GENERATED CODE ###################
