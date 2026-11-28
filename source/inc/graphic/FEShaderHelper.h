#pragma     once

#include    "FEShader.h"

namespace   FE
{

    /// <summary>
    /// 着色器构建辅助类(当前实现已停用)
    /// </summary>
    class   FEShaderHelper
    {
    public:
#if 0
       static   Shader  buildFromMemory(FEContext& ctx,FEDevice& dev,const char* source,FEShaderType type,const char* entryPoint = "main");

       static   Shader  buildFromFile(FEContext& ctx,FEDevice& dev,const char* fileName,FEShaderType type,const char* entryPoint = "main");
#endif
    };

}


