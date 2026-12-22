#pragma     once
#include    "FEImage.h"

namespace   FE
{
    /// <summary>
    /// 图像读写辅助(stb_image / stb_image_write 实现,实现在 core/FEImageHelper.cpp;
    /// KTX/KTX2 由 external/ktx 的 libktx 静态库实现)
    /// 加载:普通图片(LDR)解码为 RGBA8,HDR 图片解码为 RGBA float,由 load 自动识别;
    /// 调用方可显式指定目标格式(8bit UNORM / 16bit half / 32bit float)
    /// 保存格式由文件扩展名决定
    /// </summary>
    class   FE_API  FEImageHelper
    {
    public:
        /// <summary>
        /// 保存为 BMP(自实现的 BMP 写出器)
        /// </summary>
        /// <param name="image">源图像(8bit UNORM 格式)</param>
        /// <param name="fileName">输出文件路径</param>
        /// <returns>写入成功返回 true</returns>
        static  bool        saveBmp(FEImage& image,const char* fileName);
        /// <summary>
        /// 从文件加载 KTX/KTX2 纹理(external/ktx libktx 静态库),三条路线:
        /// - BasisU/ETC1S/UASTC 压缩块:经 libktx transcode 到目标格式
        ///   (fmt 为 FMT_NONE/R8G8B8A8 时转 RGBA32;也可指定 BC1_RGB/BC3/BC4/
        ///   BC5/BC7/ETC2_R8G8B8/ETC2_R8G8B8A8/EAC_R11/EAC_R11G11/ASTC_4x4 等
        ///   UNORM 目标,ktx2 专属);
        /// - 容器透传:vkFormat/glInternalformat 可映射的未压缩(8/16bit UNORM)
        ///   与块压缩(BC1~BC7/ETC2/EAC/ASTC 4x4~8x8)格式原样拷贝,
        ///   不做 CPU 块解码;sRGB 容器统一映射到宿主 UNORM 格式;
        /// - 未压缩逐通道:R8/R8G8/R8G8B8/R8G8B8A8 + 16bit UNORM
        /// 显式指定 fmt 时必须与容器格式(或转码目标)一致,否则返回 nullptr
        /// - 支持 mip 链:KTX levels 逐层写入 FEImage._levels;
        ///   cube(6 面完整支持)/array 暂只取第 0 层
        /// 行序:按写入端顺序原样拷贝,保证第 0 行在图像顶部(引擎约定)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="fileName">ktx/ktx2 文件路径</param>
        /// <param name="fmt">目标像素格式,FMT_NONE 表示按容器或压缩块自动选择</param>
        /// <returns>失败或格式不支持返回 nullptr</returns>
        static  ImagePtr    loadKtx(FEContext& ctx,const char* fileName,FEFormat fmt = FMT_NONE);
        /// <summary>
        /// 从文件加载图片(stb_image 支持 png/jpg/bmp/tga/psd/gif/hdr 等)
        /// fmt == FMT_NONE(默认)时按文件类型自动选择:HDR(Radiance RGBE 等)解码为
        /// RGBA float(FMT_R32G32B32A32_FLOAT),其余解码为 RGBA8(FMT_R8G8B8A8_UNORM);
        /// 显式指定 fmt 时按目标格式解码,支持三类逐通道格式(1/2/3/4 通道):
        ///   8bit  UNORM : R8  / R8G8  / R8G8B8  / R8G8B8A8
        ///   16bit half  : R16 / R16G16 / R16G16B16 / R16G16B16A16_FLOAT
        ///   32bit float : R32 / R32G32 / R32G32B32 / R32G32B32A32_FLOAT
        /// 注:stb 无 half 输出接口,半点由 float 经 float16::float2Half 转换写入
        /// 注:3通道格式(RGB8/RGB16F/RGB32F)在 WebGPU 后端不可作为纹理(映射为 Undefined),
        ///     若仅作 CPU 侧用途(如 equirect 转 cube)可安全使用
        /// 行序:第0行在图像顶部(与引擎约定一致),不做上下翻转
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="fileName">图片文件路径</param>
        /// <param name="fmt">目标像素格式,FMT_NONE 表示按文件类型自动选择</param>
        /// <returns>失败或目标格式不支持返回 nullptr</returns>
        static  ImagePtr    load(FEContext& ctx,const char* fileName,FEFormat fmt = FMT_NONE);
        /// <summary>
        /// 从文件以浮点解码(stb_image 浮点路径,线性空间)
        /// fmt == FMT_NONE(默认)时用 RGBA float(FMT_R32G32B32A32_FLOAT);
        /// 也可显式指定浮点系格式(1/2/3/4 通道):
        ///   16bit half  : R16 / R16G16 / R16G16B16 / R16G16B16A16_FLOAT
        ///   32bit float : R32 / R32G32 / R32G32B32 / R32G32B32A32_FLOAT
        /// 指定非浮点系格式(如 UNORM / 整型)返回 nullptr
        /// 行序:第0行在图像顶部(与引擎约定一致),不做上下翻转
        /// 常见用途:equirect(经纬度)环境图,可再经 FETextureHelper 转成 cubemap
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="fileName">图片文件路径</param>
        /// <param name="fmt">目标浮点格式,FMT_NONE 表示 RGBA32 float</param>
        /// <returns>失败返回 nullptr</returns>
        static  ImagePtr    loadHdr(FEContext& ctx,const char* fileName,FEFormat fmt = FMT_NONE);
        /// <summary>
        /// 从内存中的(压缩)图片字节解码(接口与 load 一致,用于纹理来源对象
        /// FEFileBuffer 的重新解码,避免为每张贴图长期保留展开后的像素)
        /// fmt == FMT_NONE(默认)按内容自动选择:HDR 解码为 RGBA float,其余为 RGBA8
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="data">压缩图片字节首地址</param>
        /// <param name="size">字节数</param>
        /// <param name="fmt">目标像素格式,FMT_NONE 表示按内容自动选择</param>
        /// <returns>失败或目标格式不支持返回 nullptr</returns>
        static  ImagePtr    loadFromMemory(FEContext& ctx,const void* data,size_t size,FEFormat fmt = FMT_NONE);
        /// <summary>
        /// 在已创建的图像上生成 mip 链(2x2 盒式滤波,边缘钳制,逐 layer 独立):
        /// 要求图像的 _levels 已按目标级数分配、level0 已填好,
        /// 逐级对上一级下采样填充 level 1.._levels-1
        /// (某维已到 1 时按边缘像素重复,保证每级 4 次采样)
        /// 支持 8bit UNORM(R8/R8G8/R8G8B8/R8G8B8A8)、16bit half 与 32bit float
        /// 全通道族,按 float 累加求均值后再按宿量化语义写回;其它格式返回 false
        /// 非 2 次幂尺寸按 >>1 递减,最后半行/半列像素被丢弃(与 GPU 上传约定一致)
        /// </summary>
        /// <param name="image">目标图像(需已带完整 mip 链且 level0 有数据)</param>
        /// <returns>true 表示生成成功;格式不支持或参数非法返回 false</returns>
        static  bool        generateMipmapsInPlace(FEImage& image);
        /// <summary>
        /// 由源图像生成带 mip 链的新图像(算法与 generateMipmapsInPlace 一致):
        /// 拷贝源的第 0 级(源已有 mip 时忽略,按其 level0 重新生成),再生成后续级别。
        /// 常用于把解码出的单级图像补齐 mip 链后再上传 GPU
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="src">源图像(只使用其第 0 级)</param>
        /// <param name="mipLevels">级数(含 level0):小于等于 0 按尺寸生成完整链;
        /// 1 表示不生成(仅拷贝 level0);N 超过实际可生成级数时自动截断</param>
        /// <returns>失败(格式不支持 / 尺寸非法 / 内存申请失败)返回 nullptr</returns>
        static  ImagePtr    generateMipmaps(FEContext& ctx,const FEImage& src,int mipLevels = -1);
        /// <summary>
        /// 保存图片,格式由扩展名决定:png / jpg(jpeg) / bmp / tga / ktx / ktx2
        /// 8bit 格式(R8 / R8G8 / R8G8B8 / R8G8B8A8):
        ///   png/jpg/bmp/tga → stb_image_write,ktx → KTX1(GL 未压缩容器),
        ///   ktx2 → KTX2(UNORM 容器,quality>0 时可经
        ///   ktxTexture2_CompressBasis 转 ETC1S 压缩)
        /// 16bit UNORM(R16/R16G16/R16G16B16/R16G16B16A16):仅 ktx2
        /// 块压缩格式(BC1~BC7/ETC2/EAC/ASTC):仅 ktx2,块数据原样透传直写,
        ///   不做 CPU 压缩编码,quality>0 也不再触发 Basis 压缩
        /// 浮点/32位/其它整型格式返回 false;图像多 level 完整写入 mip 链;
        /// layers/cube/array 暂只写 layer0 face0(2D 单 layer 完整支持)
        /// 图像行按 _align 对齐时,会自动重排为紧凑行写入
        /// </summary>
        /// <param name="image">源图像</param>
        /// <param name="fileName">输出文件路径,格式由扩展名决定</param>
        /// <param name="quality">jpg(jpeg)质量 / ktx2 ETC1S 压缩质量(0~255,128=中等);其它格式忽略</param>
        /// <returns>写入成功返回 true</returns>
        static  bool        save(const FEImage& image,const char* fileName,int quality = 90);
        /// <summary>
        /// 转码(压缩块 → 未压缩):CPU 逐块解码,支持全部 30 种块压缩格式
        /// (BC1~BC7+BC6H 经 bcdec;ETC2/EAC/ASTC 4x4/6x6/8x8 经自研解码器)
        /// fmt == FMT_NONE(默认)按源格式选择:BC4/BC5/EAC → R8/RG8(SNORM 对应
        /// R8_SNORM/RG8_SNORM);BC6H → RGBA32 float;其余(含 sRGB 变体)→
        /// RGBA8 UNORM(sRGB 不做伽马变换,数值直出)
        /// 显式 fmt 支持:8bit UNORM(R8/RG8/RGB8/RGBA8)、R8/RG8 SNORM、
        /// 16bit half / 32bit float 全通道族;BC4/BC5 → 同量化语义的 R8/RG8 为
        /// 无损字节直出,其余路线经 float 重打包
        /// mip 链与 layers 逐层转换;非法块按规范输出 error color
        /// 源不是块压缩格式或目标格式不支持返回 nullptr
        /// </summary>
        /// <param name="src">源图像(块压缩格式)</param>
        /// <param name="fmt">目标像素格式,FMT_NONE 表示按源格式自动选择</param>
        /// <returns>转码后的新图像,失败返回 nullptr</returns>
        static  ImagePtr    transcode(FEImage& src,FEFormat fmt = FMT_NONE);
        /// <summary>
        /// 压缩编码(未压缩 → 块压缩):CPU 编码,支持 24 种目标格式
        /// 直编(FEBc1~FEBc5 自研编码器:每格式独立模块,标量/SSE2/AVX2 三实现,
        ///   运行时自动调度):
        /// BC1_RGB/BC1_RGBA/BC2/BC3(含 sRGB 变体)与 BC4/BC5(仅 UNORM);
        /// ASTC 直编(libktx astcenc):ASTC 4x4/6x6/8x8(含 sRGB 变体),
        ///   整层补齐为块对齐 RGBA8 后一次编码
        /// Basis 间接路线(libktx:先 ETC1S/UASTC 编码再转码为目标块):
        ///   BC7(UASTC)、ETC2_RGB / ETC2_RGBA(ETC1S,含 sRGB 变体)、
        ///   EAC_R11(要求源为 R8)、EAC_R11G11(要求源为 RG8)
        /// BC/Basis 路线的 sRGB 变体块字节与 UNORM 相同,直接复用编码结果;
        /// ASTC 的 sRGB 变体由 astcenc 按 LDR_SRGB 配置单独编码,块字节与 UNORM 不同
        /// 不支持:BC6H、全部 *_SNORM
        /// 源限 8bit UNORM(R8/RG8/RGB8/RGBA8);缺失通道按 i==3 补 255、
        /// 其余补 0 规整;有损压缩,结果不保证逐位可逆
        /// quality:1~255,>=160 启用高质量模式(BC2 颜色端点双轮细化 / Basis 高质量转码);
        ///   ASTC 分档:<64 FAST、<160 MEDIUM、<220 THOROUGH、>=220 EXHAUSTIVE
        /// mip 链与 layers 逐层编码;失败返回 nullptr
        /// </summary>
        /// <param name="src">源图像(8bit UNORM)</param>
        /// <param name="dstFmt">目标块压缩格式</param>
        /// <param name="quality">编码质量 1~255,>=160 启用高质量模式</param>
        /// <returns>编码后的新图像,失败返回 nullptr</returns>
        static  ImagePtr    compress(FEImage& src,FEFormat dstFmt,int quality = 128);
        /// <summary>
        /// 由高度/凹凸图生成切线空间法线图(CPU):
        /// 输入按灰度(多通道取亮度 y=0.299R+0.587G+0.114B)作为高度场,
        /// 中心差分求高度梯度, 输出 RGBA8 法线图 n=normalize(-dh/du,-dh/dv,1)*0.5+0.5,
        /// 绿色通道方向与引擎现有法线贴图一致(不做上下翻转);
        /// 采样按图像尺寸环绕, 高度图无缝平铺时法线图也无缝
        /// 仅支持 8bit UNORM 输入(R8/R8G8/R8G8B8/R8G8B8A8,含 sRGB 按数值直读)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="height">输入高度/凹凸图</param>
        /// <param name="strength">凹凸强度, 越大法线越陡</param>
        /// <param name="invert">反转高度(凸变凹)</param>
        /// <returns>成功返回 RGBA8 法线图, 格式不支持或创建失败返回 nullptr</returns>
        static  ImagePtr    bumpToNormal(FEContext& ctx,const FEImage& height,float strength = 1.0f,bool invert = false);
        /// <summary>
        /// 由普通颜色图估算法线图(CPU, 近似浮雕):
        /// 亮度(多通道 0.299R+0.587G+0.114B) → 可分离盒式模糊 → 梯度 → 切线空间法线。
        /// 颜色图本身的光照明暗会被当作高度, 模糊用于压制高频细节; 结果只是近似,
        /// 亮度差异明显的图(砖墙/布料/木纹)效果较好。
        /// 输出 RGBA8, 方向约定与 bumpToNormal 一致, 采样环绕。
        /// 仅支持 8bit UNORM 输入(R8/R8G8/R8G8B8/R8G8B8A8,含 sRGB 按数值直读)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="color">输入颜色图</param>
        /// <param name="strength">凹凸强度, 越大法线越陡</param>
        /// <param name="blurRadius">亮度预模糊半径(像素, 0 表示不模糊), 越大越平缓</param>
        /// <param name="invert">反转高度(凸变凹)</param>
        /// <returns>成功返回 RGBA8 法线图, 格式不支持或创建失败返回 nullptr</returns>
        static  ImagePtr    colorToNormal(FEContext& ctx,const FEImage& color,float strength = 1.0f,float blurRadius = 1.0f,bool invert = false);
    protected:
        /// <summary>
        /// 按格式创建单层单mip图像
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="width">宽度(像素)</param>
        /// <param name="height">高度(像素)</param>
        /// <param name="fmt">像素格式</param>
        /// <returns>创建出的图像,失败返回 nullptr</returns>
        static  ImagePtr    createImage(FEContext& ctx,uint32 width,uint32 height,FEFormat fmt);
        /// <summary>
        /// 把 stb 解码出的紧凑像素(逐行无 padding)写入新建图像(行按 _align 对齐)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="pixels">float 系为 float*,8bit 为 uint8*</param>
        /// <param name="width">宽度(像素)</param>
        /// <param name="height">高度(像素)</param>
        /// <param name="channel">通道数(1~4)</param>
        /// <param name="fmt">目标像素格式</param>
        /// <returns>创建出的图像,失败返回 nullptr</returns>
        static  ImagePtr    createFromDecoded(FEContext& ctx,const void* pixels,int width,int height,int channel,FEFormat fmt);
        /// <summary>
        /// 取文件扩展名(小写,不含'.')
        /// </summary>
        /// <param name="fileName">文件路径</param>
        /// <returns>小写扩展名;无扩展名时返回空串</returns>
        static  String      extensionOf(const char* fileName);
    };
}
