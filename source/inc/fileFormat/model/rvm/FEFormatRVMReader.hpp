#pragma     once
#include    "../../../FEStreamReader.hpp"
#include    "../../../FEReaderHelper.hpp"
#include    "../../../node/FENode.hpp"
#include    "../../../mesh/FEMeshBuilder.hpp"
#include    "../../../material/FEMaterialPBR.hpp"
#include    "../../../geometry/FEGeometryBox.hpp"
#include    "../../../geometry/FEGeometryCylinder.hpp"
#include    "../../../geometry/FEGeometrySphere.hpp"
#include    "../../../geometry/FEGeometryTorus.hpp"
#include    "../../../geometry/FEGeometryPRPY.hpp"
#include    "../../../geometry/FEGeometryPRRT.hpp"
#include    "../../../geometry/FEGeometryPRCN.hpp"
#include    "../../../geometry/FEGeometryPRCP.hpp"
#include    "../../../geometry/FEGeometryPRDH.hpp"
#include    "../../../math/FEEarcut.hpp"
#include    "FEFormatRVM.hpp"
#include    <map>
#include    <array>
#include    <unordered_map>
#include    <initializer_list>
#include    <cmath>
#include    <cstring>
#include    <algorithm>

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatRVMReader,"{7D0D3A9B-4C21-4F5E-9B7A-2E6C1F0A5D33}");

    /// <summary>
    /// AVEVA RVM(PDMS/Review)模型读取器。
    /// RVM 采用大端序存储,矩阵为 3x4(x/y/z 轴 + 原点),位置单位为米,
    /// 基本体尺寸参数单位为毫米;引擎为 Z-up,因此各基本体按 Y-up 建模后
    /// 在节点旋转上左乘 Y-up -> Z-up 的 -90 度 X 轴旋转。
    /// </summary>
    class   FEFormatRVMReader :public FEStreamReader
    {
    public:
        /// <summary>
        /// 颜色键 -> PBR 材质缓存表
        /// </summary>
        using   MaterialIndex   =   std::map<uint32,Material>;
        /// <summary>
        /// 全局配置键:解析时是否自动移除 mesh 叶子节点(默认 true)
        /// </summary>
        static  constexpr   const   char*   SettingRemoveMeshLeafNodes  =   "fileFormat/rvm/removeMeshLeafNodes";
        /// <summary>
        /// 读取器参数名:覆盖全局配置,控制本次解析是否移除 mesh 叶子节点
        /// </summary>
        static  constexpr   const   char*   ParamRemoveMeshLeafNodes    =   "removeMeshLeafNodes";
        /// <summary>
        /// 全局配置键:参数化基本体三角化时是否生成 UV(默认 false)
        /// </summary>
        static  constexpr   const   char*   SettingParametricUV         =   "fileFormat/rvm/parametricUV";
        /// <summary>
        /// 读取器参数名:覆盖全局配置,控制参数化基本体三角化是否生成 UV
        /// </summary>
        static  constexpr   const   char*   ParamParametricUV           =   "parametricUV";
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatRVMReader)
    public:
        /// <summary>
        /// 构造 RVM 读取器
        /// </summary>
        /// <param name="ctx">所属引擎上下文</param>
        FEFormatRVMReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        /// <summary>
        /// 拷贝构造:只复制基类读取器状态,不共享本次解析缓存
        /// </summary>
        /// <param name="other">被拷贝的读取器</param>
        FEFormatRVMReader(const FEFormatRVMReader& other)
            :FEStreamReader(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>格式描述列表(.rvm 与 .RVM 两种扩展名)</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 从文件加载 RVM 模型
        /// </summary>
        /// <param name="files">待加载的文件路径列表</param>
        /// <returns>每个文件解析出的根节点列表</returns>
        virtual Objects readFiles(const Strings& files) override
        {
            Objects result;
            for (auto& file : files)
            {
                FEReaderFile    reader(_ctx,file.c_str());
                if (!reader.isValid())
                {
                    LOG_ERR("RVM: open file failed: %s",file.c_str());
                    continue;
                }
                FEReaderHelper  helper(reader);
                Buffer          buffer  =   helper.read(_ctx);
                reader.close();
                auto    temp    =   readBuffers({buffer});
                result.insert(result.end(),temp.begin(),temp.end());
            }
            setProgress(real(1));
            return  result;
        }
        /// <summary>
        /// 从内存加载 RVM 模型
        /// </summary>
        /// <param name="buffers">待解析的内存缓冲区列表</param>
        /// <returns>每个缓冲区解析出的根节点列表</returns>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            Objects result;
            for (auto& buffer : buffers)
            {
                if (buffer == nullptr || buffer->length() == 0)
                    continue;
                Node    root    =   parse(buffer->data(),buffer->length());
                if (root != nullptr)
                    result.emplace_back(root);
            }
            /// 解析完成后立即释放内部缓存引用:读取器可能比场景/设备存活更久
            /// (如 FEViewer 的加载任务持有读取器),不能让它拖延节点与材质的释放
            _root   =   nullptr;
            _materials.clear();
            _meshCache.clear();
            setProgress(real(1));
            return  result;
        }
    public:
        /// <summary>
        /// 生成 RVM 支持的格式描述列表
        /// </summary>
        /// <returns>格式描述列表</returns>
        static  Formats formatList()
        {
            return  FERVMFomat::formats(UUIDOF(FEFormatRVMReader));
        }
    protected:
        /// <summary>
        /// 大端字节读取游标
        /// </summary>
        class   Cursor
        {
        public:
            /// <summary>
            /// 构造游标
            /// </summary>
            /// <param name="data">数据起始地址(不拥有所有权)</param>
            /// <param name="size">数据总字节数</param>
            Cursor(const uint8* data,uint64 size)
                :_data(data)
                ,_size(size)
            {}
            /// <summary>
            /// 游标是否仍有效
            /// </summary>
            /// <returns>true 表示未发生越界或读取失败</returns>
            inline  bool    ok() const
            {
                return  _ok;
            }
            /// <summary>
            /// 当前读取偏移
            /// </summary>
            /// <returns>已消费的字节数</returns>
            inline  uint64  pos() const
            {
                return  _pos;
            }
            /// <summary>
            /// 数据总字节数
            /// </summary>
            /// <returns>缓冲区长度</returns>
            inline  uint64  size() const
            {
                return  _size;
            }
            /// <summary>
            /// 把游标标记为失败
            /// </summary>
            inline  void    fail()
            {
                _ok =   false;
            }
            /// <summary>
            /// 检查剩余字节是否足够
            /// </summary>
            /// <param name="n">需要的字节数</param>
            /// <returns>true 表示可以安全读取 n 字节;不足时置失败</returns>
            inline  bool    need(uint64 n)
            {
                if (!_ok || n > _size || _pos > _size - n)
                {
                    _ok =   false;
                    return  false;
                }
                return  true;
            }
            /// <summary>
            /// 读取一个大端 uint32
            /// </summary>
            /// <returns>读到的值;越界返回 0 并置失败</returns>
            inline  uint32  u32()
            {
                if (!need(4))
                    return  0;
                const   uint8*  p   =   _data + _pos;
                _pos    +=  4;
                return  (uint32(p[0]) << 24) | (uint32(p[1]) << 16) | (uint32(p[2]) << 8) | uint32(p[3]);
            }
            /// <summary>
            /// 读取一个大端 float(按 uint32 位模式重解释)
            /// </summary>
            /// <returns>读到的浮点值;越界返回 0</returns>
            inline  float   f32()
            {
                uint32  v   =   u32();
                float   f   =   0.0f;
                std::memcpy(&f,&v,sizeof(f));
                return  f;
            }
            /// <summary>
            /// 批量读取大端 uint32:一次性校验长度,减少逐值边界检查
            /// </summary>
            /// <param name="out">输出数组</param>
            /// <param name="count">元素个数</param>
            /// <returns>true 表示读取成功</returns>
            inline  bool    u32s(uint32* out,size_t count)
            {
                if (!need(uint64(count) * 4))
                    return  false;
                const   uint8*  p   =   _data + _pos;
                for (size_t i = 0; i < count; ++i, p += 4)
                    out[i]  =   (uint32(p[0]) << 24) | (uint32(p[1]) << 16) | (uint32(p[2]) << 8) | uint32(p[3]);
                _pos    +=  uint64(count) * 4;
                return  true;
            }
            /// <summary>
            /// 批量读取大端 float:一次性校验长度,减少逐值边界检查
            /// </summary>
            /// <param name="out">输出数组</param>
            /// <param name="count">元素个数</param>
            /// <returns>true 表示读取成功</returns>
            inline  bool    f32s(float* out,size_t count)
            {
                if (!need(uint64(count) * 4))
                    return  false;
                const   uint8*  p   =   _data + _pos;
                for (size_t i = 0; i < count; ++i, p += 4)
                {
                    const   uint32  v   =   (uint32(p[0]) << 24) | (uint32(p[1]) << 16) | (uint32(p[2]) << 8) | uint32(p[3]);
                    std::memcpy(&out[i],&v,sizeof(float));
                }
                _pos    +=  uint64(count) * 4;
                return  true;
            }
            /// <summary>
            /// 跳过指定字节数
            /// </summary>
            /// <param name="n">跳过的字节数</param>
            /// <returns>true 表示跳过成功</returns>
            inline  bool    skip(uint64 n)
            {
                if (!need(n))
                    return  false;
                _pos    +=  n;
                return  true;
            }
            /// <summary>
            /// 定位到绝对偏移
            /// </summary>
            /// <param name="n">目标绝对偏移(字节)</param>
            /// <returns>true 表示偏移在数据范围内</returns>
            inline  bool    seek(uint64 n)
            {
                if (!_ok || n > _size)
                {
                    _ok =   false;
                    return  false;
                }
                _pos    =   n;
                return  true;
            }
            /// <summary>
            /// 读取标识:普通 4 字符;END 只有 3 字符且不消费后续的版本字段。
            /// 大端 uint32 的低字节即字符,4 个标识字符分别位于 4*i+3,
            /// 因此一次校验 12/16 字节即可取出全部字符,无需逐字读取。
            /// </summary>
            /// <param name="out">输出缓冲区,至少 5 字节,返回后以 0 结尾</param>
            /// <returns>true 表示标识读取成功</returns>
            inline  bool    identifier(char out[5])
            {
                out[0]  =   out[1]  =   out[2]  =   out[3]  =   0;
                if (!need(12))
                    return  false;
                const   uint8*  p   =   _data + _pos;
                out[0]  =   char(p[3]);
                out[1]  =   char(p[7]);
                out[2]  =   char(p[11]);
                if (out[0] == 'E' && out[1] == 'N' && out[2] == 'D')
                {
                    _pos    +=  12;
                    return  true;
                }
                if (!need(16))
                    return  false;
                out[3]  =   char(p[15]);
                _pos    +=  16;
                return  true;
            }
            /// <summary>
            /// 读取字符串:uint32 为 4 字节字数量,字符以 0 补齐到 4 字节边界
            /// </summary>
            /// <returns>读出的字符串(遇到 0 或数据末端截断)</returns>
            inline  String  string()
            {
                uint32  words   =   u32();
                uint64  bytes   =   uint64(words) * 4;
                if (!need(bytes))
                    return  {};
                const   uint8*  p   =   _data + _pos;
                _pos    +=  bytes;
                uint64  len     =   0;
                while (len < bytes && p[len] != 0)
                    ++  len;
                return  String((const char*)p,size_t(len));
            }
            /// <summary>
            /// 跳过未知块:块首 uint32 为下一块的绝对偏移
            /// </summary>
            /// <returns>true 表示成功定位到下一块</returns>
            inline  bool    readOther()
            {
                uint32  next    =   u32();
                if (!_ok || !skip(8))
                    return  false;
                if (next == 0 || next <= _pos)
                    return  false;
                return  seek(next);
            }
        protected:
            /// <summary>
            /// 数据起始指针(不拥有所有权)
            /// </summary>
            const   uint8*  _data   =   nullptr;
            /// <summary>
            /// 数据总字节数
            /// </summary>
            uint64          _size   =   0;
            /// <summary>
            /// 当前读取偏移
            /// </summary>
            uint64          _pos    =   0;
            /// <summary>
            /// 游标是否仍有效
            /// </summary>
            bool            _ok     =   true;
        };
        /// <summary>
        /// 节点变换(分解后的 TRS)
        /// </summary>
        struct  PrimXform
        {
            /// <summary>
            /// 平移(米)
            /// </summary>
            real3   translation =   real3(0.0);
            /// <summary>
            /// 缩放(单位网格 -> 真实尺寸)
            /// </summary>
            real3   scale       =   real3(1.0);
            /// <summary>
            /// 旋转四元数
            /// </summary>
            quatr   rotation    =   quatr(1.0,0.0,0.0,0.0);
        };
        /// <summary>
        /// 组上下文:节点延迟创建,空组不生成节点
        /// </summary>
        struct  GroupCtx
        {
            /// <summary>
            /// 延迟创建的组节点;nullptr 表示尚未创建
            /// </summary>
            Node    node        =   nullptr;
            /// <summary>
            /// 组名,用作节点名
            /// </summary>
            String  name;
            /// <summary>
            /// 组颜色(调色板索引解析后的 RGBA)
            /// </summary>
            float4  color       =   float4(0.8f,0.8f,0.8f,1.0f);
            /// <summary>
            /// 组内已挂接的基本体数量,用于生成唯一子节点名
            /// </summary>
            size_t  primCount   =   0;
        };
        /// <summary>
        /// 面片顶点:位置 + 法线
        /// </summary>
        using   FacetVertex     =   std::pair<float3,float3>;
        /// <summary>
        /// 面片轮廓:首尾相接的顶点序列
        /// </summary>
        using   FacetContour    =   std::vector<FacetVertex>;
        /// <summary>
        /// 面片多边形:首个轮廓为外环,其余为内孔
        /// </summary>
        using   FacetPolygon    =   std::vector<FacetContour>;
        /// <summary>
        /// 面片顶点去重键:位置 + 法线(按 float 位模式)
        /// </summary>
        using   FacetVertexKey  =   std::array<uint32,6>;
        /// <summary>
        /// 面片顶点去重键哈希(FNV-1a)
        /// </summary>
        struct  FacetVertexHash
        {
            /// <summary>
            /// 计算顶点键哈希
            /// </summary>
            /// <param name="key">位置 + 法线的位模式</param>
            /// <returns>哈希值</returns>
            size_t  operator()(const FacetVertexKey& key) const
            {
                size_t  hash    =   size_t(14695981039346656037ull);
                for (uint32 value : key)
                {
                    hash    ^=  size_t(value);
                    hash    *=  size_t(1099511628211ull);
                }
                return  hash;
            }
        };
        /// <summary>
        /// 面片顶点去重表:顶点键 -> 输出顶点索引
        /// </summary>
        using   FacetVertexMap  =   std::unordered_map<FacetVertexKey,uint32,FacetVertexHash>;
        /// <summary>
        /// Mesh 缓存键:首个元素为基本体类型,其余为归一化后的参数
        /// </summary>
        using   MeshKey         =   std::array<long long,10>;
        /// <summary>
        /// Mesh 缓存键哈希(FNV-1a):避免有序 map 对 10 个 long long 的逐项比较
        /// </summary>
        struct  MeshKeyHash
        {
            /// <summary>
            /// 计算缓存键哈希
            /// </summary>
            /// <param name="key">基本体类型 + 量化参数</param>
            /// <returns>哈希值</returns>
            size_t  operator()(const MeshKey& key) const
            {
                size_t  hash    =   size_t(14695981039346656037ull);
                for (long long value : key)
                {
                    hash    ^=  size_t(value);
                    hash    *=  size_t(1099511628211ull);
                }
                return  hash;
            }
        };
        /// <summary>
        /// 基本体网格 + 单位缩放:网格按归一化参数生成,缩放把几何还原到真实尺寸
        /// </summary>
        struct  PrimMesh
        {
            /// <summary>
            /// 归一化尺寸的基本体网格
            /// </summary>
            Mesh    mesh    =   nullptr;
            /// <summary>
            /// 把归一化网格还原到真实尺寸的缩放
            /// </summary>
            real3   scale   =   real3(1.0);
        };
    protected:
        /// <summary>
        /// 颜色键 -> PBR 材质缓存(同色基本体共享材质)
        /// </summary>
        MaterialIndex   _materials;
        /// <summary>
        /// 参数化基本体 Mesh 缓存:key 为 kind + 归一化参数,同参数共享同一个 Mesh
        /// </summary>
        std::unordered_map<MeshKey,Mesh,MeshKeyHash>  _meshCache;
        /// <summary>
        /// 本次解析的 PRIM 总数
        /// </summary>
        size_t          _primTotal      =   0;
        /// <summary>
        /// 本次实际创建的 Mesh 数(与 PRIM 数对比可看共享效果)
        /// </summary>
        size_t          _meshCreated    =   0;
        /// <summary>
        /// 本次解析移除的 mesh 叶子节点数
        /// </summary>
        size_t          _leafCollapsed  =   0;
        /// <summary>
        /// 本次解析是否移除 mesh 叶子节点(参数 > 全局配置 > 默认 true)
        /// </summary>
        bool            _removeMeshLeafNodes   =   true;
        /// <summary>
        /// 本次解析参数化基本体是否生成 UV(参数 > 全局配置 > 默认 false);
        /// 参数化网格不落盘,UV 只在运行时重建顶点时生效
        /// </summary>
        bool            _parametricUV          =   false;
        /// <summary>
        /// RVM 256 色调色板(RGB 三字节一组,分量取值 0~100)
        /// </summary>
        uint8           _palette[256 * 3]   =   {0};
        /// <summary>
        /// 当前解析的 RVM 字节数,用于按游标位置上报加载进度
        /// </summary>
        uint64          _totalSize          =   0;
        /// <summary>
        /// 上次上报的进度值,用于节流进度回调
        /// </summary>
        real            _lastProgress       =   real(0);
    protected:
        /// <summary>
        /// 按已消费字节数上报进度(进度条订阅读取器的 progress)。
        /// 面片顶点按多边形上报,这里按千分位节流,避免每条面片都触发一次进度回调。
        /// </summary>
        /// <param name="cur">大端字节游标</param>
        void    reportProgress(const Cursor& cur)
        {
            const   uint64  total   =   _totalSize > 0 ? _totalSize : 1;
            const   real    value   =   real(cur.pos() < total ? cur.pos() : total) / real(total);
            if (value < real(1) && value - _lastProgress < real(0.001))
                return;
            _lastProgress   =   value;
            setProgress(value);
        }
        /// <summary>
        /// 按 "a/b/c" 路径只读查找配置项:逐级 find,任一层缺失返回 nullptr。
        /// 不用 FESetting::get 是为了避免在工作线程里创建配置节点。
        /// </summary>
        /// <param name="setting">全局配置</param>
        /// <param name="path">配置项路径</param>
        /// <returns>配置项;路径不存在返回 nullptr</returns>
        static  const   FESetting::Item*    findSetting(const FESetting& setting,const char* path)
        {
            const   FESetting::Item*    item    =   setting.root();
            const   char*               cur     =   path;
            while (item != nullptr && cur != nullptr && *cur != '\0')
            {
                const   char*   sep =   std::strchr(cur,'/');
                const   size_t  len =   sep != nullptr ? size_t(sep - cur) : std::strlen(cur);
                const   String  name(cur,len);
                item    =   item->find(name.c_str());
                cur     =   sep != nullptr ? sep + 1 : nullptr;
            }
            return  item;
        }
        /// <summary>
        /// 解析选项:是否移除 mesh 叶子节点。
        /// 优先级:读取器参数 removeMeshLeafNodes > 全局配置 fileFormat/rvm/removeMeshLeafNodes > 默认开启。
        /// </summary>
        /// <returns>true 表示移除 mesh 叶子节点</returns>
        bool    resolveRemoveMeshLeafNodes()
        {
            auto    value   =   param(ParamRemoveMeshLeafNodes);
            if (std::holds_alternative<bool>(value))
                return  std::get<bool>(value);
            const   FESetting&          setting =   _ctx.setting();
            const   FESetting::Item*    item    =   findSetting(setting,SettingRemoveMeshLeafNodes);
            if (item != nullptr)
                return  item->value<bool>(true);
            return  true;
        }
        /// <summary>
        /// 解析选项:参数化基本体三角化是否生成 UV。
        /// 优先级:读取器参数 parametricUV > 全局配置 fileFormat/rvm/parametricUV > 默认不生成。
        /// </summary>
        /// <returns>true 表示生成 UV</returns>
        bool    resolveParametricUV()
        {
            auto    value   =   param(ParamParametricUV);
            if (std::holds_alternative<bool>(value))
                return  std::get<bool>(value);
            const   FESetting&          setting =   _ctx.setting();
            const   FESetting::Item*    item    =   findSetting(setting,SettingParametricUV);
            if (item != nullptr)
                return  item->value<bool>(false);
            return  false;
        }
        /// <summary>
        /// 重置本次加载状态并解析一个 RVM:校验 HEAD/MODL 头,循环分发 CNTB/PRIM/COLR 块直到 END
        /// </summary>
        /// <param name="data">RVM 原始字节数据</param>
        /// <param name="size">数据字节数</param>
        /// <returns>解析出的根节点;头非法或读取失败返回 nullptr</returns>
        Node    parse(const uint8* data,uint64 size)
        {
            Cursor  cur(data,size);
            _totalSize  =   size;
            setProgress(real(0));
            resetPalette();
            _materials.clear();
            _meshCache.clear();
            _primTotal      =   0;
            _meshCreated    =   0;
            _leafCollapsed  =   0;
            _lastProgress   =   real(0);
            _stack.clear();
            _removeMeshLeafNodes    =   resolveRemoveMeshLeafNodes();
            _parametricUV           =   resolveParametricUV();

            /// HEAD 头:魔数 + 5 个字符串(第 5 个为编码,可选)
            char    id[5]   =   {0};
            if (!cur.identifier(id) || std::strcmp(id,"HEAD") != 0)
            {
                LOG_ERR("RVM: invalid header(only binary rvm is supported)");
                return  nullptr;
            }
            const   uint64  headNext    =   cur.u32();
            cur.u32();
            cur.u32();
            cur.string();
            cur.string();
            cur.string();
            cur.string();
            if (cur.pos() < headNext)
                cur.string();
            if (cur.pos() < headNext)
                cur.seek(headNext);

            /// MODL 块
            if (!cur.identifier(id) || std::strcmp(id,"MODL") != 0)
            {
                LOG_ERR("RVM: MODL chunk not found");
                return  nullptr;
            }
            cur.u32();
            cur.u32();
            cur.u32();
            const   String  projectName =   cur.string();
            cur.string();
            if (!cur.ok())
                return  nullptr;

            Node    root    =   new FENode(_ctx);
            root->setName(projectName);
            _root           =   root;

            /// 模型上下文入栈:顶层基本体直接挂到根节点
            GroupCtx    modelCtx;
            modelCtx.node   =   root;
            modelCtx.name   =   projectName;
            _stack.emplace_back(modelCtx);

            while (cur.ok())
            {
                if (isCanceled())
                    break;
                if (!cur.identifier(id))
                    break;
                if (std::strcmp(id,"END") == 0)
                    break;
                else if (std::strcmp(id,"CNTB") == 0)
                {
                    if (!parseGroup(cur))
                        break;
                }
                else if (std::strcmp(id,"PRIM") == 0)
                {
                    if (!parsePrimitive(cur))
                        break;
                }
                else if (std::strcmp(id,"COLR") == 0)
                {
                    if (!parseColor(cur))
                        break;
                }
                else if (!cur.readOther())
                {
                    break;
                }
                reportProgress(cur);
            }
            _stack.clear();
            if (!cur.ok())
                LOG_WAR("RVM: parse truncated at %llu/%llu",(unsigned long long)cur.pos(),(unsigned long long)size);
            LOG_INF("RVM: primitives %zu, meshes %zu, mesh leaf removed %zu",
                    _primTotal,_meshCreated,_leafCollapsed);
            return  root;
        }
        /// <summary>
        /// 解析 CNTB 组:读取组名/颜色后递归处理 PRIM/CNTB/COLR 直到 CNTE
        /// </summary>
        /// <param name="cur">大端字节游标</param>
        /// <returns>true 表示组完整闭合且游标仍有效</returns>
        bool    parseGroup(Cursor& cur)
        {
            const   uint32  next    =   cur.u32();
            cur.u32();
            cur.u32();
            GroupCtx    ctx;
            ctx.name    =   cur.string();
            for (uint i = 0; i < 3; ++i)
                cur.f32();
            const   uint32  colorIndex  =   cur.u32();
            uint32          alpha       =   255;
            if (cur.pos() < next && cur.ok())
            {
                const   uint32  value   =   cur.u32();
                alpha   =   (value >> 24) & 0xFF;
            }
            ctx.color   =   paletteColor(colorIndex,uint8(alpha));
            _stack.emplace_back(std::move(ctx));

            bool    closed  =   false;
            while (cur.ok())
            {
                char    id[5]   =   {0};
                if (!cur.identifier(id))
                    break;
                if (std::strcmp(id,"CNTB") == 0)
                {
                    if (!parseGroup(cur))
                        break;
                }
                else if (std::strcmp(id,"PRIM") == 0)
                {
                    if (!parsePrimitive(cur))
                        break;
                }
                else if (std::strcmp(id,"COLR") == 0)
                {
                    if (!parseColor(cur))
                        break;
                }
                else if (std::strcmp(id,"CNTE") == 0)
                {
                    cur.skip(12);
                    closed  =   true;
                    break;
                }
                else if (!cur.readOther())
                {
                    break;
                }
                /// 组内每个块都上报一次:顶层可能只有一个 CNTB,
                /// 只在顶层循环上报会让进度从 0 直接跳到 100%
                reportProgress(cur);
            }
            /// 组闭合后处理 mesh 叶子节点:组内只有一个基本体时,
            /// 组节点直接承载该基本体的网格/材质/变换,省去多余的叶子层
            if (closed && _removeMeshLeafNodes)
                collapseSinglePrimitive(_stack.back());
            _stack.pop_back();
            return  closed && cur.ok();
        }
        /// <summary>
        /// 解析 PRIM 基本体:块偏移 + 类型 + 3x4 矩阵 + 包围盒 + 类型参数;
        /// kind 11 为面片组,1~10 为参数化基本体,未知类型按块偏移跳过
        /// </summary>
        /// <param name="cur">大端字节游标</param>
        /// <returns>true 表示基本体解析成功(或已按偏移安全跳过)</returns>
        bool    parsePrimitive(Cursor& cur)
        {
            const   uint64  start   =   cur.pos();
            /// 块头 4 个 uint32:下一块偏移 + 2 个保留字段 + 基本体类型
            uint32  head[4]         =   {0,0,0,0};
            if (!cur.u32s(head,4))
                return  false;
            const   uint32  next    =   head[0];
            const   uint32  kind    =   head[3];
            float   matrix[12]      =   {0};
            float   bbox[6]         =   {0};
            if (!cur.f32s(matrix,12) || !cur.f32s(bbox,6))
                return  false;

            if (kind == 11)
            {
                std::vector<FacetPolygon>   polygons;
                if (!readFacetGroup(cur,polygons))
                    return  false;
                buildFacet(polygons,matrix,bbox);
                ++  _primTotal;
            }
            else
            {
                static  const   uint    argCounts[10]  =   {7,3,4,3,2,2,9,2,1,2};
                if (kind < 1 || kind > 10)
                {
                    /// 未知基本体:按块偏移跳过
                    if (next > start && next <= cur.size())
                        return  cur.seek(next);
                    return  false;
                }
                float   args[9] =   {0};
                const   uint    count   =   argCounts[kind - 1];
                if (!cur.f32s(args,count))
                    return  false;
                ++  _primTotal;
                const   PrimMesh    prim    =   buildParametric(kind,args);
                if (prim.mesh != nullptr)
                    attachPrimitive(prim.mesh,primitiveXform(kind,args,matrix,prim.scale));
            }
            /// 跳过块内多余数据(兼容更高版本追加字段)
            if (next > start && next <= cur.size() && next > cur.pos())
                cur.seek(next);
            return  cur.ok();
        }
        /// <summary>
        /// 读取面片组:多边形 -> 轮廓 -> 顶点(位置 + 法线)
        /// </summary>
        /// <param name="cur">大端字节游标</param>
        /// <param name="polygons">输出的多边形列表(每个多边形含若干轮廓)</param>
        /// <returns>true 表示读取完整</returns>
        bool    readFacetGroup(Cursor& cur,std::vector<FacetPolygon>& polygons)
        {
            const   uint32  count   =   cur.u32();
            if (!cur.ok() || count > 10000000)
                return  false;
            polygons.reserve(size_t(count));
            for (uint32 i = 0; i < count; ++i)
            {
                FacetPolygon    polygon;
                const   uint32  contours    =   cur.u32();
                if (!cur.ok() || contours > 100000)
                    return  false;
                polygon.resize(size_t(contours));
                for (auto& contour : polygon)
                {
                    const   uint32  vertices    =   cur.u32();
                    if (!cur.ok() || vertices > 1000000)
                        return  false;
                    contour.resize(size_t(vertices));
                    /// 每个顶点 6 个 float(位置 + 法线),批量读取只做一次边界检查
                    float   values[6]   =   {0};
                    for (auto& vertex : contour)
                    {
                        if (!cur.f32s(values,6))
                            return  false;
                        vertex.first    =   float3(values[0],values[1],values[2]);
                        vertex.second   =   float3(values[3],values[4],values[5]);
                    }
                }
                polygons.emplace_back(std::move(polygon));
                /// 面片组的顶点数据量占整体比例最大,按多边形上报进度
                reportProgress(cur);
            }
            return  cur.ok();
        }
        /// <summary>
        /// 解析 COLR 调色板覆盖块,按索引写入 256 色调色板
        /// </summary>
        /// <param name="cur">大端字节游标</param>
        /// <returns>true 表示读取完整</returns>
        bool    parseColor(Cursor& cur)
        {
            cur.skip(12);
            const   uint32  index   =   cur.u32();
            const   uint32  color   =   cur.u32();
            if (!cur.ok())
                return  false;
            if (index < 256)
            {
                _palette[index * 3 + 0] =   uint8((color >> 24) & 0xFF);
                _palette[index * 3 + 1] =   uint8((color >> 16) & 0xFF);
                _palette[index * 3 + 2] =   uint8((color >> 8) & 0xFF);
            }
            return  true;
        }
        /// <summary>
        /// 调色板索引 -> 线性颜色:调色板分量取值 0~100,除以 100 归一化
        /// </summary>
        /// <param name="index">调色板索引,越界按 0 处理</param>
        /// <param name="alpha">透明度(0~255)</param>
        /// <returns>RGBA 线性颜色</returns>
        float4  paletteColor(uint32 index,uint8 alpha) const
        {
            if (index > 255)
                index   =   0;
            const   float   r   =   float(_palette[index * 3 + 0]) / 100.0f;
            const   float   g   =   float(_palette[index * 3 + 1]) / 100.0f;
            const   float   b   =   float(_palette[index * 3 + 2]) / 100.0f;
            return  float4(r,g,b,float(alpha) / 255.0f);
        }
        /// <summary>
        /// RVM 矩阵 -> 引擎节点变换。
        /// 矩阵按列存储 x/y/z 轴与原点的 12 个浮点数;
        /// 基本体以 Y-up 建模,左乘 -90 度 X 轴旋转对齐 RVM/引擎的 Z-up。
        /// </summary>
        /// <param name="matrix">RVM 3x4 矩阵(3 个轴向 + 原点)</param>
        /// <param name="kind">基本体类型(决定轴向修正)</param>
        /// <returns>分解后的平移/缩放/旋转</returns>
        static  PrimXform   makeXform(const float matrix[12],uint32 kind)
        {
            mat4r   mat(real(1.0));
            real*   p   =   &mat[0][0];
            p[0]    =   real(matrix[0]);    p[1]    =   real(matrix[1]);    p[2]    =   real(matrix[2]);
            p[4]    =   real(matrix[3]);    p[5]    =   real(matrix[4]);    p[6]    =   real(matrix[5]);
            p[8]    =   real(matrix[6]);    p[9]    =   real(matrix[7]);    p[10]   =   real(matrix[8]);
            p[12]   =   real(matrix[9]);    p[13]   =   real(matrix[10]);   p[14]   =   real(matrix[11]);

            /// 各基本体本地轴向约定不同:
            ///   PRRT(3) 环在 XZ 平面,需要 +90 度 X 旋转把 Y-up 映射到 Z-up;
            ///   FETorus(4) 已是 XY 平面绕 Z 轴;面片(11)直接使用世界坐标;
            ///   其余基本体为 Y-up(+Y 为轴向),需要 -90 度 X 旋转到 Z-up。
            if (kind != 4 && kind != 11)
            {
                /// 轴向修正矩阵只与 kind 有关,做成静态常量避免每个基本体重复构造
                static  const   mat4r   fixPlus     =   glm::rotate(mat4r(real(1.0)),real(glm::radians(real(90.0))),real3(1,0,0));
                static  const   mat4r   fixMinus    =   glm::rotate(mat4r(real(1.0)),real(glm::radians(real(-90.0))),real3(1,0,0));
                mat     =   mat * (kind == 3 ? fixMinus : fixPlus);
            }

            PrimXform   xform;
            FE::decompose(mat,xform.translation,xform.scale,xform.rotation);
            if (!std::isfinite(xform.translation.x) || !std::isfinite(xform.translation.y) || !std::isfinite(xform.translation.z))
                xform.translation   =   real3(0.0);
            if (!std::isfinite(xform.scale.x) || !std::isfinite(xform.scale.y) || !std::isfinite(xform.scale.z)
                || std::fabs(xform.scale.x) < 1e-12 || std::fabs(xform.scale.y) < 1e-12 || std::fabs(xform.scale.z) < 1e-12)
                xform.scale =   real3(1.0);
            xform.rotation  =   glm::normalize(xform.rotation);
            return  xform;
        }
        /// <summary>
        /// 归一化参数量化到 1e-4,作为 Mesh 缓存键(同参数基本体共享同一网格)
        /// </summary>
        /// <param name="value">待量化的浮点参数</param>
        /// <returns>四舍五入后的量化整数</returns>
        static  long long   quantize(float value)
        {
            const   double  scaled  =   double(value) * 10000.0;
            if (!std::isfinite(scaled))
                return  0;
            return  (long long)std::llround(scaled);
        }
        /// <summary>
        /// 构造 Mesh 缓存键:第 0 项为基本体类型,其余为量化后的归一化参数
        /// </summary>
        /// <param name="kind">基本体类型</param>
        /// <param name="values">参与缓存的归一化参数</param>
        /// <returns>固定长度的缓存键</returns>
        static  MeshKey     meshKey(uint32 kind,std::initializer_list<float> values)
        {
            MeshKey key =   {};
            key[0]      =   (long long)kind;
            size_t  index   =   1;
            for (float value : values)
            {
                if (index >= key.size())
                    break;
                key[index++]    =   quantize(value);
            }
            return  key;
        }
        /// <summary>
        /// 查找或创建 Mesh:同 key 直接复用已创建的网格
        /// </summary>
        /// <typeparam name="TBuild">构建网格的可调用对象类型</typeparam>
        /// <param name="key">Mesh 缓存键</param>
        /// <param name="build">缓存未命中时执行的网格构建函数</param>
        /// <returns>网格指针;构建失败返回 nullptr</returns>
        template<typename    TBuild>
        Mesh    meshFor(const MeshKey& key,TBuild&& build)
        {
            auto    itr =   _meshCache.find(key);
            if (itr != _meshCache.end())
                return  itr->second;
            Mesh    mesh    =   build();
            if (mesh == nullptr)
                return  nullptr;
            mesh->updateAabb();
            _meshCache.emplace(key,mesh);
            ++  _meshCreated;
            return  mesh;
        }
        /// <summary>
        /// 构造基本体网格:几何按归一化参数生成并缓存,真实尺寸由节点缩放还原。
        /// 缩放关系为 实际几何 = 归一化几何 * scale;长方体/圆柱/球等退化为单位网格。
        /// 生成的网格会绑定对应的参数化几何体,保存 fepj 时只写参数,加载时重建顶点。
        /// </summary>
        /// <param name="kind">基本体类型(1~10)</param>
        /// <param name="args">RVM 基本体参数(数量随类型变化)</param>
        /// <returns>网格与单位缩放</returns>
        PrimMesh    buildParametric(uint32 kind,const float args[9])
        {
            /// 顶点布局固定,做成静态常量避免每个基本体都构造一次属性列表;
            /// 法线用 10:10:10:2 有符号归一化压缩,方向误差约 0.06° 且不可见;
            /// UV 按选项决定是否生成(默认不生成),生成时用 half2 压缩
            static  const   Attrs   attrsWithUV =   {
                FEAttribute(IS_VERTEX_POS,      FMT_R32G32B32_FLOAT),
                FEAttribute(IS_VERTEX_NOR,      FMT_A2B10G10R10_SNORM),
                FEAttribute(IS_VERTEX_TEXCOORD0,FMT_R16G16_FLOAT)
            };
            static  const   Attrs   attrsNoUV   =   {
                FEAttribute(IS_VERTEX_POS,      FMT_R32G32B32_FLOAT),
                FEAttribute(IS_VERTEX_NOR,      FMT_A2B10G10R10_SNORM)
            };
            const   Attrs&  attrs   =   _parametricUV ? attrsWithUV : attrsNoUV;
            /// 归一化除数:尺寸退化为 0 时取 1,几何直接使用真实参数
            auto    divisor =   [](float value)
            {
                return  std::fabs(value) > 1e-9f ? value : 1.0f;
            };
            PrimMesh    result;
            switch (kind)
            {
            case 1:     // 棱台:按高度归一,长度/偏移等比缩放
                {
                    const   float   s   =   divisor(args[6]);
                    const   float   ox  =   args[4] / s;
                    const   float   oy  =   -args[5] / s;   // Y-up -> Z-up 后 Y 方向取反
                    result.scale        =   real3(real(s),real(s),real(s));
                    result.mesh         =   meshFor(meshKey(1,{args[0] / s,args[1] / s,args[2] / s,args[3] / s,ox,oy,
                                                               args[6] / s}),[&]()
                    {
                        Object  geometry    =   new FEGeometryPRPY(_ctx);
                        auto*   geo         =   geometry->as<FEGeometryPRPY>();
                        auto&   p           =   geo->param();
                        p.bottomXlen    =   args[0] / s;
                        p.bottomYlen    =   args[1] / s;
                        p.topXlen       =   args[2] / s;
                        p.topYlen       =   args[3] / s;
                        p.xOffset       =   ox;
                        p.yOffset       =   oy;
                        p.height        =   args[6] / s;
                        Mesh    mesh    =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            case 2:     // 长方体:单位立方体 + 节点缩放(x/y/z 长度对应 RVM 的 x/z/y)
                {
                    result.scale    =   real3(real(args[0]),real(args[2]),real(args[1]));
                    result.mesh     =   meshFor(meshKey(2,{}),[&]()
                    {
                        Object  geometry    =   new FEGeometryBox(_ctx);
                        auto*   geo         =   geometry->as<FEGeometryBox>();
                        geo->param()._size  =   float3(1.0f);
                        Mesh    mesh        =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            case 3:     // 方环体:参数为 (内半径, 外半径, 高度, 弧角),径向外半径归一,高度单独缩放
                {
                    const   float   rIn     =   (std::min)(args[0],args[1]);
                    const   float   rOut    =   (std::max)(args[0],args[1]);
                    const   float   sx      =   divisor(rOut);
                    const   float   sy      =   divisor(args[2]);
                    result.scale            =   real3(real(rOut),real(args[2]),real(rOut));
                    result.mesh             =   meshFor(meshKey(3,{rIn / sx,args[3]}),[&]()
                    {
                        Object  geometry    =   new FEGeometryPRRT(_ctx);
                        auto*   geo         =   geometry->as<FEGeometryPRRT>();
                        auto&   p           =   geo->param();
                        p.outerRadius   =   rOut / sx;
                        p.innerRadius   =   rIn / sx;
                        p.height        =   args[2] / sy;
                        p.arcAngle      =   args[3];
                        Mesh    mesh    =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            case 4:     // 圆环体:偏移,管半径,角度(按偏移半径等比归一)
                {
                    const   float   s   =   divisor(args[0]);
                    result.scale        =   real3(real(s),real(s),real(s));
                    result.mesh         =   meshFor(meshKey(4,{args[1] / s,args[2],args[0] / s}),[&]()
                    {
                        Object  geometry    =   new FEGeometryTorus(_ctx);
                        auto*   geo         =   geometry->as<FEGeometryTorus>();
                        auto&   p           =   geo->param();
                        p.radius        =   args[0] / s;
                        p.tube          =   args[1] / s;
                        p.arc           =   args[2];
                        Mesh    mesh    =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            case 5:     // 椭圆碟:按赤道半径等比归一
                {
                    const   float   s   =   divisor(args[0]);
                    result.scale        =   real3(real(s),real(s),real(s));
                    result.mesh         =   meshFor(meshKey(5,{args[1] / s,args[0] / s}),[&]()
                    {
                        Object  geometry    =   new FEGeometryPRDH(_ctx);
                        auto*   geo         =   geometry->as<FEGeometryPRDH>();
                        auto&   p           =   geo->param();
                        p.radius        =   args[0] / s;
                        p.height        =   args[1] / s;
                        Mesh    mesh    =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            case 6:     // 球冠:按球半径等比归一
                {
                    const   float   s   =   divisor(args[0]);
                    result.scale        =   real3(real(s),real(s),real(s));
                    result.mesh         =   meshFor(meshKey(6,{args[1] / s,args[0] / s}),[&]()
                    {
                        Object  geometry    =   new FEGeometryPRCP(_ctx);
                        auto*   geo         =   geometry->as<FEGeometryPRCP>();
                        auto&   p           =   geo->param();
                        p.radius        =   args[0] / s;
                        p.height        =   args[1] / s;
                        Mesh    mesh    =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            case 7:     // 锥台:按最大半径等比归一(倾角为角度,不参与缩放)
                {
                    const   float   s   =   divisor((std::max)(std::fabs(args[0]),std::fabs(args[1])));
                    result.scale        =   real3(real(s),real(s),real(s));
                    result.mesh         =   meshFor(meshKey(7,{args[0] / s,args[1] / s,args[2] / s,args[3] / s,args[4] / s,
                                                               args[5],args[6],args[7],args[8]}),[&]()
                    {
                        Object  geometry    =   new FEGeometryPRCN(_ctx);
                        auto*   geo         =   geometry->as<FEGeometryPRCN>();
                        auto&   p           =   geo->param();
                        p.bottomRadius  =   args[0] / s;
                        p.topRadius     =   args[1] / s;
                        p.height        =   args[2] / s;
                        p.xOffset       =   args[3] / s;
                        p.yOffset       =   -args[4] / s;
                        p.bottomTiltX   =   args[5];
                        p.bottomTiltY   =   args[6];
                        p.topTiltX      =   args[7];
                        p.topTiltY      =   args[8];
                        Mesh    mesh    =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            case 8:     // 圆柱:单位圆柱 + 节点缩放
            case 10:    // 线:圆柱近似,与圆柱共享同一个单位网格
                {
                    result.scale    =   real3(real(args[0]),real(args[1]),real(args[0]));
                    result.mesh     =   meshFor(meshKey(8,{}),[&]()
                    {
                        Object  geometry    =   new FEGeometryCylinder(_ctx);
                        auto*   geo         =   geometry->as<FEGeometryCylinder>();
                        auto&   p           =   geo->param();
                        p.radiusTop     =   1.0f;
                        p.radiusBottom  =   1.0f;
                        p.height        =   1.0f;
                        Mesh    mesh    =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            case 9:     // 球:单位球 + 节点缩放
                {
                    result.scale    =   real3(real(args[0]),real(args[0]),real(args[0]));
                    result.mesh     =   meshFor(meshKey(9,{}),[&]()
                    {
                        Object  geometry    =   new FEGeometrySphere(_ctx);
                        auto*   geo         =   geometry->as<FEGeometrySphere>();
                        geo->param().radius =   1.0f;
                        Mesh    mesh        =   geo->triangular(attrs);
                        if (mesh != nullptr)
                            mesh->setGeometry(geo);
                        return  mesh;
                    });
                }
                break;
            default:
                break;
            }
            return  result;
        }
        /// <summary>
        /// 基本体节点变换。
        /// 网格按归一化尺寸生成,unitScale 把几何还原到真实尺寸(与矩阵缩放相乘)。
        /// 棱台/圆台的 X/Y 偏移在 RVM 中以下表面中心为 -offset/2、上表面中心为 +offset/2,
        /// 而引擎基本体以下表面中心为 0,故把 -offset/2 补偿到节点平移上。
        /// </summary>
        /// <param name="kind">基本体类型</param>
        /// <param name="args">RVM 基本体参数</param>
        /// <param name="matrix">RVM 3x4 矩阵</param>
        /// <param name="unitScale">网格归一化对应的单位缩放</param>
        /// <returns>合并单位缩放与偏移补偿后的节点变换</returns>
        static  PrimXform   primitiveXform(uint32 kind,const float args[9],const float matrix[12],const real3& unitScale)
        {
            PrimXform   xform   =   makeXform(matrix,kind);
            const   real3   scale   =   xform.scale * unitScale;
            real3       shift(0.0);
            if (kind == 1)
                shift   =   real3(real(-args[4]) * real(0.5),real(0.0),real(args[5]) * real(0.5));
            else if (kind == 7)
                shift   =   real3(real(-args[3]) * real(0.5),real(0.0),real(args[4]) * real(0.5));
            if (shift != real3(0.0))
            {
                /// shift 以真实几何尺寸表示,先换算到归一化几何坐标,再按节点缩放放大
                const   real3   local   =   (shift / unitScale) * scale;
                xform.translation      +=   glm::mat3_cast(xform.rotation) * local;
            }
            xform.scale =   scale;
            return  xform;
        }
        /// <summary>
        /// 构造面片组网格:多边形三角化后写入位置/法线,节点平移取包围盒中心
        /// </summary>
        /// <param name="polygons">面片多边形列表(外环 + 内孔)</param>
        /// <param name="matrix">RVM 3x4 矩阵</param>
        /// <param name="bbox">RVM 包围盒(最小点 + 最大点,单位毫米)</param>
        void    buildFacet(const std::vector<FacetPolygon>& polygons,const float matrix[12],const float bbox[6])
        {
            const   float3  centerRvm((bbox[0] + bbox[3]) * 0.5f,
                                      (bbox[1] + bbox[4]) * 0.5f,
                                      (bbox[2] + bbox[5]) * 0.5f);

            floats          poss;
            floats          nors;
            uints           indices;
            FacetVertexMap  vertexMap;

            /// 去掉首尾重复点后的有效点数:避免为每个轮廓复制一份顶点(原实现 fnStrip)
            auto    fnCount =   [](const FacetContour& contour) -> size_t
            {
                if (contour.size() > 3)
                {
                    const   float3  d   =   contour.front().first - contour.back().first;
                    if (glm::dot(d,d) < 1e-12f)
                        return  contour.size() - 1;
                }
                return  contour.size();
            };

            for (const auto& polygon : polygons)
            {
                if (polygon.empty() || polygon[0].size() < 3)
                    continue;
                /// 平面法线:优先使用数据法线,否则用 Newell 法
                float3  normal(0.0f);
                for (const auto& v : polygon[0])
                    normal  +=  v.second;
                if (glm::length(normal) < 1e-12f)
                    normal  =   newellNormal(polygon[0]);
                if (glm::length(normal) < 1e-12f)
                    continue;
                normal  =   glm::normalize(normal);

                const   float3  axis    =   (std::fabs(normal.x) <= std::fabs(normal.y) && std::fabs(normal.x) <= std::fabs(normal.z))
                                        ?   float3(1,0,0)
                                        :   ((std::fabs(normal.y) <= std::fabs(normal.z)) ? float3(0,1,0) : float3(0,0,1));
                const   float3  u       =   glm::normalize(glm::cross(normal,axis));
                const   float3  v       =   glm::cross(normal,u);
                const   float3  origin  =   polygon[0][0].first;

                float2s         outer2d;
                std::vector<float2s>    holes2d;
                float2s         all2d;
                std::vector<FacetVertex>    all3d;
                auto    fnProject   =   [&](const FacetContour& contour,size_t count,float2s& out)
                {
                    out.clear();
                    out.reserve(count);
                    for (size_t i = 0; i < count; ++i)
                    {
                        const   auto&   vertex  =   contour[i];
                        const   float3  d       =   vertex.first - origin;
                        const   float2  p2(glm::dot(d,u),glm::dot(d,v));
                        out.emplace_back(p2);
                        all2d.emplace_back(p2);
                        all3d.emplace_back(vertex);
                    }
                };
                fnProject(polygon[0],fnCount(polygon[0]),outer2d);
                if (outer2d.size() < 3)
                    continue;
                for (size_t i = 1; i < polygon.size(); ++i)
                {
                    float2s hole;
                    fnProject(polygon[i],fnCount(polygon[i]),hole);
                    if (hole.size() >= 3)
                        holes2d.emplace_back(std::move(hole));
                }

                float2s outPoints;
                uints   tris    =   FEEarcut::triangulate(outer2d,holes2d,&outPoints);
                if (tris.empty() || outPoints.empty())
                {
                    LOG_WAR("RVM facet: triangulate empty(outer=%zu holes=%zu)",outer2d.size(),holes2d.size());
                    continue;
                }

                /// 输出点 -> 原始顶点索引:桥接点由轮廓点复制而来,坐标按位一致,
                /// 用哈希表 O(1) 命中;理论上不会未命中,兜底再走一次最近点搜索
                std::unordered_map<uint64,uint32>   pointLookup;
                pointLookup.reserve(all2d.size());
                for (size_t i = 0; i < all2d.size(); ++i)
                    pointLookup.emplace(projectionKey(all2d[i]),uint32(i));
                std::vector<uint32> pointIndex(outPoints.size(),0);
                for (size_t i = 0; i < outPoints.size(); ++i)
                {
                    auto    itr =   pointLookup.find(projectionKey(outPoints[i]));
                    if (itr != pointLookup.end())
                    {
                        pointIndex[i]   =   itr->second;
                        continue;
                    }
                    float       best    =   1e30f;
                    uint32      bestIdx =   0;
                    for (size_t k = 0; k < all2d.size(); ++k)
                    {
                        const   float2  d   =   outPoints[i] - all2d[k];
                        const   float   dd  =   d.x * d.x + d.y * d.y;
                        if (dd < best)
                        {
                            best    =   dd;
                            bestIdx =   uint32(k);
                        }
                    }
                    pointIndex[i]   =   bestIdx;
                }

                vertexMap.reserve(vertexMap.size() + outPoints.size());
                indices.reserve(indices.size() + tris.size());
                for (size_t i = 0; i + 2 < tris.size(); i += 3)
                {
                    for (uint j = 0; j < 3; ++j)
                    {
                        const   uint32  pi  =   pointIndex[tris[i + j]];
                        const   auto&   vertex  =   all3d[pi];
                        uint32  vi  =   addVertex(vertex,centerRvm,nors,poss,vertexMap);
                        indices.emplace_back(vi);
                    }
                }
            }

            if (poss.empty() || indices.empty())
                return;
            static  const   Attrs   attrs   =   {
                FEAttribute(IS_VERTEX_POS,      FMT_R32G32B32_FLOAT),
                FEAttribute(IS_VERTEX_NOR,      FMT_A2B10G10R10_SNORM)
            };
            Mesh    mesh    =   FEMeshBuilder::makeMesh(_ctx,attrs,poss,nors,{},{},indices);
            if (mesh == nullptr)
                return;
            mesh->updateAabb();
            ++  _meshCreated;

            /// 面片数据已是世界坐标(mm),节点平移取包围盒中心,网格减去中心减少大坐标精度损失
            PrimXform   xform   =   makeXform(matrix,11);
            xform.translation   =   real3(real(centerRvm.x),real(centerRvm.y),real(centerRvm.z)) * real(0.001);
            attachPrimitive(mesh,xform);
        }
        /// <summary>
        /// Newell 法计算轮廓的平面法线(未归一化)
        /// </summary>
        /// <param name="contour">面片轮廓顶点(位置 + 法线)</param>
        /// <returns>未归一化的面法线,退化轮廓返回零向量</returns>
        static  float3  newellNormal(const FacetContour& contour)
        {
            float3  n(0.0f);
            for (size_t i = 0; i < contour.size(); ++i)
            {
                const   float3& p   =   contour[i].first;
                const   float3& q   =   contour[(i + 1) % contour.size()].first;
                n.x +=  (p.y - q.y) * (p.z + q.z);
                n.y +=  (p.z - q.z) * (p.x + q.x);
                n.z +=  (p.x - q.x) * (p.y + q.y);
            }
            return  n;
        }
        /// <summary>
        /// 二维投影点 -> 64 位键(两个 float 的位模式),用于三角化输出点的 O(1) 匹配
        /// </summary>
        /// <param name="point">投影坐标</param>
        /// <returns>位模式键</returns>
        static  uint64  projectionKey(const float2& point)
        {
            uint32  x   =   0;
            uint32  y   =   0;
            std::memcpy(&x,&point.x,sizeof(x));
            std::memcpy(&y,&point.y,sizeof(y));
            /// 统一 -0.0 与 0.0 的位模式,避免数值相同的点算出不同键
            if (point.x == 0.0f)
                x   =   0;
            if (point.y == 0.0f)
                y   =   0;
            return  (uint64(y) << 32) | uint64(x);
        }
        /// <summary>
        /// 面片顶点相对包围盒中心写入并去重,返回索引
        /// </summary>
        /// <param name="vertex">原始顶点(位置 + 法线)</param>
        /// <param name="center">包围盒中心(用于把大坐标平移到局部空间)</param>
        /// <param name="nors">法线输出缓冲</param>
        /// <param name="poss">位置输出缓冲</param>
        /// <param name="vertexMap">位置+法线 -> 顶点索引去重表</param>
        /// <returns>顶点在输出缓冲中的索引</returns>
        uint32  addVertex(   const FacetVertex& vertex
                            ,const float3& center
                            ,floats& nors
                            ,floats& poss
                            ,FacetVertexMap& vertexMap)
        {
            const   float3  local   =   vertex.first - center;
            float3          normal(vertex.second);
            if (glm::length(normal) < 1e-12f)
            {
                normal  =   float3(0,1,0);
            }
            else
            {
                normal  =   glm::normalize(normal);
            }
            FacetVertexKey  key;
            std::memcpy(&key[0],&local.x,4);
            std::memcpy(&key[1],&local.y,4);
            std::memcpy(&key[2],&local.z,4);
            std::memcpy(&key[3],&normal.x,4);
            std::memcpy(&key[4],&normal.y,4);
            std::memcpy(&key[5],&normal.z,4);

            auto    itr =   vertexMap.find(key);
            if (itr != vertexMap.end())
                return  itr->second;
            const   uint32  index   =   uint32(poss.size() / 3);
            poss.insert(poss.end(),{local.x,local.y,local.z});
            nors.insert(nors.end(),{normal.x,normal.y,normal.z});
            vertexMap.emplace(key,index);
            return  index;
        }
        /// <summary>
        /// 延迟创建当前组节点(空组不创建),并挂接网格/材质/变换
        /// </summary>
        /// <param name="index">组上下文栈下标(0 为模型根)</param>
        /// <returns>该组对应的节点</returns>
        Node    ensureNode(size_t index)
        {
            auto&   ctx =   _stack[index];
            if (ctx.node != nullptr)
                return  ctx.node;
            ctx.node    =   new FENode(_ctx);
            ctx.node->setName(ctx.name);
            if (index == 0)
                _root->addChild(ctx.node);
            else
                ensureNode(index - 1)->addChild(ctx.node);
            return  ctx.node;
        }
        /// <summary>
        /// 移除冗余的 mesh 叶子节点:组内只有一个基本体、且组节点下只有这一个子节点时,
        /// 把该叶子节点的网格/材质/变换上提到组节点,再摘除叶子节点。
        /// 组节点必须是单位变换(attachPrimitive 只给叶子节点设置变换),
        /// 否则其它子节点会继承错误的父变换,因此只处理"唯一子节点"这一种结构。
        /// </summary>
        /// <param name="ctx">已闭合的组上下文</param>
        void    collapseSinglePrimitive(GroupCtx& ctx)
        {
            if (ctx.primCount != 1 || ctx.node == nullptr)
                return;
            auto&   childs  =   ctx.node->children();
            if (childs.size() != 1)
                return;
            Node    leaf    =   childs.front();
            if (leaf == nullptr || leaf->mesh() == nullptr
                || !leaf->children().empty() || !leaf->components().empty())
                return;
            ctx.node->setLocalTranslation(leaf->localTranslation());
            ctx.node->setLocalScaling(leaf->localScaling());
            ctx.node->setLocalRotation(leaf->localRotation());
            ctx.node->setMesh(leaf->mesh().get());
            ctx.node->setMaterial(leaf->material().get());
            ctx.node->removeChild(leaf);
            ++  _leafCollapsed;
        }
        /// <summary>
        /// 挂接基本体:组节点保持单位变换,每个基本体独立子节点承载矩阵
        /// (RVM 矩阵为绝对世界变换,父子节点不能叠加)
        /// </summary>
        /// <param name="mesh">基本体网格</param>
        /// <param name="xform">该基本体的节点变换</param>
        void    attachPrimitive(Mesh mesh,const PrimXform& xform)
        {
            if (mesh == nullptr || _stack.empty())
                return;
            auto&   ctx     =   _stack.back();
            Node    parent  =   ensureNode(_stack.size() - 1);
            Node    target  =   new FENode(_ctx);
            target->setName(ctx.name + "_" + std::to_string(ctx.primCount));
            parent->addChild(target);
            Material    material    =   materialFor(ctx.color);
            target->setLocalTranslation(xform.translation);
            target->setLocalScaling(xform.scale);
            target->setLocalRotation(xform.rotation);
            target->setMesh(mesh.get());
            target->setMaterial(material.get());
            ++  ctx.primCount;
        }
        /// <summary>
        /// 按颜色缓存 PBR 材质(金属度-粗糙度工作流,颜色只走 baseColor,
        /// 不写自发光,让灯光/IBL 正常参与着色)
        /// </summary>
        /// <param name="color">基本体颜色(含透明度)</param>
        /// <returns>颜色对应的 PBR 材质(同色共享)</returns>
        Material    materialFor(const float4& color)
        {
            const   uint32  key =   (uint32(color.x * 255.0f) << 24) | (uint32(color.y * 255.0f) << 16)
                                |   (uint32(color.z * 255.0f) << 8)  |  uint32(color.w * 255.0f);
            auto    itr =   _materials.find(key);
            if (itr != _materials.end())
                return  itr->second;

            Material    material    =   new FEMaterialPBR(_ctx);
            auto        pbr         =   material->as<FEMaterialPBR>();
            auto&       value       =   pbr->data()._value;
            value._diffuse          =   color;
            value._emissive         =   float4(0.0f,0.0f,0.0f,1.0f);
            value._metallic         =   0.7f;
            value._roughness        =   0.3f;
            pbr->data().update();
            if (color.w < 0.999f)
                pbr->setAlphaBlend(true);
            _materials.emplace(key,material);
            return  material;
        }
        /// <summary>
        /// 把内置 256 色调色板恢复为 RVM 默认值
        /// </summary>
        void    resetPalette()
        {
            static  const   uint8   defaults[256 * 3]   =
            {
                 80, 80, 80, 80, 80, 80, 80,  0,  0, 93, 60,  0,
                 80, 80,  0,  0, 80,  0,  0, 93, 93,  0,  0, 80,
                 87,  0, 87, 80, 17, 17,100,100,100, 98, 50, 44,
                 75, 75, 75, 66, 66, 66, 55, 40, 55, 96, 96, 96,
                 56, 14, 42,  0,100, 50, 96, 87, 70, 93, 79, 20,
                 28, 46,100, 93, 91, 67, 93,  7, 54, 14, 56, 14,
                100, 65,  0, 93, 93, 88, 93, 46, 13, 28, 51, 71,
                100,100,100, 18, 18, 31,  0,  0, 50, 80, 57, 62,
                 80, 36, 27,  0,  0,  0, 80,  0,  0, 93, 60,  0,
                 80, 80,  0,  0, 80,  0,  0, 93, 93,  0,  0, 80,
                 87,  0, 87, 80, 17, 17,100,100,100, 98, 50, 44,
                 75, 75, 75, 66, 66, 66, 55, 40, 55, 96, 96, 96,
                 56, 14, 42,  0,100, 50, 96, 87, 70, 93, 79, 20,
                 28, 46,100, 93, 91, 67, 93,  7, 54, 14, 56, 14,
                100, 65,  0, 93, 93, 88, 93, 46, 13, 28, 51, 71,
                100,100,100, 18, 18, 31,  0,  0, 50, 80, 57, 62,
                 80, 36, 27, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
                 80, 80, 80, 80, 80, 80,  0,  0,  0,100,100,100,
                 96, 96, 96, 93, 93, 88, 66, 66, 66, 75, 75, 75,
                 32, 55, 55, 18, 31, 31, 80,  0,  0,100,  0,  0,
                 80, 36, 27,100, 39, 28, 55, 40, 55, 93,  7, 54,
                 80, 57, 62, 98, 50, 44, 93, 60,  0,100, 65,  0,
                100, 50,  0, 56, 14, 42, 80, 80,  0, 93, 79, 20,
                 93, 93, 82, 93, 91, 67, 60, 80, 20,  0,100, 50,
                  0, 80,  0, 14, 56, 14, 18, 31, 18,  0, 93, 93,
                  0, 75, 80, 46, 93, 78,  0,  0, 80, 28, 46,100,
                  0,  0, 50, 69, 88, 90, 18, 18, 31, 28, 51, 71,
                 20,  0, 40, 40,  0, 60, 93, 51, 93, 87,  0, 87,
                 96, 96, 86, 96, 87, 70, 86, 58, 44, 96, 65, 37,
                 80, 17, 17, 62, 62, 37, 93, 46, 13, 55, 27,  8,
            };
            static_assert(sizeof(defaults) == sizeof(_palette),"RVM palette size mismatch");
            std::memcpy(_palette,defaults,sizeof(_palette));
        }
    protected:
        /// <summary>
        /// 顶层根节点(解析期间持有,解析结束后释放)
        /// </summary>
        Node            _root  =   nullptr;
        /// <summary>
        /// 组上下文栈:0 为模型根,后续为嵌套的 CNTB 组
        /// </summary>
        std::vector<GroupCtx>   _stack;
    };
}
