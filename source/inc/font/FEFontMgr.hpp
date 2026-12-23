#pragma     once

#include    "FEFont.hpp"
#include    "../FEMutex.hpp"

#include    <map>

namespace   FE
{
    class   FEContext;
    /// <summary>
    /// 字体管理器:进程内单例,负责默认 UI 字体的加载/回退/覆盖,
    /// 以及命名字体的注册与复用,避免各 UI 各自烘焙图集。
    /// 与 FEAssetsMgr 一样是单例入口;持有的字体对象随 clear() 释放,
    /// 必须在渲染设备销毁前调用(FEContext::destroy 负责)。
    /// </summary>
    class   FE_API  FEFontMgr
    {
    public:
        /// <summary>
        /// 获取进程内唯一实例(故意不析构,字体在 clear() 中释放)
        /// </summary>
        /// <returns>字体管理器单例引用</returns>
        static  FEFontMgr&  instance();
        /// <summary>
        /// 默认 UI 字体:首次调用按回退链加载并缓存,失败返回空且不再重试。
        /// 返回只读共享对象,调用方不要对它 loadFromFile/update
        /// </summary>
        /// <param name="ctx">渲染上下文(提供设置项、资源目录与设备)</param>
        /// <returns>默认字体共享指针引用;加载失败时为空</returns>
        const   Font&   defaultFont(FEContext& ctx);
        /// <summary>
        /// 覆盖默认字体(换皮肤/测试);传空 Font 则下次重新按回退链加载
        /// </summary>
        /// <param name="font">新的默认字体;传空表示清除缓存</param>
        void            setDefaultFont(Font font);
        /// <summary>
        /// 默认字体是否含中文字形(界面据此选择中文/英文标签)
        /// </summary>
        /// <returns>true 表示默认字体包含中文字形</returns>
        bool            defaultCjk() const;
        /// <summary>
        /// 按名称加载并注册字体:同名已存在时直接返回缓存,不重复烘焙。
        /// 烘焙参数取 font/&lt;name&gt;/ 设置项(pixelSize/spread/pageSize/
        /// bitmap/characters/charactersFile),未配置的键用默认值
        /// </summary>
        /// <param name="ctx">渲染上下文(提供设置项与设备)</param>
        /// <param name="name">注册名(同时作为设置分组名)</param>
        /// <param name="path">字体文件路径</param>
        /// <returns>字体共享指针;已缓存时直接返回缓存对象,失败为空</returns>
        Font            load(FEContext& ctx,const String& name,const String& path);
        /// <summary>
        /// 按名称加载并注册字体,显式指定烘焙参数(忽略设置项)
        /// </summary>
        /// <param name="ctx">渲染上下文(提供设备)</param>
        /// <param name="name">注册名</param>
        /// <param name="path">字体文件路径</param>
        /// <param name="ci">显式烘焙参数</param>
        /// <returns>字体共享指针;已缓存时直接返回缓存对象,失败为空</returns>
        Font            load( FEContext&              ctx
                             ,const String&           name
                             ,const String&           path
                             ,const FEFontCreateInfo& ci);
        /// <summary>
        /// 按名称查找已注册字体,不存在时返回空
        /// </summary>
        /// <param name="name">注册名</param>
        /// <returns>字体共享指针;未注册时为空</returns>
        Font            query(const String& name) const;
        /// <summary>
        /// 移除已注册字体
        /// </summary>
        /// <param name="name">注册名</param>
        /// <returns>true 表示存在并已移除</returns>
        bool            remove(const String& name);
        /// <summary>
        /// 释放全部字体(含默认字体)。必须在 GPU 设备销毁前调用
        /// </summary>
        void            clear();
    protected:
        /// <summary>
        /// 构造:仅初始化成员,获取实例请用 instance()
        /// </summary>
        FEFontMgr() = default;
        /// <summary>
        /// 加载默认字体(调用方须已持 _mutex)
        /// </summary>
        /// <param name="ctx">渲染上下文(提供设置项与资源目录)</param>
        /// <returns>true 表示默认字体可用</returns>
        bool            ensureDefault(FEContext& ctx);
        /// <summary>
        /// 加载并注册中文字体(font/cjk/*,注册名 "cjk",调用方须已持 _mutex)。
        /// 默认字体不含中文字形时由 ensureDefault 调用,失败只记警告不影响默认字体
        /// </summary>
        /// <param name="ctx">渲染上下文(提供设置项与资源目录)</param>
        /// <returns>已注册的中文字体;未配置 font/cjk/path 或加载失败时为空</returns>
        Font            ensureCjkFont(FEContext& ctx);
    protected:
        /// <summary>
        /// 名称 -> 已注册字体
        /// </summary>
        using   Fonts   =   std::map<String,Font>;
    protected:
        /// <summary>
        /// 保护 _fonts/_defaultFont 等成员的可重入锁
        /// </summary>
        mutable FEMutex         _mutex;
        /// <summary>
        /// 已注册字体表:注册名 -> 字体对象
        /// </summary>
        Fonts                   _fonts;
        /// <summary>
        /// 当前默认 UI 字体(为空表示未加载或已清除)
        /// </summary>
        Font                    _defaultFont;
        /// <summary>
        /// 是否已尝试加载默认字体(失败后不再重试)
        /// </summary>
        bool                    _defaultTried  =   false;
        /// <summary>
        /// 默认字体是否含中文字形,随默认字体变更刷新
        /// </summary>
        bool                    _cjk           =   false;
    };
}
