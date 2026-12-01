#pragma     once

#include    "FEShader.h"

namespace   FE
{

    DEFINE_CLASS_UUID(FEProgram,"{06CE39E8-5615-44A8-A3C5-47A715E7FCD9}");
    /// <summary>
    /// 着色器程序,持有顶点/像素着色器并完成管线链接
    /// </summary>
    class   FEProgram :public RSObject
    {
        IMPLEMENT_CLASS_REFLECT(FEProgram)
    public:

        /// <summary>
        /// 着色器程序创建参数
        /// </summary>
        struct  CreateInfo
        {
            ShaderPtr   _vs     =   nullptr;    ///< 顶点着色器
            ShaderPtr   _ps     =   nullptr;    ///< 像素着色器

        };
        using   ProgramPtr  =   SharedPtr<FEProgram>;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="device">渲染设备</param>
        FEProgram(FEContext& ctx,FEDevice& device)
            :RSObject(ctx,device)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源程序对象</param>
        FEProgram(const FEProgram& other)
            :RSObject(other)
        {
            _cInfo  =   other._cInfo;
        }
        /// <summary>
        /// 获取程序创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const auto& cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建着色器程序
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        bool        create(const CreateInfo& info);
        /// <summary>
        /// 链接顶点/像素着色器
        /// </summary>
        /// <param name="vs">顶点着色器</param>
        /// <param name="ps">像素着色器</param>
        /// <returns>是否链接成功</returns>
        bool        link(ShaderPtr vs,ShaderPtr ps);
    protected:
        CreateInfo  _cInfo;     ///< 程序创建参数
    public:
        /// <summary>
        /// 从源码文件创建着色器程序
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="vs">顶点着色器源码路径</param>
        /// <param name="ps">像素着色器源码路径</param>
        /// <returns>着色器程序指针</returns>
        static  ProgramPtr  create(FEContext& ctx,const char* vs,const char* ps);

    };
    /// <summary>
    /// 着色器程序智能指针别名
    /// </summary>
    using   ProgramPtr  =   SharedPtr<FEProgram>;
    /// <summary>
    /// 着色器程序指针列表
    /// </summary>
    using   Programs    =   std::vector<ProgramPtr>;
}
