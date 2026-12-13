#pragma     once
#include    "../../../FEFileFormat.hpp"

namespace   FE
{
    /// <summary>
    /// RVM 格式注册器:向引擎声明 .rvm/.RVM 扩展名对应的加载组件、数据类型与读取模式
    /// </summary>
    class   FERVMFomat
    {
    public:
        /// <summary>
        /// 生成 RVM 支持的格式描述列表(大小写两种扩展名)
        /// </summary>
        /// <param name="id">注册的加载器组件 CLSId</param>
        /// <returns>两个格式描述,分别对应 .rvm 与 .RVM</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmtRvm(".rvm","1.0.0.0","AVEVA RVM Model!");
            fmtRvm._loaderId    =   id;
            fmtRvm._type        =   FEFileFormat::DT_Model;
            fmtRvm._mode        =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            FEFileFormat    fmtRvmUpper(".RVM","1.0.0.0","AVEVA RVM Model!");
            fmtRvmUpper._loaderId   =   id;
            fmtRvmUpper._type       =   FEFileFormat::DT_Model;
            fmtRvmUpper._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;

            return  {fmtRvm,fmtRvmUpper};
        }
    };
}
