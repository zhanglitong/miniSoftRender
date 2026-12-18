#include    "../../../../inc/fileFormat/model/tiles/FEFormatTilesReader.hpp"
/// core 的 FEContext.cpp 已包含 glTF 读取器并编译 tinygltf/stb 实现,
/// 本翻译单元复用其符号, 避免重复定义
#define     FE_GLTF_IMPL_EXTERN
#include    "../../../../inc/fileFormat/model/tiles/FETilesLod.hpp"
#include    "../../../../inc/fileFormat/model/gltf/json.hpp"
#include    "../../../../inc/FEReaderHelper.hpp"
#include    "../../../../inc/FEFileSystem.hpp"
#include    "../../../../inc/FEContext.hpp"
#include    "../../../../inc/graphic/FEFactoryTiles.hpp"

#include    <cmath>
#include    <cstring>
#include    <functional>
#include    <iomanip>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// ENU(东/北/天) → 引擎世界(Y 向上, X 东, Z 南) 的旋转:绕 X 轴 -90°
        /// </summary>
        const   quatr   kWorldRot   =   quatr(real(0.7071067811865476),real(-0.7071067811865476),real(0),real(0));
        /// <summary>
        /// glTF(Y 向上) → 3D Tiles 瓦片局部(Z 向上) 的旋转:绕 X 轴 +90°
        /// </summary>
        const   quatr   kContentRot =   quatr(real(0.7071067811865476),real(0.7071067811865476),real(0),real(0));
        /// <summary>
        /// 无效下标
        /// </summary>
        constexpr   uint32  kInvalidIndex   =   0xFFFFFFFFu;

        /// <summary>
        /// 矩阵分解为平移/旋转/缩放(假设无切变, 与 3D Tiles 常见 transform 一致)
        /// </summary>
        /// <param name="m">输入矩阵</param>
        /// <param name="trans">输出平移</param>
        /// <param name="rot">输出旋转</param>
        /// <param name="scale">输出缩放</param>
        void    decomposeMatrix(const mat4r& m,real3& trans,quatr& rot,real3& scale)
        {
            trans   =   real3(m[3]);
            real3   c0(m[0]);
            real3   c1(m[1]);
            real3   c2(m[2]);
            real    sx  =   length(c0);
            real    sy  =   length(c1);
            real    sz  =   length(c2);
            if (sx < real(1e-12))
                sx  =   real(1);
            if (sy < real(1e-12))
                sy  =   real(1);
            if (sz < real(1e-12))
                sz  =   real(1);
            real3   r0  =   c0 / sx;
            real3   r1  =   c1 / sy;
            real3   r2  =   c2 / sz;
            /// 镜像变换会给负缩放, 保证旋转矩阵为右手系
            if (dot(cross(r0,r1),r2) < real(0))
            {
                sz  =   -sz;
                r2  =   -r2;
            }
            mat4r   rm(real(1));
            rm[0]   =   real4(r0,real(0));
            rm[1]   =   real4(r1,real(0));
            rm[2]   =   real4(r2,real(0));
            rm[3]   =   real4(real(0),real(0),real(0),real(1));
            rot     =   mat4ToQuat(rm);
            scale   =   real3(sx,sy,sz);
        }
        /// <summary>
        /// 计算 ECEF 锚点处的 ENU 基底, 返回 ECEF→ENU 的旋转矩阵(E^T)。
        /// 3D Tiles 根 transform 一般把"瓦片局部"映射到 ECEF;重定位到锚点后
        /// 需要先把向量转回 ENU, 再交给场景根的 ENU→引擎世界旋转。
        /// </summary>
        /// <param name="ecef">锚点 ECEF 坐标</param>
        /// <returns>ECEF→ENU 旋转矩阵</returns>
        mat4r   ecefToEnuRotation(const real3& ecef)
        {
            const   double  a       =   6378137.0;
            const   double  f       =   1.0 / 298.257223563;
            const   double  e2      =   f * (2.0 - f);
            const   double  x       =   ecef.x;
            const   double  y       =   ecef.y;
            const   double  z       =   ecef.z;
            const   double  lon     =   std::atan2(y,x);
            const   double  p       =   std::sqrt(x * x + y * y);
            double          lat     =   std::atan2(z,p * (1.0 - e2));
            for (int i = 0; i < 8; ++i)
            {
                const   double  sl  =   std::sin(lat);
                const   double  N   =   a / std::sqrt(1.0 - e2 * sl * sl);
                const   double  h   =   p / std::cos(lat) - N;
                lat =   std::atan2(z,p * (1.0 - e2 * N / (N + h)));
            }
            const   double  sl  =   std::sin(lat);
            const   double  cl  =   std::cos(lat);
            const   double  so  =   std::sin(lon);
            const   double  co  =   std::cos(lon);
            /// ENU 三个轴在 ECEF 中的方向
            const   real3   east(real(-so),real(co),real(0));
            const   real3   north(real(-sl * co),real(-sl * so),real(cl));
            const   real3   up(real(cl * co),real(cl * so),real(sl));
            /// E^T:每列取 E 对应行
            mat4r   et(real(1));
            et[0]   =   real4(east.x,north.x,up.x,real(0));
            et[1]   =   real4(east.y,north.y,up.y,real(0));
            et[2]   =   real4(east.z,north.z,up.z,real(0));
            et[3]   =   real4(real(0),real(0),real(0),real(1));
            return  et;
        }
        /// <summary>
        /// 读取 json 数组中的 4x4 变换(列主序, 与 3D Tiles 规范一致)
        /// </summary>
        /// <param name="j">瓦片 json</param>
        /// <param name="out">输出矩阵</param>
        /// <returns>true 表示存在并解析成功</returns>
        bool    parseTransform(const nlohmann::json& j,mat4r& out)
        {
            out =   mat4r(real(1));
            auto    itr =   j.find("transform");
            if (itr == j.end() || !itr->is_array() || itr->size() != 16)
                return  false;
            for (int c = 0; c < 4; ++c)
            {
                for (int r = 0; r < 4; ++r)
                    out[c][r]   =   (*itr)[c * 4 + r].get<real>();
            }
            return  true;
        }
        /// <summary>
        /// 瓦片局部包围体(未做变换)
        /// </summary>
        struct  LocalVolume
        {
            /// <summary>
            /// 0=无效 1=box 2=sphere
            /// </summary>
            uint32  type    =   0;
            /// <summary>
            /// 中心
            /// </summary>
            double  center[3]   =   {0,0,0};
            /// <summary>
            /// box 三个半轴向量 / sphere 不用
            /// </summary>
            double  axis[3][3]  =   {{0,0,0},{0,0,0},{0,0,0}};
            /// <summary>
            /// sphere 半径
            /// </summary>
            double  radius  =   0.0;
        };
        /// <summary>
        /// 解析 boundingVolume
        /// </summary>
        /// <param name="j">瓦片 json</param>
        /// <param name="vol">输出包围体</param>
        /// <returns>true 表示解析到 box 或 sphere</returns>
        bool    parseBoundingVolume(const nlohmann::json& j,LocalVolume& vol)
        {
            auto    itr =   j.find("boundingVolume");
            if (itr == j.end() || !itr->is_object())
                return  false;
            auto    box =   itr->find("box");
            if (box != itr->end() && box->is_array() && box->size() == 12)
            {
                vol.type    =   1;
                for (int i = 0; i < 3; ++i)
                    vol.center[i]   =   (*box)[i].get<double>();
                for (int a = 0; a < 3; ++a)
                {
                    for (int i = 0; i < 3; ++i)
                        vol.axis[a][i]  =   (*box)[3 + a * 3 + i].get<double>();
                }
                return  true;
            }
            auto    sphere  =   itr->find("sphere");
            if (sphere != itr->end() && sphere->is_array() && sphere->size() == 4)
            {
                vol.type    =   2;
                for (int i = 0; i < 3; ++i)
                    vol.center[i]   =   (*sphere)[i].get<double>();
                vol.radius  =   (*sphere)[3].get<double>();
                return  true;
            }
            /// region(经纬度/高程)不是本数据使用的形式:退回父瓦片包围盒
            return  false;
        }
        /// <summary>
        /// 把局部包围体变换到引擎世界并求轴对齐包围盒
        /// </summary>
        /// <param name="vol">局部包围体</param>
        /// <param name="worldNoWorldRot">不含 ENU→世界旋转的累积变换</param>
        /// <param name="out">输出世界 AABB</param>
        void    volumeToWorldBox(const LocalVolume& vol,const mat4r& worldNoWorldRot,aabb3dr& out)
        {
            /// ENU→引擎世界旋转矩阵: X=东, Y=天, Z=南
            mat4r   wm(real(1));
            wm[0]   =   real4(real(1),real(0),real(0),real(0));
            wm[1]   =   real4(real(0),real(0),real(-1),real(0));
            wm[2]   =   real4(real(0),real(1),real(0),real(0));
            wm[3]   =   real4(real(0),real(0),real(0),real(1));
            wm      =   wm * worldNoWorldRot;

            real3   mn(real(1e30));
            real3   mx(real(-1e30));
            auto    addPoint    =   [&](const real3& p)
            {
                real4   w   =   wm * real4(p,real(1));
                real3   q(w.x,w.y,w.z);
                mn  =   glm::min(mn,q);
                mx  =   glm::max(mx,q);
            };
            if (vol.type == 1)
            {
                for (int sx = -1; sx <= 1; sx += 2)
                {
                    for (int sy = -1; sy <= 1; sy += 2)
                    {
                        for (int sz = -1; sz <= 1; sz += 2)
                        {
                            real3   p(real(vol.center[0] + sx * vol.axis[0][0] + sy * vol.axis[1][0] + sz * vol.axis[2][0]),
                                      real(vol.center[1] + sx * vol.axis[0][1] + sy * vol.axis[1][1] + sz * vol.axis[2][1]),
                                      real(vol.center[2] + sx * vol.axis[0][2] + sy * vol.axis[1][2] + sz * vol.axis[2][2]));
                            addPoint(p);
                        }
                    }
                }
            }
            else if (vol.type == 2)
            {
                /// 用变换后三个基向量长度的最大值放大球半径, 得到保守 AABB
                real    scale   =   (std::max)({length(real3(wm[0])),length(real3(wm[1])),length(real3(wm[2]))});
                real4   wc      =   wm * real4(real(vol.center[0]),real(vol.center[1]),real(vol.center[2]),real(1));
                real    r       =   real(vol.radius) * scale;
                real3   center(wc.x,wc.y,wc.z);
                addPoint(center - real3(r));
                addPoint(center + real3(r));
            }
            else
            {
                out.setInfinite();
                return;
            }
            out.setExtents(mn,mx);
        }
        /// <summary>
        /// 拼接目录与相对 URI
        /// </summary>
        /// <param name="base">目录</param>
        /// <param name="uri">相对或绝对路径</param>
        /// <returns>完整路径</returns>
        String  joinPath(const String& base,const String& uri)
        {
            if (uri.empty())
                return  String();
            const   bool    absolute    =   (uri.size() > 1 && uri[1] == ':')
                                        ||  (!uri.empty() && (uri[0] == '/' || uri[0] == '\\'));
            if (absolute || base.empty())
                return  uri;
            String  result  =   base;
            if (result.back() != '/' && result.back() != '\\')
                result  +=  '/';
            return  result + uri;
        }
        /// <summary>
        /// 文件名(不含扩展名)
        /// </summary>
        /// <param name="file">文件路径</param>
        /// <returns>主干名</returns>
        String  stemOf(const String& file)
        {
            size_t  begin   =   file.find_last_of("/\\");
            begin   =   (begin == String::npos) ? 0 : begin + 1;
            size_t  end     =   file.find_last_of('.');
            if (end == String::npos || end < begin)
                end     =   file.size();
            return  file.substr(begin,end - begin);
        }
    }

    /// <summary>
    /// 读取器内部实现
    /// </summary>
    struct  FEFormatTilesReader::Impl
    {
        /// <summary>
        /// 瓦片静态信息
        /// </summary>
        struct  Entry
        {
            /// <summary>
            /// 内容文件绝对路径
            /// </summary>
            String      uri;
            /// <summary>
            /// 是否有内容
            /// </summary>
            bool        hasContent  =   false;
            /// <summary>
            /// 父下标
            /// </summary>
            uint32      parent  =   kInvalidIndex;
            /// <summary>
            /// 屏幕误差几何值
            /// </summary>
            double      geometricError  =   0.0;
            /// <summary>
            /// 瓦片局部变换(根瓦片已去掉 ECEF 平移)
            /// </summary>
            mat4r       local   =   mat4r(real(1));
            /// <summary>
            /// 累积到瓦片的变换(不含 ENU→世界旋转)
            /// </summary>
            mat4r       world   =   mat4r(real(1));
            /// <summary>
            /// 世界 AABB
            /// </summary>
            aabb3dr     worldBox;
        };
        /// <summary>
        /// 全部瓦片
        /// </summary>
        std::vector<Entry>      entries;
        /// <summary>
        /// 场景根节点(仅含 ENU→世界旋转)
        /// </summary>
        Node                    root;
        /// <summary>
        /// 瓦片专用工厂
        /// </summary>
        RFactory                factory;
        /// <summary>
        /// 全部瓦片世界包围盒
        /// </summary>
        aabb3dr                 bounds;
        /// <summary>
        /// LOD 调度器
        /// </summary>
        TilesLod                lod;
        /// <summary>
        /// 是否已构建
        /// </summary>
        bool                    built   =   false;
        /// <summary>
        /// 根 transform 的 ECEF 平移(仅记录, 用于地理参考)
        /// </summary>
        real3                   ecefAnchor  =   real3(real(0));
        /// <summary>
        /// 内容瓦片数
        /// </summary>
        uint32                  contentCount    =   0;
        /// <summary>
        /// 最大层级
        /// </summary>
        uint8                   maxDepth        =   0;
        /// <summary>
        /// 瓦片加载选项(默认值与旧行为一致)
        /// </summary>
        LoadOptions             options;
    };

    FEFormatTilesReader::FEFormatTilesReader(FEContext& ctx)
        :FEStreamReader(ctx)
        ,_impl(std::make_shared<Impl>())
    {}

    FEFormatTilesReader::FEFormatTilesReader(const FEFormatTilesReader& other)
        :FEStreamReader(other)
        ,_impl(other._impl)
    {}

    FEFormatTilesReader::~FEFormatTilesReader()
    {}

    void    FEFormatTilesReader::setLoadOptions(const LoadOptions& options)
    {
        if  (_impl->built)
        {
            LOG_WAR("3DTiles: setLoadOptions must be called before loading, ignored");
            return;
        }
        _impl->options  =   options;
    }

    Formats FEFormatTilesReader::formats() const
    {
        return  formatList();
    }

    Formats FEFormatTilesReader::formatList()
    {
        return  FETilesFormat::formats(UUIDOF(FEFormatTilesReader));
    }

    RFactory    FEFormatTilesReader::tilesFactory() const
    {
        return  _impl ? _impl->factory : RFactory();
    }

    aabb3dr     FEFormatTilesReader::bounds() const
    {
        return  _impl ? _impl->bounds : aabb3dr();
    }

    TilesLod    FEFormatTilesReader::lod() const
    {
        return  _impl ? _impl->lod : TilesLod();
    }

    Objects FEFormatTilesReader::readFiles(const Strings& files)
    {
        Objects result;
        for (auto& file : files)
        {
            if (isCanceled())
                break;
            FEReaderFile    reader(_ctx,file.c_str());
            if (!reader.isValid())
            {
                LOG_ERR("3DTiles: open tileset failed: %s",file.c_str());
                continue;
            }
            FEReaderHelper  helper(reader);
            Buffer          buffer  =   helper.read(_ctx);
            reader.close();
            if (buffer == nullptr)
            {
                LOG_ERR("3DTiles: read tileset failed: %s",file.c_str());
                continue;
            }
            String  text(reinterpret_cast<const char*>(buffer->data()),size_t(buffer->length()));
            String  baseDir =   FEFileSystem::filePath(file.c_str());
            Node    root    =   buildTileset(text,baseDir,stemOf(file),file);
            if (root != nullptr)
                result.emplace_back(root);
        }
        return  result;
    }

    Objects FEFormatTilesReader::readBuffers(const Buffers& buffers)
    {
        Objects result;
        for (auto& buffer : buffers)
        {
            if (isCanceled())
                break;
            if (buffer == nullptr)
                continue;
            String  text(reinterpret_cast<const char*>(buffer->data()),size_t(buffer->length()));
            Node    root    =   buildTileset(text,String(),"3dtiles",String());
            if (root != nullptr)
                result.emplace_back(root);
        }
        return  result;
    }

    Node    FEFormatTilesReader::buildTileset(  const String& text
                                             ,  const String& baseDir
                                             ,  const String& name
                                             ,  const String& sourceFile)
    {
        if (_impl->built)
        {
            LOG_ERR("3DTiles: reader already contains a tileset, create a new reader: %s",sourceFile.c_str());
            return  nullptr;
        }
        nlohmann::json  doc =   nlohmann::json::parse(text,nullptr,false);
        if (doc.is_discarded() || !doc.is_object())
        {
            LOG_ERR("3DTiles: invalid tileset json: %s",sourceFile.c_str());
            return  nullptr;
        }
        auto    rootItr   =   doc.find("root");
        if (rootItr == doc.end() || !rootItr->is_object())
        {
            LOG_ERR("3DTiles: tileset has no root tile: %s",sourceFile.c_str());
            return  nullptr;
        }
        setProgress(0.05f);

        /// 1. 创建场景根、专用工厂与调度器
        _impl->root =   new FENode(_ctx);
        _impl->root->setName(name);
        _impl->root->setLocalRotation(kWorldRot);

        _impl->factory  =   new FEFactoryTiles(_ctx);
        _impl->lod      =   new FETilesLod(_ctx);
        _impl->lod->setFactory(_impl->factory);
        _impl->lod->setRoot(_impl->root);
        /// 加载选项:未配置时保持默认(法线跳过、UV half),与旧流程相比仅精简顶点
        _impl->lod->setLoadOptions(   _impl->options._targetFormat
                                  ,   _impl->options._generateMipmaps
                                  ,   _impl->options._meshFingerprint
                                  ,   _impl->options._skipNormals
                                  ,   _impl->options._halfUV);

        /// 2. 递归构建瓦片(父瓦片必须先于子瓦片注册)
        std::function<uint32(const nlohmann::json&,uint32,const mat4r&,uint8,const aabb3dr&)> buildTile;

        buildTile   =   [&](const nlohmann::json& j,uint32 parentIndex,const mat4r& parentWorld,uint8 depth,const aabb3dr& parentBox) -> uint32
        {
            Impl::Entry entry;
            entry.parent    =   parentIndex;

            /// 1. 局部变换。根 transform 是"瓦片局部(ENU) → ECEF"的刚体变换:
            ///    重定位到根局部原点后, ECEF 平移与旋转都不再需要(ENU 由场景根的
            ///    B 旋转统一映射到引擎世界), 仅保留缩放。
            mat4r   local(real(1));
            const   bool    hasTransform    =   parseTransform(j,local);
            if (parentIndex == kInvalidIndex)
            {
                if (hasTransform)
                {
                    _impl->ecefAnchor   =   real3(local[3]);
                    real3   trans;
                    quatr   rot;
                    real3   scale;
                    decomposeMatrix(local,trans,rot,scale);
                    /// 根局部→ENU: E^T · R_root。锚点为 0 时(无实际 ECEF 平移)
                    /// 视为本地坐标, 直接使用单位矩阵。
                    mat4r   C(real(1));
                    if (length(_impl->ecefAnchor) > real(1))
                        C   =   ecefToEnuRotation(_impl->ecefAnchor) * quatToMat4(rot);
                    mat4r   S(real(1));
                    S[0][0] =   scale.x;
                    S[1][1] =   scale.y;
                    S[2][2] =   scale.z;
                    local   =   C * S;
                }
                local[3]    =   real4(real(0),real(0),real(0),real(1));
            }
            entry.local =   local;
            entry.world =   parentWorld * local;

            /// 2. 内容
            auto    contentItr  =   j.find("content");
            if (contentItr != j.end() && contentItr->is_object())
            {
                String  uri;
                auto    uriItr  =   contentItr->find("uri");
                if (uriItr != contentItr->end() && uriItr->is_string())
                    uri =   uriItr->get<String>();
                if (uri.empty())
                {
                    auto    urlItr  =   contentItr->find("url");
                    if (urlItr != contentItr->end() && urlItr->is_string())
                        uri =   urlItr->get<String>();
                }
                if (!uri.empty())
                {
                    entry.hasContent    =   true;
                    entry.uri           =   joinPath(baseDir,uri);
                    ++_impl->contentCount;
                }
            }

            /// 3. 几何误差
            auto    geItr   =   j.find("geometricError");
            if (geItr != j.end() && geItr->is_number())
                entry.geometricError    =   geItr->get<double>();

            /// 4. 世界包围盒
            LocalVolume volume;
            if (parseBoundingVolume(j,volume))
            {
                volumeToWorldBox(volume,entry.world,entry.worldBox);
            }
            else if (parentIndex != kInvalidIndex)
            {
                entry.worldBox  =   parentBox;
            }
            else
            {
                entry.worldBox.setInfinite();
            }
            if (entry.worldBox.isFinite())
                _impl->bounds.merge(entry.worldBox);

            /// 5. 不预建节点:缓存相对场景根的累积变换(含 glTF Y-up→Z-up 修正),
            ///    瓦片真正加载时再创建内容节点,卸载时销毁,节点数随内容回落
            real3   trans;
            quatr   rot;
            real3   scale;
            decomposeMatrix(entry.world * quatToMat4(kContentRot),trans,rot,scale);

            /// 6. 注册调度信息
            FETilesLod::NodeInfo    info;
            info.uri            =   entry.uri;
            info.hasContent     =   entry.hasContent;
            info.geometricError =   entry.geometricError;
            info.worldBox       =   entry.worldBox;
            info.center         =   real3((entry.worldBox.getMinimum() + entry.worldBox.getMaximum()) * real(0.5));
            info.radius         =   entry.worldBox.isFinite() ? length(entry.worldBox.getMaximum() - info.center) : real(0);
            info.parent         =   parentIndex;
            info.depth          =   depth;
            info.trans          =   trans;
            info.rot            =   rot;
            info.scale          =   scale;
            const   uint32  index   =   _impl->lod->addNode(info);

            _impl->entries.emplace_back(entry);
            _impl->maxDepth =   (std::max)(_impl->maxDepth,depth);

            /// 7. 子瓦片
            uint32s children;
            auto    childrenItr =   j.find("children");
            if (childrenItr != j.end() && childrenItr->is_array())
            {
                for (auto& child : *childrenItr)
                {
                    if (!child.is_object())
                        continue;
                    const   uint32  childIndex  =   buildTile(child,index,entry.world,
                                                              uint8(depth + 1),entry.worldBox);
                    if (childIndex != kInvalidIndex)
                        children.emplace_back(childIndex);
                }
            }
            _impl->lod->setChildren(index,children);
            return  index;
        };
        buildTile(*rootItr,kInvalidIndex,mat4r(real(1)),0,aabb3dr());
        if (_impl->entries.empty())
        {
            LOG_ERR("3DTiles: empty tile tree: %s",sourceFile.c_str());
            return  nullptr;
        }
        setProgress(0.45f);

        /// 3. 根瓦片同步加载, 保证首次显示与包围盒有效
        _impl->root->update();
        if (!_impl->lod->loadRootSync() && _impl->entries[0].hasContent)
        {
            LOG_WAR("3DTiles: root tile content not loaded: %s",sourceFile.c_str());
        }
        _impl->lod->start();
        _impl->built    =   true;

        /// 4. 挂到场景更新队列, 由主线程每帧调度
        FEScene*    scene   =   _ctx.scene();
        if (scene != nullptr)
        {
            QueueItems  items;
            QueueItem   item    =   new FEQueueItem();
            TilesLod    lod     =   _impl->lod;
            item->_runable  +=  [scene,lod]()
            {
                FETilesLod::attach(*scene,lod);
            };
            items.emplace_back(item);
            scene->postRunable(std::move(items));
        }
        else
        {
            LOG_WAR("3DTiles: no scene, LOD scheduling disabled");
        }

        /// 5. 统计日志(便于验证解析结果)
        const   auto&   mn  =   _impl->bounds.getMinimum();
        const   auto&   mx  =   _impl->bounds.getMaximum();
        LG_INF << "3DTiles: " << name
               << " tiles=" << uint32(_impl->entries.size())
               << " contents=" << _impl->contentCount
               << " depth=" << _impl->maxDepth
               << " anchorECEF=(" << std::fixed << std::setprecision(2)
               << _impl->ecefAnchor.x << ", " << _impl->ecefAnchor.y << ", " << _impl->ecefAnchor.z << ")"
               << " bounds=[" << mn.x << "," << mn.y << "," << mn.z << "]..["
               << mx.x << "," << mx.y << "," << mx.z << "]";
        setProgress(1.0f);
        return  _impl->root;
    }
}
