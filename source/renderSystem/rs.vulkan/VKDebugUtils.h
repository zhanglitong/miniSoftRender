#pragma     once
#include    "graphic/FEDevice.h"
#include    "FEVulkan.h"
namespace   FE
{
    /// inline 变量在 C++17 下跨 TU 共享同一实体；不能加 static，
    /// 否则 setup 写入的副本与 cmd buffer 读取的副本不是同一个
    inline  PFN_vkCmdBeginDebugUtilsLabelEXT    vkCmdBeginDebugUtilsLabelEXT    { nullptr };
    inline  PFN_vkCmdEndDebugUtilsLabelEXT      vkCmdEndDebugUtilsLabelEXT      { nullptr };
    inline  PFN_vkCmdInsertDebugUtilsLabelEXT   vkCmdInsertDebugUtilsLabelEXT   { nullptr };

    class   VKDebugUtils
    {
    public:
        static  void    setup(VkInstance _instance)
        {
            vkCmdBeginDebugUtilsLabelEXT    =    reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(vkGetInstanceProcAddr(_instance,    "vkCmdBeginDebugUtilsLabelEXT"));
            vkCmdEndDebugUtilsLabelEXT      =    reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(vkGetInstanceProcAddr(_instance,      "vkCmdEndDebugUtilsLabelEXT"));
            vkCmdInsertDebugUtilsLabelEXT   =    reinterpret_cast<PFN_vkCmdInsertDebugUtilsLabelEXT>(vkGetInstanceProcAddr(_instance,   "vkCmdInsertDebugUtilsLabelEXT"));
        }
        static  void    cmdBeginLabel(VkCommandBuffer cmdbuffer, const String& caption, const float4& color)
        {
            if (!vkCmdBeginDebugUtilsLabelEXT) 
                return;
            VkDebugUtilsLabelEXT labelInfo{};
            labelInfo.sType         =    VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT;
            labelInfo.pLabelName    =    caption.c_str();
            memcpy(labelInfo.color, &color[0], sizeof(color));
            vkCmdBeginDebugUtilsLabelEXT(cmdbuffer, &labelInfo);
        }

        static  void    cmdEndLabel(VkCommandBuffer cmdbuffer)
        {
            if (!vkCmdEndDebugUtilsLabelEXT) 
                return;
            vkCmdEndDebugUtilsLabelEXT(cmdbuffer);
        }

        /// <summary>
        /// 在命令缓冲中插入一个独立的调试标记
        /// </summary>
        /// <param name="cmdbuffer">目标命令缓冲</param>
        /// <param name="caption">标记文本</param>
        /// <param name="color">标记颜色</param>
        static  void    cmdInsertLabel(VkCommandBuffer cmdbuffer, const String& caption, const float4& color)
        {
            if (!vkCmdInsertDebugUtilsLabelEXT)
                return;
            VkDebugUtilsLabelEXT labelInfo{};
            labelInfo.sType         =    VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT;
            labelInfo.pLabelName    =    caption.c_str();
            memcpy(labelInfo.color, &color[0], sizeof(color));
            vkCmdInsertDebugUtilsLabelEXT(cmdbuffer, &labelInfo);
        }
    };

}
