#pragma     once

#include    "FEViewer.h"
#include    "FEGImage.h"
#include    "FECmdBuffer.h"
#include    "../FEMessage.hpp"

namespace   FE
{
    /// <summary>
    /// 阴影渲染器:Viewer 单相机模型的补充。
    /// 主 Viewer 只持有一个相机,而级联阴影需要各级一个正交光源相机,
    /// 因此单独成类:持有各级光源相机、负责逐级拟合、逐级 GPU 裁剪与逐级录制,
    /// 深度纹理与 CSM 全局 UBO 仍由 FEShadowMap 管理
    /// </summary>
    class   FE_API  FEViewerShadow : public FEViewer
    {
    public:
        /// <summary>
        /// 级联数量
        /// </summary>
        static  constexpr   uint    CASCADE_COUNT   =   3;
        /// <summary>
        /// 单层级联分辨率
        /// </summary>
        static  constexpr   uint    CASCADE_SIZE    =   2048;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="usages">查看器层掩码(决定哪些工厂参与阴影,须与阴影趟一致)</param>
        FEViewerShadow(FEContext& ctx,ViewerUsages usages);
        /// <summary>
        /// 析构
        /// </summary>
        virtual ~FEViewerShadow() = default;
    public:
        /// <summary>
        /// 逐级拟合:按主相机视锥的 8 个角点拟合每级光源正交视锥,
        /// 同时配置该级的光源裁剪相机(矩阵与裁剪相机同源计算,不会产生偏差)
        /// </summary>
        /// <param name="main">主相机,为空表示关闭阴影</param>
        /// <param name="lightDir">指向光源的单位向量</param>
        /// <param name="splits">输出:x/y/z=各级远平面,w=级联数(无效时为 0)</param>
        /// <returns>拟合成功返回 true</returns>
        bool    fit(Camera main,const real3& lightDir,float4& splits);
        /// <summary>
        /// 各级光源 VP 矩阵
        /// </summary>
        /// <returns>矩阵数组首地址</returns>
        const   mat4*   matrices() const
        {
            return  _mats;
        }
        /// <summary>
        /// 逐级 GPU 裁剪:用各级光源相机把投影物裁进各自命令缓冲。
        /// 必须在录制本帧阴影之前调用,否则各级会用到上一帧的裁剪结果
        /// </summary>
        void    cull();
        /// <summary>
        /// 录制单级级联:深度-only 趟,并按本级裁剪结果绘制投影物
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="depth">该级级联的深度附件视图</param>
        /// <param name="size">级联分辨率</param>
        /// <param name="pass">趟描述(级联索引由本函数按级设置)</param>
        /// <param name="cascade">级联下标</param>
        void    recordCascade(CMDPtr cmd,const GImgView& depth,uint size,
                              const FERenderPassInfo& pass,uint cascade);
    protected:
        /// <summary>
        /// 覆写:阴影用各级光源相机裁剪,不使用主相机;
        /// 同时只裁剪本趟绘制集合内的工厂
        /// </summary>
        /// <param name="requested">本趟请求的渲染层掩码,0 表示不限</param>
        void    onCull(uint32 requested) override;
        /// <summary>
        /// 计算单级级联的光源矩阵,并输出拟合包围球与光源相机上方向
        /// </summary>
        /// <param name="view">主相机视图矩阵</param>
        /// <param name="fov">主相机垂直视野角(弧度)</param>
        /// <param name="aspect">主相机宽高比</param>
        /// <param name="zNear">级联近平面(相机空间距离)</param>
        /// <param name="zFar">级联远平面(相机空间距离)</param>
        /// <param name="lightDir">指向光源的单位向量</param>
        /// <param name="center">输出:级联包围球中心(纹素对齐前)</param>
        /// <param name="radius">输出:级联包围球半径</param>
        /// <param name="up">输出:光源相机上方向</param>
        /// <returns>光源 VP 矩阵</returns>
        mat4    fitCascade(const mat4r& view,real fov,real aspect,
                           real zNear,real zFar,const real3& lightDir,
                           real3& center,real& radius,real3& up) const;
    protected:
        Camera  _lightCams[CASCADE_COUNT];      ///< 各级光源裁剪相机(正交)
        Camera  _main       =   nullptr;        ///< 主相机(级联划分与 LOD 选级来源)
        mat4    _mats[CASCADE_COUNT];           ///< 各级光源 VP
    };
    /// <summary>
    /// 阴影渲染器智能指针别名
    /// </summary>
    using   ViewerShadow    =   SharedPtr<FEViewerShadow>;
}
