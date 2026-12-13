#pragma     once

#include    "ProjectStats.h"

namespace   FE
{
    class   FEContext;
}

namespace   STATS
{
    /// <summary>
    /// 解析单个 fepj 工程文件并统计节点、网格、几何体、材质、纹理与动画数据
    /// </summary>
    /// <param name="ctx">已初始化(建议无头初始化)的引擎上下文</param>
    /// <param name="fileName">fepj 文件全路径,本机编码</param>
    /// <param name="result">输出统计结果</param>
    /// <returns>true 表示解析成功</returns>
    bool    parseFepj(FE::FEContext& ctx,const Text& fileName,ProjectStatsResult& result);
}
