spec2def(gpapi.dll gpapi.spec ADD_IMPORTLIB)

add_library(gpapi MODULE
    gpapi.c
    ${CMAKE_CURRENT_BINARY_DIR}/gpapi.def)

set_module_type(gpapi win32dll ENTRYPOINT DllMain 12)
add_importlibs(gpapi msvcrt kernel32 ntdll)
add_cd_file(TARGET gpapi DESTINATION reactos/system32 FOR all)
