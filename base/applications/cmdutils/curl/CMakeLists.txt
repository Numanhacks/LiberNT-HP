add_executable(curl curl.c)
set_module_type(curl win32cui UNICODE)
add_importlibs(curl wininet msvcrt kernel32)
add_cd_file(TARGET curl DESTINATION reactos/system32 FOR all)
