# XML 注释模板

> 示例来源: 用户指定参考格式 + FENode.hpp 现有注释交叉

## 1. 基本格式

```cpp
/// <summary>
/// 一行中文功能说明, 描述函数/变量/枚举的意图和作用
/// 多行时分段写, 每行一个要点, 以"/// " 开头
/// </summary>
```

- 三个斜杠 `///`，不是 `//` 或 `/* */`
- `<summary>` 单独占一行
- 内容用 **中文**，简洁直达意图
- 结束标记 `</summary>` 单独一行
- **禁止单行写法**：即使只有一个词（如枚举值 `基本轴`），也必须写成 `<summary>` / 内容 / `</summary>` 三行

## 2. 带参数与返回值的函数

### 2.1 完整模板（用户指定参考格式）

```cpp
/// <summary>
/// 0:error
/// 1:drawElemtnt
/// 2:drawArray
/// </summary>
/// <param name="result"></param>
/// <param name="idx"></param>
/// <param name="instId"></param>
/// <returns></returns>
virtual size_t  intersect(const Ray& ray,Pickups& result,real radius = 0) const;
```

### 2.2 推荐：把 param/returns 补成有意义的说明

```cpp
/// <summary>
/// 射线拾取: 检测世界空间射线与节点几何体的相交
/// </summary>
/// <param name="ray">世界空间射线(起点+方向)</param>
/// <param name="result">命中结果输出列表(可能多个命中)</param>
/// <param name="radius">拾取半径(世界单位),<=0 使用引擎默认容差</param>
/// <returns>命中数量</returns>
virtual size_t  intersect(const Ray& ray,Pickups& result,real radius = 0) const;
```

**补全规则**：
- `<param name="XXX">` 的内容根据参数类型和函数语义推断
- `<returns>` 根据返回类型和函数名推断
- void 返回值可以省略 `<returns>` 标签

## 3. 常见函数场景模板

### 3.1 Getter（只读访问器）

```cpp
/// <summary>
/// 获取节点的本地颜色(RGBA8)
/// </summary>
/// <returns>颜色值</returns>
inline  auto    color() const
```

### 3.2 Setter（返回 `*this` 的链式调用）

```cpp
/// <summary>
/// 设置节点颜色, 修改后触发 FLAG_PROP_COLOR 标志
/// </summary>
/// <param name="color">新颜色值(RGBA8)</param>
/// <returns>this, 支持链式调用</returns>
inline  FENode& setColor(const Rgba8& color)
```

### 3.3 修改类函数（返回 bool 表示是否有改动）

```cpp
/// <summary>
/// 设置材质, 材质指针有变化时才更新
/// </summary>
/// <param name="pMat">新材质指针(可为 nullptr)</param>
/// <returns>true 表示材质实际发生变化</returns>
virtual bool    setMaterial(FEMaterial* pMat)
```

### 3.4 `const` 成员函数（只读）

```cpp
/// <summary>
/// 获取本地平移分量
/// </summary>
/// <returns>本地空间平移向量(x,y,z)</returns>
inline  auto    localTranslation() const
```

### 3.5 override 函数

```cpp
/// <summary>
/// 覆写基类 FEObject::objectCount, 返回子节点数 + 组件数 + mesh + material
/// </summary>
/// <returns>遍历子对象总数</returns>
virtual size_t  objectCount() const override;
```

### 3.6 事件回调（friend 或 private）

```cpp
/// <summary>
/// 子节点添加回调, 由 FENode::addChild 内部触发
/// </summary>
/// <param name="child">刚挂上的子节点</param>
virtual void    onAddChild(Node child) override;
```

## 4. 成员变量注释

### 4.1 统一使用前导 `/// <summary>` 块注释（强制）

**成员变量一律使用前置的 `/// <summary>` 块注释，不使用行尾 `///<` 风格。**

```cpp
protected:
    /// <summary>
    /// 默认天空盒组件(setup 时创建;Node 与 Component 互相强引用,
    /// destroy 时需先解绑组件才能释放 GPU 资源)
    /// </summary>
    Component           _sky;
    /// <summary>
    /// 默认天空盒节点
    /// </summary>
    Node                _skyNode;
    /// <summary>
    /// 本地空间变换(位置+旋转+缩放)
    /// </summary>
    FETransform         _local;
    /// <summary>
    /// 世界空间变换缓存, 每次 updateTransform 重算
    /// </summary>
    FETransform         _gloabal;
    /// <summary>
    /// 渲染状态标志, 由 renderBits() 从 NodeFlag 重算
    /// </summary>
    RenderFlags         _renderBits;
```

规则：

- 注释 **写在成员声明的上一行**，成员行尾不再跟 `///<`
- **一律使用三行格式**（`<summary>` / 内容 / `</summary>`），不再使用单行 `<summary>说明</summary>`
- 说明较长时按 `<summary>` / 内容多行 / `</summary>` 展开（见 4.2）
- 相邻成员不要用"组注释 + 行尾注释"混搭，保持同一种前置块注释风格

### 4.2 多行 summary 写法

```cpp
    /// <summary>
    /// 天空环境烘焙(setup 时创建):把天空渲进 cubemap,
    /// PBR 采样代替逐像素解析求值;nullptr 表示不可用,材质回退到解析天空
    /// </summary>
    SkyEnvironment      _skyEnv;
```

- `<summary>` 与 `</summary>` 各占一行
- 中间说明每行以 `/// ` 开头，按语义断行，不以句号/长度硬切
- 涉及创建时机、生命周期、归属关系、默认值语义时优先展开多行，信息量比行尾短注释更完整

## 5. enum 注释

### 5.1 枚举类型本身

```cpp
/// <summary>
/// 节点状态标志位: 可按位 OR 组合, 触发工厂更新对应的渲染缓存
/// </summary>
enum    NodeFlag
{
    /// <summary>
    /// 添加子节点, 工厂消费后清除
    /// </summary>
    FLAG_ADD_CHILD      =   ((FE::FLAG_LAST)    <<0),
    /// <summary>
    /// 移除子节点
    /// </summary>
    FLAG_REMOVE_CHILD   =   ((FLAG_ADD_CHILD)   <<1),
    /// <summary>
    /// 几何体(VBO/IBO)发生变化
    /// </summary>
    FLAG_PROP_MESH      =   (FLAG_REMOVE_CHILD  <<1),
    // ...
};
```

### 5.2 行尾 `///<` 风格已废弃

枚举值同样使用三行前置块注释，不再使用行尾 `///<`：

```cpp
enum    NodeFlag
{
    /// <summary>
    /// 添加子节点标志
    /// </summary>
    FLAG_ADD_CHILD      =   ((FE::FLAG_LAST)    <<0),
    /// <summary>
    /// 移除子节点标志
    /// </summary>
    FLAG_REMOVE_CHILD   =   ((FLAG_ADD_CHILD)   <<1),
    /// <summary>
    /// 几何体变化
    /// </summary>
    FLAG_PROP_MESH      =   (FLAG_REMOVE_CHILD  <<1),
};
```

## 6. 文件级注释（可选）

```cpp
#pragma     once

/// <summary>
/// FENode: 场景图节点基类
/// 负责维护本地/世界变换、父子关系、组件列表、材质和几何体挂载
/// 属于 FE 命名空间, 由 FENodeTree 统一管理顶层节点
/// </summary>

#include    <cstddef>
// ...
```

项目内现有头文件 **不强制文件级 summary**，但新文件建议加。

## 7. 注释覆盖清单

格式化时按此清单检查，**全部打勾才算完成**：

- [ ] 所有 `public` 函数 → `<summary>` + `<param>`（若有参数）+ `<returns>`（若非 void）
- [ ] 所有 `protected` 函数 → 同上
- [ ] 所有 `virtual` / `override` 函数 → 同上（override 可加"覆写基类 XXX"说明）
- [ ] 所有 `protected` 成员变量 → 有注释（前置 `/// <summary>` 块，不用行尾 `///<`）
- [ ] 所有 `private` 成员变量 → 有注释（同上）
- [ ] 所有 `enum` 类型 → 有 summary，每个 enum value 有说明
- [ ] 所有 `public enum` → 每个成员有说明
- [ ] 所有 `<summary>` 均为三行格式，文件中不存在单行 `<summary>...</summary>`

## 8. 不要做的事

- ❌ 不要用 `//` 代替 `///`
- ❌ 不要把 `/// <summary>` 写成 `///<summary>`（少空格）
- ❌ 不要写单行 `<summary>说明</summary>`，一律展开为三行格式
- ❌ 不要把 `<param>` 写成 `<parameter>`（拼写要对）
- ❌ 不要在 XML 标签中用中文之外的非 ASCII 字符（中文内容没问题）
- ❌ 不要给空的 `<param name="X"></param>` 留空，**一定补内容**
- ❌ 不要用行尾 `///<` 注释成员变量，统一改成上一行前置 `/// <summary>` 块注释
- ❌ 不要在同一文件中混用前置块注释与行尾注释描述成员变量
- ❌ 不要删掉已有的有效注释，只补齐
