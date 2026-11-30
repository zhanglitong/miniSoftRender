#pragma     once
#include    "../../FEStreamReader.hpp"
#include    "../../FEProperty.hpp"
#include    "../../FEEncoding.hpp"
#include    "../../FEReaderHelper.hpp"
#include    "../../node/FENode.hpp"
#include    "../../mesh/FEMeshBuilder.hpp"
#include    "../../material/FEMaterialV3C4.hpp"
#include    "../../material/FEMaterialV3N3C4.hpp"
#include    "../../material/FEMaterialPoint565.hpp"
#include    "../../geometry/detail/FEEarcut.hpp"
#include    "../FEScanFrame.hpp"
#include    "FESHPFormat.hpp"
#include    "shapelib/shapefil.h"
#include    <algorithm>
#include    <cctype>
#include    <cmath>
#include    <cstdio>
#include    <cstdlib>
#include    <cstring>
#include    <filesystem>
#include    <limits>
#include    <map>
#include    <string>
#include    <vector>

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatSHPReader,"{B3E61A57-2C8D-4F09-9A14-7D6C0E5B2F81}");

    /// <summary>
    /// ESRI Shapefile 读取器(.shp + .dbf + .prj + .cpg)。
    /// 解析层复用 shapelib(shpopen.c/dbfopen.c)，通过自定义 SAHooks
    /// 支持磁盘文件与资源包内存读取(统一在内存中合成 .shx)。
    /// - .shp: 记录几何(Point/PointZ/PointM、MultiPoint(Z/M)、
    ///   PolyLine(Z/M)、Polygon(Z/M)); Null 记录跳过;
    /// - .dbf: 字段表与记录，按列附加到根节点的 FEProperty
    ///   (数值字段存 reals，字符/日期/逻辑字段存 Strings);
    /// - .prj: 解析 WKT，取出投影单位换算系数(如英尺→米);
    ///   经纬度(仅 GEOGCS)不做投影转换，只告警并按原值显示;
    /// - .cpg: 指定 DBF 文本代码页，缺省 936(GBK)。
    /// 几何输出:
    /// - 面要素用 FEEarcut 三角化(按环包含关系区分外环/洞)，作为填充网格;
    /// - 按属性挤出立体建筑(参考 CELLShapeFile::loadToBuilding):
    ///   floor*3 为基础高度，height 非 0 覆盖，STORY 字段兜底;
    ///   顶面为三角化后的屋顶，四周生成侧墙(带法线，受光材质)，无高度时平铺;
    /// - 折线与面轮廓输出为线段网格(挤出时轮廓画在屋顶);
    /// - 点要素以 RGB565 紧凑点格式绘制。
    /// 坐标系:
    /// - .prj 单位换算后为工程坐标(米、Z-up)，经 FEScanFrame 换算到引擎坐标(米、Y-up);
    /// - 网格顶点相对节点包围盒中心，根节点平移为换算后的绝对位置(大坐标精度)。
    /// </summary>
    class   FEFormatSHPReader :public FEStreamReader
    {
    protected:
        /// <summary>
        /// 单个图层记录(几何)
        /// </summary>
        struct  Feature
        {
            uint32              type    =   0;
            /// .shp 记录序号(与 .dbf 记录一一对应，用于取属性高度)
            uint32              record  =   0;
            /// 每个 part 的起始下标，末尾追加点总数作为哨兵
            std::vector<uint32> parts;
            /// 原始坐标(单位换算前)
            std::vector<double> xs;
            std::vector<double> ys;
            std::vector<double> zs;
        };
        /// <summary>
        /// .shp 解析结果
        /// </summary>
        struct  SHPData
        {
            uint32              shapeType   =   0;
            std::vector<Feature> features;
        };
        /// <summary>
        /// .dbf 单列(列式存储)
        /// </summary>
        struct  DbfColumn
        {
            String      name;
            char        type    =   'C';
            bool        numeric =   false;
            uint32      length  =   0;
            reals       numbers;
            Strings     texts;
        };
        /// <summary>
        /// .dbf 解析结果
        /// </summary>
        struct  DbfData
        {
            std::vector<DbfCohttp://[2409:8a62:1e0:f270:2bab:140a:8a13:9391]:5080umn>  columns;
            uint32                  recordCount =   0;
        };
        /// <summary>
        /// 面要素的环(用于外环/洞分组)
        /// </summary>
        struct  RingInfo
        {
            uint32  begin   =   0;
            uint32  end     =   0;
            double  area    =   0.0;
            int32   parent  =   -1;
            int32   depth   =   0;
        };
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatSHPReader)
    public:
        FEFormatSHPReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        FEFormatSHPReader(const FEFormatSHPReader& other)
            :FEStreamReader(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 从磁盘读取 .shp 及其伴随文件
        /// </summary>
        virtual Objects readFiles(const Strings& files) override
        {
            Objects result;
            for (size_t i = 0; i < files.size(); ++i)
            {
                if (isCanceled())
                    break;
                Node    root    =   readOne(files[i]);
                if (root != nullptr)
                    result.emplace_back(root);
                setProgress(real(i + 1) / real(files.size()));
            }
            setProgress(1.0);
            return  result;
        }
        /// <summary>
        /// 内存模式:只有 .shp 几何，不含 .dbf/.prj 伴随信息
        /// </summary>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            Objects result;
            for (auto& buffer : buffers)
            {
                if (buffer == nullptr || isCanceled())
                    continue;
                SHPData data;
                if (!parseShp(buffer->data(),buffer->length(),data))
                {
                    LOG_ERR("SHP: invalid shapefile buffer");
                    continue;
                }
                Node    root    =   build(data,"shp",1.0,nullptr);
                if (root != nullptr)
                    result.emplace_back(root);
            }
            setProgress(1.0);
            return  result;
        }
    public:
        static  Formats formatList()
        {
            return  FESHPFormat::formats(UUIDOF(FEFormatSHPReader));
        }
    protected:
        /// <summary>
        /// 读取单个 .shp(含 .dbf/.prj/.cpg)并构建节点
        /// </summary>
        Node    readOne(const String& file)
        {
            uint8s  bytes;
            if (!readBytes(file,bytes))
            {
                LOG_ERR("SHP: open file failed: %s",file.c_str());
                return  nullptr;
            }
            SHPData data;
            if (!parseShp(bytes.data(),bytes.size(),data))
            {
                LOG_ERR("SHP: parse failed: %s",file.c_str());
                return  nullptr;
            }
            bytes   =   uint8s();

            /// 伴随文件:代码页 → 坐标系 → 属性表
            uint32          codePage    =   936;
            String          text;
            if (readSidecarText(file,".cpg",text))
            {
                String  upper   =   text;
                std::transform(upper.begin(),upper.end(),upper.begin(),
                               [](unsigned char c) {   return  char(std::toupper(c));   });
                if (upper.find("UTF") != String::npos)
                    codePage    =   65001;
                else
                {
                    const   int cp  =   std::atoi(text.c_str());
                    if (cp > 0)
                        codePage    =   uint32(cp);
                }
            }

            double          unit        =   1.0;
            bool            geographic  =   false;
            if (readSidecarText(file,".prj",text))
            {
                unit    =   parsePrj(text,geographic);
                if (geographic)
                {
                    LOG_WAR("SHP: %s 是经纬度坐标,未做投影转换",file.c_str());
                }
                else if (unit != 1.0)
                {
                    LOG_INF("SHP: %s 单位换算系数 %.12f",file.c_str(),unit);
                }
            }

            DbfData         dbf;
            uint8s          dbfBytes;
            if (readSidecarBytes(file,".dbf",dbfBytes))
                parseDbf(dbfBytes.data(),dbfBytes.size(),codePage,dbf);

            const   String  name    =   std::filesystem::path(file).stem().string();
            Node            root    =   build(data,name,unit,dbf.columns.empty() ? nullptr : &dbf);
            if (root == nullptr)
            {
                LOG_ERR("SHP: no renderable geometry: %s",file.c_str());
                return  nullptr;
            }
            LOG_INF("SHP: %s 要素 %zu,属性列 %zu",file.c_str(),
                    data.features.size(),dbf.columns.size());
            return  root;
        }
        /// <summary>
        /// 由解析结果构建节点树(填充/线段/点云三个子节点)
        /// </summary>
        Node    build(const SHPData& data,const String& name,double unit,const DbfData* dbf)
        {
            /// 1. 高度:按属性逐要素计算，找不到可用字段时全为 0(平面绘制)
            String                      heightField;
            const   std::vector<double> heights =   selectHeights(dbf,data.features,heightField);

            /// 2. 计算整体包围盒(单位换算后，工程坐标、米；有高度时含屋顶)
            double  minv[3] =   {std::numeric_limits<double>::max(),
                                 std::numeric_limits<double>::max(),
                                 std::numeric_limits<double>::max()};
            double  maxv[3] =   {-std::numeric_limits<double>::max(),
                                 -std::numeric_limits<double>::max(),
                                 -std::numeric_limits<double>::max()};
            bool    hasBox  =   false;
            for (const auto& f : data.features)
            {
                for (size_t i = 0; i < f.xs.size(); ++i)
                {
                    const   double  v[3]    =   {f.xs[i] * unit,f.ys[i] * unit,f.zs[i] * unit};
                    for (int k = 0; k < 3; ++k)
                    {
                        minv[k] =   std::min(minv[k],v[k]);
                        maxv[k] =   std::max(maxv[k],v[k]);
                    }
                    hasBox  =   true;
                }
            }
            if (!hasBox)
                return  nullptr;
            for (size_t i = 0; i < data.features.size() && i < heights.size(); ++i)
            {
                if (heights[i] <= 0.0)
                    continue;
                for (size_t k = 0; k < data.features[i].zs.size(); ++k)
                    maxv[2] =   std::max(maxv[2],data.features[i].zs[k] * unit + heights[i]);
            }
            if (!heightField.empty())
                LOG_INF("SHP: %s 按字段 %s 挤出高度",name.c_str(),heightField.c_str());

            const   double  center[3]   =   {(minv[0] + maxv[0]) * 0.5,
                                             (minv[1] + maxv[1]) * 0.5,
                                             (minv[2] + maxv[2]) * 0.5};

            /// 3. 逐要素生成几何(局部坐标，相对中心)
            const   uint8   lineRGB[3]  =   {36,52,72};
            const   uint8   pointRGB[3] =   {255,120,64};
            const   Rgba8   lineColor(lineRGB[0],lineRGB[1],lineRGB[2],255);
            const   Rgba8   pointColor(pointRGB[0],pointRGB[1],pointRGB[2],255);

            float3s         fillPos;
            float3s         fillNor;
            Rgba8s          fillCol;
            float3s         linePos;
            Rgba8s          lineCol;
            float3s         pointPos;
            Rgba8s          pointCol;

            /// 原始工程坐标 → 引擎本地坐标(米、Y-up)，中心已扣除
            auto    toLocal =   [&center](double x,double y,double z,float3& out)
            {
                double  src[3]  =   {x - center[0],y - center[1],z - center[2]};
                double  dst[3]  =   {0.0,0.0,0.0};
                FEScanFrame::vector(src,dst);
                out =   float3(float(dst[0]),float(dst[1]),float(dst[2]));
            };

            for (size_t fi = 0; fi < data.features.size(); ++fi)
            {
                const   Feature&    f   =   data.features[fi];
                const   double      h   =   fi < heights.size() ? heights[fi] : 0.0;
                switch (f.type)
                {
                case 1:     case 11:    case 21:
                case 8:     case 18:    case 28:
                    for (size_t i = 0; i < f.xs.size(); ++i)
                    {
                        float3  p;
                        toLocal(f.xs[i] * unit,f.ys[i] * unit,f.zs[i] * unit,p);
                        pointPos.emplace_back(p);
                        pointCol.emplace_back(pointColor);
                    }
                    break;
                case 5:     case 15:    case 25:
                    appendPolygon(f,unit,center,h,fillPos,fillNor,fillCol,linePos,lineCol);
                    break;
                case 3:     case 13:    case 23:
                    for (size_t p = 0; p + 1 < f.parts.size(); ++p)
                    {
                        const   uint32  b   =   f.parts[p];
                        const   uint32  e   =   f.parts[p + 1];
                        for (uint32 i = b; i + 1 < e; ++i)
                        {
                            float3  a;
                            float3  c;
                            toLocal(f.xs[i] * unit,f.ys[i] * unit,f.zs[i] * unit,a);
                            toLocal(f.xs[i + 1] * unit,f.ys[i + 1] * unit,f.zs[i + 1] * unit,c);
                            linePos.emplace_back(a);
                            lineCol.emplace_back(lineColor);
                            linePos.emplace_back(c);
                            lineCol.emplace_back(lineColor);
                        }
                    }
                    break;
                default:
                    break;
                }
            }

            /// 4. 根节点:平移为绝对位置，子节点承载网格
            Node    root    =   new FENode(_ctx);
            root->setName(name);
            {
                double  dst[3]  =   {0.0,0.0,0.0};
                FEScanFrame::vector(center,dst);
                root->setLocalTranslation(real3(dst[0],dst[1],dst[2]));
            }

            if (!fillPos.empty())
            {
                Mesh    mesh    =   FEMeshBuilder::makeMesh(_ctx,fillPos,fillCol,fillNor);
                Node    child   =   makeChild(name + "_fill",mesh);
                if (child != nullptr)
                {
                    /// 受光材质:屋顶与侧墙法线不同，呈现明暗层次(同时关闭背面剔除)
                    Material    mat =   new FEMaterialV3N3C4(_ctx);
                    child->setMaterial(mat.get());
                    root->addChild(child);
                }
            }
            if (!linePos.empty())
            {
                Attrs   attrs   =   {FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT),
                                     FEAttribute(IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM)};
                Mesh    mesh    =   FEMeshBuilder::makeMeshLine(_ctx,attrs,linePos,lineCol);
                Node    child   =   makeChild(name + "_line",mesh);
                if (child != nullptr)
                {
                    Material    mat =   new FEMaterialV3C4(_ctx);
                    child->setMaterial(mat.get());
                    root->addChild(child);
                }
            }
            if (!pointPos.empty())
            {
                /// 点云顶点为引擎轴向的 [-1,1] 量化值，节点缩放还原为米
                double  half[3] =   {(maxv[0] - minv[0]) * 0.5,
                                     (maxv[1] - minv[1]) * 0.5,
                                     (maxv[2] - minv[2]) * 0.5};
                double  halfEngine[3]   =   {0.0,0.0,0.0};
                FEScanFrame::vector(half,halfEngine);
                for (int k = 0; k < 3; ++k)
                    halfEngine[k]   =   std::fabs(halfEngine[k]);

                uints   packed;
                packed.reserve(pointPos.size() * 2);
                for (size_t i = 0; i < pointPos.size(); ++i)
                {
                    const   float3& p   =   pointPos[i];
                    int32           q[3]    =   {0,0,0};
                    for (int k = 0; k < 3; ++k)
                    {
                        if (halfEngine[k] > 0.0)
                        {
                            const   double  t   =   double(p[k]) / halfEngine[k] * 32767.0;
                            q[k]    =   int32(std::lround(std::max(-32767.0,std::min(32767.0,t))));
                        }
                    }
                    packed.emplace_back(uint32(uint16(int16(q[0])))
                                        | (uint32(uint16(int16(q[1]))) << 16));
                    packed.emplace_back(uint32(uint16(int16(q[2])))
                                        | (uint32(pack565(pointRGB[0],pointRGB[1],pointRGB[2])) << 16));
                }
                Mesh    mesh    =   FEMeshBuilder::makePointMesh565(_ctx,packed);
                Node    child   =   makeChild(name + "_points",mesh);
                if (child != nullptr)
                {
                    child->setLocalScaling(real3(halfEngine[0],halfEngine[1],halfEngine[2]));
                    MaterialPoint565    mat =   new FEMaterialPoint565(_ctx);
                    mat->setPointSizeScale(float(std::sqrt(halfEngine[0] * halfEngine[0] * 4.0
                                                         + halfEngine[1] * halfEngine[1] * 4.0
                                                         + halfEngine[2] * halfEngine[2] * 4.0) * 1.5));
                    child->setMaterial(mat.get());
                    root->addChild(child);
                }
            }

            /// 5. 属性表:按列附加到根节点
            if (dbf != nullptr && !dbf->columns.empty())
            {
                FEProperty* prop    =   new FEProperty(_ctx);
                prop->setCode(name);
                prop->setValue("recordCount",int64(dbf->recordCount));
                for (const auto& col : dbf->columns)
                {
                    if (col.numeric)
                        prop->setValue(col.name,col.numbers);
                    else
                        prop->setValue(col.name,col.texts);
                }
                root->addComponent(Component(prop));
            }
            root->update();
            return  root;
        }
        /// <summary>
        /// 逐要素选择建筑高度(工程单位、米；无可用字段时全 0)。
        /// 规则参考 CELLShapeFile::loadToBuilding:
        /// floor*3 为基础，height 非 0 覆盖，height 为 0 时用 STORY 字段兜底。
        /// </summary>
        static  std::vector<double> selectHeights(const DbfData* dbf,
                                                  const std::vector<Feature>& features,
                                                  String& usedField)
        {
            std::vector<double> heights(features.size(),0.0);
            usedField.clear();
            if (dbf == nullptr || dbf->columns.empty())
                return  heights;

            const   DbfColumn*  floorCol    =   findColumn(*dbf,"FLOOR",true);
            const   DbfColumn*  heightCol   =   findColumn(*dbf,"HEIGHT",false);
            if (heightCol == nullptr)
                heightCol   =   findColumn(*dbf,"HEIGHT",true);
            const   DbfColumn*  storyCol    =   findColumn(*dbf,"STORY",true);
            if (floorCol == nullptr && heightCol == nullptr && storyCol == nullptr)
                return  heights;

            for (size_t i = 0; i < features.size(); ++i)
            {
                const   uint32  rec =   features[i].record;
                double          h   =   floorCol ? columnValue(*floorCol,rec) * 3.0 : 0.0;
                if (heightCol != nullptr)
                {
                    const   double  v   =   columnValue(*heightCol,rec);
                    if (v != 0.0)
                        h   =   v;
                }
                if (h <= 0.0 && storyCol != nullptr)
                    h   =   columnValue(*storyCol,rec);
                /// 外部数据边界校验:非法/负值按 0，异常大值截断到 1000 米
                if (!std::isfinite(h) || h < 0.0)
                    h   =   0.0;
                if (h > 1000.0)
                    h   =   1000.0;
                heights[i]  =   h;
            }

            if (floorCol != nullptr)
                usedField   +=  floorCol->name + "*3";
            if (heightCol != nullptr)
            {
                if (!usedField.empty())
                    usedField   +=  ",";
                usedField   +=  heightCol->name;
            }
            if (storyCol != nullptr)
            {
                if (!usedField.empty())
                    usedField   +=  ",";
                usedField   +=  storyCol->name;
            }
            return  heights;
        }
        /// <summary>
        /// 按名称查找列(忽略大小写；contains 为真时按子串匹配)
        /// </summary>
        static  const   DbfColumn*  findColumn(const DbfData& dbf,const char* key,bool contains)
        {
            for (const auto& col : dbf.columns)
            {
                if (matchName(col.name,key,contains))
                    return  &col;
            }
            return  nullptr;
        }
        /// <summary>
        /// 读取某条记录的列值(数值列直读，文本列按 atof 解析)
        /// </summary>
        static  double  columnValue(const DbfColumn& col,uint32 record)
        {
            if (col.numeric)
                return  record < col.numbers.size() ? double(col.numbers[record]) : 0.0;
            return  record < col.texts.size() ? std::atof(col.texts[record].c_str()) : 0.0;
        }
        /// <summary>
        /// 字段名匹配(忽略大小写；contains 为真时按子串匹配)
        /// </summary>
        static  bool    matchName(const String& name,const char* key,bool contains)
        {
            String  text    =   name;
            std::transform(text.begin(),text.end(),text.begin(),
                           [](unsigned char c) {   return  char(std::toupper(c));   });
            if (contains)
                return  text.find(key) != String::npos;
            return  text == key;
        }
        /// <summary>
        /// 三角化一个面要素(含洞)，追加屋顶/侧墙与轮廓线
        /// </summary>
        void    appendPolygon(const Feature& f,double unit,const double center[3],double height,
                              float3s& fillPos,float3s& fillNor,Rgba8s& fillCol,
                              float3s& linePos,Rgba8s& lineCol)
        {
            const   uint8   fillRGB[3]  =   {232,180,96};
            const   uint8   lineRGB[3]  =   {36,52,72};
            const   Rgba8   fillColor(fillRGB[0],fillRGB[1],fillRGB[2],255);
            const   Rgba8   lineColor(lineRGB[0],lineRGB[1],lineRGB[2],255);
            const   bool    extrude     =   height > 0.001;

            const   uint32  partCount   =   f.parts.empty() ? 0 : uint32(f.parts.size() - 1);
            if (partCount == 0)
                return;

            /// 1. 环信息与包含关系(按最小包含环确定父环，奇偶层判定外环/洞)
            std::vector<RingInfo>   rings(partCount);
            for (uint32 r = 0; r < partCount; ++r)
            {
                rings[r].begin  =   f.parts[r];
                rings[r].end    =   f.parts[r + 1];
                rings[r].area   =   ringSignedArea(f,rings[r].begin,rings[r].end,unit);
            }
            for (uint32 r = 0; r < partCount; ++r)
            {
                if (rings[r].end - rings[r].begin < 3)
                    continue;
                const   double  px  =   f.xs[rings[r].begin] * unit;
                const   double  py  =   f.ys[rings[r].begin] * unit;
                double          bestArea    =   std::numeric_limits<double>::max();
                for (uint32 q = 0; q < partCount; ++q)
                {
                    if (q == r || rings[q].end - rings[q].begin < 3)
                        continue;
                    const   double  areaQ   =   std::fabs(rings[q].area);
                    if (areaQ <= std::fabs(rings[r].area) || areaQ >= bestArea)
                        continue;
                    if (pointInRing(f,rings[q].begin,rings[q].end,px,py,unit))
                    {
                        bestArea        =   areaQ;
                        rings[r].parent =   int32(q);
                    }
                }
            }
            for (uint32 r = 0; r < partCount; ++r)
            {
                int32   depth   =   0;
                int32   p       =   rings[r].parent;
                while (p >= 0 && depth < 64)
                {
                    ++depth;
                    p   =   rings[p].parent;
                }
                rings[r].depth  =   depth;
            }

            /// 2. 轮廓线(挤出时画在屋顶)
            auto    toLocal =   [&center](double x,double y,double z,float3& out)
            {
                double  src[3]  =   {x - center[0],y - center[1],z - center[2]};
                double  dst[3]  =   {0.0,0.0,0.0};
                FEScanFrame::vector(src,dst);
                out =   float3(float(dst[0]),float(dst[1]),float(dst[2]));
            };
            for (uint32 r = 0; r < partCount; ++r)
            {
                if (rings[r].end - rings[r].begin < 2)
                    continue;
                for (uint32 i = rings[r].begin; i < rings[r].end; ++i)
                {
                    const   uint32  j   =   (i + 1 == rings[r].end) ? rings[r].begin : i + 1;
                    float3  a;
                    float3  b;
                    toLocal(f.xs[i] * unit,f.ys[i] * unit,f.zs[i] * unit + height,a);
                    toLocal(f.xs[j] * unit,f.ys[j] * unit,f.zs[j] * unit + height,b);
                    linePos.emplace_back(a);
                    lineCol.emplace_back(lineColor);
                    linePos.emplace_back(b);
                    lineCol.emplace_back(lineColor);
                }
            }

            /// 3. 挤出侧墙:每个环的每条边生成竖直四边形，法线朝环外侧
            if (extrude)
            {
                for (uint32 r = 0; r < partCount; ++r)
                {
                    const   uint32  b   =   rings[r].begin;
                    const   uint32  e   =   rings[r].end;
                    if (e - b < 2)
                        continue;
                    const   bool    ccw =   rings[r].area > 0.0;
                    for (uint32 i = b; i < e; ++i)
                    {
                        const   uint32  j   =   (i + 1 == e) ? b : i + 1;
                        const   double  xi  =   f.xs[i] * unit;
                        const   double  yi  =   f.ys[i] * unit;
                        const   double  xj  =   f.xs[j] * unit;
                        const   double  yj  =   f.ys[j] * unit;
                        const   double  dx  =   xj - xi;
                        const   double  dy  =   yj - yi;
                        const   double  len =   std::sqrt(dx * dx + dy * dy);
                        if (len < 1e-9)
                            continue;
                        /// 工程 XY 中逆时针环的外法线为 (dy,-dx)，顺时针取反
                        const   double  ox  =   ccw ? dy / len : -dy / len;
                        const   double  oy  =   ccw ? -dx / len : dx / len;
                        const   float3  nor(float(ox),0.0f,float(-oy));
                        const   double  bi  =   f.zs[i] * unit;
                        const   double  bj  =   f.zs[j] * unit;
                        float3  b0;
                        float3  b1;
                        float3  t0;
                        float3  t1;
                        toLocal(xi,yi,bi,b0);
                        toLocal(xj,yj,bj,b1);
                        toLocal(xi,yi,bi + height,t0);
                        toLocal(xj,yj,bj + height,t1);
                        for (const float3& p : {b0,b1,t1,b0,t1,t0})
                        {
                            fillPos.emplace_back(p);
                            fillNor.emplace_back(nor);
                            fillCol.emplace_back(fillColor);
                        }
                    }
                }
            }

            /// 4. 屋顶:外环(depth 为偶数)与其直属洞(depth+1)三角化
            for (uint32 r = 0; r < partCount; ++r)
            {
                if (rings[r].depth % 2 != 0 || rings[r].end - rings[r].begin < 3)
                    continue;

                float2s                 outer;
                std::vector<float2s>    holes;
                std::vector<double>     zlist;
                outer.reserve(rings[r].end - rings[r].begin);
                for (uint32 i = rings[r].begin; i < rings[r].end; ++i)
                {
                    outer.emplace_back(float(f.xs[i] * unit - center[0]),
                                       float(f.ys[i] * unit - center[1]));
                    zlist.emplace_back(f.zs[i] * unit + height - center[2]);
                }
                for (uint32 h = 0; h < partCount; ++h)
                {
                    if (rings[h].parent != int32(r) || rings[h].depth != rings[r].depth + 1)
                        continue;
                    float2s hole;
                    hole.reserve(rings[h].end - rings[h].begin);
                    for (uint32 i = rings[h].begin; i < rings[h].end; ++i)
                    {
                        hole.emplace_back(float(f.xs[i] * unit - center[0]),
                                          float(f.ys[i] * unit - center[1]));
                        zlist.emplace_back(f.zs[i] * unit + height - center[2]);
                    }
                    holes.emplace_back(std::move(hole));
                }

                float2s outPoints;
                uints   tris    =   FEEarcut::triangulate(outer,holes,&outPoints);
                for (size_t t = 0; t + 2 < tris.size(); t += 3)
                {
                    uint32  i0  =   tris[t];
                    uint32  i1  =   tris[t + 1];
                    uint32  i2  =   tris[t + 2];
                    if (i0 >= outPoints.size() || i1 >= outPoints.size() || i2 >= outPoints.size())
                        continue;
                    const   float2& a   =   outPoints[i0];
                    const   float2& b   =   outPoints[i1];
                    const   float2& c   =   outPoints[i2];
                    const   double  cross   =   double(b.x - a.x) * double(c.y - a.y)
                                            -   double(b.y - a.y) * double(c.x - a.x);
                    if (cross < 0.0)
                        std::swap(i1,i2);
                    for (uint32 index : {i0,i1,i2})
                    {
                        if (index >= zlist.size())
                            continue;
                        double  src[3]  =   {outPoints[index].x,outPoints[index].y,zlist[index]};
                        double  dst[3]  =   {0.0,0.0,0.0};
                        FEScanFrame::vector(src,dst);
                        fillPos.emplace_back(float3(float(dst[0]),float(dst[1]),float(dst[2])));
                        fillNor.emplace_back(float3(0.0f,1.0f,0.0f));
                        fillCol.emplace_back(fillColor);
                    }
                }
            }
        }
    protected:
        /// <summary>
        /// 内存文件(shapelib SAHooks 使用)
        /// </summary>
        struct  MemFile
        {
            uint8s      bytes;
            size_t      pos =   0;
        };
        /// <summary>
        /// 当前线程注册给 shapelib 的虚拟文件表(调用结束即清空)
        /// </summary>
        inline static thread_local std::map<std::string,MemFile> _memFiles;
        /// <summary>
        /// 当前线程的上下文(shapelib 错误回调输出日志用)
        /// </summary>
        inline static thread_local FEContext*    _memCtx =   nullptr;
    protected:
        /// <summary>
        /// 解析 .shp: 合成 .shx 后用 shapelib 逐记录读取
        /// </summary>
        bool    parseShp(const uint8* data,uint64 size,SHPData& out)
        {
            uint8s  shx;
            if (!synthShx(data,size,shx))
                return  false;

            _memCtx =   &_ctx;
            _memFiles.clear();
            _memFiles["mem.shp"].bytes.assign(data,data + size);
            _memFiles["mem.shx"].bytes =   std::move(shx);

            SAHooks     hooks   =   memoryHooks();
            SHPHandle   handle  =   SHPOpenLL("mem.shp","rb",&hooks);
            if (handle == nullptr)
            {
                _memFiles.clear();
                _memCtx =   nullptr;
                return  false;
            }

            int     entities    =   0;
            int     shapeType   =   0;
            double  minBound[4] =   {0.0,0.0,0.0,0.0};
            double  maxBound[4] =   {0.0,0.0,0.0,0.0};
            SHPGetInfo(handle,&entities,&shapeType,minBound,maxBound);
            out.shapeType   =   shapeType > 0 ? uint32(shapeType) : 0;
            if (entities > 0)
                out.features.reserve(size_t(entities));

            for (int i = 0; i < entities; ++i)
            {
                SHPObject*  obj =   SHPReadObject(handle,i);
                if (obj == nullptr)
                    continue;
                const   int nv  =   obj->nVertices;
                if (nv > 0 && obj->nSHPType != SHPT_NULL)
                {
                    Feature f;
                    f.type      =   uint32(obj->nSHPType);
                    f.record    =   uint32(i);
                    /// part 起始下标:非法/非递增忽略，末尾补点总数哨兵
                    if (obj->nParts <= 0 || obj->panPartStart == nullptr)
                    {
                        f.parts.push_back(0);
                        f.parts.push_back(uint32(nv));
                    }
                    else
                    {
                        for (int p = 0; p < obj->nParts; ++p)
                        {
                            const   int start   =   obj->panPartStart[p];
                            if (start < 0 || start >= nv)
                                continue;
                            if (!f.parts.empty() && uint32(start) <= f.parts.back())
                                continue;
                            f.parts.push_back(uint32(start));
                        }
                        if (f.parts.empty())
                            f.parts.push_back(0);
                        f.parts.push_back(uint32(nv));
                    }
                    f.xs.assign(obj->padfX,obj->padfX + nv);
                    f.ys.assign(obj->padfY,obj->padfY + nv);
                    f.zs.assign(size_t(nv),0.0);
                    if (obj->padfZ != nullptr)
                        std::copy(obj->padfZ,obj->padfZ + nv,f.zs.begin());
                    out.features.emplace_back(std::move(f));
                }
                SHPDestroyObject(obj);
            }
            SHPClose(handle);
            _memFiles.clear();
            _memCtx =   nullptr;
            return  !out.features.empty();
        }
        /// <summary>
        /// 解析 .dbf(shapelib)，结果按列存储
        /// </summary>
        bool    parseDbf(const uint8* data,uint64 size,uint32 codePage,DbfData& out)
        {
            if (data == nullptr || size < 32)
                return  false;

            _memCtx =   &_ctx;
            _memFiles.clear();
            _memFiles["mem.dbf"].bytes.assign(data,data + size);

            SAHooks     hooks   =   memoryHooks();
            DBFHandle   handle  =   DBFOpenLL("mem.dbf","rb",&hooks);
            if (handle == nullptr)
            {
                _memFiles.clear();
                _memCtx =   nullptr;
                return  false;
            }

            const   int rows    =   (std::max)(0,DBFGetRecordCount(handle));
            const   int fields  =   (std::max)(0,DBFGetFieldCount(handle));
            out.recordCount =   uint32(rows);
            if (fields > 0)
                out.columns.reserve(size_t(fields));

            for (int f = 0; f < fields; ++f)
            {
                char    name[12]    =   {0};
                int     width       =   0;
                int     decimals    =   0;
                const   DBFFieldType    type    =   DBFGetFieldInfo(handle,f,name,&width,&decimals);
                DbfColumn   col;
                col.name    =   name;
                trim(col.name);
                if (col.name.empty())
                    col.name    =   "field" + std::to_string(out.columns.size());
                switch (type)
                {
                case FTInteger:
                    col.type    =   'N';
                    col.numeric =   true;
                    break;
                case FTDouble:
                    col.type    =   'F';
                    col.numeric =   true;
                    break;
                case FTLogical:
                    col.type    =   'L';
                    break;
                default:
                    col.type    =   'C';
                    break;
                }
                col.length  =   width > 0 ? uint32(width) : 0;
                if (col.numeric)
                    col.numbers.assign(size_t(rows),0.0);
                else
                    col.texts.assign(size_t(rows),String());
                out.columns.emplace_back(std::move(col));
            }

            for (int r = 0; r < rows; ++r)
            {
                const   bool    deleted =   DBFIsRecordDeleted(handle,r) != 0;
                if (deleted)
                    continue;
                for (int f = 0; f < fields; ++f)
                {
                    DbfColumn&  col =   out.columns[size_t(f)];
                    if (col.numeric)
                    {
                        col.numbers[size_t(r)]  =   DBFReadDoubleAttribute(handle,r,f);
                    }
                    else
                    {
                        const   char*   raw =   DBFReadStringAttribute(handle,r,f);
                        if (raw == nullptr)
                            continue;
                        String  text    =   toUtf8(reinterpret_cast<const uint8*>(raw),
                                                   std::strlen(raw),codePage);
                        trim(text);
                        col.texts[size_t(r)]    =   std::move(text);
                    }
                }
            }
            DBFClose(handle);
            _memFiles.clear();
            _memCtx =   nullptr;
            return  !out.columns.empty();
        }
        /// <summary>
        /// 由 .shp 字节流合成 .shx(100 字节头 + 每记录 8 字节大端)
        /// </summary>
        static  bool    synthShx(const uint8* shp,uint64 size,uint8s& shx)
        {
            if (shp == nullptr || size < 100)
                return  false;
            if (rdBE32(shp) != 9994 || rdU32(shp + 28) != 1000)
                return  false;

            shx.assign(100,0);
            std::memcpy(shx.data(),shp,100);

            uint64  offset  =   100;
            uint32  count   =   0;
            while (offset + 8 <= size)
            {
                const   uint32  words   =   rdBE32(shp + offset + 4);
                if (words == 0 || words > (std::numeric_limits<uint32>::max() / 2))
                    break;
                const   uint64  contentBytes    =   uint64(words) * 2;
                if (offset + 8 + contentBytes > size)
                    break;
                wrBE32(shx,uint32(offset / 2));
                wrBE32(shx,uint32(contentBytes / 2));
                offset  +=  8 + contentBytes;
                ++count;
            }
            if (count == 0)
                return  false;

            /// 头部文件长度字段(16 位字)
            const   uint32  totalWords  =   uint32((100 + uint64(count) * 8) / 2);
            shx[24] =   uint8(totalWords >> 24);
            shx[25] =   uint8(totalWords >> 16);
            shx[26] =   uint8(totalWords >> 8);
            shx[27] =   uint8(totalWords);
            return  true;
        }
    protected:
        /// <summary>
        /// 构造指向内存文件表的 SAHooks
        /// </summary>
        static  SAHooks memoryHooks()
        {
            SAHooks hooks;
            std::memset(&hooks,0,sizeof(hooks));
            hooks.FOpen     =   memOpen;
            hooks.FRead     =   memRead;
            hooks.FWrite    =   memWrite;
            hooks.FSeek     =   memSeek;
            hooks.FTell     =   memTell;
            hooks.FFlush    =   memFlush;
            hooks.FClose    =   memClose;
            hooks.Remove    =   memRemove;
            hooks.Error     =   memError;
            hooks.Atof      =   memAtof;
            return  hooks;
        }
        static  std::string lowerName(const char* name)
        {
            std::string text    =   (name != nullptr) ? name : "";
            std::transform(text.begin(),text.end(),text.begin(),
                           [](unsigned char c) {   return  char(std::tolower(c));   });
            return  text;
        }
        static  SAFile  SHPAPI_CALL memOpen(const char* filename,const char* /*access*/)
        {
            auto    it  =   _memFiles.find(lowerName(filename));
            if (it == _memFiles.end())
                return  nullptr;
            it->second.pos  =   0;
            return  reinterpret_cast<SAFile>(&it->second);
        }
        static  SAOffset    SHPAPI_CALL memRead(void* p,SAOffset size,SAOffset nmemb,SAFile file)
        {
            MemFile*    mem =   reinterpret_cast<MemFile*>(file);
            if (mem == nullptr || p == nullptr || size == 0)
                return  0;
            const   size_t  avail   =   mem->bytes.size() - mem->pos;
            size_t          count   =   size_t(nmemb);
            if (count > avail / size_t(size))
                count   =   avail / size_t(size);
            if (count == 0)
                return  0;
            std::memcpy(p,mem->bytes.data() + mem->pos,count * size_t(size));
            mem->pos    +=  count * size_t(size);
            return  SAOffset(count);
        }
        static  SAOffset    SHPAPI_CALL memWrite(void* /*p*/,SAOffset /*size*/,SAOffset /*nmemb*/,SAFile /*file*/)
        {
            return  0;
        }
        static  SAOffset    SHPAPI_CALL memSeek(SAFile file,SAOffset offset,int whence)
        {
            MemFile*    mem =   reinterpret_cast<MemFile*>(file);
            if (mem == nullptr)
                return  0;
            int64       delta   =   0;
            if (sizeof(SAOffset) >= sizeof(int64))
                delta   =   int64(offset);
            else
                delta   =   int64(int32(uint32(offset)));
            int64       base    =   0;
            switch (whence)
            {
            case SEEK_SET:  base    =   0;                          break;
            case SEEK_CUR:  base    =   int64(mem->pos);            break;
            case SEEK_END:  base    =   int64(mem->bytes.size());   break;
            default:        return  0;
            }
            int64       target  =   base + delta;
            if (target < 0)
                target  =   0;
            if (target > int64(mem->bytes.size()))
                target  =   int64(mem->bytes.size());
            mem->pos    =   size_t(target);
            /// 与 fseek 语义一致:成功返回 0
            return  0;
        }
        static  SAOffset    SHPAPI_CALL memTell(SAFile file)
        {
            MemFile*    mem =   reinterpret_cast<MemFile*>(file);
            return  mem != nullptr ? SAOffset(mem->pos) : 0;
        }
        static  int SHPAPI_CALL memFlush(SAFile /*file*/)
        {
            return  0;
        }
        static  int SHPAPI_CALL memClose(SAFile /*file*/)
        {
            return  0;
        }
        static  int SHPAPI_CALL memRemove(const char* /*filename*/)
        {
            return  0;
        }
        static  void    SHPAPI_CALL memError(const char* message)
        {
            if (_memCtx != nullptr)
                _memCtx->log().warning("shapelib: %s",message != nullptr ? message : "error");
        }
        static  double  SHPAPI_CALL memAtof(const char* text)
        {
            return  std::atof(text);
        }
    protected:
        /// <summary>
        /// 读取整个文件(磁盘或资源包)
        /// </summary>
        bool    readBytes(const String& file,uint8s& out)
        {
            FEReaderFile    reader(_ctx,file.c_str());
            if (!reader.isValid())
                return  false;
            const   uint64  length  =   reader.length();
            if (length == 0 || length > uint64(std::numeric_limits<size_t>::max()))
                return  false;
            out.resize(size_t(length));
            return  reader.readBuffer(out.data(),length) == length;
        }
        /// <summary>
        /// 读取文本文件(去掉 UTF-8 BOM)
        /// </summary>
        bool    readTextFile(const String& file,String& out)
        {
            uint8s  bytes;
            if (!readBytes(file,bytes))
                return  false;
            size_t  offset  =   0;
            if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
                offset  =   3;
            out.assign(reinterpret_cast<const char*>(bytes.data() + offset),bytes.size() - offset);
            return  true;
        }
        /// <summary>
        /// 替换扩展名(同目录)
        /// </summary>
        static  String  sidecar(const String& file,const char* ext)
        {
            std::filesystem::path   path(file);
            path.replace_extension(ext);
            return  path.string();
        }
        /// <summary>
        /// 读取伴随文件字节(.dbf 等)，扩展名先小写后大写
        /// </summary>
        bool    readSidecarBytes(const String& file,const char* ext,uint8s& out)
        {
            if (readBytes(sidecar(file,ext),out))
                return  true;
            String  upper   =   ext;
            std::transform(upper.begin(),upper.end(),upper.begin(),
                           [](unsigned char c) {   return  char(std::toupper(c));   });
            return  readBytes(sidecar(file,upper.c_str()),out);
        }
        /// <summary>
        /// 读取伴随文本(.cpg/.prj)，扩展名先小写后大写
        /// </summary>
        bool    readSidecarText(const String& file,const char* ext,String& out)
        {
            if (readTextFile(sidecar(file,ext),out))
                return  true;
            String  upper   =   ext;
            std::transform(upper.begin(),upper.end(),upper.begin(),
                           [](unsigned char c) {   return  char(std::toupper(c));   });
            return  readTextFile(sidecar(file,upper.c_str()),out);
        }
        /// <summary>
        /// 解析 .prj(WKT): 返回投影单位→米的换算系数，并判断是否经纬度
        /// </summary>
        static  double  parsePrj(const String& wkt,bool& geographic)
        {
            String  upper   =   wkt;
            std::transform(upper.begin(),upper.end(),upper.begin(),
                           [](unsigned char c) {   return  char(std::toupper(c));   });
            geographic  =   upper.find("PROJCS") == String::npos
                        &&  upper.find("GEOGCS") != String::npos;
            if (geographic)
                return  1.0;
            const   size_t  pos =   upper.rfind("UNIT[");
            if (pos == String::npos)
                return  1.0;
            const   size_t  q1  =   upper.find('"',pos);
            const   size_t  q2  =   (q1 == String::npos) ? String::npos : upper.find('"',q1 + 1);
            if (q2 == String::npos)
                return  1.0;
            const   size_t  comma   =   upper.find(',',q2);
            if (comma == String::npos)
                return  1.0;
            const   double  factor  =   std::atof(upper.c_str() + comma + 1);
            return  factor > 0.0 ? factor : 1.0;
        }
    protected:
        /// <summary>
        /// 环的带符号面积(工程 XY，正值为逆时针)
        /// </summary>
        static  double  ringSignedArea(const Feature& f,uint32 b,uint32 e,double unit)
        {
            double  area    =   0.0;
            for (uint32 i = b; i < e; ++i)
            {
                const   uint32  j   =   (i + 1 == e) ? b : i + 1;
                area    +=  (f.xs[i] * unit) * (f.ys[j] * unit)
                        -   (f.xs[j] * unit) * (f.ys[i] * unit);
            }
            return  area * 0.5;
        }
        /// <summary>
        /// 点是否在环内(射线法)
        /// </summary>
        static  bool    pointInRing(const Feature& f,uint32 b,uint32 e,double px,double py,double unit)
        {
            bool    inside  =   false;
            for (uint32 i = b, j = e - 1; i < e; j = i++)
            {
                const   double  xi  =   f.xs[i] * unit;
                const   double  yi  =   f.ys[i] * unit;
                const   double  xj  =   f.xs[j] * unit;
                const   double  yj  =   f.ys[j] * unit;
                if ((yi > py) != (yj > py)
                    &&  px < (xj - xi) * (py - yi) / (yj - yi) + xi)
                {
                    inside  =   !inside;
                }
            }
            return  inside;
        }
        /// <summary>
        /// 属性文本转 UTF-8
        /// </summary>
        static  String  toUtf8(const uint8* data,size_t size,uint32 codePage)
        {
            if (codePage == 65001)
                return  String(reinterpret_cast<const char*>(data),size);
            return  FEEncoding::ansiToUtf8(data,size,codePage);
        }
        /// <summary>
        /// 去掉首尾空白
        /// </summary>
        static  void    trim(String& text)
        {
            size_t  b   =   0;
            size_t  e   =   text.size();
            while (b < e && (text[b] == ' ' || text[b] == '\t' || text[b] == '\0'))
                ++b;
            while (e > b && (text[e - 1] == ' ' || text[e - 1] == '\t' || text[e - 1] == '\0'))
                --e;
            text    =   text.substr(b,e - b);
        }
        /// <summary>
        /// RGB888 → RGB565
        /// </summary>
        static  uint16  pack565(uint8 r,uint8 g,uint8 b)
        {
            return  uint16((uint16(r >> 3) << 11) | (uint16(g >> 2) << 5) | uint16(b >> 3));
        }
        /// <summary>
        /// 创建带网格的子节点
        /// </summary>
        Node    makeChild(const String& name,Mesh mesh)
        {
            if (mesh == nullptr)
                return  nullptr;
            Node    node    =   new FENode(_ctx);
            node->setName(name);
            node->setMesh(mesh.get());
            node->setColor(Rgba8(255,255,255,255));
            return  node;
        }
    protected:
        /// <summary>
        /// 大端 32 位(.shp 文件头与记录头使用大端)
        /// </summary>
        static  uint32  rdBE32(const uint8* p)
        {
            return  (uint32(p[0]) << 24) | (uint32(p[1]) << 16)
                |   (uint32(p[2]) << 8)  |   uint32(p[3]);
        }
        /// <summary>
        /// 追加写入大端 32 位
        /// </summary>
        static  void    wrBE32(uint8s& out,uint32 value)
        {
            const   size_t  pos =   out.size();
            out.resize(pos + 4);
            out[pos + 0]    =   uint8(value >> 24);
            out[pos + 1]    =   uint8(value >> 16);
            out[pos + 2]    =   uint8(value >> 8);
            out[pos + 3]    =   uint8(value);
        }
        /// <summary>
        /// 小端 32 位(版本号校验)
        /// </summary>
        static  uint32  rdU32(const uint8* p)
        {
            uint32  v   =   0;
            std::memcpy(&v,p,4);
            return  v;
        }
    };
}
