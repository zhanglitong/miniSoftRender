# .fepjx 超大模型按需加载方案可行性评估

> 本文只做方案可行性确认与架构边界分析，**不涉及编码**。
> 核查范围：`source/inc`、`source/core`、`source/renderSystem`、`source/tools`、`docs/asset-cache-design.md`、`docs/3dtiles-implementation-report.md`。

---

## 1. 总体结论

**方案整体可行，且与现有架构高度契合，但不是「纯配置式」增量，存在 4 处必须新增/改造的核心机制。**

好消息是，本项目已经具备三条可直接复用的成熟链路：

| 已有能力 | 现有实现 | 对本方案的价值 |
| --- | --- | --- |
| 节点树 + 对象流序列化 | `FEFormatFepjReader/Writer`、`FESerializeCtx`、`FENode::serializeTraits` | 节点基础元数据可沿用现有序列化体系，`.fepjx` 的节点树段与绘制数据段都能复用 `FEObjectHelper::readObject` |
| 八叉树按需加载调度 | `FEPointCloudLod` + `FEFormatPCOReader` + `tool.las2pco` | 视锥/屏幕误差选择、后台线程优先级读盘、根节点同步加载、帧首批量挂接/摘除、预算驱逐，整套骨架可直接照搬 |
| 逐节点 GPU 资源与缓存 | `FEFactoryTiles` / `FEFactoryPointCloud`、`FEAssetCache`、`FEImageHelper::compress` | 逐节点独立 VBO/IBO/实例缓冲、`GpuMeshPool`/`GpuNodePool` 池化雏形、BC/ASTC/ETC2 压缩纹理与 KTX2 链路均已存在 |

**必须补的 4 个缺口**（现有代码里没有，属于本方案的主要工作量）：

1. **真实 GPU 显存占用检测**：`FEDevice` 无 VRAM 查询接口，`VKDevice` 未启用 `VK_EXT_memory_budget`；现有 `FEAssetCache` 只做 CPU 侧字节记账。
2. **「一个 octree 节点 = 一个渲染工厂」的分发机制**：`FEFactoryMgr` 以 `MeshKey` 为唯一键，`addNodesToFactory` 强制同一 key 只能有一个工厂，与「每节点一工厂」冲突。
3. **GPU 缓冲延迟回收与尺寸分级池**：`VKGPUBuffer::~VKGPUBuffer` 直接 `vkDestroyBuffer`，无 fence 等待；`FEFactoryTiles` 的池按 `Mesh`/`FENode` 指针索引而非按字节尺寸分级，无法跨节点复用。
4. **快照生成与消费**：现有 `tool.project.stats` 只统计 `.fepj` 的逻辑对象/面数，不统计「全量加载后的 VBO/IBO/ITO/Texture 数量与字节数」，也未驱动任何缓存预分配策略。

---

## 2. 核心设计规则逐条核查

### 规则 1：默认行为兼容，全量加载 FENode 树基础元数据 ✅ 可直接满足

- 现有 `FEFormatFepjReader::readFiles()` 将整个 `.fepj` 读入 `FEBuffer` 后顺序反序列化全部对象（`FEFormatFepjReader.hpp:53-121`）；FENode 通过 `serializeTraits` 写变换/名称/颜色/子节点，mesh 与 material 以对象表索引保存引用（`FESerializeTraits.cpp:119-206`）。
- `.fepjx` 注册为**独立扩展名 + 独立读取器**（仿 `FEFepjFormat::formats` / `FEFormatPCOReader`），只在 `FEContext.cpp` 增加一条 `DEFINE_CLASS_CREATOR` 与 `DEFINE_FORMAT_READER`，`.fepj` 路径完全不动，现有测试套件、编辑器、动画/蒙皮工程零回归。
- 注意「基础元数据」必须在 `.fepjx` 的节点树段中**剥离顶点/索引/图片数据**，只保留 TRS、名称、颜色、层级、包围盒、octree 子节点索引、资源引用 ID；否则节点数量极大时，仅解析元数据就会吃掉大量内存。

### 规则 2：含 Mesh 节点走八叉树动态加卸载，根常驻，子孙全集 = 模型全集 ⚠️ 可行但需明确空间重建策略

**可直接照搬的部分**：`FEPointCloudLod` 已实现「元数据全常驻 + 节点数据按需读 + 根节点 `loadRootSync()` + 后台优先级队列 + `evict()` 预算驱逐 + `queueFlush()` 帧首提交」（`FEPointCloudLod.hpp:334-355, 396-411, 686-728, 734-810`）。`FEFormatPCOReader` 的「Header + NodeTable + Payload」三段式与 `childMask/firstChild/dataOffset/dataSize` 节点表设计可直接演进为 `.fepjx` 的 octree 索引表。

**必须拍板的设计点**：

| 问题 | 可选方案 | 建议 |
| --- | --- | --- |
| 原始 FENode 层级与空间八叉树如何对应 | A. 按空间重新划分三角面片，生成新的八叉树 FENode 树（类似 PCO 的加性采样）；B. 保留原 FENode 层级，另建空间索引映射回原网格子集 | **选 A**：规则 6「一个 octree 节点对应一个渲染工厂、节点数据存储工厂所需 GPU/CPU 数据」天然要求按空间重组绘制数据；B 会让资源归属和工厂映射过于复杂 |
| 根节点常驻又要「子孙全集 = 全模型」 | PCO 的「加性采样」：每个节点保留不超过容量的图元，溢出部分下沉给子节点；根节点因此持有粗轮廓 | 沿用加性采样思路，根节点保底绘制；全量数据 = 根 + 所有子孙的并集，按图元 ID 唯一归属保证不重不漏 |
| 动画 / 蒙皮 / 参数化几何 | 空间重建后骨骼跨节点、动画变换会破坏静态包围盒 | **v1 明确限定静态网格**；含蒙皮/骨骼动画的模型继续走 `.fepj` 原路径，或在 `.fepjx` 生成工具中拒绝并提示 |

### 规则 3：显存阈值配额 + 实时检测 + 超限时卸载视锥不可见节点 ⚠️ 需新增设备层接口

- 现状：`FEAssetCache` 有 `setBudget/trimTo`，但只统计 CPU 侧内容包/贴图字节；`VKDevice` 只调了 `vkGetPhysicalDeviceMemoryProperties`（`VKDevice.cpp:369-395`），没有运行期显存查询；`needExtensions`（`VKDevice.cpp:34-47`）未包含 `VK_EXT_memory_budget`。
- 可行实现（建议双层）：
  1. **主判据：引擎内分配记账**。在 `FEDevice` 的 `createVBO/IBO/ITO/GImage` 与销毁处挂钩，按 `VKGPUBuffer::_allocSize`（`VKGPUBuffer.cpp:43-44`）与图像 `VkMemoryRequirements.size` 累加，按后端实现 `FEDevice::gpuMemoryUsage()`。优点：只统计本引擎资源、跨后端可用、精确可控。
  2. **辅判据：Vulkan 真实预算**。按需启用 `VK_EXT_memory_budget`（`_supportedExtensions` 已收集），通过 `vkGetPhysicalDeviceMemoryBudgetPropertiesEXT` 取 `heapUsage/heapBudget`，作为「系统级显存紧张」的兜底触发；不可用时自动降级到 1。
- 驱逐策略沿用 `FETilesLod::evict()`（`FETilesLod.hpp:1229-1300`）与 `FEPointCloudLod::evict()` 的「不可见候选 + `lastSeen/lastWanted` 排序 + 3/4 水线」；但**根节点（index 0）、有已加载子孙的兜底祖先、本帧 `_wanted` 节点不得卸载**，避免空洞与抖动。
- 注意区分「进程/设备总显存」与「单个模型配额」：1G 阈值建议定义为**本引擎模型资源池配额**，否则 swapchain、阴影图、OIT、第三方占用会误触发无意义的反复卸载。

### 规则 4：动态加卸载对象 = VBO / IBO / ITO / Texture，纹理优先压缩 ✅ 基础齐备，需补 ITO/延迟回收

- `FEFactoryRender` 已明确区分 `_vboVertexs`、`_vboInstances`、`_ibo`、`_indirectFull/_indirectClip/_indirectClipShadow`（ITO）以及 `_vboLod/_vboCmdLod`（`FEFactoryRender.hpp:1047-1060`）。
- 压缩纹理完全可行：`FEFormat.hpp` 已定义 BC1~BC7 / ETC2 / ASTC（`FEFormat.hpp:391, 452, 461-473`），`FEFormatHelper` 提供块压缩尺寸换算，`FEImageHelper::compress()` 与 KTX2 编解码（`FEImageHelper.hpp:24-39, 111-167`），`FEFormatGLTFReader` 已支持 `targetFormat` 参数直出压缩贴图。
- **建议压缩在离线转换阶段完成**（.fepjx 绘制数据段直接存 BC7/ASTC/ETC2 KTX2 块数据），避免运行期编码卡顿；并在文件头/快照中记录压缩格式，运行时按设备能力选择（桌面 BC7/BC3，移动 ASTC/ETC2），必要时共存双份或存 BasisU 便于转码。
- **风险点**：ITO 通常由渲染工厂按命令总数统一分配（`buildIndirect`），如果「每 octree 节点一工厂」，每个工厂都会持有自己的 ITO 与实例 VBO；节点数上限必须与 ITO/命令开销一起做容量约束。

### 规则 5：加载前预读快照，统计全量 VBO/IBO/ITO/Texture 数量与大小，支撑缓存池化 ⚠️ 可行但需统一口径

- 快照可做成 `.fepjx` 内嵌的 `Snapshot` 段（或同名 `.fepjx.snap` 伴随文件），在进入主加载前一次性读取（几百字节~几 KB），字段建议：
  - 总量：`vboCount/vboBytes`、`iboCount/iboBytes`、`itoCount/itoBytes`、`textureCount/textureBytes`（按压缩格式/mip 链展开）、`totalBytes`
  - 分布：按尺寸档位的资源直方图（用于池桶预分配）、按 octree 节点的资源累加索引
  - 元信息：目标压缩格式、mip 策略、管线绑定版本、生成工具版本
- **口径必须与运行时一致**，否则预分配失真：VBO 字节 = `vertexCount × pipeline binding.stride`（见 `FEFactoryRender.cpp:1789-1834`）；IBO = `indexCount × 2/4`（uint8 索引在构建时展开为 uint16）；Texture = 块压缩字节 × mip 链系数（约 4/3）；ITO = 命令数 × `sizeof(DrawCmd)`。
- 因此生成工具必须复用同一套管线绑定描述与格式换算逻辑（建议抽公共头文件 `FEGpuFootprint.hpp` 供工具与运行时共用），并声明快照与设备压缩格式的绑定关系。
- 池化的落点：扩展现有 `FEFactoryTiles::GpuMeshPool/GpuNodePool`（`FEFactoryTiles.hpp:183-184`，目前仅 128/1024 条按指针索引），改为**按字节尺寸档位 + 资源类型**分级复用的全局 GPU 池，容量由快照 + 显存配额共同决定（如 `min(snapshot.totalBytes × 系数, quota)`）。纹理池按 `(format, width, height, mips, layers)` 复用 `GImage/VkDeviceMemory`，内容重载时经 transfer queue 覆盖上传。
- **关键前置修复**：`VKGPUBuffer::~VKGPUBuffer` 无 fence 等待即 `vkDestroyBuffer/VkFreeMemory`（`VKGPUBuffer.cpp:49-57`），而 `FEFactoryTiles` 的上传是 `cmd->submit(_device.queueTransfer())` 异步提交（`FEFactoryTiles.cpp:512-520`）。动态卸载与池回收**必须引入帧延迟/fence 回收队列**，否则正在被 GPU 使用的缓冲被销毁或覆写会触发校验层报错甚至崩溃。这是本方案能否稳定运行的第一技术风险。

### 规则 6：一个 octree 节点对应一个渲染工厂 ✅ 可行，但需改工厂分发机制

- 现状：`FEFactoryMgr` 按 `RFactory::key().value()` 建索引（`FEFactoryMgr.hpp:47-57, 107-114`）；`FEFactoryRender::addNodesToFactory` 按 `factoryKeyOf(mesh->key(pri), material)` 分组，且强制「一个 FEPrimitive 只能属于一个工厂」（`FEFactoryRender.cpp:2174-2257`）。同 key 的节点会被并入同一个工厂，无法天然做到「一节点一工厂」。
- 可行改造（二选一）：
  1. **唯一键注入**：为 octree 工厂的 key 混入节点 ID（如高 32 位 = octree node index，低 32 位 = 原 MeshKey），使其在主工厂表中天然唯一；
  2. **独立工厂注册表**：由 `FEFepjxLod` 自己持有「节点 → RFactory」映射，分发与摘除走专用入口，不占 `FEFactoryMgr` 的 key 空间（需同步处理 `removeNodesFromFactory` 的遍历范围）。
- 性能约束：每个工厂至少产生 1 次 draw call（每材质槽/每趟），因此 octree 节点容量（三角面数/字节数）不能太小；建议单节点目标 5k~50k 三角面或 1~8MB 绘制数据，把「同时常驻工厂数」控制在数百量级，与 1G 显存配额匹配。
- 注：`FEFactoryTiles` / `FEFactoryPointCloud` 已经是「逐节点独立 VBO/IBO/实例缓冲」的现成范本，可作为新工厂 `FEFactoryFepjx` 的实现蓝本。

---

## 3. 建议的 .fepjx 文件结构

```text
[Header]                      固定布局：magic "fepjx" / version / flags /
                              maxChildren / maxDepth / textureFormat /
                              rootOffset / nodeTreeOffset,nodeTreeSize /
                              octreeIndexOffset,octreeIndexSize /
                              payloadOffset,payloadSize /
                              snapshotOffset,snapshotSize
[Section A: 节点树元数据]      FENode 基础元数据全量（类表+对象表+对象流+FEEntryList），
                              复用现有 FEObjectHelper/FESerializeCtx；
                              含 TRS/名称/颜色/层级/bbox/octree 节点索引，
                              mesh/material 引用改为 octree 节点资源 ID
[Section B: 八叉树绘制数据]
  B1 OctreeIndexTable         广度优先，每节点定长项：depth / childMask /
                              firstChild / 资源块 offset,size / 压缩资源估算字节 /
                              bbox / geometricError；与 PCO NodeTable 同构
  B2 RootPayload              根节点绘制数据（紧跟索引表，供同步加载）
  B3 NodePayload[1..N]        各子孙节点绘制数据块：
                              序列化后的 FEMesh/FEGeometry(顶点/索引属性缓冲) +
                              FEImage/FEFileBuffer(压缩纹理 KTX2 块)，
                              16 字节对齐，按 B1 的 offset/size 随机读取
[Section C: Snapshot]         全量加载后的 VBO/IBO/ITO/Texture 总数与总字节、
                              尺寸直方图、压缩格式与管线版本
```

- 文件模式同时支持 `SM_FILE`（`FILE*` + `_fseeki64` 复用句柄，仿 `FEPointCloudLod::readNode`）与 `SM_MEMORY`（资源包模式，按偏移 memcpy）。
- 根节点数据在索引表后紧邻存放，加载器同步解析根节点后即返回有效包围盒与粗略轮廓，其余节点交给 `FEFepjxLod` 后台调度（与 PCO/Tiles 一致）。
- 每段绘制数据都是自包含的标准对象流切片，可独立 `FEReaderMemory + FEObjectHelper::readObject` 解析，无需新增一套专门的网格二进制编解码。

---

## 4. 建议的运行时链路

```text
loadFiles(.fepjx)
  ├─ 1. 读 Header + Snapshot → 登记资源预算与 GPU 池预分配（不创建全部资源）
  ├─ 2. 读 Section A → 构建全量 FENode 基础元数据树 + OctreeIndexTable
  ├─ 3. 同步读 RootPayload → 创建根节点专属 FEFactoryFepjx + GPU 资源（常驻）
  └─ 4. 创建 FEFepjxLod 并 attach 到 scene.updateQueue()

每帧 FEFepjxLod::update(scene)
  ├─ drain()    : 取后台解析结果，按帧预算创建节点专属工厂并挂接
  ├─ select()   : 视锥 + 屏幕误差（使用节点 bbox/geometricError）
  ├─ enqueue()  : 先查内容缓存，未命中按优先级投递后台读盘
  ├─ quota()    : 查询 FEDevice::gpuMemoryUsage()，超过配额则标记驱逐
  ├─ evict()    : 仅卸载视锥不可见且非兜底祖先的节点，资源入延迟回收/池
  └─ queueFlush(): 帧首统一 dispatch/remove，避免帧末清标记丢失
```

---

## 5. .fepjx 生成工具设计（可行性确认）

| 项目 | 设计 |
| --- | --- |
| 工具形态 | 新增 `source/tools/tool.fepjx/`，参照 `tool.las2pco`（八叉树构建）+ `tool.convert`（无头引擎上下文、`USING_PLUGIN(rs_vulkan)`、注册格式读写） |
| 输入 | 标准 `.fepj`（`FEFormatFepjReader` 全量解析） |
| 必需参数 | `--max-children N`（默认 8，对应 8 叉树槽位/childMask）、`--max-depth D`（默认 12~16） |
| 建议补充参数 | `--node-capacity`（单节点三角面/字节上限）、`--texture-format BC7/ASTC_4x4/ETC2`、`--mipmaps`、`--snapshot`、`--output` |
| 处理流程 | ① 解析 .fepj 全量对象 → ② 按空间八叉树对静态网格的图元做唯一归属划分（加性采样，根保底）→ ③ 离线压缩纹理为 KTX2 块格式 → ④ 按管线绑定模拟计算 VBO/IBO/ITO/Texture 数量与字节，写出 Snapshot → ⑤ 写 Section A/B/C |
| 校验 | 输出前后对比：顶点/三角面总数、材质/纹理总数、包围盒一致，`sum(根+子孙) == 原模型` |

**所有必需参数与交付物（.fepjx 格式 + 生成工具）均在现有代码能力范围内可实现。**

---

## 6. 实施顺序建议与验收指标

| 阶段 | 内容 | 验收 |
| --- | --- | --- |
| P0 基础设施 | `FEDevice::gpuMemoryUsage()` + `VK_EXT_memory_budget`；`FEGpuFootprint` 公共口径；GPU 资源 fence 延迟回收 | 动态增删 1000 次无 Vulkan 校验层报错，显存读数与分配一致 |
| P1 工具与格式 | `tool.fepjx` + `FEFepjxFormat` + `.fepjx` 读写 + Snapshot | 往返转换几何/纹理/包围盒零丢失；快照统计与实测误差 < 5% |
| P2 运行时加载 | `FEFepjxLod` + `FEFactoryFepjx`（一节点一工厂） | 根节点同步可见；视锥旋转/缩放无空洞；全集 = 原模型 |
| P3 池化与配额 | 快照驱动的 VBO/IBO/ITO/Texture 尺寸分级池 + 1G 配额驱逐 | 设 1G 上限后稳定不超过；反复进出场景时 GPU 对象创建次数下降一个数量级 |
| P4 回归 | `.fepj` 全量原有测试、编辑器、动画/蒙皮工程 | 零行为变化 |

---

## 7. 需要你确认的决策点

1. **空间重建策略**：是否接受「v1 仅支持静态网格，按空间八叉树重建绘制数据」，动画/蒙皮仍走 `.fepj`？
2. **配额语义**：1G 阈值按「引擎模型资源池」还是「整机/进程真实 VRAM」执行？建议前者为主、后者兜底。
3. **压缩纹理目标格式**：桌面优先 BC7，移动端 ASTC/ETC2，是否需要生成工具同时内嵌多套压缩数据？
4. **一节点一工厂的实现方式**：唯一键注入（保留 `FEFactoryMgr` 统一管理）还是独立工厂注册表？
