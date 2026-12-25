# 生成客户端可用的软件更新清单 manifest.json（仅依赖 CMake，无需 Python）
#
# 用法：
#   cmake -DVERSION=v0.2.0 -DNOTES_FILE=notes.md -DPACKAGE_DIR=packages \
#         -DOUTPUT=manifest.json -DREPO=owner/repo \
#         -P scripts/build_manifest.cmake

if(NOT DEFINED VERSION OR NOT DEFINED NOTES_FILE OR NOT DEFINED PACKAGE_DIR OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "Usage: cmake -DVERSION=... -DNOTES_FILE=... -DPACKAGE_DIR=... -DOUTPUT=... -P build_manifest.cmake")
endif()
if(NOT DEFINED REPO OR REPO STREQUAL "")
    set(REPO "zhanglitong/miniSoftRender")
endif()

get_filename_component(PACKAGE_DIR "${PACKAGE_DIR}" ABSOLUTE)
get_filename_component(OUTPUT "${OUTPUT}" ABSOLUTE)
get_filename_component(_out_dir "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${_out_dir}")

file(READ "${NOTES_FILE}" _notes)
string(REPLACE "\\" "\\\\" _notes "${_notes}")
string(REPLACE "\"" "\\\"" _notes "${_notes}")
string(REPLACE "\r" "" _notes "${_notes}")
string(REPLACE "\n" "\\n" _notes "${_notes}")
string(REPLACE "\t" "\\t" _notes "${_notes}")

string(TIMESTAMP _now "%Y-%m-%dT%H:%M:%SZ" UTC)
set(_prefix "miniSoftRender-${VERSION}-")
string(REPLACE "." "\\." _prefix_re "${_prefix}")

file(GLOB _pkgs "${PACKAGE_DIR}/*")
list(SORT _pkgs)
set(_assets "")
set(_asset_count 0)
foreach(_p IN LISTS _pkgs)
    if(IS_DIRECTORY "${_p}")
        continue()
    endif()
    get_filename_component(_name "${_p}" NAME)
    if(NOT _name MATCHES "^${_prefix_re}")
        continue()
    endif()
    set(_platform "unknown")
    set(_stem "${_name}")
    string(REGEX REPLACE "^${_prefix_re}" "" _stem "${_stem}")
    if(_name MATCHES "-win64\\.zip$")
        set(_platform "windows-x64")
        string(REGEX REPLACE "-win64\\.zip$" "" _stem "${_stem}")
    elseif(_name MATCHES "-linux64\\.tar\\.gz$")
        set(_platform "linux-x64")
        string(REGEX REPLACE "-linux64\\.tar\\.gz$" "" _stem "${_stem}")
    else()
        if(_stem MATCHES "\\.tar\\.gz$")
            string(REGEX REPLACE "\\.tar\\.gz$" "" _stem "${_stem}")
        else()
            get_filename_component(_stem "${_stem}" NAME_WE)
        endif()
    endif()

    file(SIZE "${_p}" _size)
    file(SHA256 "${_p}" _sha)
    set(_url "https://github.com/${REPO}/releases/download/${VERSION}/${_name}")

    if(_asset_count EQUAL 0)
        string(APPEND _assets "    {\n")
    else()
        string(APPEND _assets ",\n    {\n")
    endif()
    string(APPEND _assets
        "      \"name\": \"${_name}\",\n"
        "      \"platform\": \"${_platform}\",\n"
        "      \"size\": ${_size},\n"
        "      \"sha256\": \"${_sha}\",\n"
        "      \"url\": \"${_url}\"\n"
        "    }")
    math(EXPR _asset_count "${_asset_count} + 1")
endforeach()

if(_asset_count EQUAL 0)
    message(FATAL_ERROR "No packages found matching ${_prefix}")
endif()

string(CONCAT _json
"{\n"
"  \"product\": \"miniSoftRender\",\n"
"  \"version\": \"${VERSION}\",\n"
"  \"releasedAt\": \"${_now}\",\n"
"  \"releaseNotes\": \"${_notes}\",\n"
"  \"changelogUrl\": \"https://github.com/${REPO}/releases/download/${VERSION}/CHANGELOG.html\",\n"
"  \"assets\": [\n"
"${_assets}\n"
"  ]\n"
"}\n")
file(WRITE "${OUTPUT}" "${_json}")
message(STATUS "manifest -> ${OUTPUT} (${_asset_count} assets)")
