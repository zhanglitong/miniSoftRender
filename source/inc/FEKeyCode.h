#pragma     once

namespace   FE
{
    /// <summary>
    /// 引擎键码:数值与 Windows 虚拟键码保持一致(ImGuiIO::KeysDown 也使用同一编号),
    /// 平台输入层负责把原生键事件映射到该编号。
    /// 业务/工具层只引用这里的常量,不再包含 windows.h
    /// </summary>
    namespace   KeyCode
    {
        constexpr   int     F1      =   0x70;
        constexpr   int     F24     =   0x87;
        constexpr   int     Numpad0 =   0x60;
        constexpr   int     Numpad9 =   0x69;
    }
}
