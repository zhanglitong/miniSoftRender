#pragma     once

#include    "../FEObject.h"
#include    "FECmdBuffer.h"
#include    "FEGraphicEnums.h"
#include    "FEShaderDefine.h"
#include    "FEConstUuid.h"
#include    "../FEBuffer.hpp"
#include    "FEDSet.h"
#include    "FEDSetLayout.h"
#include    "FEDSetPool.h"
#include    "FEGPUBuffer.h"
#include    "FEPipeline.h"
#include    "FERenderPass.h"
#include    "FEShader.h"

namespace   FE
{
    /// ===== OIT SSBO binding 常量 =====
    /// 合成趟(oit/color.frag)自己一套管线,固定用 set 0 的 10/11/12;
    /// 几何趟(OIT 变体管线)走独立的 set 1(见 FEShaderDefine.h 的 OIT_SET_BIND_*)
    constexpr   uint    OIT_BIND_COUNTER        =   10;
    constexpr   uint    OIT_BIND_HEAD           =   11;
    constexpr   uint    OIT_BIND_LIST           =   12;

    /// <summary>
    /// 逐像素透明层 OIT 管理器
    ///
    /// 两种存储模式由 OIT_SLOT_K(FEShaderDefine.h)选择:
    ///   OIT_SLOT_K > 0 : 每像素固定 K 个槽,几何趟无锁预订层号、槽内无序,
    ///                    合成趟统一按深度排序(超出 K 的片元丢弃)
    ///   OIT_SLOT_K = 0 : 旧 PPLL 每像素链表(maxNodesPerPixel 决定每像素平均预算)
    ///
    /// 三条 buffer:
    ///   - CounterSBO      : atomic counter + screen dimensions
    ///   - HeadIndexSBO    : PPLL=每像素链表头(W*H uint32);
    ///                       K 槽=每像素已预订层数(W*H uint32)
    ///   - LinkedListSBO   : PPLL=节点池(maxNodes × OITNode);
    ///                       K 槽=槽池(W*H*K × OITSlot)
    ///
    /// 几何趟由 FEMaterialPBR/FEMaterialText 的 OIT 变体管线直接写这三个 buffer
    /// (共享 set 1 的 binding 0/1/2),本管理器只负责分配/清零/屏障与合成趟(10/11/12)。
    /// Color Pass: 全屏三角形, depthTest OFF, 预乘 alpha 混合
    /// </summary>
    class   FE_API  FEOITManager : public FEObject
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEOITManager(FEContext& ctx);
        /// <summary>
        /// 析构函数
        /// </summary>
        ~FEOITManager();

        /// <summary>
        /// 初始化：创建 SSBO、load shader、build pipeline、alloc DSets
        /// @param screenW/screenH 屏幕分辨率，每像素一个 head index
        /// <param name="maxNodesPerPixel">每像素最大透明层数（默认 32）</param>
        /// <param name="sampleCount">渲染目标采样数（MSAA，需与 FEScene 一致）</param>
        /// <returns>是否初始化成功</returns>
        bool    init(uint32_t screenW, uint32_t screenH, uint32_t maxNodesPerPixel = 32, uint sampleCount = 1);

        /// <summary>
        /// 窗口尺寸变化:容量内只更新 counter 里的屏幕尺寸(shader 用它的
        /// screenW/H 计算像素索引),无需重建 SSBO。
        /// 超出预分配容量返回 false(本实现不重建 SSBO,超出容量即停用 OIT),
        /// 调用方应停用 OIT 回退 alpha 混合。
        /// 调用前必须保证 GPU 空闲(不能在帧中间调用)
        /// </summary>
        /// <param name="screenW">新的屏幕宽</param>
        /// <param name="screenH">新的屏幕高</param>
        /// <returns>是否在预分配容量内</returns>
        bool    resizeScreen(uint32_t screenW, uint32_t screenH);

        /// <summary>
        /// 每帧开头调用：清空 counter + headIndex
        /// 在所有透明物体 draw 之前，且在 geometry pass 的 beginRender 之前
        /// </summary>
        /// <param name="cmd">目标命令缓冲</param>
        void    resetFrame(CMDPtr cmd);

        /// <summary>
        /// Pipeline barrier：reset → Geometry Pass 之间
        /// </summary>
        /// <param name="cmd">目标命令缓冲</param>
        void    barrierToGeometry(CMDPtr cmd);

        /// <summary>
        /// Pipeline barrier：Geometry Pass → Color Pass 之间
        /// </summary>
        /// <param name="cmd">目标命令缓冲</param>
        void    barrierToColor(CMDPtr cmd);

        /// <summary>
        /// 把 3 个 OIT SSBO 绑定到指定 DSet 的给定 binding:
        /// 合成趟传 set 0 的 10/11/12(OIT_BIND_*),
        /// 几何趟的共享 set 1 传 OIT_SET_BIND_COUNTER/HEAD/LIST
        /// </summary>
        /// <param name="dset">目标描述符集</param>
        /// <param name="bindCounter">counter SSBO 的绑定位置</param>
        /// <param name="bindHead">headIndex SSBO 的绑定位置</param>
        /// <param name="bindList">链表/槽池 SSBO 的绑定位置</param>
        void    bindToDSet(DSet dset,
                           uint bindCounter,
                           uint bindHead,
                           uint bindList);

        // ===== 全局活动实例 =====
        /// <summary>
        /// 设置当前活动 OIT 管理器（场景初始化时调用；
        /// FEMaterialPBR 判定是否走 OIT 变体、并据此绑定 SSBO）
        /// </summary>
        /// <param name="mgr">新的活动管理器,可为空</param>
        static  void            setActive(FEOITManager* mgr);
        /// <summary>
        /// 获取当前活动 OIT 管理器
        /// </summary>
        /// <returns>活动管理器指针,未设置时为空</returns>
        static  FEOITManager*   active();

        // ===== 合成趟 =====
        /// <summary>
        /// 从链表合成透明层:绑定合成管线与 dsets,画全屏三角形。
        /// 调用方负责 beginRender/endRender(合成目标与附件由帧图决定),
        /// 本方法只负责"怎么合成"
        /// </summary>
        /// <param name="cmd">目标命令缓冲</param>
        void    composite(CMDPtr cmd);

        // ===== 资源访问 =====
        /// <summary>
        /// 获取合成趟管线
        /// </summary>
        /// <returns>合成管线</returns>
        Pipeline    colorPipeline()         const { return _colorPipeline; }
        /// <summary>
        /// 获取合成趟描述符集
        /// </summary>
        /// <returns>合成趟描述符集列表</returns>
        DSets       colorDSets()            const { return _colorDSets; }

        /// <summary>
        /// 几何趟(OIT 变体管线)共用的描述符集(set = 1):
        /// 三个透明层 SSBO 是全局逐帧资源,所有透明材质绑定同一份,
        /// 材质的 set 0 因此无需为 OIT 复制一套描述符集
        /// </summary>
        /// <returns>共享描述符集</returns>
        DSet        listDSet()              const { return _listDSet; }
        /// <summary>
        /// 几何趟共享描述符集的布局(set = 1):
        /// 建趟方把它作为趟级全局布局追加到材质布局之后,材质据此创建趟管线
        /// </summary>
        /// <returns>共享描述符集布局</returns>
        DSetLayout  listLayout()            const { return _listLayout; }

        /// <summary>
        /// 获取屏幕宽
        /// </summary>
        /// <returns>屏幕宽(像素)</returns>
        uint32_t    screenWidth()           const { return _screenW; }
        /// <summary>
        /// 获取屏幕高
        /// </summary>
        /// <returns>屏幕高(像素)</returns>
        uint32_t    screenHeight()          const { return _screenH; }
        /// 渲染目标采样数:OIT 变体管线克隆时需与之匹配(由 FEMaterialPBR 使用)
        /// <summary>
        /// 获取渲染目标采样数
        /// </summary>
        /// <returns>采样数</returns>
        uint        sampleCount()           const { return _sampleCount; }
        /// 节点池总容量:溢出告警与日志用
        /// <summary>
        /// 获取节点池总容量
        /// </summary>
        /// <returns>节点池总容量</returns>
        uint32_t    maxNodes()              const { return _maxNodes; }

    protected:
        FEContext&  _ctx;                       ///< 引擎上下文
        uint32_t    _screenW        =   0;      ///< 屏幕宽
        uint32_t    _screenH        =   0;      ///< 屏幕高
        uint32_t    _maxNodes       =   0;      ///< 节点池总容量
        uint        _sampleCount    =   1;      ///< 渲染目标采样数
        /// 头索引缓冲实际容量(像素数),初始化时按 max(W*H, OIT_HEAD_CAPACITY) 定
        uint64_t    _headPixels     =   0;

        /// 每像素头索引缓冲的预分配容量(像素数):按 4K 预留,
        /// 窗口在容量内变化时 OIT 无需重建,只更新 counter 中的屏幕尺寸
        static  constexpr   uint64_t    OIT_HEAD_CAPACITY    =   3840ull * 2160ull;

        // SSBO
        SBO         _counterSBO;    // 4 × uint32: {count, maxCount, screenW, screenH}
        SBO         _headIndexSBO;  // 容量 × uint32(按 OIT_HEAD_CAPACITY 预分配)
        SBO         _linkedListSBO; // 节点池/槽池(maxNodes × OITNode/OITSlot)

        // 几何趟共享描述符集(set = 1),生命周期与三个 SSBO 一致
        DSetLayout  _listLayout;        ///< 共享描述符集布局
        DSetPool    _listPool;          ///< 共享描述符集池
        DSet        _listDSet;          ///< 共享描述符集

        // Pipeline
        Shader      _colorVS;           ///< 合成趟顶点着色器
        Shader      _colorFS;           ///< 合成趟片元着色器
        Pipeline    _colorPipeline;     ///< 合成趟管线

        // Descriptor sets
        DSets       _colorDSets;     // Color pipeline 的 DSets（含 3 个 SSBO）

        bool        _initialized    =   false;      ///< 是否已初始化
    };

    /// <summary>
    /// OIT 管理器智能指针别名
    /// </summary>
    using   OITManager   =   SharedPtr<FEOITManager>;
    /// <summary>
    /// OIT 管理器指针列表
    /// </summary>
    using   OITManagers  =   std::vector<OITManager>;
}
