#pragma     once
#include    "../FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 非索引间接绘制命令
    /// </summary>
    struct  FECmdArray
    {
        uint    count;          ///< 顶点数量
        uint    primCount;      ///< 实例数量
        uint    first;          ///< 起始顶点
        uint    baseInstance;   ///< 起始实例
    };

    /// <summary>
    /// 非索引间接绘制命令列表
    /// </summary>
    using   CmdArrays   =   std::vector<FECmdArray>;
    /// <summary>
    /// 带索引间接绘制命令
    /// </summary>
    struct  FECmdIndex
    {
        uint    count;          ///< 索引数量
        uint    primCount;      ///< 实例数量
        uint    firstIndex;     ///< 起始索引
        int     baseVertex;     ///< 顶点偏移
        uint    baseInstance;   ///< 起始实例
    };
    /// <summary>
    /// 带索引间接绘制命令列表
    /// </summary>
    using   CmdIndexs   =   std::vector<FECmdIndex>;
}
