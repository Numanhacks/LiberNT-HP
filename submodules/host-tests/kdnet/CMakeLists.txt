# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Network debugger host tests
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

add_executable(kdlog_usb_test kdlog-usb-test.c)
add_test(NAME kdnet.kdlog_usb COMMAND kdlog_usb_test)

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME kdnet.address_wait COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/address-wait-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()

host_c_test(NAME kdnet.share SOURCE t_kdshare.c COMPONENT kdnet)
host_c_test(NAME kdnet.crash_relay SOURCE t_crash_relay.c COMPONENT kdnet)
host_c_test(NAME kdnet.adapter_change SOURCE t_adapter_change.c COMPONENT kdnet)
host_c_test(NAME kdnet.usb_takeover SOURCE t_usb_takeover.c COMPONENT kd_usbnet)
