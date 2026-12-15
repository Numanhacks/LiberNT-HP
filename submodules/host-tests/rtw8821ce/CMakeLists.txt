# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     RTL8821CE Wi-Fi miniport host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(_rtw8821ce_dir ${REACTOS_HOST_SOURCE_ROOT}/drivers/network/dd/rtw8821ce)
add_executable(rtw8821ce_pwrseq pwrseq-test.c ${_rtw8821ce_dir}/rtwpwr.c)
target_include_directories(rtw8821ce_pwrseq BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_rtw8821ce_dir})
target_compile_options(rtw8821ce_pwrseq PRIVATE -Wall -Wextra)
add_test(NAME rtw8821ce.pwrseq COMMAND rtw8821ce_pwrseq)

add_executable(rtw8821ce_fw fw-test.c ${_rtw8821ce_dir}/rtwfw.c ${_rtw8821ce_dir}/rtwpwr.c)
target_include_directories(rtw8821ce_fw BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_rtw8821ce_dir})
target_compile_definitions(rtw8821ce_fw PRIVATE "RTW_FW_FILE=\"${_rtw8821ce_dir}/fw/rtw8821c_fw.bin\"")
target_compile_options(rtw8821ce_fw PRIVATE -Wall -Wextra)
add_test(NAME rtw8821ce.fw COMMAND rtw8821ce_fw)

add_executable(rtw8821ce_phyrx phyrx-test.c ${_rtw8821ce_dir}/rtwphy.c ${_rtw8821ce_dir}/rtwrx.c ${_rtw8821ce_dir}/rtwfw.c
    ${_rtw8821ce_dir}/rtwpwr.c ${_rtw8821ce_dir}/rtw8821c_tables.c)
target_include_directories(rtw8821ce_phyrx BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_rtw8821ce_dir})
target_compile_options(rtw8821ce_phyrx PRIVATE -Wall -Wextra)
add_test(NAME rtw8821ce.phyrx COMMAND rtw8821ce_phyrx)

add_executable(rtw8821ce_tx tx-test.c ${_rtw8821ce_dir}/rtwtx.c)
target_include_directories(rtw8821ce_tx BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_rtw8821ce_dir})
target_compile_options(rtw8821ce_tx PRIVATE -Wall -Wextra)
add_test(NAME rtw8821ce.tx COMMAND rtw8821ce_tx)

add_executable(rtw8821ce_h2c h2c-test.c ${_rtw8821ce_dir}/rtwh2c.c)
target_include_directories(rtw8821ce_h2c BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_rtw8821ce_dir})
target_compile_options(rtw8821ce_h2c PRIVATE -Wall -Wextra)
add_test(NAME rtw8821ce.h2c COMMAND rtw8821ce_h2c)
add_executable(rtw8821ce_reorder reorder-test.c ${_rtw8821ce_dir}/rtwreorder.c)
target_include_directories(rtw8821ce_reorder BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_rtw8821ce_dir})
target_compile_options(rtw8821ce_reorder PRIVATE -Wall -Wextra)
add_test(NAME rtw8821ce.reorder COMMAND rtw8821ce_reorder)
add_executable(rtw8821ce_sec sec-test.c ${_rtw8821ce_dir}/rtwsec.c)
target_include_directories(rtw8821ce_sec BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${_rtw8821ce_dir})
target_compile_options(rtw8821ce_sec PRIVATE -Wall -Wextra)
add_test(NAME rtw8821ce.sec COMMAND rtw8821ce_sec)
