# 从 git 提交自动生成语义化版本号与更新日志（仅依赖 CMake，无需 Python）
#
# 用法：
#   cmake -DREPO_ROOT=. -DNOTES_FILE=notes.md -DCHANGELOG_FILE=CHANGELOG.md \
#         -DVERSION_FILE=version.env [-DFROM_TAG=v0.1.0] [-DVERSION=v0.2.0] \
#         -P scripts/release_notes.cmake

cmake_policy(SET CMP0007 NEW)

if(NOT DEFINED REPO_ROOT)
    set(REPO_ROOT ".")
endif()
get_filename_component(REPO_ROOT "${REPO_ROOT}" ABSOLUTE)

# 取上一个 v* tag
if(NOT DEFINED FROM_TAG OR FROM_TAG STREQUAL "")
    execute_process(
        COMMAND git -C "${REPO_ROOT}" -c i18n.logOutputEncoding=UTF-8
                describe --tags --abbrev=0 --match "v[0-9]*"
        OUTPUT_VARIABLE PREV_TAG OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET RESULT_VARIABLE _tag_rc
    )
    if(NOT _tag_rc EQUAL 0)
        set(PREV_TAG "")
    endif()
else()
    set(PREV_TAG "${FROM_TAG}")
endif()

if(PREV_TAG STREQUAL "")
    set(_rev_range "HEAD")
else()
    set(_rev_range "${PREV_TAG}..HEAD")
endif()

execute_process(
    COMMAND git -C "${REPO_ROOT}" -c i18n.logOutputEncoding=UTF-8
            log --format=%h|%ad|%s --date=short "${_rev_range}"
    OUTPUT_VARIABLE _raw OUTPUT_STRIP_TRAILING_WHITESPACE
    ENCODING UTF-8
    RESULT_VARIABLE _log_rc
)
if(NOT _log_rc EQUAL 0)
    message(FATAL_ERROR "git log failed for ${_rev_range}")
endif()

# 提交正文可能含分号，先转义再按行切分
string(REPLACE "\r\n" "\n" _raw "${_raw}")
string(REPLACE ";" "<SEMI>" _raw "${_raw}")
string(REPLACE "\n" ";" _lines "${_raw}")

set(_noise_list
    "1" "add" "commit" "完善" "完善。" "测试"
    "add file" "add new file" "格式" "format" "重命名" "rename"
)

set(_count 0)
set(_ignored 0)
set(_has_feat FALSE)
set(_has_breaking FALSE)
foreach(_types IN ITEMS feat fix remove perf refactor style docs test build ci chore other)
    set(GROUP_${_types} "")
endforeach()
set(GROUP_breaking "")
# 结构化提交明细，供 changelog_html.cmake 生成可折叠 HTML 日志
set(_commit_lines "")

foreach(_line IN LISTS _lines)
    if(_line STREQUAL "")
        continue()
    endif()
    string(REPLACE "<SEMI>" ";" _line "${_line}")
    if(NOT _line MATCHES "^([^|]+)\\|([^|]+)\\|(.*)$")
        continue()
    endif()
    set(_short_sha "${CMAKE_MATCH_1}")
    set(_subject "${CMAKE_MATCH_3}")
    string(STRIP "${_subject}" _subject)

    set(_type "other")
    set(_clean "${_subject}")
    set(_scope "")
    set(_breaking FALSE)
    string(REGEX MATCH "^([a-zA-Z]+)(\\(([^)]+)\\))?(!)?: *(.*)$" _cm "${_subject}")
    if(_cm)
        string(TOLOWER "${CMAKE_MATCH_1}" _type)
        set(_clean "${CMAKE_MATCH_5}")
        set(_scope "${CMAKE_MATCH_3}")
        if(NOT _scope STREQUAL "")
            set(_clean "**${_scope}**: ${_clean}")
        endif()
        if(NOT "${CMAKE_MATCH_4}" STREQUAL "")
            set(_breaking TRUE)
        endif()
    else()
        set(_is_noise FALSE)
        list(FIND _noise_list "${_subject}" _noise_idx)
        if(NOT _noise_idx EQUAL -1)
            set(_is_noise TRUE)
        elseif(_subject MATCHES "^[Mm]erge ")
            set(_is_noise TRUE)
        elseif(_subject MATCHES "^[0-9 .,;:!?/_()+<>.-]+$")
            set(_is_noise TRUE)
        endif()
        if(_is_noise)
            math(EXPR _ignored "${_ignored} + 1")
            continue()
        endif()
    endif()

    # remove / removed / revert 归入「移除功能」，便于 HTML 日志固定分组
    if(_type MATCHES "^(removed|revert)$")
        set(_type "remove")
    endif()
    if(NOT _type MATCHES "^(feat|fix|remove|perf|refactor|style|docs|test|build|ci|chore|other)$")
        set(_type "other")
    endif()
    if(_type STREQUAL "feat")
        set(_has_feat TRUE)
    endif()
    if(_breaking)
        set(_has_breaking TRUE)
        string(APPEND GROUP_breaking "- ${_clean} (`${_short_sha}`)\n")
    endif()
    string(APPEND GROUP_${_type} "- ${_clean} (`${_short_sha}`)\n")
    # type|scope|clean|sha，交给 HTML 日志脚本；转义分隔符避免解析歧义
    set(_html_clean "${_clean}")
    string(REPLACE "|" "&#124;" _html_clean "${_html_clean}")
    string(REPLACE "\n" " " _html_clean "${_html_clean}")
    string(REPLACE ";" "<SEMI>" _html_clean "${_html_clean}")
    string(APPEND _commit_lines "${_type}|${_scope}|${_html_clean}|${_short_sha}\n")
    if(_breaking)
        string(APPEND _commit_lines "breaking||${_html_clean}|${_short_sha}\n")
    endif()
    math(EXPR _count "${_count} + 1")
endforeach()

if(_count EQUAL 0)
    message(FATAL_ERROR "No effective commits found for ${_rev_range}")
endif()

# 计算下一个语义化版本
if(DEFINED VERSION AND NOT VERSION STREQUAL "")
    set(NEXT_VERSION "${VERSION}")
else()
    set(_major 0)
    set(_minor 1)
    set(_patch 0)
    string(REGEX MATCH "^v?([0-9]+)\\.([0-9]+)\\.([0-9]+)" _vm "${PREV_TAG}")
    if(_vm)
        set(_major "${CMAKE_MATCH_1}")
        set(_minor "${CMAKE_MATCH_2}")
        set(_patch "${CMAKE_MATCH_3}")
    endif()
    if(_has_breaking)
        math(EXPR _major "${_major} + 1")
        set(_minor 0)
        set(_patch 0)
    elseif(_has_feat)
        math(EXPR _minor "${_minor} + 1")
        set(_patch 0)
    else()
        math(EXPR _patch "${_patch} + 1")
    endif()
    set(NEXT_VERSION "v${_major}.${_minor}.${_patch}")
endif()

# 展示用四段版本号（如 v0.2.0 -> 0.2.0.0）；git tag 仍保持三段 semver
if(NEXT_VERSION MATCHES "^v?([0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+)$")
    set(DISPLAY_VERSION "${CMAKE_MATCH_1}")
elseif(NEXT_VERSION MATCHES "^v?([0-9]+\\.[0-9]+\\.[0-9]+)$")
    set(DISPLAY_VERSION "${CMAKE_MATCH_1}.0")
else()
    string(REGEX REPLACE "^v" "" DISPLAY_VERSION "${NEXT_VERSION}")
endif()

string(TIMESTAMP _today "%Y-%m-%d")
set(_notes "## ${NEXT_VERSION} (${_today})\n\n")
if(PREV_TAG STREQUAL "")
    set(_notes "${_notes}首个自动发布版本，共 ${_count} 项有效变更")
else()
    set(_notes "${_notes}自 `${PREV_TAG}` 以来共 ${_count} 项有效变更")
endif()
if(_ignored GREATER 0)
    set(_notes "${_notes}（已忽略 ${_ignored} 条无说明提交）")
endif()
set(_notes "${_notes}：\n\n")

foreach(_item IN ITEMS
        "breaking:破坏性变更"
        "feat:新增功能"
        "fix:问题修复"
        "remove:移除功能"
        "perf:性能优化"
        "refactor:代码重构"
        "style:格式与风格"
        "docs:文档更新"
        "test:测试"
        "build:构建与依赖"
        "ci:持续集成"
        "chore:其他维护"
        "other:其他变更")
    string(REPLACE ":" ";" _pair "${_item}")
    list(GET _pair 0 _key)
    list(GET _pair 1 _title)
    if(NOT "${GROUP_${_key}}" STREQUAL "")
        set(_notes "${_notes}### ${_title}\n${GROUP_${_key}}\n")
    endif()
endforeach()
string(STRIP "${_notes}" _notes)
set(_notes "${_notes}\n")

if(DEFINED NOTES_FILE AND NOT NOTES_FILE STREQUAL "")
    get_filename_component(_notes_dir "${NOTES_FILE}" DIRECTORY)
    if(NOT _notes_dir STREQUAL "")
        file(MAKE_DIRECTORY "${_notes_dir}")
    endif()
    file(WRITE "${NOTES_FILE}" "${_notes}")
endif()

if(DEFINED CHANGELOG_FILE AND NOT CHANGELOG_FILE STREQUAL "")
    get_filename_component(_cl_dir "${CHANGELOG_FILE}" DIRECTORY)
    if(NOT _cl_dir STREQUAL "")
        file(MAKE_DIRECTORY "${_cl_dir}")
    endif()
    set(_new_changelog "${_notes}")
    if(EXISTS "${CHANGELOG_FILE}")
        file(READ "${CHANGELOG_FILE}" _old_changelog)
        string(FIND "${_old_changelog}" "\n## " _pos)
        if(_pos EQUAL -1)
            string(FIND "${_old_changelog}" "## " _pos)
        endif()
        if(_pos EQUAL -1)
            set(_new_changelog "${_old_changelog}\n\n${_notes}")
        else()
            string(SUBSTRING "${_old_changelog}" 0 ${_pos} _head)
            string(SUBSTRING "${_old_changelog}" ${_pos} -1 _tail)
            set(_new_changelog "${_head}${_notes}\n${_tail}")
        endif()
    else()
        set(_new_changelog "# 更新日志\n\n${_notes}")
    endif()
    file(WRITE "${CHANGELOG_FILE}" "${_new_changelog}")
endif()

if(DEFINED VERSION_FILE AND NOT VERSION_FILE STREQUAL "")
    get_filename_component(_vf_dir "${VERSION_FILE}" DIRECTORY)
    if(NOT _vf_dir STREQUAL "")
        file(MAKE_DIRECTORY "${_vf_dir}")
    endif()
    file(WRITE "${VERSION_FILE}"
        "version=${NEXT_VERSION}\ndisplay_version=${DISPLAY_VERSION}\ndate=${_today}\nprev_tag=${PREV_TAG}\ncommit_count=${_count}\nignored_commits=${_ignored}\n")
endif()

if(DEFINED COMMITS_FILE AND NOT COMMITS_FILE STREQUAL "")
    get_filename_component(_cf_dir "${COMMITS_FILE}" DIRECTORY)
    if(NOT _cf_dir STREQUAL "")
        file(MAKE_DIRECTORY "${_cf_dir}")
    endif()
    file(WRITE "${COMMITS_FILE}" "${_commit_lines}")
endif()

message(STATUS "version=${NEXT_VERSION} display=${DISPLAY_VERSION} prev_tag=${PREV_TAG} commits=${_count} ignored=${_ignored}")
