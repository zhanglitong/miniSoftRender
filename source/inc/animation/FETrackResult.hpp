#pragma     once
#include    "../FEMath.hpp"
#include    "../FEObject.h"

#include    "FEValueArrayObjects.hpp"


namespace   FE
{
    /// <summary>
    /// 轨道值数组的统一 variant 类型
    /// 类型顺序与序列化索引绑定,不能随意更改
    /// </summary>
    using   ValueObject     =   std::variant<std::monostate,
                                            RealsObject,Real2sObject,Real3sObject,Real4sObject,QuatrsObject,
                                            FloatsObject,Float2sObject,Float3sObject,Float4sObject,QuatfsObject,
                                            BoolsObject,RgbaObject,AlphaObject,
                                            IntsObject,Int2sObject,Int3sObject,Int4sObject,
                                            UintsObject,Uint2sObject,Uint3sObject,Uint4sObject>;
    class   FEKeyFrameTrack;
    /// <summary>
    /// 单个轨道的单帧采样结果
    /// </summary>
    class   FETrackResult
    {
    public:
        /// <summary>
        /// 产生该结果的轨道
        /// </summary>
        FEKeyFrameTrack*    _track  =   nullptr;
        /// <summary>
        /// 采样得到的值
        /// </summary>
        KFValue             _value  =   {};
        /// <summary>
        /// 属性索引
        /// </summary>
        int                 _prop   =   {-1};
        /// <summary>
        /// 本次采样是否有效
        /// </summary>
        bool                _valid  =   false;
    };

    /// <summary>
    /// 轨道采样结果列表
    /// </summary>
    using   TrackResults    =   std::vector<FETrackResult>;
}
