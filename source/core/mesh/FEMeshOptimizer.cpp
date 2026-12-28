#include    "../../inc/mesh/FEMeshOptimizer.hpp"
#include    "../../inc/mesh/FEDrawArray.hpp"
#include    "../../inc/mesh/FEDrawElementUint8.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/mesh/FEDrawElementUint32.hpp"
#include    "../../inc/skin/asset/FESkin.hpp"
#include    "../../inc/FEContext.hpp"

#include    <algorithm>
#include    <atomic>
#include    <cmath>
#include    <cstring>
#include    <thread>
#include    <unordered_map>
#include    <unordered_set>
#include    <vector>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 单个属性缓冲的摘要,用于与顺序无关的比较
        /// </summary>
        struct  AttrDigest
        {
            uint32  _slot   =   0;
            uint32  _format =   0;
            uint64  _bytes  =   0;
            uint64  _hash   =   0;

            bool    operator <  (const AttrDigest& other) const
            {
                if (_slot != other._slot)       return  _slot   <   other._slot;
                if (_format != other._format)   return  _format <   other._format;
                if (_bytes != other._bytes)     return  _bytes  <   other._bytes;
                return  _hash < other._hash;
            }
        };

        /// <summary>
        /// 属性摘要列表
        /// </summary>
        using   AttrDigests =   std::vector<AttrDigest>;

        inline  uint64  hashBytes(uint64 h,const void* data,size_t size)
        {
            const   uint8*  ptr =   (const uint8*)data;
            while (size >= 8)
            {
                uint64  word    =   0;
                memcpy(&word,ptr,8);
                h   =   (h ^ word) * 0x100000001B3ull;
                h   ^=  h >> 29;
                ptr +=  8;
                size-=  8;
            }
            while (size-- > 0)
            {
                h   =   (h ^ *ptr++) * 0x100000001B3ull;
            }
            return  h;
        }

        inline  uint64  mixValue(uint64 h,uint64 value)
        {
            return  h ^ (value + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2));
        }

        inline  bool    isValidBuffer(const FEAttribyteBuffer& buffer)
        {
            return  buffer.buffer() != nullptr && buffer.length() > 0;
        }

        /// <summary>
        /// 汇总属性缓冲:总字节数 + 与顺序无关的桶内摘要
        /// </summary>
        bool    digestAttributes(const FEMesh& mesh,AttrDigests& attrs,uint64& bytes)
        {
            attrs.clear();
            bytes   =   0;
            for (const auto& var : mesh.buffers())
            {
                if (!isValidBuffer(var))
                    continue;
                AttrDigest  item;
                item._slot      =   uint32(var.attr().slot());
                item._format    =   uint32(var.attr().format());
                item._bytes     =   var.length();
                item._hash      =   hashBytes(0xCBF29CE484222325ull,var.data(),size_t(item._bytes));
                bytes          +=   item._bytes;
                attrs.emplace_back(item);
            }
            std::sort(attrs.begin(),attrs.end());
            return  !attrs.empty();
        }

        /// <summary>
        /// 图元摘要:类型/拓扑/绘制范围或索引数据;返回 false 表示该图元不参与合并
        /// </summary>
        bool    digestPrimitive(const FEPrimitive& pri,uint64& h,uint64& bytes)
        {
            if (pri.lod() != nullptr)
                return  false;
            h   =   mixValue(h,uint64(pri.type()));
            h   =   mixValue(h,uint64(pri.primitive()));
            switch (pri.type())
            {
            case DRAW_ARRAY:
                {
                    const   auto*   da  =   dynamic_cast<const FEDrawArray*>(&pri);
                    if (da == nullptr)
                        return  false;
                    h   =   mixValue(h,da->start());
                    h   =   mixValue(h,da->count());
                }
                break;
            case DRAW_ELEMENT_UINT8:
                {
                    const   auto*   de  =   dynamic_cast<const FEDrawElementUint8*>(&pri);
                    if (de == nullptr)
                        return  false;
                    const   auto&   index   =   de->index();
                    h       =   hashBytes(h,index.data(),index.size() * sizeof(index[0]));
                    bytes  +=   uint64(index.size() * sizeof(index[0]));
                }
                break;
            case DRAW_ELEMENT_UINT16:
                {
                    const   auto*   de  =   dynamic_cast<const FEDrawElementUint16*>(&pri);
                    if (de == nullptr)
                        return  false;
                    const   auto&   index   =   de->index();
                    h       =   hashBytes(h,index.data(),index.size() * sizeof(index[0]));
                    bytes  +=   uint64(index.size() * sizeof(index[0]));
                }
                break;
            case DRAW_ELEMENT_UINT32:
                {
                    const   auto*   de  =   dynamic_cast<const FEDrawElementUint32*>(&pri);
                    if (de == nullptr)
                        return  false;
                    const   auto&   index   =   de->index();
                    h       =   hashBytes(h,index.data(),index.size() * sizeof(index[0]));
                    bytes  +=   uint64(index.size() * sizeof(index[0]));
                }
                break;
            default:
                return  false;
            }
            return  true;
        }

        /// <summary>
        /// 网格是否允许参与合并
        /// </summary>
        bool    isMergeable(FEMesh& mesh)
        {
            /// 参数化几何保存的是参数而不是顶点,合并会改变存档语义
            if (mesh.geometry() != nullptr)
                return  false;
            if (mesh.primitives().empty())
                return  false;
            for (const auto& var : mesh.buffers())
            {
                const   auto    slot    =   var.attr().slot();
                if (slot == IS_VERTEX_BONE_INDEX || slot == IS_VERTEX_BONE_WEIGHT)
                    return  false;
            }
            for (const auto& pri : mesh.primitives())
            {
                if (pri == nullptr || pri->lod() != nullptr)
                    return  false;
            }
            return  true;
        }

        bool    equalAttributes(const FEMesh& a,const FEMesh& b)
        {
            size_t  countA  =   0;
            size_t  countB  =   0;
            for (const auto& var : a.buffers())
            {
                if (isValidBuffer(var))
                    ++  countA;
            }
            for (const auto& var : b.buffers())
            {
                if (isValidBuffer(var))
                    ++  countB;
            }
            if (countA != countB)
                return  false;

            for (const auto& va : a.buffers())
            {
                if (!isValidBuffer(va))
                    continue;
                bool    matched =   false;
                for (const auto& vb : b.buffers())
                {
                    if (!isValidBuffer(vb) || va.attr().slot() != vb.attr().slot())
                        continue;
                    if (va.attr().format() != vb.attr().format() || va.length() != vb.length())
                        return  false;
                    if (memcmp(va.data(),vb.data(),size_t(va.length())) != 0)
                        return  false;
                    matched =   true;
                    break;
                }
                if (!matched)
                    return  false;
            }
            return  true;
        }

        bool    equalPrimitive(const FEPrimitive& a,const FEPrimitive& b)
        {
            if (a.type() != b.type() || a.primitive() != b.primitive() || a.lod() != b.lod())
                return  false;
            switch (a.type())
            {
            case DRAW_ARRAY:
                {
                    const   auto*   pa  =   dynamic_cast<const FEDrawArray*>(&a);
                    const   auto*   pb  =   dynamic_cast<const FEDrawArray*>(&b);
                    return  pa != nullptr && pb != nullptr
                        &&  pa->start() == pb->start() && pa->count() == pb->count();
                }
            case DRAW_ELEMENT_UINT8:
                {
                    const   auto*   pa  =   dynamic_cast<const FEDrawElementUint8*>(&a);
                    const   auto*   pb  =   dynamic_cast<const FEDrawElementUint8*>(&b);
                    return  pa != nullptr && pb != nullptr
                        &&  pa->index().size() == pb->index().size()
                        &&  memcmp(pa->index().data(),pb->index().data(),
                                   pa->index().size() * sizeof(pa->index()[0])) == 0;
                }
            case DRAW_ELEMENT_UINT16:
                {
                    const   auto*   pa  =   dynamic_cast<const FEDrawElementUint16*>(&a);
                    const   auto*   pb  =   dynamic_cast<const FEDrawElementUint16*>(&b);
                    return  pa != nullptr && pb != nullptr
                        &&  pa->index().size() == pb->index().size()
                        &&  memcmp(pa->index().data(),pb->index().data(),
                                   pa->index().size() * sizeof(pa->index()[0])) == 0;
                }
            case DRAW_ELEMENT_UINT32:
                {
                    const   auto*   pa  =   dynamic_cast<const FEDrawElementUint32*>(&a);
                    const   auto*   pb  =   dynamic_cast<const FEDrawElementUint32*>(&b);
                    return  pa != nullptr && pb != nullptr
                        &&  pa->index().size() == pb->index().size()
                        &&  memcmp(pa->index().data(),pb->index().data(),
                                   pa->index().size() * sizeof(pa->index()[0])) == 0;
                }
            default:
                return  false;
            }
        }

        bool    equalMesh(const FEMesh& a,const FEMesh& b)
        {
            if (&a == &b)
                return  true;
            const   auto&   primesA =   a.primitives();
            const   auto&   primesB =   b.primitives();
            if (primesA.size() != primesB.size())
                return  false;
            for (size_t i = 0; i < primesA.size(); ++i)
            {
                if (!equalPrimitive(*primesA[i],*primesB[i]))
                    return  false;
            }
            return  equalAttributes(a,b);
        }

        /// <summary>
        /// 网格占用的顶点+索引字节
        /// </summary>
        uint64  meshBytes(const FEMesh& mesh)
        {
            uint64  total   =   0;
            for (const auto& var : mesh.buffers())
            {
                if (isValidBuffer(var))
                    total  +=   var.length();
            }
            for (const auto& pri : mesh.primitives())
            {
                if (pri == nullptr)
                    continue;
                switch (pri->type())
                {
                case DRAW_ELEMENT_UINT8:
                    if (auto* de = dynamic_cast<const FEDrawElementUint8*>(pri.get()))
                        total  +=   uint64(de->index().size());
                    break;
                case DRAW_ELEMENT_UINT16:
                    if (auto* de = dynamic_cast<const FEDrawElementUint16*>(pri.get()))
                        total  +=   uint64(de->index().size() * sizeof(uint16));
                    break;
                case DRAW_ELEMENT_UINT32:
                    if (auto* de = dynamic_cast<const FEDrawElementUint32*>(pri.get()))
                        total  +=   uint64(de->index().size() * sizeof(uint32));
                    break;
                default:
                    break;
                }
            }
            return  total;
        }

        /// <summary>
        /// 节点指针列表
        /// </summary>
        using   NodePtrs    =   std::vector<FENode*>;
        /// <summary>
        /// 网格指针集合,用于去重与跳过判定
        /// </summary>
        using   MeshSet     =   std::unordered_set<FEMesh*>;
        /// <summary>
        /// 网格指针列表
        /// </summary>
        using   MeshPtrs    =   std::vector<FEMesh*>;

        /// <summary>
        /// 并行 for:用原子索引把 [0,count) 分给各工作线程;规模小或单核时直接串行
        /// </summary>
        template<typename Fn>
        void    parallelFor(size_t count,Fn fn)
        {
            const   unsigned    hw      =   std::thread::hardware_concurrency();
            const   size_t      workers =   hw == 0 ? 1 : size_t(hw);
            if (count < 1024 || workers <= 1)
            {
                for (size_t i = 0; i < count; ++i)
                    fn(i);
                return;
            }
            std::atomic<size_t>     next{0};
            std::atomic<bool>       failed{false};
            auto    body    =   [&]()
            {
                try
                {
                    for (;;)
                    {
                        const   size_t  i   =   next.fetch_add(1);
                        if (i >= count)
                            break;
                        fn(i);
                    }
                }
                catch (...)
                {
                    /// 工作线程内异常不能外泄,失败后剩余索引按未处理对待
                    failed.store(true);
                }
            };
            std::vector<std::thread>    threads;
            threads.reserve(workers - 1);
            for (size_t t = 1; t < workers; ++t)
                threads.emplace_back(body);
            body();
            for (auto& thread : threads)
                thread.join();
        }

        /// <summary>
        /// 网格内容哈希;false 表示属性/图元含无法比较的数据,不能参与合并
        /// </summary>
        bool    hashMesh(const FEMesh& mesh,uint64& hash)
        {
            hash    =   0xCBF29CE484222325ull;

            uint64  attrBytes   =   0;
            AttrDigests attrs;
            if (!digestAttributes(mesh,attrs,attrBytes))
                return  false;

            hash    =   mixValue(hash,uint64(attrs.size()));
            for (const auto& attr : attrs)
            {
                hash    =   mixValue(hash,attr._slot);
                hash    =   mixValue(hash,attr._format);
                hash    =   mixValue(hash,attr._bytes);
                hash    =   mixValue(hash,attr._hash);
            }
            hash    =   mixValue(hash,uint64(mesh.primitives().size()));
            for (const auto& pri : mesh.primitives())
            {
                uint64  indexBytes  =   0;
                if (!digestPrimitive(*pri,hash,indexBytes))
                    return  false;
            }
            return  true;
        }

        /// <summary>
        /// 统计子树节点总数并标记被蒙皮保护的网格,用于一次性预分配
        /// </summary>
        size_t  countNodes(FENode* node,MeshSet& protectedMeshes)
        {
            if (node == nullptr)
                return  0;

            /// CPU 蒙皮会直接改写 mesh 顶点缓冲,被蒙皮节点引用的网格整体保护,不参与合并
            for (const auto& com : node->components())
            {
                if (dynamic_cast<const FESkin*>(com.get()) == nullptr)
                    continue;
                auto    mesh    =   node->mesh();
                if (mesh != nullptr)
                    protectedMeshes.emplace(mesh.get());
                break;
            }

            size_t  count   =   1;
            for (auto& child : node->children())
                count   +=  countNodes(child.get(),protectedMeshes);
            return  count;
        }

        void    collectNodes(FENode* node,NodePtrs& nodes)
        {
            if (node == nullptr)
                return;
            nodes.emplace_back(node);
            for (auto& child : node->children())
                collectNodes(child.get(),nodes);
        }

        /// <summary>
        /// 拓扑(图元/索引)一致
        /// </summary>
        bool    equalTopology(const FEMesh& a,const FEMesh& b)
        {
            const   auto&   primesA =   a.primitives();
            const   auto&   primesB =   b.primitives();
            if (primesA.size() != primesB.size())
                return  false;
            for (size_t i = 0; i < primesA.size(); ++i)
            {
                if (!equalPrimitive(*primesA[i],*primesB[i]))
                    return  false;
            }
            return  true;
        }

        /// <summary>
        /// 除位置/法线外的属性逐字节一致(UV/颜色/权重等不能被共享替换)
        /// </summary>
        bool    equalNonTransformAttributes(const FEMesh& a,const FEMesh& b)
        {
            size_t  countA  =   0;
            size_t  countB  =   0;
            for (const auto& var : a.buffers())
            {
                const   auto    slot    =   var.attr().slot();
                if (isValidBuffer(var) && slot != IS_VERTEX_POS && slot != IS_VERTEX_NOR)
                    ++  countA;
            }
            for (const auto& var : b.buffers())
            {
                const   auto    slot    =   var.attr().slot();
                if (isValidBuffer(var) && slot != IS_VERTEX_POS && slot != IS_VERTEX_NOR)
                    ++  countB;
            }
            if (countA != countB)
                return  false;
            for (const auto& va : a.buffers())
            {
                const   auto    slot    =   va.attr().slot();
                if (!isValidBuffer(va) || slot == IS_VERTEX_POS || slot == IS_VERTEX_NOR)
                    continue;
                bool    matched =   false;
                for (const auto& vb : b.buffers())
                {
                    const   auto    slotB   =   vb.attr().slot();
                    if (!isValidBuffer(vb) || slotB != slot)
                        continue;
                    if (va.attr().format() != vb.attr().format() || va.length() != vb.length())
                        return  false;
                    if (memcmp(va.data(),vb.data(),size_t(va.length())) != 0)
                        return  false;
                    matched =   true;
                    break;
                }
                if (!matched)
                    return  false;
            }
            return  true;
        }

        /// <summary>
        /// 位置缓冲(R32G32B32_FLOAT)
        /// </summary>
        const   FEAttribyteBuffer*  findBuffer(const FEMesh& mesh,FEInputSlot slot)
        {
            for (const auto& var : mesh.buffers())
            {
                if (isValidBuffer(var) && var.attr().slot() == slot)
                    return  &var;
            }
            return  nullptr;
        }

        /// ---------------- 变换匹配数学工具 ----------------
        struct  Vec3d
        {
            double  _x  =   0.0;
            double  _y  =   0.0;
            double  _z  =   0.0;
        };
        inline  Vec3d   operator -  (const Vec3d& a,const Vec3d& b) { return { a._x-b._x,a._y-b._y,a._z-b._z }; }
        inline  Vec3d   operator +  (const Vec3d& a,const Vec3d& b) { return { a._x+b._x,a._y+b._y,a._z+b._z }; }
        inline  Vec3d   operator *  (const Vec3d& a,double s)       { return { a._x*s,a._y*s,a._z*s }; }
        inline  double  dot3        (const Vec3d& a,const Vec3d& b) { return a._x*b._x + a._y*b._y + a._z*b._z; }
        inline  double  lengthSq3   (const Vec3d& a)                { return dot3(a,a); }

        /// <summary>
        /// 三维点列表
        /// </summary>
        using   Vec3ds      =   std::vector<Vec3d>;

        struct  Mat3d
        {
            double  _m[9]   =   {};     // row-major

            Vec3d   operator *  (const Vec3d& v) const
            {
                return  {   _m[0]*v._x + _m[1]*v._y + _m[2]*v._z,
                            _m[3]*v._x + _m[4]*v._y + _m[5]*v._z,
                            _m[6]*v._x + _m[7]*v._y + _m[8]*v._z };
            }
        };

        Mat3d   identity3()
        {
            Mat3d   m;
            m._m[0] =   1.0;
            m._m[4] =   1.0;
            m._m[8] =   1.0;
            return  m;
        }

        Mat3d   transpose3(const Mat3d& m)
        {
            Mat3d   r;
            for (int i = 0; i < 3; ++i)
            {
                for (int j = 0; j < 3; ++j)
                    r._m[i*3+j]  =   m._m[j*3+i];
            }
            return  r;
        }

        /// <summary>
        /// 对称矩阵 Jacobi 特征分解(最大 4x4),V 按列保存特征向量
        /// </summary>
        void    jacobiEigen(int n,double A[4][4],double V[4][4],double D[4])
        {
            for (int i = 0; i < n; ++i)
            {
                for (int j = 0; j < n; ++j)
                    V[i][j] =   (i == j ? 1.0 : 0.0);
            }
            for (int sweep = 0; sweep < 32; ++sweep)
            {
                double  off =   0.0;
                for (int i = 0; i < n; ++i)
                {
                    for (int j = i + 1; j < n; ++j)
                        off +=  fabs(A[i][j]);
                }
                if (off < 1e-14)
                    break;
                for (int p = 0; p < n; ++p)
                {
                    for (int q = p + 1; q < n; ++q)
                    {
                        const   double  apq =   A[p][q];
                        if (fabs(apq) < 1e-18)
                            continue;
                        const   double  app =   A[p][p];
                        const   double  aqq =   A[q][q];
                        const   double  theta   =   0.5 * (aqq - app) / apq;
                        const   double  t   =   (theta >= 0.0 ? 1.0 : -1.0) / (fabs(theta) + sqrt(theta*theta + 1.0));
                        const   double  c   =   1.0 / sqrt(t*t + 1.0);
                        const   double  s   =   t * c;
                        for (int k = 0; k < n; ++k)
                        {
                            const   double  akp =   A[k][p];
                            const   double  akq =   A[k][q];
                            A[k][p] =   c * akp - s * akq;
                            A[k][q] =   s * akp + c * akq;
                        }
                        for (int k = 0; k < n; ++k)
                        {
                            const   double  apk =   A[p][k];
                            const   double  aqk =   A[q][k];
                            A[p][k] =   c * apk - s * aqk;
                            A[q][k] =   s * apk + c * aqk;
                        }
                        for (int k = 0; k < n; ++k)
                        {
                            const   double  vkp =   V[k][p];
                            const   double  vkq =   V[k][q];
                            V[k][p] =   c * vkp - s * vkq;
                            V[k][q] =   s * vkp + c * vkq;
                        }
                    }
                }
            }
            for (int i = 0; i < n; ++i)
                D[i]    =   A[i][i];
        }

        /// <summary>
        /// mesh 的变换匹配特征:顶点、法线、重心、协方差特征值、分桶键
        /// </summary>
        struct  MeshFeature
        {
            Vec3ds  _points;
            Vec3ds  _normals;
            Vec3d               _center;
            double              _lambda[3]  =   { 0.0,0.0,0.0 };
            double              _diag       =   0.0;
            uint64              _baseKey    =   0;
            int                 _q1         =   0;
            int                 _q2         =   0;
            bool                _valid      =   false;
        };

        /// <summary>
        /// 网格到变换匹配特征的映射
        /// </summary>
        using   FeatureMap  =   std::unordered_map<FEMesh*,MeshFeature>;

        uint64  hashTopology(const FEMesh& mesh)
        {
            uint64  h   =   0xCBF29CE484222325ull;
            for (const auto& pri : mesh.primitives())
            {
                if (pri == nullptr)
                    return  0;
                uint64  bytes   =   0;
                if (!digestPrimitive(*pri,h,bytes))
                    return  0;
            }
            return  h;
        }

        uint64  hashPayload(const FEMesh& mesh)
        {
            uint64  h   =   0x84222325CBF29CE4ull;
            for (const auto& var : mesh.buffers())
            {
                if (!isValidBuffer(var))
                    continue;
                const   auto    slot    =   var.attr().slot();
                if (slot == IS_VERTEX_POS || slot == IS_VERTEX_NOR)
                    continue;
                h   =   mixValue(h,uint64(slot));
                h   =   mixValue(h,uint64(var.attr().format()));
                h   =   mixValue(h,uint64(var.length()));
                h   =   hashBytes(h,var.data(),size_t(var.length()));
            }
            return  h;
        }

        bool    buildFeature(FEMesh& mesh,const MeshDedupOption& option,MeshFeature& f)
        {
            f   =   MeshFeature();
            if (!isMergeable(mesh))
                return  false;
            const   auto*   pos =   findBuffer(mesh,IS_VERTEX_POS);
            if (pos == nullptr || pos->attr().format() != FMT_R32G32B32_FLOAT)
                return  false;
            const   size_t  count   =   size_t(pos->count());
            if (count < size_t(option._minVertices) || count == 0)
                return  false;
            const   float*  data    =   (const float*)pos->data();
            if (data == nullptr)
                return  false;
            f._points.resize(count);
            for (size_t i = 0; i < count; ++i)
                f._points[i]    =   { data[i*3+0],data[i*3+1],data[i*3+2] };

            const   uint64  topo    =   hashTopology(mesh);
            if (topo == 0)
                return  false;
            const   uint64  payload =   hashPayload(mesh);

            Vec3d   center;
            double  minv[3] =   {  1e300,1e300,1e300 };
            double  maxv[3] =   { -1e300,-1e300,-1e300 };
            for (const auto& p : f._points)
            {
                center  =   center + p;
                const   double  v[3]    =   { p._x,p._y,p._z };
                for (int k = 0; k < 3; ++k)
                {
                    if (v[k] < minv[k])     minv[k] =   v[k];
                    if (v[k] > maxv[k])     maxv[k] =   v[k];
                }
            }
            center  =   center * (1.0 / double(count));
            f._center   =   center;
            const   double  dx  =   maxv[0] - minv[0];
            const   double  dy  =   maxv[1] - minv[1];
            const   double  dz  =   maxv[2] - minv[2];
            f._diag =   sqrt(dx*dx + dy*dy + dz*dz);
            if (f._diag <= 1e-12)
                return  false;

            double  cov[4][4]   =   {};
            for (const auto& p : f._points)
            {
                const   Vec3d   q   =   p - center;
                cov[0][0]   +=  q._x * q._x;
                cov[0][1]   +=  q._x * q._y;
                cov[0][2]   +=  q._x * q._z;
                cov[1][1]   +=  q._y * q._y;
                cov[1][2]   +=  q._y * q._z;
                cov[2][2]   +=  q._z * q._z;
            }
            cov[1][0]   =   cov[0][1];
            cov[2][0]   =   cov[0][2];
            cov[2][1]   =   cov[1][2];
            double  vec[4][4]   =   {};
            double  val[4]      =   {};
            jacobiEigen(3,cov,vec,val);
            double  lambdas[3]  =   { val[0],val[1],val[2] };
            std::sort(lambdas,lambdas+3,[](double a,double b) { return a > b; });
            if (lambdas[0] <= 1e-12)
                return  false;
            f._lambda[0]    =   lambdas[0];
            f._lambda[1]    =   lambdas[1];
            f._lambda[2]    =   lambdas[2];
            const   double  r1  =   lambdas[1] / lambdas[0];
            const   double  r2  =   lambdas[2] / lambdas[0];
            f._q1   =   int(std::min(50.0,std::max(0.0,r1 * 50.0)));
            f._q2   =   int(std::min(50.0,std::max(0.0,r2 * 50.0)));

            if (const auto* nor = findBuffer(mesh,IS_VERTEX_NOR))
            {
                if (nor->attr().format() == FMT_R32G32B32_FLOAT && nor->count() == count)
                {
                    const   float*  ndata   =   (const float*)nor->data();
                    if (ndata != nullptr)
                    {
                        f._normals.resize(count);
                        for (size_t i = 0; i < count; ++i)
                            f._normals[i]   =   { ndata[i*3+0],ndata[i*3+1],ndata[i*3+2] };
                    }
                }
            }

            f._baseKey  =   mixValue(mixValue(mixValue(0xCBF29CE484222325ull,uint64(count)),topo),payload);
            f._valid    =   true;
            return  true;
        }

        /// <summary>
        /// 给定旋转求最优均匀缩放: s = Σ(Rx·y) / Σ‖x‖²
        /// </summary>
        double  fitScale(const MeshFeature& a,const MeshFeature& b,const Mat3d& R)
        {
            double  num =   0.0;
            double  den =   0.0;
            for (size_t i = 0; i < a._points.size(); ++i)
            {
                const   Vec3d   x   =   a._points[i] - a._center;
                const   Vec3d   y   =   b._points[i] - b._center;
                const   Vec3d   rx  =   R * x;
                num +=  dot3(rx,y);
                den +=  lengthSq3(x);
            }
            return  den > 1e-18 ? num / den : 0.0;
        }

        /// <summary>
        /// 残差 RMS / 包围盒对角线
        /// </summary>
        double  computeResidual(const MeshFeature& a,const MeshFeature& b,const Mat3d& R,double s,const Vec3d& t)
        {
            double  sum =   0.0;
            for (size_t i = 0; i < a._points.size(); ++i)
            {
                Vec3d   p   =   R * a._points[i];
                p   =   p * s + t;
                sum +=  lengthSq3(p - b._points[i]);
            }
            return  a._diag > 0.0 ? sqrt(sum / double(a._points.size())) / a._diag : 1e9;
        }

        /// <summary>
        /// Horn 四元数法求最优旋转(4x4 对称矩阵最大特征向量)
        /// </summary>
        Mat3d   hornRotation(const MeshFeature& a,const MeshFeature& b)
        {
            double  S[3][3] =   {};
            for (size_t i = 0; i < a._points.size(); ++i)
            {
                const   Vec3d   x   =   a._points[i] - a._center;
                const   Vec3d   y   =   b._points[i] - b._center;
                S[0][0] +=  x._x * y._x;
                S[0][1] +=  x._x * y._y;
                S[0][2] +=  x._x * y._z;
                S[1][0] +=  x._y * y._x;
                S[1][1] +=  x._y * y._y;
                S[1][2] +=  x._y * y._z;
                S[2][0] +=  x._z * y._x;
                S[2][1] +=  x._z * y._y;
                S[2][2] +=  x._z * y._z;
            }
            double  N[4][4] =   {};
            N[0][0] =   S[0][0] + S[1][1] + S[2][2];
            N[0][1] =   S[1][2] - S[2][1];
            N[0][2] =   S[2][0] - S[0][2];
            N[0][3] =   S[0][1] - S[1][0];
            N[1][1] =   S[0][0] - S[1][1] - S[2][2];
            N[1][2] =   S[0][1] + S[1][0];
            N[1][3] =   S[2][0] + S[0][2];
            N[2][2] =  -S[0][0] + S[1][1] - S[2][2];
            N[2][3] =   S[1][2] + S[2][1];
            N[3][3] =  -S[0][0] - S[1][1] + S[2][2];
            for (int i = 0; i < 4; ++i)
            {
                for (int j = i + 1; j < 4; ++j)
                    N[j][i] =   N[i][j];
            }
            double  V[4][4] =   {};
            double  D[4]    =   {};
            jacobiEigen(4,N,V,D);
            int best    =   0;
            for (int i = 1; i < 4; ++i)
            {
                if (D[i] > D[best])
                    best    =   i;
            }
            double  w   =   V[0][best];
            double  x   =   V[1][best];
            double  y   =   V[2][best];
            double  z   =   V[3][best];
            const   double  len =   sqrt(w*w + x*x + y*y + z*z);
            if (len < 1e-12)
                return  identity3();
            w /= len;   x /= len;   y /= len;   z /= len;
            Mat3d   R;
            R._m[0] =   1.0 - 2.0*(y*y + z*z);
            R._m[1] =   2.0*(x*y - w*z);
            R._m[2] =   2.0*(x*z + w*y);
            R._m[3] =   2.0*(x*y + w*z);
            R._m[4] =   1.0 - 2.0*(x*x + z*z);
            R._m[5] =   2.0*(y*z - w*x);
            R._m[6] =   2.0*(x*z - w*y);
            R._m[7] =   2.0*(y*z + w*x);
            R._m[8] =   1.0 - 2.0*(x*x + y*y);
            return  R;
        }

        void    quatFromMat(const Mat3d& R,double& w,double& x,double& y,double& z)
        {
            const   double  tr  =   R._m[0] + R._m[4] + R._m[8];
            if (tr > 0.0)
            {
                const   double  S   =   sqrt(tr + 1.0) * 2.0;
                w   =   0.25 * S;
                x   =   (R._m[7] - R._m[5]) / S;
                y   =   (R._m[2] - R._m[6]) / S;
                z   =   (R._m[3] - R._m[1]) / S;
            }
            else if (R._m[0] > R._m[4] && R._m[0] > R._m[8])
            {
                const   double  S   =   sqrt(1.0 + R._m[0] - R._m[4] - R._m[8]) * 2.0;
                w   =   (R._m[7] - R._m[5]) / S;
                x   =   0.25 * S;
                y   =   (R._m[1] + R._m[3]) / S;
                z   =   (R._m[2] + R._m[6]) / S;
            }
            else if (R._m[4] > R._m[8])
            {
                const   double  S   =   sqrt(1.0 + R._m[4] - R._m[0] - R._m[8]) * 2.0;
                w   =   (R._m[2] - R._m[6]) / S;
                x   =   (R._m[1] + R._m[3]) / S;
                y   =   0.25 * S;
                z   =   (R._m[5] + R._m[7]) / S;
            }
            else
            {
                const   double  S   =   sqrt(1.0 + R._m[8] - R._m[0] - R._m[4]) * 2.0;
                w   =   (R._m[3] - R._m[1]) / S;
                x   =   (R._m[2] + R._m[6]) / S;
                y   =   (R._m[5] + R._m[7]) / S;
                z   =   0.25 * S;
            }
        }

        FETransform makeCorrection(const Mat3d& R,double s,const Vec3d& t)
        {
            double  w =   1.0;
            double  x =   0.0;
            double  y =   0.0;
            double  z =   0.0;
            quatFromMat(R,w,x,y,z);
            FETransform corr;
            corr.setPosition(real3(real(t._x),real(t._y),real(t._z)));
            corr.setScale(real3(real(s)));
            corr.setRotation(quatr(real(w),real(x),real(y),real(z)));
            return  corr;
        }

        /// <summary>
        /// 法线一致性(旋转后的平均点积)
        /// </summary>
        double  normalAgreement(const MeshFeature& a,const MeshFeature& b,const Mat3d& R)
        {
            if (a._normals.empty() || b._normals.empty() || a._normals.size() != b._normals.size())
                return  1.0;
            double  sum =   0.0;
            for (size_t i = 0; i < a._normals.size(); ++i)
            {
                const   Vec3d   n   =   R * a._normals[i];
                const   Vec3d   m   =   b._normals[i];
                const   double  len =   sqrt(lengthSq3(n) * lengthSq3(m));
                if (len > 1e-12)
                    sum +=  dot3(n,m) / len;
            }
            return  sum / double(a._normals.size());
        }

        struct  MeshMatchResult
        {
            MeshMatchType   _type       =   MM_NONE;
            FETransform     _correction;
            double          _residual   =   0.0;
        };

        /// <summary>
        /// 判定两个拓扑一致的 mesh 能否经过 平移/缩放/旋转/相似 重合
        /// </summary>
        bool    matchMeshes(FEMesh& ma,FEMesh& mb,const MeshFeature& fa,const MeshFeature& fb,
                            const MeshDedupOption& option,MeshMatchResult& out)
        {
            if (fa._points.size() != fb._points.size() || fa._points.empty())
                return  false;
            if (!equalTopology(ma,mb) || !equalNonTransformAttributes(ma,mb))
                return  false;

            const   Mat3d   I   =   identity3();

            /// 1. 纯平移
            {
                const   Vec3d   t   =   fb._center - fa._center;
                const   double  res =   computeResidual(fa,fb,I,1.0,t);
                if (res <= option._tolerance && normalAgreement(fa,fb,I) >= 0.99)
                {
                    out._type       =   MM_TRANSLATE;
                    out._residual   =   res;
                    out._correction =   makeCorrection(I,1.0,t);
                    return  true;
                }
            }

            /// 2. 平移 + 均匀缩放
            if (option._maxMatchType >= MM_SCALE)
            {
                const   double  s   =   fitScale(fa,fb,I);
                if (s >= option._minScale && s <= option._maxScale)
                {
                    const   Vec3d   t   =   fb._center - (fa._center * s);
                    const   double  res =   computeResidual(fa,fb,I,s,t);
                    if (res <= option._tolerance && normalAgreement(fa,fb,I) >= 0.99)
                    {
                        out._type       =   MM_SCALE;
                        out._residual   =   res;
                        out._correction =   makeCorrection(I,s,t);
                        return  true;
                    }
                }
            }

            /// 3/4. 旋转;相似变换(Horn 的旋转方向约定不确定,正反各试一次)
            if (option._maxMatchType >= MM_ROTATE)
            {
                const   Mat3d   rot     =   hornRotation(fa,fb);
                const   Mat3d   cand[2] =   { rot,transpose3(rot) };
                if (option._maxMatchType >= MM_ROTATE)
                {
                    for (int i = 0; i < 2; ++i)
                    {
                        const   Vec3d   t   =   fb._center - (cand[i] * fa._center);
                        const   double  res =   computeResidual(fa,fb,cand[i],1.0,t);
                        if (res <= option._tolerance && normalAgreement(fa,fb,cand[i]) >= 0.99)
                        {
                            out._type       =   MM_ROTATE;
                            out._residual   =   res;
                            out._correction =   makeCorrection(cand[i],1.0,t);
                            return  true;
                        }
                    }
                }
                if (option._maxMatchType >= MM_SIMILARITY)
                {
                    for (int i = 0; i < 2; ++i)
                    {
                        const   double  s   =   fitScale(fa,fb,cand[i]);
                        if (s < option._minScale || s > option._maxScale)
                            continue;
                        const   Vec3d   t   =   fb._center - (cand[i] * fa._center) * s;
                        const   double  res =   computeResidual(fa,fb,cand[i],s,t);
                        if (res <= option._tolerance && normalAgreement(fa,fb,cand[i]) >= 0.99)
                        {
                            out._type       =   MM_SIMILARITY;
                            out._residual   =   res;
                            out._correction =   makeCorrection(cand[i],s,t);
                            return  true;
                        }
                    }
                }
            }
            return  false;
        }

        /// <summary>
        /// 变换匹配去重:严格去重之后执行,识别"顶点已被烘焙变换"的副本
        /// </summary>
        void    transformMatchPass(NodePtrs& nodes,const MeshSet& protectedMeshes,
                                   const MeshDedupOption& option,MeshDedupStats& stats)
        {
            if (!option._matchTransform || option._maxMatchType < MM_TRANSLATE)
                return;

            struct  Rep
            {
                FEMesh*             _mesh;
                const   MeshFeature*_feature;
                uint32              _wave;      // 所属批次,用于区分本批新增的规范网格
            };

            using   Reps                =   std::vector<Rep>;
            using   TransformBuckets    =   std::unordered_map<uint64,Reps>;
            using   MeshFeatures        =   std::vector<MeshFeature>;
            FeatureMap          features;
            TransformBuckets    buckets;

            auto    bucketKey   =   [](const MeshFeature& f,int q1,int q2)
            {
                return  mixValue(mixValue(f._baseKey,uint64(q1)),uint64(q2));
            };

            /// 1. 并行构建唯一网格的特征,匹配阶段只读访问,避免并发插入 map
            {
                MeshPtrs    meshes;
                MeshSet     seen;
                for (FENode* node : nodes)
                {
                    auto    mesh    =   node->mesh();
                    if (mesh == nullptr)
                        continue;
                    FEMesh* ptr =   mesh.get();
                    if (protectedMeshes.count(ptr) != 0)
                        continue;
                    if (!seen.insert(ptr).second)
                        continue;
                    meshes.emplace_back(ptr);
                }
                MeshFeatures    built(meshes.size());
                parallelFor(meshes.size(),[&](size_t i)
                {
                    buildFeature(*meshes[i],option,built[i]);
                });
                features.reserve(meshes.size());
                for (size_t i = 0; i < meshes.size(); ++i)
                    features.emplace(meshes[i],std::move(built[i]));
            }

            auto    featureOf   =   [&](FEMesh* mesh) -> const MeshFeature*
            {
                auto    itr =   features.find(mesh);
                if (itr == features.end())
                    return  nullptr;
                return  itr->second._valid ? &itr->second : nullptr;
            };

            /// 2. 分批并行:批内先并行完成与已有规范网格的比较,再按原顺序串行应用;
            ///    本批新增的规范网格在串行阶段补齐比较,最终结果与完全串行一致
            struct  NodeMatch
            {
                const   MeshFeature*    _feature    =   nullptr;
                FEMesh*                 _target     =   nullptr;
                MeshMatchResult         _match;
                int                     _cell       =   -1;     // 命中的邻域序号,-1 表示未命中
                bool                    _samePtr    =   false;  // 命中的是同一网格对象,无需合并
                bool                    _attempted  =   false;
            };

            const   size_t  kWave       =   2048;
            const   int     kCellCount  =   9;
            uint32  waveId  =   1;

            for (size_t begin = 0; begin < nodes.size(); begin += kWave,++waveId)
            {
                const   size_t  count   =   std::min(kWave,nodes.size() - begin);
                std::vector<NodeMatch>  results(count);

                parallelFor(count,[&](size_t k)
                {
                    NodeMatch&  res     =   results[k];
                    auto        mesh    =   nodes[begin + k]->mesh();
                    if (mesh == nullptr)
                        return;
                    FEMesh* ptr =   mesh.get();
                    if (protectedMeshes.count(ptr) != 0)
                        return;
                    const   MeshFeature*    fb  =   featureOf(ptr);
                    if (fb == nullptr)
                        return;
                    res._feature    =   fb;

                    for (int c = 0; c < kCellCount; ++c)
                    {
                        const   int q1  =   fb->_q1 + c / 3 - 1;
                        const   int q2  =   fb->_q2 + c % 3 - 1;
                        if (q1 < 0 || q1 > 50 || q2 < 0 || q2 > 50)
                            continue;
                        auto    itr =   buckets.find(bucketKey(*fb,q1,q2));
                        if (itr == buckets.end())
                            continue;
                        for (const auto& rep : itr->second)
                        {
                            if (rep._wave == waveId)
                                break;      // 本批新增的规范网格留给串行阶段
                            if (rep._mesh == ptr)
                            {
                                res._cell   =   c;
                                res._target =   ptr;
                                res._samePtr=   true;
                                return;
                            }
                            res._attempted  =   true;
                            MeshMatchResult mr;
                            if (!matchMeshes(*rep._mesh,*ptr,*rep._feature,*fb,option,mr))
                                continue;
                            res._cell   =   c;
                            res._target =   rep._mesh;
                            res._match  =   mr;
                            return;
                        }
                    }
                });

                for (size_t k = 0; k < count; ++k)
                {
                    NodeMatch&  res =   results[k];
                    if (res._feature == nullptr)
                        continue;
                    FENode* node    =   nodes[begin + k];
                    FEMesh* ptr     =   node->mesh().get();
                    const   MeshFeature*    fb  =   res._feature;

                    bool                merged      =   res._cell >= 0;
                    bool                samePtr     =   res._samePtr;
                    FEMesh*             target      =   res._target;
                    MeshMatchResult     matchResult =   res._match;

                    /// 本批新增的规范网格排在已有规范网格之后,按原顺序补齐比较
                    const   int scanCells   =   merged ? res._cell : kCellCount;
                    for (int c = 0; c < scanCells; ++c)
                    {
                        const   int q1  =   fb->_q1 + c / 3 - 1;
                        const   int q2  =   fb->_q2 + c % 3 - 1;
                        if (q1 < 0 || q1 > 50 || q2 < 0 || q2 > 50)
                            continue;
                        auto    itr =   buckets.find(bucketKey(*fb,q1,q2));
                        if (itr == buckets.end())
                            continue;
                        bool    hit =   false;
                        for (const auto& rep : itr->second)
                        {
                            if (rep._wave != waveId)
                                continue;
                            if (rep._mesh == ptr)
                            {
                                merged  =   true;
                                samePtr =   true;
                                hit     =   true;
                                break;
                            }
                            res._attempted  =   true;
                            MeshMatchResult mr;
                            if (!matchMeshes(*rep._mesh,*ptr,*rep._feature,*fb,option,mr))
                                continue;
                            merged      =   true;
                            samePtr     =   false;
                            target      =   rep._mesh;
                            matchResult =   mr;
                            hit         =   true;
                            break;
                        }
                        if (hit)
                            break;
                    }

                    if (merged)
                    {
                        if (samePtr)
                            continue;
                        /// setMesh 可能释放最后一个引用并销毁 ptr,必须在替换前统计字节数
                        const   uint64  bytes   =   meshBytes(*ptr);
                        node->setMesh(target);
                        node->transform()   =   node->transform().compose(matchResult._correction);
                        /// 直接改写 _local 不会置脏,手动标记后 update 才会重算世界矩阵
                        node->flags().addFlag(FENode::FLAG_PROP_TRANS
                                            | FENode::FLAG_PROP_SCALE
                                            | FENode::FLAG_PROP_ROT);
                        node->update();
                        ++  stats._mergedRefs;
                        stats._bytesSaved  +=  bytes;
                        switch (matchResult._type)
                        {
                        case MM_TRANSLATE:      ++  stats._translatedMerged;    break;
                        case MM_SCALE:          ++  stats._scaledMerged;        break;
                        case MM_ROTATE:         ++  stats._rotatedMerged;       break;
                        case MM_SIMILARITY:     ++  stats._similarityMerged;    break;
                        default:                break;
                        }
                        if (real(matchResult._residual) > stats._maxResidual)
                            stats._maxResidual  =   real(matchResult._residual);
                        continue;
                    }

                    if (res._attempted)
                        ++  stats._matchRejected;
                    buckets[bucketKey(*fb,fb->_q1,fb->_q2)].push_back({ ptr,fb,waveId });
                }
            }
        }
    }

    MeshDedupStats  FEMeshOptimizer::dedup(Node& root,bool logToConsole)
    {
        return  dedup(root,MeshDedupOption(),logToConsole);
    }

    MeshDedupStats  FEMeshOptimizer::dedup(Node& root,const MeshDedupOption& option,bool logToConsole)
    {
        Nodes   roots;
        if (root != nullptr)
            roots.emplace_back(root);
        return  dedup(roots,option,logToConsole);
    }

    MeshDedupStats  FEMeshOptimizer::dedup(Nodes& roots,bool logToConsole)
    {
        return  dedup(roots,MeshDedupOption(),logToConsole);
    }

    MeshDedupStats  FEMeshOptimizer::dedup(Nodes& roots,const MeshDedupOption& option,bool logToConsole)
    {
        MeshDedupStats  stats;
        MeshSet         protectedMeshes;
        size_t          nodeCount   =   0;
        for (auto& root : roots)
            nodeCount   +=  countNodes(root.get(),protectedMeshes);

        NodePtrs        nodes;
        nodes.reserve(nodeCount);
        for (auto& root : roots)
            collectNodes(root.get(),nodes);
        stats._nodes    =   uint32(nodes.size());

        /// <summary>
        /// 网格内容哈希索引
        /// </summary>
        using   MeshHashMap =   std::unordered_map<FEMesh*,uint64>;
        /// <summary>
        /// 按哈希分桶的节点列表
        /// </summary>
        using   NodeBuckets =   std::unordered_map<uint64,std::vector<FENode*>>;
        /// <summary>
        /// 桶列表
        /// </summary>
        using   NodeGroups  =   std::vector<std::vector<FENode*>>;
        /// <summary>
        /// 计数器数组
        /// </summary>
        using   Counts      =   std::vector<uint64>;

        /// 1. 收集唯一网格(受保护的网格不进入候选),保持首次出现顺序
        MeshPtrs    candidates;
        MeshSet     seenMeshes;
        for (FENode* node : nodes)
        {
            auto    mesh    =   node->mesh();
            if (mesh == nullptr)
                continue;
            FEMesh* ptr =   mesh.get();
            if (protectedMeshes.count(ptr) != 0)
                continue;
            if (!seenMeshes.insert(ptr).second)
                continue;
            candidates.emplace_back(ptr);
        }

        /// 2. 并行计算每个唯一网格的哈希与可合并性(百万级时的主要耗时)
        Counts  hashes(candidates.size(),0);
        std::vector<uint8>  mergeable(candidates.size(),0);
        parallelFor(candidates.size(),[&](size_t i)
        {
            mergeable[i]    =   (isMergeable(*candidates[i]) && hashMesh(*candidates[i],hashes[i])) ? 1 : 0;
        });

        /// 3. 建立哈希索引;不可合并的网格单独记录,按引用计数跳过
        MeshHashMap hashedMeshes;
        MeshSet     skippedMeshes;
        for (size_t i = 0; i < candidates.size(); ++i)
        {
            if (mergeable[i] == 0)
            {
                skippedMeshes.emplace(candidates[i]);
                continue;
            }
            hashedMeshes.emplace(candidates[i],hashes[i]);
        }

        /// 4. 统计引用量并按哈希分组节点;桶内节点顺序决定规范网格
        NodeBuckets bucketMap;
        for (FENode* node : nodes)
        {
            auto    mesh    =   node->mesh();
            if (mesh == nullptr)
                continue;
            ++  stats._meshRefs;
            FEMesh* ptr =   mesh.get();
            stats._bytesBefore     +=   meshBytes(*ptr);

            if (protectedMeshes.count(ptr) != 0 || skippedMeshes.count(ptr) != 0)
            {
                ++  stats._skipped;
                continue;
            }
            auto    itr =   hashedMeshes.find(ptr);
            if (itr == hashedMeshes.end())
            {
                ++  stats._skipped;
                continue;
            }
            bucketMap[itr->second].emplace_back(node);
        }

        NodeGroups  groups;
        groups.reserve(bucketMap.size());
        for (auto& kv : bucketMap)
            groups.emplace_back(std::move(kv.second));

        Counts  mergedCounts(groups.size(),0);
        Counts  savedBytes(groups.size(),0);

        /// 桶内串行合并:规范网格取桶内第一个不重复的网格
        auto    mergeSequential =   [&](std::vector<FENode*>& group,uint64& merged,uint64& saved)
        {
            MeshPtrs    canonical;
            for (FENode* node : group)
            {
                FEMesh* ptr     =   node->mesh().get();
                FEMesh* found   =   nullptr;
                for (FEMesh* candidate : canonical)
                {
                    if (equalMesh(*candidate,*ptr))
                    {
                        found   =   candidate;
                        break;
                    }
                }
                if (found == nullptr)
                {
                    canonical.emplace_back(ptr);
                    continue;
                }
                if (found == ptr)
                    continue;
                /// setMesh 可能释放最后一个引用并销毁 ptr,必须在替换前统计字节数
                const   uint64  bytes   =   meshBytes(*ptr);
                node->setMesh(found);
                ++  merged;
                saved   +=  bytes;
            }
        };

        /// 桶内并行合并:全体先与首个网格比较,残余(哈希碰撞)再串行处理
        auto    mergeParallel =   [&](std::vector<FENode*>& group,uint64& merged,uint64& saved)
        {
            FEMesh* first   =   group[0]->mesh().get();
            std::vector<uint8>  same(group.size(),0);
            parallelFor(group.size(),[&](size_t i)
            {
                same[i] =   equalMesh(*first,*group[i]->mesh()) ? 1 : 0;
            });
            std::vector<FENode*>    rest;
            for (size_t i = 0; i < group.size(); ++i)
            {
                if (same[i] == 0)
                {
                    rest.emplace_back(group[i]);
                    continue;
                }
                FEMesh* ptr =   group[i]->mesh().get();
                if (ptr == first)
                    continue;
                /// setMesh 可能释放最后一个引用并销毁 ptr,必须在替换前统计字节数
                const   uint64  bytes   =   meshBytes(*ptr);
                group[i]->setMesh(first);
                ++  merged;
                saved   +=  bytes;
            }
            if (!rest.empty())
                mergeSequential(rest,merged,saved);
        };

        /// 5. 桶多时按桶并行;桶少但单桶很大时,桶内并行比较
        const   unsigned    hw      =   std::thread::hardware_concurrency();
        const   size_t      workers =   hw == 0 ? 1 : size_t(hw);
        if (groups.size() >= workers * 2)
        {
            parallelFor(groups.size(),[&](size_t i)
            {
                mergeSequential(groups[i],mergedCounts[i],savedBytes[i]);
            });
        }
        else
        {
            for (size_t i = 0; i < groups.size(); ++i)
            {
                if (groups[i].size() >= 2048)
                    mergeParallel(groups[i],mergedCounts[i],savedBytes[i]);
                else
                    mergeSequential(groups[i],mergedCounts[i],savedBytes[i]);
            }
        }
        for (size_t i = 0; i < groups.size(); ++i)
        {
            stats._mergedRefs   +=  uint32(mergedCounts[i]);
            stats._bytesSaved   +=  savedBytes[i];
        }

        /// 严格去重之后的变换匹配:识别顶点已被烘焙变换的副本
        transformMatchPass(nodes,protectedMeshes,option,stats);

        /// 去重后的唯一网格数量(包含被保护/跳过合并的网格)
        MeshSet uniqueMeshes;
        for (FENode* node : nodes)
        {
            auto    mesh    =   node->mesh();
            if (mesh != nullptr)
                uniqueMeshes.emplace(mesh.get());
        }
        stats._uniqueMeshes =   uint32(uniqueMeshes.size());

        if (logToConsole && stats._meshRefs > 0)
        {
            const   double  savedMB =   double(stats._bytesSaved) / (1024.0 * 1024.0);
            const   double  percent =   stats._bytesBefore > 0
                                    ?   100.0 * double(stats._bytesSaved) / double(stats._bytesBefore)
                                    :   0.0;
            FEContext::instance().log().infor(
                "MeshDedup: nodes=%u refs=%u unique=%u merged=%u skipped=%u bytes=%llu saved=%.2f MB (%.1f%%)",
                stats._nodes,stats._meshRefs,stats._uniqueMeshes,stats._mergedRefs,stats._skipped,
                (unsigned long long)stats._bytesBefore,savedMB,percent);
            if (option._matchTransform)
            {
                FEContext::instance().log().infor(
                    "MeshDedup: match translate=%u scale=%u rotate=%u similarity=%u rejected=%u maxResidual=%.3e",
                    stats._translatedMerged,stats._scaledMerged,stats._rotatedMerged,
                    stats._similarityMerged,stats._matchRejected,double(stats._maxResidual));
            }
        }
        return  stats;
    }
}
