#pragma     once

#include    "FETexture.h"
#include    "FEGImage.h"
#include    "FEFactoryRender.hpp"
#include    "../FECamera.hpp"
#include    "../node/FENode.hpp"

namespace   FE
{
    class   FEScene;

    /// <summary>
    /// 天空环境烘焙:把程序化天空(大气散射 + 云)渲染进一张带 mip 链的 cubemap,
    /// 交给 PBR 的 IBL 直接采样,替代每个像素重复求值 Preetham 大气 + FBM 云。
    ///
    /// 关键约定:
    ///   1. 使用 skyenv 管线(片元着色器输出"线性 HDR 辐亮度"),不做色调映射与
    ///      sRGB 编码,数值与 PBR 原解析分支(skyDiffuseRadiance/skySpecularRadiance
    ///      × 曝光 × 天空开关)同量级,因此切换后亮度表现一致;
    ///   2. 烘焙相机位于原点、逐面 90° FOV,与 FEReflectionProbe 使用同一套面朝向;
    ///   3. 6 面 × 每级 mip 各自单独渲染(128 起,含完整 mip 链,总计约 13 万像素),
    ///      避免对 cubemap 做 vkCmdBlitImage 生成 mip 的兼容性问题;
    ///   4. 烘焙会改写相机 UBO,调用方(FEScene)负责随后恢复主相机数据。
    /// </summary>
    class   FE_API  FESkyEnvironment :public FEObject
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FESkyEnvironment(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源天空环境</param>
        FESkyEnvironment(const FESkyEnvironment& other)
            :FEObject(other)
            ,_cube(other._cube)
            ,_faceViews(other._faceViews)
            ,_depthImages(other._depthImages)
            ,_depthViews(other._depthViews)
            ,_msaaImages(other._msaaImages)
            ,_msaaViews(other._msaaViews)
            ,_cameras(other._cameras)
            ,_node(other._node)
            ,_material(other._material)
            ,_factory(other._factory)
            ,_size(other._size)
            ,_mips(other._mips)
            ,_sampleCount(other._sampleCount)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FESkyEnvironment();

        /// <summary>
        /// 创建烘焙 cubemap(含 mip 链)、深度目标、6 个面相机与烘焙用渲染工厂
        /// </summary>
        /// <param name="scene">用于创建不加入场景的专用渲染工厂</param>
        /// <param name="size">cubemap 单面边长(mip0)</param>
        bool    setup(FEScene& scene,uint size = 128);
        /// <summary>
        /// 销毁全部烘焙相关资源
        /// </summary>
        void    destroy();

        /// <summary>
        /// 逐 mip、逐面把天空渲染到 cubemap;会改写相机 UBO,
        /// 调用方负责随后恢复主相机数据
        /// </summary>
        /// <param name="scene">所属场景</param>
        /// <param name="cmd">用于录制烘焙命令的命令缓冲</param>
        /// <returns>是否烘焙成功</returns>
        bool    bake(FEScene& scene,CMDPtr cmd);

        /// <summary>
        /// 烘焙资源是否已就绪
        /// </summary>
        /// <returns>是否有效</returns>
        inline  bool    isValid() const
        {
            return  _cube != nullptr && _factory != nullptr && _mips > 0;
        }
        /// <summary>
        /// 获取烘焙目标纹理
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
        /// 获取 mip 级数
        /// </summary>
        /// <returns>mip 级数</returns>
        inline  uint    mips() const
        {
            return  _mips;
        }
    protected:
        TexPtr                  _cube       =   nullptr;    ///< 烘焙目标 cubemap 纹理
        /// [mip][face] 每级 mip 的单面视图(作为 color attachment)
        std::vector<GImgViews>  _faceViews;
        /// 深度目标(每级 mip 一张):WebGPU 要求同一 pass 的所有附件尺寸一致,
        /// 不能像 Vulkan 那样用 mip0 尺寸的深度 + 更小的 renderArea
        std::vector<GImage>     _depthImages;       ///< 各 mip 的深度图像
        std::vector<GImgView>   _depthViews;        ///< 各 mip 的深度视图
        /// 多采样颜色目标(场景开启 MSAA 时创建,每级 mip 一张):
        /// 烘焙管线按场景采样数创建,目标必须同为多采样,渲染结束解析到 _faceViews
        std::vector<GImage>     _msaaImages;
        std::vector<GImgView>   _msaaViews;
        std::vector<Camera>     _cameras;           ///< 6 个面相机
        Node                    _node       =   nullptr;    ///< 天空节点
        Material                _material   =   nullptr;    ///< 天空材质
        RFactory                _factory    =   nullptr;    ///< 烘焙用渲染工厂
        uint                    _size       =   0;          ///< cubemap 单面边长
        uint                    _mips       =   0;          ///< mip 级数
        uint                    _sampleCount=   1;          ///< 采样数
    };

    /// <summary>
    /// 天空环境智能指针别名
    /// </summary>
    using   SkyEnvironment  =   SharedPtr<FESkyEnvironment>;
}
