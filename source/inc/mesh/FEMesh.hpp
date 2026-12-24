#pragma     once

#include    <type_traits>
#include    <functional>
#include    <unordered_map>
#include    "../FEObject.h"
#include    "../FEBuffer.hpp"
#include    "../FEUserObject.hpp"
#include    "../FEObjectHelper.hpp"
#include    "../FEPickup.hpp"
#include    "../FEColor.hpp"
#include    "../FEFactory.hpp"

#include    "../graphic/FECmdDraw.h"
#include    "FEDrawArray.hpp"
#include    "FEDrawElementUint8.hpp"
#include    "FEDrawElementUint16.hpp"
#include    "FEDrawElementUint32.hpp"

#include    "FEAttribute.hpp"
#include    "FEAttribyteBuffer.hpp"
#include    "../FEMd5Key.hpp"
namespace   FE
{
    class   FEGeometry;
    class   FEMesh;
    /// <summary>
    /// 根据 mesh 信息 生成的唯一类型key
    /// 大小必须是8字节
    /// </summary>
    struct  FE_API  MeshKey
    {
        /// <summary>
        /// 有哪些槽
        /// </summary>
        InputSlotBits   _slotBits   =   InputSlotBits();
        /// <summary>
        /// 绘制类型
        /// </summary>
        EDrawType       _drawType   =   DRAW_ARRAY;
        /// <summary>
        /// 图元类型 _primitive + _drawType + _slotBits 决定类型
        /// </summary>
        EPrimitive      _primitive  =   PRI_POINTS;
        /// <summary>
        /// 属性格式签名:槽位相同但顶点格式不同的网格(如 point 与 point565)
        /// 必须分到不同工厂,否则会复用同一份交错顶点布局,导致数据错位
        /// </summary>
        uint16          _fmtSig     =   0;
    public:
        /// <summary>
        /// 生成Key
        /// </summary>
        /// <returns>由槽位/绘制类型/图元类型/格式签名拼成的 64 位 key</returns>
        uint64  value() const
        {
            return    (static_cast<uint64_t>(_slotBits.data()))
                    | (static_cast<uint64_t>(_drawType)  << 32)
                    | (static_cast<uint64_t>(_primitive) << 40)
                    | (static_cast<uint64_t>(_fmtSig)    << 48);
        }
        /// <summary>
        /// 从一个 key中萃取对应值
        /// </summary>
        /// <param name="value">64 位 key</param>
        void    setValue(uint64 value)
        {
            _slotBits   =   static_cast<uint32_t>(value & 0xFFFFFFFFULL);
            _drawType   =   EDrawType(static_cast<uint8_t>((value >> 32) & 0xFFULL));
            _primitive  =   EPrimitive(static_cast<uint8_t>((value >> 40) & 0xFFULL));
            _fmtSig     =   static_cast<uint16_t>((value >> 48) & 0xFFFFULL);
        }
    };

    /// <summary>
    /// 网格智能指针别名
    /// </summary>
    using   Mesh        =   SharedPtr<FEMesh>;
    /// <summary>
    /// 网格智能指针列表
    /// </summary>
    using   Meshs       =   TVector<Mesh>;

    /// <summary>
    /// 一个属性对应一个缓冲区，例如位置属性，对应一个FEMeshBuffer
    /// 采用独立属性缓冲区方式
    /// 也支持交错缓冲区方式(即给属性一个符合值)
    /// </summary>
    DEFINE_CLASS_UUID(FEMesh,"{5D2E9492-6AE3-451F-9539-E44CF817C351}");
    class   FE_API  FEMesh :public FEObject,public FECountGuard<FEMesh>
    {
        IMPLEMENT_CLASS_REFLECT(FEMesh)
    public:
        using   AttrBuffers =   std::vector<FEAttribyteBuffer> ;
    public:
        /// <summary>
        /// 构造网格对象
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        FEMesh(FEContext& ctx);
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源网格</param>
        FEMesh(const FEMesh& other);
        /// <summary>
        /// 析构
        /// </summary>
        virtual ~FEMesh();
        /// <summary>
        /// 获取所有图元数据
        /// </summary>
        /// <returns>图元列表</returns>
        const   auto&   primitives() const
        {
            return  _primitives;
        }
        /// <summary>
        /// 设置图元数据
        /// </summary>
        /// <param name="data">新的图元列表</param>
        /// <returns>自身引用</returns>
        inline  auto&   setPrimitives(const Primitives& data)
        {
            _primitives  =   data;
            invalidateFingerprint();
            return  *this;
        }
        /// <summary>
        /// 汇总所有属性缓冲的输入槽位
        /// </summary>
        /// <returns>槽位标志位集合</returns>
        InputSlotBits   slotBits() const
        {
            InputSlotBits   result;
            for (auto& var: _buffers)
                result.addFlag(var.attr().slot());
            return  result;
        }
        /// <summary>
        /// 获取属性缓冲列表(只读)
        /// </summary>
        /// <returns>属性缓冲列表</returns>
        const   auto&   buffers() const
        {
            return  _buffers;
        }
        /// <summary>
        /// 获取属性缓冲列表(可写),修改后指纹失效
        /// </summary>
        /// <returns>属性缓冲列表</returns>
        inline  auto&   buffers()
        {
            invalidateFingerprint();
            return  _buffers;
        }
        /// <summary>
        /// 获取，有可能返回nullptr
        /// </summary>
        /// <param name="attr">属性标识(按槽位匹配)</param>
        /// <returns>匹配的属性缓冲区指针,未找到返回 nullptr</returns>
        FEAttribyteBuffer*   get(FEAttribute attr)
        {
            for (auto& var : _buffers)
            {
                if (var.attr().slot() == attr.slot())
                    return  &var;
            }
            return  (FEAttribyteBuffer*)nullptr;
        }
        /// <summary>
        /// 设置mesh属性 数据
        /// </summary>
        /// <typeparam name="T">顶点元素类型</typeparam>
        /// <param name="attr">属性</param>
        /// <param name="buffer">数据</param>
        template<class T>
        inline  auto&   setAttribute(FEAttribute attr,const std::vector<T>& buffer)
        {
            getOrCreate(attr).setAttr(attr).setBuffer(buffer.data(),buffer.size()*sizeof(T));
            return  *this;
        }
        /// <summary>
        /// 获取或者插入
        /// </summary>
        /// <param name="attr">属性标识</param>
        /// <returns>对应属性缓冲区引用(不存在时新建)</returns>
        inline  auto&   getOrCreate(FEAttribute attr)
        {
            invalidateFingerprint();
            auto    result  =   get(attr);
            if (result)
                return  *result;
            FEAttribyteBuffer    newBuf  =  {_ctx,nullptr,attr};
            _buffers.emplace_back(newBuf);
            return  _buffers.back();
        }

        /// <summary>
        /// 清除所有数据
        /// </summary>
        /// <returns>自身引用</returns>
        inline  auto&   clearAttributes()
        {
            _buffers.clear();
            invalidateFingerprint();
            return  *this;
        }
        /// <summary>
        /// 绑定参数化几何体(几何体必须由引用计数管理),保存时只记录几何参数与属性组合,不保存顶点数据
        /// </summary>
        /// <param name="geo">参数化几何体,nullptr表示解除绑定</param>
        /// <returns>自身引用</returns>
        FEMesh&         setGeometry(FEGeometry* geo);
        /// <summary>
        /// 获取绑定的参数化几何体,没有则返回nullptr
        /// </summary>
        /// <returns>参数化几何体指针</returns>
        FEGeometry*     geometry();
        /// <summary>
        /// 获取依赖的对象,序列化时先写几何体
        /// </summary>
        /// <param name="uSet">依赖对象集合输出</param>
        /// <returns>加入集合的对象数量</returns>
        virtual size_t  queryDepends(ObjectUSet& uSet) const override;
        /// <summary>
        /// 包围盒信息
        /// </summary>
        /// <returns>当前包围盒</returns>
        const   aabb3f& aabb() const
        {
            return  _aabb;
        }
        /// <summary>
        /// 会更新包围盒信息并返回
        /// </summary>
        /// <returns>更新后的包围盒</returns>
        const   aabb3f& updateAabb()
        {
            auto    ptr =   get(IS_VERTEX_POS);
            if (ptr)
                _aabb   =   ptr->calcAabb();
            return  _aabb;
        }
        /// <summary>
        /// 计算网格体积,仅统计三角形图元;水密且法线朝外时为正
        /// </summary>
        /// <returns>有符号体积,无可用三角形时为 0</returns>
        double  volume() const;
        /// <summary>
        /// 计算网格表面积,仅统计三角形图元
        /// </summary>
        /// <returns>表面积,无可用三角形时为 0</returns>
        double  surfaceArea() const;
        /// <summary>
        /// 内容指纹:属性数据与图元信息的 MD5 标识,首次使用时计算
        /// </summary>
        /// <returns>内容指纹</returns>
        const auto& fingerprint() const
        {
            if (_fingerprint.isNull())
                updateFingerprint();
            return  _fingerprint;
        }
        /// <summary>
        /// 是否已有有效的内容指纹
        /// </summary>
        /// <returns>true 表示指纹已计算</returns>
        bool    hasFingerprint() const
        {
            return  !_fingerprint.isNull();
        }
        /// <summary>
        /// 计算内容指纹(数据变更接口会自动置空)
        /// </summary>
        void    updateFingerprint() const;
        /// <summary>
        /// 反序列化网格复用:按内容指纹查询本次读取的网格表,
        /// 命中返回已有实例(丢弃刚解析的重复网格),未命中登记本次实例。
        /// 对象级复用,不做顶点级合并,与贴图槽位复用同一思路
        /// </summary>
        /// <param name="ctx">反序列化上下文</param>
        /// <param name="mesh">刚解析出的网格对象</param>
        /// <returns>最终使用的网格对象(可能是已有实例)</returns>
        static  Object  dedupDeserialize(FESerializeCtx& ctx,Object mesh);
        /// <summary>
        /// 把当前场景已加载的网格按内容指纹登记到反序列化上下文,
        /// 供本次解析遇到相同网格时直接复用。只登记已带指纹的网格,
        /// 避免对整棵场景的顶点数据重新做哈希
        /// </summary>
        /// <param name="ctx">反序列化上下文</param>
        /// <param name="meshes">已加载网格列表</param>
        static  void    registerDeserialize(FESerializeCtx& ctx,const Meshs& meshes);
        /// <summary>
        /// 获取mesh的所有属性组
        /// </summary>
        /// <returns>属性列表</returns>
        Attrs   inputs() const
        {
            Attrs   result;
            for (auto& var : _buffers)
            {
                result.push_back(var.attr());
            }
            return  result;
        }
        /// <summary>
        /// 计算key
        /// </summary>
        /// <param name="pri">图元(决定绘制类型与图元类型,可为 nullptr)</param>
        /// <returns>网格唯一类型 key</returns>
        auto    key(Primitive pri)   const
        {
            MeshKey key     =   {};
            key._drawType   =   pri ? pri->type()     :   DRAW_ARRAY;
            key._primitive  =   pri ? pri->primitive():   PRI_TRIANGLES;
            key._slotBits   =   slotBits();
            /// 属性格式签名:与顺序无关(异或),用于把同槽位不同格式的网格分到不同工厂
            uint32  sig     =   0;
            for (auto& var : _buffers)
            {
                const   uint32  h   =   uint32(var.attr().slot()) * 2654435761u
                                    ^   uint32(var.attr().format()) * 40503u;
                sig ^=  h * 2246822519u;
            }
            key._fmtSig     =   uint16((sig >> 16) ^ sig);
            return  key;
        }
        /// <summary>
        /// 拾取函数
        /// </summary>
        /// <param name="ray">世界空间射线</param>
        /// <param name="mat">网格到世界空间的变换矩阵</param>
        /// <param name="result">拾取结果输出</param>
        /// <returns>命中返回 true</returns>
        bool    intersect(const Ray& ray,const mat4r& mat,FEPickup& result) const;
        /// <summary>
        /// 0:error
        /// 1:drawElemtnt
        /// 2:drawArray
        /// </summary>
        /// <param name="result">输出的绘制命令</param>
        /// <param name="idx">图元下标</param>
        /// <param name="instId">实例 id</param>
        /// <returns>命令类型: 0 error, 1 drawElement, 2 drawArray</returns>
        int     drawCmd(FECmdIndex& result,uint idx,uint instId);
    protected:
        /// <summary>
        /// 非索引绘制图元的射线拾取
        /// </summary>
        /// <param name="ray">世界空间射线</param>
        /// <param name="pri">图元</param>
        /// <param name="mat">网格到世界空间的变换矩阵</param>
        /// <param name="result">拾取结果输出</param>
        /// <returns>命中返回 true</returns>
        bool    intersect(const Ray& ray, const FEDrawArray*,          const mat4r& mat, FEPickup& result);
        /// <summary>
        /// 8 位索引图元的射线拾取
        /// </summary>
        /// <param name="ray">世界空间射线</param>
        /// <param name="pri">图元</param>
        /// <param name="mat">网格到世界空间的变换矩阵</param>
        /// <param name="result">拾取结果输出</param>
        /// <returns>命中返回 true</returns>
        bool    intersect(const Ray& ray, const FEDrawElementUint8*,   const mat4r& mat, FEPickup& result);
        /// <summary>
        /// 16 位索引图元的射线拾取
        /// </summary>
        /// <param name="ray">世界空间射线</param>
        /// <param name="pri">图元</param>
        /// <param name="mat">网格到世界空间的变换矩阵</param>
        /// <param name="result">拾取结果输出</param>
        /// <returns>命中返回 true</returns>
        bool    intersect(const Ray& ray, const FEDrawElementUint16*,  const mat4r& mat, FEPickup& result);
        /// <summary>
        /// 32 位索引图元的射线拾取
        /// </summary>
        /// <param name="ray">世界空间射线</param>
        /// <param name="pri">图元</param>
        /// <param name="mat">网格到世界空间的变换矩阵</param>
        /// <param name="result">拾取结果输出</param>
        /// <returns>命中返回 true</returns>
        bool    intersect(const Ray& ray, const FEDrawElementUint32*,  const mat4r& mat, FEPickup& result);
    protected:
        /// <summary>
        /// 子类实现
        /// </summary>
        /// <param name="writer">序列化写入器</param>
        /// <param name="chk">数据头,子类可根据情况修改(flags字段)，实现一些优化处理</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void    serializeTraits(FEWriter& writer,FEChunkInf& chk ,uint version,FESerializeCtx& ctx) const override;
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        /// </summary>
        /// <param name="reader">反序列化读取器</param>
        /// <param name="chk">数据头,子类可根据chk._flags字段读取控制</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void    deserializeTraits(FEReader& reader,const FEChunkInf& chk,uint version,FESerializeCtx& ctx) override;
    protected:
        /// <summary>
        /// 数据变更后置空指纹,下次使用时重新计算
        /// </summary>
        inline  void    invalidateFingerprint()
        {
            _fingerprint    =   FEMd5Key();
        }
    protected:
        /// <summary>
        /// 包围盒信息,通过顶点属性槽计算得到
        /// </summary>
        aabb3f          _aabb;
        /// <summary>
        /// 图元列表
        /// </summary>
        Primitives      _primitives;
        /// <summary>
        /// 缓冲区数据
        /// </summary>
        AttrBuffers     _buffers;
        /// <summary>
        /// 参数化几何体,非空时保存只写几何体id与属性组合,顶点数据由加载时重建
        /// </summary>
        Object          _geometry;
        /// <summary>
        /// 内容指纹,空表示尚未计算;const 反序列化/序列化路径也需要按需计算
        /// </summary>
        mutable FEMd5Key        _fingerprint;
    };
    using   MeshPtr     =   SharedPtr<FEMesh>;

    using   MeshUSet    =   std::unordered_set<Mesh>;

    /// <summary>
    /// 网格指纹索引:按内容指纹查找已构建的网格。
    /// 只在使用时临时收集,用完随作用域释放,不保存裸指针以外的状态
    /// </summary>
    struct  FEMeshFingerprints
    {
        using   Map     =   std::unordered_map<FEMd5Key,FEMesh*>;
    public:
        /// <summary>
        /// 按指纹查询,未命中返回 nullptr
        /// </summary>
        /// <param name="key">内容指纹</param>
        /// <returns>匹配的网格指针,未命中返回 nullptr</returns>
        FEMesh* find(const FEMd5Key& key)
        {
            auto    itr =   _meshes.find(key);
            if (itr == _meshes.end())
                return  nullptr;
            return  itr->second;
        }
        /// <summary>
        /// 登记网格,同一指纹只保留首次登记的对象
        /// </summary>
        /// <param name="key">内容指纹</param>
        /// <param name="mesh">网格对象</param>
        void    insert(const FEMd5Key& key,FEMesh* mesh)
        {
            if (key.isNull() || mesh == nullptr)
                return;
            _meshes.emplace(key,mesh);
        }
    protected:
        /// <summary>
        /// 指纹到网格的映射表
        /// </summary>
        Map     _meshes;
    };
}


namespace   std
{
    /// <summary>
    /// Mesh 智能指针的哈希特化,按裸指针地址散列
    /// </summary>
    template<>
    class   hash<FE::Mesh>
    {
    public:
        /// <summary>
        /// 计算哈希值
        /// </summary>
        /// <param name="key">网格智能指针</param>
        /// <returns>哈希值</returns>
        inline  size_t operator()(const FE::Mesh& key) const noexcept
        {
            std::hash<void*>    data;
            return  data((void*)key.get());
        }
    };

    /// <summary>
    /// FEMesh 裸指针的哈希特化,按指针地址散列
    /// </summary>
    template<>
    class   hash<FE::FEMesh*>
    {
    public:
        /// <summary>
        /// 计算哈希值
        /// </summary>
        /// <param name="key">网格裸指针</param>
        /// <returns>哈希值</returns>
        inline  size_t operator()(const FE::FEMesh* key) const noexcept
        {
            std::hash<void*>    data;
            return  data((void*)key);
        }
    };
}

