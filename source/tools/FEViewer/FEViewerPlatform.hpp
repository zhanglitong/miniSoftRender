#pragma     once

#include    "FEDefine.h"

namespace   FE
{
    /// <summary>
    /// FEViewer 平台服务:宽字符命令行与 .fepj 文件关联,
    /// 平台差异全部封装在 .cpp,主流程不再包含 windows.h
    /// </summary>
    class   FEViewerPlatform
    {
    public:
        /// <summary>
        /// 取 UTF-8 命令行参数(不含程序名)。
        /// Windows 下用宽字符命令行,避免中文/空格在 ANSI 转换中丢失
        /// </summary>
        /// <param name="argc">main 的参数个数</param>
        /// <param name="argv">main 的参数数组</param>
        /// <returns>UTF-8 参数列表</returns>
        static  Strings commandLineArgs(int argc,char** argv);
        /// <summary>
        /// 注册/注销 .fepj 文件关联(HKCU,无需管理员权限)。
        /// 非 Windows 平台返回 false
        /// </summary>
        /// <param name="install">true 注册,false 注销</param>
        /// <returns>是否操作成功</returns>
        static  bool    setFepjAssociation(bool install);
    };
}
