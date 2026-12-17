# SPDX-License-Identifier: GPL-3.0-or-later
# Prebuilt Mozilla Firefox ESR (Win64, MPL-2.0) bundled into Program Files/Mozilla Firefox.

if(NOT ARCH STREQUAL "amd64")
    return()
endif()
if(ARM64EC_RUNTIME)
    return()
endif()

option(ENABLE_FIREFOX_PAYLOAD "Bundle Mozilla Firefox ESR Win64 into the image" ON)
if(NOT ENABLE_FIREFOX_PAYLOAD)
    return()
endif()

set(FIREFOX_PAYLOAD "" CACHE FILEPATH "Local Firefox ESR win64 installer .exe used instead of downloading")
set(FIREFOX_PAYLOAD_URL "https://download.mozilla.org/?product=firefox-esr-latest-ssl&os=win64&lang=en-US"
    CACHE STRING "URL for the official Mozilla Firefox ESR Win64 installer")

set(_ff_dir "${CMAKE_CURRENT_BINARY_DIR}/firefox-payload")
set(_ff_extract "${_ff_dir}/extracted")
set(_ff_core "${_ff_extract}/core")
file(MAKE_DIRECTORY "${_ff_dir}")

if(FIREFOX_PAYLOAD)
    get_filename_component(_ff_exe "${FIREFOX_PAYLOAD}" ABSOLUTE)
    if(NOT EXISTS "${_ff_exe}")
        message(FATAL_ERROR "FIREFOX_PAYLOAD does not exist: ${_ff_exe}")
    endif()
else()
    set(_ff_exe "${_ff_dir}/firefox-esr-win64.exe")
    if(NOT EXISTS "${_ff_exe}")
        message(STATUS "Downloading Mozilla Firefox ESR Win64 payload...")
        file(DOWNLOAD "${FIREFOX_PAYLOAD_URL}" "${_ff_exe}"
             STATUS _ff_dl_status
             TLS_VERIFY ON)
        list(GET _ff_dl_status 0 _ff_dl_code)
        if(NOT _ff_dl_code EQUAL 0)
            file(REMOVE "${_ff_exe}")
            list(GET _ff_dl_status 1 _ff_dl_msg)
            message(FATAL_ERROR "Downloading Firefox ESR payload failed: ${_ff_dl_msg}")
        endif()
    endif()
endif()

file(SHA256 "${_ff_exe}" _ff_hash)
set(_ff_stamp "${_ff_extract}/.payload-sha256")
set(_ff_extracted_hash "")
if(EXISTS "${_ff_stamp}")
    file(READ "${_ff_stamp}" _ff_extracted_hash)
endif()

if(NOT _ff_extracted_hash STREQUAL _ff_hash OR NOT EXISTS "${_ff_core}/firefox.exe")
    find_program(_ff_7z NAMES 7z 7za
                 HINTS "C:/Program Files/7-Zip" "C:/Program Files (x86)/7-Zip")
    if(NOT _ff_7z)
        message(FATAL_ERROR "7-Zip (7z) is required to extract the Firefox ESR payload")
    endif()
    file(REMOVE_RECURSE "${_ff_extract}")
    file(MAKE_DIRECTORY "${_ff_extract}")
    execute_process(COMMAND "${_ff_7z}" x -y "-o${_ff_extract}" "${_ff_exe}"
                    RESULT_VARIABLE _ff_rc
                    OUTPUT_QUIET)
    if(NOT _ff_rc EQUAL 0 OR NOT EXISTS "${_ff_core}/firefox.exe")
        message(FATAL_ERROR "Failed to extract Firefox ESR payload from ${_ff_exe}")
    endif()
    file(WRITE "${_ff_stamp}" "${_ff_hash}")
endif()

set(_ff_policies "${_ff_dir}/policies.json")
file(WRITE "${_ff_policies}"
"{\n"
"  \"policies\": {\n"
"    \"DisableAppUpdate\": true,\n"
"    \"DisableTelemetry\": true,\n"
"    \"DontCheckDefaultBrowser\": true,\n"
"    \"OverrideFirstRunPage\": \"\",\n"
"    \"Preferences\": {\n"
"      \"security.sandbox.content.level\": {\n"
"        \"Value\": 0,\n"
"        \"Status\": \"default\"\n"
"      },\n"
"      \"security.sandbox.gpu.level\": {\n"
"        \"Value\": 0,\n"
"        \"Status\": \"default\"\n"
"      },\n"
"      \"gfx.webrender.software\": {\n"
"        \"Value\": true,\n"
"        \"Status\": \"default\"\n"
"      },\n"
"      \"browser.tabs.warnOnClose\": {\n"
"        \"Value\": false,\n"
"        \"Status\": \"default\"\n"
"      }\n"
"    }\n"
"  }\n"
"}\n")

file(GLOB_RECURSE _ff_files RELATIVE "${_ff_core}" "${_ff_core}/*")
foreach(_ff_rel IN LISTS _ff_files)
    get_filename_component(_ff_subdir "${_ff_rel}" DIRECTORY)
    if(_ff_subdir STREQUAL "")
        set(_ff_dest "Program Files/Mozilla Firefox")
    else()
        set(_ff_dest "Program Files/Mozilla Firefox/${_ff_subdir}")
    endif()
    add_cd_file(FILE "${_ff_core}/${_ff_rel}" DESTINATION "${_ff_dest}" FOR all)
endforeach()

add_cd_file(FILE "${_ff_policies}" DESTINATION "Program Files/Mozilla Firefox/distribution" FOR all)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_ff_exe}")
message(STATUS "Mozilla Firefox ESR Win64 payload bundled from ${_ff_exe}")
