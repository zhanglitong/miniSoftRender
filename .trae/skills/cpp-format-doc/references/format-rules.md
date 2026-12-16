# 格式规则

> 基于 `source/inc/node/FENode.hpp`、`FESkin.hpp`、`FENodeTree.hpp` 交叉验证

## 1. 文件头部

### 1.1 `#pragma once`

```cpp
#pragma     once
```

- `#pragma` 后 **5 个空格**，再接 `once`
- 文件首行直接写
- **保留原 BOM**（项目未开启 `/utf-8`，BOM 用于 MSVC 识别 UTF-8 中文；已有 BOM 不动，无 BOM 不新增）

### 1.2 `#include` 区块

```cpp
#include    <cstddef>   // size_t, SIZE_MAX
#include    <vector>

#include    "../FEContext.hpp"
#include    "../FEMath.hpp"
```

- `#include` 后 **4 个空格**，再接 `<header>` 或 `"path"`
- 系统头（`<...>`）与项目头（`"..."`）之间用 **空行** 分隔
- 多行项目头按依赖层次组织，**不按字母序强制**
- 行尾可跟 `//` 注释，`//` 前 **3 个空格**

### 1.3 `namespace` 声明

```cpp
namespace   FE
{
    DEFINE_CLASS_UUID(FEXxx,"{GUID}");

    class   FE_API  FEXxx :public FEObject
    {
        // ...
    };
}
```

- `namespace` 后 **3 个空格**，再接命名空间名
- `{` **单独占一行**，顶格
- 命名空间体内 **4 空格缩进**
- 命名空间名固定 `FE`（项目用），大项目可嵌套

### 1.4 预处理条件块

```cpp
#ifndef GLM_ENABLE_EXPERIMENTAL
    #define GLM_ENABLE_EXPERIMENTAL
#endif

#if defined(FEBC2_AVX2_AVAILABLE)
    // 条件块内的注释与同层指令对齐
    #if defined(__clang__)
        #pragma clang attribute push (__attribute__((target("avx2"))), apply_to = function)
    #elif defined(__GNUC__)
        #pragma GCC push_options
        #pragma GCC target("avx2")
    #endif
#endif
```

- `#ifndef` / `#ifdef` / `#if` 与其匹配的 `#endif` 同列；**最外层条件块顶格**
- 条件块内部的 `#define` / `#include` / `#pragma` 等预处理指令**缩进 4 空格**
- **按嵌套层级累加**：每多嵌套一层条件块，内部指令再 +4 空格（不是固定 4 空格）
- `#elif` / `#else` 与**所属的** `#if` / `#ifdef` / `#ifndef` 同列
- 每个 `#endif` 与它闭合的那层 `#if` 同列，逐层回落
- 条件块内的注释（`//`、`///`）跟随同层指令的缩进
- 基准样式见 `source/external/FEBoolean/include/manifold/common.h` 第 9-11 行；
  嵌套样式见 `source/core/image/FEAstc6x6.cpp` 的 AVX2 段起止处

## 2. 类声明

### 2.1 基本格式

```cpp
DEFINE_CLASS_UUID(FEXxx,"{4ED0DD0C-AC55-4C7F-86FC-6E3BA46FFA97}");

class   FE_API  FEXxx :public FEItem<FEXxx>
{
public:
    IMPLEMENT_CLASS_REFLECT(FEXxx)
public:
    // ...
protected:
    // ...
};
```

| 片段 | 空格规则 |
|---|---|
| `class` → `FE_API` | 3 空格 |
| `FE_API` → 类名 | 2 空格 |
| 类名 → `:public` | 无空格紧贴 `:public` |
| `:public` → 基类 | 无空格紧贴 |
| `DEFINE_CLASS_UUID` | 放在类前，namespace `{` 之后 |
| `IMPLEMENT_CLASS_REFLECT` | 放在类内 `public:` 段最前 |

### 2.2 访问修饰符

```cpp
public:
protected:
private:
```

- 单独一行，顶格（4 空格缩进），无内容同行

## 3. 函数签名对齐

### 3.1 内联/虚函数

```cpp
inline  auto    color() const
inline  FENode& setColor(const Rgba8& color)
virtual bool    setMaterial(FEMaterial* pMat)
virtual void    update(const real& tm = 0.0);
```

- 关键字（`inline`、`virtual`、`const`）后 **2 空格** 对齐
- 返回类型与函数名之间 **4 空格** 对齐（视觉竖线）
- `const` 放在函数签名 **末尾**

### 3.2 构造函数

```cpp
FENode(FEContext& ctx);

FESkinData(const FESkinData& other)
    :FEObject(other)
    ,_bones(other._bones)
    ,_worldRot(other._worldRot)
{}
```

- 初始化列表 **冒号后换行**
- 每个成员初始化单独一行，用 `,` **开头**（不是结尾）
- 空函数体用 `{}`

### 3.3 大括号风格

```cpp
// 内联函数 - 同行
inline  auto    color() const
{
    return  _color;
}

// 声明（hpp 里只写）
void    reparent(FENode* node, size_t index = SIZE_MAX);
```

- 函数体大括号 **独占行**
- hpp 里的声明函数 **不加大括号**，留到 cpp

### 3.4 多行函数调用与参数（实参 / 形参换行）

仅当一行放不下时才换行；换行后首个实参仍保留在开括号同一行，其余每个实参独占一行：

```cpp
result._mesh    =   FEMeshBoolean::boolean(   *_ctx
                                          ,   *job._lhs
                                          ,   job._lhsTransform
                                          ,   *job._rhs
                                          ,   job._rhsTransform
                                          ,   job._op);
```

- 首个实参紧跟开括号，`(` 后 **3 空格** 再接首参
- 其余实参 **每个独占一行**，禁止一行写多个参数
- 全部实参文本 **左对齐到同一列**：实参列 = 开括号列 + 4
- 非首个实参行以 `,` 开头，`,` 与开括号同列，后接 3 空格（即 `,   `）再接实参
- `)` 紧跟最后一个实参，不单独占行
- 基准实现：`source/core/mesh/FEMeshBoolean.cpp` 的 `FEMeshBoolean::boolean(...)` 调用

**函数声明 / 定义的形参换行适用同一套规则**（`FETextureHelper::create` 为基准实现）：

```cpp
        static  TexPtr  create(   FEContext& ctx
                              ,   const FEImage& image
                              ,   FEFilter      magFilter   =   FILTER_LINEAR
                              ,   FEFilter      minFilter   =   FILTER_LINEAR
                              ,   FEAddressMode addressMode =   ADDRESS_REPEAT);
```

- 形参同样 **每个独占一行**，禁止一行写多个形参（首行只能有一个）
- 形参列 = 开括号列 + 4，非首行以 `,` + 3 空格开头
- 带默认值时，`=` 与其值按成员对齐规则保持 3 空格，同组形参的 `=` **同列对齐**
- 声明与定义的断行位置、列对齐必须完全一致，便于头源对照

## 4. 成员变量对齐

```cpp
protected:
    FETransform     _local;
    FETransform     _gloabal;
    real3           _rotationCenter   =   real3(0.0);
    RenderFlags     _renderBits;
    Rgba8           _color;
    aabb3r          _aabb;
    Mesh            _mesh;
    Material        _material;
    FEString        _name;
    Components      _coms;
```

- 类型名列：类型后填充空格到统一列
- 变量名列：变量名后填充空格到统一列
- `=` 两侧 **各 3 空格**
- 未初始化的成员不填 `=`，保持变量名列对齐即可
- 私有成员前缀 `_` + camelCase
- 成员注释写在**上一行**，用前置 `/// <summary>` 块注释，不用行尾 `///<`（详见 `xml-doc-template.md` 第 4 节）
- `<summary>` 一律三行格式（`<summary>` / 内容 / `</summary>`），禁止单行 `<summary>...</summary>`

## 5. enum 格式

```cpp
enum    NodeFlag
{
    FLAG_ADD_CHILD      =   ((FE::FLAG_LAST)    <<0),
    FLAG_REMOVE_CHILD   =   ((FLAG_ADD_CHILD)   <<1),
    FLAG_PROP_MESH      =   (FLAG_REMOVE_CHILD  <<1),
    // ...
};
```

- `enum` 后 **3 空格** 接枚举名
- 成员全大写 `SNAKE_CASE`
- `=` 两侧 **3 空格**
- `,` 结尾

## 6. 类型别名

```cpp
using   Node    =   SharedPtr<FENode>;
using   Nodes   =   std::vector<Node>;
```

- `using` 后 **3 空格** 接别名
- `=` 两侧 **1 空格**

## 7. 缩进与空白

| 项 | 规则 |
|---|---|
| 缩进 | **4 空格**，不用 tab |
| 行尾空格 | 删除 |
| 空行 | 逻辑分段处加空行，连续空行最多 1 行 |
| 文件末尾 | 以换行结束 |
| 编码 | UTF-8，保持原 BOM 状态 |

## 8. XML 注释适用范围（含 .cpp）

- 三行 `<summary>` 规则适用于 `.hpp` / `.h` / `.cpp` 全部 C++ 源文件
- `.cpp` 中的 `static` 函数、匿名命名空间辅助函数、实现文件内的私有结构体与成员注释同样禁止单行 `<summary>text</summary>`
- 格式化完成后执行 `grep -n '/// <summary>.*</summary>'`，结果必须为空
