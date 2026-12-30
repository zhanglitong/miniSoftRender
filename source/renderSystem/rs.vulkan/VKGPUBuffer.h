
#include    "graphic/FEGPUBuffer.h"
#include    "FEVulkan.h"

namespace   FE
{
    extern   bool    createBuffer(FEDevice& dev,const FEGPUBuffer::CreateInfo& info,BufferUsage usage,VkBuffer& buffer,VkDeviceMemory& memory,VkDeviceSize* allocSize = nullptr);

    class   VKGPUBuffer :public TRSObject<VkBuffer,FEGPUBuffer>
    {
    public:
        VKGPUBuffer(FEContext& ctx,BufferUsages usage)
            : TRSObject<VkBuffer,FEGPUBuffer>(ctx,nullptr,usage)
        {
        }
        VKGPUBuffer(const VKGPUBuffer& other)
            : TRSObject<VkBuffer,FEGPUBuffer>(other)
        {}
        virtual ~VKGPUBuffer();

        virtual bool    create(const CreateInfo& info) override;

        virtual bool    update(const void* data,uint64 length,uint64 offset) override;
        virtual bool    resize(uint64 length) override;
        virtual void*   lock(uint64 length,uint64 offset = 0) override;
        virtual bool    flush(uint64 length,uint64 offset) override;
        virtual void    unlock() override;
    protected:
        /// <summary>
        /// 释放持久映射(重建/析构前必须调用,映射未解除就释放内存是未定义行为)
        /// </summary>
        void    unmapStorage();
        /// <summary>
        /// 为主机可见用途的内存建立持久映射,并记录实际分配内存类型是否一致
        /// </summary>
        void    mapStorage();
    protected:
        VkDeviceMemory  _memory     =   nullptr;
        /// <summary>
        /// 内存分配大小(memReqs.size), flush 对齐时用于钳制上界
        /// </summary>
        VkDeviceSize    _allocSize  =   0;
        /// <summary>
        /// 主机可见内存的持久映射指针:创建时映射一次,
        /// update/lock 直接读写,避免每次更新都 vkMapMemory/vkUnmapMemory
        /// </summary>
        void*           _mapped     =   nullptr;
        /// <summary>
        /// 实际分配到的内存类型是否一致(HOST_COHERENT):一致则写后无需刷新
        /// </summary>
        bool            _coherent   =   false;
        /// <summary>
        /// 最近一次 lock 的区间:unlock 时对非一致内存按区间刷新(保持 unmap 隐式可见的语义)
        /// </summary>
        uint64          _lockLength =   0;
        /// <summary>
        /// 最近一次 lock 的起始偏移
        /// </summary>
        uint64          _lockOffset =   0;
    };
}
