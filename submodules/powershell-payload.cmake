# SPDX-License-Identifier: GPL-3.0-or-later
# Prebuilt PowerShell 7 (Win64, MIT) bundled into Program Files/PowerShell/7.

if(NOT ARCH STREQUAL "amd64")
    return()
endif()
if(ARM64EC_RUNTIME)
    return()
endif()

option(ENABLE_POWERSHELL_PAYLOAD "Bundle PowerShell 7 Win64 into the image" ON)
if(NOT ENABLE_POWERSHELL_PAYLOAD)
    return()
endif()

set(POWERSHELL_PAYLOAD_VERSION "7.7.1" CACHE STRING "PowerShell 7 release version")
set(POWERSHELL_PAYLOAD "" CACHE FILEPATH "Local PowerShell 7 win-x64 .zip used instead of downloading")
set(POWERSHELL_PAYLOAD_URL
    "https://github.com/PowerShell/PowerShell/releases/download/v${POWERSHELL_PAYLOAD_VERSION}/PowerShell-${POWERSHELL_PAYLOAD_VERSION}-win-x64.zip"
    CACHE STRING "URL for the official PowerShell 7 Win64 zip")

set(_ps_dir "${CMAKE_CURRENT_BINARY_DIR}/powershell-payload")
set(_ps_extract "${_ps_dir}/extracted")
file(MAKE_DIRECTORY "${_ps_dir}")

if(POWERSHELL_PAYLOAD)
    get_filename_component(_ps_zip "${POWERSHELL_PAYLOAD}" ABSOLUTE)
    if(NOT EXISTS "${_ps_zip}")
        message(FATAL_ERROR "POWERSHELL_PAYLOAD does not exist: ${_ps_zip}")
    endif()
else()
    set(_ps_zip "${_ps_dir}/PowerShell-${POWERSHELL_PAYLOAD_VERSION}-win-x64.zip")
    if(NOT EXISTS "${_ps_zip}")
        message(STATUS "Downloading PowerShell ${POWERSHELL_PAYLOAD_VERSION} Win64 payload...")
        file(DOWNLOAD "${POWERSHELL_PAYLOAD_URL}" "${_ps_zip}"
             STATUS _ps_dl_status
             TLS_VERIFY ON)
        list(GET _ps_dl_status 0 _ps_dl_code)
        if(NOT _ps_dl_code EQUAL 0)
            file(REMOVE "${_ps_zip}")
            list(GET _ps_dl_status 1 _ps_dl_msg)
            message(FATAL_ERROR "Downloading PowerShell payload failed: ${_ps_dl_msg}")
        endif()
    endif()
endif()

file(SHA256 "${_ps_zip}" _ps_hash)
set(_ps_stamp "${_ps_extract}/.payload-sha256")
set(_ps_extracted_hash "")
if(EXISTS "${_ps_stamp}")
    file(READ "${_ps_stamp}" _ps_extracted_hash)
endif()

if(NOT _ps_extracted_hash STREQUAL _ps_hash OR NOT EXISTS "${_ps_extract}/pwsh.exe")
    file(REMOVE_RECURSE "${_ps_extract}")
    file(MAKE_DIRECTORY "${_ps_extract}")
    file(ARCHIVE_EXTRACT INPUT "${_ps_zip}" DESTINATION "${_ps_extract}")
    if(NOT EXISTS "${_ps_extract}/pwsh.exe")
        message(FATAL_ERROR "Failed to extract PowerShell payload from ${_ps_zip}")
    endif()
    file(WRITE "${_ps_stamp}" "${_ps_hash}")
endif()

# LiberNT's icu.dll only implements the converter (ucnv) subset, but the .NET runtime needs the full
# ICU API at startup ("Cannot get symbol u_getVersion from libicuuc", error 127). Run PowerShell in
# .NET invariant globalization mode so it starts on every machine, with or without a network.
file(READ "${_ps_extract}/pwsh.runtimeconfig.json" _ps_rtcfg)
if(NOT _ps_rtcfg MATCHES "System.Globalization.Invariant")
    string(REPLACE "\"configProperties\": {"
           "\"configProperties\": {\n      \"System.Globalization.Invariant\": true,"
           _ps_rtcfg "${_ps_rtcfg}")
    file(WRITE "${_ps_extract}/pwsh.runtimeconfig.json" "${_ps_rtcfg}")
endif()

# Hardened default configuration: RemoteSigned execution policy + telemetry off
set(_ps_config "${_ps_dir}/powershell.config.json")
file(WRITE "${_ps_config}"
"{\n"
"  \"Microsoft.PowerShell:ExecutionPolicy\": \"RemoteSigned\",\n"
"  \"DisableImplicitWinCompat\": false\n"
"}\n")

file(GLOB_RECURSE _ps_files RELATIVE "${_ps_extract}" "${_ps_extract}/*")
foreach(_ps_rel IN LISTS _ps_files)
    if(_ps_rel STREQUAL ".payload-sha256" OR _ps_rel STREQUAL "powershell.config.json")
        continue()
    endif()
    get_filename_component(_ps_subdir "${_ps_rel}" DIRECTORY)
    if(_ps_subdir STREQUAL "")
        set(_ps_dest "Program Files/PowerShell/7")
    else()
        set(_ps_dest "Program Files/PowerShell/7/${_ps_subdir}")
    endif()
    add_cd_file(FILE "${_ps_extract}/${_ps_rel}" DESTINATION "${_ps_dest}" FOR all)
endforeach()

add_cd_file(FILE "${_ps_config}" DESTINATION "Program Files/PowerShell/7" FOR all)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ps_zip}")
message(STATUS "PowerShell ${POWERSHELL_PAYLOAD_VERSION} Win64 payload bundled from ${_ps_zip}")
