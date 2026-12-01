#pragma     once

#include    "FETexture.h"
#include    "FEGImage.h"
#include    "FEViewer.h"
#include    "../FECamera.hpp"
#include    "../node/FENode.hpp"

namespace   FE
{
    class   FEScene;

    /// <summary>
    /// 实时反射探针:把场景渲染进一张 cubemap(6 面各 90° 视锥),
    /// 作为环境贴图交给 PBR 材质使用。
    /// 典型用法(玻璃球):
    ///   1. FEScene::createReflectionProbe(球节点,256)
    ///   2. 球材质 setEnvironmentMap(probe->cube())
    ///   3. 每帧由 FEScene::onFrameRender 在主趟之前调用 capture
    /// 探针相机位于 owner 的世界坐标;近裁剪面取 owner 包围盒外接半径的 1.02 倍,
    /// 把 owner 自身整体裁掉以避免自反射(不能隐藏工厂——同材质的其他对象也在其中)。
    /// </summary>
    class   FE_API  FEReflectionProbe :public FEObject
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEReflectionProbe(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源反射探针</param>
        FEReflectionProbe(const FEReflectionProbe& other)
            :FEObject(other)
            ,_owner(other._owner)
            ,_cube(other._cube)
            ,_faceViews(other._faceViews)
            ,_depthImage(other._depthImage)
            ,_depthView(other._depthView)
            ,_cameras(other._cameras)
            ,_viewer(other._viewer)
            ,_size(other._size)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEReflectionProbe();

        /// <summary>
        /// 创建 cubemap 渲染目标、深度目标与 6 个面相机
        /// </summary>
        /// <param name="owner">探针所属节点(捕获时排除自身)</param>
        /// <param name="format">颜色格式(需与场景渲染目标一致)</param>
        /// <param name="size">单面边长</param>
        bool    setup(const Node& owner,FEFormat format,uint size = 256);
        /// <summary>
        /// 销毁探针全部资源
        /// </summary>
        void    destroy();

        /// <summary>
        /// 逐面把场景渲染到 cubemap;会改写相机 UBO,
        /// 调用方(通常是 FEScene)负责随后恢复主相机数据
        /// </summary>
        /// <param name="scene">所属场景</param>
        /// <param name="cmd">用于录制捕获命令的命令缓冲</param>
        /// <returns>是否捕获成功</returns>
        bool    capture(FEScene& scene,CMDPtr cmd);

        /// <summary>
        /// 探针资源是否已就绪
        /// </summary>
        /// <returns>是否有效</returns>
        inline  bool    isValid() const
        {
            return  _cube != nullptr && _faceViews.size() == 6 && _viewer != nullptr;
        }
        /// <summary>
        /// 获取探针 cubemap 纹理
        /// </summary>
        /// <returns>cubemap 纹理</returns>
        inline  TexPtr  cube() const
        {
            return  _cube;
        }
        /// <summary>
        /// 获取 cubemap 单面边长
        /// </summary>
        /// <returns>单面边长</returns>
        inline  uint    size() const
        {
            return  _size;
        }
        /// <summary>
        /// 获取探针所属节点
        /// </summary>
        /// <returns>所属节点常量引用</returns>
        inline  const   Node&   owner() const
        {
            return  _owner;
        }
    protected:
        Node                _owner      =   nullptr;    ///< 探针所属节点
        TexPtr              _cube       =   nullptr;    ///< 探针 cubemap 纹理
        GImgViews           _faceViews;                 ///< 6 个面的图像视图
        GImage              _depthImage =   nullptr;    ///< 深度图像
        GImgView            _depthView  =   nullptr;    ///< 深度视图
        std::vector<Camera> _cameras;                   ///< 6 个面相机
        Viewer              _viewer     =   nullptr;    ///< 捕获用查看器
        uint                _size       =   0;          ///< 单面边长
    };

    /// <summary>
    /// 反射探针智能指针别名
    /// </summary>
    using   ReflectionProbe     =   SharedPtr<FEReflectionProbe>;
    /// <summary>
    /// 反射探针指针列表
    /// </summary>
    using   ReflectionProbes    =   std::vector<ReflectionProbe>;
}
