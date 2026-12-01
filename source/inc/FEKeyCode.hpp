#pragma     once
#include    <stdint.h>

namespace   FE
{
    /// <summary>
    /// 引擎键码表:覆盖主键盘、功能键、小键盘、方向键与多媒体键,
    /// 命名与取值参考 SDL/CELL 键码,供窗口与输入层把原生键事件映射为统一编号
    /// </summary>
    enum    class CELLKeyCode : uint32_t
    {
        /// <summary>
        /// 无按键(占位)
        /// </summary>
        None            =   0x00,
        /// <summary>
        /// Esc 键
        /// </summary>
        Escape          =   0x01,
        /// <summary>
        /// 主键盘数字 1
        /// </summary>
        One             =   0x02,
        /// <summary>
        /// 主键盘数字 2
        /// </summary>
        Two             =   0x03,
        /// <summary>
        /// 主键盘数字 3
        /// </summary>
        Three           =   0x04,
        /// <summary>
        /// 主键盘数字 4
        /// </summary>
        Four            =   0x05,
        /// <summary>
        /// 主键盘数字 5
        /// </summary>
        Five            =   0x06,
        /// <summary>
        /// 主键盘数字 6
        /// </summary>
        Six             =   0x07,
        /// <summary>
        /// 主键盘数字 7
        /// </summary>
        Seven           =   0x08,
        /// <summary>
        /// 主键盘数字 8
        /// </summary>
        Eight           =   0x09,
        /// <summary>
        /// 主键盘数字 9
        /// </summary>
        Nine            =   0x0A,
        /// <summary>
        /// 主键盘数字 0
        /// </summary>
        Zero            =   0x0B,
        /// <summary>
        /// 主键盘减号/下划线(- _)键
        /// </summary>
        Minus           =   0x0C,    /* - on main keyboard */
        /// <summary>
        /// 主键盘等号/加号(= +)键
        /// </summary>
        Equals			=   0x0D,
        /// <summary>
        /// 退格键
        /// </summary>
        Backspace		=   0x0E,    /* Backspace */
        /// <summary>
        /// 制表键 Tab
        /// </summary>
        Tab				=   0x0F,
        /// <summary>
        /// 字母键 Q
        /// </summary>
        Q               =   0x10,
        /// <summary>
        /// 字母键 W
        /// </summary>
        W               =   0x11,
        /// <summary>
        /// 字母键 E
        /// </summary>
        E               =   0x12,
        /// <summary>
        /// 字母键 R
        /// </summary>
        R               =   0x13,
        /// <summary>
        /// 字母键 T
        /// </summary>
        T               =   0x14,
        /// <summary>
        /// 字母键 Y
        /// </summary>
        Y               =   0x15,
        /// <summary>
        /// 字母键 U
        /// </summary>
        U               =   0x16,
        /// <summary>
        /// 字母键 I
        /// </summary>
        I               =   0x17,
        /// <summary>
        /// 字母键 O
        /// </summary>
        O               =   0x18,
        /// <summary>
        /// 字母键 P
        /// </summary>
        P               =   0x19,
        /// <summary>
        /// 左方括号 [ 键
        /// </summary>
        LeftBracket     =   0x1A,
        /// <summary>
        /// 右方括号 ] 键
        /// </summary>
        RightBracket    =   0x1B,
        /// <summary>
        /// 主键盘回车键 Enter
        /// </summary>
        Return			=   0x1C,    /* Enter on main keyboard */
        /// <summary>
        /// 左 Ctrl 键
        /// </summary>
        LeftControl		=   0x1D,
        /// <summary>
        /// 字母键 A
        /// </summary>
        A               =   0x1E,
        /// <summary>
        /// 字母键 S
        /// </summary>
        S               =   0x1F,
        /// <summary>
        /// 字母键 D
        /// </summary>
        D               =   0x20,
        /// <summary>
        /// 字母键 F
        /// </summary>
        F               =   0x21,
        /// <summary>
        /// 字母键 G
        /// </summary>
        G               =   0x22,
        /// <summary>
        /// 字母键 H
        /// </summary>
        H               =   0x23,
        /// <summary>
        /// 字母键 J
        /// </summary>
        J               =   0x24,
        /// <summary>
        /// 字母键 K
        /// </summary>
        K               =   0x25,
        /// <summary>
        /// 字母键 L
        /// </summary>
        L               =   0x26,
        /// <summary>
        /// 分号 ; 键
        /// </summary>
        Semicolon       =   0x27,
        /// <summary>
        /// 单引号 ' 键
        /// </summary>
        Apostrophe		=   0x28,
        /// <summary>
        /// 反引号 ` 键
        /// </summary>
        Grave           =   0x29,    /* Accent grave ( ~ ) */
        /// <summary>
        /// 左 Shift 键
        /// </summary>
        LeftShift       =   0x2A,
        /// <summary>
        /// 反斜杠 \ 键
        /// </summary>
        Backslash       =   0x2B,
        /// <summary>
        /// 字母键 Z
        /// </summary>
        Z               =   0x2C,
        /// <summary>
        /// 字母键 X
        /// </summary>
        X               =   0x2D,
        /// <summary>
        /// 字母键 C
        /// </summary>
        C               =   0x2E,
        /// <summary>
        /// 字母键 V
        /// </summary>
        V               =   0x2F,
        /// <summary>
        /// 字母键 B
        /// </summary>
        B               =   0x30,
        /// <summary>
        /// 字母键 N
        /// </summary>
        N               =   0x31,
        /// <summary>
        /// 字母键 M
        /// </summary>
        M               =   0x32,
        /// <summary>
        /// 逗号 , 键
        /// </summary>
        Comma           =   0x33,
        /// <summary>
        /// 句点 . 键
        /// </summary>
        Period          =   0x34,    /* . on main keyboard */
        /// <summary>
        /// 斜杠 / 键
        /// </summary>
        Slash           =   0x35,    /* '/' on main keyboard */
        /// <summary>
        /// 右 Shift 键
        /// </summary>
        RightShift      =   0x36,
        /// <summary>
        /// 小键盘乘号 * 键
        /// </summary>
        Multiply        =   0x37,    /* * on numeric keypad */
        /// <summary>
        /// 左 Alt 键
        /// </summary>
        LeftAlt         =   0x38,    /* Left Alt */
        /// <summary>
        /// 空格键
        /// </summary>
        Space           =   0x39,
        /// <summary>
        /// 大写锁定 CapsLock 键
        /// </summary>
        Capital         =   0x3A,
        /// <summary>
        /// 功能键 F1
        /// </summary>
        F1              =   0x3B,
        /// <summary>
        /// 功能键 F2
        /// </summary>
        F2              =   0x3C,
        /// <summary>
        /// 功能键 F3
        /// </summary>
        F3              =   0x3D,
        /// <summary>
        /// 功能键 F4
        /// </summary>
        F4              =   0x3E,
        /// <summary>
        /// 功能键 F5
        /// </summary>
        F5              =   0x3F,
        /// <summary>
        /// 功能键 F6
        /// </summary>
        F6              =   0x40,
        /// <summary>
        /// 功能键 F7
        /// </summary>
        F7              =   0x41,
        /// <summary>
        /// 功能键 F8
        /// </summary>
        F8              =   0x42,
        /// <summary>
        /// 功能键 F9
        /// </summary>
        F9              =   0x43,
        /// <summary>
        /// 功能键 F10
        /// </summary>
        F10             =   0x44,
        /// <summary>
        /// 数字锁定 NumLock 键
        /// </summary>
        NumLock         =   0x45,
        /// <summary>
        /// 滚动锁定 ScrollLock 键
        /// </summary>
        ScrollLock      =   0x46,    /* Scroll Lock */
        /// <summary>
        /// 小键盘数字 7
        /// </summary>
        Numpad7         =   0x47,
        /// <summary>
        /// 小键盘数字 8
        /// </summary>
        Numpad8         =   0x48,
        /// <summary>
        /// 小键盘数字 9
        /// </summary>
        Numpad9         =   0x49,
        /// <summary>
        /// 小键盘减号 - 键
        /// </summary>
        Subtract        =   0x4A,    /* - on numeric keypad */
        /// <summary>
        /// 小键盘数字 4
        /// </summary>
        Numpad4         =   0x4B,
        /// <summary>
        /// 小键盘数字 5
        /// </summary>
        Numpad5         =   0x4C,
        /// <summary>
        /// 小键盘数字 6
        /// </summary>
        Numpad6         =   0x4D,
        /// <summary>
        /// 小键盘加号 + 键
        /// </summary>
        Add				=   0x4E,    /* + on numeric keypad */
        /// <summary>
        /// 小键盘数字 1
        /// </summary>
        Numpad1         =   0x4F,
        /// <summary>
        /// 小键盘数字 2
        /// </summary>
        Numpad2         =   0x50,
        /// <summary>
        /// 小键盘数字 3
        /// </summary>
        Numpad3         =   0x51,
        /// <summary>
        /// 小键盘数字 0
        /// </summary>
        Numpad0         =   0x52,
        /// <summary>
        /// 小键盘小数点 . 键
        /// </summary>
        Decimal			=   0x53,    /* . on numeric keypad */
        /// <summary>
        /// 欧洲键盘额外键(< > |)
        /// </summary>
        OEM_102         =   0x56,    /* < > | on UK/Germany keyboards */
        /// <summary>
        /// 功能键 F11
        /// </summary>
        F11             =   0x57,
        /// <summary>
        /// 功能键 F12
        /// </summary>
        F12             =   0x58,
        /// <summary>
        /// 功能键 F13(NEC PC98)
        /// </summary>
        F13             =   0x64,    /*                     (NEC PC98) */
        /// <summary>
        /// 功能键 F14(NEC PC98)
        /// </summary>
        F14             =   0x65,    /*                     (NEC PC98) */
        /// <summary>
        /// 功能键 F15(NEC PC98)
        /// </summary>
        F15             =   0x66,    /*                     (NEC PC98) */
        /// <summary>
        /// 日文假名键
        /// </summary>
        Kana            =   0x70,    /* (Japanese keyboard)            */
        /// <summary>
        /// 巴西键盘 / ? 键
        /// </summary>
        ABNT_C1         =   0x73,    /* / ? on Portugese (Brazilian) keyboards */
        /// <summary>
        /// 日文转换键
        /// </summary>
        Convert         =   0x79,    /* (Japanese keyboard)            */
        /// <summary>
        /// 日文无转换键
        /// </summary>
        NoConvert       =   0x7B,    /* (Japanese keyboard)            */
        /// <summary>
        /// 日元符号键
        /// </summary>
        Yen             =   0x7D,    /* (Japanese keyboard)            */
        /// <summary>
        /// 巴西键盘小键盘 . 键
        /// </summary>
        ABNT_C2         =   0x7E,    /* Numpad . on Portugese (Brazilian) keyboards */
        /// <summary>
        /// 小键盘等号键(NEC PC98)
        /// </summary>
        NumpadEquals    =   0x8D,    /* = on numeric keypad (NEC PC98) */
        /// <summary>
        /// 上一曲媒体键
        /// </summary>
        PrevTrack       =   0x90,    /* Previous Track (KC_CIRCUMFLEX on Japanese keyboard) */
        /// <summary>
        /// @ 键(NEC PC98)
        /// </summary>
        At              =   0x91,    /*                     (NEC PC98) */
        /// <summary>
        /// 冒号键(NEC PC98)
        /// </summary>
        Colon           =   0x92,    /*                     (NEC PC98) */
        /// <summary>
        /// 下划线键(NEC PC98)
        /// </summary>
        Underline       =   0x93,    /*                     (NEC PC98) */
        /// <summary>
        /// 日文汉字键
        /// </summary>
        Kanji           =   0x94,    /* (Japanese keyboard)            */
        /// <summary>
        /// 停止键(NEC PC98)
        /// </summary>
        Stop            =   0x95,    /*                     (NEC PC98) */
        /// <summary>
        /// AX 键(日本 AX)
        /// </summary>
        AX              =   0x96,    /*                     (Japan AX) */
        /// <summary>
        /// 未标记键(J3100)
        /// </summary>
        Unlabeled       =   0x97,    /*                        (J3100) */
        /// <summary>
        /// 下一曲媒体键
        /// </summary>
        NextTrack       =   0x99,    /* Next Track */
        /// <summary>
        /// 小键盘回车键
        /// </summary>
        NumpadEnter     =   0x9C,    /* Enter on numeric keypad */
        /// <summary>
        /// 右 Ctrl 键
        /// </summary>
        RightControl    =   0x9D,
        /// <summary>
        /// 静音媒体键
        /// </summary>
        Mute            =   0xA0,
        /// <summary>
        /// 计算器媒体键
        /// </summary>
        Calculator      =   0xA1,
        /// <summary>
        /// 播放/暂停媒体键
        /// </summary>
        PlayPause       =   0xA2,    /* Play / Pause */
        /// <summary>
        /// 媒体停止键
        /// </summary>
        MediaStop       =   0xA4,    /* Media Stop */
        /// <summary>
        /// 音量减键
        /// </summary>
        VolumeDown      =   0xAE,    /* Volume - */
        /// <summary>
        /// 音量加键
        /// </summary>
        VolumeUp        =   0xB0,    /* Volume + */
        /// <summary>
        /// 浏览器主页键
        /// </summary>
        WebHome         =   0xB2,    /* Web home */
        /// <summary>
        /// 小键盘逗号键(NEC PC98)
        /// </summary>
        NumpadComma     =   0xB3,    /* , on numeric keypad (NEC PC98) */
        /// <summary>
        /// 小键盘除号 / 键
        /// </summary>
        Divide          =   0xB5,    /* / on numeric keypad */
        /// <summary>
        /// 系统请求 PrintScreen 键
        /// </summary>
        SysRq           =   0xB7,
        /// <summary>
        /// 右 Alt 键
        /// </summary>
        RightAlt        =   0xB8,    /* Right Alt */
        /// <summary>
        /// 暂停键
        /// </summary>
        Pause           =   0xC5,
        /// <summary>
        /// Home 键(方向键区)
        /// </summary>
        Home            =   0xC7,    /* Home on arrow keypad */
        /// <summary>
        /// 方向上键
        /// </summary>
        ArrowUp         =   0xC8,    /* UpArrow on arrow keypad */
        /// <summary>
        /// PageUp 键
        /// </summary>
        PageUp          =   0xC9,    /* PgUp on arrow keypad */
        /// <summary>
        /// 方向左键
        /// </summary>
        ArrowLeft       =   0xCB,    /* LeftArrow on arrow keypad */
        /// <summary>
        /// 方向右键
        /// </summary>
        ArrowRight      =   0xCD,    /* RightArrow on arrow keypad */
        /// <summary>
        /// End 键
        /// </summary>
        End             =   0xCF,    /* End on arrow keypad */
        /// <summary>
        /// 方向下键
        /// </summary>
        ArrowDown       =   0xD0,    /* DownArrow on arrow keypad */
        /// <summary>
        /// PageDown 键
        /// </summary>
        PageDown		=   0xD1,    /* PgDn on arrow keypad */
        /// <summary>
        /// Insert 键
        /// </summary>
        Insert          =   0xD2,    /* Insert on arrow keypad */
        /// <summary>
        /// Delete 键
        /// </summary>
        Delete          =   0xD3,    /* Delete on arrow keypad */
        /// <summary>
        /// 左 Windows 键
        /// </summary>
        LeftWindows     =   0xDB,    /* Left Windows key */
        /// <summary>
        /// 右 Windows 键
        /// </summary>
        RightWindows    =   0xDC,    /* Right Windows key */
        /// <summary>
        /// 应用菜单键
        /// </summary>
        AppMenu         =   0xDD,    /* AppMenu key */
        /// <summary>
        /// 系统电源键
        /// </summary>
        Power           =   0xDE,    /* System Power */
        /// <summary>
        /// 系统睡眠键
        /// </summary>
        Sleep           =   0xDF,    /* System Sleep */
        /// <summary>
        /// 系统唤醒键
        /// </summary>
        Wake			=   0xE3,    /* System Wake */
        /// <summary>
        /// 浏览器搜索键
        /// </summary>
        WebSearch		=   0xE5,
        /// <summary>
        /// 浏览器收藏夹键
        /// </summary>
        WebFavorites	=   0xE6,
        /// <summary>
        /// 浏览器刷新键
        /// </summary>
        WebRefresh		=   0xE7,
        /// <summary>
        /// 浏览器停止键
        /// </summary>
        WebStop			=   0xE8,
        /// <summary>
        /// 浏览器前进键
        /// </summary>
        WebForward		=   0xE9,
        /// <summary>
        /// 浏览器后退键
        /// </summary>
        WebBack			=   0xEA,
        /// <summary>
        /// 我的电脑键
        /// </summary>
        MyComputer		=   0xEB,
        /// <summary>
        /// 邮件键
        /// </summary>
        Mail			=   0xEC,
        /// <summary>
        /// 媒体选择键
        /// </summary>
        MediaSelect		=   0xED,
        /// <summary>
        /// Shift 修饰键
        /// </summary>
        Shift           =   0xEE,
        /// <summary>
        /// Ctrl 修饰键
        /// </summary>
        Control         =   0xEF,
        /// <summary>
        /// Alt 修饰键
        /// </summary>
        Alt             =   0xF0
    };

    /// <summary>
    /// 鼠标按键编号:按左键/右键/中键顺序排列,
    /// BUTTON_MAX 仅用于表示按键数量上限
    /// </summary>
    enum    MouseButtons :uint32_t
    {
        /// <summary>
        /// 鼠标左键
        /// </summary>
        BUTTON_LEFT,
        /// <summary>
        /// 鼠标右键
        /// </summary>
        BUTTON_RIGHT,
        /// <summary>
        /// 鼠标中键(滚轮按下)
        /// </summary>
        BUTTON_MIDDLE,
        /// <summary>
        /// 按键数量上限(非有效按键)
        /// </summary>
        BUTTON_MAX
    };
}

