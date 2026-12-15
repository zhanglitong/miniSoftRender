# FEDXTCompressor AVX2 实现与性能对比报告

## 1. 目标与范围

在 `source/core/image/FEDXTCompressor`(标量 + SSE2 两套 DXT1/DXT5 编码实现)之上补充 AVX2 实现,并给出与标量、SSE2 的性能对比。

约束:

- AVX2 不能作为整个 `core` 的编译前提,必须由运行时探测决定是否进入;
- 输出块字节必须与标量/SSE2 完全一致,便于回归比对;
- AVX2 代码集中在一个独立编译单元内,其余源文件保持基础指令集。

## 2. 实现概览

| 文件 | 变更 |
| --- | --- |
| `source/core/image/FEDXTCompressor.h` | 新增 `DXTC_AVX2_AVAILABLE` 能力宏、`avx2Supported()` 与 6 个 AVX2 入口声明 |
| `source/core/image/FEDXTCompressorAVX2.cpp` | 新增,AVX2 全套实现(独立编译单元) |
| `source/core/CMakeLists.txt` | 仅给该编译单元加 `/arch:AVX2`(MSVC)或 `-mavx2`(GCC/Clang) |
| `source/core/image/FEBlockEncoder.hpp` | 整图直编路径改为 AVX2 优先、SSE2 兜底 |
| `test.texture.blockcodec.bench` | 增加 AVX2 计时与三方块字节一致性校验 |

### 2.1 指令集与分发

- 能力宏 `DXTC_AVX2_AVAILABLE` 只做架构判断(x86/x86-64);
- 真实可用性由 `DXTC::avx2Supported()` 探测:`CPUID.1` 的 `OSXSAVE`+`AVX`、`XCR0` 的 XMM/YMM 位、`CPUID.7:EBX.bit5`,结果用 `static` 缓存,后续调用无 CPUID 开销;
- 调用链:`FEBlockEncoder::encodeRGBA8Plane` → AVX2(可用时)→ SSE2(编译期可用时)→ 逐块 `stb_dxt`(兜底);
- `core` 其余目标文件仍按基础指令集编译,因此整个引擎在无 AVX2 的 CPU 上不会因该实现触发非法指令。

### 2.2 各内核实现方式

| 内核 | AVX2 做法 |
| --- | --- |
| `extractBlockAVX2` | 4 × 128bit 行加载,拼成 2 × 256bit 存放(非对齐加载,去掉原 SSE2 的对齐假设) |
| `getMinMaxColorsAVX2` | 2 × 256bit `min/max_epu8` 归约后合并 128bit 通道,再补两步 128bit 洗牌把 16 字节压到 4 通道 |
| `emitColorIndicesAVX2` | 8 像素/次,`max/min/sub + maddubs + madd` 一次算出 4 个候选色的曼哈顿距离(dword/像素),5 次 `cmpgt_epi32` 得到两个位面,2bit 索引全程留在向量域打包成 32bit |
| `emitAlphaIndicesAVX2` | `shuffle_epi8` 一次取齐 16 个 alpha;7 个阈值用 `mulhi` 魔数一次算出(免 7 次标量除法);逐阈值 `min+cmpeq+sub` 累加计数 |
| 端点/索引输出 | 单元内 `storeByte/storeWord/packColor565`,可内联进整图循环,省掉每块 3~4 次跨编译单元调用 |

## 3. 正确性验证

1. 逐字节一致性:基准程序对 1024×1024 图做 DXT1/DXT5 全图编码,三种实现(标量/SSE2/AVX2)块数据差异均为 **0 字节**;
2. 随机块回归:5 万次随机 4×4 块(全随机、近似同色、黑白极限三类样本)对比端点、颜色索引、alpha 索引,差异 0;
3. 整图回归:随机图 + 渐变图,`compressImageDXT1/5` 与 `compressImageDXT1/5AVX2` 输出完全一致。

```
块字节差异:DXT1 标量-SSE2 0 字节, 标量-AVX2 0 字节, SSE2-AVX2 0 字节
块字节差异:DXT5 标量-SSE2 0 字节, 标量-AVX2 0 字节, SSE2-AVX2 0 字节
```

## 4. 性能对比

环境:i9-13980HX(24C/32T)、Windows x64、MSVC Release(VS2022)、单线程、源图 1024×1024、
每项为 3 次预热后 best of 9,下表取 3 轮独立运行的中位值。

### 4.1 DXT1(BC1)

| 实现 | 耗时 | 吞吐 | 相对标量 | 相对 SSE2 | 相对 stb_dxt(q=128) |
| --- | --- | --- | --- | --- | --- |
| 标量 | 13.67 ms | 76.7 MP/s | 1.00x | 0.12x | 2.0x |
| SSE2 | 1.63 ms | 641.5 MP/s | 8.4x | 1.00x | 16.8x |
| **AVX2** | **1.55 ms** | **675.9 MP/s** | **8.8x** | **1.05x** | **17.6x** |

### 4.2 DXT5(BC3)

| 实现 | 耗时 | 吞吐 | 相对标量 | 相对 SSE2 | 相对 stb_dxt(q=128) |
| --- | --- | --- | --- | --- | --- |
| 标量 | 17.62 ms | 59.5 MP/s | 1.00x | 0.15x | 1.7x |
| SSE2 | 2.58 ms | 406.4 MP/s | 6.8x | 1.00x | 11.8x |
| **AVX2** | **2.35 ms** | **445.7 MP/s** | **7.5x** | **1.10x** | **13.0x** |

三轮独立运行的 AVX2/SSE2 比值:DXT1 为 1.05x / 1.06x / 1.07x,DXT5 为 1.04x / 1.10x / 1.15x,
即 AVX2 稳定小幅领先,且 DXT5(多了 alpha 索引阶段)领先幅度更大。

### 4.3 单内核吞吐(指示性)

| 内核 | SSE2 | AVX2 | 说明 |
| --- | --- | --- | --- |
| 端点 min/max | ~4.7 GP/s | ~4.7 GP/s | 每块只有 64 字节,256bit 一轮即处理完,归约链长于吞吐收益 |
| 颜色索引 | ~0.85 GP/s | ~0.85 GP/s | 每块 16 像素 × 4 候选色,256bit 只放 8 像素 |
| alpha 索引 | ~1.2 GP/s | ~1.2 GP/s | 每块 16 个 alpha 样本,128bit 已能一次覆盖 |
| 块提取 | ~7 GP/s | ~7 GP/s | 4 次 128bit 加载 vs 2 次 256bit store |

以上单内核数据波动较大(同一代码重复运行可差 10% 以上),仅用于说明瓶颈位置。

## 5. 为什么 AVX2 领先幅度有限

1. **块粒度与向量宽度不匹配**:DXT 每次只处理 4×4=16 像素(64 字节 = 2 个 256bit 寄存器),除端点归约外无法用满 256bit;SSE2 的 128bit 正好覆盖 2 像素/寄存器组,利用率反而接近最优。
2. **时间集中在颜色索引搜索**:整图 DXT1 每块约 27 ns,其中颜色索引约 16~19 ns(约 70%),端点 ~3 ns,块提取 ~2 ns。颜色索引的工作量本身是"16 像素 × 4 候选色",AVX2 与 SSE2 的指令数相近,而 `maddubs/madd` 这类乘加指令在端口上受限,吞吐无法再翻倍。
3. **没有可并行的宽数据流**:min/max 与索引都是块内归约,横向(跨 128bit 通道)归约必须走 `extracti128`/`shuffle`,这些指令消掉了 256bit 的一半收益;想进一步提速只能同时处理 2 个相邻块,会破坏现有"单块 API + 与标量逐字节一致"的约束。
4. **收益主要来自标量→向量**:真正的量级提升(约 7.5~8.8x)来自把逐像素分支/除法换成向量比较与乘加,AVX2 相对 SSE2 只在此基础上再挤出 5%~10%。

## 6. 使用与回退

```cpp
// 引擎内部已自动完成分发,无需调用方判断
if (DXTC::avx2Supported())
    DXTC::compressImageDXT5AVX2(src, dst, w, h);   // AVX2
else
    DXTC::compressImageDXT5SSE2(src, dst, w, h);   // SSE2
```

- 编译期:`DXTC_AVX2_AVAILABLE` 只在 x86/x86-64 定义;非 x86 平台不编译 AVX2 单元,符号不存在;
- 运行期:`avx2Supported()` 为 false 时(老的 x86 CPU、禁用 YMM 上下文的环境),自动回退 SSE2 或逐块 `stb_dxt`;
- 字节一致性:三条路径(标量/SSE2/AVX2)输出可互换,便于回归测试与灰度切换。

## 7. 复现方式

```powershell
# 构建(基准只依赖头文件形式的格式实现与两个 DXT 编译单元,不链接 core)
cmake --build build --target test.texture.blockcodec.bench --config Release

# 运行
bin\WindowsReleasex64\test.texture.blockcodec.bench.exe --size 1024 --runs 9
```

基准输出中的 `块字节差异` 一行即第 3 节的正确性校验结果。
