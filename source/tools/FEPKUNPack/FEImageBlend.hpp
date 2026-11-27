#pragma     once
#include	<vector>

namespace   FE
{
    using   Bytes   =   std::vector<char>;

    /// <summary>
    /// 影像图片与标签图片合成工具
    /// </summary>
    class   FEImageBlend
    {
    public:
        /// 合成结果
        enum    BlendState
        {
            /// 解码失败或尺寸不一致
            BlendFailed     =   0,
            /// 已混合并编码为 jpg
            BlendSuccess    =   1,
            /// 标签区域全透明，无需混合，调用方应直接使用原始影像
            BlendNoVisible  =   2,
        };
        /// <summary>
        /// 把标签图片按 Alpha 半透明混合到影像图片上，并编码为 jpg 数据
        /// </summary>
        /// <param name="imageData">影像图片编码数据(jpg)</param>
        /// <param name="labelData">标签图片编码数据(png，支持 RGBA/调色板)</param>
        /// <param name="quality">输出 jpg 质量，取值范围 1-100</param>
        /// <param name="jpgData">输出的 jpg 编码数据</param>
        /// <returns>@BlendState 合成结果</returns>
        static  int     blendToJpg( const Bytes& imageData
                                  , const Bytes& labelData
                                  , int          quality
                                  , Bytes&       jpgData);
        /// <summary>
        /// 取父级标签瓦片的指定象限(最近邻放大到影像尺寸)后按 Alpha 混合到影像上，并编码为 jpg 数据
        /// </summary>
        /// <param name="imageData">影像图片编码数据(jpg)</param>
        /// <param name="parentLabelData">上一级父瓦片标签图片编码数据(png)</param>
        /// <param name="quadX">象限列号(0 左半，1 右半)</param>
        /// <param name="quadY">象限行号(0 上半，1 下半)</param>
        /// <param name="quality">输出 jpg 质量，取值范围 1-100</param>
        /// <param name="jpgData">输出的 jpg 编码数据</param>
        /// <returns>@BlendState 合成结果</returns>
        static  int     blendToJpgFromParent( const Bytes& imageData
                                            , const Bytes& parentLabelData
                                            , int          quadX
                                            , int          quadY
                                            , int          quality
                                            , Bytes&       jpgData);
    };
}
