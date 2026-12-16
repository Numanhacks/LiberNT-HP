# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Task Manager host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

find_package(Python3 QUIET COMPONENTS Interpreter)
find_program(HOST_TEST_CXX NAMES c++ g++ clang++)
if(Python3_Interpreter_FOUND AND HOST_TEST_CXX)
    add_test(NAME taskmgr11.gpu_adapter_filter COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gpu-adapter-filter-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cxx ${HOST_TEST_CXX})
endif()
