#
# PROJECT:     LiberNT AMD FCH DesignWare UART driver
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     AMD FCH DesignWare UART driver build rules
# COPYRIGHT:   Copyright 2026 LiberNT Contributors
#

add_library(amduart MODULE amduart.c amduart.rc)
set_module_type(amduart kmdfdriver)
target_link_libraries(amduart sercx2stubs libcntpr ${PSEH_LIB})
add_importlibs(amduart ntoskrnl hal)
add_cd_file(TARGET amduart DESTINATION reactos/system32/drivers NO_CAB FOR all)
add_driver_inf(amduart amduart.inf)
