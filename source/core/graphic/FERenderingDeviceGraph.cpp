
#include    "../../inc/graphic/FERenderingDeviceGraph.hpp"

#include    <algorithm>
#include    <functional>
#include    <queue>
#include    <sstream>

namespace   FE
{
    // ===== 用途/类型辅助 =====
    /// <summary>
    /// 判断用途标记是否包含写语义（附件、storage 写、transfer 目标或 present）
    /// </summary>
    /// <param name="usage">待检查的用途标记</param>
    /// <returns>包含任一写标志时返回 true</returns>
    static  bool    rdgUsageWrites(ERDGUsage usage)
    {
        return  rdgUsageHas(usage, RDG_USAGE_COLOR_ATTACHMENT)
            ||  rdgUsageHas(usage, RDG_USAGE_DEPTH_ATTACHMENT)
            ||  rdgUsageHas(usage, RDG_USAGE_STORAGE_WRITE)
            ||  rdgUsageHas(usage, RDG_USAGE_TRANSFER_DST)
            ||  rdgUsageHas(usage, RDG_USAGE_PRESENT);
    }

    /// <summary>
    /// 判断用途标记是否包含读语义（采样、uniform、storage 读、顶点/索引/间接读或 transfer 源）
    /// </summary>
    /// <param name="usage">待检查的用途标记</param>
    /// <returns>包含任一读标志时返回 true</returns>
    static  bool    rdgUsageReads(ERDGUsage usage)
    {
        return  rdgUsageHas(usage, RDG_USAGE_SHADER_READ)
            ||  rdgUsageHas(usage, RDG_USAGE_UNIFORM_READ)
            ||  rdgUsageHas(usage, RDG_USAGE_STORAGE_READ)
            ||  rdgUsageHas(usage, RDG_USAGE_VERTEX_READ)
            ||  rdgUsageHas(usage, RDG_USAGE_INDEX_READ)
            ||  rdgUsageHas(usage, RDG_USAGE_INDIRECT_READ)
            ||  rdgUsageHas(usage, RDG_USAGE_TRANSFER_SRC);
    }

    /// <summary>
    /// 用途是否与资源类型兼容：图像不能声明 UNIFORM/VERTEX/INDEX，缓冲不能声明
    /// 附件/SHADER_READ/PRESENT。STORAGE_* 与 TRANSFER_* 两者都允许。
    /// </summary>
    /// <param name="kind">资源类型</param>
    /// <param name="usage">用途标记</param>
    /// <returns>类型与用途匹配时返回 true</returns>
    static  bool    rdgUsageKindCompatible(ERDGResourceKind kind, ERDGUsage usage)
    {
        if (usage == RDG_USAGE_NONE)
            return  false;

        const   uint32  imageOnly   =   uint32(RDG_USAGE_COLOR_ATTACHMENT
                                            | RDG_USAGE_DEPTH_ATTACHMENT
                                            | RDG_USAGE_SHADER_READ
                                            | RDG_USAGE_PRESENT);
        const   uint32  bufferOnly  =   uint32(RDG_USAGE_UNIFORM_READ
                                            | RDG_USAGE_VERTEX_READ
                                            | RDG_USAGE_INDEX_READ
                                            | RDG_USAGE_INDIRECT_READ);
        const   uint32  bits        =   uint32(usage);

        if (kind == RDG_RK_IMAGE)
            return  (bits & bufferOnly) == 0;
        if (kind == RDG_RK_BUFFER)
            return  (bits & imageOnly) == 0;
        return  false;
    }

    /// <summary>
    /// 把 pass 类型转换为 dump 使用的名称
    /// </summary>
    /// <param name="type">pass 类型</param>
    /// <returns>类型名称，未知类型返回 UNKNOWN</returns>
    static  const   char*   rdgPassTypeName(ERDGPassType type)
    {
        switch(type)
        {
        case RDG_PASS_GRAPHIC   :   return  "GRAPHIC";
        case RDG_PASS_COMPUTE   :   return  "COMPUTE";
        case RDG_PASS_TRANSFER  :   return  "TRANSFER";
        case RDG_PASS_PRESENT   :   return  "PRESENT";
        }
        return  "UNKNOWN";
    }

    /// <summary>
    /// 把资源类型转换为 dump 使用的名称
    /// </summary>
    /// <param name="kind">资源类型</param>
    /// <returns>类型名称，未知类型返回 NONE</returns>
    static  const   char*   rdgKindName(ERDGResourceKind kind)
    {
        switch(kind)
        {
        case RDG_RK_IMAGE   :   return  "IMAGE";
        case RDG_RK_BUFFER  :   return  "BUFFER";
        }
        return  "NONE";
    }

    /// <summary>
    /// 把资源生命周期类别转换为 dump 使用的名称
    /// </summary>
    /// <param name="lifetime">生命周期类别</param>
    /// <returns>类别名称，未知类型返回 UNKNOWN</returns>
    static  const   char*   rdgLifetimeName(ERDGResourceLifetime lifetime)
    {
        switch(lifetime)
        {
        case RDG_RL_IMPORTED    :   return  "IMPORTED";
        case RDG_RL_TRANSIENT   :   return  "TRANSIENT";
        case RDG_RL_PERSISTENT  :   return  "PERSISTENT";
        }
        return  "UNKNOWN";
    }

    /// <summary>
    /// 把访问意图转换为 dump 使用的单字符标记
    /// </summary>
    /// <param name="access">访问意图</param>
    /// <returns>R / W / RW，未知类型返回 ?</returns>
    static  const   char*   rdgAccessName(ERDGAccess access)
    {
        switch(access)
        {
        case RDG_ACCESS_READ        :   return  "R";
        case RDG_ACCESS_WRITE       :   return  "W";
        case RDG_ACCESS_READ_WRITE  :   return  "RW";
        }
        return  "?";
    }

    // ===== 构造/帧切换 =====
    FERenderingDeviceGraph::FERenderingDeviceGraph()
    {
        beginFrame(0);
    }

    FERenderingDeviceGraph::~FERenderingDeviceGraph()
    {
    }

    void    FERenderingDeviceGraph::beginFrame(uint64 frameIndex)
    {
        _frameIndex =   frameIndex;
        ++_generation;
        if (_generation == 0)
            ++_generation;

        _passes.clear();
        _resources.clear();
        _edges.clear();
        _edgeSet.clear();
        _order.clear();
        _orderIndex.clear();
        _errors.clear();
        _declErrorCount =   0;
        _compiling      =   false;
        _compiled       =   false;
    }

    // ===== 资源声明 =====
    FERDGResourceId FERenderingDeviceGraph::addResource(const ResourceEntry& entry)
    {
        ResourceEntry   item    =   entry;
        item._alive         =   true;
        item._generation    =   _generation;
        _resources.push_back(std::move(item));

        FERDGResourceId id;
        id._index       =   uint32(_resources.size() - 1);
        id._generation  =   _generation;
        return  id;
    }

    FERDGResourceId FERenderingDeviceGraph::importImage(const FERDGImageDesc& desc,GImgView view,const char* name)
    {
        if (desc._format == FMT_NONE || desc._width == 0 || desc._height == 0
        ||  desc._samples == 0 || desc._mips == 0 || desc._layers == 0)
        {
            error("importImage: 非法的图像描述");
            return  {};
        }

        ResourceEntry   entry;
        entry._name         =   (name && name[0]) ? name : "image";
        entry._kind         =   RDG_RK_IMAGE;
        entry._lifetime     =   RDG_RL_IMPORTED;
        entry._imageDesc    =   desc;
        entry._view         =   view;
        return  addResource(entry);
    }

    FERDGResourceId FERenderingDeviceGraph::importBuffer(const FERDGBufferDesc& desc,GPUBuffer buffer,const char* name)
    {
        if (desc._size == 0)
        {
            error("importBuffer: 缓冲大小不能为 0");
            return  {};
        }

        ResourceEntry   entry;
        entry._name         =   (name && name[0]) ? name : "buffer";
        entry._kind         =   RDG_RK_BUFFER;
        entry._lifetime     =   RDG_RL_IMPORTED;
        entry._bufferDesc   =   desc;
        entry._buffer       =   buffer;
        return  addResource(entry);
    }

    FERDGResourceId FERenderingDeviceGraph::createImage(const FERDGImageDesc& desc,const char* name)
    {
        if (desc._format == FMT_NONE || desc._width == 0 || desc._height == 0
        ||  desc._samples == 0 || desc._mips == 0 || desc._layers == 0)
        {
            error("createImage: 非法的图像描述");
            return  {};
        }

        ResourceEntry   entry;
        entry._name         =   (name && name[0]) ? name : "transientImage";
        entry._kind         =   RDG_RK_IMAGE;
        entry._lifetime     =   RDG_RL_TRANSIENT;
        entry._imageDesc    =   desc;
        return  addResource(entry);
    }

    FERDGResourceId FERenderingDeviceGraph::createBuffer(const FERDGBufferDesc& desc,const char* name)
    {
        if (desc._size == 0)
        {
            error("createBuffer: 缓冲大小不能为 0");
            return  {};
        }

        ResourceEntry   entry;
        entry._name         =   (name && name[0]) ? name : "transientBuffer";
        entry._kind         =   RDG_RK_BUFFER;
        entry._lifetime     =   RDG_RL_TRANSIENT;
        entry._bufferDesc   =   desc;
        return  addResource(entry);
    }

    // ===== pass 声明 =====
    FERDGPassId FERenderingDeviceGraph::addPass(const char* name,ERDGPassType type)
    {
        PassEntry   entry;
        entry._name         =   (name && name[0]) ? name : ("pass_" + std::to_string(_passes.size()));
        entry._type         =   type;
        entry._alive        =   true;
        entry._generation   =   _generation;
        _passes.push_back(std::move(entry));

        FERDGPassId id;
        id._index       =   uint32(_passes.size() - 1);
        id._generation  =   _generation;
        _compiled       =   false;
        return  id;
    }

    bool    FERenderingDeviceGraph::read(FERDGPassId pass,FERDGResourceId resource,ERDGUsage usage)
    {
        return  addAccess(pass,resource,RDG_ACCESS_READ,usage);
    }

    bool    FERenderingDeviceGraph::write(FERDGPassId pass,FERDGResourceId resource,ERDGUsage usage)
    {
        return  addAccess(pass,resource,RDG_ACCESS_WRITE,usage);
    }

    bool    FERenderingDeviceGraph::readWrite(FERDGPassId pass,FERDGResourceId resource,ERDGUsage usage)
    {
        return  addAccess(pass,resource,RDG_ACCESS_READ_WRITE,usage);
    }

    bool    FERenderingDeviceGraph::color(FERDGPassId pass,FERDGResourceId resource,ERDGLoadOp load,ERDGStoreOp store)
    {
        FERDGColorAttachmentDesc    desc;
        desc._resource  =   resource;
        desc._resolve   =   FERDGResourceId();
        desc._load      =   load;
        desc._store     =   store;
        return  color(pass,desc);
    }

    bool    FERenderingDeviceGraph::depth(FERDGPassId pass,FERDGResourceId resource,ERDGLoadOp load,ERDGStoreOp store)
    {
        FERDGDepthAttachmentDesc    desc;
        desc._resource  =   resource;
        desc._load      =   load;
        desc._store     =   store;
        return  depth(pass,desc);
    }

    bool    FERenderingDeviceGraph::color(FERDGPassId pass,const FERDGColorAttachmentDesc& desc)
    {
        if (!addAccess(pass,desc._resource,RDG_ACCESS_WRITE,RDG_USAGE_COLOR_ATTACHMENT,desc._load,desc._store))
            return  false;

        AttachmentState state;
        state._resource =   desc._resource;
        state._resolve  =   desc._resolve;
        state._load     =   desc._load;
        state._store    =   desc._store;
        state._clear    =   desc._clear;
        state._isDepth  =   false;
        _passes[pass._index]._attachments.push_back(state);
        return  true;
    }

    bool    FERenderingDeviceGraph::depth(FERDGPassId pass,const FERDGDepthAttachmentDesc& desc)
    {
        if (!addAccess(pass,desc._resource,RDG_ACCESS_WRITE,RDG_USAGE_DEPTH_ATTACHMENT,desc._load,desc._store))
            return  false;

        AttachmentState state;
        state._resource     =   desc._resource;
        state._load         =   desc._load;
        state._store        =   desc._store;
        state._isDepth      =   true;
        state._clearDepth   =   desc._clearDepth;
        state._clearStencil =   desc._clearStencil;
        _passes[pass._index]._attachments.push_back(state);
        return  true;
    }

    bool    FERenderingDeviceGraph::setRect(FERDGPassId pass,const RectU32& rect)
    {
        if (!validatePass(pass))
            return  error("setRect: pass 句柄无效或已过期");

        _passes[pass._index]._rect      =   rect;
        _passes[pass._index]._hasRect   =   true;
        return  true;
    }

    bool    FERenderingDeviceGraph::buildRenderInfo(FERDGPassId pass,FECmdBuffer::RenderInfo& out)
    {
        if (!validatePass(pass))
            return  error("buildRenderInfo: pass 句柄无效或已过期");

        const   PassEntry&  p   =   _passes[pass._index];

        out     =   FECmdBuffer::RenderInfo();

        bool    anyResolve  =   false;
        bool    firstColor  =   true;
        uint32  colorCount  =   0;
        for (const auto& state : p._attachments)
        {
            if (state._isDepth)
                continue;
            if (colorCount >= FERENDER_TARGET_MAX_COLORS)
                return  error("buildRenderInfo: pass '" + p._name + "' 颜色附件数量超过上限");
            if (!validateResource(state._resource))
                return  error("buildRenderInfo: pass '" + p._name + "' 颜色附件句柄失效");

            const   ResourceEntry&  r   =   _resources[state._resource._index];
            out._colors.push_back(r._view);
            out._colorFormats[colorCount]   =   r._imageDesc._format;
            ++colorCount;

            if (state._resolve.isValid())
                anyResolve  =   true;
            if (firstColor)
            {
                out._loadColor  =   (state._load != RDG_LOAD_CLEAR);
                out._clearColor =   state._clear;
                firstColor      =   false;
            }
        }
        out._colorCount =   colorCount;

        /// 解析目标:数量与颜色附件一一对应;格式必须一致且为单采样
        if (anyResolve)
        {
            for (const auto& state : p._attachments)
            {
                if (state._isDepth)
                    continue;

                GImgView    resolveView =   nullptr;
                if (state._resolve.isValid())
                {
                    if (!validateResource(state._resolve))
                        return  error("buildRenderInfo: pass '" + p._name + "' 解析目标句柄失效");

                    const   ResourceEntry&  rr  =   _resources[state._resolve._index];
                    const   ResourceEntry&  cr  =   _resources[state._resource._index];
                    if (rr._kind != RDG_RK_IMAGE || rr._imageDesc._format != cr._imageDesc._format)
                        return  error("buildRenderInfo: pass '" + p._name + "' 解析目标格式与颜色附件不一致");
                    if (rr._imageDesc._samples != 1)
                        return  error("buildRenderInfo: pass '" + p._name + "' 解析目标必须为单采样");
                    resolveView =   rr._view;
                }
                out._resolveColors.push_back(resolveView);
            }
        }

        /// 深度附件与清屏参数
        for (const auto& state : p._attachments)
        {
            if (!state._isDepth)
                continue;
            if (!validateResource(state._resource))
                return  error("buildRenderInfo: pass '" + p._name + "' 深度附件句柄失效");

            const   ResourceEntry&  r   =   _resources[state._resource._index];
            out._depth          =   r._view;
            out._depthFormat    =   r._imageDesc._format;
            out._stencilFormat  =   r._imageDesc._format;
            out._clearDepth     =   state._clearDepth;
            out._clearStencil   =   state._clearStencil;
            out._loadDepth      =   (state._load != RDG_LOAD_CLEAR);
            break;
        }

        if (out._colorCount == 0 && out._depthFormat == FMT_NONE)
            return  error("buildRenderInfo: pass '" + p._name + "' 没有任何附件");

        /// 同一渲染趟内颜色/深度附件的采样数必须一致
        bool    haveSample  =   false;
        uint32  sampleCount =   1;
        for (const auto& state : p._attachments)
        {
            if (!validateResource(state._resource))
                continue;
            const   uint32  samples =   _resources[state._resource._index]._imageDesc._samples;
            if (!haveSample)
            {
                sampleCount =   samples;
                haveSample  =   true;
            }
            else if (samples != sampleCount)
            {
                return  error("buildRenderInfo: pass '" + p._name + "' 附件采样数不一致");
            }
        }
        out._sampleCount    =   (sampleCount > 0) ? sampleCount : 1;

        out._outputs    =   0;
        if (out._colorCount > 0)
            out._outputs    |=  FEPipelineOutput::FE_PO_COLOR;
        if (out._depthFormat != FMT_NONE)
            out._outputs    |=  FEPipelineOutput::FE_PO_DEPTH;

        if (p._hasRect)
        {
            out._rect   =   p._rect;
        }
        else
        {
            /// 未显式设置矩形时,由首个附件的声明尺寸推导
            for (const auto& state : p._attachments)
            {
                if (!validateResource(state._resource))
                    continue;
                const auto& desc    =   _resources[state._resource._index]._imageDesc;
                if (desc._width > 0 && desc._height > 0)
                {
                    out._rect.set(0,0,desc._width,desc._height);
                    break;
                }
            }
        }

        return  true;
    }

    bool    FERenderingDeviceGraph::present(FERDGPassId pass,FERDGResourceId resource)
    {
        return  addAccess(pass,resource,RDG_ACCESS_WRITE,RDG_USAGE_PRESENT);
    }

    bool    FERenderingDeviceGraph::update(FERDGResourceId resource,const char* name)
    {
        if (!validateResource(resource))
            return  error("update: 资源句柄无效或已过期");

        const   String  passName    =   (name && name[0])
                                    ?   String(name)
                                    :   ("update:" + _resources[resource._index]._name);
        const   FERDGPassId pass    =   addPass(passName.c_str(),RDG_PASS_TRANSFER);
        _passes[pass._index]._implicit  =   true;
        return  write(pass,resource,RDG_USAGE_TRANSFER_DST);
    }

    // ===== 访问记录 =====
    bool    FERenderingDeviceGraph::addAccess(FERDGPassId     pass
                                            , FERDGResourceId resource
                                            , ERDGAccess      access
                                            , ERDGUsage       usage
                                            , ERDGLoadOp      load
                                            , ERDGStoreOp     store)
    {
        if (!validatePass(pass))
            return  error("addAccess: pass 句柄无效或已过期");
        if (!validateResource(resource))
            return  error("addAccess: 资源句柄无效或已过期");

        PassEntry&      p   =   _passes[pass._index];
        ResourceEntry&  r   =   _resources[resource._index];

        if (!rdgUsageKindCompatible(r._kind,usage))
            return  error("addAccess: 资源 '" + r._name + "' 与用途 " + usageToString(usage) + " 不匹配");

        if (access == RDG_ACCESS_READ && rdgUsageWrites(usage))
            return  error("addAccess: read 声明包含写用途 " + usageToString(usage));
        if (access == RDG_ACCESS_WRITE && !rdgUsageWrites(usage))
            return  error("addAccess: write 声明不包含写用途 " + usageToString(usage));
        if (access == RDG_ACCESS_READ_WRITE && (!rdgUsageWrites(usage) || !rdgUsageReads(usage)))
            return  error("addAccess: readWrite 声明必须同时包含读和写用途 " + usageToString(usage));

        const   bool    bRead   =   (access == RDG_ACCESS_READ) || (access == RDG_ACCESS_READ_WRITE);
        const   bool    bWrite  =   (access == RDG_ACCESS_WRITE) || (access == RDG_ACCESS_READ_WRITE);

        AccessRecord    rec;
        rec._resource   =   resource._index;
        rec._access     =   access;
        rec._usage      =   usage;
        rec._loadOp     =   load;
        rec._storeOp    =   store;

        if (bRead)
        {
            rec._readVersion    =   r._version;
            if (r._version > 0
            &&  r._producerPass != FERDGResourceId::INVALID_INDEX
            &&  r._producerPass != pass._index)
            {
                addEdge(r._producerPass,pass._index);
            }
        }

        if (bWrite)
        {
            /// 同一个 pass 重复写同一资源时合并为一个版本，避免版本号虚增
            if (r._producerPass != FERDGResourceId::INVALID_INDEX && r._producerPass != pass._index)
                addEdge(r._producerPass,pass._index);

            /// WAR：新版本必须排在此前读该资源的所有 pass 之后
            for (uint32 reader : r._readers)
            {
                if (reader != pass._index)
                    addEdge(reader,pass._index);
            }
            r._readers.clear();

            if (r._producerPass != pass._index)
                ++r._version;
            rec._writeVersion   =   r._version;
            r._producerPass     =   pass._index;
        }

        if (bRead)
            addReader(r,pass._index);

        p._accesses.push_back(rec);
        _compiled   =   false;
        return  true;
    }

    void    FERenderingDeviceGraph::addEdge(uint32 from,uint32 to)
    {
        if (from == to)
            return;

        const   uint64  key =   (uint64(from) << 32) | uint64(to);
        if (_edgeSet.insert(key).second)
            _edges.push_back({from,to});
    }

    void    FERenderingDeviceGraph::addReader(ResourceEntry& entry,uint32 pass)
    {
        if (std::find(entry._readers.begin(),entry._readers.end(),pass) == entry._readers.end())
            entry._readers.push_back(pass);
    }

    // ===== 编译 =====
    bool    FERenderingDeviceGraph::compile()
    {
        _compiling  =   true;
        _compiled   =   false;
        _errors.resize(_declErrorCount);

        _order.clear();
        _orderIndex.assign(_passes.size(),~0u);
        for (auto& r : _resources)
        {
            r._firstPass    =   ~0u;
            r._lastPass     =   ~0u;
        }

        const   uint32  count   =   uint32(_passes.size());

        /// 1. 临时资源被读但没有任何生产者（import/persistent 允许从版本 0 读）
        for (uint32 pi = 0; pi < count; ++pi)
        {
            for (const auto& a : _passes[pi]._accesses)
            {
                const   auto&   r   =   _resources[a._resource];
                if (a._access == RDG_ACCESS_READ
                &&  a._readVersion == 0
                &&  r._lifetime == RDG_RL_TRANSIENT)
                {
                    error("资源 '" + r._name + "' 在 pass '" + _passes[pi]._name + "' 被读取,但缺少生产者");
                }
            }
        }

        /// 2. 拓扑排序（同层按声明顺序，保证未显式连边的 pass 仍然稳定）
        std::vector<uints>  successors(count);
        uints               indegree(count,0);
        for (const auto& e : _edges)
        {
            successors[e._from].push_back(e._to);
            ++indegree[e._to];
        }

        std::priority_queue<uint32,uints,std::greater<uint32>>    ready;
        for (uint32 i = 0; i < count; ++i)
        {
            if (indegree[i] == 0)
                ready.push(i);
        }

        while (!ready.empty())
        {
            const   uint32  pi  =   ready.top();
            ready.pop();

            _orderIndex[pi] =   uint32(_order.size());
            _order.push_back(pi);

            for (uint32 to : successors[pi])
            {
                if (--indegree[to] == 0)
                    ready.push(to);
            }
        }

        if (_order.size() != count)
            error("检测到依赖环, pass 排序失败");

        /// 3. 生命周期（按执行顺序）
        for (uint32 oi = 0; oi < uint32(_order.size()); ++oi)
        {
            const   uint32  pi  =   _order[oi];
            for (const auto& a : _passes[pi]._accesses)
            {
                auto&   r   =   _resources[a._resource];
                if (r._firstPass == ~0u)
                    r._firstPass    =   oi;
                r._lastPass =   oi;
            }
        }

        /// 4. 图形 pass 在编译期解析附件,构造执行契约 RenderInfo 与目标键
        for (uint32 pi = 0; pi < count; ++pi)
        {
            PassEntry&  p   =   _passes[pi];
            p._renderInfoBuilt  =   false;
            if (p._type != RDG_PASS_GRAPHIC)
                continue;

            const   FERDGPassId     passId  =   {pi,p._generation};
            FECmdBuffer::RenderInfo info;
            if (!buildRenderInfo(passId,info))
                continue;

            p._renderInfo       =   info;
            p._targetKey        =   info.targetKey();
            p._renderInfoBuilt  =   true;
        }

        _compiling  =   false;
        _compiled   =   _errors.empty();
        return  _compiled;
    }

    // ===== 查询 =====
    uint32  FERenderingDeviceGraph::passCount() const
    {
        return  uint32(_passes.size());
    }

    uint32  FERenderingDeviceGraph::resourceCount() const
    {
        return  uint32(_resources.size());
    }

    const   String& FERenderingDeviceGraph::passName(FERDGPassId pass) const
    {
        static  const   String  empty;
        if (!validatePass(pass))
            return  empty;
        return  _passes[pass._index]._name;
    }

    const   String& FERenderingDeviceGraph::resourceName(FERDGResourceId resource) const
    {
        static  const   String  empty;
        if (!validateResource(resource))
            return  empty;
        return  _resources[resource._index]._name;
    }

    RDGResourceVersion  FERenderingDeviceGraph::resourceVersion(FERDGResourceId resource) const
    {
        if (!validateResource(resource))
            return  0;
        return  _resources[resource._index]._version;
    }

    uint32  FERenderingDeviceGraph::passExecuteIndex(FERDGPassId pass) const
    {
        if (!validatePass(pass) || !_compiled)
            return  ~0u;
        if (pass._index >= _orderIndex.size())
            return  ~0u;
        return  _orderIndex[pass._index];
    }

    bool    FERenderingDeviceGraph::resourceLifetime(FERDGResourceId resource,uint32& first,uint32& last) const
    {
        first   =   ~0u;
        last    =   ~0u;

        if (!validateResource(resource))
            return  false;

        const   auto&   r   =   _resources[resource._index];
        first   =   r._firstPass;
        last    =   r._lastPass;
        return  first != ~0u;
    }

    const   FECmdBuffer::RenderInfo*    FERenderingDeviceGraph::compiledRenderInfo(FERDGPassId pass) const
    {
        if (!_compiled || !validatePass(pass))
            return  nullptr;

        const   PassEntry&  p   =   _passes[pass._index];
        if (!p._renderInfoBuilt)
            return  nullptr;
        return  &p._renderInfo;
    }

    bool    FERenderingDeviceGraph::compiledTargetKey(FERDGPassId pass,FERenderTargetKey& out) const
    {
        if (!_compiled || !validatePass(pass))
            return  false;

        const   PassEntry&  p   =   _passes[pass._index];
        if (!p._renderInfoBuilt)
            return  false;
        out =   p._targetKey;
        return  true;
    }

    GImgView    FERenderingDeviceGraph::imageView(FERDGResourceId resource) const
    {
        if (!validateResource(resource))
            return  nullptr;

        const   ResourceEntry&  r   =   _resources[resource._index];
        if (r._kind != RDG_RK_IMAGE)
            return  nullptr;
        return  r._view;
    }

    // ===== 输出 =====
    String  FERenderingDeviceGraph::dump() const
    {
        std::ostringstream  out;
        out << "[rdg] frame="   << _frameIndex
            << " passes="       << _passes.size()
            << " resources="    << _resources.size()
            << " compiled="     << (_compiled ? 1 : 0) << "\n";

        uints   declOrder;
        const   uints*  order   =   &declOrder;
        if (_compiled && _order.size() == _passes.size())
        {
            order   =   &_order;
        }
        else
        {
            for (uint32 i = 0; i < uint32(_passes.size()); ++i)
                declOrder.push_back(i);
        }

        for (uint32 oi = 0; oi < uint32(order->size()); ++oi)
        {
            const   uint32  pi  =   (*order)[oi];
            const   auto&   p   =   _passes[pi];
            out << "  pass[" << oi << "] " 
                << (p._name.empty() ? "<unnamed>" : p._name.c_str())
                << " type=" << rdgPassTypeName(p._type)
                << (p._implicit ? " implicit" : "") << "\n";

            for (const auto& a : p._accesses)
            {
                const   auto&   r   =   _resources[a._resource];
                out << "      " << rdgAccessName(a._access) << " " << r._name;

                if (a._readVersion > 0 && a._access != RDG_ACCESS_WRITE)
                    out << "#" << a._readVersion;
                if (a._writeVersion > 0)
                    out << "->v" << a._writeVersion;

                out << " " << usageToString(a._usage);

                if (rdgUsageHas(a._usage,RDG_USAGE_COLOR_ATTACHMENT)
                ||  rdgUsageHas(a._usage,RDG_USAGE_DEPTH_ATTACHMENT))
                {
                    out << " load=" << loadOpToString(a._loadOp)
                        << " store=" << storeOpToString(a._storeOp);
                }
                out << "\n";
            }
        }

        out << "  resources:\n";
        for (uint32 i = 0; i < uint32(_resources.size()); ++i)
        {
            const   auto&   r   =   _resources[i];
            out << "    [" << i << "] " << r._name
                << " " << rdgLifetimeName(r._lifetime)
                << " " << rdgKindName(r._kind);

            if (r._kind == RDG_RK_IMAGE)
            {
                out << " fmt=" << uint32(r._imageDesc._format)
                    << " " << r._imageDesc._width << "x" << r._imageDesc._height
                    << " mips=" << r._imageDesc._mips
                    << " samples=" << r._imageDesc._samples;
            }
            else if (r._kind == RDG_RK_BUFFER)
            {
                out << " bytes=" << r._bufferDesc._size;
            }

            out << " version=" << r._version;

            if (_compiled && r._firstPass != ~0u)
                out << " lifetime=[" << r._firstPass << "," << r._lastPass << "]";

            out << "\n";
        }

        if (!_errors.empty())
        {
            out << "  errors:\n";
            for (const auto& e : _errors)
                out << "    " << e.c_str() << "\n";
        }

        return  out.str();
    }

    /// <summary>
    /// 根据 pass 类型选择调试标签颜色，便于在 RenderDoc 等工具中区分阶段
    /// </summary>
    /// <param name="type">pass 类型</param>
    /// <returns>RGBA 标签颜色</returns>
    static  float4  rdgPassLabelColor(ERDGPassType type)
    {
        switch (type)
        {
        case    RDG_PASS_GRAPHIC  :   return  float4(0.25f,0.80f,0.35f,1.0f);
        case    RDG_PASS_COMPUTE  :   return  float4(0.25f,0.55f,1.00f,1.0f);
        case    RDG_PASS_TRANSFER :   return  float4(1.00f,0.80f,0.25f,1.0f);
        case    RDG_PASS_PRESENT  :   return  float4(0.90f,0.90f,0.90f,1.0f);
        default                   :   return  float4(1.00f,1.00f,1.00f,1.0f);
        }
    }

    String  FERenderingDeviceGraph::passDebugLabel(const PassEntry& pass) const
    {
        String  label   =   "rdg[f=";
                label   +=  std::to_string(_frameIndex);
                label   +=  "] ";
                label   +=  pass._name.empty() ? String("<unnamed>") : pass._name;
        return  label;
    }

    bool    FERenderingDeviceGraph::beginPassLabel(FECmdBuffer& cmd,FERDGPassId pass)
    {
        if (!_compiled || !validatePass(pass))
            return  false;

        const   auto&   p   =   _passes[pass._index];
        cmd.beginDebugLabel(passDebugLabel(p).c_str(),rdgPassLabelColor(p._type));
        return  true;
    }

    bool    FERenderingDeviceGraph::endPassLabel(FECmdBuffer& cmd)
    {
        cmd.endDebugLabel();
        return  true;
    }

    bool    FERenderingDeviceGraph::insertPassMarker(FECmdBuffer& cmd,FERDGPassId pass)
    {
        if (!_compiled || !validatePass(pass))
            return  false;

        const   auto&   p   =   _passes[pass._index];
        cmd.insertDebugMarker(passDebugLabel(p).c_str(),rdgPassLabelColor(p._type));
        return  true;
    }

    bool    FERenderingDeviceGraph::execute(FECmdBuffer& cmd,const PassCallback& callback)
    {
        if (!_compiled)
            return  error("execute: graph must be compiled before execution");

        for (uint32 index : _order)
        {
            const   auto&       pass    =   _passes[index];
            const   FERDGPassId passId  =   {index,pass._generation};

            if (pass._type == RDG_PASS_PRESENT)
            {
                insertPassMarker(cmd,passId);
                continue;
            }

            const   bool    graphic =   (pass._type == RDG_PASS_GRAPHIC);
            const   FECmdBuffer::RenderInfo*    renderInfo  =   nullptr;
            if (graphic)
            {
                if (!pass._renderInfoBuilt)
                    return  error("execute: pass '" + pass._name + "' 缺少编译期 RenderInfo");
                renderInfo  =   &pass._renderInfo;
            }

            beginPassLabel(cmd,passId);
            if (graphic)
            {
                if (cmd.beginRender(*renderInfo) != FEResult::ER_SUCCESS)
                    return  error("execute: beginRender 失败，pass '" + pass._name + "'");
            }
            if (callback)
                callback(passId,renderInfo != nullptr ? *renderInfo : FECmdBuffer::RenderInfo());
            if (graphic)
            {
                if (cmd.endRender(*renderInfo) != FEResult::ER_SUCCESS)
                    return  error("execute: endRender 失败，pass '" + pass._name + "'");
            }
            endPassLabel(cmd);
        }
        return  true;
    }

    // ===== 内部辅助 =====
    bool    FERenderingDeviceGraph::error(const String& message)
    {
        _errors.push_back(message);
        if (!_compiling)
            ++_declErrorCount;
        return  false;
    }

    bool    FERenderingDeviceGraph::validatePass(FERDGPassId pass) const
    {
        if (!pass.isValid() || pass._index >= _passes.size())
            return  false;

        const   auto&   p   =   _passes[pass._index];
        return  p._alive && p._generation == pass._generation;
    }

    bool    FERenderingDeviceGraph::validateResource(FERDGResourceId resource) const
    {
        if (!resource.isValid() || resource._index >= _resources.size())
            return  false;

        const   auto&   r   =   _resources[resource._index];
        return  r._alive && r._generation == resource._generation;
    }

    String  FERenderingDeviceGraph::usageToString(ERDGUsage usage) const
    {
        if (usage == RDG_USAGE_NONE)
            return  "NONE";

        struct  UsageName
        {
            ERDGUsage   _bit;
            const char* _name;
        };
        static  const   UsageName   names[] =
        {
            {   RDG_USAGE_COLOR_ATTACHMENT, "COLOR_ATTACHMENT"  },
            {   RDG_USAGE_DEPTH_ATTACHMENT, "DEPTH_ATTACHMENT"  },
            {   RDG_USAGE_SHADER_READ,      "SHADER_READ"       },
            {   RDG_USAGE_UNIFORM_READ,     "UNIFORM_READ"      },
            {   RDG_USAGE_STORAGE_READ,     "STORAGE_READ"      },
            {   RDG_USAGE_STORAGE_WRITE,    "STORAGE_WRITE"     },
            {   RDG_USAGE_VERTEX_READ,      "VERTEX_READ"       },
            {   RDG_USAGE_INDEX_READ,       "INDEX_READ"        },
            {   RDG_USAGE_INDIRECT_READ,    "INDIRECT_READ"     },
            {   RDG_USAGE_TRANSFER_SRC,     "TRANSFER_SRC"      },
            {   RDG_USAGE_TRANSFER_DST,     "TRANSFER_DST"      },
            {   RDG_USAGE_PRESENT,          "PRESENT"           },
        };

        String  result;
        for (const auto& item : names)
        {
            if (!rdgUsageHas(usage,item._bit))
                continue;
            if (!result.empty())
                result  +=  "|";
            result  +=  item._name;
        }
        return  result.empty() ? "NONE" : result;
    }

    String  FERenderingDeviceGraph::loadOpToString(ERDGLoadOp op) const
    {
        switch(op)
        {
        case RDG_LOAD_CLEAR        :   return  "CLEAR";
        case RDG_LOAD_LOAD         :   return  "LOAD";
        case RDG_LOAD_DONT_CARE    :   return  "DONT_CARE";
        }
        return  "UNKNOWN";
    }

    String  FERenderingDeviceGraph::storeOpToString(ERDGStoreOp op) const
    {
        switch(op)
        {
        case RDG_STORE_STORE        :   return  "STORE";
        case RDG_STORE_DONT_CARE    :   return  "DONT_CARE";
        }
        return  "UNKNOWN";
    }
}
