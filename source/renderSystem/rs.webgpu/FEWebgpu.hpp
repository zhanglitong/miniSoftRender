#pragma     once
#include    "wgpu.h"
#include    "FEFormat.hpp"
#include    "FEAspect.hpp"
#include    "FEImageLayout.hpp"
#include    "graphic/FEShaderType.hpp"
#include    "graphic/FEGraphicEnums.h"
#include    "mesh/FEPrimitive.hpp"


namespace   FE
{

    inline  static  auto  system2Native(EPrimitive pri)
    {
        switch(pri)
        {

        case PRI_POINTS          :  return  WGPUPrimitiveTopology_PointList;
        case PRI_LINES           :  return  WGPUPrimitiveTopology_LineList;
        case PRI_LINE_STRIP      :  return  WGPUPrimitiveTopology_LineStrip;
        case PRI_TRIANGLES       :  return  WGPUPrimitiveTopology_TriangleList;
        case PRI_TRIANGLE_STRIP  :  return  WGPUPrimitiveTopology_TriangleStrip;
        case PRI_TRIANGLE_FAN    :  return  WGPUPrimitiveTopology_Undefined;
        }
        return  WGPUPrimitiveTopology_PointList;
    }

    inline  static  auto    system2Native(FEFormat fmt)
    {
        switch(fmt)
        {
        case FMT_R8_UNORM           :   return  WGPUTextureFormat_R8Unorm;
        case FMT_R8G8_UNORM         :   return  WGPUTextureFormat_RG8Unorm;
        case FMT_R8G8B8A8_UNORM     :   return  WGPUTextureFormat_RGBA8Unorm;
        case FMT_R8G8B8A8_SRGB      :   return  WGPUTextureFormat_RGBA8UnormSrgb;
        case FMT_B8G8R8A8_SRGB      :   return  WGPUTextureFormat_BGRA8UnormSrgb;

        case FMT_R8_UINT            :   return  WGPUTextureFormat_R8Uint;
        case FMT_R8G8_UINT          :   return  WGPUTextureFormat_RG8Uint;
        case FMT_R8G8B8A8_UINT      :   return  WGPUTextureFormat_RGBA8Uint;

        case FMT_R8_SINT            :   return  WGPUTextureFormat_R8Sint;
        case FMT_R8G8_SINT          :   return  WGPUTextureFormat_RG8Sint;
        case FMT_R8G8B8A8_SINT      :   return  WGPUTextureFormat_RGBA8Sint;


        case FMT_R8_SSCALED         :   return  WGPUTextureFormat_R8Unorm;
        case FMT_R8G8_SSCALED       :   return  WGPUTextureFormat_RG8Unorm;
        case FMT_R8G8B8A8_SSCALED   :   return  WGPUTextureFormat_RGBA8Unorm;

        case FMT_R8_USCALED         :   return  WGPUTextureFormat_R8Unorm;
        case FMT_R8G8_USCALED       :   return  WGPUTextureFormat_RG8Unorm;
        case FMT_R8G8B8A8_USCALED   :   return  WGPUTextureFormat_RGBA8Unorm;

        case FMT_B8G8R8A8_UNORM     :   return  WGPUTextureFormat_BGRA8Unorm;

        
        case FMT_R32_FLOAT          :   return  WGPUTextureFormat_R32Float;
        case FMT_R32G32_FLOAT       :   return  WGPUTextureFormat_RG32Float;
        case FMT_R32G32B32A32_FLOAT :   return  WGPUTextureFormat_RGBA32Float;

        case FMT_R16_FLOAT          :   return  WGPUTextureFormat_R16Float;
        case FMT_R16G16_FLOAT       :   return  WGPUTextureFormat_RG16Float;
        case FMT_R16G16B16A16_FLOAT :   return  WGPUTextureFormat_RGBA16Float;

        case FMT_R4G4B4A4_UNORM     :   return  WGPUTextureFormat_Undefined;
        case FMT_B4G4R4A4_UNORM     :   return  WGPUTextureFormat_Undefined;
        case FMT_R5G6B5_UNORM       :   return  WGPUTextureFormat_Undefined;
        case FMT_B5G6R5_UNORM       :   return  WGPUTextureFormat_Undefined;
        case FMT_R5G5B5A1_UNORM     :   return  WGPUTextureFormat_Undefined;
        case FMT_B5G5R5A1_UNORM     :   return  WGPUTextureFormat_Undefined;
        case FMT_A1R5G5B5_UNORM     :   return  WGPUTextureFormat_Undefined;


        case FMT_A2B10G10R10_UNORM  :   return  WGPUTextureFormat_RGB10A2Unorm; 
        case FMT_A2B10G10R10_SNORM  :   return  WGPUTextureFormat_Undefined; 
        case FMT_A2B10G10R10_USCALED:   return  WGPUTextureFormat_RGB10A2Unorm; 
        case FMT_A2B10G10R10_SSCALED:   return  WGPUTextureFormat_Undefined; 
        case FMT_A2B10G10R10_UINT   :   return  WGPUTextureFormat_RGB10A2Uint; 
        case FMT_A2B10G10R10_SINT   :   return  WGPUTextureFormat_Undefined; 

        case FMT_R32_UINT           :   return  WGPUTextureFormat_R32Uint;
        case FMT_R32_SINT           :   return  WGPUTextureFormat_R32Sint;
        case FMT_R32G32_UINT        :   return  WGPUTextureFormat_RG32Uint;
        case FMT_R32G32_SINT        :   return  WGPUTextureFormat_RG32Sint;
       
        case FMT_R32G32B32A32_UINT  :   return  WGPUTextureFormat_RGBA32Uint;
        case FMT_R32G32B32A32_SINT  :   return  WGPUTextureFormat_RGBA32Sint;

        case FMT_D32_UNORM          :   return  WGPUTextureFormat_Depth32Float;
        case FMT_D32_S8_UNORM       :   return  WGPUTextureFormat_Depth32FloatStencil8;
        case FMT_D16_UNORM          :   return  WGPUTextureFormat_Depth16Unorm;

        /// WebGPU 没有对应纹理格式(如 RGB 三通道、打包/SNORM 等)-> 走 default 返回 Undefined,
        /// 由 WGGImage::create 回退到设备格式表,仍不支持则报错(不再臆造 RGBA 映射)
        default:
            return  WGPUTextureFormat_Undefined;
        }
    }

    /// 顶点属性格式映射: FEFormat -> WGPUVertexFormat
    /// 与 system2Native(FEFormat)(纹理格式) 分开,因为 WebGPU 的顶点格式与纹理格式枚举不同。
    /// vertexFormat2Native 的哨兵返回值:0 不是合法的 WGPUVertexFormat,
    /// 表示该 FEFormat 在 WebGPU 顶点格式集中没有对应项
    static  const   WGPUVertexFormat   VERTEX_FORMAT_INVALID  =   (WGPUVertexFormat)0;

    inline  static  auto    vertexFormat2Native(FEFormat fmt)
    {
        switch(fmt)
        {
        case FMT_R8_UINT            :   return  WGPUVertexFormat_Uint8;
        case FMT_R8G8_UINT          :   return  WGPUVertexFormat_Uint8x2;
        case FMT_R8G8B8_UINT        :   return  WGPUVertexFormat_Uint8x4;
        case FMT_R8G8B8A8_UINT     :   return  WGPUVertexFormat_Uint8x4;

        case FMT_R8_UNORM           :   return  WGPUVertexFormat_Unorm8;
        case FMT_R8G8_UNORM        :   return  WGPUVertexFormat_Unorm8x2;
        case FMT_R8G8B8_UNORM      :   return  WGPUVertexFormat_Unorm8x4;
        case FMT_R8G8B8A8_UNORM    :   return  WGPUVertexFormat_Unorm8x4;

        case FMT_R8_SNORM           :   return  WGPUVertexFormat_Snorm8;
        case FMT_R8G8_SNORM         :   return  WGPUVertexFormat_Snorm8x2;
        case FMT_R8G8B8A8_SNORM     :   return  WGPUVertexFormat_Snorm8x4;

        /// 16 位属性(骨骼索引/权重、半精度法线等):
        /// WebGPU 顶点格式没有三通道 16 位版本,其余按通道数一一对应
        case FMT_R16_UNORM          :   return  WGPUVertexFormat_Unorm16;
        case FMT_R16G16_UNORM       :   return  WGPUVertexFormat_Unorm16x2;
        case FMT_R16G16B16A16_UNORM :   return  WGPUVertexFormat_Unorm16x4;
        case FMT_R16_SNORM          :   return  WGPUVertexFormat_Snorm16;
        case FMT_R16G16_SNORM       :   return  WGPUVertexFormat_Snorm16x2;
        case FMT_R16G16B16A16_SNORM :   return  WGPUVertexFormat_Snorm16x4;
        case FMT_R16_UINT           :   return  WGPUVertexFormat_Uint16;
        case FMT_R16G16_UINT        :   return  WGPUVertexFormat_Uint16x2;
        case FMT_R16G16B16A16_UINT  :   return  WGPUVertexFormat_Uint16x4;
        case FMT_R16_SINT           :   return  WGPUVertexFormat_Sint16;
        case FMT_R16G16_SINT        :   return  WGPUVertexFormat_Sint16x2;
        case FMT_R16G16B16A16_SINT  :   return  WGPUVertexFormat_Sint16x4;
        case FMT_R16_FLOAT          :   return  WGPUVertexFormat_Float16;
        case FMT_R16G16_FLOAT       :   return  WGPUVertexFormat_Float16x2;
        case FMT_R16G16B16A16_FLOAT :   return  WGPUVertexFormat_Float16x4;

        case FMT_R8_SINT            :   return  WGPUVertexFormat_Sint8;
        case FMT_R8G8_SINT          :   return  WGPUVertexFormat_Sint8x2;
        case FMT_R8G8B8_SINT        :   return  WGPUVertexFormat_Sint8x4;
        case FMT_R8G8B8A8_SINT      :   return  WGPUVertexFormat_Sint8x4;

        case FMT_R32_UINT           :   return  WGPUVertexFormat_Uint32;
        case FMT_R32_SINT           :   return  WGPUVertexFormat_Sint32;
        case FMT_R32G32_UINT        :   return  WGPUVertexFormat_Uint32x2;
        case FMT_R32G32_SINT        :   return  WGPUVertexFormat_Sint32x2;
        case FMT_R32G32B32_UINT     :   return  WGPUVertexFormat_Uint32x3;
        case FMT_R32G32B32_SINT     :   return  WGPUVertexFormat_Sint32x3;
        case FMT_R32G32B32A32_UINT  :   return  WGPUVertexFormat_Uint32x4;
        case FMT_R32G32B32A32_SINT  :   return  WGPUVertexFormat_Sint32x4;

        case FMT_R32_FLOAT          :   return  WGPUVertexFormat_Float32;
        case FMT_R32G32_FLOAT       :   return  WGPUVertexFormat_Float32x2;
        case FMT_R32G32B32_FLOAT    :   return  WGPUVertexFormat_Float32x3;
        case FMT_R32G32B32A32_FLOAT :   return  WGPUVertexFormat_Float32x4;

        default:
            /// WebGPU 顶点格式集固定(无 3 通道 16 位、无 *SCALED 等),
            /// 返回哨兵值:调用方据此跳过整条管线,而不是断言崩溃
            return  VERTEX_FORMAT_INVALID;
        }
    }

    
    /// 采样过滤(FEFilter)-> WGPUFilterMode
    static  auto    system2Native(FEFilter filter)
    {
        switch (filter)
        {
        case FILTER_NEAREST:    return  WGPUFilterMode_Nearest;
        case FILTER_LINEAR:     return  WGPUFilterMode_Linear;
        }
        return  WGPUFilterMode_Linear;
    }
    /// 寻址模式(FEAddressMode)-> WGPUAddressMode
    /// WebGPU 没有 border color 寻址模式,ADDRESS_CLAMP_TO_BORDER 退化为 CLAMP_TO_EDGE
    static  auto    system2Native(FEAddressMode mode)
    {
        switch (mode)
        {
        case ADDRESS_REPEAT:            return  WGPUAddressMode_Repeat;
        case ADDRESS_MIRRORED_REPEAT:   return  WGPUAddressMode_MirrorRepeat;
        case ADDRESS_CLAMP_TO_EDGE:     return  WGPUAddressMode_ClampToEdge;
        case ADDRESS_CLAMP_TO_BORDER:   return  WGPUAddressMode_ClampToEdge;
        }
        return  WGPUAddressMode_Repeat;
    }

    inline  static  auto    system2Native(FEAspect val)
    {
        switch(val)
        {
        case ASPECT_COLOR_BIT               : return  WGPUTextureAspect_All       ;
        case ASPECT_DEPTH_BIT               : return  WGPUTextureAspect_DepthOnly ;
        case ASPECT_STENCIL_BIT             : return  WGPUTextureAspect_StencilOnly;
        default                             : return  WGPUTextureAspect_All       ;
        }
    }

    inline  static  auto  system2Native(FEShaderType val)
    {
        switch(val)
        {
        case ST_VERTEX_BIT                  :   return  WGPUShaderStage_Vertex  ;
        case ST_FRAGMENT_BIT                :   return  WGPUShaderStage_Fragment;
        case ST_COMPUTE_BIT                 :   return  WGPUShaderStage_Compute ;
        default                             :   return  WGPUShaderStage_None   ;
        }
    }


    inline  static  auto  system2Native(GBType fmt)
    {
        switch(fmt)
        {
        case GPUBufferType_Vertex:      return  WGPUBufferUsage_Vertex;
        case GPUBufferType_Index:       return  WGPUBufferUsage_Index;
        case GPUBufferType_Uniform:     return  WGPUBufferUsage_Uniform;
        default:                        return  WGPUBufferUsage_Uniform;
        }
    }


    inline  static  auto  system2Native(PLType fmt)
    {
        switch(fmt)
        {
        case PL_GRAPIC:         return  0;
        case PL_COMPUTE:        return  0;
        case PL_RAY_TRACING:    return  0;
        default:                return  0;
        }
    }
    inline  static  auto  system2Native(FEIndexType fmt)
    {
        switch(fmt)
        {
        case INDEX_UINT16:      return  WGPUIndexFormat_Uint16;
        case INDEX_UINT32:      return  WGPUIndexFormat_Uint32;
        default:                return  WGPUIndexFormat_Uint16;
        }
    }

    inline  static  auto    system2Native(MemoryUsages hFlags)
    {
        (void)hFlags;
        return  WGPUBufferUsage_None;
    }

    inline  static  auto    system2Native(BufferUsages hFlags)
    {
        WGPUBufferUsage flags   =   WGPUBufferUsage_None;
        if(hFlags.hasFlag(BufferUsage::TRANSFER_SRC_BIT))                          flags |=  WGPUBufferUsage_CopySrc;
        if(hFlags.hasFlag(BufferUsage::TRANSFER_DST_BIT))                          flags |=  WGPUBufferUsage_CopyDst;
        if(hFlags.hasFlag(BufferUsage::UNIFORM_BUFFER_BIT))                        flags |=  WGPUBufferUsage_Uniform;
        if(hFlags.hasFlag(BufferUsage::STORAGE_BUFFER_BIT))                        flags |=  WGPUBufferUsage_Storage;
        if(hFlags.hasFlag(BufferUsage::INDEX_BUFFER_BIT))                          flags |=  WGPUBufferUsage_Index;
        if(hFlags.hasFlag(BufferUsage::VERTEX_BUFFER_BIT))                         flags |=  WGPUBufferUsage_Vertex;
        if(hFlags.hasFlag(BufferUsage::INDIRECT_BUFFER_BIT))                       flags |=  WGPUBufferUsage_Indirect;
        if(hFlags.hasFlag(BufferUsage::SHADER_DEVICE_ADDRESS_BIT))                 flags |=  WGPUBufferUsage_QueryResolve;
        if(hFlags.hasFlag(BufferUsage::ACCELERATION_STRUCTURE_STORAGE_BIT))        flags |=  WGPUBufferUsage_Storage;
        if(hFlags.hasFlag(BufferUsage::ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY)) flags |=  WGPUBufferUsage_CopySrc;

        return  flags;
    }
    static  auto    system2Native(DynamicState state)
    {
        (void)state;
        return  0;
    }

    static  auto    system2Native(FEImageLayout layout)
    {
        (void)layout;
        return  0;
    }

}
