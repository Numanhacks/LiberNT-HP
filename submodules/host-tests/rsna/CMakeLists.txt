# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     RSNA supplicant AES regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(_rsna_dir ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/drivers/rsna_supplicant)
add_executable(rsna_aes aes-test.c ${_rsna_dir}/rsna_aes.c ${_rsna_dir}/rsna_ccmp.c ${_rsna_dir}/rsna_cmac.c)
target_include_directories(rsna_aes BEFORE PRIVATE ${_rsna_dir})
target_compile_definitions(rsna_aes PRIVATE _RSNA_HOST_TEST)
target_compile_options(rsna_aes PRIVATE -Wall -Wextra)
add_test(NAME rsna.aes COMMAND rsna_aes)
