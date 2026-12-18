#
# PROJECT:     LiberNT Surface Serial Hub & KIP HID Drivers
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build rules for surfacesam.sys and surfacehid.sys
# COPYRIGHT:   Copyright 2026 LiberNT Contributors
#

add_library(surfacesam MODULE surfacesam.c ssh_proto.c surfacesam.rc)
set_module_type(surfacesam kmdfdriver)
target_link_libraries(surfacesam libcntpr ${PSEH_LIB})
add_importlibs(surfacesam ntoskrnl hal)
add_cd_file(TARGET surfacesam DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(surfacesam surfacesam.inf)

add_library(surfacehid MODULE surfacehid.c surfacehid.rc)
set_module_type(surfacehid kernelmodedriver)
add_importlibs(surfacehid hidclass ntoskrnl hal)
add_cd_file(TARGET surfacehid DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(surfacehid surfacehid.inf)
