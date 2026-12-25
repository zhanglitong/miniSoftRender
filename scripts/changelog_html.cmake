# 生成/追加可折叠的 HTML 更新日志（仅依赖 CMake，无需 Python）
#
# 每次发布把新版本条目插到最上面，历史条目保留在下方；
# 每个条目的 ">>" 可点击收缩/展开；同版本重复运行会替换而非重复追加。
#
# 用法：
#   cmake -DVERSION=v0.2.0 -DDISPLAY_VERSION=0.2.0.0 -DDATE=2026-12-25 \
#         -DCOMMITS_FILE=out/release/commits.txt \
#         -DSOURCE_HTML=docs/CHANGELOG.html \
#         -DOUTPUT_HTML=out/release/CHANGELOG.html \
#         -P scripts/changelog_html.cmake

cmake_policy(SET CMP0057 NEW)
cmake_policy(SET CMP0012 NEW)
if(POLICY CMP0130)
    cmake_policy(SET CMP0130 NEW)
endif()

if(NOT DEFINED VERSION OR NOT DEFINED COMMITS_FILE)
    message(FATAL_ERROR "Usage: cmake -DVERSION=... -DCOMMITS_FILE=... [-D...] -P changelog_html.cmake")
endif()
if(NOT DEFINED DISPLAY_VERSION OR DISPLAY_VERSION STREQUAL "")
    string(REGEX REPLACE "^v" "" DISPLAY_VERSION "${VERSION}")
endif()
if(NOT DEFINED DATE OR DATE STREQUAL "")
    string(TIMESTAMP DATE "%Y-%m-%d")
endif()
if(NOT DEFINED SOURCE_HTML OR SOURCE_HTML STREQUAL "")
    set(SOURCE_HTML "docs/CHANGELOG.html")
endif()
if(NOT DEFINED OUTPUT_HTML OR OUTPUT_HTML STREQUAL "")
    set(OUTPUT_HTML "out/release/CHANGELOG.html")
endif()
if(NOT DEFINED TITLE OR TITLE STREQUAL "")
    set(TITLE "miniSoftRender 更新日志")
endif()

get_filename_component(COMMITS_FILE "${COMMITS_FILE}" ABSOLUTE)
get_filename_component(SOURCE_HTML "${SOURCE_HTML}" ABSOLUTE)
get_filename_component(OUTPUT_HTML "${OUTPUT_HTML}" ABSOLUTE)

# 分组：主键 -> 标题；映射在下面 foreach 里完成
# 主分组始终显示（即使为空），附加分组仅在有内容时出现，贴合示例格式
set(_main_keys "new;bug;removed;opt")
set(_extra_keys "breaking;other")
set(_all_keys "${_main_keys};${_extra_keys}")
set(TITLE_new "-新增功能：")
set(TITLE_bug "-修复问题：")
set(TITLE_removed "-移除功能")
set(TITLE_opt "-优化功能")
set(TITLE_breaking "-破坏性变更：")
set(TITLE_other "-其他变更：")
foreach(_k IN LISTS _all_keys)
    set(ITEMS_${_k} "")
endforeach()

# ---------- 1. 读取结构化提交明细 ----------
file(READ "${COMMITS_FILE}" _raw)
string(REPLACE "\r\n" "\n" _raw "${_raw}")
string(REPLACE ";" "<SEMI>" _raw "${_raw}")
string(REPLACE "\n" ";" _lines "${_raw}")
foreach(_line IN LISTS _lines)
    string(REPLACE "<SEMI>" ";" _line "${_line}")
    if(NOT _line MATCHES "^([^|]+)\\|([^|]*)\\|(.*)\\|([^|]+)$")
        continue()
    endif()
    set(_type "${CMAKE_MATCH_1}")
    set(_scope "${CMAKE_MATCH_2}")
    set(_text "${CMAKE_MATCH_3}")
    set(_sha "${CMAKE_MATCH_4}")
    string(STRIP "${_text}" _text)

    # HTML 转义（&#124; 是 release_notes.cmake 插入的管道占位符）
    string(REPLACE "&#124;" "<PIPE>" _text "${_text}")
    string(REPLACE "&" "&amp;" _text "${_text}")
    string(REPLACE "<" "&lt;" _text "${_text}")
    string(REPLACE ">" "&gt;" _text "${_text}")
    string(REPLACE "\"" "&quot;" _text "${_text}")
    string(REPLACE "<PIPE>" "|" _text "${_text}")
    # release_notes.cmake 用 **scope** 标注模块，转成 HTML 加粗
    string(REGEX REPLACE "\\*\\*([^*]+)\\*\\*" "<strong>\\1</strong>" _text "${_text}")

    set(_key "other")
    if(_type STREQUAL "feat")
        set(_key "new")
    elseif(_type STREQUAL "fix")
        set(_key "bug")
    elseif(_type STREQUAL "remove")
        set(_key "removed")
    elseif(_type MATCHES "^(perf|refactor)$")
        set(_key "opt")
    elseif(_type STREQUAL "breaking")
        set(_key "breaking")
    endif()
    if(NOT _scope STREQUAL "")
        string(APPEND ITEMS_${_key} "        <li>${_text} <span class=\"sha\">${_sha}</span></li>\n")
    else()
        string(APPEND ITEMS_${_key} "        <li>${_text} <span class=\"sha\">${_sha}</span></li>\n")
    endif()
endforeach()

# ---------- 2. 组装本次发布的条目 ----------
set(_body "")
foreach(_k IN LISTS _all_keys)
    set(_is_main FALSE)
    if(_k IN_LIST _main_keys)
        set(_is_main TRUE)
    endif()
    if("${ITEMS_${_k}}" STREQUAL "" AND NOT _is_main)
        continue()
    endif()
    string(APPEND _body "      <h3>${TITLE_${_k}}</h3>\n")
    if("${ITEMS_${_k}}" STREQUAL "")
        string(APPEND _body "      <p class=\"empty\">（无）</p>\n")
    else()
        string(APPEND _body "      <ol>\n${ITEMS_${_k}}      </ol>\n")
    endif()
endforeach()

string(CONCAT _entry
"  <details class=\"entry\" data-version=\"${VERSION}\" open>\n"
"    <summary title=\"点击收缩 / 展开\"><span class=\"toggle\">&gt;&gt;</span> ${DISPLAY_VERSION}，${DATE}</summary>\n"
"    <div class=\"entry-body\">\n"
"${_body}"
"    </div>\n"
"  </details>\n")

# ---------- 3. 读取历史条目并移除同版本旧块（幂等） ----------
set(_kept "")
if(EXISTS "${SOURCE_HTML}")
    file(READ "${SOURCE_HTML}" _src)
    string(FIND "${_src}" "<!-- BEGIN ENTRIES -->" _b)
    string(FIND "${_src}" "<!-- END ENTRIES -->" _e)
    if(NOT _b EQUAL -1 AND NOT _e EQUAL -1 AND _e GREATER _b)
        math(EXPR _bs "${_b} + 22")
        math(EXPR _olen "${_e} - ${_bs}")
        string(SUBSTRING "${_src}" "${_bs}" "${_olen}" _old)
        # 逐个 <details> 块解析，跳过与本次版本相同的块
        set(_rest "${_old}")
        while(TRUE)
            string(FIND "${_rest}" "<details" _p)
            if(_p EQUAL -1)
                break()
            endif()
            string(FIND "${_rest}" "</details>" _q)
            if(_q EQUAL -1)
                break()
            endif()
            math(EXPR _end "${_q} + 10")
            math(EXPR _blen "${_end} - ${_p}")
            string(SUBSTRING "${_rest}" "${_p}" "${_blen}" _block)
            string(FIND "${_block}" "data-version=\"${VERSION}\"" _same)
            if(_same EQUAL -1)
                # 历史条目默认收缩
                string(REPLACE " open>" ">" _block "${_block}")
                string(APPEND _kept "${_block}\n")
            endif()
            string(SUBSTRING "${_rest}" "${_end}" -1 _rest)
        endwhile()
    endif()
endif()

# ---------- 4. 输出完整 HTML（新版本在最上面） ----------
string(TIMESTAMP _now "%Y-%m-%d %H:%M:%S")
string(CONCAT _head
"<!DOCTYPE html>\n"
"<html lang=\"zh-CN\">\n"
"<head>\n"
"<meta charset=\"UTF-8\">\n"
"<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
"<title>${TITLE}</title>\n"
"<style>\n"
":root { color-scheme: light dark; }\n"
"body { margin:0; padding:32px 16px; font-family:'Microsoft YaHei','PingFang SC',system-ui,sans-serif; line-height:1.7; background:#f7f8fa; color:#24292f; }\n"
".wrap { max-width:880px; margin:0 auto; }\n"
"h1 { font-size:26px; margin:0 0 6px; }\n"
".meta { color:#6e7781; font-size:13px; margin:0 0 18px; }\n"
".toolbar { margin-bottom:16px; }\n"
".toolbar button { cursor:pointer; border:1px solid #d0d7de; background:#fff; color:#24292f; padding:6px 14px; border-radius:6px; font-size:13px; }\n"
".toolbar button:hover { background:#f3f4f6; }\n"
"details.entry { border:1px solid #d0d7de; border-radius:8px; background:#fff; margin-bottom:12px; overflow:hidden; }\n"
"details.entry > summary { cursor:pointer; list-style:none; padding:12px 16px; font-size:16px; font-weight:600; user-select:none; }\n"
"details.entry > summary::-webkit-details-marker { display:none; }\n"
"details.entry > summary:hover { background:#f6f8fa; }\n"
".toggle { display:inline-block; color:#0969da; margin-right:8px; transition:transform .15s; }\n"
"details.entry[open] > summary .toggle { transform:rotate(90deg); }\n"
".entry-body { padding:4px 24px 20px; border-top:1px solid #eaeef2; }\n"
".entry-body h3 { font-size:14px; margin:16px 0 6px; color:#0969da; }\n"
".entry-body ol { margin:0 0 4px; padding-left:24px; }\n"
".entry-body li { margin:3px 0; font-size:14px; }\n"
".sha { color:#8c959f; font-size:11px; font-family:consolas,monospace; margin-left:6px; }\n"
".empty { color:#8c959f; font-size:13px; margin:4px 0; }\n"
"@media (prefers-color-scheme: dark) {\n"
"  body { background:#0d1117; color:#e6edf3; }\n"
"  details.entry, .toolbar button { background:#161b22; color:#e6edf3; border-color:#30363d; }\n"
"  details.entry > summary:hover, .toolbar button:hover { background:#21262d; }\n"
"  .entry-body { border-color:#30363d; }\n"
"}\n"
"</style>\n"
"</head>\n"
"<body>\n"
"<div class=\"wrap\">\n"
"  <h1>${TITLE}</h1>\n"
"  <p class=\"meta\">最新版本 ${DISPLAY_VERSION} · 生成时间 ${_now} · 点击标题前的 &gt;&gt; 收缩或展开</p>\n"
"  <div class=\"toolbar\"><button id=\"toggleAll\" type=\"button\">展开全部 / 收起全部</button></div>\n"
"  <div id=\"changelog\">\n"
"<!-- BEGIN ENTRIES -->\n")

string(CONCAT _tail
"<!-- END ENTRIES -->\n"
"  </div>\n"
"</div>\n"
"<script>\n"
"document.getElementById('toggleAll').addEventListener('click', function () {\n"
"  var list = document.querySelectorAll('#changelog details.entry');\n"
"  var expand = Array.prototype.some.call(list, function (d) { return !d.open; });\n"
"  Array.prototype.forEach.call(list, function (d) { d.open = expand; });\n"
"});\n"
"</script>\n"
"</body>\n"
"</html>\n")

set(_html "${_head}${_entry}${_kept}${_tail}")

get_filename_component(_out_dir "${OUTPUT_HTML}" DIRECTORY)
if(NOT _out_dir STREQUAL "")
    file(MAKE_DIRECTORY "${_out_dir}")
endif()
file(WRITE "${OUTPUT_HTML}" "${_html}")
get_filename_component(_src_dir "${SOURCE_HTML}" DIRECTORY)
if(NOT _src_dir STREQUAL "")
    file(MAKE_DIRECTORY "${_src_dir}")
endif()
file(WRITE "${SOURCE_HTML}" "${_html}")

message(STATUS "changelog html -> ${OUTPUT_HTML} (version ${DISPLAY_VERSION}, history entries kept)")
