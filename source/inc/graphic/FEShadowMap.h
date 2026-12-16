#pragma     once

#include    "../FEObject.h"
#include    "FETexture.h"
#include    "FEGImage.h"
#include    "../FECamera.hpp"
#include    "FECmdBuffer.h"
#include    "FEViewerShadow.h"
#include    "../FEDefine.h"

namespace   FE
{
    class   FEScene;
    /// <summary>
    /// 平行光级联阴影(CSM):维护 3 层 2D 数组深度图与 CSM 全局数据,
    /// 并在主趟前逐级录制一遍深度-only 的投影物趟。
    /// 级联划分、光源视锥拟合、逐级裁剪与逐级录制由 FEViewerShadow 承担,
    /// 本类只负责深度纹理、级联视图与 UBO
    /// </summary>
    class   FE_API  FEShadowMap : public FEObject
    {
    public:
        /// <summary>
        /// 级联数量(与阴影渲染器保持一致)
        /// </summary>
        static  const   uint    CASCADE_COUNT   =   FEViewerShadow::CASCADE_COUNT;
        /// <summary>
        /// 单层级联分辨率(与阴影渲染器保持一致)
        /// </summary>
        static  const   uint    CASCADE_SIZE    =   FEViewerShadow::CASCADE_SIZE;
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
        FEContext&  _ctx;
        TexPtr      _texture;
        GImgViews   _layerViews;                ///< 每一层作为深度附件的视图
        float4      _splits;                    ///< x/y/z=各级远平面, w=级联数
        uint        _size   =   0;
        /// <summary>
        /// 阴影渲染器:持有各级光源相机,负责级联拟合、逐级裁剪与逐级录制
        /// </summary>
        ViewerShadow    _viewer;
    };
}
