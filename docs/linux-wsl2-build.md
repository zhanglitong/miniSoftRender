# Linux / WSL2 构建与调试指南

## 1. 环境准备（Ubuntu 24.04 / WSL2）

```bash
sudo apt update
sudo apt install -y build-essential cmake ninja-build gdb gdbserver git pkg-config \
    rsync zip libvulkan-dev glslc libshaderc-dev libssl-dev libxcb1-dev \
    mesa-vulkan-drivers vulkan-tools
```

| 依赖 | 用途 |
|---|---|
| `libvulkan-dev` | Vulkan 头与 `libvulkan.so` |
| `glslc` / `libshaderc-dev` | 着色器离线编译（`.spv`）以及 `core` 的 `FEShaderHelper` 运行时编译 |
| `libssl-dev` | `licensecc` 在 Linux 下的 OpenSSL 验签 |
| `libxcb1-dev` | 仅 `-DFE_VULKAN_PLATFORM=XCB` 时需要 |
| `mesa-vulkan-drivers` | WSL2 无直通 GPU 时提供 lavapipe 软件 Vulkan 实现 |
| `rsync` / `zip` / `gdbserver` | Visual Studio 远程 IntelliSense 头文件同步与 GDB 调试 |

确认 Vulkan 可用：

```bash
vulkaninfo --summary | head -30
```

## 2. 配置与构建

在 WSL2 内进入项目目录（推荐在 WSL 文件系统中打开 VSCode Remote-WSL，源码挂载于 `/mnt/e/miniSoftRender`）：

```bash
cd /mnt/e/miniSoftRender
cmake --preset linux-debug          # 等价于 -G Ninja -DCMAKE_BUILD_TYPE=Debug -DFE_ENABLE_WEBGPU=OFF ...
cmake --build --preset linux-debug -j 8
ctest --test-dir out/build/linux-debug --output-on-failure
```

Release 构建：`cmake --preset linux-release && cmake --build --preset linux-release -j 8`

需要 XCB surface 时：`cmake --preset linux-xcb-debug`（需 X11/Wayland 转发与 `libxcb1-dev`）。

### 平台开关

| CMake 选项 | Windows 默认 | Linux 默认 | 说明 |
|---|---|---|---|
| `FE_ENABLE_WEBGPU` | ON | OFF | Linux 无 `wgpu_native.lib`；关闭时提供 `rs.webgpu` INTERFACE + `loadPlugin_rs_webgpu()` 空桩，兼容现有链接与 `USING_PLUGIN` 声明 |
| `FE_BUILD_WINDOWS_TOOLS` | ON | OFF | 跳过依赖 WinHTTP / WebView2 的 `license.client`、`license.launcher`、`FEPKUNPack` |
| `FE_VULKAN_PLATFORM` | — | `HEADLESS` | Linux WSI 后端，可选 `XCB` |

### 输出目录

- Windows：保持 `bin/<Platform><Config><Arch>`（如 `bin\WindowsDebugx64`、`bin\WindowsReleasex64`）/ `lib/<Platform><Config><Arch>` 原布局。
- Linux：可执行文件、`.so` 与 `.a` 统一输出到源码树 `bin/<Platform><Config><Arch>`，即 `bin\LinuxDebugx64`（`linux-debug`、`linux-xcb-debug`）、`bin\LinuxReleasex64`（`linux-release`），命名规则与 Windows 一致；可执行文件与 `libcore.so` 同目录，CMake 自动写入 `$ORIGIN` RPATH，无需手动设置 `LD_LIBRARY_PATH`。`out/build/<preset>/` 仅存放 CMake 缓存与中间目标文件；`.fers` / shader `.spv` 仍写入 `bin/data`，与 Windows 共用资源目录。

## 3. 在 Visual Studio 中直接编译调试 WSL2（推荐）

项目以 `CMakePresets.json` 作为唯一 CMake 配置文件，并辅以 `.vs/launch.vs.json`，可在 Windows 的 Visual Studio 中编辑代码、直接通过 WSL2 编译并用 GDB 调试，无需 SSH 或切换到 VSCode。

> **关键点**：微软官方对 WSL2 的原生支持**仅适用于 `CMakePresets.json` 模式**；当 `CMakePresets.json` 与 `CMakeSettings.json` 同时存在时，VS 总是读取 `CMakePresets.json`（与「工具 → 选项」开关无关）。因此本项目不提供 `CMakeSettings.json`。

### 3.1 安装与配置

1. Visual Studio Installer → **修改** → 勾选 **「使用 C++ 的 Linux 开发」** 工作负载（包含「适用于 CMake 和 Linux 的 Visual C++ 工具」`Component.Linux.CMake`，VS 依靠它识别 WSL 发行版）。
2. WSL2 内执行第 1 节的安装命令（务必包含 `rsync`、`zip`、`gdbserver`）。
3. 用 Visual Studio **打开文件夹** `E:\miniSoftRender`。
4. **工具 → 选项 → CMake → 常规**：启用 **「使用 CMake 预设进行配置、生成和测试」**（旧版为「如果可用则使用 CMakePresets.json，否则使用 CMakeSettings.json」）。
5. **文件 → 关闭文件夹**，然后重新打开同一文件夹（切换 presets 集成必须重开才生效）。
6. 工具栏出现三个下拉框：
   - 左侧 **目标系统**：选择 **WSL2: Ubuntu-24.04**（VS 通过 `wsl -l -v` 枚举；若此处为空，说明第 1 步组件未装或 WSL 未初始化）。
   - 中间 **配置预设**：选择 **Linux/WSL2 Debug**（`linux-debug`）、**Linux/WSL2 Release** 或 **Linux/WSL2 Debug (XCB surface)**；预设通过 vendor map `hostOS` 按目标系统自动过滤，Windows 目标系统下不会显示 Linux 预设。
   - 右侧 **生成预设**：选择同名预设（如 `linux-debug`）。
7. 在「启动项」下拉框选择目标（如 `tool.convert`、`test.headless`、`tool.resource.cc`），按 **F5** 直接编译并进入 GDB 调试，可在 Windows 侧源码中打断点。

`linux-base` 预设中的远程设置 vendor map 指定了：

```json
"microsoft.com/VisualStudioRemoteSettings/CMake/1.0": {
    "sourceDir": "/mnt/e/miniSoftRender",
    "copySources": false
}
```

即 VS 直接在 WSL2 中就地使用 `/mnt/e/miniSoftRender`，不将源码 rsync 到 `~/.vs/...`，因此与命令行 `cmake --preset linux-debug` 共用同一构建目录 `out/build/linux-debug`，避免复制 40 万行源码与 `build/`、`bin/` 目录。如果把源码迁移到 WSL2 ext4 分区，同步修改 `sourceDir` 与 `.vs/launch.vs.json` 的 `cwd` 即可。

### 3.2 工作目录与运行参数

引擎运行时依赖 `bin/data`（着色器、内置资源），因此调试时工作目录应为源码树 `bin/`。`.vs/launch.vs.json` 已为 `tool.convert` 配置：

- `cwd`: `/mnt/e/miniSoftRender/bin`（与 `sourceDir` 一致）
- `VK_ICD_FILENAMES`: 指向 lavapipe 软件渲染器（WSL2 无 GPU 时避免 Vulkan 初始化失败；有 GPU 直通时可删掉该环境变量）

为其他目标添加调试配置：在「CMake 目标视图」中右键目标 → **添加调试配置**，或在 `.vs/launch.vs.json` 中复制一条并修改 `projectTarget` / `cwd` / `args`。若 `projectTarget` 名称与「启动项」下拉列表不一致，VS 会提示找不到目标，以列表中的名称为准。

### 3.3 常见问题

- **目标系统下拉框看不到 WSL2 / Ubuntu**：VS Installer 补装「使用 C++ 的 Linux 开发」工作负载；在 WSL2 内执行一次 `wsl --shutdown` 后重启 WSL 与 VS，再确认 `wsl -l -v` 正常输出。
- **配置预设下拉框看不到 Linux/WSL2 Debug**：确认左侧「目标系统」已选 `WSL2: Ubuntu-24.04`（不是「本地计算机」）；若 `CMakePresets.json` 有 JSON 语法错误，VS 会回退为默认预设，可在 WSL2 内运行 `cmake --list-presets` 校验。
- **IntelliSense 找不到 Linux 头文件**：确认 WSL2 已安装 `rsync`、`zip`，执行「项目 → 重新扫描 IntelliSense」。
- **CMake 缓存未刷新**：「项目 → 配置缓存」，或删除 `out/build/linux-debug` 后重新配置。

## 4. 备用：VSCode / 命令行调试

### VSCode（Remote-WSL）

`.vscode/launch.json` 已提供以下配置：

- `WSL2: Debug active CMake target (GDB)`：配合 CMake Tools 选中的目标启动 GDB。
- `WSL2: Debug tool.convert (GDB)`：直接调试指定工具。

`.vscode/tasks.json` 提供 `WSL2: CMake Configure (Debug)` / `WSL2: Build` / `WSL2: CTest`。

### 命令行 GDB

```bash
cd /mnt/e/miniSoftRender
gdb --args bin/LinuxDebugx64/test.headless
(gdb) set pagination off
(gdb) run
```

`compile_commands.json` 已由 preset 开启，可供 clangd / VSCode IntelliSense 使用。

## 5. 已知限制

- WebGPU 后端（`rs.webgpu` 实现）与依赖 WebView2 / WinHTTP 的授权工具仅支持 Windows；Linux 下自动跳过。
- `FEAppHelper` 在 Linux 下暂无窗口 App 实现（返回 `nullptr`），因此依赖窗口主循环的 `sample/*` 与 GUI 类 `test/*` 可编译但无法交互运行；`core`、`rs.vulkan`、headless 测试与离线工具（如 `tool.convert`、`tool.las2pco`、`tool.resource.cc`）可完整编译、运行与调试。
- `tool.animation.editor` 依赖 Qt6，未安装 Qt6 时自动跳过（与 Windows 行为一致）。
- `ctest` 中的 `tool.resource.cc.test` 因仓库缺少 `source/tools/tool.resource.cc/test/run_tests.cmake` 而失败，属已有问题，与平台无关。
- WSL2 默认无 GPU；可使用 `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json` 强制 lavapipe 软件渲染器进行无头调试。
- 直接从 `/mnt/e` 编译受 9p 跨文件系统 I/O 影响，configure 约需 1–2 分钟；如需高频迭代，可把源码复制到 WSL2 ext4 目录（如 `~/miniSoftRender`）后再用 VS 打开 `\\wsl$\Ubuntu-24.04\home\<user>\miniSoftRender`。

## 6. 为 Linux/GCC 做的源码兼容修复

以下改动均为标准 C++17 合规性修正，Windows/MSVC 行为不变：

| 文件 | 修复内容 |
|---|---|
| `source/inc/FEPlatform.h` | 补齐 `sscanf_s`、`fopen_s`、`strncpy_s(char (&)[N], ...)` 的 POSIX 等价实现 |
| `source/inc/FEUuid.h` | `sprintf_s` 统一为 3 参数形式并补 `<cstring>` |
| `source/inc/FEObjectHelper.hpp` | 依赖模板调用补 `template` 关键字（`object->template as<T>()`） |
| `source/inc/FEPropertyIndex.hpp` | 依赖类型名补 `typename`（`static_cast<typename T::value_type>(...)`） |
| `source/inc/FEContext.hpp` | 补 `class FEScene;` 前置声明 |
| `source/inc/FESetting.hpp` | `Item::find` 显式返回 `Item*`，消除 `auto` 推导顺序依赖 |
| `source/inc/geometry/detail/FEPRCNImpl.hpp` | `tiltRotation` 显式返回 `glm::quat` |
| `source/inc/graphic/FEFactoryRender.hpp` + `core/graphic/FEFactoryRender.cpp` | 拆分默认参数重载，规避 GCC 对嵌套类默认成员初始化器的限制 |
| `source/core/material/FEMaterialType.cpp` | `FEGPipeline` → `FEPipeline` 显式上转 |
| `source/core/boolean/include/FETArrayView.h` | Linux LP64 下补 `unsigned long long` 索引重载，消除 `Uint64` 歧义 |
| `source/renderSystem/rs.vulkan/VKDevice.cpp` | 线光栅化特性结构改为标准 `VkPhysicalDeviceLineRasterizationFeaturesEXT` |
| `source/renderSystem/CMakeLists.txt` | Linux 关闭 WebGPU 时生成 `loadPlugin_rs_webgpu()` 空桩，兼容 `USING_PLUGIN` |
| `source/renderSystem/rs.vulkan/VKSwapchain.cpp` | headless surface 的路径按平台分支调用 `initSurface`，修正 void 函数内 `return false` |
| `source/inc/FEAppHelper.hpp` | Linux 无窗口 App 实现时返回 `nullptr`（替代 `static_assert(false)`），headless 工具/测试可正常编译 |
| `source/tools/tool.las2pco/CMakeLists.txt` + `main.cpp` | 复用引擎 `FEPlatform.h` 的 `_fseeki64`/`_ftelli64` 兼容层 |
| `source/external/ktx/cmake/version.cmake` | configure 阶段生成 LF 版 `mkversion`，规避 `core.autocrlf=true` 导致的 CRLF shebang 错误 |
