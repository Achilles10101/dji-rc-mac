cmake_minimum_required(VERSION 3.16)

# apple silicon by default; flip DJI_RC_UNIVERSAL on for a fat binary that
# also runs on intel macs. has to be set before the project() call.
if(APPLE)
    option(DJI_RC_UNIVERSAL "Build a universal arm64 + x86_64 binary" OFF)
    if(DJI_RC_UNIVERSAL)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    endif()
    # IOHIDUserDeviceCreateWithProperties landed in 10.15
    if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "" FORCE)
    endif()
endif()

project(dji-rc C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_compile_options(-Wall -Wextra -Wpedantic)

set(DJI_RC_SOURCES
    src/main.c
    src/dji_protocol.c
    src/dji_net.c
)

# the ncurses display is worth having on a desktop and dead weight on a
# headless pi, where leaving it out drops the only dependency past libc.
# visual_stub.c stands in so main.c does not need to know either way.
option(DJI_RC_VISUAL "Build the ncurses controller display" ON)
if(DJI_RC_VISUAL)
    find_package(Curses REQUIRED)
    list(APPEND DJI_RC_SOURCES src/visual.c)
else()
    list(APPEND DJI_RC_SOURCES src/visual_stub.c)
endif()

#
# Which virtual joystick backend to build.
#
# Linux has two now, so the platform alone no longer decides. "auto" keeps
# the historical behaviour — uinput on linux, IOHIDUserDevice on macos — and
# the pi installer asks for usbgadget explicitly.
#
set(DJI_RC_BACKEND "auto" CACHE STRING
    "Joystick backend: auto | uinput | usbgadget | machid")
set_property(CACHE DJI_RC_BACKEND PROPERTY STRINGS
    auto uinput usbgadget machid)

if(DJI_RC_BACKEND STREQUAL "auto")
    if(APPLE)
        set(DJI_RC_BACKEND_RESOLVED "machid")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(DJI_RC_BACKEND_RESOLVED "uinput")
    else()
        message(FATAL_ERROR
            "No virtual joystick backend for ${CMAKE_SYSTEM_NAME}. "
            "Linux (uinput, usbgadget) and macOS (IOHIDUserDevice) are supported.")
    endif()
else()
    set(DJI_RC_BACKEND_RESOLVED "${DJI_RC_BACKEND}")
endif()

if(DJI_RC_BACKEND_RESOLVED STREQUAL "machid")
    if(NOT APPLE)
        message(FATAL_ERROR "The machid backend needs macOS.")
    endif()
    list(APPEND DJI_RC_SOURCES src/joystick_machid.c src/hid_report.c)
elseif(DJI_RC_BACKEND_RESOLVED STREQUAL "uinput")
    list(APPEND DJI_RC_SOURCES src/joystick_uinput.c)
elseif(DJI_RC_BACKEND_RESOLVED STREQUAL "usbgadget")
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "The usbgadget backend needs Linux.")
    endif()
    list(APPEND DJI_RC_SOURCES src/joystick_usbgadget.c src/hid_report.c)
else()
    message(FATAL_ERROR "Unknown DJI_RC_BACKEND '${DJI_RC_BACKEND}'.")
endif()

message(STATUS "Joystick backend: ${DJI_RC_BACKEND_RESOLVED}")

# the gadget setup script feeds this straight into configfs, so the
# descriptor it publishes is by construction the one the driver reports against
if(DJI_RC_BACKEND_RESOLVED STREQUAL "usbgadget")
    add_executable(dji-rc-hid-descriptor
        src/hid_descriptor_dump.c src/hid_report.c)
endif()

add_executable(dji-rc-joystick ${DJI_RC_SOURCES})

if(DJI_RC_VISUAL)
    target_include_directories(dji-rc-joystick PRIVATE ${CURSES_INCLUDE_DIRS})
    target_link_libraries(dji-rc-joystick ${CURSES_LIBRARIES})
endif()

if(APPLE)
    target_link_libraries(dji-rc-joystick
        "-framework IOKit"
        "-framework CoreFoundation")

    # standalone check for whether this machine will allow a virtual HID
    # device at all. not built by default: cmake --build build --target hid-check
    add_executable(hid-check EXCLUDE_FROM_ALL macos/hid_check.c)
    target_link_libraries(hid-check
        "-framework IOKit"
        "-framework CoreFoundation")

    # ad-hoc sign with the virtual HID entitlement after every build.
    #
    # only useful on a machine running with amfi_get_out_of_my_way=1, where
    # an unapproved entitlement is honoured instead of being fatal. the
    # signature does not survive relinking, and forgetting to redo it looks
    # exactly like the entitlement not working, so wire it into the build
    # rather than leaving it as a step to remember.
    option(DJI_RC_SIGN_HID
           "Ad-hoc sign with the virtual HID entitlement after building" OFF)
    if(DJI_RC_SIGN_HID)
        add_custom_command(TARGET dji-rc-joystick POST_BUILD
            COMMAND codesign --force --sign - --entitlements
                    "${CMAKE_CURRENT_SOURCE_DIR}/macos/dji-rc.entitlements"
                    "$<TARGET_FILE:dji-rc-joystick>"
            COMMENT "Signing with com.apple.developer.hid.virtual.device")
    endif()
endif()
