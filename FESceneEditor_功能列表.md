# FESceneEditor 功能清单

> 工程路径：`source/tools/FESceneEditor`（ImGui 版场景编辑器，Vulkan 后端，C++）
> 构建：`CMakeLists.txt` → 可执行目标 `FESceneEditor`，链接 `core + rs.vulkan + rs.webgpu + imgui`

## 1. 程序入口与启动流程（main.cpp）
- 启动前加载快捷键/运行时配置 XML（`FEShortcutConfig::exeXmlPath()`），位于 exe 同目录（main.cpp:70）
- 创建引擎窗口 + `FEScene`，相机默认沿 +Y、up=+Z，打开网格（main.cpp:110-127）
- 支持 `--script <文件>` 启动脚本自动化（main.cpp:57-63、149-150）
- 鼠标消息先交给 ImGui，被 GUI 捕获时不再转发给场景（main.cpp:86-88）
- 关闭顺序保证 GPU 资源在 device 销毁前归还；控制台关闭 / Ctrl+C / Ctrl+Break 也走正常关闭（main.cpp:43-52、105-108、155-177）
- 脚本断言失败时进程退出码为 1，供 CI 判定（main.cpp:161、178）

## 2. Ribbon 功能区（FEEditorUi / FEUiDocument / FEUiRenderer）
- 从 `bin/data/ui/MainWindow.ui` 解析菜单/工具栏并逐帧绘制（FEEditorUi.hpp:68-72、128-130）
- 功能区标签页、横向滚动、鼠标拖拽接管状态（FEEditorUi.hpp:336-346）
- 菜单结构（MainWindow.ui:63-220）
  - 文件：打开 / 保存 / 重置、导入模型（.gltf/.glb）
  - 编辑：变换（移动 / 旋转 / 缩放 / 轴编辑）、历史（撤销 / 重做 / 撤销历史）
  - 创建对象：空节点、模型（立方体、球、圆柱、球冠、圆锥台、棱锥台、圆环扇、圆环、双曲面、棱锥、圆环体、环面结）
  - 设置：选项（配置查看器）、快捷（快捷键设置）、动画（时间线）
  - 帮助：关于
  - 对齐 / MCP：在 .ui 中声明（位置对齐、旋转对齐、缩放对齐、MCP 服务控制）
- 实际接入 onAction 的动作（FEEditorUi.cpp:2001-2101）：打开/保存工程、撤销/重做、快捷键设置、配置查看器、导入模型、时间线、撤销历史、轴编辑、移动/旋转/缩放、所有 `action_add*` 几何体
- 未接入处理分支的 .ui 遗留项：对齐组（`action_5/actionLeft/.../actionARotate/actionAScale`）、`action_mcpToggle`、`action_resetLayout`、`action_loadAnimation/action_saveAnimation`、`action_toCode`、`action_AddCameraNode`
- `.ui` 预览窗口：用 ImGui 渲染解析出的控件树（FEEditorUi.hpp:225-227、292-298）
- ImGui Overlay 渲染工厂：把 ImGui 绘制数据扁平化后作为最后一层渲染（FEEditorUi.hpp:30-66）

## 3. 场景层级树（FEModelTree）
- 每帧重建行、展开/折叠状态、行工具栏（FEModelTree.cpp:314-487）
- 选中：单选、Ctrl 切换、Shift 范围、清空、按名字选中（FEModelTree.hpp:84、199-204）
- 节点操作：新增子节点、删除、重命名（弹窗）、拖拽投放（插入/嵌入/追加）（FEModelTree.hpp:151-161）
- 动画操作：为节点创建动画、移除动画、把动画加入树（FEModelTree.hpp:166-176）
- 约束：按类型切换/查询约束（ConstraintKind）（FEModelTree.hpp:182-189）
- 节点变更监听：增/删/改/清空时增量刷新行（FEModelTree.hpp:99-113）
- 全部结构修改经 `FEUndoStack`，可撤销（FEModelTree.hpp:51-57）

## 4. 属性面板（FEPropertyPanel）
- 三个可折叠分组：位置 / 缩放 / 旋转，每组 X/Y/Z 三行（FEPropertyPanel.hpp:40-42、64-74）
- 数值拖拽编辑，位置/缩放/旋转各自速度（旋转 `kRotSpeed = 0.5`）（FEPropertyPanel.hpp:117、165）
- 每行 check 表示“当前时间该属性是否有关键帧”，点击按行属性添加/移除关键帧（FEPropertyPanel.hpp:138）
- 旋转读写走节点“累计欧拉角账本”（`localEuler()` / `setLocalEuler()`），支持超过 ±180° 的圈数显示与编辑（FEPropertyPanel.hpp:113-153）
- 播放中禁止编辑（FEPropertyPanel.hpp:86-154）

## 5. 时间线与关键帧（FETimeLine）
- 数据直接绑定选中节点的 `FEAnimation / FEAnimClip / FEKeyFrameTrack`（FETimeLine.hpp:4-5）
- 标尺 + 播放头：点击/拖动跳帧，Ctrl+滚轮以鼠标为锚点缩放，中键拖动平移（FETimeLine.hpp:5）
- 动画行播放范围块可拖动改 offset；轨道行绘制关键帧圆点（FETimeLine.hpp:6）
- 关键帧：单击选中、Ctrl/Shift 追加或取消、拖动改时间、框选、复制/粘贴/删除（FETimeLine.hpp:7、278-280）
- 右键菜单：复制/粘贴/删除、插值类型（贝塞尔/线性/离散）、在此处添加关键帧（FETimeLine.hpp:8、183-186）
- 播放控制：正向/逆向播放、暂停、上一/下一关键帧、循环、播放速率、当前帧/总帧数（FETimeLine.hpp:9）
- 工具栏：动画树搜索栏（回车执行）+ 播放控制图标按钮（FETimeLine.hpp:10-11）
- 动画树行模型：Playback → Node → Animation → Track 四级（FEAnimItem）
- 动画/播放器管理：创建/删除动画、创建/删除播放器、重命名播放器（FETimeLine.hpp:285-305）
- 所有数据修改经 `FEUndoStack`（FETimeLine.hpp:12）
- 播放状态对节点姿态只读（`isPlaying`，播放中禁止编辑）（FETimeLine.hpp:76-78）
- 帧率默认 30，可设置（FETimeLine.hpp:71-74）

## 6. 动画树（FEAnimationTree）
- 从动画系统加载播放器/动画/轨道并重建行（FEAnimationTree.cpp:57-117）
- 搜索过滤（大小写/全匹配由调用方控制）、折叠状态（节点/播放器/动画）（FEAnimationTree.cpp:252-296）
- 名称列点击切活动动画；单选/切换/范围/追加/清空选择（FEAnimationTree.cpp:451-603）
- 由时间线内嵌使用（`FETimeLine.hpp:23` 引用）

## 7. 撤销 / 重做
- 命令类型（FEEditorUndoCmds.hpp）：创建节点、移动节点、添加节点、移除节点、重命名节点、动画挂载/摘除、约束切换，共 7 类
- 撤销历史窗口 `FEUndoView`：按栈序列出命令，游标后条目为“已撤销”，单击任意条目一次回滚/重做到该位置（FEUndoView.hpp:1-9）
- 增删场景节点的操作经 `_pendingActions` 推迟到下一帧执行，避免同帧渲染空索引缓冲崩溃（FEEditorUi.hpp:371-383）
- 打开/重置工程时清空历史（FEEditorUi.hpp:380-383）

## 8. 变换抓手与编辑轴
- 移动/旋转/缩放手柄开关，显示时把模型树选区推给抓手，隐藏时清空（FEEditorUi.hpp:252-257）
- 每帧同步抓手可见状态与选区，避免重复 setObjects（FEEditorUi.hpp:258-262）
- 轴编辑窗口（FEAxisSettingWindow.hpp:8-14）：轴位置、编辑类型、坐标系、中心、禁用轴；可用当前选区“填充”轴心
- 抓手旋转写入节点累计账本，拖拽跨 ±180° 不折回（`FENode::setLocalRotationAccumulated`）

## 9. 文件与工程
- 工程：打开 / 保存 / 另存为、记录当前工程路径、状态栏提示（FEEditorUi.hpp:194-211、363-370）
- 重置场景：清空场景与工程名，不退出程序（FEEditorUi.hpp:208-211）
- 导入模型：引擎 .gltf/.glb 读取器整批解析入场景，记为一条撤销记录（FEEditorUi.hpp:218-223）
- 自绘文件对话框：驱动器/上级/常用位置导航、目录与文件列表、文件名输入、类型过滤（FEFileDialog.hpp:11-15）
- 对话框三态：保存 / 打开 / 导入模型（FEEditorUi.hpp:351-362）

## 10. 设置与快捷键
- 运行时配置窗口：通用 key/value 树形表格（`FEPropertyView` + `FESettingPropertyModel`），分组可折叠、按类型内联编辑（FESettingPropertyModel.hpp:1-5、FEEditorUi.cpp:1506）
- 快捷键设置窗口：表格 + 录制（Enter 提交 / Esc 取消）+ 重复绑定检测 + 恢复默认/确定/取消（FEEditorUi.hpp:136-155）
- 快捷键表来自 .ui 命令，绑定持久化到 exe 同名 XML（FEEditorUi.hpp:384-387）
- 快捷键分发：Ctrl+Z / Ctrl+Y 及自定义绑定，输入框/设置窗口内忽略（FEEditorUi.cpp:994-1020）
- 界面开关：模型树、属性面板、时间线、撤销历史、轴编辑、.ui 预览、关于（FEEditorUi.hpp:282-338）

## 11. 脚本自动化 / CI（FEEditorUi）
- 命令：`action <动作名>`、`wait <毫秒>`、`shot <png路径>`、`select <节点名>`、`time <秒>`、`setprop <节点> <属性> <值>`、`check <节点> <属性> <期望> [容差]`、`log <文本>`、`quit`（FEEditorUi.hpp:94-107）
- `check` 默认容差 1e-3，断言节点本地属性
- 每帧执行一条命令；`wait` 用时间戳挂起（FEEditorUi.hpp:161-164）
- 截图抓帧异步完成，超时保护（FEEditorUi.hpp:170-175、462-466）
- 脚本结束写 `*.log` 汇总并请求关闭程序（FEEditorUi.hpp:176-184）
- 脚本结果影响进程退出码（main.cpp:161、178）

## 12. UI 基础设施
- `FEUiDocument`：解析 Qt Designer `.ui` 文档（菜单/控件树）
- `FEUiRenderer`：用 ImGui 渲染解析出的控件树（预览窗口）
- `FEUiStyle`：模型树/动画树/时间线共用行高、缩进、行底色与文字颜色，保证选中/悬停视觉一致（FEUiStyle.hpp:1-18）
- `FECollapseGroup`：属性面板可折叠分组控件
- `FEPropertyView`：通用 key/value 属性控件（两列树形表格，值按类型内联编辑）
- `FEEditorImGuiFactory`：Overlay 层 ImGui 渲染工厂

## 13. 与旋转 / 动画修正相关的实现点
- 属性面板旋转显示/写回：`node->localEuler()` / `node->setLocalEuler()`，保留圈数（FEPropertyPanel.hpp:113-153）
- 抓手旋转：`setLocalRotationAccumulated`，按参考角展开，跨 180° 不折回（FENodeRotateEditor）
- 打帧入口：时间线 `toggleKeyframe(PropIndex)`（FETimeLine.hpp:104）；打帧值取自节点累计账本
- 播放中禁止编辑：时间线 `isPlaying` + 动画系统拦截 + 属性面板锁定（FETimeLine.hpp:76-78、FEEditorUi.hpp:293）
- 动画带帧率：`setFps`（默认 30）（FETimeLine.hpp:71-74）
- 撤销记录合成：动画挂载/摘除与约束切换各自成命令，可整体回滚（FEEditorUndoCmds.hpp:372、594）
