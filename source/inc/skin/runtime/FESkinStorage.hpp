#pragma     once
#include    "../../FEContext.hpp"
#include    "../../graphic/FEGPUBuffer.h"

namespace   FE
{
    /// <summary>
    /// 确保 host visible storage buffer 存在且容量足够(蒙皮共享 palette 与节点输出共用)。
    /// 注意: VKGPUBuffer::update 按单个内存标志分支处理,
    /// 传组合标志(HOST_VISIBLE|HOST_COHERENT)会导致更新直接失败,
    /// 这里只传 HOST_VISIBLE_BIT,非一致内存由 flush 负责刷新
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="buffer">待确保的 storage buffer</param>
    /// <param name="length">所需字节数</param>
    /// <param name="recreated">输出:缓冲是否被创建或重建(内容需重新上传)</param>
    /// <returns>缓冲可用返回 true</returns>
    inline  bool    ensureHostStorage(FEContext& ctx,SBO& buffer,const uint64 length,bool* recreated = nullptr)
    {
        bool    grown   =   false;
        if (buffer == nullptr)
        {
            buffer  =   ctx.device().createSBO();
            if (buffer == nullptr || !buffer->create({length,HOST_VISIBLE_BIT}))
            {
                buffer  =   nullptr;
                return  false;
            }
            grown   =   true;
        }
        else if (buffer->cInfo()._length < length)
        {
            if (!buffer->resize(length))
            {
                buffer  =   nullptr;
                return  false;
            }
            grown   =   true;
        }
        if (recreated != nullptr)
            *recreated  =   grown;
        return  buffer != nullptr;
    }
}
