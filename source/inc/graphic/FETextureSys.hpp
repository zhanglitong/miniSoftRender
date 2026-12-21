#pragma     once

#include    <cstring>
#include    <functional>
#include    <unordered_map>
#include    <vector>
#include    "FETexture.h"
#include    "FECmdPool.h"
#include    "../FEObject.h"
#include    "../FEFormatHelper.hpp"
#include    "../FEObjectsTemplate.hpp"

namespace   FE
{
    class   FEDevice;
    /// <summary>
    /// 纹理分组键: 格式 + 尺寸 + mip 级数 + 层数 + 是否 3D。
    /// 同一个键即同一分组(键本身即身份, 不是哈希, 不存在碰撞)。
    /// 各字段以位域声明, 合计 64 位, 整体可按 uint64 比较与哈希。
    /// cubemap 固定按 6 层入键(layers == 6)
    /// </summary>
    class   FE_API  FETextureKey
    {
    public:
        /// <summary>
        /// 单边像素上限(宽高字段各 16 位; 超出视为异常数据, 拒绝登记)
        /// </summary>
        static  constexpr   uint32  kMaxDim     =   0xFFFF;
        /// <summary>
        /// 层数上限(键字段 12 位)
        /// </summary>
        static  constexpr   uint32  kMaxLayers  =   0x0FFF;
        /// <summary>
        /// 格式字段上限(键字段 11 位, 当前 FEFormat 取值均在其内)
        /// </summary>
        static  constexpr   uint32  kMaxFormat  =   0x07FF;
        /// <summary>
        /// mip 级数上限(键字段 8 位)
        /// </summary>
        static  constexpr   uint32  kMaxMips    =   0xFF;
    public:
        /// <summary>
        /// 由格式、尺寸、mip、层数与 3D 标记构造键
        /// </summary>
        /// <param name="format">像素格式</param>
        /// <param name="width">像素宽</param>
        /// <param name="height">像素高</param>
        /// <param name="mips">mip 级数(0 视为 1)</param>
        /// <param name="layers">层数(0 视为 1; cube 时强制 6)</param>
        /// <param name="cube">是否为 cubemap</param>
        /// <param name="volume">是否为 3D 纹理</param>
        /// <returns>打包后的键(非法输入时 !valid())</returns>
        static  FETextureKey    from(   FEFormat    format
                                       ,uint32     width
                                       ,uint32     height
                                       ,uint32     mips
                                       ,uint32     layers  =   1
                                       ,bool       cube    =   false
                                       ,bool       volume  =   false);
        /// <summary>
        /// 由纹理的创建参数构造键(cube 自动折算为 6 层)
        /// </summary>
        /// <param name="texture">纹理对象</param>
        /// <returns>打包后的键</returns>
        static  FETextureKey    from(const FETexture& texture);
        /// <summary>
        /// 键是否有效: 格式非 FMT_NONE 且宽高与层数均非零
        /// </summary>
        bool    valid() const
        {
            return  _fields._width  != 0
                &&  _fields._height != 0
                &&  _fields._layers != 0
                &&  _fields._format != 0;
        }
        /// <summary>
        /// 取格式
        /// </summary>
        FEFormat    format() const
        {
            return  FEFormat(uint32(_fields._format));
        }
        /// <summary>
        /// 取像素宽
        /// </summary>
        uint32      width() const   {   return  uint32(_fields._width);     }
        /// <summary>
        /// 取像素高
        /// </summary>
        uint32      height() const  {   return  uint32(_fields._height);    }
        /// <summary>
        /// 取 mip 级数
        /// </summary>
        uint32      mips() const    {   return  uint32(_fields._mips);      }
        /// <summary>
        /// 取层数(cubemap 为 6)
        /// </summary>
        uint32      layers() const  {   return  uint32(_fields._layers);    }
        /// <summary>
        /// 是否为 3D 纹理
        /// </summary>
        bool        volume() const  {   return  _fields._volume != 0;       }
        /// <summary>
        /// 原始 64 位值, 用于哈希与整体比较(位域布局不对外暴露)
        /// </summary>
        uint64      value() const
        {
            uint64  bits    =   0;
            memcpy(&bits,&_fields,sizeof(bits));
            return  bits;
        }
    public:
        /// <summary>
        /// 键排序: 按 64 位值升序(等价于 宽 → 高 → 层数 → 格式 → 3D → mip 的字典序)
        /// </summary>
        bool    operator<(const FETextureKey& other) const    {   return  value() <  other.value();  }
        /// <summary>
        /// 键相等比较
        /// </summary>
        bool    operator==(const FETextureKey& other) const   {   return  value() == other.value();  }
        /// <summary>
        /// 键不等比较
        /// </summary>
        bool    operator!=(const FETextureKey& other) const   {   return  value() != other.value();  }
    private:
        /// <summary>
        /// 键字段: 低位在前依次为 mip / 3D 标记 / 格式 / 层数 / 高 / 宽,
        /// 合计 64 位且无填充, 因此整体可当做一个 uint64 使用
        /// </summary>
        struct  Fields
        {
            /// <summary>
            /// mip 级数(8 位)
            /// </summary>
            uint64  _mips   :   8;
            /// <summary>
            /// 是否 3D 纹理(1 位)
            /// </summary>
            uint64  _volume :   1;
            /// <summary>
            /// 像素格式(11 位)
            /// </summary>
            uint64  _format :   11;
            /// <summary>
            /// 层数(12 位)
            /// </summary>
            uint64  _layers :   12;
            /// <summary>
            /// 像素高(16 位)
            /// </summary>
            uint64  _height :   16;
            /// <summary>
            /// 像素宽(16 位)
            /// </summary>
            uint64  _width  :   16;
        };
        static_assert(sizeof(Fields) == sizeof(uint64), "FETextureKey 字段总宽必须恰好为 64 位");
        /// <summary>
        /// 键字段
        /// </summary>
        Fields  _fields =   {};
    };
    /// <summary>
    /// 分组键列表
    /// </summary>
    using   FETextureKeys   =   std::vector<FETextureKey>;

    /// <summary>
    /// 组内纹理排序: 按对象 uuid 升序。
    /// 顺序只取决于对象身份, 与创建/添加先后无关, 合并出的层顺序因此稳定可复现
    /// </summary>
    constexpr   auto    TextureLessFunc = [](const TexPtr& l,const TexPtr& r)
    {
        return  l->objectId() < r->objectId();
    };
    /// <summary>
    /// 组内纹理排序函数类型
    /// </summary>
    using   TextureLess =   decltype(TextureLessFunc);

    /// <summary>
    /// 纹理数组合并选项(层顺序固定为组内 uuid 升序)
    /// </summary>
    struct  FETextureMergeOptions
    {
        /// <summary>
        /// 目标 mip 级数: 1 = 仅 level0; 0 = 组内最小级数; N = 强制 N 级
        /// </summary>
        uint32              _mips       =   1;
        /// <summary>
        /// 兼容性不满足时是否整体失败(true) 还是跳过不兼容纹理(false)
        /// </summary>
        bool                _strict     =   true;
        /// <summary>
        /// 优先走 GPU 拷贝快路径, 不可用时回退 CPU 回读
        /// </summary>
        bool                _preferGpu  =   true;
        /// <summary>
        /// 是否把产物写入管理器缓存, 复用于相同键与选项
        /// </summary>
        bool                _cache      =   true;
    };

    /// <summary>
    /// 合并产物
    /// </summary>
    struct  FETextureArray
    {
        /// <summary>
        /// 合并出的数组纹理(_array = true, _layers = 层数)
        /// </summary>
        TexPtr          _texture;
        /// <summary>
        /// 层到源纹理的映射(紧凑排列, 无空槽)
        /// </summary>
        TexPtrs         _layers;
        /// <summary>
        /// 分组键
        /// </summary>
        FETextureKey    _key;
        /// <summary>
        /// 实际 mip 级数
        /// </summary>
        uint32          _mips       =   1;
        /// <summary>
        /// 目标像素字节
        /// </summary>
        uint64          _bytes      =   0;
        /// <summary>
        /// 被跳过的纹理数(_strict == false 时可能非零)
        /// </summary>
        uint32          _skipped    =   0;
    };
    /// <summary>
    /// 合并产物列表
    /// </summary>
    using   FETextureArrays =   std::vector<FETextureArray>;

    DEFINE_CLASS_UUID(FETextureGroup,"{6A2F9C41-3E57-4C0B-9C1D-2B7E5D8A4F10}");

    /// <summary>
    /// 同键纹理分组: 本身即纹理容器(FEObjectsTemplate, 按 uuid 有序),
    /// 槽位/下标即容器下标; 另负责把组内纹理合并转换成一张 2D 数组纹理
    /// </summary>
    class   FE_API  FETextureGroup
        :public FEObject
        ,public FEObjectsTemplate<TexPtr, TextureLess>
    {
        IMPLEMENT_CLASS_REFLECT(FETextureGroup)
    public:
        /// <summary>
        /// 构造分组
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="key">分组键</param>
        FETextureGroup(FEContext& ctx,const FETextureKey& key);
        /// <summary>
        /// 取分组键
        /// </summary>
        const   FETextureKey&   key() const
        {
            return  _key;
        }
        /// <summary>
        /// 组内纹理数(即容器元素数, 下标即数组层索引)
        /// </summary>
        uint32      liveCount() const   {   return  uint32(objects().size());    }
        /// <summary>
        /// 取得指定下标的纹理, 越界返回 nullptr
        /// </summary>
        /// <param name="index">容器下标</param>
        TexPtr      textureAt(uint32 index) const;
        /// <summary>
        /// 查询纹理在组内的下标(uuid 二分), 不在组内返回无效值
        /// </summary>
        /// <param name="texture">纹理指针</param>
        /// <returns>下标, 不在组内返回 kInvalidIndex</returns>
        uint32      indexOf(const FETexture* texture) const;
        /// <summary>
        /// 变更版本号: 增删后自增, 合并缓存据此判断是否过期
        /// </summary>
        uint64      revision() const    {   return  _version;   }
        /// <summary>
        /// 组内纹理占用字节估算(按格式、尺寸与 mip 级数, 不含对齐填充)
        /// </summary>
        uint64      bytes() const;
        /// <summary>
        /// 可参与数组合并的纹理数(cube/多层纹理不计入)
        /// </summary>
        uint32      mergeableCount() const;
        /// <summary>
        /// 释放全部纹理并收缩容量(gc 与 clear 使用)
        /// </summary>
        void        reset();
    public:
        /// <summary>
        /// 合并转换成纹理数组: 按组内 uuid 升序把兼容纹理写入一张新建的
        /// 2D 数组纹理(_array = true, _layers = 参与合并的纹理数), 源纹理不受影响。
        /// cmd 为空时内部提交一次性拷贝并等待完成(GPU 路径), 后端不支持时回退 CPU 回读
        /// </summary>
        /// <param name="opts">合并选项</param>
        /// <param name="out">输出产物(层到源纹理的映射)</param>
        /// <param name="cmd">可选命令缓冲(GPU 快路径录制目标)</param>
        /// <returns>true 表示合并成功</returns>
        bool        toTextureArray( const   FETextureMergeOptions&  opts
                                    ,FETextureArray&                out
                                    ,CMDPtr                         cmd =   nullptr);
    protected:
        /// <summary>
        /// 容器回调: 有新纹理入组时自增版本号, 使合并缓存失效
        /// </summary>
        /// <param name="">入组的纹理</param>
        virtual void    onAddObject(TexPtr) override;
        /// <summary>
        /// 容器回调: 有纹理离组时自增版本号, 使合并缓存失效
        /// </summary>
        /// <param name="">离组的纹理</param>
        virtual void    onRemoveObject(TexPtr) override;
    private:
        /// <summary>
        /// 取设备(为空时合并失败)
        /// </summary>
        FEDevice*   device() const;
        /// <summary>
        /// GPU 快路径逐层拷贝: cmd 为空时内部提交一次性命令并等待完成
        /// </summary>
        /// <param name="layers">按层顺序排列的源纹理</param>
        /// <param name="dst">目标数组纹理</param>
        /// <param name="mips">拷贝的 mip 级数</param>
        /// <param name="cmd">可选命令缓冲</param>
        /// <returns>true 表示拷贝命令全部录制并提交成功</returns>
        bool        copyLayersByGpu(const TexPtrs& layers,TexPtr dst,uint32 mips,CMDPtr cmd);
        /// <summary>
        /// CPU 回退路径: 逐层回读 level0 后一次性上传(仅支持单 mip)
        /// </summary>
        /// <param name="layers">按层顺序排列的源纹理</param>
        /// <param name="dst">目标数组纹理</param>
        /// <param name="mips">请求的 mip 级数(>1 直接失败)</param>
        /// <returns>true 表示上传成功</returns>
        bool        copyLayersByCpu(const TexPtrs& layers,TexPtr dst,uint32 mips);
    private:
        /// <summary>
        /// 无效下标
        /// </summary>
        static  constexpr   uint32  kInvalidIndex   =   0xFFFFFFFF;
        /// <summary>
        /// 分组键
        /// </summary>
        FETextureKey    _key;
        /// <summary>
        /// 变更版本号
        /// </summary>
        uint64          _version    =   0;
    };

    /// <summary>
    /// 分组智能指针
    /// </summary>
    using   TextureGroupPtr     =   SharedPtr<FETextureGroup>;
    /// <summary>
    /// 分组指针列表
    /// </summary>
    using   TextureGroupPtrs    =   std::vector<TextureGroupPtr>;

    /// <summary>
    /// 分组排序: 按键的打包值比较, 与 FEObjectsTemplate 的有序语义一致
    /// </summary>
    constexpr   auto    TextureGroupLessFunc = [](const TextureGroupPtr& l,const TextureGroupPtr& r)
    {
        return  l->key().value() < r->key().value();
    };
    /// <summary>
    /// 分组排序函数类型
    /// </summary>
    using   TextureGroupLess =   decltype(TextureGroupLessFunc);

    /// <summary>
    /// 纹理描述符索引表(descriptor index / bindless):
    /// 为纹理在全局描述符数组中分配一个稳定索引,材质参数表只保存该索引,
    /// 着色器按索引从描述符数组取样;同一纹理被多个材质引用时共享索引并计数,
    /// 索引 0 表示无效(着色器按 0 号槽位的默认白图取样)
    /// </summary>
    class   FE_API  FETextureTable
    {
    public:
        /// <summary>
        /// 单条登记项
        /// </summary>
        struct  Entry
        {
            /// <summary>
            /// 登记的纹理(失效后置空)
            /// </summary>
            TexPtr  _texture;
            /// <summary>
            /// 持有该索引的材质数量(归零后索引归还设备)
            /// </summary>
            uint32  _refs       =   0;
        };
    public:
        /// <summary>
        /// 构造索引表
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FETextureTable(FEContext& ctx);
        /// <summary>
        /// 析构:注销全部纹理重建通知
        /// </summary>
        virtual ~FETextureTable();
        /// <summary>
        /// 取得纹理的描述符索引:同一纹理幂等返回原索引,引用计数 +1
        /// </summary>
        /// <param name="texture">纹理</param>
        /// <returns>描述符索引,纹理为空或后端不支持时返回 0</returns>
        uint32      acquire(const TexPtr& texture);
        /// <summary>
        /// 归还描述符索引:引用计数归零后归还设备,该索引可被后续纹理复用
        /// </summary>
        /// <param name="index">描述符索引</param>
        /// <returns>true 表示归还成功</returns>
        bool        release(uint32 index);
        /// <summary>
        /// 索引当前是否有效
        /// </summary>
        /// <param name="index">描述符索引</param>
        bool        valid(uint32 index) const;
        /// <summary>
        /// 按索引取纹理
        /// </summary>
        /// <param name="index">描述符索引</param>
        /// <returns>纹理,失效时为 nullptr</returns>
        TexPtr      texture(uint32 index) const;
        /// <summary>
        /// 查询纹理已分配的索引
        /// </summary>
        /// <param name="texture">纹理指针</param>
        /// <returns>描述符索引,未登记返回 0</returns>
        uint32      indexOf(const FETexture* texture) const;
        /// <summary>
        /// 登记项数量
        /// </summary>
        uint32      count() const   {   return  uint32(_entries.size());    }
        /// <summary>
        /// 清空全部登记项
        /// </summary>
        void        clear();
    private:
        /// <summary>
        /// 引擎上下文
        /// </summary>
        FEContext&  _ctx;
        /// <summary>
        /// 登记项表:键为设备分配的描述符索引
        /// </summary>
        std::unordered_map<uint32,Entry>    _entries;
        /// <summary>
        /// 纹理指针到描述符索引的反向索引
        /// </summary>
        std::unordered_map<const FETexture*,uint32> _lookup;
    };

    /// <summary>
    /// 纹理管理器: 按 (格式, 宽, 高) 维护互相隔离的分组数组,
    /// 分组容器复用 FEObjectsTemplate 的有序增删查与生命周期回调;
    /// 另建纹理指针到分组键的反向索引, 保证纹理查找为常数复杂度
    /// </summary>
    class   FE_API  FETextureSys
        :public FEObjectsTemplate<TextureGroupPtr, TextureGroupLess>
    {
    public:
        /// <summary>
        /// 纹理指针到所属分组键的索引表
        /// </summary>
        using   TexRefs =   std::unordered_map<const FETexture*,uint64>;
        /// <summary>
        /// 合并缓存键: 分组键 + mip + 版本号 + 严格模式
        /// </summary>
        struct  MergeCacheKey
        {
            /// <summary>
            /// 分组键的打包值
            /// </summary>
            uint64  _groupKey   =   0;
            /// <summary>
            /// 分组版本号
            /// </summary>
            uint64  _version    =   0;
            /// <summary>
            /// 目标 mip 级数
            /// </summary>
            uint32  _mips       =   1;
            /// <summary>
            /// 是否严格模式(严格与非严格的产物不同, 必须分开缓存)
            /// </summary>
            uint8   _strict     =   1;
            /// <summary>
            /// 合并缓存键相等比较
            /// </summary>
            bool    operator==(const MergeCacheKey& other) const
            {
                return  _groupKey   ==  other._groupKey
                    &&  _version    ==  other._version
                    &&  _mips       ==  other._mips
                    &&  _strict     ==  other._strict;
            }
        };
        /// <summary>
        /// 合并缓存键哈希
        /// </summary>
        struct  MergeCacheKeyHash
        {
            /// <summary>
            /// 计算缓存键哈希
            /// </summary>
            /// <param name="key">缓存键</param>
            /// <returns>哈希值</returns>
            size_t  operator()(const MergeCacheKey& key) const
            {
                size_t  h   =   std::hash<uint64>()(key._groupKey);
                h   ^=  std::hash<uint64>()(key._version)   + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
                h   ^=  std::hash<uint32>()(key._mips)      + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
                h   ^=  std::hash<uint32>()(key._strict)    + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
                return  h;
            }
        };
        /// <summary>
        /// 合并缓存表
        /// </summary>
        using   MergeCache  =   std::unordered_map<MergeCacheKey,FETextureArray,MergeCacheKeyHash>;
    public:
        /// <summary>
        /// 构造管理器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FETextureSys(FEContext& ctx);
        /// <summary>
        /// 管理器不可拷贝: 反向索引与分组必须一一对应
        /// </summary>
        FETextureSys(const FETextureSys&)   =   delete;
        /// <summary>
        /// 管理器不可拷贝赋值
        /// </summary>
        FETextureSys&   operator=(const FETextureSys&)  =   delete;
        /// <summary>
        /// 析构: 释放全部分组(纹理若仍被外部持有则继续存活)
        /// </summary>
        virtual ~FETextureSys();
    public:
        /// <summary>
        /// 添加纹理: 按格式与尺寸路由到对应分组(组内按 uuid 排序), 已登记则幂等返回 0
        /// </summary>
        /// <param name="texture">待添加的纹理</param>
        /// <param name="index">可选输出: 加入后的组内下标</param>
        /// <returns>1 表示新增, 0 表示已存在或键非法</returns>
        size_t      addTexture(const TexPtr& texture,uint32* index = nullptr);
        /// <summary>
        /// 批量添加纹理
        /// </summary>
        /// <param name="textures">待添加的纹理列表</param>
        /// <returns>实际新增数量</returns>
        size_t      addTextures(const TexPtrs& textures);
        /// <summary>
        /// 移除纹理: 容器按 uuid 顺序重排, 组内清空时同调用内回收分组
        /// </summary>
        /// <param name="texture">待移除的纹理</param>
        /// <returns>1 表示移除成功, 0 表示未登记</returns>
        size_t      removeTexture(const TexPtr& texture);
        /// <summary>
        /// 批量移除纹理
        /// </summary>
        /// <param name="textures">待移除的纹理列表</param>
        /// <returns>实际移除数量</returns>
        size_t      removeTextures(const TexPtrs& textures);
        /// <summary>
        /// 按纹理指针查询(常数复杂度)
        /// </summary>
        /// <param name="texture">纹理指针</param>
        /// <returns>已登记时返回该纹理, 否则返回 nullptr</returns>
        TexPtr      query(const FETexture* texture) const;
        /// <summary>
        /// 按键查询分组(对数复杂度)
        /// </summary>
        /// <param name="key">分组键</param>
        /// <returns>分组对象, 不存在返回 nullptr</returns>
        TextureGroupPtr group(const FETextureKey& key) const;
        /// <summary>
        /// 按创建参数查询分组(对数复杂度)
        /// </summary>
        /// <param name="format">像素格式</param>
        /// <param name="width">像素宽</param>
        /// <param name="height">像素高</param>
        /// <param name="mips">mip 级数(0 视为 1)</param>
        /// <param name="layers">层数(0 视为 1; cube 时强制 6)</param>
        /// <param name="cube">是否为 cubemap</param>
        /// <param name="volume">是否为 3D 纹理</param>
        TextureGroupPtr group(  FEFormat    format
                               ,uint32     width
                               ,uint32     height
                               ,uint32     mips
                               ,uint32     layers  =   1
                               ,bool       cube    =   false
                               ,bool       volume  =   false) const;
        /// <summary>
        /// 全部分组(按键升序), 供分组遍历
        /// </summary>
        const   TextureGroupPtrs&   groups() const
        {
            return  _objects;
        }
        /// <summary>
        /// 分组数量
        /// </summary>
        uint32      groupCount() const  {   return  uint32(_objects.size());    }
        /// <summary>
        /// 已登记纹理数量(有符号, 便于发现计数异常)
        /// </summary>
        int32       textureCount() const    {   return  _textureCount;  }
        /// <summary>
        /// 因键非法被拒绝的纹理数量
        /// </summary>
        int32       rejectedCount() const   {   return  _rejected;      }
        /// <summary>
        /// 全部已登记纹理的像素字节估算
        /// </summary>
        uint64      bytes() const;
        /// <summary>
        /// 释放全部分组(不会 destroy 仍被外部持有的纹理)
        /// </summary>
        void        clearTextures();
        /// <summary>
        /// 回收: 清理空分组、过期合并缓存, 并收缩容量
        /// </summary>
        void        gc();
    public:
        /// <summary>
        /// 合并单个分组(带缓存): 委托分组的 toTextureArray, 产物按
        /// 「分组键 + 选项 + 分组版本号」缓存, 分组增删后旧产物自动失效
        /// </summary>
        /// <param name="key">分组键</param>
        /// <param name="opts">合并选项</param>
        /// <param name="out">输出产物</param>
        /// <param name="cmd">可选命令缓冲(GPU 快路径录制目标)</param>
        /// <returns>true 表示合并成功</returns>
        bool        mergeGroup(  const FETextureKey&             key
                                ,const FETextureMergeOptions&    opts
                                ,FETextureArray&                 out
                                ,CMDPtr                          cmd =   nullptr);
        /// <summary>
        /// 批量合并分组
        /// </summary>
        /// <param name="keys">分组键列表</param>
        /// <param name="opts">合并选项</param>
        /// <param name="outs">输出产物列表(已存在的项会被清空后重填)</param>
        /// <param name="cmd">可选命令缓冲</param>
        /// <returns>实际合并成功的分组数</returns>
        size_t      mergeGroups(const FETextureKeys&            keys
                                ,const FETextureMergeOptions&   opts
                                ,FETextureArrays&               outs
                                ,CMDPtr                         cmd =   nullptr);
        /// <summary>
        /// 释放某分组的全部合并缓存
        /// </summary>
        /// <param name="key">分组键</param>
        /// <returns>被释放的缓存项数</returns>
        size_t      releaseMerged(const FETextureKey& key);
    public:
        /// <summary>
        /// 覆写: 相同键的分组合并进已有分组, 不自建重复项
        /// </summary>
        virtual size_t  addObject(const TextureGroupPtr& object) override;
        /// <summary>
        /// 覆写: 批量加入分组, 同键合并
        /// </summary>
        virtual size_t  addObjects(const TextureGroupPtrs& objects) override;
        /// <summary>
        /// 覆写: 移除分组并同步反向索引
        /// </summary>
        virtual size_t  removeObject(const TextureGroupPtr& object) override;
        /// <summary>
        /// 覆写: 清空所有分组并同步反向索引与缓存
        /// </summary>
        virtual void    clearObjects() override;
    protected:
        /// <summary>
        /// 分组加入通知
        /// </summary>
        virtual void    onAddObject(TextureGroupPtr object) override;
        /// <summary>
        /// 分组移除通知
        /// </summary>
        virtual void    onRemoveObject(TextureGroupPtr object) override;
    private:
        /// <summary>
        /// 按打包值查找分组(二分, 对数复杂度)
        /// </summary>
        /// <param name="keyValue">分组键的打包值</param>
        /// <returns>分组对象, 不存在返回 nullptr</returns>
        TextureGroupPtr groupByValue(uint64 keyValue) const;
        /// <summary>
        /// 从缓存中摘除指定键的产物
        /// </summary>
        /// <param name="keyValue">分组键的打包值</param>
        /// <returns>被摘除的缓存项数</returns>
        size_t      dropCache(uint64 keyValue);
    private:
        /// <summary>
        /// 引擎上下文
        /// </summary>
        FEContext&  _ctx;
        /// <summary>
        /// 纹理指针到所属分组键的反向索引
        /// </summary>
        TexRefs     _texRefs;
        /// <summary>
        /// 合并产物缓存(键含分组版本号, 分组增删即失效)
        /// </summary>
        MergeCache  _mergeCache;
        /// <summary>
        /// 已登记纹理数
        /// </summary>
        int32       _textureCount   =   0;
        /// <summary>
        /// 键非法被拒绝的纹理数
        /// </summary>
        int32       _rejected       =   0;
    };

    /// <summary>
    /// 纹理管理器智能指针别名
    /// </summary>
    using   TextureSysPtr   =   SharedPtr<FETextureSys>;
}
