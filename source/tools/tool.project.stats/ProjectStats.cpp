#include    "ProjectStats.h"

#include    <chrono>
#include    <cstdio>
#include    <cstring>
#include    <ctime>
#include    <filesystem>

#include    "../../../inc/FEEncoding.hpp"
#include    "../../../inc/FEPropertyIndex.hpp"
#include    "../../../inc/graphic/FEGraphicEnums.h"

namespace
{
    /// <summary>
    /// 估算用的标准顶点字节数(缺少布局信息时退化为 V3N3U2)
    /// </summary>
    constexpr   uint64_t    kVertexStrideBytes      =   32;
    /// <summary>
    /// 单个三角面的索引个数
    /// </summary>
    constexpr   uint64_t    kIndicesPerFace         =   3;
    /// <summary>
    /// 16 位索引的字节数
    /// </summary>
    constexpr   uint64_t    kIndexBytesUshort       =   2;
    /// <summary>
    /// 32 位索引的字节数
    /// </summary>
    constexpr   uint64_t    kIndexBytesUint         =   4;
    /// <summary>
    /// CPU 侧单个三角面的字节数(uint3 顶点索引)
    /// </summary>
    constexpr   uint64_t    kFaceDataBytes          =   12;
    /// <summary>
    /// 单个实例的字节数
    /// </summary>
    constexpr   uint64_t    kNodeInstanceBytes      =   76;
    /// <summary>
    /// 单个节点标志的字节数
    /// </summary>
    constexpr   uint64_t    kNodeFlagBytes          =   4;
    /// <summary>
    /// 单个节点的间接绘制命令字节数
    /// </summary>
    constexpr   uint64_t    kDrawElementBytes       =   20;
    /// <summary>
    /// 间接绘制命令缓冲的份数
    /// </summary>
    constexpr   uint64_t    kDrawElementCopies      =   3;
    /// <summary>
    /// 估算用的单个节点结构开销字节数
    /// </summary>
    constexpr   uint64_t    kNodeObjectBytes        =   256;
    /// <summary>
    /// 估算用的单个几何体对象结构开销字节数
    /// </summary>
    constexpr   uint64_t    kGeometryObjectBytes    =   512;
    /// <summary>
    /// 估算用的单个材质对象开销字节数
    /// </summary>
    constexpr   uint64_t    kMaterialObjectBytes    =   2048;

    /// <summary>
    /// 按格式名称估算每像素字节数,压缩格式按块大小折算
    /// </summary>
    /// <param name="formatName">像素格式名称</param>
    /// <returns>每像素字节数,未知格式按 4 字节计</returns>
    double  bytesPerPixel(const std::string& formatName)
    {
        auto    has =   [&formatName](const char* text)
        {
            return  formatName.find(text) != std::string::npos;
        };
        if (has("BC1") || has("BC4"))
            return  0.5;
        if (has("BC2") || has("BC3") || has("BC5") || has("BC6H") || has("BC7"))
            return  1.0;
        if (has("R32G32B32A32"))
            return  16.0;
        if (has("R32G32B32"))
            return  12.0;
        if (has("R16G16B16A16"))
            return  8.0;
        if (has("R32G32"))
            return  8.0;
        if (has("R16G16B16"))
            return  6.0;
        if (has("R8G8B8A8") || has("B8G8R8A8") || has("A8R8G8B8"))
            return  4.0;
        if (has("R16G16") || has("R8G8"))
            return  2.0;
        if (has("R16") || has("R8"))
            return  1.0;
        return  4.0;
    }

    /// <summary>
    /// 计算一张纹理在显存中的字节数,累加全部 mip 层级与立方体面
    /// </summary>
    /// <param name="texture">纹理记录</param>
    /// <returns>字节数,尺寸未知时返回 0</returns>
    uint64_t    textureMemoryBytes(const STATS::TextureRecord& texture)
    {
        if (texture._width == 0 || texture._height == 0)
            return  0;
        const   double  perPixel    =   bytesPerPixel(texture._format);
        uint32_t        mipmaps     =   texture._mipmaps > 0 ? texture._mipmaps : 1;
        if (mipmaps > 32)
            mipmaps =   32;
        const   uint32_t    faces   =   (texture._type == "CUBE") ? 6 : 1;
        double              total   =   0.0;
        for (uint32_t level = 0; level < mipmaps; ++level)
        {
            uint32_t    width   =   texture._width  >> level;
            uint32_t    height  =   texture._height >> level;
            if (width == 0)
                width   =   1;
            if (height == 0)
                height  =   1;
            total   +=  double(width) * double(height) * perPixel;
        }
        total   *=  double(faces);
        return  uint64_t(total);
    }
}

namespace   STATS
{
    std::string formatBytes(uint64_t size)
    {
        const   char*   units[] =   { "B", "KB", "MB", "GB", "TB" };
        double          value   =   double(size);
        int             unit    =   0;
        while (value >= 1024.0 && unit < 4)
        {
            value   /=  1024.0;
            ++ unit;
        }
        char    szBuf[64]   =   {0};
        if (unit == 0)
            sprintf(szBuf, "%.0f %s", value, units[unit]);
        else
            sprintf(szBuf, "%.2f %s", value, units[unit]);
        return  szBuf;
    }

    std::string formatNumber(uint64_t value)
    {
        char    szBuf[32]   =   {0};
        sprintf(szBuf, "%llu", (unsigned long long)value);
        std::string     text    =   szBuf;
        std::string     result;
        int             count   =   0;
        for (int i = (int)text.size() - 1; i >= 0; --i)
        {
            result.insert(result.begin(), text[i]);
            if (++ count % 3 == 0 && i > 0)
                result.insert(result.begin(), ',');
        }
        return  result;
    }

    std::string formatSeconds(double seconds)
    {
        char    szBuf[64]   =   {0};
        sprintf(szBuf, "%.3f s", seconds);
        return  szBuf;
    }

    std::string fileModifiedText(const std::string& path)
    {
        std::error_code ec;
        auto    fileTime    =   std::filesystem::last_write_time(std::filesystem::path(path), ec);
        if (ec)
            return  "";
        auto    systemTime  =   std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                                    fileTime - std::filesystem::file_time_type::clock::now()
                                    + std::chrono::system_clock::now());
        std::time_t     seconds =   std::chrono::system_clock::to_time_t(systemTime);
        std::tm         tmLocal =   {};
#ifdef  _WIN32
        localtime_s(&tmLocal, &seconds);
#else
        localtime_r(&seconds, &tmLocal);
#endif
        char    szBuf[64]   =   {0};
        std::strftime(szBuf, sizeof(szBuf), "%Y-%m-%d %H:%M:%S", &tmLocal);
        return  szBuf;
    }

    std::string displayPath(const std::string& path)
    {
        if (path.empty())
            return  path;
        const   auto    utf8    =   FE::FEEncoding::ansiToUtf8(path.data(), path.size());
        if (utf8.empty())
            return  path;
        return  utf8;
    }

    std::string inputSlotName(uint32_t slot)
    {
        switch (slot)
        {
        case FE::IS_VERTEX_POS:         return  "POS";
        case FE::IS_VERTEX_NOR:         return  "NOR";
        case FE::IS_VERTEX_COLOR0:      return  "COLOR0";
        case FE::IS_VERTEX_COLOR1:      return  "COLOR1";
        case FE::IS_VERTEX_LOD:         return  "LOD";
        case FE::IS_VERTEX_TEXCOORD0:   return  "UV0";
        case FE::IS_VERTEX_TEXCOORD1:   return  "UV1";
        case FE::IS_VERTEX_TEXCOORD2:   return  "UV2";
        case FE::IS_VERTEX_TEXCOORD3:   return  "UV3";
        case FE::IS_VERTEX_TANGENT:     return  "TANGENT";
        case FE::IS_VERTEX_BONE_INDEX:  return  "BONE_INDEX";
        case FE::IS_VERTEX_BONE_WEIGHT: return  "BONE_WEIGHT";
        case FE::IS_VERTEX_TARGET0:     return  "TARGET0";
        case FE::IS_VERTEX_TARGET1:     return  "TARGET1";
        case FE::IS_VERTEX_TARGET2:     return  "TARGET2";
        case FE::IS_VERTEX_TARGET3:     return  "TARGET3";
        default:                        break;
        }
        char    szBuf[32]   =   {0};
        sprintf(szBuf, "SLOT_%u", slot);
        return  szBuf;
    }

    std::string propertyName(int prop)
    {
        switch (prop)
        {
        case FE::PROP_TRANSFORM_X:       return  "Position.X";
        case FE::PROP_TRANSFORM_Y:       return  "Position.Y";
        case FE::PROP_TRANSFORM_Z:       return  "Position.Z";
        case FE::PROP_TRANSFORM_XYZ:     return  "Position.XYZ";
        case FE::PROP_SCALE_X:           return  "Scale.X";
        case FE::PROP_SCALE_Y:           return  "Scale.Y";
        case FE::PROP_SCALE_Z:           return  "Scale.Z";
        case FE::PROP_SCALE_XYZ:         return  "Scale.XYZ";
        case FE::PROP_ROTATE_X:          return  "Rotation.X";
        case FE::PROP_ROTATE_Y:          return  "Rotation.Y";
        case FE::PROP_ROTATE_Z:          return  "Rotation.Z";
        case FE::PROP_ROTATE_XYZ:        return  "Rotation.XYZ";
        case FE::PROP_QUAT:              return  "Rotation(Quat)";
        case FE::PROP_COLOR_RGB:         return  "Color.RGB";
        case FE::PROP_COLOR_ALPHA:       return  "Color.Alpha";
        case FE::PROP_VISIBLE:           return  "Visible";
        case FE::PROP_MAT_DIFFUSE:       return  "Material.Diffuse";
        case FE::PROP_G_TRANSFORM_XYZ:   return  "Global.Position";
        case FE::PROP_ROTATION_CENTER:   return  "RotationCenter";
        default:                         break;
        }
        char    szBuf[32]   =   {0};
        sprintf(szBuf, "属性_%d", prop);
        return  szBuf;
    }

    std::string valueTypeName(uint32_t index)
    {
        /// 顺序与 FE::ValueObject variant 完全一致,不能调整
        static  const   char*   sNames[]    =
        {
            "空",
            "real",     "real2",    "real3",    "real4",    "quatr",
            "float",    "float2",   "float3",   "float4",   "quatf",
            "uint8",    "uint8x4",  "alpha",
            "int",      "int2",     "int3",     "int4",
            "uint",     "uint2",    "uint3",    "uint4",
        };
        const   size_t  count   =   sizeof(sNames) / sizeof(sNames[0]);
        if (index < count)
            return  sNames[index];
        return  "未知";
    }

    void    computeRuntimeEstimate(ProjectStatsResult& result)
    {
        RuntimeEstimate&    estimate    =   result._runtime;
        estimate    =   RuntimeEstimate();

        estimate._uniqueVertices    =   result._vertexCount;
        estimate._uniqueFaces       =   result._faceCount;
        estimate._nodesWithGeometry =   result._meshRefCount;

        /// 顶点步长按网格顶点数加权平均,缺少布局信息时退化为 32 字节
        if (estimate._uniqueVertices > 0 && result._vertexStrideSum > 0)
            estimate._vertexStride  =   uint32_t(result._vertexStrideSum / estimate._uniqueVertices + 0.5);
        if (estimate._vertexStride == 0)
            estimate._vertexStride  =   uint32_t(kVertexStrideBytes);

        /// 索引位宽优先取文件中真实索引数据的字节宽度
        if (result._indexBytesActual > 0 && estimate._uniqueFaces > 0)
        {
            const   uint64_t    indices =   estimate._uniqueFaces * kIndicesPerFace;
            estimate._indexElementSize  =   (result._indexBytesActual / indices >= 4)
                                        ?   uint32_t(kIndexBytesUint)
                                        :   uint32_t(kIndexBytesUshort);
        }
        estimate._vertexBytes   =   estimate._uniqueVertices * estimate._vertexStride;
        estimate._indexBytes    =   result._indexBytesActual > 0
                                ?   result._indexBytesActual
                                :   estimate._uniqueFaces * kIndicesPerFace * estimate._indexElementSize;
        estimate._instanceBytes =   estimate._nodesWithGeometry
                                *   (  kNodeInstanceBytes
                                    +  kNodeFlagBytes
                                    +  kDrawElementBytes * kDrawElementCopies);
        for (auto& texture : result._textures)
            estimate._textureBytes  +=  textureMemoryBytes(texture);
        estimate._faceDataBytes =   estimate._uniqueFaces * kFaceDataBytes;
        estimate._objectBytes   =   result._nodeCount        * kNodeObjectBytes
                                +   result.geometryCount()    * kGeometryObjectBytes
                                +   result._materialCount     * kMaterialObjectBytes;
        estimate._animationBytes=   result._animation._bytes;
        estimate._videoMemoryBytes  =   estimate._vertexBytes + estimate._indexBytes
                                    +   estimate._instanceBytes + estimate._textureBytes;
        estimate._memoryBytes       =   estimate._vertexBytes + estimate._faceDataBytes
                                    +   estimate._textureBytes + estimate._objectBytes
                                    +   estimate._animationBytes;

        char    szBuf[512]  =   {0};
        sprintf(szBuf, "按引擎渲染工厂的分配方式推算：顶点 %u 字节/个、索引 %u 位、实例 %llu 字节/节点、"
                       "标志 %llu 字节/节点、间接命令 %llu 字节 × %llu 份/节点、面数据 %llu 字节/面"
                      , estimate._vertexStride
                      , estimate._indexElementSize * 8
                      , (unsigned long long)kNodeInstanceBytes
                      , (unsigned long long)kNodeFlagBytes
                      , (unsigned long long)kDrawElementBytes
                      , (unsigned long long)kDrawElementCopies
                      , (unsigned long long)kFaceDataBytes);
        estimate._note  =   szBuf;
        if (estimate._uniqueVertices == 0 && estimate._uniqueFaces == 0)
            estimate._note += "；文件没有可统计的几何数据,几何体缓冲未计入";
    }
}
