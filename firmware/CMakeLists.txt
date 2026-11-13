# firmware/ — the tennis project's Pico targets.
#
#   tennis_console      console: WiFi access point for the remotes, forwards
#                       their packets over USB serial to the web page (web/)
#   tennis_remote_p1/2  remotes: MPU6050 + serve button + haptic motor, UDP
#
# All three are Pico W boards. Starts from Hunter Adams' and Bruce Land's RP2040
# demos (WiFi/UDP, Sensors/MPU6050_IMU_Demo) and the pico-examples access_point
# demo (DHCP server).

# ################## BEGIN AI-GENERATED CODE ##################
# Address of the console's access point. The remotes don't need this: they
# send to whatever gateway the console's DHCP server hands them.
set(TENNIS_AP_IP 192.168.4.1)

# Shared by every target: WiFi/packet definitions, lwipopts.h, protothreads,
# and (console only) the web page protocol and COBS
set(TENNIS_COMMON ${CMAKE_CURRENT_LIST_DIR}/common)

if (NOT PICO_CYW43_SUPPORTED)
    message(FATAL_ERROR "pico-tennis needs a Pico W (PICO_BOARD=pico_w); got PICO_BOARD=${PICO_BOARD}")
endif()

# ======================== console ========================
add_executable(tennis_console)

# Optimize at -O3, as in the labs. target_compile_options() puts it after the
# build type's -Og/-O2 on the command line, so it wins even in a Debug build.
target_compile_options(tennis_console PRIVATE -O3)

target_sources(tennis_console PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/console/console.c
        ${CMAKE_CURRENT_LIST_DIR}/console/usb_descriptors.c
        ${CMAKE_CURRENT_LIST_DIR}/console/dhcpserver/dhcpserver.c
        ${TENNIS_COMMON}/cobs.c
        )

# console/ first, for its tusb_config.h
target_include_directories(tennis_console PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/console
        ${TENNIS_COMMON}
        ${CMAKE_CURRENT_LIST_DIR}/console/dhcpserver
        )

# USB carries the COBS-framed messages to the page through TinyUSB directly
# (console/tusb_config.h, console/usb_descriptors.c), so stdio stays on the
# UART and never mixes text into the binary stream
pico_enable_stdio_usb(tennis_console 0)
pico_enable_stdio_uart(tennis_console 1)

target_link_libraries(tennis_console PRIVATE
        pico_cyw43_arch_lwip_threadsafe_background
        pico_stdlib
        pico_unique_id
        pico_bootsel_via_double_reset
        tinyusb_device
        )

pico_configure_ip4_address(tennis_console PRIVATE
        CYW43_DEFAULT_IP_AP_ADDRESS ${TENNIS_AP_IP}
        )

pico_add_extra_outputs(tennis_console)

# ======================== remotes ========================
# Both remotes run the same code; only PLAYER_ID differs, so flash
# tennis_remote_p1 to one board and tennis_remote_p2 to the other.
function(tennis_remote TARGET PLAYER)
    add_executable(${TARGET})
    target_compile_options(${TARGET} PRIVATE -O3)

    target_sources(${TARGET} PRIVATE
            ${CMAKE_CURRENT_LIST_DIR}/remote/remote.c
            ${CMAKE_CURRENT_LIST_DIR}/remote/mpu6050.c
            )

    target_include_directories(${TARGET} PRIVATE
            ${TENNIS_COMMON}
            ${CMAKE_CURRENT_LIST_DIR}/remote
            )

    target_compile_definitions(${TARGET} PRIVATE PLAYER_ID=${PLAYER})

    # printf goes to both the UART and USB, so plugging a remote into the laptop
    # shows its WiFi/IMU status without a debug probe. USB stdio also lets
    # picotool reboot it into BOOTSEL for flashing.
    pico_enable_stdio_usb(${TARGET} 1)
    pico_enable_stdio_uart(${TARGET} 1)

    target_link_libraries(${TARGET} PRIVATE
            pico_cyw43_arch_lwip_threadsafe_background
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
# ################### END AI-GENERATED CODE ###################
