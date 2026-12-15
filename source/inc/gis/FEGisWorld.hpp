#pragma     once

#include    <map>
#include    <memory>
#include    <set>
#include    <string>
#include    <vector>

#include    "FEGisTypes.hpp"
#include    "FEGisTileSource.hpp"
#include    "../graphic/FEDevice.h"
#include    "../graphic/FEPipeline.h"
#include    "../graphic/FETexture.h"
#include    "../graphic/FEViewer.h"

namespace   FE
{
    class   FECmdBuffer;
    class   FEContext;
    class   FEImage;

    /// <summary>
    /// GIS 地形世界:持有配置、瓦片数据源、四叉树调度与 GPU 资源,
    /// 在场景的 Scene pass 中绘制球面地形(影像 + DEM 位移 + 裙边)。
    /// 生命周期由外部持有,调用顺序:open → 每帧 update/render → destroy。
    /// </summary>
    class   FE_API  FEGisWorld
    {
    public:
        /// <summary>
        /// 推送常量(与 gis/shader.vert 中的块布局严格对应,80 字节)
        /// </summary>
        struct  PushConstants
        {
            float   _rect[4];       ///< lon0(西),lat0(北),dLon,dLat(弧度)
            float   _imgUv[4];      ///< 影像 UV:u0,v0,us,vs
            float   _demUv[4];      ///< DEM UV:u0,v0,us,vs
            float   _origin[4];     ///< xyz=世界原点(ECEF),w=DEM 高度缩放
            float   _params[4];     ///< x=贴地偏移,y=裙边深度,z=网格间距(度),w=保留
            float   _vp[16];        ///< 视图投影矩阵(列主序),绘制前每帧填充
        };
    public:
        /// <summary>
        /// 构造世界
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGisWorld(FEContext& ctx);
        /// <summary>
        /// 析构世界,自动释放 GPU 资源
        /// </summary>
        ~FEGisWorld();
        /// <summary>
        /// 打开 .fearth:解析配置、打开数据源、建立管线与共享网格、初始化相机
        /// </summary>
        /// <param name="fileName">配置文件路径</param>
        /// <returns>是否成功</returns>
        bool    open(const String& fileName);
        /// <summary>
        /// 释放全部 GPU 资源(幂等)
        /// </summary>
        void    destroy();
        /// <summary>
        /// 是否处于可用状态
        /// </summary>
        /// <returns>open 成功且未销毁</returns>
        bool    alive() const
        {
            return  _alive;
        }
        /// <summary>
        /// 最近一次打开失败的原因
        /// </summary>
        /// <returns>错误文本</returns>
        const   String&     lastError() const
        {
            return  _error;
        }
        /// <summary>
        /// 读取配置
        /// </summary>
        /// <returns>配置常量引用</returns>
        const   GisConfig&  config() const
        {
            return  _config;
        }
        /// <summary>
        /// 每帧更新:根据相机遍历四叉树、调度瓦片加载、维护 LRU
        /// </summary>
        void    update();
        /// <summary>
        /// 在 Scene pass 中录制地形绘制命令
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        void    render(FECmdBuffer& cmd);
        /// <summary>
        /// 当前帧实际提交的瓦片数(调试/自测用)
        /// </summary>
        /// <returns>绘制条目数</returns>
        uint    drawCount() const
        {
            return  uint(_draws.size());
        }
        /// <summary>
        /// 当前缓存的瓦片条目数(调试/自测用)
        /// </summary>
        /// <returns>缓存条目数</returns>
        uint    cacheCount() const
        {
            return  uint(_entries.size());
        }
        /// <summary>
        /// 当前帧可见瓦片数(调试/自测用)
        /// </summary>
        /// <returns>可见瓦片数</returns>
        uint    visibleCount() const
        {
            return  uint(_visible.size());
        }
    private:
        /// <summary>
        /// 单个瓦片条目:影像纹理、DEM 纹理与对应的描述符集
        /// </summary>
        struct  Entry
        {
            TexPtr          _image      =   nullptr;    ///< 影像纹理(可为空)
            TexPtr          _dem        =   nullptr;    ///< DEM 纹理(可为空)
            DSets           _sets;                      ///< 每瓦片描述符集
            float           _imgUv[4]   =   { 0,0,1,1 };///< 节点相对于影像纹理的 UV 子矩形
            float           _demUv[4]   =   { 0,0,1,1 };///< 节点相对于 DEM 纹理的 UV 子矩形
            uint64          _lastUse    =   0;          ///< 最近使用帧号(LRU)
        };
        /// <summary>
        /// 一条绘制记录:节点、实际使用的纹理条目与 UV 子矩形
        /// </summary>
        struct  DrawItem
        {
            GisTileId       _id;
            Entry*          _entry      =   nullptr;
            float           _imgUv[4]   =   { 0,0,1,1 };
            float           _demUv[4]   =   { 0,0,1,1 };
        };
        /// <summary>
        /// 四叉树节点状态机
        /// </summary>
        enum    NodeState
        {
            NS_EMPTY        =   0,      ///< 未请求
            NS_PENDING      =   1,      ///< 已入队
            NS_READY        =   2,      ///< 已加载
            NS_FAILED       =   3,      ///< 不可用(负缓存)
        };
        using   EntryMap        =   std::map<GisTileId,std::shared_ptr<Entry>>;
        using   IdList          =   std::vector<GisTileId>;
        using   IdSet           =   std::set<GisTileId>;
        using   HasCache        =   std::map<GisTileId,char>;
    private:
        /// <summary>
        /// 初始化共享网格(17x17 顶点 + 四边裙边)与通用 1x1 纹理
        /// </summary>
        /// <returns>是否成功</returns>
        bool    createSharedResources();
        /// <summary>
        /// 初始化相机(按 view.mode 摆放三视图)
        /// </summary>
        void    setupCamera();
        /// <summary>
        /// 遍历四叉树收集可见节点
        /// </summary>
        /// <param name="id">当前节点</param>
        /// <param name="eye">相机 ECEF 位置</param>
        /// <param name="out">可见节点输出</param>
        void    traverse(const GisTileId& id,const real3& eye,IdList& out);
        /// <summary>
        /// 由视图投影矩阵构建 6 个归一化视锥平面
        /// </summary>
        /// <param name="vp">视图投影矩阵(列主序)</param>
        void    buildFrustum(const mat4& vp);
        /// <summary>
        /// 瓦片包围球是否与视锥相交
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <returns>是否可见</returns>
        bool    tileInFrustum(const GisTileId& id) const;
        /// <summary>
        /// 处理加载队列(按帧预算)
        /// </summary>
        void    processQueue();
        /// <summary>
        /// 加载单个瓦片的自身纹理(影像 + DEM),失败写入负缓存
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <returns>是否产生可用条目</returns>
        bool    loadEntry(const GisTileId& id);
        /// <summary>
        /// 取得可见节点的可绘制条目:优先自身纹理,缺失时回退到祖先纹理,
        /// 依赖的纹理尚未加载完成时返回空(下一帧重试),并为节点建立独立描述符集
        /// </summary>
        /// <param name="id">节点编号</param>
        /// <returns>可绘制条目,未就绪返回空</returns>
        Entry*  ensureEntry(const GisTileId& id);
        /// <summary>
        /// 创建瓦片条目并绑定描述符
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <param name="image">影像纹理</param>
        /// <param name="dem">DEM 纹理</param>
        /// <returns>是否成功</returns>
        bool    createEntry(const GisTileId& id,TexPtr image,TexPtr dem);
        /// <summary>
        /// 查找已加载条目
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <returns>条目指针,未命中返回空</returns>
        Entry*  findEntry(const GisTileId& id);
        /// <summary>
        /// 向上查找拥有影像纹理的已加载条目
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <param name="steps">最多回溯级数</param>
        /// <returns>条目与祖先编号</returns>
        Entry*  findImageEntry(const GisTileId& id,GisTileId& owner,int32 steps = 10);
        /// <summary>
        /// 向上查找拥有 DEM 纹理的已加载条目
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <param name="owner">输出祖先编号</param>
        /// <param name="steps">最多回溯级数</param>
        /// <returns>条目指针</returns>
        Entry*  findDemEntry(const GisTileId& id,GisTileId& owner,int32 steps = 10);
        /// <summary>
        /// 数据源是否有该瓦片(带缓存)
        /// </summary>
        /// <param name="source">数据源</param>
        /// <param name="id">瓦片编号</param>
        /// <returns>是否存在</returns>
        bool    sourceHas(FEGisTileSource* source,const GisTileId& id);
        /// <summary>
        /// 是否存在任一子节点数据
        /// </summary>
        /// <param name="id">父节点</param>
        /// <returns>是否存在子节点</returns>
        bool    hasChildData(const GisTileId& id);
        /// <summary>
        /// 四个子节点是否都已具备可绘制条目;未就绪时为它们入队加载,
        /// 父节点继续绘制,避免缩放过程中出现空洞闪烁
        /// </summary>
        /// <param name="id">父节点</param>
        /// <returns>是否可以拆分</returns>
        bool    childrenReady(const GisTileId& id);
        /// <summary>
        /// 由节点计算相对祖先的 UV 子矩形
        /// </summary>
        /// <param name="node">节点</param>
        /// <param name="owner">祖先</param>
        /// <param name="uv">输出 u0,v0,us,vs</param>
        void    subUv(const GisTileId& node,const GisTileId& owner,float uv[4]) const;
        /// <summary>
        /// 从传感器层级向上取最近有数据的祖先
        /// </summary>
        /// <param name="source">数据源</param>
        /// <param name="id">起始节点</param>
        /// <returns>有数据的最近祖先</returns>
        GisTileId   nearestDataId(FEGisTileSource* source,const GisTileId& id);
        /// <summary>
        /// 计算节点到相机距离(米)
        /// </summary>
        /// <param name="id">瓦片编号</param>
        /// <param name="eye">相机 ECEF</param>
        /// <returns>距离</returns>
        real    distanceTo(const GisTileId& id,const real3& eye) const;
        /// <summary>
        /// 释放最久未使用的条目
        /// </summary>
        void    evict();
        /// <summary>
        /// 释放若干帧前淘汰的条目
        /// </summary>
        void    purgeRetired();
        /// <summary>
        /// 创建 1x1 占位纹理
        /// </summary>
        /// <param name="rgba">RGBA 颜色</param>
        /// <param name="fmt">纹理格式</param>
        /// <returns>纹理</returns>
        TexPtr  createSolidTexture(const uint8 rgba[4],FEFormat fmt);
        /// <summary>
        /// 创建 DEM 浮点纹理
        /// </summary>
        /// <param name="edge">边长</param>
        /// <param name="heights">高度数据</param>
        /// <returns>纹理</returns>
        TexPtr  createDemTexture(int32 edge,const std::vector<float>& heights);
    private:
        FEContext&                  _ctx;
        GisConfig                   _config;
        bool                        _alive          =   false;
        String                      _error;                         ///< 打开失败原因
        /// <summary>
        /// 世界原点(ECEF):所有几何与相机都相对该点,保证 float 精度
        /// </summary>
        real3                       _origin         =   real3(0.0);
        /// <summary>
        /// 影像与 DEM 数据源
        /// </summary>
        GisTileSourcePtr            _imageSource;
        GisTileSourcePtr            _demSource;
        /// <summary>
        /// 影像/DEM 层的高程比例与偏移
        /// </summary>
        real                        _heightScale    =   0.2;
        real                        _heightBias     =   -1000.0;
        /// <summary>
        /// 管线与共享网格
        /// </summary>
        Pipeline                    _pipeline;
        VBO                         _gridVbo;
        IBO                         _gridIbo;
        uint                        _gridIndexCount =   0;
        /// <summary>
        /// 通用占位纹理
        /// </summary>
        TexPtr                      _whiteTexture;
        TexPtr                      _zeroDem;
        /// <summary>
        /// 瓦片缓存与调度状态
        /// </summary>
        EntryMap                    _entries;
        /// <summary>
        /// 延迟释放的条目:避免 GPU 仍在使用的纹理/描述符集被立刻销毁
        /// </summary>
        std::vector<std::pair<uint64,std::shared_ptr<Entry>>>   _retired;
        IdList                      _visible;
        IdList                      _queue;
        IdSet                       _pending;
        IdSet                       _negative;
        HasCache                    _hasImage;
        HasCache                    _hasDem;
        std::vector<DrawItem>       _draws;
        /// <summary>
        /// 最大允许加载级别(按失败次数动态降级)
        /// </summary>
        int32                       _levelCap       =   15;
        int32                       _levelFails[20] =   {};
        /// <summary>
        /// 帧号与预算
        /// </summary>
        uint64                      _frame          =   0;
        uint                        _loadBudget     =   4;
        uint                        _cacheCapacity  =   512;
        uint                        _maxDraws       =   512;
        /// <summary>
        /// 渲染状态:是否需要绘制经纬网格(贴地)
        /// </summary>
        bool                        _drawGrid       =   false;
        /// <summary>
        /// 本帧视锥平面:每行 (a,b,c,d),法线已归一化
        /// </summary>
        real                        _frustum[6][4]  =   {};
        /// <summary>
        /// 本帧半 FOV 正切与屏幕高度:用于屏幕像素估算
        /// </summary>
        real                        _tanHalfFov     =   0.41421356;
        real                        _screenHeight   =   1080.0;
    };

    /// <summary>
    /// 创建 GIS 场景查看器:作为独立的 FEViewer 挂在场景中,
    /// 在 Scene pass 中调用世界的 update/render,与主相机共用同一视角
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="world">GIS 世界</param>
    /// <param name="camera">场景相机</param>
    /// <returns>查看器对象</returns>
    FE_API  Viewer  gisCreateViewer(FEContext& ctx,std::shared_ptr<FEGisWorld> world,Camera camera);
}
