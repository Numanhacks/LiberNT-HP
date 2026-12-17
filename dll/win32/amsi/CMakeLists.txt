spec2def(amsi.dll amsi.spec ADD_IMPORTLIB)

add_library(amsi MODULE
    amsi.c
    ${CMAKE_CURRENT_BINARY_DIR}/amsi.def)

set_module_type(amsi win32dll ENTRYPOINT DllMain 12)
add_importlibs(amsi msvcrt kernel32 ntdll)
add_cd_file(TARGET amsi DESTINATION reactos/system32 FOR all)
