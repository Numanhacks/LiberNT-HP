
spec2def(lntui.dll lntui.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    themestate.cpp
    tokens.cpp)

add_library(lntui MODULE
    ${SOURCE}
    lntui.rc
    ${CMAKE_CURRENT_BINARY_DIR}/lntui.def)

set_property(TARGET lntui PROPERTY CXX_STANDARD 17)
set_property(TARGET lntui PROPERTY CXX_STANDARD_REQUIRED ON)
set_module_type(lntui win32dll UNICODE)
target_link_libraries(lntui cpprt)
add_importlibs(lntui advapi32 user32 msvcrt kernel32)
add_cd_file(TARGET lntui DESTINATION reactos/system32 FOR all)
