add_executable(powershell powershell.c)
set_module_type(powershell win32cui UNICODE)
add_importlibs(powershell msvcrt kernel32)
add_cd_file(TARGET powershell DESTINATION reactos/system32/WindowsPowerShell/v1.0 FOR all)
add_cd_file(TARGET powershell DESTINATION reactos/system32 NAME_ON_CD pwsh.exe FOR all)

# Standard Windows PowerShell management modules backed by the WMI/CIM provider.
foreach(_ps_module Storage NetTCPIP PnpDevice ScheduledTasks)
    add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/modules/${_ps_module}/${_ps_module}.psd1" DESTINATION "Program Files/PowerShell/7/Modules/${_ps_module}" FOR all)
    add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/modules/${_ps_module}/${_ps_module}.psm1" DESTINATION "Program Files/PowerShell/7/Modules/${_ps_module}" FOR all)
endforeach()
