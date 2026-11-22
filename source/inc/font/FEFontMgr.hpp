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
        static  FEFontMgr&  instance();
        /// <summary>
        /// 默认 UI 字体:首次调用按回退链加载并缓存,失败返回空且不再重试。
        /// 返回只读共享对象,调用方不要对它 loadFromFile/update
        /// </summary>
        const   Font&   defaultFont(FEContext& ctx);
        /// <summary>
        /// 覆盖默认字体(换皮肤/测试);传空 Font 则下次重新按回退链加载
        /// </summary>
        void            setDefaultFont(Font font);
        /// <summary>
        /// 默认字体是否含中文字形(界面据此选择中文/英文标签)
        /// </summary>
        bool            defaultCjk() const;
        /// <summary>
        /// 按名称加载并注册字体:同名已存在时直接返回缓存,不重复烘焙。
        /// 烘焙参数取 font/&lt;name&gt;/ 设置项(pixelSize/spread/pageSize/
        /// bitmap/characters/charactersFile),未配置的键用默认值
        /// </summary>
        Font            load(FEContext& ctx,const String& name,const String& path);
        /// <summary>
        /// 按名称加载并注册字体,显式指定烘焙参数(忽略设置项)
        /// </summary>
        Font            load( FEContext&              ctx
                             ,const String&           name
                             ,const String&           path
                             ,const FEFontCreateInfo& ci);
        /// <summary>
        /// 按名称查找已注册字体,不存在时返回空
        /// </summary>
        Font            query(const String& name) const;
        /// <summary>
        /// 移除已注册字体
        /// </summary>
        bool            remove(const String& name);
        /// <summary>
        /// 释放全部字体(含默认字体)。必须在 GPU 设备销毁前调用
        /// </summary>
        void            clear();
    protected:
        FEFontMgr() = default;
        /// <summary>
        /// 加载默认字体(调用方须已持 _mutex)
        /// </summary>
        bool            ensureDefault(FEContext& ctx);
    protected:
        /// <summary>
        /// 名称 -> 已注册字体
        /// </summary>
        using   Fonts   =   std::map<String,Font>;
    protected:
        mutable FEMutex         _mutex;
        Fonts                   _fonts;
        Font                    _defaultFont;
        bool                    _defaultTried  =   false;
        bool                    _cjk           =   false;
    };
}
