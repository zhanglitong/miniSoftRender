/// 水面材质为头文件实现;本编译单元负责把 FEMaterialWater
/// (含其虚表与 FE_API 导出符号)编译进 core 模块,
/// 使测试/工具通过 core 动态库正常链接,与 FEMaterialPBR 的组织方式一致。
#include    "../../inc/material/FEMaterialWater.hpp"
