

#include    "VKDSetLayout.h"
#include    "VKDevice.h"
#include    "VKDSet.h"

namespace   FE
{

    VKDSetLayout::~VKDSetLayout()
    {
        if (_native)
        {
            auto&   vkDevice    =   (VKDevice&)_ctx.device();
            auto    device      =   vkDevice.logicalDevice();
            vkDestroyDescriptorSetLayout(device,_native,nullptr);
        }
    }
    bool    VKDSetLayout::create(const FEDSetLayout::CreateInfo& cInf) 
    {
        _cInfo = cInf;
        auto&   vkDevice    =   (VKDevice&)_ctx.device();
        auto    device      =   vkDevice.logicalDevice();

        std::vector<VkDescriptorSetLayoutBinding> vkBindings;
        for (const auto& bind : _cInfo._bindings)
        {
            VkDescriptorSetLayoutBinding vkBind{};
            vkBind.binding              =   bind._binding;
            /// DT_STORAGE_BUFFER_READ 与 DT_STORAGE_BUFFER 在 Vulkan 中都映射为
            /// VK_DESCRIPTOR_TYPE_STORAGE_BUFFER(Vulkan 不区分 read/read_write)
            if (bind._descriptorType == DT_STORAGE_BUFFER_READ)
                vkBind.descriptorType   =   VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            else
                vkBind.descriptorType   =   (VkDescriptorType)bind._descriptorType;
            vkBind.descriptorCount      =   bind._descriptorCount;
            vkBind.stageFlags           =   (VkShaderStageFlags)bind._stageFlags.data();
            vkBind.pImmutableSamplers   =   nullptr;
            vkBindings.push_back(vkBind);
        }
   
        VkDescriptorSetLayoutCreateInfo descriptorLayoutCI{};
        descriptorLayoutCI.sType        =   VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        descriptorLayoutCI.pNext        =   nullptr;
        /// push descriptor 布局:描述符不落在池里,而是由命令缓冲直接推送
        if (_cInfo._pushDescriptor)
            descriptorLayoutCI.flags    |=  VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
        /// descriptor index 布局:允许描述符集绑定期内改写数组元素,
        /// 因此按"更新后绑定"创建,并从带同样标志的池中分配
        VkDescriptorSetLayoutBindingFlagsCreateInfo bindingFlags{};
        std::vector<VkDescriptorBindingFlags>       bindingFlagValues;
        if (_cInfo._descriptorIndexing)
        {
            bindingFlagValues.assign(vkBindings.size(),VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT);
            bindingFlags.sType          =   VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
            bindingFlags.pNext          =   nullptr;
            bindingFlags.bindingCount   =   uint32_t(bindingFlagValues.size());
            bindingFlags.pBindingFlags  =   bindingFlagValues.empty() ? nullptr : bindingFlagValues.data();
            descriptorLayoutCI.pNext    =   &bindingFlags;
            descriptorLayoutCI.flags    |=  VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
        }
        descriptorLayoutCI.bindingCount =   (uint32_t)vkBindings.size();
        descriptorLayoutCI.pBindings    =   vkBindings.data();
        VK_CHECK_RESULT(vkCreateDescriptorSetLayout(device, &descriptorLayoutCI, nullptr, &_native));
        return  _native != nullptr;
    }
    DSet    VKDSetLayout::createDSet()
    {
        return  {};
    }
}
