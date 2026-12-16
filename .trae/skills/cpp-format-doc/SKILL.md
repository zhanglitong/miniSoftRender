---
name: cpp-format-doc
description: 按照 miniSoftRender 项目的 C++ 源码与头文件格式规范和 XML 注释规范格式化代码（.hpp/.h/.cpp 均适用）。触发词：格式化代码、整理头文件、补齐注释、添加 XML 文档、格式检查、代码规范化。
---

# C++ 代码格式化与文档补全

## 目标

当用户说"格式化代码"、"整理头文件"、"补齐注释"、"添加 XML 文档"时，按照本 skill 的规范对目标文件执行 **格式统一 + 类型别名规范化 + XML 注释补全**。适用范围包括头文件与实现文件（`.hpp` / `.h` / `.cpp`），`.cpp` 中的 `static` 函数、匿名命名空间辅助函数同样适用。规范分两份引用文档：

- [格式规则](references/format-rules.md) —— `#pragma`/`#include`/`namespace`/类声明/成员对齐/缩进
- [XML 注释模板](references/xml-doc-template.md) —— 函数、变量、枚举的 XML 文档写法

## 执行流程

### 1. 收集待处理文件

优先让用户指定目标（文件路径或目录）。未指定时提示用户选择：
- 单个文件 → 直接处理
- 目录 → 遍历下所有 `.hpp` / `.h` / `.cpp` 文件

### 2. 扫描与分类

对每个文件，用 Grep 扫描三类需补项：

| 扫描项 | Grep 模式 | 含义 |
|---|---|---|
| 头格式 | `#pragma\s+once` 捕获空格数 | 不是 5 空格需修正 |
| include 对齐 | `#include\s{0,3}` | 不是 4 空格需修正 |
| 预处理条件块 | `#ifndef`/`#ifdef` 后内部的 `#define` | 内层指令按嵌套层级缩进(每层 4 空格),`#elif`/`#else`/`#endif` 与所属 `#if` 同列 |
| namespace 对齐 | `namespace\s{0,2}` | 不是 3 空格需修正 |
| 类/函数签名对齐 | `(inline|virtual)\s+\w+\s+\w+\(` 中间空格数 | 返回类型与函数名间不是 4 空格 |
| 缺失 XML 注释 | 函数签名前 3 行内没有 `/// <summary>` | 需补 XML 注释 |
| 单行 summary | `/// <summary>.+</summary>` | 需展开为三行格式 |
| 缺失成员注释 | `protected:`/`private:` 段内变量无前导注释 | 需补行尾注释或块注释 |
| 长模板类型 | `std::(vector|map|unordered_map|array|atomic|function|shared_ptr)\s*<` | 未使用工程别名，需替换（如 `std::vector<unsigned char>` → `uint8s`） |
| 多行调用参数 | 调用/声明跨行但多个实参同一行，或后续实参未与首参同列 | 按 3.4 规则重排：首参留在开括号行，其余每参一行、实参同列对齐、逗号与开括号同列；函数声明/定义的形参同样适用 |

> 单行 `<summary>` 检查对 `.cpp` 同样强制：`/// <summary>说明</summary>` 必须展开为三行，即使只是实现文件里的内部辅助函数或私有结构体成员。

### 3. 执行格式化

顺序固定：**格式对齐 → 类型别名替换 → XML 注释补全 → 变量注释**。格式对齐与别名替换用 Edit 工具做精确字符串替换；注释补全先根据上下文/类型/成员名推断语义，再按模板生成。

**类型别名替换是强制步骤，不得跳过**：即使只处理单行或局部区域，也必须扫描整个目标文件中的标准容器声明（成员、函数参数、返回值、局部变量、`using`）。

#### 3.1 格式对齐

- `#pragma     once` → 匹配 5 空格
- `#include    "..."` / `#include    <...>` → 匹配 4 空格
- `#ifndef` / `#ifdef` / `#if` 与其匹配的 `#endif` 同列,最外层条件块顶格;块内 `#define` / `#include` / `#pragma` **每嵌套一层再加 4 空格**(不是固定 4 空格);`#elif` / `#else` 与所属 `#if` 同列
- `namespace   FE` → 匹配 3 空格
- `class   FE_API  X :public Y` → 匹配 3 空格 / 2 空格 / 无空格
- `inline  auto    fn() const` → 关键字后 2 空格，返回类型与函数名间 4 空格
- `type  var   =   value;` → `=` 两侧 3 空格

#### 3.2 类型别名替换（强制）

- 成员变量、函数参数、返回值、局部变量中的标准容器/模板类型必须使用工程别名，禁止直接书写完整类型
- 常用映射：`std::vector<unsigned char>` → `uint8s`，`std::vector<uint32>` → `uints`，`std::vector<double>` → `reals`，`std::vector<String>` → `Strings`
- 无现成别名时，在类内或结构体旁定义 `using` 后再使用；命名遵循项目习惯：
  - `std::map<K,V>` → `XxxMap`（如 `PlaybackMap`、`ObjectMap`、`SetBindingsMap`）
  - `std::vector<T>` → `Xxxs` / `XxxList`（如 `DSets`、`Materials`）
  - 别名依赖的类型必须先声明：如 `PassPipelineMap` 必须放在 `PassPipelineKey` 定义之后
- 执行步骤：Grep 全文 → 命中项若已有别名则直接替换，否则先加 `using` 再替换 → 替换后复查，结果中只允许出现 `using` 别名定义行
- 别名替换只改类型书写，语义必须完全等价，同时保持 `=` 两侧 3 空格与成员声明列对齐
- 文件级/命名空间级别名（如 `Materials`）不属于待替换项，不要重复定义

#### 3.3 XML 注释补全规则

- **所有 `public` / `protected` 函数** 必须有 `<summary>`，有参数时补 `<param>`，有返回值时补 `<returns>`
- **`<summary>` 一律三行格式**：`/// <summary>` / `/// 内容` / `/// </summary>`，禁止单行 `<summary>...</summary>`；函数、成员变量、枚举类型、枚举值全部适用
- **所有 `protected` / `private` 成员变量** 必须有注释，且统一使用**上一行的前置 `/// <summary>` 块注释**，不使用行尾 `///<` 风格
- **`enum` 成员** 每个值必须有前置三行 `<summary>` 说明含义，不使用行尾 `///<`
- `override` 函数若覆写的基类已有注释，可简写为三行 `<summary>`，内容写「覆写基类 XXX」
- 注释内容用 **中文**

#### 3.4 多行调用参数

- 函数调用或声明/定义跨行时：首个实参保留在开括号行（`(` 后 3 空格接首参），其余每个实参独占一行
- 实参列 = 开括号列 + 4；非首个实参行以 `,` 开头且 `,` 与开括号同列（`,   `），禁止一行写多个实参
- 函数声明/定义的形参同样适用

#### 3.5 变量注释风格

成员变量一律用前置 `/// <summary>` 块注释，**不用行尾 `///<`**；同一文件内不得混用两种风格。

**统一三行格式**（即使只有一个词也要展开）：

```cpp
/// <summary>
/// 累计欧拉角账本是否有效
/// </summary>
bool    _eulerValid = false;
```

说明包含创建时机 / 生命周期 / 归属关系等较多信息时，展开为多行块注释：

```cpp
/// <summary>
/// 天空环境烘焙(setup 时创建):把天空渲进 cubemap,
/// PBR 采样代替逐像素解析求值;nullptr 表示不可用,材质回退到解析天空
/// </summary>
SkyEnvironment      _skyEnv;
```

原有行尾 `///<` 注释在格式化时改写为该前置块注释形式，注释内容保留。

### 4. 批量格式化 source/inc（三方库排除）

对整个 `source/inc` 做机械规范化时，**必须排除三方库**：

- `source/inc/graphic/spirv-reflect/**`（spirv-reflect 源码）
- `source/inc/fileFormat/model/gltf/tiny_gltf.h`、`json.hpp`、`stb_image.h`、`stb_image_write.h`
- `source/inc/xml/rapidxml.hpp`、`rapidxml_print.hpp`

例外文件（不要强行加 `#pragma once`）：
- `graphic/FEShaderDefine.h` —— GLSL/C++ 双用，用 `#ifndef` 守卫
- `math/FEVec2.hpp` —— 无守卫的历史文件

机械规范化只做**空白等价**改动：
1. 去行尾空白 `[ \t]+(?=\r?\n|\Z)`
2. 行首 tab → 每 tab 4 空格
3. `^#pragma[ \t]+once` → `#pragma` + 5 空格
4. `^#include[ \t]+` → `#include` + 4 空格
5. `^namespace[ \t]+(\w)` → `namespace` + 3 空格

执行后必须验证 **`git diff -w --ignore-blank-lines` 只剩注释差异**（即无代码语义变化），再报告改动文件数。

### 5. 交付

处理完一个文件后，用 Read 回扫关键区段，确认：
1. 没有破坏任何代码逻辑（只改空白、等价类型别名和注释）
2. 格式与项目内已有的 `FENode.hpp` / `FESkin.hpp` / `FENodeTree.hpp` 保持一致
3. XML 注释 `<param>` / `<returns>` 标签完整，没有空值
4. 用 Grep 复查 `/// <summary>.+</summary>`，结果必须为 0；头文件与 `.cpp` 都要检查
5. 用 Grep 复查 `std::(map|vector|unordered_map|array|atomic|function|shared_ptr)\s*<`，除 `using` 别名定义行与文件级别名外结果必须为 0；有残留说明 3.2 未执行完整

若改动较大（>30 处），在回复末尾附上改动清单，按文件分组。

## 约束

- **不改变代码逻辑**：只调整空白、添加注释与等价类型别名，不改任何运算符、函数体内容；别名替换必须与原名类型完全等价
- **别名替换强制执行**：禁止以"只处理选中行/局部区域"为由跳过 3.2；目标文件内所有标准容器声明都要替换为工程别名
- **不改变换行位置**：除非原换行导致格式错（如 namespace `{` 没单独占行）
- **保留原 BOM**：项目未开启 `/utf-8`，MSVC 依赖 BOM 正确识别 UTF-8 中文注释；**有 BOM 的文件保持有 BOM，无 BOM 的不要新增**
- **4 空格缩进**：遇到 tab 一律替换为 4 空格
- **保留原有有效注释**：已有的 `//` 行尾注释和 `///` 块注释不要删，只补齐缺失部分
- **`.cpp` 同样适用**：不要因为目标是实现文件就跳过 XML 注释检查，`FEHttpServer.cpp` 等 `.cpp` 中同样禁止单行 `<summary>说明</summary>`

## 触发示例

用户: "帮我格式化一下 FENode.hpp，把注释补齐"
用户: "扫一遍 source/inc 下所有头文件的注释"
用户: "整理一下 node 目录的格式"
用户: "这个项目的头文件注释规范是什么？帮我应用到新写的文件上"
