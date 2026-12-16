#include    "../../inc/gis/FEGisWorld.hpp"

#include    <algorithm>
#include    <cmath>
#include    <cstddef>
#include    <cstring>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/graphic/FECmdBuffer.h"
#include    "../../inc/graphic/FEGPUBuffer.h"
#include    "../../inc/graphic/FEConstUuid.h"
#include    "../../inc/image/FEImage.h"
#include    "../../inc/image/FEImageHelper.hpp"
#include    "../graphic/FETextureHelper.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 网格分段数:每边 16 段,17x17 顶点
        /// </summary>
        constexpr   int     kGridSegments   =   16;
        constexpr   int     kGridVertices   =   kGridSegments + 1;
        /// <summary>
        /// 单级瓦片的屏幕像素阈值:超过则继续细分(与 256 像素瓦片纹理匹配)
        /// </summary>
        constexpr   real  kSplitPixels    =   256.0;
        /// <summary>
        /// 网格顶点:uv + 裙边标记
        /// </summary>
        struct  GisGridVertex
        {
            float   _u      =   0.0f;
            float   _v      =   0.0f;
            float   _skirt  =   0.0f;
        };
    }

    FEGisWorld::FEGisWorld(FEContext& ctx)
        : _ctx(ctx)
    {}

    FEGisWorld::~FEGisWorld()
    {
        destroy();
    }

    void    FEGisWorld::destroy()
    {
        if (!_alive && _entries.empty())
            return;
        _alive      =   false;
        _draws.clear();
        _visible.clear();
        _queue.clear();
        _pending.clear();
        _negative.clear();
        _hasImage.clear();
        _hasDem.clear();
        _entries.clear();
        _retired.clear();
        _pipeline    =   nullptr;
        _gridVbo     =   nullptr;
        _gridIbo     =   nullptr;
        _whiteTexture=   nullptr;
        _zeroDem     =   nullptr;
        _imageSource.reset();
        _demSource.reset();
        _gridIndexCount =   0;
        LOG_INF("gis: world destroyed");
    }

    bool    FEGisWorld::open(const String& fileName)
    {
        String error;
        if (!gisLoadConfig(_ctx,fileName,_config,error))
        {
            _error  =   error;
            LOG_ERR("gis: %s",error.c_str());
            return  false;
        }

        /// ===== P0:打开数据源并打印级别范围 =====
        for (const auto& layer : _config._layers)
        {
            if (layer._type == "image")
            {
                if (_imageSource != nullptr)
                    continue;
                String msg;
                _imageSource    =   gisCreateFepkSource(_ctx,layer._source,msg);
                if (_imageSource == nullptr)
                {
                    _error  =   "image layer failed: " + msg;
                    LOG_ERR("gis: image layer failed: %s",msg.c_str());
                    return  false;
                }
            }
            else if (layer._type == "dem")
            {
                if (_demSource != nullptr)
                    continue;
                String msg;
                _demSource  =   gisCreateTerrainSource(_ctx,layer._source,msg);
                if (_demSource == nullptr)
                    LOG_WAR("gis: dem layer failed: %s (fallback to flat)",msg.c_str());
                _heightScale    =   layer._heightScale;
                _heightBias     =   layer._heightBias;
            }
        }
        if (_imageSource == nullptr)
        {
            _error  =   "no image source available";
            LOG_ERR("gis: no image source available");
            return  false;
        }

        /// 可见级别上限:影像与 DEM 的最大级别取大者(DEM 通常比影像更深)
        int imageMax    =   _imageSource->maxLevel();
        int demMax      =   _demSource != nullptr ? _demSource->maxLevel() : imageMax;
        int dataMax     =   std::max(imageMax,demMax);
        _levelCap       =   std::min({ _config._view._maxLevel,dataMax,15 });
        _levelCap       =   std::max(_levelCap,_config._view._minLevel);
        LOG_INF("gis: levels image=[%d,%d] dem=[%d,%d] cap=%d"
                ,_imageSource->minLevel(),imageMax
                ,_demSource != nullptr ? _demSource->minLevel() : -1,demMax
                ,_levelCap);

        /// 世界原点固定在 home 地表,保证局部坐标精度
        const   real  lonRad  =   _config._view._home.x * PI / 180.0;
        const   real  latRad  =   _config._view._home.y * PI / 180.0;
        _origin     =   GisGeo::lonLatHeightToEcef(lonRad,latRad,0.0);

        /// 贴地网格开关
        _drawGrid   =   _config._drape._mode ==   "terrain";

        if (!createSharedResources())
        {
            if (_error.empty())
                _error  =   "create shared gpu resources failed";
            LOG_ERR("gis: create shared gpu resources failed (%s)",_error.c_str());
            return  false;
        }

        /// 管线由场景在初始化时按 data/pipeline/gis.xml 加载(名称后缀为图元枚举名)
        if (!_ctx.device().pipelines().query("gis/TRIANGLES",_pipeline) || _pipeline == nullptr)
        {
            _error  =   "pipeline 'gis/TRIANGLES' not found";
            LOG_ERR("gis: pipeline 'gis/TRIANGLES' not found (check data/pipeline/gis.xml)");
            return  false;
        }

        setupCamera();
        _alive  =   true;
        _frame  =   0;
        LOG_INF("gis: world ready, drawGrid=%d",int(_drawGrid));
        return  true;
    }

    bool    FEGisWorld::createSharedResources()
    {
        /// ===== 共享单位网格 + 四边裙边 =====
        std::vector<GisGridVertex>  vertices;
        vertices.reserve(size_t(kGridVertices * kGridVertices + kGridVertices * 4));
        for (int y = 0; y <= kGridSegments; ++y)
        {
            for (int x = 0; x <= kGridSegments; ++x)
            {
                GisGridVertex   v;
                v._u    =   float(x) / float(kGridSegments);
                v._v    =   float(y) / float(kGridSegments);
                v._skirt=   0.0f;
                vertices.push_back(v);
            }
        }
        /// 网格索引
        std::vector<uint16>   indices;
        indices.reserve(size_t(kGridSegments * kGridSegments * 6 + kGridSegments * 4 * 6));
        for (int y = 0; y < kGridSegments; ++y)
        {
            for (int x = 0; x < kGridSegments; ++x)
            {
                const   uint16    i0  =   uint16(y * kGridVertices + x);
                const   uint16    i1  =   uint16(i0 + 1);
                const   uint16    i2  =   uint16(i0 + kGridVertices);
                const   uint16    i3  =   uint16(i2 + 1);
                /// 朝向球外侧绕序:du(东) x dv(南) = -up,故按 (i0,i2,i1) 反向
                indices.push_back(i0); indices.push_back(i2); indices.push_back(i1);
                indices.push_back(i1); indices.push_back(i2); indices.push_back(i3);
            }
        }
        /// 四条边各生成一圈裙边,消除相邻级别之间的裂缝
        auto    addEdge     =   [&](const int edge[kGridVertices][2])
        {
            uint16    dup[kGridVertices];
            for (int i = 0; i < kGridVertices; ++i)
            {
                GisGridVertex   v;
                v._u    =   float(edge[i][0]) / float(kGridSegments);
                v._v    =   float(edge[i][1]) / float(kGridSegments);
                v._skirt=   1.0f;
                dup[i]  =   uint16(vertices.size());
                vertices.push_back(v);
            }
            for (int i = 0; i < kGridSegments; ++i)
            {
                const   uint16    base    =   uint16(edge[i][1] * kGridVertices + edge[i][0]);
                const   uint16    baseNext=   uint16(edge[i + 1][1] * kGridVertices + edge[i + 1][0]);
                indices.push_back(base);     indices.push_back(baseNext); indices.push_back(dup[i]);
                indices.push_back(baseNext); indices.push_back(dup[i + 1]);indices.push_back(dup[i]);
            }
        };
        int     north   [kGridVertices][2];
        int     south   [kGridVertices][2];
        int     west    [kGridVertices][2];
        int     east    [kGridVertices][2];
        for (int i = 0; i < kGridVertices; ++i)
        {
            north[i][0] =   i;              north[i][1] =   0;
            south[i][0] =   i;              south[i][1] =   kGridSegments;
            west [i][0] =   0;              west [i][1] =   i;
            east [i][0] =   kGridSegments;  east [i][1] =   i;
        }
        addEdge(north);
        addEdge(south);
        addEdge(west);
        addEdge(east);

        _gridIndexCount =   uint(indices.size());

        auto    device  =   &_ctx.device();
        _gridVbo    =   device->createVBO();
        if (_gridVbo == nullptr)
        {
            _error  =   "createVBO returned null";
            return  false;
        }
        {
            FEGPUBuffer::CreateInfo ci;
            ci._length      =   uint64(vertices.size() * sizeof(GisGridVertex));
            ci._memUsages   =   HOST_VISIBLE_BIT;
            ci._bufUsages   =   VERTEX_BUFFER_BIT;
            if (!_gridVbo->create(ci))
            {
                _error  =   "grid vbo create failed";
                return  false;
            }
        }
        if (_gridVbo->update(vertices.data(),uint64(vertices.size() * sizeof(GisGridVertex)),0) != FEResult::ER_SUCCESS)
        {
            _error  =   "grid vbo update failed";
            return  false;
        }

        _gridIbo    =   device->createIBO();
        if (_gridIbo == nullptr)
        {
            _error  =   "createIBO returned null";
            return  false;
        }
        {
            FEGPUBuffer::CreateInfo ci;
            ci._length      =   uint64(indices.size() * sizeof(uint16));
            ci._memUsages   =   HOST_VISIBLE_BIT;
            ci._bufUsages   =   INDEX_BUFFER_BIT;
            if (!_gridIbo->create(ci))
            {
                _error  =   "grid ibo create failed";
                return  false;
            }
        }
        if (_gridIbo->update(indices.data(),uint64(indices.size() * sizeof(uint16)),0) != FEResult::ER_SUCCESS)
        {
            _error  =   "grid ibo update failed";
            return  false;
        }

        /// 占位纹理:白色影像与零高程
        const   uint8   white[4]    =   { 255,255,255,255 };
        _whiteTexture   =   createSolidTexture(white,FMT_R8G8B8A8_UNORM);
        if (_whiteTexture == nullptr)
        {
            _error  =   "white texture create failed";
            return  false;
        }
        std::vector<float>  zero(1,0.0f);
        _zeroDem        =   createDemTexture(1,zero);
        if (_zeroDem == nullptr)
        {
            _error  =   "zero dem texture create failed";
            return  false;
        }
        return  true;
    }

    TexPtr  FEGisWorld::createSolidTexture(const uint8 rgba[4],FEFormat fmt)
    {
        ImagePtr    image   =   new FEImage(_ctx,1,1,fmt);
        if (image == nullptr)
            return  nullptr;
        uint8*      pixels  =   image->pixel(0,0);
        if (pixels == nullptr)
            return  nullptr;
        pixels[0]   =   rgba[0];
        pixels[1]   =   rgba[1];
        pixels[2]   =   rgba[2];
        pixels[3]   =   rgba[3];
        return  FETextureHelper::create(_ctx,*image,FILTER_LINEAR,FILTER_LINEAR,ADDRESS_CLAMP_TO_EDGE);
    }

    TexPtr  FEGisWorld::createDemTexture(int32 edge,const std::vector<float>& heights)
    {
        if (edge <= 0 || heights.size() < size_t(edge * edge))
            return  nullptr;
        ImagePtr    image   =   new FEImage(_ctx,uint32(edge),uint32(edge),FMT_R32_FLOAT);
        if (image == nullptr)
            return  nullptr;
        uint8*      pixels  =   image->pixel(0,0);
        if (pixels == nullptr)
            return  nullptr;
        memcpy(pixels,heights.data(),size_t(edge * edge) * sizeof(float));
        return  FETextureHelper::create(_ctx,*image,FILTER_LINEAR,FILTER_LINEAR,ADDRESS_CLAMP_TO_EDGE);
    }

    void    FEGisWorld::setupCamera()
    {
        FEScene*    scene   =   _ctx.scene();
        if (scene == nullptr)
            return;
        Camera      camera  =   scene->camera();
        if (camera == nullptr)
            return;

        const   real  lonRad  =   _config._view._home.x * PI / 180.0;
        const   real  latRad  =   _config._view._home.y * PI / 180.0;
        const   real  height  =   std::max(_config._view._home.z,10.0);

        /// origin 就是 home 地表,局部空间的 target 为原点
        const   real3   up      =   _origin;
        const   real3   upDir   =   normalize(up);
        const   real3   north   =   GisGeo::lonLatHeightToEcef(lonRad,latRad + 1e-5,0.0) - _origin;
        const   real3   northDir=   normalize(north);

        real3   dir;
        if (_config._view._mode == "2d")
        {
            dir     =   upDir;
            camera->setUp(northDir);
        }
        else if (_config._view._mode == "25d")
        {
            dir     =   normalize(upDir * 0.75 - northDir * 0.66);
            camera->setUp(normalize(dir * -1.0 + upDir * 0.5));
        }
        else
        {
            dir     =   normalize(upDir * 0.55 - northDir * 0.84);
            camera->setUp(normalize(upDir * 0.8 - dir * dot(upDir,dir)));
        }

        camera->setEye(dir * height);
        camera->setTarget(real3(0.0));
        /// 近远裁剪面按视距自适应:固定 near=10/far=1e8 会让 1e7 量级的地形
        /// 全部落在 z≈1,和清屏深度相等,深度测试全部失败导致地形不可见
        const   real  nearPlane   =   std::max(1.0,height * 0.01);
        const   real  farPlane    =   height + 2.5 * WGS_84_RADIUS_EQUATOR;
        camera->setNear(nearPlane);
        camera->setFar(farPlane);
        camera->update();
        LOG_INF("gis: camera mode=%s eye=(%f,%f,%f) origin=(%f,%f,%f)"
                ,_config._view._mode.c_str()
                ,camera->getEye().x,camera->getEye().y,camera->getEye().z
                ,_origin.x,_origin.y,_origin.z);
    }

    bool    FEGisWorld::sourceHas(FEGisTileSource* source,const GisTileId& id)
    {
        if (source == nullptr)
            return  false;
        HasCache&   cache   =   source == _imageSource.get() ? _hasImage : _hasDem;
        auto        it      =   cache.find(id);
        if (it != cache.end())
            return  it->second != 0;
        const   bool    exists  =   source->hasTile(id);
        cache[id]   =   exists ? 1 : 0;
        return  exists;
    }

    bool    FEGisWorld::hasChildData(const GisTileId& id)
    {
        if (int32(id._z) >= _levelCap)
            return  false;
        const   GisTileId   childBase(0,0,id._z + 1);
        for (int dy = 0; dy < 2; ++dy)
        {
            for (int dx = 0; dx < 2; ++dx)
            {
                const   GisTileId   child(id._x * 2 + dx,id._y * 2 + dy,childBase._z);
                if (sourceHas(_imageSource.get(),child) || sourceHas(_demSource.get(),child))
                    return  true;
            }
        }
        return  false;
    }

    bool    FEGisWorld::childrenReady(const GisTileId& id)
    {
        for (int dy = 0; dy < 2; ++dy)
        {
            for (int dx = 0; dx < 2; ++dx)
            {
                const   GisTileId   child(id._x * 2 + dx,id._y * 2 + dy,id._z + 1);
                if (ensureEntry(child) == nullptr)
                    return  false;
            }
        }
        return  true;
    }

    real  FEGisWorld::distanceTo(const GisTileId& id,const real3& eye) const
    {
        const   real3   center  =   GisGeo::tileCenterEcef(id);
        const   real3   delta   =   center - eye;
        return  std::sqrt(real(dot(delta,delta)));
    }

    void    FEGisWorld::buildFrustum(const mat4& vp)
    {
        /// 从列主序 vp 中取出四行,组合出 6 个裁剪平面(内部为 >=0)
        const   real  r0[4]   =   { vp[0][0],vp[1][0],vp[2][0],vp[3][0] };
        const   real  r1[4]   =   { vp[0][1],vp[1][1],vp[2][1],vp[3][1] };
        const   real  r2[4]   =   { vp[0][2],vp[1][2],vp[2][2],vp[3][2] };
        const   real  r3[4]   =   { vp[0][3],vp[1][3],vp[2][3],vp[3][3] };
        auto    setPlane    =   [&](int index,const real row[4],const real other[4],real sign)
        {
            real  p[4];
            for (int i = 0; i < 4; ++i)
                p[i]    =   row[i] + sign * other[i];
            const   real  len =   std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            const   real  inv =   len > 1e-12 ? 1.0 / len : 0.0;
            for (int i = 0; i < 4; ++i)
                _frustum[index][i]  =   p[i] * inv;
        };
        setPlane(0,r3,r0, 1.0);     ///< 左
        setPlane(1,r3,r0,-1.0);     ///< 右
        setPlane(2,r3,r1, 1.0);     ///< 下
        setPlane(3,r3,r1,-1.0);     ///< 上
        setPlane(4,r2,r2, 0.0);     ///< 近平面(z>=0)
        setPlane(5,r3,r2,-1.0);     ///< 远平面(z<=w)
    }

    bool    FEGisWorld::tileInFrustum(const GisTileId& id) const
    {
        const   real3   center  =   GisGeo::tileCenterEcef(id) - _origin;
        /// 包围球半径:弦长的一半再放宽,覆盖 DEM 高程与裙边
        const   real  radius  =   GisGeo::tileWorldSize(id._z) * 0.75 + 12000.0;
        for (int i = 0; i < 6; ++i)
        {
            const   real  d   =   _frustum[i][0] * real(center.x)
                                +   _frustum[i][1] * real(center.y)
                                +   _frustum[i][2] * real(center.z)
                                +   _frustum[i][3];
            if (d < -radius)
                return  false;
        }
        return  true;
    }

    void    FEGisWorld::traverse(const GisTileId& id,const real3& eye,IdList& out)
    {
        if (out.size() >= _maxDraws)
            return;
        /// 视锥外的节点整棵子树都不可能在屏幕上,直接剪掉
        if (!tileInFrustum(id))
            return;

        const   real  dist    =   std::max(distanceTo(id,eye),1.0);
        const   real  world   =   GisGeo::tileWorldSize(id._z);
        const   real  pixels  =   world / (2.0 * _tanHalfFov * dist) * _screenHeight;

        /// 子节点纹理未就绪时继续绘制当前节点(宁可粗一点,也不留空洞闪烁)
        if (pixels > kSplitPixels && hasChildData(id) && childrenReady(id))
        {
            const   int32   z   =   int32(id._z) + 1;
            for (int dy = 0; dy < 2; ++dy)
            {
                for (int dx = 0; dx < 2; ++dx)
                {
                    traverse(GisTileId(id._x * 2 + dx,id._y * 2 + dy,z),eye,out);
                    if (out.size() >= _maxDraws)
                        return;
                }
            }
            return;
        }
        out.push_back(id);
    }

    GisTileId   FEGisWorld::nearestDataId(FEGisTileSource* source,const GisTileId& id)
    {
        GisTileId   cur =   id;
        int         guard=  0;
        while (cur._z > 0 && !sourceHas(source,cur) && guard++ < 24)
        {
            cur._x  >>= 1;
            cur._y  >>= 1;
            --cur._z;
        }
        return  cur;
    }

    void    FEGisWorld::subUv(const GisTileId& node,const GisTileId& owner,float uv[4]) const
    {
        uv[0]   =   0.0f;
        uv[1]   =   0.0f;
        uv[2]   =   1.0f;
        uv[3]   =   1.0f;
        const   uint64  k   =   node._z - owner._z;
        if (k <= 0)
            return;
        const   uint64  span    =   uint64(1) << k;
        const   uint64  mask    =   span - 1;
        const   uint64  ox      =   node._x >> k;
        const   uint64  oy      =   node._y >> k;
        /// node 必须落在 owner 范围内
        if (ox != owner._x || oy != owner._y)
            return;
        uv[0]   =   float(node._x & mask) / float(span);
        uv[1]   =   float(node._y & mask) / float(span);
        uv[2]   =   1.0f / float(span);
        uv[3]   =   1.0f / float(span);
    }

    FEGisWorld::Entry*  FEGisWorld::findEntry(const GisTileId& id)
    {
        auto    it  =   _entries.find(id);
        if (it == _entries.end())
            return  nullptr;
        return  it->second.get();
    }

    FEGisWorld::Entry*  FEGisWorld::findImageEntry(const GisTileId& id,GisTileId& owner,int32 steps)
    {
        GisTileId   cur =   id;
        for (int i = 0; i <= steps; ++i)
        {
            Entry*  e   =   findEntry(cur);
            if (e != nullptr && e->_image != nullptr)
            {
                owner   =   cur;
                return  e;
            }
            if (cur._z == 0)
                break;
            cur._x  >>= 1;
            cur._y  >>= 1;
            --cur._z;
        }
        return  nullptr;
    }

    FEGisWorld::Entry*  FEGisWorld::findDemEntry(const GisTileId& id,GisTileId& owner,int32 steps)
    {
        GisTileId   cur =   id;
        for (int i = 0; i <= steps; ++i)
        {
            Entry*  e   =   findEntry(cur);
            if (e != nullptr && e->_dem != nullptr && e->_dem != _zeroDem)
            {
                owner   =   cur;
                return  e;
            }
            if (cur._z == 0)
                break;
            cur._x  >>= 1;
            cur._y  >>= 1;
            --cur._z;
        }
        return  nullptr;
    }

    bool    FEGisWorld::loadEntry(const GisTileId& id)
    {
        if (findEntry(id) != nullptr)
            return  true;
        _pending.erase(id);
        if (_negative.count(id) != 0)
            return  false;

        TexPtr  image   =   nullptr;
        TexPtr  dem     =   nullptr;
        size_t  imageBytes  =   0;
        int     demEdge     =   0;

        if (sourceHas(_imageSource.get(),id))
        {
            std::vector<uint8>    bytes;
            if (_imageSource->readTile(id,bytes) && !bytes.empty())
            {
                imageBytes  =   bytes.size();
                ImagePtr    img =   FEImageHelper::loadFromMemory(_ctx,bytes.data(),bytes.size());
                if (img != nullptr)
                {
                    image   =   FETextureHelper::create(_ctx,*img
                                ,FILTER_LINEAR,FILTER_LINEAR,ADDRESS_CLAMP_TO_EDGE);
                }
            }
        }
        if (sourceHas(_demSource.get(),id))
        {
            std::vector<uint8>    bytes;
            int                     edge    =   0;
            std::vector<float>      heights;
            if (_demSource->readTile(id,bytes)
                && gisDecodeTerrain(bytes,edge,heights,_heightScale,_heightBias))
            {
                demEdge =   edge;
                dem =   createDemTexture(edge,heights);
            }
        }
        if (image == nullptr && dem == nullptr)
        {
            _negative.insert(id);
            if (int32(id._z) < 20)
                ++_levelFails[id._z];
            /// 按级别失败过多时降低可加载深度,避免持续请求坏块
            if (int32(id._z) < 20 && _levelFails[id._z] > 16 && _levelCap > int32(id._z))
            {
                _levelCap   =   std::max(_config._view._minLevel,int32(id._z));
                LOG_WAR("gis: level %d repeatedly failed, cap=%d",int32(id._z),_levelCap);
            }
            return  false;
        }
        return  createEntry(id,image,dem);
    }

    bool    FEGisWorld::createEntry(const GisTileId& id,TexPtr image,TexPtr dem)
    {
        if (_pipeline == nullptr)
            return  false;
        auto    entry   =   std::make_shared<Entry>();
        entry->_image   =   image != nullptr ? image : _whiteTexture;
        entry->_dem     =   dem != nullptr ? dem : _zeroDem;
        entry->_lastUse =   _frame;
        subUv(id,id,entry->_imgUv);
        subUv(id,id,entry->_demUv);

        /// 每个可见节点持有自己的描述符集,避免命令录制期共享描述符被覆盖
        DSets   sets    =   _pipeline->createDSets();
        for (auto& set : sets)
        {
            set->setBinding(4,{ Object(entry->_image.get()) });
            set->setBinding(5,{ Object(entry->_dem.get()) });
            set->update();
        }
        entry->_sets    =   sets;
        _entries[id]    =   entry;
        return  true;
    }

    FEGisWorld::Entry*  FEGisWorld::ensureEntry(const GisTileId& id)
    {
        if (auto* existing = findEntry(id))
        {
            existing->_lastUse  =   _frame;
            /// 该节点自身影像缺失(例如 DEM 已就绪但影像瓦片不存在)时,
            /// 借用最近祖先的影像纹理,避免整块地形退化成白色占位
            if (existing->_image == _whiteTexture && _imageSource != nullptr)
            {
                const   GisTileId   owner   =   nearestDataId(_imageSource.get(),id);
                GisTileId           ownerId =   owner;
                Entry*              imgEntry=   (owner != id) ? findImageEntry(ownerId,ownerId,0) : nullptr;
                if (imgEntry != nullptr && imgEntry->_image != nullptr)
                {
                    existing->_image    =   imgEntry->_image;
                    subUv(id,owner,existing->_imgUv);
                    imgEntry->_lastUse  =   _frame;
                    for (auto& set : existing->_sets)
                    {
                        set->setBinding(4,{ Object(existing->_image.get()) });
                        set->update();
                    }
                }
            }
            /// 影像仍未就绪:当作不可绘制,让父节点继续顶替,避免整块地形变白
            if (existing->_image == _whiteTexture)
                return  nullptr;
            return  existing;
        }
        if (_negative.count(id) != 0)
            return  nullptr;

        /// 自身有数据且尚未加载 -> 等待加载队列
        GisTileId   imgOwner    =   nearestDataId(_imageSource.get(),id);
        const   bool imgHasData =   sourceHas(_imageSource.get(),imgOwner);

        GisTileId   demOwner    =   id;
        bool        demHasData  =   false;
        if (_demSource != nullptr)
        {
            demOwner    =   nearestDataId(_demSource.get(),id);
            demHasData  =   sourceHas(_demSource.get(),demOwner);
        }

        Entry*  imgEntry    =   nullptr;
        if (imgHasData)
        {
            imgEntry    =   findImageEntry(imgOwner,imgOwner,0);
            if (imgEntry == nullptr)
            {
                _pending.insert(imgOwner);
                _queue.push_back(imgOwner);
            }
        }
        Entry*  demEntry    =   nullptr;
        if (demHasData)
        {
            demEntry    =   findDemEntry(demOwner,demOwner,0);
            if (demEntry == nullptr)
            {
                _pending.insert(demOwner);
                _queue.push_back(demOwner);
            }
        }
        if ((imgHasData && imgEntry == nullptr) || (demHasData && demEntry == nullptr))
            return  nullptr;

        /// 纹理来源就绪,建立节点自己的条目(复用祖先纹理 + UV 子矩形)
        auto    entry       =   std::make_shared<Entry>();
        entry->_image       =   imgHasData ? imgEntry->_image : _whiteTexture;
        entry->_dem         =   demHasData ? demEntry->_dem : _zeroDem;
        entry->_lastUse     =   _frame;
        if (imgHasData)
        {
            subUv(id,imgOwner,entry->_imgUv);
            imgEntry->_lastUse  =   _frame;
        }
        else
        {
            entry->_imgUv[0] = 0.0f; entry->_imgUv[1] = 0.0f;
            entry->_imgUv[2] = 1.0f; entry->_imgUv[3] = 1.0f;
        }
        if (demHasData)
        {
            subUv(id,demOwner,entry->_demUv);
            demEntry->_lastUse  =   _frame;
        }
        else
        {
            entry->_demUv[0] = 0.0f; entry->_demUv[1] = 0.0f;
            entry->_demUv[2] = 1.0f; entry->_demUv[3] = 1.0f;
        }

        DSets   sets    =   _pipeline->createDSets();
        for (auto& set : sets)
        {
            set->setBinding(4,{ Object(entry->_image.get()) });
            set->setBinding(5,{ Object(entry->_dem.get()) });
            set->update();
        }
        entry->_sets    =   sets;
        Entry*  result  =   entry.get();
        _entries[id]    =   entry;
        return  result;
    }

    void    FEGisWorld::processQueue()
    {
        uint    budget  =   _loadBudget;
        while (budget > 0 && !_queue.empty())
        {
            const   GisTileId   id  =   _queue.front();
            _queue.erase(_queue.begin());
            if (_pending.count(id) == 0)
                continue;
            --budget;
            loadEntry(id);
            _pending.erase(id);
        }
        /// 每帧对不可用瓦片做一次负缓存,避免队列长期堆积
        if (_queue.size() > 4096)
            _queue.clear();
    }

    void    FEGisWorld::evict()
    {
        if (_entries.size() <= _cacheCapacity)
            return;
        std::vector<std::pair<uint64,GisTileId>>    idle;
        idle.reserve(_entries.size());
        for (const auto& item : _entries)
        {
            /// 粗级别瓦片数量很少但复用之字形频繁,常驻缓存不参与淘汰,
            /// 保证拉远或快速平移时能立刻回退,不会出现空洞
            if (int32(item.first._z) <= 4)
                continue;
            if (item.second->_lastUse < _frame)
                idle.emplace_back(item.second->_lastUse,item.first);
        }
        std::sort(idle.begin(),idle.end()
                 ,[](const auto& a,const auto& b) { return a.first < b.first; });
        size_t  remove  =   _entries.size() - _cacheCapacity;
        for (const auto& item : idle)
        {
            if (remove == 0)
                break;
            auto    it  =   _entries.find(item.second);
            if (it == _entries.end())
                continue;
            /// 只从索引里摘掉,资源延迟几帧再释放,避免与在途命令缓冲冲突
            _retired.emplace_back(_frame,it->second);
            _entries.erase(it);
            --remove;
        }
    }

    void    FEGisWorld::purgeRetired()
    {
        constexpr   uint64  kRetireFrames   =   4;
        size_t  keep    =   0;
        for (size_t i = 0; i < _retired.size(); ++i)
        {
            if (_frame - _retired[i].first >= kRetireFrames)
                continue;
            if (keep != i)
                _retired[keep]  =   std::move(_retired[i]);
            ++keep;
        }
        _retired.resize(keep);
    }

    void    FEGisWorld::update()
    {
        if (!_alive)
            return;
        ++_frame;
        purgeRetired();
        _queue.clear();
        _pending.clear();
        _visible.clear();
        _draws.clear();

        FEScene*    scene   =   _ctx.scene();
        Camera      camera  =   scene != nullptr ? scene->camera() : nullptr;
        if (camera == nullptr)
            return;
        /// 场景会把远裁剪面压到工厂包围盒视距,球面地形需要按地平线距离设置裁剪面;
        /// 远面取“相机到地平线”的距离,保证深度精度,避免缩放时 z-fighting 闪烁
        const   real  eyeDist     =   std::max(real(length(camera->getEye())),1.0);
        const   real  horizon     =   std::sqrt(eyeDist * eyeDist + 2.0 * WGS_84_RADIUS_EQUATOR * eyeDist);
        camera->setNear(std::max(1.0,eyeDist * 0.01));
        camera->setFar(horizon * 1.15 + 5000.0);
        camera->update();
        {
            const   mat4    matVp   =   mat4(camera->getProject() * camera->getView());
            buildFrustum(matVp);
        }
        /// 缓存放缩相关参数,避免遍历每个节点时反复查询场景
        _tanHalfFov     =   std::tan(real(camera->getFov()) * 0.5);
        _screenHeight   =   scene != nullptr ? std::max(real(scene->renderSize().y),1.0) : 1080.0;
        const   real3   eyeEcef =   _origin + camera->getEye();

        /// 从级别 0 的两块根瓦片开始遍历
        const   int     rootY   =   0;
        for (int x = 0; x < 2; ++x)
            traverse(GisTileId(x,rootY,0),eyeEcef,_visible);

        /// 依赖纹理入队 + 建立可绘制条目
        _draws.reserve(_visible.size());
        for (const auto& id : _visible)
        {
            Entry*  entry   =   ensureEntry(id);
            if (entry == nullptr)
                continue;
            DrawItem    item;
            item._id        =   id;
            item._entry     =   entry;
            memcpy(item._imgUv,entry->_imgUv,sizeof(item._imgUv));
            memcpy(item._demUv,entry->_demUv,sizeof(item._demUv));
            _draws.push_back(item);
        }

        /// 按帧预算加载缺失瓦片(父节点仍在顶替,因此不能只看 _draws 是否补齐)
        processQueue();

        evict();
    }

    void    FEGisWorld::render(FECmdBuffer& cmd)
    {
        if (!_alive || _pipeline == nullptr || _gridVbo == nullptr || _gridIbo == nullptr)
            return;
        FEScene*    scene   =   _ctx.scene();
        if (scene == nullptr)
            return;
        const   uint2   size    =   scene->renderSize();
        if (size.x == 0 || size.y == 0)
            return;

        FECmdBuffer::Viewport   vp  =   { 0.0f,0.0f,float(size.x),float(size.y),0.0f,1.0f };
        cmd.setViewport(0,1,&vp);
        RectU32 scissor(0,0,size.x,size.y);
        cmd.setScissor(0,1,&scissor);

        cmd.bindPipeline(_pipeline);
        cmd.setPrimitiveTopology(PRI_TRIANGLES);
        /// 地形双面渲染:球面网格绕序与相机侧别都会变化,剔除会出月牙
        cmd.setCullMode(CM_NULL);
        cmd.setDepthTest(true);
        cmd.bindVBO(0,_gridVbo,0);
        cmd.bindIBO(_gridIbo,0,INDEX_UINT16);

        Camera  camera  =   scene->camera();
        /// 相机矩阵随推送常量下发:引擎全局相机 UBO 会被天空烘焙等趟改写,
        /// 这里每帧取主相机直接塞进推送常量,避免共享 UBO 冲突
        PushConstants   cameraPc    =   {};
        if (camera != nullptr)
        {
            mat4    matVp   =   mat4(camera->getProject() * camera->getView());
            memcpy(cameraPc._vp,&matVp,sizeof(cameraPc._vp));
        }

        /// 顶点阶段需要完整推送常量(含相机矩阵);片元需要的原点/参数/经纬度
        /// 全部由顶点阶段用 varying 传出,因此推送常量只下发给顶点阶段
        const   uint32  vertexStage =   uint32(ST_VERTEX_BIT);
        const   float   skirtDepth  =   600.0f;
        float           gridWidth   =   0.0f;
        if (_drawGrid)
        {
            /// 网格间距随视点高度自适应:球体视角用大间隔,近地用小间隔
            const   real  h   =   camera != nullptr ? length(camera->getEye()) : 1.0e7;
            if (h > 2.0e6)          gridWidth   =   30.0f;
            else if (h > 5.0e5)     gridWidth   =   10.0f;
            else if (h > 1.0e5)     gridWidth   =   2.0f;
            else if (h > 2.0e4)     gridWidth   =   0.5f;
            else if (h > 5.0e3)     gridWidth   =   0.1f;
            else                    gridWidth   =   0.02f;
        }
        const   float   drapeOffset =   float(_config._drape._offset);

        for (const auto& item : _draws)
        {
            Entry*  entry   =   item._entry;
            if (entry == nullptr || entry->_sets.empty())
                continue;

            PushConstants   pc  =   {};
            real  lon0    =   0.0;
            real  lat0    =   0.0;
            real  dLon    =   0.0;
            real  dLat    =   0.0;
            GisGeo::tileRect(item._id,lon0,lat0,dLon,dLat);
            pc._rect[0]     =   float(lon0);
            pc._rect[1]     =   float(lat0);
            pc._rect[2]     =   float(dLon);
            pc._rect[3]     =   float(dLat);
            memcpy(pc._imgUv,item._imgUv,sizeof(pc._imgUv));
            memcpy(pc._demUv,item._demUv,sizeof(pc._demUv));
            pc._origin[0]   =   float(_origin.x);
            pc._origin[1]   =   float(_origin.y);
            pc._origin[2]   =   float(_origin.z);
            pc._origin[3]   =   1.0f;
            pc._params[0]   =   drapeOffset;
            pc._params[1]   =   skirtDepth;
            pc._params[2]   =   gridWidth;
            pc._params[3]   =   0.0f;
            memcpy(pc._vp,cameraPc._vp,sizeof(pc._vp));

            cmd.bindDescriptors({ PL_GRAPIC,_pipeline->nativeLayout(),0,entry->_sets });
            cmd.pushConstants(_pipeline.get(),vertexStage,0,uint32(sizeof(pc)),&pc);
            cmd.drawIndex(0,_gridIndexCount,0,0,1);
        }
    }
}
