include_directories(
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/zlib
    ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/zlib/contrib)

add_executable(tar tar.c)
set_module_type(tar win32cui UNICODE)
target_link_libraries(tar minizip zlib)
add_importlibs(tar msvcrt kernel32)
add_cd_file(TARGET tar DESTINATION reactos/system32 FOR all)
