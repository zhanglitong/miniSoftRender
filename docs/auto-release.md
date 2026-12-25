# 自动发布与更新内容生成

每次 push 到 `main` 后，GitHub Actions 自动把本次提交内容转成软件更新说明、构建双平台 Release 并发布，无需人工编写更新日志或手动打包。

**全程零 Python 依赖**：所有辅助脚本均为 CMake 脚本模式（`.cmake`），只要编译机器有 CMake（≥ 3.20，编译本项目本身已必需）即可运行，Windows / Linux 共用同一套脚本。

## 触发与流程

- **触发**：`push` 到 `main`，或在 Actions 页面手动「Run workflow」。
- **版本与更新内容**：`scripts/release_notes.cmake` 读取「上一个 `v*` tag .. HEAD」的提交，按 Conventional Commits 分类为新增功能 / 问题修复 / 性能优化 / 代码重构 / 格式与风格 / 文档更新 / 其他变更；中文自由格式提交归入「其他变更」，`Merge` 与「1」「完善」等无说明提交自动忽略。
- **版本号**：从最近 tag 递增——含 `feat` 升 minor，仅 `fix`/`perf` 等升 patch，带 `!:` 升 major；CI 用 `gh release create` 自动打 tag。
- **构建**：Windows（`Visual Studio 17 2022` x64 Release）与 Linux（`ubuntu-24.04` + `cmake --preset linux-release`）并行，先构建 `tool.resource.cc` 再构建 `core` 与发布目标；产物统一输出到 `bin/WindowsReleasex64`、`bin/LinuxReleasex64`。
- **打包**：`scripts/package_release.cmake` 通过 CMake 内置 `cmake -E tar` 与 `file(SHA256)` 完成归档，把可执行文件/动态库放包根、`bin/data` 放 `data/`，排除 `*.pdb / *.ilk / *.exp / *.lib / *.bak / *.log`。
- **累积 HTML 更新日志**：`scripts/changelog_html.cmake` 每次发布把新版本条目**追加到最上面**，历史条目保留在下方；标题前的 `>>` 可点击收缩/展开，另有「展开全部 / 收起全部」按钮。累积源为 `docs/CHANGELOG.html`（由 CI 用 `[skip ci]` 回写 main），发布产物为 `CHANGELOG.html`。

## 发布产物

每个 Release 附带：

| 文件 | 说明 |
|---|---|
| `miniSoftRender-<version>-win64.zip` | Windows x64 完整运行包（解压即运行） |
| `miniSoftRender-<version>-linux64.tar.gz` | Linux x64 完整运行包 |
| `CHANGELOG.md` | 累积 Markdown 更新日志 |
| `CHANGELOG.html` | 累积可折叠 HTML 更新日志（追加式，新版本在最上面） |
| `manifest.json` | 客户端更新清单：版本号、时间、更新说明、HTML 日志地址、各平台包的 SHA256 / 大小 / 下载地址 |

### HTML 更新日志格式

单个版本的条目形如（点击 `>>` 收缩或展开）：

```
>> 0.2.0.0，2026-12-25
-新增功能：
  1. ...
  2. ...
-修复问题：
  1. ...
-移除功能
-优化功能
```

- **版本**：`0.2.0.0` 为展示用的四段版本号（`v0.2.0` 补齐 `.0`），git tag 仍是三段 semver；可用 `--version 1.1.0.0` 直接指定四段版本。
- **时间**：生成发布时的日期。
- **固定分组**：`-新增功能：`（feat）、`-修复问题：`（fix）、`-移除功能`（`remove:` / `removed:` / `revert:`）、`-优化功能`（perf + refactor）。无内容时显示「（无）」；另有内容的「-破坏性变更：」「-其他变更：」会追加在后面。
- **追加规则**：新条目以 `<details open>` 插到最上面，历史条目自动折叠；同版本重复运行会替换该版本条目而非重复追加（幂等）。
- `manifest.json` 的 `changelogUrl` 指向本次 Release 的 `CHANGELOG.html`，客户端可直接用 WebView 展示。

`manifest.json` 由 `scripts/build_manifest.cmake` 生成，示例：

```json
{
  "product": "miniSoftRender",
  "version": "v0.2.0",
  "releasedAt": "2026-12-25T03:57:11Z",
  "releaseNotes": "## v0.2.0 (2026-12-25)\n...",
  "changelogUrl": "https://github.com/zhanglitong/miniSoftRender/releases/download/v0.2.0/CHANGELOG.html",
  "assets": [
    {
      "name": "miniSoftRender-v0.2.0-win64.zip",
      "platform": "windows-x64",
      "size": 79272070,
      "sha256": "...",
      "url": "https://github.com/zhanglitong/miniSoftRender/releases/download/v0.2.0/miniSoftRender-v0.2.0-win64.zip"
    }
  ]
}
```

客户端只需请求固定地址 `https://github.com/zhanglitong/miniSoftRender/releases/latest/download/manifest.json` 即可比对版本、读取本次更新内容、校验并下载对应平台安装包。

## 常用调整

- **改发布目标集**：编辑 `.github/workflows/release.yml` 中 `build-windows` / `build-linux` 的 `--target` 列表。当前包含引擎核心、Vulkan 后端、主编辑器 `FESceneEditor`、`tool.viewer`、`FEPKUNPack`、`tool.convert` 等；`tool.animation.editor` 依赖 Qt6，未安装时 CMake 自动跳过。
- **只在打 tag 时发正式版**：把 `on.push.branches` 改为 `on.push.tags: ["v*"]`，日常 push 可另配 nightly 工作流。
- **让更新日志更规范**：提交信息采用 `feat(模块): 说明`、`fix(模块): 说明` 格式；破坏性变更写 `feat!: 说明`；移除功能写 `remove(模块): 说明`（也识别 `removed:` / `revert:`），会进入 HTML 日志的「-移除功能」分组。
- **加快 CI**：C++ 全量编译在 GitHub hosted runner 上偏慢，可挂自托管 runner，或在 workflow 中增加 `actions/cache` 缓存 `out/build/ci-release`。

## 本地一键脚本（无需 GitHub Actions / 无需 Python）

仓库根目录提供两个等价入口，只依赖 CMake ≥ 3.20、git 与构建工具链；只有加 `--publish` 时才需要 GitHub CLI（`gh`）：

| 平台 | 脚本 | 构建预设 | 产物 |
|---|---|---|---|
| Windows x64 | `build_release.bat` | VS 2022 x64 Release | `out/release/packages/miniSoftRender-<版本>-win64.zip` |
| Linux / WSL2 x64 | `build_release.sh` | `cmake --preset linux-release` | `out/release/packages/miniSoftRender-<版本>-linux64.tar.gz` |

常用命令：

```bat
:: Windows：直接编译 + 打包 + 生成 manifest
build_release.bat

:: Windows：只打包现有 bin\WindowsReleasex64（跳过编译）
build_release.bat --skip-build

:: Windows：本地打包并发布到 GitHub Releases
build_release.bat --publish
```

```bash
# Linux / WSL2
./build_release.sh
./build_release.sh --skip-build
./build_release.sh --publish
```

两个脚本共享同一套 `scripts/*.cmake`，都执行：从 git 提交生成版本号与 `RELEASE_NOTES.md` / `CHANGELOG.md` / `commits.txt` → 先构建 `tool.resource.cc` 再构建 Release 目标 → 打包 → 生成 `manifest.json` → 追加生成 `CHANGELOG.html` 并更新 `docs/CHANGELOG.html` → 可选 `gh release create/upload`（附件含 `CHANGELOG.html`）。输出统一在 `out/release/`；`--notes-only` 只做第一步，不会改动仓库内的 HTML 日志。

参数（两个脚本一致）：

| 参数 | 说明 |
|---|---|
| `--publish` | 创建或更新 GitHub Release（需 `gh auth login`） |
| `--skip-build` | 跳过编译，直接用现有 `bin/<平台>Releasex64` 打包 |
| `--notes-only` | 只生成版本号与更新日志 |
| `--version vX.Y.Z` | 覆盖自动推导的语义化版本 |
| `--from-tag TAG` | 从指定 tag 起统计提交，而非最近的 `v*` tag |
| `--repo owner/repo` | 覆盖 manifest 中的下载地址仓库 |
| `--jobs N` | 并行编译数，默认 `min(CPU 核数, 8)` |

**双平台合并发布**：先在一侧执行不带 `--publish` 的脚本生成对应平台包，再在另一侧执行 `--publish`。因为两侧都把包放进同一个 `out/release/packages/`，且版本号由同一段 git 提交推导，最终 `manifest.json` 与 GitHub Release 会同时包含 win64 与 linux64 两个包。例如：

```bash
# WSL2 内生成 linux64 包（不发布）
./build_release.sh
```
```bat
:: Windows 生成 win64 包并一次性发布双平台
build_release.bat --publish
```

## 单独调用 CMake 脚本（局部预演）

```bash
cmake -DREPO_ROOT=. -DNOTES_FILE=notes.md -DCHANGELOG_FILE=CHANGELOG.md -DVERSION_FILE=version.env -DCOMMITS_FILE=commits.txt -P scripts/release_notes.cmake
cmake -DVERSION=v0.2.0 -DDISPLAY_VERSION=0.2.0.0 -DDATE=2026-12-25 -DCOMMITS_FILE=commits.txt -DSOURCE_HTML=docs/CHANGELOG.html -DOUTPUT_HTML=out/release/CHANGELOG.html -P scripts/changelog_html.cmake
cmake -DBIN_DIR=bin/WindowsReleasex64 -DDATA_DIR=bin/data -DOUTPUT=demo-win64.zip -P scripts/package_release.cmake
cmake -DVERSION=v0.2.0 -DNOTES_FILE=notes.md -DPACKAGE_DIR=. -DOUTPUT=manifest.json -P scripts/build_manifest.cmake
```
