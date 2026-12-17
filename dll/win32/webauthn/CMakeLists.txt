spec2def(webauthn.dll webauthn.spec ADD_IMPORTLIB)

add_library(webauthn MODULE
    webauthn.c
    ${CMAKE_CURRENT_BINARY_DIR}/webauthn.def)

set_module_type(webauthn win32dll ENTRYPOINT DllMain 12)
add_importlibs(webauthn msvcrt kernel32 ntdll)
add_cd_file(TARGET webauthn DESTINATION reactos/system32 FOR all)
