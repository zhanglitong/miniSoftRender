#pragma     once

#include    "FERaster.h"
#include    "../inc/graphic/FEPipeline.h"
#include    "../inc/graphic/FERenderPass.h"

namespace   FE
{
    class   FERenderContext
    {
    public:
        FERaster*       _raster;
        FERenderPass*   _renderPass;
        FEPipeline*     _pipeline;
    };
}
