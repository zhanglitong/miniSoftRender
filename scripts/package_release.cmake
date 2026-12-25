# 把 CMake Release 产物打包为可分发的 zip / tar.gz（仅依赖 CMake，无需 Python）
#
# 包内布局（解压即用，可执行文件与 data/ 同级）：
#   <exe / dll / so ...>
#   data/...
#
# 用法：
#   cmake -DBIN_DIR=bin/WindowsReleasex64 -DDATA_DIR=bin/data \
#         -DOUTPUT=out/release/demo-win64.zip \
#         -P scripts/package_release.cmake

if(NOT DEFINED BIN_DIR OR NOT DEFINED DATA_DIR OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "Usage: cmake -DBIN_DIR=... -DDATA_DIR=... -DOUTPUT=... -P package_release.cmake")
endif()

get_filename_component(BIN_DIR "${BIN_DIR}" ABSOLUTE)
get_filename_component(DATA_DIR "${DATA_DIR}" ABSOLUTE)
get_filename_component(OUTPUT "${OUTPUT}" ABSOLUTE)
get_filename_component(_out_dir "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${_out_dir}")

set(_stage "${OUTPUT}.stage")
file(REMOVE_RECURSE "${_stage}")
file(MAKE_DIRECTORY "${_stage}")

set(_count 0)
foreach(_dir IN ITEMS "${BIN_DIR}" "${DATA_DIR}")
    if(_dir STREQUAL "${DATA_DIR}")
        set(_prefix "data")
    else()
        set(_prefix "")
    endif()
    file(GLOB_RECURSE _files "${_dir}/*")
    foreach(_f IN LISTS _files)
        if(IS_DIRECTORY "${_f}")
            continue()
        endif()
        get_filename_component(_name "${_f}" NAME)
        if(_name MATCHES "\\.(pdb|ilk|exp|lib|bak|log)$")
            continue()
        endif()
        file(RELATIVE_PATH _rel "${_dir}" "${_f}")
        get_filename_component(_reldir "${_rel}" DIRECTORY)
        if(_prefix STREQUAL "")
            set(_dest "${_stage}/${_reldir}")
        else()
            set(_dest "${_stage}/${_prefix}/${_reldir}")
        endif()
        file(COPY "${_f}" DESTINATION "${_dest}")
        math(EXPR _count "${_count} + 1")
    endforeach()
endforeach()

if(_count EQUAL 0)
    file(REMOVE_RECURSE "${_stage}")
    message(FATAL_ERROR "No files to package")
endif()

if(OUTPUT MATCHES "\\.zip$")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E tar cf "${OUTPUT}" --format=zip .
        WORKING_DIRECTORY "${_stage}"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err
    )
else()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E tar czf "${OUTPUT}" .
        WORKING_DIRECTORY "${_stage}"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err
    )
endif()
file(REMOVE_RECURSE "${_stage}")

if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "Archive failed: ${_err}")
endif()
file(SIZE "${OUTPUT}" _size)
message(STATUS "packed ${_count} files -> ${OUTPUT} (${_size} bytes)")
