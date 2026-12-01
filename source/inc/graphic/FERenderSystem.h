#pragma     once

#include    "FEDevice.h"
#include    "FEShader.h"

namespace   FE
{

    /// <summary>
    /// GPU 类型
    /// </summary>
    enum   GPUType :uint8
    {
        DEV_TYPE_OTHER           = 0,   ///< 其它/未知
        DEV_TYPE_INTEGRATED_GPU  = 1,   ///< 集成显卡
        DEV_TYPE_DISCRETE_GPU    = 2,   ///< 独立显卡
        DEV_TYPE_VIRTUAL_GPU     = 3,   ///< 虚拟显卡
        DEV_TYPE_CPU             = 4,   ///< CPU 软件渲染
    } ;

    /// <summary>
    /// 单个 GPU 设备信息
    /// </summary>
    struct  GPU
    {
        FEUuid      gpuId;                      ///< GPU 唯一标识
        String      name;                       ///< GPU 名称
        GPUType     type        =   DEV_TYPE_OTHER;     ///< GPU 类型
        uint        apiVersion  =   0;          ///< 支持的图形 API 版本
        Handle      gpu         =   nullptr;    ///< 原生 GPU 句柄

        /// <summary>
        /// GPU 信息是否有效
        /// </summary>
        /// <returns>原生句柄是否非空</returns>
        bool    isValid() const
        {
            return  gpu != nullptr;
        }
    };
    /// <summary>
    /// GPU 信息列表
    /// </summary>
    using   GPUs    =   std::vector<GPU>;

    /// <summary>
    /// 渲染系统抽象基类,负责枚举 GPU 与创建设备
    /// </summary>
    class   FE_API  FERenderSystem :public FEObject
    {
    public:
        /// <summary>
        /// 渲染系统智能指针别名
        /// </summary>
        using   RenderSys   =   SharedPtr<FERenderSystem>;
        /// <summary>
        /// 原生句柄类型
        /// </summary>
        using   Handle      =   void*;
    public:

        /// <summary>
        /// 获取 GPU 类型的字符串名称
        /// </summary>
        /// <param name="type">GPU 类型</param>
        /// <returns>类型名称</returns>
        static  inline  auto    nameOf(GPUType type)
        {
            switch(type)
            {
            case DEV_TYPE_OTHER         :   return  "OTHER";
            case DEV_TYPE_INTEGRATED_GPU:   return  "INTEGRATED";
            case DEV_TYPE_DISCRETE_GPU  :   return  "DISCRETE";
            case DEV_TYPE_VIRTUAL_GPU   :   return  "VIRTUAL";
            case DEV_TYPE_CPU           :   return  "CPU";
            default                     :   return  "OTHER";
            }
        }
        /// <summary>
        /// 根据字符串名称解析 GPU 类型
        /// </summary>
        /// <param name="name">类型名称</param>
        /// <returns>解析出的 GPU 类型,未知名称返回 DEV_TYPE_OTHER</returns>
        static  inline  auto    GPUTypeFromName(const char* name)
        {
            if(_stricmp(nameOf(DEV_TYPE_OTHER               ),  name) == 0)     return DEV_TYPE_OTHER           ;
            else if(_stricmp(nameOf(DEV_TYPE_INTEGRATED_GPU ),  name) == 0)     return DEV_TYPE_INTEGRATED_GPU  ;
            else if(_stricmp(nameOf(DEV_TYPE_DISCRETE_GPU   ),  name) == 0)     return DEV_TYPE_DISCRETE_GPU    ;
            else if(_stricmp(nameOf(DEV_TYPE_VIRTUAL_GPU    ),  name) == 0)     return DEV_TYPE_VIRTUAL_GPU     ;
            else if(_stricmp(nameOf(DEV_TYPE_CPU            ),  name) == 0)     return DEV_TYPE_CPU             ;
            else                                                                return DEV_TYPE_OTHER           ;
        }
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FERenderSystem(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源渲染系统</param>
        FERenderSystem(const FERenderSystem& other)
            :FEObject(other)
        {}
        /// <summary>
        /// 获取信息
        /// </summary>
        /// <param name="id">GPU 唯一标识</param>
        /// <returns>对应 GPU 信息,未找到时为空结构</returns>
        inline  GPU         gpu(const FEUuid& id)
        {
            auto&   gpus    =   gpuList();
            for (auto& gpu : gpus)
            {
                if (gpu.gpuId == id)
                    return  gpu;
            }
            return  {};
        }
        /// <summary>
        /// 获取显卡列表
        /// </summary>
        /// <returns>GPU 列表常量引用</returns>
        virtual const GPUs& gpuList() const         =   0;
        /// <summary>
        /// 初始化渲染系统
        /// </summary>
        /// <returns>执行结果</returns>
        virtual FEResult    create()                =   0;
        /// <summary>
        /// 创建渲染设备
        /// </summary>
        /// <returns>渲染设备对象</returns>
        virtual Device      createDevice()          =   0;
    public:
        /// <summary>
        /// 创建渲染系统
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="clsId">渲染系统实现类标识</param>
        /// <returns>渲染系统对象,创建失败时为空</returns>
        static  RenderSys   create(FEContext& ctx,const FEUuid& clsId)
        {
            auto    pCreater     =   ctx.creators().isExist(clsId);
            if (pCreater == nullptr)
                return  nullptr;
            auto    result  =   (*pCreater)(ctx,{});
            if (result == nullptr)
                return  nullptr;
            else
                return  result->cast<FERenderSystem>();
        }
    };

    /// <summary>
    /// 渲染系统智能指针别名
    /// </summary>
    using   RenderSys   =   SharedPtr<FERenderSystem>;
    /// <summary>
    ///  Vulkan 渲染系统标识 {6BA6DF09-E1D8-449B-893E-140952BD6BEE}
    /// </summary>
    inline  static  FEUuid  RS_VULKAN       =   FEUuid({ 0x6ba6df09, 0xe1d8, 0x449b, { 0x89, 0x3e, 0x14, 0x9, 0x52, 0xbd, 0x6b, 0xee } });
    /// <summary>
    /// WebGPU 渲染系统标识 {730F1C2C-7AE6-4A69-A39E-0C591C659E97}
    /// </summary>
    static const    FEUuid  RS_WEBGPU       =   FEUuid({ 0x730f1c2c, 0x7ae6, 0x4a69, { 0xa3, 0x9e, 0xc, 0x59, 0x1c, 0x65, 0x9e, 0x97 } });
    /// <summary>
    /// FastEarth 渲染系统标识 {01B71260-C1CE-4DF4-B58C-7E727DFDCBB4}
    /// </summary>
    inline  static  FEUuid  RS_FASTEARTH    =   FEUuid({ 0x1b71260, 0xc1ce, 0x4df4, { 0xb5, 0x8c, 0x7e, 0x72, 0x7d, 0xfd, 0xcb, 0xb4 } });


}
