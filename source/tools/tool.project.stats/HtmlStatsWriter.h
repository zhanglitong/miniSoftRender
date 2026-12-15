#pragma     once

#include    <vector>

#include    "ProjectStats.h"

namespace   STATS
{
    /// <summary>
    /// 生成单文件 HTML 统计报告
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <param name="outputFile">输出 HTML 全路径</param>
    /// <returns>true 表示写入成功</returns>
    bool    writeHtmlReport(const ProjectStatsResult& result,const Text& outputFile);

    /// <summary>
    /// 生成文件夹汇总 HTML 统计报告,支持逐文件展开详情
    /// </summary>
    /// <param name="results">文件夹内所有文件的统计结果</param>
    /// <param name="folderPath">被统计的文件夹路径</param>
    /// <param name="outputFile">输出 HTML 全路径</param>
    /// <returns>true 表示写入成功</returns>
    bool    writeFolderReport(const std::vector<ProjectStatsResult>& results,
                              const Text& folderPath,const Text& outputFile);
}
