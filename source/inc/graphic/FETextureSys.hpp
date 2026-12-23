#pragma     once

#include    <cstring>
#include    <mutex>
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
    /// 纹理类型: 第一层分组依据, 对应 shader 侧采样器类型
    /// (sampler2D / sampler3D / samplerCube / sampler2DMS)与各自的描述符索引空间,
    /// 只由视图维度与采样数决定, 与格式/尺寸/mip 无关; 2D 数组纹理归入 2D
    /// </summary>
    enum    FETextureType : uint8
    {
        /// <summary>
        /// 2D 纹理(含多层的 2D 数组纹理)
        /// </summary>
        TEX_2D          =   0,
        /// <summary>
        /// 3D 体积纹理(层是体素切片, 语义不同于 2D 数组层)
        /// </summary>
        TEX_3D          =   1,
        /// <summary>
        /// cubemap(6 面)
        /// </summary>
        TEX_CUBE        =   2,
        /// <summary>
        /// 多采样 2D 纹理(MSAA)
        /// </summary>
        TEX_2D_MS       =   3,
        /// <summary>
        /// 类型数量(桶数量)
        /// </summary>
        TEX_TYPE_MAX    =   4
    };
    /// <summary>
    /// 由创建参数判定纹理类型: 只由视图维度与采样数决定, 与格式/尺寸无关
    /// </summary>
    /// <param name="info">纹理创建参数</param>
    /// <returns>纹理类型</returns>
    extern  FE_API  FETextureType   textureTypeOf(const FETexture::CreateInfo& info);
    /// <summary>
    /// 判定纹理对象所属类型
    /// </summary>
    /// <param name="texture">纹理对象</param>
    /// <returns>纹理类型</returns>
    extern  FE_API  FETextureType   textureTypeOf(const FETexture& texture);
    /// <summary>
    /// 纹理分组键: 格式 + 尺寸 + mip 级数 + 层数 + 是否 3D。
    /// 类型桶内的第二层键, 只在同一纹理类型内比较, 键相同即归入同一分组。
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
        static  FETextureKey    from(   FEFormat   format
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
    /// 组内纹理排序: 按对象 uuid 升序。
    /// 顺序只取决于对象身份, 与创建/添加先后无关
    /// </summary>
    constexpr   auto    TextureLessFunc = [](const TexPtr& l,const TexPtr& r)
    {
        return  l->objectId() < r->objectId();
    };
    /// <summary>
    /// 组内纹理排序函数类型
    /// </summary>
    using   TextureLess =   decltype(TextureLessFunc);

    DEFINE_CLASS_UUID(FETextureGroup,"{6A2F9C41-3E57-4C0B-9C1D-2B7E5D8A4F10}");

    /// <summary>
    /// 同类型同键的纹理分组: 本身即纹理容器(FEObjectsTemplate, 按 uuid 有序),
    /// 槽位/下标即容器下标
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
        /// <param name="type">纹理类型(所属类型桶)</param>
        /// <param name="key">分组键</param>
        FETextureGroup(FEContext& ctx,FETextureType type,const FETextureKey& key);
        /// <summary>
        /// 取纹理类型
        /// </summary>
        /// <returns>纹理类型</returns>
        FETextureType   type() const
        {
            return  _type;
        }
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
        /// 组内纹理占用字节估算(按格式、尺寸与 mip 级数, 不含对齐填充)
        /// </summary>
        uint64      bytes() const;
        /// <summary>
        /// 释放全部纹理并收缩容量(gc 与 clear 使用)
        /// </summary>
        void        reset();
    private:
        /// <summary>
        /// 无效下标
        /// </summary>
        static  constexpr   uint32  kInvalidIndex   =   0xFFFFFFFF;
        /// <summary>
        /// 纹理类型(所属类型桶)
        /// </summary>
        FETextureType   _type;
        /// <summary>
        /// 分组键
        /// </summary>
        FETextureKey    _key;
    };

    /// <summary>
    /// 分组智能指针
    /// </summary>
    using   TexGrp      =   SharedPtr<FETextureGroup>;
    /// <summary>
    /// 分组指针列表
    /// </summary>
    using   TexGrps     =   std::vector<TexGrp>;

    /// <summary>
    /// 分组排序: 先按纹理类型(同类型在容器内连续, 即类型桶), 再按键的打包值比较,
    /// 与 FEObjectsTemplate 的有序语义一致
    /// </summary>
    constexpr   auto    TextureGroupLessFunc = [](const TexGrp& l,const TexGrp& r)
    {
        if (l->type() != r->type())
            return  l->type() <  r->type();
        return  l->key().value() < r->key().value();
    };
    /// <summary>
    /// 分组排序函数类型
    /// </summary>
    using   TextureGroupLess =   decltype(TextureGroupLessFunc);

    /// <summary>
    /// 设备侧纹理描述符数组(原子能力):一块 shader 端可见的纹理描述符表,
    /// 内含 capacity 个槽位,槽位由数组自身的空闲链分配与回收;
    /// 设备只提供创建/整体绑定/按槽位写入三个原子操作,不持有任何索引分配状态。
    /// 继承 FEReference 以配合 SharedPtr 的侵入式引用计数
    /// </summary>
    class   FE_API  FETexIndexs :public FEReference<uint32>
    {
    public:
        /// <summary>
        /// 析构:释放数组持有的描述符集与池
        /// </summary>
        virtual ~FETexIndexs() override {}
        /// <summary>
        /// 数组槽位总数(创建时指定,槽位 0 固定为默认白图)
        /// </summary>
        /// <returns>槽位数量</returns>
        virtual uint32      capacity() const    =   0;
        /// <summary>
        /// 数组所在的描述符集(材质绑定该 set 后,shader 按槽位索引取样)
        /// </summary>
        /// <returns>描述符集</returns>
        virtual DSet        dset() const    =   0;
        /// <summary>
        /// 从数组分配一个空闲槽位(空闲链优先,否则在末尾顺延;槽位 0 固定为默认白图)
        /// </summary>
        /// <returns>槽位号,数组占满时返回 0</returns>
        virtual uint32      alloc() const    =   0;
        /// <summary>
        /// 归还槽位:该槽位重新指向默认白图并进空闲链,可被后续分配复用
        /// </summary>
        /// <param name="slot">槽位号</param>
        virtual void        free(uint32 slot) const   =   0;
        /// <summary>
        /// 按槽位号写入纹理(内部持锁;纹理为空时该槽位指向默认白图)
        /// </summary>
        /// <param name="slot">槽位号</param>
        /// <param name="texture">目标纹理</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool        write(uint32 slot,const TexPtr& texture) const    =   0;
    };
    /// <summary>
    /// 纹理描述符数组指针
    /// </summary>
    using   TexIndexs           =   SharedPtr<FETexIndexs>;
    /// <summary>
    /// 纹理描述符数组列表(索引表按纹理类型桶各持一段)
    /// </summary>
    using   TexIndexsArray      =   std::vector<TexIndexs>;

    /// <summary>
    /// 纹理描述符槽位句柄:一次 acquire 的完整凭证(POD,可直接拷贝)。
    /// 封装所属数组段与槽位号;材质侧只取 slot() 存入 POD 参数表,
    /// 归还时传整个句柄,索引表不再靠裸槽位号反查类型桶
    /// </summary>
    struct  TexsSlot
    {
        /// <summary>
        /// 所属数组段(归还槽位时由它执行 free)
        /// </summary>
        TexIndexs       _texIndexs;
        /// <summary>
        /// FETexIndexs 中的索引(槽位号,0 表示无效)
        /// </summary>
        uint16_t        _slot;
    };

    /// <summary>
    /// 纹理描述符索引表(descriptor index / bindless):
    /// 为纹理在描述符数组中分配一个稳定索引,材质参数表只保存该索引,
    /// 着色器按索引从描述符数组取样;同一纹理被多个材质引用时共享索引并计数,
    /// 索引 0 表示无效(着色器按 0 号槽位的默认白图取样)。
    /// 索引按纹理类型分桶编码:同类型内共享同一块数组,编码为槽位号本身;
    /// 每类型桶持有数组列表,当前数组占满时上层再申请新段(本轮每类型仅单段)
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
            /// 槽位句柄(含所属数组段,归还时直接用,不再反查类型桶)
            /// </summary>
            TexsSlot    _slot;
            /// <summary>
            /// 登记的纹理(失效后置空)
            /// </summary>
            TexPtr  _texture;
            /// <summary>
            /// 持有该索引的材质数量(归零后索引归还设备)
            /// </summary>
            uint32  _refs       =   0;
        };
        /// <summary>
        /// 登记项表:键为槽位号(同类型桶内唯一)
        /// </summary>
        using   EntryMap    =   std::unordered_map<uint32,Entry>;
        /// <summary>
        /// 纹理指针到槽位句柄的反向索引
        /// </summary>
        using   LookupMap   =   std::unordered_map<const FETexture*,TexsSlot>;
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
        /// 取得纹理的槽位句柄:同一纹理幂等返回原句柄,引用计数 +1
        /// </summary>
        /// <param name="texture">纹理</param>
        /// <returns>槽位句柄,纹理为空或后端不支持时返回空句柄(slot=0)</returns>
        TexsSlot    acquire(const TexPtr& texture);
        /// <summary>
        /// 归还槽位句柄:引用计数归零后归还设备,该槽位可被后续纹理复用
        /// </summary>
        /// <param name="slot">槽位句柄</param>
        /// <returns>true 表示归还成功</returns>
        bool        release(const TexsSlot& slot);
        /// <summary>
        /// 某类型桶当前的描述符数组(材质按其 dset() 绑定;
        /// 该类型桶尚无数组时返回空指针)
        /// </summary>
        /// <param name="type">纹理类型(类型桶)</param>
        /// <returns>描述符数组</returns>
        TexIndexs   arrayOf(FETextureType type) const;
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
        /// 类型桶:该桶的数组段列表(槽位分配由数组自身的空闲链负责)
        /// </summary>
        struct  Bucket
        {
            /// <summary>
            /// 该类型桶的数组段(当前单段;占满时再追加新段)
            /// </summary>
            TexIndexsArray      _arrays =   {};
        };
        /// <summary>
        /// 懒创建类型桶的第一段描述符数组(设备不支持时返回 false)
        /// </summary>
        /// <param name="type">纹理类型(类型桶)</param>
        /// <returns>该桶的当前数组,无可用数组时返回 nullptr</returns>
        TexIndexs   ensureBucket(FETextureType type);
    private:
        /// <summary>
        /// 引擎上下文
        /// </summary>
        FEContext&  _ctx;
        /// <summary>
        /// 按纹理类型划分的类型桶(每桶一段描述符数组)
        /// </summary>
        Bucket      _buckets[TEX_TYPE_MAX]  =   {};
        /// <summary>
        /// 登记项表:键为槽位号,值为槽位句柄+纹理+引用计数
        /// </summary>
        EntryMap    _entries;
        /// <summary>
        /// 纹理指针到槽位句柄的反向索引(acquire 幂等去重用)
        /// </summary>
        LookupMap   _lookup;
        /// <summary>
        /// 索引表读写串行锁(槽位分配与纹理重建通知回调可能并发进入)
        /// </summary>
        Mutex       _mutex;
    };

    /// <summary>
    /// 纹理管理器: 两级分组。
    /// 第一级按纹理类型(2D/3D/CUBE/MS)划分类型桶, 同类型在容器内连续存放;
    /// 第二级在类型桶内按 (格式, 宽, 高, mip, 层数) 键分组。
    /// 分组容器复用 FEObjectsTemplate 的有序增删查与生命周期回调;
    /// 另建纹理指针到 (类型, 键) 的反向索引, 保证纹理查找为常数复杂度
    /// </summary>
    class   FE_API  FETextureSys
        :public FEObjectsTemplate<TexGrp, TextureGroupLess>
    {
    public:
        /// <summary>
        /// 纹理所属分组的位置: 类型桶 + 桶内分组键
        /// </summary>
        struct  GroupRef
        {
            /// <summary>
            /// 所属类型桶
            /// </summary>
            FETextureType   _type   =   TEX_2D;
            /// <summary>
            /// 桶内分组键的打包值
            /// </summary>
            uint64          _key    =   0;
        };
        /// <summary>
        /// 纹理指针到所属分组位置的索引表
        /// </summary>
        using   TexRefs =   std::unordered_map<const FETexture*,GroupRef>;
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
        /// 添加纹理: 先按纹理类型入桶, 再按格式与尺寸路由到桶内分组
        /// (组内按 uuid 排序), 已登记则幂等返回 0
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
        /// 在指定类型桶内按键查询分组(对数复杂度)
        /// </summary>
        /// <param name="type">纹理类型(类型桶)</param>
        /// <param name="key">分组键</param>
        /// <returns>分组对象, 不存在返回 nullptr</returns>
        TexGrp      group(FETextureType type,const FETextureKey& key) const;
        /// <summary>
        /// 按创建参数查询分组(对数复杂度): 类型由 cube/volume 参数决定
        /// </summary>
        /// <param name="format">像素格式</param>
        /// <param name="width">像素宽</param>
        /// <param name="height">像素高</param>
        /// <param name="mips">mip 级数(0 视为 1)</param>
        /// <param name="layers">层数(0 视为 1; cube 时强制 6)</param>
        /// <param name="cube">是否为 cubemap</param>
        /// <param name="volume">是否为 3D 纹理</param>
        TexGrp      group(  FEFormat    format
                            ,uint32     width
                            ,uint32     height
                            ,uint32     mips
                            ,uint32     layers  =   1
                            ,bool       cube    =   false
                            ,bool       volume  =   false) const;
        /// <summary>
        /// 全部分组(先按类型、再按键升序), 供分组遍历
        /// </summary>
        const   TexGrps&   groups() const
        {
            return  _objects;
        }
        /// <summary>
        /// 指定类型桶内的分组(按键升序, 容器内连续一段):
        /// 桶即 shader 侧一份 samplerXxx[] 描述符数组的候选集合
        /// </summary>
        /// <param name="type">纹理类型</param>
        /// <returns>该类型下的分组列表(按容器顺序拷贝)</returns>
        TexGrps    groups(FETextureType type) const;
        /// <summary>
        /// 分组数量
        /// </summary>
        uint32      groupCount() const  {   return  uint32(_objects.size());    }
        /// <summary>
        /// 指定类型桶内的分组数量
        /// </summary>
        /// <param name="type">纹理类型</param>
        /// <returns>该类型下的分组数</returns>
        uint32      groupCount(FETextureType type) const;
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
        /// 回收: 清理空分组并收缩容量
        /// </summary>
        void        gc();
    public:
        /// <summary>
        /// 覆写: 相同键的分组合并进已有分组, 不自建重复项
        /// </summary>
        virtual size_t  addObject(const TexGrp& object) override;
        /// <summary>
        /// 覆写: 批量加入分组, 同键合并
        /// </summary>
        virtual size_t  addObjects(const TexGrps& objects) override;
        /// <summary>
        /// 覆写: 移除分组并同步反向索引
        /// </summary>
        virtual size_t  removeObject(const TexGrp& object) override;
        /// <summary>
        /// 覆写: 清空所有分组并同步反向索引
        /// </summary>
        virtual void    clearObjects() override;
    protected:
        /// <summary>
        /// 分组加入通知
        /// </summary>
        virtual void    onAddObject(TexGrp object) override;
    private:
        /// <summary>
        /// 在指定类型桶内按打包值查找分组(二分, 对数复杂度)
        /// </summary>
        /// <param name="type">纹理类型(类型桶)</param>
        /// <param name="keyValue">分组键的打包值</param>
        /// <returns>分组对象, 不存在返回 nullptr</returns>
        TexGrp          groupByValue(FETextureType type,uint64 keyValue) const;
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
