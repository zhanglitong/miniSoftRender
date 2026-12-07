#pragma     once

#include    "FEObject.h"
#include    "FETexture.h"
#include    "FEGImage.h"
#include    "FECamera.hpp"
#include    "FECmdBuffer.h"
#include    "FEViewer.h"
#include    "../FEDefine.h"

namespace   FE
{
    class   FEScene;
    /// <summary>
    /// 平行光级联阴影(CSM):维护 3 层 2D 数组深度图、三级光源矩阵,
    /// 并在主趟前逐级录制一遍深度-only 的投影物趟。
    /// 级联划分采用对数方式(与 FECamera::logarithmicSplit 一致),
    /// 每级光源正交视锥按该级相机视锥的 8 个角点拟合。
    /// </summary>
    class   FE_API  FEShadowMap : public FEObject
    {
    public:
        /// <summary>
        /// 级联数量
        /// </summary>
        static  const   uint    CASCADE_COUNT   =   3;
        /// <summary>
        /// 单层级联分辨率
        /// </summary>
        static  const   uint    CASCADE_SIZE    =   2048;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEShadowMap(FEContext& ctx);
        /// <summary>
        /// 析构
        /// </summary>
        ~FEShadowMap();
        /// <summary>
        /// 设置阴影图尺寸;尺寸变化时重建深度数组纹理
        /// </summary>
        /// <param name="size">单层边长(内部钳制到 CASCADE_SIZE)</param>
        void    resize(uint size);
        /// <summary>
        /// 释放 GPU 资源
        /// </summary>
        void    destroy();
        /// <summary>
        /// 阴影是否可用
        /// </summary>
        /// <returns>深度纹理与 3 层视图均就绪返回 true</returns>
        bool    enabled() const
        {
            return  _texture != nullptr && _layerViews.size() == CASCADE_COUNT;
        }
        /// <summary>
        /// 更新相机级联划分与三级光源矩阵
        /// </summary>
        /// <param name="scene">所在场景</param>
        void    update(FEScene& scene);
        /// <summary>
        /// 录制三级深度-only 阴影趟,并把级联数据写入全局 UBO
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="scene">所在场景</param>
        /// <returns>是否录制</returns>
        bool    record(CMDPtr cmd,FEScene& scene);
        /// <summary>
        /// 阴影深度数组纹理(sampler2DArray 采样)
        /// </summary>
        /// <returns>纹理</returns>
        TexPtr  texture() const
        {
            return  _texture;
        }
    protected:
        /// <summary>
        /// 计算单个级联的光源矩阵
        /// </summary>
        /// <param name="view">主相机视图矩阵</param>
        /// <param name="fov">主相机垂直视野角(弧度)</param>
        /// <param name="aspect">主相机宽高比</param>
        /// <param name="zNear">级联近平面(相机空间距离)</param>
        /// <param name="zFar">级联远平面(相机空间距离)</param>
        /// <param name="lightDir">指向光源的方向(单位向量)</param>
        /// <returns>光源 VP 矩阵</returns>
        mat4    fitCascade(const mat4r& view,real fov,real aspect,
                           real zNear,real zFar,const real3& lightDir) const;
    protected:
        FEContext&  _ctx;
        TexPtr      _texture;
        GImgViews   _layerViews;                ///< 每一层作为深度附件的视图
        mat4        _mats[CASCADE_COUNT];       ///< 三级光源 VP(float)
        float4      _splits;                    ///< x/y/z=各级远平面, w=级联数
        uint        _size   =   0;
        Viewer      _viewer;                    ///< 阴影专用视口(尺寸=级联分辨率)
    };
}
