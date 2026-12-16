
#include    <algorithm>
#include    <cmath>
#include    <chrono>
#include    <mutex>
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/geometry/FEGeometry.hpp"
#include    "../../inc/FEContext.hpp"

constexpr const float   constScreenThreshold    =   4;
constexpr const float   constScreenThreshold2   =   constScreenThreshold * constScreenThreshold;
constexpr const float   constDistance2          =   4;

namespace   FE
{
    FEMesh::FEMesh(FEContext& ctx)
        :FEObject(ctx)
    {
        /// 资源统计:网格存活数 +1(所有子类都走这里)
        _ctx.stats().addMesh();
    }

    FEMesh::FEMesh(const FEMesh& other)
        :FEObject(other)
    {
        /// 资源统计:拷贝构造同样是新增存活对象
        _ctx.stats().addMesh();
        _aabb       =   other._aabb;
        _primitives =   other._primitives;
        _buffers    =   other._buffers;
        _geometry   =   other._geometry;
        _fingerprint=   other._fingerprint;
    }

    FEMesh::~FEMesh()
    {
        /// 资源统计:网格存活数 -1
        _ctx.stats().removeMesh();
    }

    namespace
    {
        /// <summary>
        /// 解码位置属性并遍历所有三角形图元,按三个顶点的位置指针回调
        /// </summary>
        /// <typeparam name="Fn">回调类型,签名 void(const float*,const float*,const float*)</typeparam>
        /// <param name="mesh">网格对象</param>
        /// <param name="fn">三角形回调</param>
        template<typename Fn>
        static  void    forEachTriangle(const FEMesh& mesh,Fn&& fn)
        {
            const   FEAttribyteBuffer*  posBuf  =   nullptr;
            for (const auto& var : mesh.buffers())
            {
                if (var.attr().slot() == IS_VERTEX_POS)
                {
                    posBuf  =   &var;
                    break;
                }
            }
            if (posBuf == nullptr)
                return;
            floats  decoded;
            if (!FEVertexFormat::unpack(posBuf->data(),posBuf->count(),posBuf->attr().format(),decoded))
                return;
            const   size_t  vertCount   =   posBuf->count();
            const   size_t  comps       =   vertCount > 0 ? decoded.size() / vertCount : 0;
            if (comps < 3)
                return;
            /// 下标合法性检查后回调三个顶点位置
            auto    emit    =   [&](int64 a,int64 b,int64 c)
            {
                if (a < 0 || b < 0 || c < 0)
                    return;
                if (size_t(a) >= vertCount || size_t(b) >= vertCount || size_t(c) >= vertCount)
                    return;
                if (a == b || b == c || a == c)
                    return;
                fn(&decoded[size_t(a) * comps],&decoded[size_t(b) * comps],&decoded[size_t(c) * comps]);
            };
            for (const auto& pri : mesh.primitives())
            {
                if (!pri || pri->primitive() != PRI_TRIANGLES)
                    continue;
                const   int64   vOffset =   int64(pri->vertexOffset());
                switch (pri->type())
                {
                case DRAW_ARRAY:
                    {
                        const   auto*   draw    =   pri->as<FEDrawArray>();
                        if (draw == nullptr)
                            break;
                        const   int64   first   =   int64(draw->start()) + vOffset;
                        for (uint32 i = 0; i + 2 < draw->count(); i += 3)
                            emit(first + i,first + i + 1,first + i + 2);
                    }
                    break;
                case DRAW_ELEMENT_UINT8:
                    {
                        const   auto*   draw    =   pri->as<FEDrawElementUint8>();
                        if (draw == nullptr)
                            break;
                        const   auto&   index   =   draw->index();
                        const   size_t  first   =   size_t(draw->indexOffset());
                        if (first >= index.size())
                            break;
                        const   size_t  count   =   (std::min)(size_t(draw->count()),index.size() - first);
                        for (size_t i = 0; i + 2 < count; i += 3)
                            emit(int64(index[first + i]) + vOffset,int64(index[first + i + 1]) + vOffset,int64(index[first + i + 2]) + vOffset);
                    }
                    break;
                case DRAW_ELEMENT_UINT16:
                    {
                        const   auto*   draw    =   pri->as<FEDrawElementUint16>();
                        if (draw == nullptr)
                            break;
                        const   auto&   index   =   draw->index();
                        const   size_t  first   =   size_t(draw->indexOffset());
                        if (first >= index.size())
                            break;
                        const   size_t  count   =   (std::min)(size_t(draw->count()),index.size() - first);
                        for (size_t i = 0; i + 2 < count; i += 3)
                            emit(int64(index[first + i]) + vOffset,int64(index[first + i + 1]) + vOffset,int64(index[first + i + 2]) + vOffset);
                    }
                    break;
                case DRAW_ELEMENT_UINT32:
                    {
                        const   auto*   draw    =   pri->as<FEDrawElementUint32>();
                        if (draw == nullptr)
                            break;
                        const   auto&   index   =   draw->index();
                        const   size_t  first   =   size_t(draw->indexOffset());
                        if (first >= index.size())
                            break;
                        const   size_t  count   =   (std::min)(size_t(draw->count()),index.size() - first);
                        for (size_t i = 0; i + 2 < count; i += 3)
                            emit(int64(index[first + i]) + vOffset,int64(index[first + i + 1]) + vOffset,int64(index[first + i + 2]) + vOffset);
                    }
                    break;
                default:
                    break;
                }
            }
        }
    }

    FEMesh&     FEMesh::setGeometry(FEGeometry* geo)
    {
        _geometry   =   geo;
        invalidateFingerprint();
        return  *this;
    }
    FEGeometry* FEMesh::geometry()
    {
        return  _geometry ? _geometry->as<FEGeometry>() : nullptr;
    }
    void    FEMesh::updateFingerprint() const
    {
        /// 属性按槽位+格式排序后参与哈希,使属性插入顺序不影响指纹
        uint32s order(_buffers.size());
        for (uint32 i = 0; i < uint32(order.size()); ++i)
            order[i]    =   i;
        std::sort(order.begin(),order.end(),[this](uint32 left,uint32 right)
        {
            const   auto    lAttr   =   _buffers[left].attr();
            const   auto    rAttr   =   _buffers[right].attr();
            if (lAttr.slot() != rAttr.slot())
                return  uint32(lAttr.slot()) < uint32(rAttr.slot());
            return  uint32(lAttr.format()) < uint32(rAttr.format());
        });

        FEMD5   md5;
        md5.init();
        /// 属性数量
        const   uint32  attrCount   =   uint32(order.size());
        md5.update(&attrCount,unsigned(sizeof(attrCount)));
        for (auto idx : order)
        {
            const   auto&   buffer  =   _buffers[idx];
            const   uint32  slot    =   uint32(buffer.attr().slot());
            const   uint32  format  =   uint32(buffer.attr().format());
            const   uint64  length  =   buffer.length();
            md5.update(&slot,unsigned(sizeof(slot)));
            md5.update(&format,unsigned(sizeof(format)));
            md5.update(&length,unsigned(sizeof(length)));
            if (length > 0 && buffer.data() != nullptr)
                md5.update64(buffer.data(),size_t(length));
        }
        /// 图元数量与每个图元的绘制类型、图元类型、偏移与 LOD 数据
        const   uint32  priCount    =   uint32(_primitives.size());
        md5.update(&priCount,unsigned(sizeof(priCount)));
        static  const   FELodInf    emptyLod[4] =   {};
        for (auto& pri : _primitives)
        {
            const   uint32  type    =   pri ? uint32(pri->type())       :   0;
            const   uint32  kind    =   pri ? uint32(pri->primitive())  :   0;
            const   int32   vOffset =   pri ? int32(pri->vertexOffset()) :  0;
            const   int32   lOffset =   pri ? int32(pri->lodOffset())    :  -1;
            md5.update(&type,unsigned(sizeof(type)));
            md5.update(&kind,unsigned(sizeof(kind)));
            md5.update(&vOffset,unsigned(sizeof(vOffset)));
            md5.update(&lOffset,unsigned(sizeof(lOffset)));
            if (pri && pri->lod() != nullptr)
                md5.update(pri->lod()->_lod,unsigned(sizeof(FELodInf) * 4));
            else
                md5.update(emptyLod,unsigned(sizeof(emptyLod)));
        }
        /// 参数化几何体绑定:不同几何体即使顶点数据一致也不能混用
        const   FEUuid  geoId   =   _geometry ? _geometry->objectId() : FEUuid::zero();
        md5.update(&geoId,unsigned(sizeof(geoId)));
        md5.finalize();
        _fingerprint    =   md5.getKey();
    }
    namespace
    {
        /// <summary>
        /// 反序列化网格实例表:内容指纹 → 网格实例,一次读取内共享
        /// </summary>
        struct  MeshDeserializeCache : public DeserializeMeshCache
        {
            /// <summary>
            /// 指纹到网格实例的映射表
            /// </summary>
            std::unordered_map<FEMd5Key,Object> _meshes;
            /// <summary>
            /// 保护映射表的互斥量,允许多个线程共享同一次读取的缓存
            /// </summary>
            std::mutex                          _mutex;
        };
        /// <summary>
        /// 取得当前读取上下文的网格实例表,首次使用时创建
        /// </summary>
        /// <param name="ctx">反序列化上下文</param>
        /// <returns>网格实例表引用</returns>
        MeshDeserializeCache&   meshDeserializeCache(FESerializeCtx& ctx)
        {
            static  std::mutex  mutex;
            std::lock_guard<std::mutex> lock(mutex);
            if (!ctx._meshCache)
                ctx._meshCache  =   new MeshDeserializeCache();
            return  static_cast<MeshDeserializeCache&>(*ctx._meshCache.get());
        }
    }
    Object  FEMesh::dedupDeserialize(FESerializeCtx& ctx,Object mesh)
    {
        FEMesh* self    =   mesh ? mesh->cast<FEMesh>() : nullptr;
        if (self == nullptr)
            return  mesh;
        /// 指纹空表示内容不可判定(未落盘指纹的旧文件或参数化网格),不参与复用:
        /// 这里不做按需计算,否则等于为去重再遍历一遍全部顶点数据
        if (!self->hasFingerprint())
            return  mesh;
        const   FEMd5Key&   key =   self->fingerprint();
        MeshDeserializeCache&   cache   =   meshDeserializeCache(ctx);
        std::lock_guard<std::mutex> lock(cache._mutex);
        auto    res =   cache._meshes.emplace(key,mesh);
        /// 已有同内容网格时丢弃本次解析结果,改用先登记的实例
        return  res.second ? mesh : res.first->second;
    }
    void    FEMesh::registerDeserialize(FESerializeCtx& ctx,const Meshs& meshes)
    {
        MeshDeserializeCache&   cache   =   meshDeserializeCache(ctx);
        std::lock_guard<std::mutex> lock(cache._mutex);
        for (auto mesh : meshes)
        {
            if (mesh == nullptr || !mesh->hasFingerprint())
                continue;
            const   FEMd5Key&   key =   mesh->fingerprint();
            if (!key.isNull())
                cache._meshes.emplace(key,Object(mesh.get()));
        }
    }
    size_t  FEMesh::queryDepends(ObjectUSet& uSet) const
    {
        if (_geometry == nullptr)
            return  0;
        size_t  nPrev   =   uSet.size();
        uSet.emplace(_geometry);
        return  uSet.size() - nPrev;
    }
    double  FEMesh::volume() const
    {
        double  result  =   0.0;
        forEachTriangle(*this,[&result](const float* a,const float* b,const float* c)
        {
            /// 以原点为顶点把三角形构成四面体,有符号体积求和(散度定理)
            const   double  e1x =   double(b[0]) - double(a[0]);
            const   double  e1y =   double(b[1]) - double(a[1]);
            const   double  e1z =   double(b[2]) - double(a[2]);
            const   double  e2x =   double(c[0]) - double(a[0]);
            const   double  e2y =   double(c[1]) - double(a[1]);
            const   double  e2z =   double(c[2]) - double(a[2]);
            const   double  nx  =   e1y * e2z - e1z * e2y;
            const   double  ny  =   e1z * e2x - e1x * e2z;
            const   double  nz  =   e1x * e2y - e1y * e2x;
            result  +=  (double(a[0]) * nx + double(a[1]) * ny + double(a[2]) * nz) / 6.0;
        });
        return  result;
    }
    double  FEMesh::surfaceArea() const
    {
        double  result  =   0.0;
        forEachTriangle(*this,[&result](const float* a,const float* b,const float* c)
        {
            /// 三角形面积 = 两条边叉积模长的一半
            const   double  e1x =   double(b[0]) - double(a[0]);
            const   double  e1y =   double(b[1]) - double(a[1]);
            const   double  e1z =   double(b[2]) - double(a[2]);
            const   double  e2x =   double(c[0]) - double(a[0]);
            const   double  e2y =   double(c[1]) - double(a[1]);
            const   double  e2z =   double(c[2]) - double(a[2]);
            const   double  nx  =   e1y * e2z - e1z * e2y;
            const   double  ny  =   e1z * e2x - e1x * e2z;
            const   double  nz  =   e1x * e2y - e1y * e2x;
            result  +=  0.5 * std::sqrt(nx * nx + ny * ny + nz * nz);
        });
        return  result;
    }

    namespace
    {
        /// <summary>
        /// 拾取支持的顶点位置格式:32bit FLOAT、16bit FLOAT 与 16bit 整型 RGB/RGBA 族
        /// </summary>
        static  bool    isPickupFormat(FEFormat format)
        {
            switch (format)
            {
            case FMT_R32G32B32_FLOAT:
            case FMT_R32G32_UINT:
            case FMT_R32G32B32A32_FLOAT:
            case FMT_R16G16B16_FLOAT:
            case FMT_R16G16B16A16_FLOAT:
            case FMT_R16G16B16_UNORM:
            case FMT_R16G16B16_SNORM:
            case FMT_R16G16B16_USCALED:
            case FMT_R16G16B16_SSCALED:
            case FMT_R16G16B16_UINT:
            case FMT_R16G16B16_SINT:
            case FMT_R16G16B16A16_UNORM:
            case FMT_R16G16B16A16_SNORM:
            case FMT_R16G16B16A16_USCALED:
            case FMT_R16G16B16A16_SSCALED:
            case FMT_R16G16B16A16_UINT:
            case FMT_R16G16B16A16_SINT:
                return  true;
            default:
                return  false;
            }
        }

        /// <summary>
        /// 16bit 整型位置向量读取:按转换器逐分量还原,忽略 A 分量
        /// </summary>
        template<typename V,typename Conv>
        static  real3   readVec3(const uint8* pData,Conv conv)
        {
            const   V*  p   =   (const V*)pData;
            return  real3(conv(p->x),conv(p->y),conv(p->z));
        }

        /// <summary>
        /// 按顶点格式读取位置,统一转换为 real3(忽略 A 分量)
        /// _UNORM/_SNORM 归一化到[0,1]/[-1,1];_USCALED/_UINT、_SSCALED/_SINT 按原值
        /// </summary>
        static  real3   readPosition(const uint8* pData,FEFormat format)
        {
            switch (format)
            {
            case FMT_R32G32B32_FLOAT:
                {
                    const   float3* p   =   (const float3*)pData;
                    return  real3(p->x,p->y,p->z);
                }
            /// 点云紧凑格式:word0 = x(int16)|y(int16)<<16, word1 = z(int16)|颜色
            case FMT_R32G32_UINT:
                {
                    const   uint32* p   =   (const uint32*)pData;
                    int16   x   =   int16(p[0] & 0xFFFFu);
                    int16   y   =   int16((p[0] >> 16) & 0xFFFFu);
                    int16   z   =   int16(p[1] & 0xFFFFu);
                    return  real3(real(x),real(y),real(z));
                }
            case FMT_R32G32B32A32_FLOAT:
                {
                    const   float4* p   =   (const float4*)pData;
                    return  real3(p->x,p->y,p->z);
                }
            case FMT_R16G16B16_FLOAT:
                {
                    const   half3*  p   =   (const half3*)pData;
                    return  real3(float(p->x),float(p->y),float(p->z));
                }
            case FMT_R16G16B16A16_FLOAT:
                {
                    const   half4*  p   =   (const half4*)pData;
                    return  real3(float(p->x),float(p->y),float(p->z));
                }
            /// 16bit 无符号归一化:[0,65535] -> [0,1]
            case FMT_R16G16B16_UNORM:
                return  readVec3<ushort3>(pData,[](uint16 v) { return  real(v) / 65535.0; });
            case FMT_R16G16B16A16_UNORM:
                return  readVec3<ushort4>(pData,[](uint16 v) { return  real(v) / 65535.0; });
            /// 16bit 有符号归一化:[-32767,32767] -> [-1,1]
            case FMT_R16G16B16_SNORM:
                return  readVec3<short3>(pData,[](int16 v) { real r = real(v) / 32767.0; return  r < -1.0 ? -1.0 : r; });
            case FMT_R16G16B16A16_SNORM:
                return  readVec3<short4>(pData,[](int16 v) { real r = real(v) / 32767.0; return  r < -1.0 ? -1.0 : r; });
            /// 16bit 无符号整数族(USCALED/UINT):原值
            case FMT_R16G16B16_USCALED:
            case FMT_R16G16B16_UINT:
                return  readVec3<ushort3>(pData,[](uint16 v) { return  real(v); });
            case FMT_R16G16B16A16_USCALED:
            case FMT_R16G16B16A16_UINT:
                return  readVec3<ushort4>(pData,[](uint16 v) { return  real(v); });
            /// 16bit 有符号整数族(SSCALED/SINT):原值
            case FMT_R16G16B16_SSCALED:
            case FMT_R16G16B16_SINT:
                return  readVec3<short3>(pData,[](int16 v) { return  real(v); });
            case FMT_R16G16B16A16_SSCALED:
            case FMT_R16G16B16A16_SINT:
                return  readVec3<short4>(pData,[](int16 v) { return  real(v); });
            default:
                return  real3(0);
            }
        }

        /// <summary>
        /// 世界->局部变换矩阵线性部分的最大列长平方。
        /// 节点带缩放时(如点云叶子用节点缩放还原量化坐标)，世界单位的拾取容差
        /// 必须乘上该系数换算到局部空间，否则容差会被缩放系数吃掉导致拾取失败
        /// </summary>
        static  real    pickupScale2(const mat4r& mat)
        {
            real    k2  =   0.0f;
            for (int c = 0; c < 3; ++c)
            {
                const   real    len2    =   mat[c].x * mat[c].x + mat[c].y * mat[c].y + mat[c].z * mat[c].z;
                if (len2 > k2)
                    k2  =   len2;
            }
            return  k2 > 0.0f ? k2 : 1.0f;
        }
    }

    int     FEMesh::drawCmd(FECmdIndex& cmd,uint idx,uint instId)
    {
        assert(idx < _primitives.size());
        if (_primitives.empty() || idx >= _primitives.size())
            return  false;
        auto&   pri     =   _primitives[idx];
        switch(pri->type())
        {
        case EDrawType::DRAW_ARRAY:
            {
                /// 注意: DrawElement 比 DrawArray 大，所以这里统一用DrawElement 存储数据
                /// 在绘制的时候区分是 DrawArray/DrawElement
                auto        pDraw   =   (FEDrawArray*)(pri.get());
                cmd.count           =   pDraw->count();
                cmd.primCount       =   1;
                cmd.firstIndex      =   pDraw->start() + pri->vertexOffset();
                cmd.baseVertex      =   instId;
                /// cs 拾取中会使用到 /compute shader 已经处理
                cmd.baseInstance    =   instId;
                return  2;
            }
            break;
        case EDrawType::DRAW_ELEMENT_UINT8:
            {
                auto    pDraw       =   pri->as<FEDrawElementUint8>();
                cmd.baseInstance    =   instId;
                cmd.baseVertex      =   pri->vertexOffset();
                cmd.count           =   (uint)pDraw->count();
                cmd.firstIndex      =   pDraw->indexOffset();
                cmd.primCount       =   1;
                return  1;
            }
            break;
        case EDrawType::DRAW_ELEMENT_UINT16:
            {
                auto    pDraw       =   pri->as<FEDrawElementUint16>();
                cmd.baseInstance    =   instId;
                cmd.baseVertex      =   pri->vertexOffset();
                cmd.count           =   (uint)pDraw->count();
                cmd.firstIndex      =   pDraw->indexOffset();
                cmd.primCount       =   1;
                return  1;
            }
            break;
        case EDrawType::DRAW_ELEMENT_UINT32:
            {
                auto    pDraw       =   pri->as<FEDrawElementUint32>();
                cmd.baseInstance    =   instId;
                cmd.baseVertex      =   pri->vertexOffset();
                cmd.count           =   (uint)pDraw->count();
                cmd.firstIndex      =   pDraw->indexOffset();
                cmd.primCount       =   1;
                return  1;
            }
            break;
        }
        return  0;
    }

    bool    FEMesh::intersect(const Ray& raySrc,const mat4r& matSrc,FEPickup& result) const
    {
        auto        mat     =   FE::inverse(matSrc);
        Ray         ray     =   raySrc.transformed(mat);

        FEMesh*     pSelf   =   const_cast<FEMesh*>(this);
        for(auto& var : _primitives)
        {
            switch(var->type())
            {
            case DRAW_ARRAY          :
                if(pSelf->intersect(ray,var->as<FEDrawArray>(),mat,result))
                    return  true;
                break;
            case DRAW_ELEMENT_UINT8  :
                if(pSelf->intersect(ray,var->as<FEDrawElementUint8>(),mat,result))
                    return  true;
                break;
            case DRAW_ELEMENT_UINT16 :
                if(pSelf->intersect(ray,var->as<FEDrawElementUint16>(),mat,result))
                    return  true;
                break;
            case DRAW_ELEMENT_UINT32 :
                if(pSelf->intersect(ray,var->as<FEDrawElementUint32>(),mat,result))
                    return  true;
                break;
            }
        }
        return  false;
    }

    bool    FEMesh::intersect(const Ray& ray, const FEDrawArray* pri,       const mat4r& mat, FEPickup& result) 
    {
        auto    pSubMesh    =   get(IS_VERTEX_POS);
        if (pSubMesh == nullptr)
            return  false;
        auto    attr        =   pSubMesh->attr();

        /// 顶点格式校验:32bit FLOAT、16bit FLOAT 与 16bit 整型 RGB/RGBA 族
        auto    format      =   attr.format();
        if (!isPickupFormat(format))
            return  false;
        auto    stride      =   attr.stride();
        auto    pData       =   pSubMesh->buffer()->data();
        if (pData == nullptr)
            return  false;
        uint    nStart      =   pri->start();
        uint    nEnd        =   pri->start() + pri->count();

        /// 世界单位容差换算到局部空间(节点缩放时局部坐标单位不同);
        /// 调用方给出屏幕像素换算后的拾取半径时优先使用
        const   real    worldTol2   =   result.radius > 0 ? result.radius * result.radius : constDistance2;
        const   real    distTol2    =   worldTol2 * pickupScale2(mat);
        real    minDist2    =   FLT_MAX;
        real    time        =   result.time;
        real3   point;
        bool    pickup      =   false;
        switch(pri->primitive())
        {
        case PRI_POINTS          :
            {
                auto    dir     =   ray.dir();
                real    denom   =   FE::dot(dir,dir);
                if (denom <= 0)
                    break;
                for (uint i = nStart; i < nEnd; ++i)
                {
                    real3   dpos    =   readPosition(pData + stride * i,format);
                    /// 射线方向未归一化,投影参数需除以方向长度平方
                    real    t       =   FE::dot(dpos - ray.origin(),dir) / denom;
                    /// 点位于射线起点后方
                    if (t < 0)
                        continue;
                    /// 点到射线的垂距平方,阈值与线段拾取保持一致
                    real    dist2   =   FE::distance2(dpos,ray.getPoint(t));
                    if (dist2 > distTol2)
                        continue;
                    /// 与深度测试一致:优先取射线上最近的候选点,同样靠前时取垂距更小的。
                    /// 不能只按垂距取:点云很密时射线会穿过大量点,垂距最小的点可能
                    /// 落在可见表面之后很远处,拾取结果会跑到节点深处的包围盒附近
                    if (pickup && (t > time || (t == time && dist2 >= minDist2)))
                        continue;
                    minDist2        =   dist2;
                    time            =   t;
                    point           =   dpos;
                    pickup          =   true;
                    result.pickup   =   FEPickup::PR_Point;
                }
            }
            break;
        case PRI_LINES:
            {
                for (uint i = nStart; i < nEnd; i+= 2)
                {
                    real3   dpos0   =   readPosition(pData + stride * (i + 0),format);
                    real3   dpos1   =   readPosition(pData + stride * (i + 1),format);

                    real3   seg[]   =   {dpos0,dpos1};
                    real3   ptRay;
                    real3   ptSet;
                    auto    dist    =   ray.distance2(seg,&ptSet,&ptRay);
                    if (dist.x > distTol2)
                        continue;
                    if (dist.x > minDist2)
                        continue;
                    minDist2        =   dist.x;
                    time            =   dist.y; 
                    point           =   ptSet;
                    pickup          =   true;
                    result.pickup   =   FEPickup::PR_Line;
                }
            }
            break;
        case PRI_LINE_STRIP:
            {
                real3   dpos0   =   readPosition(pData + stride,format);
                for (uint i = nStart + 1; i < nEnd; ++i)
                {
                    real3   dpos1   =   readPosition(pData + stride * i,format);
                    real3   seg[]   =   {dpos0,dpos1};
                    real3   ptRay;
                    real3   ptSet;
                    auto    dist    =   ray.distance2(seg,&ptSet,&ptRay);
                    /// 距离符合要求,time 符合要求
                    if (dist.x < distTol2 && dist.y < time)
                    {
                        time            =   dist.y;
                        point           =   ptSet;
                        pickup          =   true;
                        result.pickup   =   FEPickup::PR_Line;
                    }
                    dpos0   =   dpos1;
                }
            }
            break;
        case PRI_TRIANGLES:
            {
                for (uint i = nStart; i < nEnd; i+= 3)
                {
                    real3   dpos0   =   readPosition(pData + stride * (i + 0),format);
                    real3   dpos1   =   readPosition(pData + stride * (i + 1),format);
                    real3   dpos2   =   readPosition(pData + stride * (i + 2),format);

                    real   t(0), u(0), v(0);
                    if (!ray.intersect(dpos0, dpos1, dpos2, &t, &u, &v))
                        continue;
                    /// 相机在被拾取对象的背面
                    if (t < 0)
                        continue;
                    if (t > time)
                        continue;
                    pickup          =   true;
                    time            =   t;
                    point           =   ray.getPoint(time);
                    result.pickup   =   FEPickup::PR_Triangle;
                }
            }
            break;
        case PRI_TRIANGLE_STRIP  :
            {
                real3   dpos0   =   readPosition(pData,format);
                real3   dpos1   =   readPosition(pData + stride,format);

                for (uint i = nStart + 2; i < nEnd; ++ i)
                {
                    real3   dpos2   =   readPosition(pData + stride * i,format);

                    real   t(0), u(0), v(0);
                    if (!ray.intersect(dpos0, dpos1, dpos2, &t, &u, &v))
                    {
                        dpos0   =   dpos1;
                        dpos1   =   dpos2;
                        continue;
                    }
                    /// 相机在被拾取对象的背面
                    if (t < 0)
                    {
                        dpos0   =   dpos1;
                        dpos1   =   dpos2;
                        continue;
                    }
                    dpos0   =   dpos1;
                    dpos1   =   dpos2;
                    if (time < t)
                        continue;
                    pickup          =   true;
                    time            =   t;
                    point           =   ray.getPoint(time);
                    result.pickup   =   FEPickup::PR_Triangle;
                }
            }
            break;
        case PRI_TRIANGLE_FAN    : 
            {
                real3   dpos0   =   readPosition(pData,format);
                real3   dpos1   =   readPosition(pData + stride,format);

                for (uint i = nStart + 2; i < nEnd; ++ i)
                {
                    real3   dpos2   =   readPosition(pData + stride * i,format);

                    real   t(0), u(0), v(0);
                    if (!ray.intersect(dpos0, dpos1, dpos2, &t, &u, &v))
                    {
                        dpos1   =   dpos2;
                        continue;
                    }
                    dpos1   =   dpos2;
                    /// 相机在被拾取对象的背面
                    if (t < 0)
                        continue;
                    if (time < t)
                        continue;
                    pickup          =   true;
                    time            =   t;
                    dpos1           =   dpos2;
                    point           =   ray.getPoint(time);
                    result.pickup   =   FEPickup::PR_Triangle;
                }
            }
            break;
        }
        if (pickup)
        {
            result.object   =   this;
            result.distance =   time;
            result.point    =   point;
            result.time     =   time;
        }
        return  pickup;
    }
    bool    FEMesh::intersect(const Ray& ray, const FEDrawElementUint8*pri, const mat4r& mat, FEPickup& result) 
    {
        /// 获取顶点缓冲区数据
        auto    pBuffer =   get(IS_VERTEX_POS);
        if (pBuffer == nullptr)
            return  false;
        /// 获取顶点属性
        auto    attr        =   pBuffer->attr();
        /// 顶点格式校验:32bit FLOAT、16bit FLOAT 与 16bit 整型 RGB/RGBA 族
        auto    format      =   attr.format();
        if (!isPickupFormat(format))
            return  false;
        auto    stride      =   attr.stride();
        auto    pData       =   pBuffer->buffer()->data();
        if (pData == nullptr)
            return  false;
        /// 世界单位容差换算到局部空间(节点缩放时局部坐标单位不同);
        /// 调用方给出屏幕像素换算后的拾取半径时优先使用
        const   real    worldTol2   =   result.radius > 0 ? result.radius * result.radius : constDistance2;
        const   real    distTol2    =   worldTol2 * pickupScale2(mat);
        real    time        =   FLT_MAX;
        real    dist        =   FLT_MAX;
        real3   point;
        bool    pickup      =   false;
        auto&   pIndex      =   pri->index();
        uint    nCount      =   (uint)pIndex.size();
        switch(pri->primitive())
        {
        case PRI_POINTS          :
            {
                auto    dir     =   ray.dir();
                real    denom   =   FE::dot(dir,dir);
                if (denom <= 0)
                    break;
                real    minDist2 =  FLT_MAX;
                for (size_t i = 0; i < nCount; ++i)
                {
                    uint    index   =   pIndex[i];
                    real3   dpos    =   readPosition(pData + stride * index,format);
                    /// 射线方向未归一化,投影参数需除以方向长度平方
                    real    t       =   FE::dot(dpos - ray.origin(),dir) / denom;
                    /// 点位于射线起点后方
                    if (t < 0)
                        continue;
                    /// 点到射线的垂距平方,阈值与线段拾取保持一致
                    real    dist2   =   FE::distance2(dpos,ray.getPoint(t));
                    if (dist2 > distTol2)
                        continue;
                    /// 与深度测试一致:优先取射线上最近的候选点,同样靠前时取垂距更小的。
                    /// 不能只按垂距取:点云很密时射线会穿过大量点,垂距最小的点可能
                    /// 落在可见表面之后很远处,拾取结果会跑到节点深处的包围盒附近
                    if (pickup && (t > time || (t == time && dist2 >= minDist2)))
                        continue;
                    minDist2        =   dist2;
                    time            =   t;
                    point           =   dpos;
                    pickup          =   true;
                    dist            =   FE::distance(dpos,ray.origin());
                    result.pickup   =   FEPickup::PR_Point;
                }
            }
            break;
        case PRI_LINES           :
            {
                for (size_t i = 0; i < nCount; i += 2)
                {
                    uint    index0  =   pIndex[i + 0];
                    uint    index1  =   pIndex[i + 1];

                    real3   dpos0   =   readPosition(pData + stride * index0,format);
                    real3   dpos1   =   readPosition(pData + stride * index1,format);
                    real3   seg[]   =   {dpos0,dpos1};
                    real3   ptRay;
                    real3   ptSet;

                    if (dpos0 == dpos1)
                        continue;
                    auto    res    =   ray.distance2(seg,&ptSet,&ptRay);
                    if (res.x > distTol2)
                        continue;
                    if (res.y > time)
                        continue;
                    time            =   res.y;
                    point           =   ptSet;
                    pickup          =   true;
                    dist            =   FE::distance(ptSet,ray.origin());
                    result.pickup   =   FEPickup::PR_Line;
                }
            }
            break;
        case PRI_TRIANGLES       :
            {
                for (size_t i = 0; i < nCount; i += 3)
                {
                    byte3   index   =   byte3(pIndex[i+0],pIndex[i+1],pIndex[i+2]);
                    real3   dpos0   =   readPosition(pData +index.x * stride,format);
                    real3   dpos1   =   readPosition(pData +index.y * stride,format);
                    real3   dpos2   =   readPosition(pData +index.z * stride,format);
                    real    t(0), u(0), v(0);
                    if (!ray.intersect(dpos0, dpos1, dpos2, &t, &u, &v))
                        continue;
                    if (t < 0)
                        continue;
                    if (time < t)
                        continue;
                    time            =   t;
                    point           =   ray.getPoint(t);
                    pickup          =   true;
                    dist            =   t;    
                    result.pickup   =   FEPickup::PR_Triangle;
                }
            }
            break;
        }
        if (pickup)
        {
            result.object   =   this;
            result.distance =   dist;
            result.point    =   point;
            result.time     =   time;
        }
        return  pickup;
    }
    bool    FEMesh::intersect(const Ray& ray, const FEDrawElementUint16*pri,const mat4r& mat, FEPickup& result) 
    {
        /// 获取顶点缓冲区数据
        auto    pBuffer =   get(IS_VERTEX_POS);
        if (pBuffer == nullptr)
            return  false;
        /// 获取顶点属性
        auto    attr        =   pBuffer->attr();
        /// 顶点格式校验:32bit FLOAT、16bit FLOAT 与 16bit 整型 RGB/RGBA 族
        auto    format      =   attr.format();
        if (!isPickupFormat(format))
            return  false;
        auto    stride      =   attr.stride();
        auto    pData       =   pBuffer->buffer()->data();
        if (pData == nullptr)
            return  false;
        /// 世界单位容差换算到局部空间(节点缩放时局部坐标单位不同);
        /// 调用方给出屏幕像素换算后的拾取半径时优先使用
        const   real    worldTol2   =   result.radius > 0 ? result.radius * result.radius : constDistance2;
        const   real    distTol2    =   worldTol2 * pickupScale2(mat);
        real    time        =   FLT_MAX;
        real    dist        =   FLT_MAX;
        real3   point;
        bool    pickup      =   false;
        auto&   pIndex      =   pri->index();
        uint    nCount      =   (uint)pIndex.size();
        switch(pri->primitive())
        {
        case PRI_POINTS          :
            {
                auto    dir     =   ray.dir();
                real    denom   =   FE::dot(dir,dir);
                if (denom <= 0)
                    break;
                real    minDist2 =  FLT_MAX;
                for (size_t i = 0; i < nCount; ++i)
                {
                    uint    index   =   pIndex[i];
                    real3   dpos    =   readPosition(pData + stride * index,format);
                    /// 射线方向未归一化,投影参数需除以方向长度平方
                    real    t       =   FE::dot(dpos - ray.origin(),dir) / denom;
                    /// 点位于射线起点后方
                    if (t < 0)
                        continue;
                    /// 点到射线的垂距平方,阈值与线段拾取保持一致
                    real    dist2   =   FE::distance2(dpos,ray.getPoint(t));
                    if (dist2 > distTol2)
                        continue;
                    /// 与深度测试一致:优先取射线上最近的候选点,同样靠前时取垂距更小的。
                    /// 不能只按垂距取:点云很密时射线会穿过大量点,垂距最小的点可能
                    /// 落在可见表面之后很远处,拾取结果会跑到节点深处的包围盒附近
                    if (pickup && (t > time || (t == time && dist2 >= minDist2)))
                        continue;
                    minDist2        =   dist2;
                    time            =   t;
                    point           =   dpos;
                    pickup          =   true;
                    dist            =   FE::distance(dpos,ray.origin());
                    result.pickup   =   FEPickup::PR_Point;
                }
            }
            break;
        case PRI_LINES           :
            {
                for (size_t i = 0; i < nCount; i += 2)
                {
                    uint    index0  =   pIndex[i + 0];
                    uint    index1  =   pIndex[i + 1];

                    real3   dpos0   =   readPosition(pData + stride * index0,format);
                    real3   dpos1   =   readPosition(pData + stride * index1,format);
                    real3   seg[]   =   {dpos0,dpos1};
                    real3   ptRay;
                    real3   ptSet;

                    if (dpos0 == dpos1)
                        continue;
                    auto    res    =   ray.distance2(seg,&ptSet,&ptRay);
                    if (res.x > distTol2)
                        continue;
                    if (res.y > time)
                        continue;
                    time            =   res.y;
                    point           =   ptSet;
                    pickup          =   true;
                    dist            =   FE::distance(ptSet,ray.origin());
                    result.pickup   =   FEPickup::PR_Line;
                }
            }
            break;
        case PRI_TRIANGLES       :
            {
                for (size_t i = 0; i < nCount; i += 3)
                {
                    ushort3 index   =   ushort3(pIndex[i+0],pIndex[i+1],pIndex[i+2]);
                    real3   dpos0   =   readPosition(pData +index.x * stride,format);
                    real3   dpos1   =   readPosition(pData +index.y * stride,format);
                    real3   dpos2   =   readPosition(pData +index.z * stride,format);
                    real    t(0), u(0), v(0);
                    if (!ray.intersect(dpos0, dpos1, dpos2, &t, &u, &v))
                        continue;
                    if (t < 0)
                        continue;
                    if (time < t)
                        continue;
                    time            =   t;
                    point           =   ray.getPoint(t);
                    pickup          =   true;
                    dist            =   t;  
                    result.pickup   =   FEPickup::PR_Triangle;
                }
            }
            break;
        }
        if (pickup)
        {
            result.object   =   this;
            result.distance =   dist;
            result.point    =   point;
            result.time     =   time;
        }
        return  pickup;
    }
    bool    FEMesh::intersect(const Ray& ray, const FEDrawElementUint32*pri,const mat4r& mat, FEPickup& result) 
    {
        /// 获取顶点缓冲区数据
        auto    pBuffer =   get(IS_VERTEX_POS);
        if (pBuffer == nullptr)
            return  false;
        /// 获取顶点属性
        auto    attr        =   pBuffer->attr();
        /// 顶点格式校验:32bit FLOAT、16bit FLOAT 与 16bit 整型 RGB/RGBA 族
        auto    format      =   attr.format();
        if (!isPickupFormat(format))
            return  false;
        auto    stride      =   attr.stride();
        auto    pData       =   pBuffer->buffer()->data();
        if (pData == nullptr)
            return  false;
        /// 世界单位容差换算到局部空间(节点缩放时局部坐标单位不同);
        /// 调用方给出屏幕像素换算后的拾取半径时优先使用
        const   real    worldTol2   =   result.radius > 0 ? result.radius * result.radius : constDistance2;
        const   real    distTol2    =   worldTol2 * pickupScale2(mat);
        real    time        =   FLT_MAX;
        real    dist        =   FLT_MAX;
        real3   point;
        bool    pickup      =   false;
        auto&   pIndex      =   pri->index();
        uint    nCount      =   (uint)pIndex.size();
        switch(pri->primitive())
        {
        case PRI_POINTS          :
            {
                auto    dir     =   ray.dir();
                real    denom   =   FE::dot(dir,dir);
                if (denom <= 0)
                    break;
                real    minDist2 =  FLT_MAX;
                for (size_t i = 0; i < nCount; ++i)
                {
                    uint    index   =   pIndex[i];
                    real3   dpos    =   readPosition(pData + stride * index,format);
                    /// 射线方向未归一化,投影参数需除以方向长度平方
                    real    t       =   FE::dot(dpos - ray.origin(),dir) / denom;
                    /// 点位于射线起点后方
                    if (t < 0)
                        continue;
                    /// 点到射线的垂距平方,阈值与线段拾取保持一致
                    real    dist2   =   FE::distance2(dpos,ray.getPoint(t));
                    if (dist2 > distTol2)
                        continue;
                    /// 与深度测试一致:优先取射线上最近的候选点,同样靠前时取垂距更小的。
                    /// 不能只按垂距取:点云很密时射线会穿过大量点,垂距最小的点可能
                    /// 落在可见表面之后很远处,拾取结果会跑到节点深处的包围盒附近
                    if (pickup && (t > time || (t == time && dist2 >= minDist2)))
                        continue;
                    minDist2        =   dist2;
                    time            =   t;
                    point           =   dpos;
                    pickup          =   true;
                    dist            =   FE::distance(dpos,ray.origin());
                    result.pickup   =   FEPickup::PR_Point;
                }
            }
            break;
        case PRI_LINES           :
            {
                for (size_t i = 0; i < nCount; i += 2)
                {
                    uint    index0  =   pIndex[i + 0];
                    uint    index1  =   pIndex[i + 1];

                    real3   dpos0   =   readPosition(pData + stride * index0,format);
                    real3   dpos1   =   readPosition(pData + stride * index1,format);
                    real3   seg[]   =   {dpos0,dpos1};
                    real3   ptRay;
                    real3   ptSet;

                    if (dpos0 == dpos1)
                        continue;
                    auto    res    =   ray.distance2(seg,&ptSet,&ptRay);
                    if (res.x > distTol2)
                        continue;
                    if (res.y > time)
                        continue;
                    time            =   res.y;
                    point           =   ptSet;
                    pickup          =   true;
                    dist            =   FE::distance(ptSet,ray.origin());
                    result.pickup   =   FEPickup::PR_Line;
                }
            }
            break;
        case PRI_TRIANGLES       :
            {
                for (size_t i = 0; i < nCount; i += 3)
                {
                    ushort3 index   =   ushort3(pIndex[i+0],pIndex[i+1],pIndex[i+2]);
                    real3   dpos0   =   readPosition(pData +index.x * stride,format);
                    real3   dpos1   =   readPosition(pData +index.y * stride,format);
                    real3   dpos2   =   readPosition(pData +index.z * stride,format);
                    real    t(0), u(0), v(0);
                    if (!ray.intersect(dpos0, dpos1, dpos2, &t, &u, &v))
                        continue;
                    if (t < 0)
                        continue;
                    if (time < t)
                        continue;
                    time            =   t;
                    point           =   ray.getPoint(t);
                    pickup          =   true;
                    dist            =   t;  
                    result.pickup   =   FEPickup::PR_Triangle;
                }
            }
            break;
        }
        if (pickup)
        {
            result.object   =   this;
            result.distance =   dist;
            result.point    =   point;
            result.time     =   time;
        }
        return  pickup;
    }
}

