
#include    "VKGPUBuffer.h"
#include    "VKDevice.h"
#include    "FEVulkan.h"

namespace   FE
{
    bool    createBuffer(FEDevice& dev,const FEGPUBuffer::CreateInfo& info,BufferUsages usage,VkBuffer& buffer,VkDeviceMemory& memory,VkDeviceSize* allocSize)
    {
        auto&       vkDevice    =   (VKDevice&)dev;
        auto        device      =   vkDevice.logicalDevice();

        if (buffer)
            vkDestroyBuffer(device, buffer, nullptr);
        if (memory)
            vkFreeMemory(device,    memory, nullptr);
        buffer      =   nullptr;
        memory      =   nullptr;

        VkMemoryRequirements    memReqs =   {};

        VkBufferCreateInfo      bufferInfo{};
        VkMemoryAllocateInfo    allocInfo{};
        BufferUsages            bufUsages   =   info._bufUsages | usage;

        allocInfo.sType             =   VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.pNext             =   nullptr;
        allocInfo.allocationSize    =   0;
        allocInfo.memoryTypeIndex   =   0;
        bufferInfo.sType            =   VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size             =   info._length;
        bufferInfo.usage            =   system2Native(bufUsages) | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

        VK_CHECK_RESULT(vkCreateBuffer(device, &bufferInfo, nullptr, &buffer));

        vkGetBufferMemoryRequirements(device, buffer, &memReqs);
        allocInfo.allocationSize        =   memReqs.size;
        allocInfo.memoryTypeIndex       =   vkDevice.getMemoryTypeIndex(memReqs.memoryTypeBits, system2Native(info._memUsages));
      
        VK_CHECK_RESULT(vkAllocateMemory(device, &allocInfo, nullptr, &memory));
        VK_CHECK_RESULT(vkBindBufferMemory(device, buffer, memory, 0));

        if (allocSize != nullptr)
            *allocSize  =   memReqs.size;
        return  memory != nullptr;
    }


    void    VKGPUBuffer::unmapStorage()
    {
        if (_mapped != nullptr)
        {
            auto&       vkDevice    =   (VKDevice&)_ctx.device();
            auto        device      =   vkDevice.logicalDevice();
            vkUnmapMemory(device,_memory);
            _mapped     =   nullptr;
        }
        _coherent   =   false;
        _lockLength =   0;
        _lockOffset =   0;
    }

    void    VKGPUBuffer::mapStorage()
    {
        _mapped     =   nullptr;
        _coherent   =   false;
        _lockLength =   0;
        _lockOffset =   0;
        /// 仅主机可见用途的内存做持久映射(与 update 的分支判定保持一致)
        switch(_cInfo._memUsages.data())
        {
        case MemoryUsage::HOST_VISIBLE_BIT  :
        case MemoryUsage::HOST_COHERENT_BIT :
        case MemoryUsage::HOST_CACHED_BIT   :
            break;
        default:
            return;
        }
        auto&       vkDevice    =   (VKDevice&)_ctx.device();
        auto        device      =   vkDevice.logicalDevice();
        void*       ptr         =   nullptr;
        if (vkMapMemory(device,_memory,0,VK_WHOLE_SIZE,0,&ptr) != VK_SUCCESS)
            return;
        _mapped =   ptr;
        /// 记录实际分配到的内存类型是否一致:一致则写后无需 vkFlushMappedMemoryRanges
        VkMemoryRequirements    memReqs =   {};
        vkGetBufferMemoryRequirements(device,_native,&memReqs);
        const   uint    idx     =   vkDevice.getMemoryTypeIndex(memReqs.memoryTypeBits,system2Native(_cInfo._memUsages));
        const   auto&   memProps=   vkDevice.memoryProperties();
        if (idx < memProps.memoryTypeCount)
            _coherent   =   (memProps.memoryTypes[idx].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    }

    VKGPUBuffer::~VKGPUBuffer()
    {
        unmapStorage();
        if (_native)
        {
            auto&       vkDevice    =   (VKDevice&)_ctx.device();
            auto        device      =   vkDevice.logicalDevice();
            vkDestroyBuffer(device, _native, nullptr);
            vkFreeMemory(device,    _memory, nullptr);
        }
        switch(bufferUsage().data())
        {
        case UNIFORM_BUFFER_BIT:
            LOG_DBG("destroy UBO buffer!");
            break;
        case STORAGE_BUFFER_BIT:
            LOG_DBG("destroy SBO buffer!");
            break;
        case INDEX_BUFFER_BIT:
            LOG_DBG("destroy IBO buffer!");
            break;
        case VERTEX_BUFFER_BIT:
            LOG_DBG("destroy VBO buffer!");
            break;
        case INDIRECT_BUFFER_BIT:
            LOG_DBG("destroy ITO buffer!");
            break;
        default:
            LOG_DBG("destroy gpu buffer!");
            break;
        }
    }


    bool    VKGPUBuffer::create(const CreateInfo& info)
    {
        unmapStorage();
        _cInfo  =   info;
        bool    result  =   createBuffer(_ctx.device(),info,_bufferUsage,_native,_memory,&_allocSize);
        if (result)
        {
            mapStorage();
            fireNotify();
        }
        return  result;

    }

    bool    VKGPUBuffer::update(const void* pData,uint64 length,uint64 offset)
    {
        switch(_cInfo._memUsages.data())
        {
        case MemoryUsage::HOST_VISIBLE_BIT  :
        case MemoryUsage::HOST_COHERENT_BIT :
        case MemoryUsage::HOST_CACHED_BIT   :
            {
                FEMutex::ScopeLock  lk(_ctx.device().gpuMutex());
                /// 持久映射已就绪:直接写映射指针,避免逐次 map/unmap 驱动调用
                void*   ptr =   (_mapped != nullptr) ? ((uint8*)_mapped + offset) : lock(length,offset);
                if (ptr == nullptr)
                    return  false;
                memcpy(ptr,pData,length);
                if (!_coherent)
                    flush(length,offset);
                if (_mapped == nullptr)
                    unlock();
                return  true;
            }
        case MemoryUsage::DEVICE_LOCAL_BIT      :
        case MemoryUsage::LAZILY_ALLOCATED_BIT  :
        case MemoryUsage::DEVICE_DEFAULT_BIT    :
            {
                FEMutex::ScopeLock  lk(_ctx.device().gpuMutex());
                auto    cmdPool =   _ctx.device().transferCmdPool();
                assert (cmdPool != nullptr);
                if (cmdPool != nullptr)
                {
                    /// 这里注意: 是一个临时对象，属性与被更新对象一致，只是数据在主机内存中
                    /// 必须在 cmd 执行完成后是否，否则会有问题
                    GPUBuffer   srcBuf  =   _ctx.device().createFromBuffer(pData,length);
                    CMDPtr      cmd     =   cmdPool->createCmd();
                    cmd->begin(true);
                    cmd->copyBuffer(srcBuf,this,length,0,offset);
                    cmd->end();

                    cmd->submit(_ctx.device().queueTransfer());
                    return  true;
                }
            }
            break;
        }
        assert(0!=0);
        return  false;
    }

    bool    VKGPUBuffer::resize(uint64 length) 
    {
        unmapStorage();
        if (_native)
        {
            auto&       vkDevice    =   (VKDevice&)_ctx.device();
            auto        device      =   vkDevice.logicalDevice();
            vkDestroyBuffer(device, _native, nullptr);
            vkFreeMemory(device,    _memory, nullptr);

            _native =   nullptr;
            _memory =   nullptr;
        }
        _cInfo._length  =   length;
        bool    result  =   createBuffer(_ctx.device(),_cInfo,_bufferUsage,_native,_memory,&_allocSize);
        /// 这里要通知所有使用者数据变化了，需要重新绑定
        if (result)
        {
            mapStorage();
            fireNotify();
        }
        
        return  result;
    }
    void*   VKGPUBuffer::lock(uint64 size,uint64 offset)
    {
        auto&           vkDevice    =   (VKDevice&)_ctx.device();
        auto            device      =   vkDevice.logicalDevice();
        if (size != 0 && offset + size > _allocSize)
            return  nullptr;
        /// 记录锁定区间:持久映射下 unlock 不再隐式解除映射,
        /// 非一致内存需在 unlock 时按该区间显式刷新
        _lockLength =   size;
        _lockOffset =   offset;
        /// 已建立持久映射(主机可见用途):直接返回偏移指针
        if (_mapped != nullptr)
            return          (uint8*)_mapped + offset;
        void*           ptr     =   nullptr;
        /// 整块映射,返回 offset 处指针:
        /// flush 需要把区间向前对齐到 nonCoherentAtomSize 边界,
        /// 若只映射子区间则该对齐区间会越出映射范围
        auto            result  =   vkMapMemory(device, _memory, 0, VK_WHOLE_SIZE, 0, &ptr);
        if (result != VK_SUCCESS)
            return  nullptr;
        return          (uint8*)ptr + offset;
    }
    bool    VKGPUBuffer::flush(uint64 length,uint64 offset)
    {
        auto&           vkDevice    =   (VKDevice&)_ctx.device();
        auto            device      =   vkDevice.logicalDevice();
        /// 一致(COHERENT)内存无需刷新:登记用途或实际分配到的内存类型一致均跳过
        if (_cInfo._memUsages.hasFlag(HOST_COHERENT_BIT) || _coherent)
            return  true;

        /// 规范要求 offset/size 按 nonCoherentAtomSize 对齐,
        /// 或者 offset + size 恰好等于整个内存分配大小;
        /// 用设备缓存的属性查询,避免每次刷新都调用 vkGetPhysicalDeviceProperties
        const   VkDeviceSize    atom    =   vkDevice.properties().limits.nonCoherentAtomSize;
        VkDeviceSize            begin   =   offset - (offset % atom);
        VkDeviceSize            end     =   offset + length;
        if (end % atom != 0)
            end +=  atom - (end % atom);
        if (end > _allocSize)
            end =   _allocSize;

        VkMappedMemoryRange mappedRange; 
        {
            mappedRange.sType   =   VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            mappedRange.pNext   =   nullptr;
            mappedRange.memory  =   _memory,
            mappedRange.offset  =   begin,
            mappedRange.size    =   end - begin;
        };
        return vkFlushMappedMemoryRanges(device, 1, &mappedRange) == VkResult::VK_SUCCESS;
    }
    void    VKGPUBuffer::unlock()
    {
        /// 持久映射:只做显式刷新,不解除映射(保持 unmap 隐式可见的语义)
        if (_mapped != nullptr)
        {
            if (!_coherent && _lockLength != 0)
                flush(_lockLength,_lockOffset);
            _lockLength =   0;
            _lockOffset =   0;
            return;
        }
        auto&       vkDevice    =   (VKDevice&)_ctx.device();
        auto        device      =   vkDevice.logicalDevice();

        
        vkUnmapMemory(device,  _memory);
    }
}
