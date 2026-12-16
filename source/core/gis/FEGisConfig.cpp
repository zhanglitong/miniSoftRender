#include    "../../inc/gis/FEGisTypes.hpp"

#include    <algorithm>
#include    <cctype>
#include    <cstdio>
#include    <filesystem>
#include    <fstream>
#include    <vector>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEXML.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 读入整个文件并补 '\0':rapidxml 就地修改缓冲区,必须传入可写内存
        /// </summary>
        /// <param name="fileName">文件路径</param>
        /// <param name="buffer">输出缓冲区</param>
        /// <returns>是否读取成功</returns>
        bool    readXmlFile(const String& fileName,std::vector<char>& buffer)
        {
            std::ifstream   file(fileName,std::ios::binary);
            if (!file.is_open())
                return  false;
            file.seekg(0,std::ios::end);
            const   std::streamoff  size    =   file.tellg();
            if (size <= 0)
                return  false;
            file.seekg(0,std::ios::beg);
            buffer.resize(size_t(size) + 1);
            file.read(buffer.data(),std::streamsize(size));
            buffer[size_t(size)]    =   '\0';
            return  true;
        }
        /// <summary>
        /// 取属性文本,不存在返回空
        /// </summary>
        const   char*   attrText(XMLNode* node,const char* name)
        {
            if (node == nullptr)
                return  nullptr;
            XMLAttr*    attr    =   node->first_attribute(name);
            return  (attr != nullptr && attr->value() != nullptr) ? attr->value() : nullptr;
        }
        /// <summary>
        /// 取字符串属性
        /// </summary>
        String  attrString(XMLNode* node,const char* name,const char* def)
        {
            const   char*   text    =   attrText(node,name);
            return  text != nullptr ? String(text) : String(def);
        }
        /// <summary>
        /// 取实数属性
        /// </summary>
        real    attrReal(XMLNode* node,const char* name,real def)
        {
            const   char*   text    =   attrText(node,name);
            return  text != nullptr ? real(std::atof(text)) : def;
        }
        /// <summary>
        /// 取整数属性
        /// </summary>
        int32   attrInt(XMLNode* node,const char* name,int32 def)
        {
            const   char*   text    =   attrText(node,name);
            return  text != nullptr ? int32(std::atoi(text)) : def;
        }
        /// <summary>
        /// 转小写并去掉空白
        /// </summary>
        String  normalize(const String& text)
        {
            String  out;
            out.reserve(text.size());
            for (const char c : text)
            {
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                    continue;
                out.push_back(char(std::tolower(static_cast<unsigned char>(c))));
            }
            return  out;
        }
        /// <summary>
        /// 视图模式:3D / 2D / 2.5D(兼容 25d 写法)
        /// </summary>
        String  normalizeMode(const String& text)
        {
            const   String  mode    =   normalize(text);
            if (mode == "2d")
                return  "2d";
            if (mode == "25d" || mode == "2.5d")
                return  "25d";
            return  "3d";
        }
        /// <summary>
        /// 从 tileSource url 中取出本地数据源路径。
        /// url 形如 "D:/x/world.fepk?{lev(0)}/{col(0)}/{row(0)}.fepk" 或
        /// "D:/x/china-13/{lev(0)}/{col(0)}/{rrow(0)}.terrain",
        /// 取 '?' 或 '{' 之前的部分并去掉结尾分隔符
        /// </summary>
        /// <param name="url">tileSource url 属性</param>
        /// <returns>数据源路径</returns>
        String  sourcePathOf(const char* url)
        {
            if (url == nullptr)
                return  String();
            String  text(url);
            const   size_t  cut =   text.find_first_of("?{");
            if (cut != String::npos)
                text.resize(cut);
            while (!text.empty() && (text.back() == '/' || text.back() == '\\'))
                text.pop_back();
            return  text;
        }
        /// <summary>
        /// "lon,lat,height" 解析为 real3(经纬度为度,高度为米)
        /// </summary>
        /// <param name="text">属性文本</param>
        /// <param name="value">输出向量</param>
        /// <returns>是否解析成功</returns>
        bool    parseVec3(const char* text,real3& value)
        {
            if (text == nullptr)
                return  false;
            double  v[3]    =   { double(value.x),double(value.y),double(value.z) };
            if (sscanf_s(text,"%lf,%lf,%lf",&v[0],&v[1],&v[2]) != 3)
                return  false;
            value   =   real3(real(v[0]),real(v[1]),real(v[2]));
            return  true;
        }
    }

    bool    gisIsConfigFile(const String& fileName)
    {
        const   String  ext =   normalize(std::filesystem::path(fileName).extension().string());
        return  ext == ".fearth";
    }

    bool    gisLoadConfig(FEContext& ctx,const String& fileName,GisConfig& config,String& error)
    {
        std::vector<char>   buffer;
        if (!readXmlFile(fileName,buffer))
        {
            error   =   "open config failed: " + fileName;
            return  false;
        }

        XMLDoc  doc;
        try
        {
            doc.parse<0>(buffer.data());
        }
        catch (...)
        {
            error   =   "parse xml failed: " + fileName;
            return  false;
        }

        XMLNode*    root    =   doc.first_node("root");
        if (root == nullptr)
        {
            error   =   "no <root> node: " + fileName;
            return  false;
        }

        /// ===== root:模式 / 初始视角 / 级别范围 =====
        config._view._mode      =   normalizeMode(attrString(root,"mode","3D"));
        bool    homeSet         =   parseVec3(attrText(root,"home"),config._view._home);
        config._view._minLevel  =   attrInt(root,"level",config._view._minLevel);
        config._view._minLevel  =   attrInt(root,"minLevel",config._view._minLevel);
        config._view._maxLevel  =   attrInt(root,"maxLevel",config._view._maxLevel);

        XMLNode*    layers  =   root->first_node("layers");
        if (layers == nullptr)
        {
            error   =   "no <layers> node: " + fileName;
            return  false;
        }
        /// 瓦片行列规则只有 WGS84 一套(2^(z+1) 列);墨卡托需要另一套编号方式
        const   String  prj =   normalize(attrString(layers,"prj","WGS84"));
        if (!prj.empty() && prj != "wgs84")
        {
            error   =   "unsupported prj '" + attrString(layers,"prj","") + "': only WGS84 is supported";
            return  false;
        }

        const   std::filesystem::path   baseDir =
            std::filesystem::path(fileName).parent_path();

        for (XMLNode* node = layers->first_node("layer"); node != nullptr; node = node->next_sibling("layer"))
        {
            GisLayerConfig  layer;
            layer._type         =   normalize(attrString(node,"type","image"));
            layer._name         =   attrString(node,"name","");
            layer._heightScale  =   attrReal(node,"heightScale",layer._heightScale);
            layer._heightBias   =   attrReal(node,"heightBias",layer._heightBias);

            /// 只处理影像与高程;矢量图层(shp/geojson)本内核不支持,跳过
            if (layer._type != "image" && layer._type != "dem")
            {
                ctx.log().warning("gis.config: skip unsupported layer type '%s' (name='%s')"
                                 ,layer._type.c_str(),layer._name.c_str());
                continue;
            }

            XMLNode*    tileSource  =   node->first_node("tileSource");
            layer._source   =   sourcePathOf(attrText(tileSource,"url"));
            if (layer._source.empty())
            {
                ctx.log().warning("gis.config: layer '%s' has no tileSource url, skipped",layer._name.c_str());
                continue;
            }
            const   std::filesystem::path   src(layer._source);
            if (src.is_relative())
                layer._source   =   (baseDir / src).lexically_normal().string();

            /// 图层 home 作为兜底:root 未指定时取第一个带 home 的图层
            if (!homeSet && parseVec3(attrText(node,"home"),config._view._home))
                homeSet =   true;

            config._layers.push_back(layer);
        }

        /// ===== drape:贴地网格(自定义扩展节点) =====
        if (XMLNode* drape = root->first_node("drape"))
        {
            config._drape._mode     =   normalize(attrString(drape,"mode","terrain"));
            config._drape._offset   =   attrReal(drape,"offset",config._drape._offset);
        }

        if (!config.hasImage())
        {
            error   =   "config has no image layer: " + fileName;
            return  false;
        }
        ctx.log().infor("gis.config: %s mode=%s home=(%.6f,%.6f,%.1f) levels=[%d,%d] layers=%d drape=%s"
                ,fileName.c_str()
                ,config._view._mode.c_str()
                ,config._view._home.x,config._view._home.y,config._view._home.z
                ,config._view._minLevel,config._view._maxLevel
                ,int32(config._layers.size())
                ,config._drape._mode.c_str());
        return  true;
    }
}
