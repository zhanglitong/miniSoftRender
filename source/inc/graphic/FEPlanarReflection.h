#pragma     once

#include    "../FEObject.h"
#include    "FETexture.h"
#include    "FEGImage.h"
#include    "FEViewer.h"
#include    "../FECamera.hpp"
#include    "FECmdBuffer.h"
#include    "../FEDefine.h"

namespace   FE
{
    class   FEScene;
    /// <summary>
    /// 平面镜面反射:以水平面(y=height)把主相机镜像成反射相机,
    /// 把不透明场景渲染到半分辨率颜色目标,并在主趟之前把反射 VP 写入全局 UBO。
    /// 水面材质(或任意镜面材质)用 _reflectVP 投影世界坐标采样该纹理。
    /// 水面自身必须位于透明队列,从而被本反射趟的"仅不透明区间"排除。
    /// 注意:反射目标为单采样,主场景需保持 sampleCount=1 以复用同一批管线。
    /// </summary>
    class   FE_API  FEPlanarReflection : public FEObject
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEPlanarReflection(FEContext& ctx);
        /// <summary>
        /// 析构
        /// </summary>
        ~FEPlanarReflection();
        /// <summary>
        /// 创建(或按新尺寸/格式重建)反射颜色与深度目标
        /// </summary>
        /// <param name="width">主视图宽</param>
        /// <param name="height">主视图高</param>
        /// <param name="format">颜色格式(与交换链一致)</param>
        /// <returns>是否就绪</returns>
        bool    setup(uint width,uint height,FEFormat format);
        /// <summary>
        /// 释放全部 GPU 资源
        /// </summary>
        void    destroy();
        /// <summary>
        /// 目标是否可用
        /// </summary>
        /// <returns>颜色/深度/相机/查看器均就绪返回 true</returns>
        bool    isValid() const
        {
            return  _color != nullptr && _depthView != nullptr
                &&  _camera != nullptr && _viewer != nullptr;
        }
        /// <summary>
        /// 反射颜色纹理(供材质绑定)
        /// </summary>
        /// <returns>纹理</returns>
        TexPtr  texture() const
        {
            return  _color;
        }
        /// <summary>
        /// 设置镜面高度(世界坐标 y)
        /// </summary>
        /// <param name="height">水面高度</param>
        void    setPlaneHeight(real height)
        {
            _planeHeight    =   height;
        }
        /// <summary>
        /// 镜面高度
        /// </summary>
        /// <returns>水面世界坐标 y</returns>
        real    planeHeight() const
        {
            return  _planeHeight;
        }
        /// <summary>
        /// 由主相机计算镜像相机与反射矩阵
        /// </summary>
        /// <param name="scene">所在场景</param>
        void    update(FEScene& scene);
        /// <summary>
        /// 录制反射趟(渲染不透明场景到反射纹理),并写入全局 UBO 的反射矩阵
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="scene">所在场景</param>
        /// <returns>是否录制</returns>
        bool    record(CMDPtr cmd,FEScene& scene);
    protected:
        FEContext&  _ctx;
        TexPtr      _color      =   nullptr;    ///< 反射颜色目标(半分辨率)
        GImage      _depthImage =   nullptr;    ///< 反射深度目标
        GImgView    _depthView  =   nullptr;    ///< 反射深度视图
        Camera      _camera     =   nullptr;    ///< 镜像相机
        Viewer      _viewer     =   nullptr;    ///< 反射专用查看器
        uint        _width      =   0;          ///< 反射目标宽
        uint        _height     =   0;          ///< 反射目标高
        real        _planeHeight=   real(0);    ///< 镜面高度(y)
        mat4        _reflectVP  =   mat4(1.0f); ///< 镜像相机 VP
    };
}
