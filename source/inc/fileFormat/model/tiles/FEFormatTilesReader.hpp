#pragma     once

#include    <memory>

#include    "../../../FEStreamReader.hpp"
#include    "../../../graphic/FEFactoryRender.hpp"
#include    "FEFormatTiles.hpp"

namespace   FE
{
    class   FETilesLod;
    /// <summary>
    /// LOD 调度器句柄(与 FETilesLod.hpp 中的定义一致,此处仅为前置声明配套)
    /// </summary>
    using   TilesLod    =   SharedPtr<FETilesLod>;

    DEFINE_CLASS_UUID(FEFormatTilesReader,"{7D2B4C19-8E63-4A57-B6F0-1A9C3E5D7B24}");

    /// <summary>
    /// 3D Tiles 倾斜摄影读取器。
    /// - 解析 tileset.json 的瓦片层级、包围盒、几何误差与内容 URI；
    /// - 做 ECEF 原点重定位与 ENU→引擎世界、glTF Y-up→Z-up 的坐标适配；
    /// - 根瓦片同步加载，保证加载完成即有粗略模型与有效包围盒；
    /// - 其余瓦片交给 FETilesLod 做视锥/屏幕误差调度与流式加载；
    /// - 瓦片内容复用 FEFormatGLTFReader 解析，材质/贴图管线与普通 glTF 一致。
    /// </summary>
    class   FE_API  FEFormatTilesReader :public FEStreamReader
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatTilesReader)
    public:
        /// <summary>
        /// 构造 3D Tiles 读取器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatTilesReader(FEContext& ctx);
        /// <summary>
        /// 拷贝构造, 共享解析结果与调度器
        /// </summary>
        /// <param name="other">被拷贝的读取器</param>
        FEFormatTilesReader(const FEFormatTilesReader& other);
        /// <summary>
        /// 析构:释放内部实现
        /// </summary>
        virtual ~FEFormatTilesReader();
    public:
        /// <summary>
        /// 当前读取器支持的格式列表
        /// </summary>
        /// <returns>格式项列表</returns>
        virtual Formats     formats() const override;
        /// <summary>
        /// 从文件加载 tileset.json
        /// </summary>
        /// <param name="files">文件列表，取第一个</param>
        /// <returns>场景根节点</returns>
        virtual Objects     readFiles(const Strings& files) override;
        /// <summary>
        /// 从内存加载 tileset.json(内容 URI 按当前工作目录解析)
        /// </summary>
        /// <param name="buffers">内存数据列表，取第一个</param>
        /// <returns>场景根节点</returns>
        virtual Objects     readBuffers(const Buffers& buffers) override;
        /// <summary>
        /// 获取 3D Tiles 格式列表
        /// </summary>
        /// <returns>格式项列表</returns>
        static  Formats     formatList();
    public:
        /// <summary>
        /// 瓦片加载选项(默认值与现有加载逻辑完全一致,
        /// 不设置任何字段时行为与旧版本相同)
        /// </summary>
        struct  LoadOptions
        {
            /// <summary>
            /// 目标纹理格式名(如 "BC7_UNORM" / "BC3_UNORM" / "ASTC_4x4_UNORM");
            /// 空字符串表示不转换,沿用默认 RGBA8 流程
            /// </summary>
            String      _targetFormat       =   "BC3_UNORM";
            /// <summary>
            /// mipmap 策略:-1=未配置(沿用 sampler 默认逻辑);
            /// 1=true 在 CPU 端生成完整 mip 链;0=false 不生成 mipmap
            /// </summary>
            int         _generateMipmaps    =   -1;
            /// <summary>
            /// 是否计算 mesh 指纹并启用本次加载的网格去重缓存;
            /// false 时跳过指纹计算,每个网格独立构建
            /// </summary>
            bool        _meshFingerprint    =   false; 
            /// <summary>
            /// 是否跳过法线解析:倾斜摄影管线只用位置与纹理坐标,
            /// 默认开启以省去解析开销与常驻内存
            /// </summary>
            bool        _skipNormals        =   true;
            /// <summary>
            /// 是否把纹理坐标按 half 存储(与 tiles.xml 的 R16G16_FLOAT 声明对应),
            /// 默认开启;关闭后回退为 R32G32_FLOAT 全精度
            /// </summary>
            bool        _halfUV             =   true;
        };
        /// <summary>
        /// 设置瓦片加载选项(需在 readFiles / readBuffers 之前调用)
        /// </summary>
        /// <param name="options">加载选项</param>
        void                setLoadOptions(const LoadOptions& options);
    public:
        /// <summary>
        /// 获取瓦片专用逐节点渲染工厂(加载完成后有效)
        /// </summary>
        /// <returns>渲染工厂, 可能为空</returns>
        RFactory            tilesFactory() const;
        /// <summary>
        /// 获取 tileset 全部瓦片的世界包围盒(加载完成后有效)
        /// </summary>
        /// <returns>世界包围盒</returns>
        aabb3dr             bounds() const;
        /// <summary>
        /// 获取 LOD 调度器(加载完成后有效)
        /// </summary>
        /// <returns>LOD 调度器</returns>
        TilesLod            lod() const;
    protected:
        /// <summary>
        /// 解析 tileset.json 并构建节点树 / 调度器
        /// </summary>
        /// <param name="text">tileset.json 文本</param>
        /// <param name="baseDir">内容相对路径的基准目录</param>
        /// <param name="name">名称(用于日志与节点命名)</param>
        /// <param name="sourceFile">源文件路径(日志用)</param>
        /// <returns>场景根节点</returns>
        Node    buildTileset(   const String& text
                            ,   const String& baseDir
                            ,   const String& name
                            ,   const String& sourceFile);
    protected:
        /// <summary>
        /// 解析与运行期数据(隐藏 json / LOD 细节, 避免公共头依赖)
        /// </summary>
        struct  Impl;
        /// <summary>
        /// 内部实现(使用标准 shared_ptr, Impl 不是引擎引用计数对象)
        /// </summary>
        std::shared_ptr<Impl>   _impl;
    };
}
