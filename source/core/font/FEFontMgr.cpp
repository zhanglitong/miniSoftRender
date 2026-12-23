#include    "../../inc/font/FEFontMgr.hpp"

#include    "../../inc/FEContext.hpp"

#include    <filesystem>

namespace   FE
{
    namespace
    {
        /// 默认字体回退链:资源目录内的打包字体优先(行为确定),系统字体兜底
        const   char*   kFontCandidates[]   =
        {
            "data/fonts/default.ttf",
            "data/fonts/simhei.ttf",
            "data/fonts/consola.ttf",
        };
        /// <summary>
        /// 字体候选路径列表:按回退顺序保存待尝试的字体文件路径
        /// </summary>
        using   Paths   =   std::vector<std::filesystem::path>;
        /// 以常用汉字“帧”(U+5E27)判断字体是否覆盖中文字形
        bool    hasCjkGlyph(const Font& font)
        {
            return  font != nullptr && font->glyph(0x5E27)._valid;
        }
    }

    FEFontMgr&  FEFontMgr::instance()
    {
        /// 故意不析构:字体真正释放在 clear()(设备销毁前)完成。
        /// 若声明为函数内静态对象,进程退出时 FEFontMgr 可能先于 FEContext 析构,
        /// 之后 FEContext::destroy() 再调 instance() 就会操作已销毁的 _fonts,
        /// 在 Debug(STL 迭代器调试/堆校验)下直接崩溃
        static  FEFontMgr*  sInstance   =   new FEFontMgr();
        return  *sInstance;
    }

    bool    FEFontMgr::ensureDefault(FEContext& ctx)
    {
        /// 调用方已持锁;只尝试一次,失败后不再每帧重试
        if (_defaultTried)
            return  _defaultFont != nullptr;
        _defaultTried   =   true;
        const   FEFontCreateInfo        ci      =   FEFontCreateInfo::fromSetting(ctx.setting(),"ui",ctx.resourcePath());
        const   std::filesystem::path   root(ctx.resourcePath());
        auto    resolve =   [&root](const String& rel)
        {
            const   std::filesystem::path   path(rel);
            return  path.is_absolute() ? path : (root / path);
        };
        /// 配置指定的字体优先(相对资源目录),再走内置回退链
        Paths   candidates;
        String  configured  =   ctx.setting().get("font/ui/path").value<String>(String());
        if (!configured.empty())
            candidates.push_back(resolve(configured));
        for (const char* rel : kFontCandidates)
            candidates.push_back(resolve(rel));
        for (const auto& path : candidates)
        {
            std::error_code ec;
            if (!std::filesystem::exists(path,ec))
                continue;
            Font    font    =   new FEFont(ctx);
            if (font->loadFromFile(path.string(),ci))
            {
                _defaultFont    =   font;
                _cjk            =   hasCjkGlyph(font);
                /// 中文字体接入:无论默认字体是否含中文字形都按 font/cjk/* 加载并注册,
                /// 供界面按注册名 "cjk" 取用;默认字体不含中文字形时直接改用它,
                /// 保证界面中文标签与 defaultCjk() 的判断始终一致
                Font    cjk =   ensureCjkFont(ctx);
                if (!_cjk && cjk != nullptr)
                {
                    _defaultFont    =   cjk;
                    _cjk            =   true;
                }
                return  true;
            }
        }
        /// 内置回退链全部失败时,cjk 字体仍可兜底让界面有可用字体
        if (Font cjk = ensureCjkFont(ctx); cjk != nullptr)
        {
            _defaultFont    =   cjk;
            _cjk            =   true;
            return  true;
        }
        ctx.log().warning("FEFontMgr: load default font failed (searched data/fonts and system fonts)");
        return  false;
    }

    Font    FEFontMgr::ensureCjkFont(FEContext& ctx)
    {
        /// 已注册则直接复用,重复调用不重复烘焙图集
        auto    itr =   _fonts.find("cjk");
        if (itr != _fonts.end())
            return  itr->second;
        /// 字体文件取配置 font/cjk/path(相对资源目录);为空表示不启用中文字体
        String  path    =   ctx.setting().get("font/cjk/path").value<String>(String());
        if (path.empty())
            return  nullptr;
        path    =   ctx.absolutePath(path);
        /// 字符集与烘焙参数取 font/cjk/*(charactersFile 未内联时读取字符集文件)
        const   FEFontCreateInfo    ci  =   FEFontCreateInfo::fromSetting(ctx.setting(),"cjk",ctx.resourcePath());
        Font    font    =   load(ctx,"cjk",path,ci);
        if (font == nullptr)
        {
            ctx.log().warning("FEFontMgr: load cjk font failed: %s",path.c_str());
            return  nullptr;
        }
        return  font;
    }

    const   Font&   FEFontMgr::defaultFont(FEContext& ctx)
    {
        FEMutex::ScopeLock  lock(_mutex);
        ensureDefault(ctx);
        return  _defaultFont;
    }

    void    FEFontMgr::setDefaultFont(Font font)
    {
        FEMutex::ScopeLock  lock(_mutex);
        _defaultFont    =   font;
        /// 传空表示下次重新按回退链加载
        _defaultTried   =   font != nullptr;
        _cjk            =   hasCjkGlyph(_defaultFont);
    }

    bool    FEFontMgr::defaultCjk() const
    {
        FEMutex::ScopeLock  lock(_mutex);
        return  _cjk;
    }

    Font    FEFontMgr::load(FEContext& ctx,const String& name,const String& path)
    {
        return  load(ctx,name,path,FEFontCreateInfo::fromSetting(ctx.setting(),name,ctx.resourcePath()));
    }

    Font    FEFontMgr::load( FEContext&              ctx
                            ,const String&           name
                            ,const String&           path
                            ,const FEFontCreateInfo& ci)
    {
        if (name.empty() || path.empty())
            return  nullptr;
        FEMutex::ScopeLock  lock(_mutex);
        auto    itr =   _fonts.find(name);
        if (itr != _fonts.end())
            return  itr->second;
        Font    font    =   new FEFont(ctx);
        if (!font->loadFromFile(path,ci))
            return  nullptr;
        _fonts[name]    =   font;
        return  font;
    }

    Font    FEFontMgr::query(const String& name) const
    {
        FEMutex::ScopeLock  lock(_mutex);
        auto    itr =   _fonts.find(name);
        return  itr != _fonts.end() ? itr->second : Font(nullptr);
    }

    bool    FEFontMgr::remove(const String& name)
    {
        FEMutex::ScopeLock  lock(_mutex);
        return  _fonts.erase(name) > 0;
    }

    void    FEFontMgr::clear()
    {
        FEMutex::ScopeLock  lock(_mutex);
        _fonts.clear();
        _defaultFont    =   nullptr;
        _defaultTried   =   false;
        _cjk            =   false;
    }
}
