#
# PROJECT:     LiberNT Realtek RTL8821CE Wi-Fi Miniport
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     RTL8821CE PCIe Wi-Fi miniport build rules
# COPYRIGHT:   Copyright 2026 LiberNT
#

add_definitions(
    -DNDIS620_MINIPORT
    -DNDIS_MINIPORT_DRIVER
    -DNDIS_LEGACY_DRIVER=1)

list(APPEND SOURCE
    rtw8821c_tables.c
    rtw8821ce.c
    rtwdata.c
    rtwfw.c
    rtwh2c.c
    rtwh2c.h
    rtwreorder.c
    rtwreorder.h
    rtwsec.c
    rtwsec.h
    rtwmlme.c
    rtwndis.c
    rtwoid.c
    rtwphy.c
    rtwpwr.c
    rtwrx.c
    rtwtx.c
    rtw8821ce.h
    rtwfw.h
    rtwphy.h
    rtwpwr.h
    rtwrx.h
    rtwtables.h
    rtwtx.h)

include_directories(${REACTOS_SOURCE_DIR}/sdk/lib/drivers/rsna_supplicant)

add_library(rtw8821ce MODULE ${SOURCE} rtw8821ce.rc)
set_module_type(rtw8821ce kernelmodedriver)
target_link_libraries(rtw8821ce rsna_supplicant)
add_importlibs(rtw8821ce ndis ntoskrnl hal)
add_cd_file(TARGET rtw8821ce DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/rtw8821c_fw.bin DESTINATION reactos/system32/drivers/realtek NO_CAB FOR all)
if(NOT ENABLE_RTW8852BS)
    add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/LICENCE.rtlwifi_firmware.txt DESTINATION reactos/3rdParty NO_CAB FOR all)
endif()
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/fw/LICENSE.rtw8821c_tables.txt DESTINATION reactos/3rdParty NO_CAB FOR all)
add_driver_inf(rtw8821ce netrtw8821ce.inf)
