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
        std::vector<std::filesystem::path>  candidates;
        const   String  configured  =   ctx.setting().get("font/ui/path").value<String>(String());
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
                return  true;
            }
        }
        ctx.log().warning("FEFontMgr: load default font failed (searched data/fonts and system fonts)");
        return  false;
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
