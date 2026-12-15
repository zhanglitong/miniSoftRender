#pragma     once
#include    <array>
#include    <cmath>
#include    <cstdio>
#include    <ctime>
#include    <fstream>
#include    <map>
#include    <sstream>
#include    <vector>
#include    "../../../FEStreamWriter.hpp"
#include    "../../../FEWriterHelper.hpp"
#include    "../../../node/FENode.hpp"
#include    "../../../mesh/FEMesh.hpp"
#include    "../../../geometry/FEGeometryBox.hpp"
#include    "../../../geometry/FEGeometryExtrude.hpp"
#include    "../../../geometry/FEGeometryCylinder.hpp"
#include    "../../../geometry/FEGeometrySphere.hpp"
#include    "../../../geometry/FEGeometryLathe.hpp"
#include    "../../../geometry/FEGeometryTorus.hpp"
#include    "../../../geometry/FEGeometryPRCN.hpp"
#include    "../../../geometry/FEGeometryPRRT.hpp"
#include    "../../../geometry/FEGeometryPRDH.hpp"
#include    "../../../geometry/FEGeometryPRCP.hpp"
#include    "../../../geometry/FEGeometryEllipsoidEGM.hpp"
#include    "../../../geometry/FEGeometryPyramid.hpp"
#include    "../../../geometry/FEGeometryPRPY.hpp"
#include    "../../../geometry/FEGeometryPlane.hpp"
#include    "../../../geometry/FEGeometrySweep.hpp"
#include    "../../../geometry/FEGeometryTube.hpp"
#include    "../../../geometry/FEGeometryLoft.hpp"
#include    "FEFormatSTEP.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatSTEPWriter,"{B7E3D9A1-4C62-4F8A-9D21-6E5C0A3B8F74}");

    /// <summary>
    /// 最小 STEP(ISO-10303-21) 写出器原型
    /// 把节点树中的几何输出为 AP203 模型:
    ///   1. 网格绑定参数化几何时按参数输出精确实体,不输出三角面片:
    ///      - FEGeometryBox / FEGeometryExtrude → EXTRUDED_AREA_SOLID
    ///      - FEGeometryCylinder / FEGeometryCone / FEGeometryPRCN → REVOLVED_AREA_SOLID(折线轮廓)
    ///      - FEGeometryLathe → REVOLVED_AREA_SOLID(轮廓两端落在轴上)
    ///      - FEGeometryPRRT → REVOLVED_AREA_SOLID(矩形截面)
    ///      - FEGeometryTorus → REVOLVED_AREA_SOLID(整圆截面)
    ///      - FEGeometrySphere / FEGeometryPRDH / FEGeometryEllipsoidEGM → REVOLVED_AREA_SOLID(半圆弧/半椭圆弧)
    ///      - FEGeometryPRCP → REVOLVED_AREA_SOLID(球冠圆弧 + 底面闭合)
    ///   2. 其余网格烘焙世界变换后输出 FACETED_BREP(闭合壳由三角形面片组成)
    ///   3. 面片路径按 1e-6 精度焊接顶点,保证壳内相邻面共享顶点/边
    ///   4. 单位固定为毫米,方向按 Y-up 转 Z-up(CAD 约定)
    /// 扫掠实体要求世界变换为均匀缩放+旋转+平移(无剪切/镜像),且只支持整圈回转;
    /// 局部圆柱/局部球、开放端盖等情况自动回退到面片路径;不输出材质/贴图/灯光/相机
    /// </summary>
    class   FEFormatSTEPWriter :public FEStreamWriter
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatSTEPWriter)
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatSTEPWriter(FEContext& ctx)
            :FEStreamWriter(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源写出器</param>
        FEFormatSTEPWriter(const FEFormatSTEPWriter& other)
            :FEStreamWriter(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>该写出器支持的格式列表</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 写文件
        /// </summary>
        /// <param name="objects">待保存的对象列表(取其 FENode 子树)</param>
        /// <param name="file">输出文件路径(.step)</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeFile(const Objects& objects,const String& file) override
        {
            const   String  text    =   build(objects,fileNameOf(file));
            std::ofstream   stream(file,std::ios::binary);
            if (!stream.is_open())
                return  false;
            stream.write(text.data(),std::streamsize(text.size()));
            stream.close();
            return  !stream.fail();
        }
        /// <summary>
        /// 写入内存(文本 STEP)
        /// </summary>
        /// <param name="objects">待保存的对象列表(取其 FENode 子树)</param>
        /// <param name="writer">内存输出流</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeBuffer(const Objects& objects,FEWriter& writer) override
        {
            const   String  text    =   build(objects,"scene");
            return  writer.writeBuffer(text.data(),text.size()) == text.size();
        }
    public:
        /// <summary>
        /// 获取本写出器登记的格式列表
        /// </summary>
        /// <returns>格式描述数组(.step)</returns>
        static  Formats formatList()
        {
            return  FESTEPFormat::formats(UUIDOF(FEFormatSTEPWriter));
        }
    protected:
        /// <summary>
        /// 三角面片:三个角点已烘焙世界变换并转换到 STEP 坐标系
        /// </summary>
        struct  Triangle
        {
            real3   _p[3]   =   {};
        };
        /// <summary>
        /// 三角面片数组别名
        /// </summary>
        using   Triangles   =   std::vector<Triangle>;
        /// <summary>
        /// 实体形状类型
        /// </summary>
        enum    class   EShape  :   uint8
        {
            Faceted,        ///< 三角面片壳(FACETED_BREP)
            Extruded,       ///< 拉伸体(EXTRUDED_AREA_SOLID)
            Revolved,       ///< 旋转体(REVOLVED_AREA_SOLID)
            Brep,           ///< 平面多面体(MANIFOLD_SOLID_BREP)
            Surface,        ///< 开放平面面片(SHELL_BASED_SURFACE_MODEL)
            Shell,          ///< 截面环带曲面壳(SHELL_BASED_SURFACE_MODEL)
        };
        /// <summary>
        /// 多边形面(闭合顶点环,首点不重复)
        /// </summary>
        struct  Face
        {
            real3s  _loop;      ///< 面环顶点(STEP 坐标系)
        };
        /// <summary>
        /// 多边形面数组别名
        /// </summary>
        using   Faces       =   std::vector<Face>;
        /// <summary>
        /// 截面环数组别名
        /// </summary>
        using   Rings       =   std::vector<real3s>;
        /// <summary>
        /// 旋转轮廓类型
        /// </summary>
        enum    class   EProfile    :   uint8
        {
            Polyline,       ///< 闭合折线轮廓(首点不重复)
            Arc,            ///< 圆弧/椭圆弧 + 闭合折线(球体/球冠/椭球)
            Circle,         ///< 整圆轮廓(圆环体)
        };
        /// <summary>
        /// 一个节点对应一个实体:精确扫掠体或面片体
        /// </summary>
        struct  Solid
        {
            String                  _name;                              ///< 实体名(取节点名)
            EShape                  _shape      =   EShape::Faceted;    ///< 实体形状
            EProfile                _profileKind =  EProfile::Polyline; ///< 旋转轮廓类型(Revolved 时有效)
            real3s                  _profile;                           ///< 拉伸轮廓/旋转折线/圆弧闭合线(已转 STEP 坐标系)
            real3                   _dir        =   real3(0,0,1);       ///< 拉伸方向(单位向量)
            real3                   _axisOrigin =   real3(real(0));     ///< 旋转轴原点
            real3                   _axisDir    =   real3(0,0,1);       ///< 旋转轴方向(单位向量)
            real3                   _arcCenter  =   real3(real(0));     ///< 圆弧所在平面的中心
            real3                   _arcXDir    =   real3(1,0,0);       ///< 圆弧参数 0 度方向(单位向量)
            real3                   _arcNormal  =   real3(0,0,1);       ///< 圆弧所在平面法线(单位向量)
            real                    _arcRadius  =   real(0);            ///< 圆弧沿参数 0 度方向的半轴长度
            real                    _arcRadius2 =   real(0);            ///< 圆弧沿第二方向的半轴长度(圆时与 _arcRadius 相等)
            real                    _arcStart   =   real(0);            ///< 圆弧起始参数(弧度)
            real                    _arcEnd     =   real(0);            ///< 圆弧结束参数(弧度)
            Faces                   _faces;                             ///< 平面多边形面(Brep/Surface)
            Rings                   _rings;                             ///< 截面环列表(Shell,每环点数一致)
            bool                    _closedProfile = false;             ///< Shell 截面是否首尾闭合
            Triangles               _tris;                              ///< 面片集合(面片/回退数据)
        };
        /// <summary>
        /// 实体数组别名
        /// </summary>
        using   Solids      =   std::vector<Solid>;
        /// <summary>
        /// 顶点量化键(1e-6 精度的整数坐标)
        /// </summary>
        using   VertexKey   =   std::array<int64,3>;
        /// <summary>
        /// 量化顶点到 VERTEX_POINT 实体编号的映射
        /// </summary>
        using   VertexMap   =   std::map<VertexKey,uint32>;
        /// <summary>
        /// 边端点键(排序后的顶点编号对)
        /// </summary>
        using   EdgeKey     =   std::pair<uint32,uint32>;
        /// <summary>
        /// 端点键到 EDGE_CURVE 实体编号的映射
        /// </summary>
        using   EdgeMap     =   std::map<EdgeKey,uint32>;
        /// <summary>
        /// VERTEX_POINT 到 CARTESIAN_POINT 实体编号的映射
        /// </summary>
        using   VertexPointMap  =   std::map<uint32,uint32>;
        /// <summary>
        /// VERTEX_POINT 到坐标的映射
        /// </summary>
        using   VertexCoordMap  =   std::map<uint32,real3>;
    protected:
        /// <summary>
        /// 组装完整 STEP 文本
        /// </summary>
        /// <param name="objects">待保存的对象列表</param>
        /// <param name="fileName">写入 FILE_NAME 的文件名</param>
        /// <returns>STEP 文本</returns>
        String  build(const Objects& objects,const String& fileName)
        {
            Solids  solids;
            for (auto& var : objects)
            {
                auto    node    =   var->cast<FENode>();
                if (node == nullptr)
                    continue;
                collect(node,mat4r(real(1.0)),solids);
            }

            Strings entities;
            /// 基础产品/上下文实体
            const   uint32  appCtx  =   add(entities,"APPLICATION_CONTEXT('core data for automotive mechanical design processes')");
            const   uint32  proto   =   add(entities,"APPLICATION_PROTOCOL_DEFINITION('international standard','config_control_design',1994," + ref(appCtx) + ")");
            const   uint32  prodCtx =   add(entities,"PRODUCT_CONTEXT(''," + ref(appCtx) + ",'mechanical')");
            const   uint32  product =   add(entities,"PRODUCT('" + escape(fileName) + "','" + escape(fileName) + "','',(" + ref(prodCtx) + "))");
            const   uint32  pdf     =   add(entities,"PRODUCT_DEFINITION_FORMATION_WITH_SPECIFIED_SOURCE('',''," + ref(product) + ",.NOT_KNOWN.)");
            const   uint32  pdCtx   =   add(entities,"PRODUCT_DEFINITION_CONTEXT('part definition'," + ref(appCtx) + ",'design')");
            const   uint32  pd      =   add(entities,"PRODUCT_DEFINITION('design',''," + ref(pdf) + "," + ref(pdCtx) + ")");
            const   uint32  pds     =   add(entities,"PRODUCT_DEFINITION_SHAPE('',''," + ref(pd) + ")");
            /// 单位:毫米 / 弧度 / 球面度
            const   uint32  lenUnit =   add(entities,"(LENGTH_UNIT()NAMED_UNIT(*)SI_UNIT(.MILLI.,.METRE.))");
            const   uint32  angUnit =   add(entities,"(NAMED_UNIT(*)PLANE_ANGLE_UNIT()SI_UNIT($,.RADIAN.))");
            const   uint32  solUnit =   add(entities,"(NAMED_UNIT(*)SI_UNIT($,.STERADIAN.)SOLID_ANGLE_UNIT())");
            const   uint32  uncert  =   add(entities,"UNCERTAINTY_MEASURE_WITH_UNIT(LENGTH_MEASURE(1.E-6)," + ref(lenUnit) + ",'distance_accuracy_value','confusion accuracy')");
            const   uint32  geomCtx =   add(entities,"(GEOMETRIC_REPRESENTATION_CONTEXT(3)"
                                                     "GLOBAL_UNCERTAINTY_ASSIGNED_CONTEXT((" + ref(uncert) + "))"
                                                     "GLOBAL_UNIT_ASSIGNED_CONTEXT((" + ref(lenUnit) + "," + ref(angUnit) + "," + ref(solUnit) + "))"
                                                     "REPRESENTATION_CONTEXT('',''))");
            /// 场景坐标系原点
            const   uint32  origin  =   add(entities,"CARTESIAN_POINT('',(0.,0.,0.))");
            const   uint32  zDir    =   add(entities,"DIRECTION('',(0.,0.,1.))");
            const   uint32  xDir    =   add(entities,"DIRECTION('',(1.,0.,0.))");
            const   uint32  axis    =   add(entities,"AXIS2_PLACEMENT_3D(''," + ref(origin) + "," + ref(zDir) + "," + ref(xDir) + ")");

            /// 每个节点网格输出一个 faceted_brep,并收集到形状表示中
            uints   items;
            items.push_back(axis);
            for (auto& solid : solids)
            {
                const   uint32  brep    =   emitSolid(entities,solid);
                if (brep != 0)
                    items.push_back(brep);
            }

            String  itemRefs;
            for (size_t i = 0; i < items.size(); i++)
            {
                if (i != 0)
                    itemRefs += ",";
                itemRefs += ref(items[i]);
            }
            const   uint32  shapeRep   =   add(entities,"SHAPE_REPRESENTATION('',(" + itemRefs + ")," + ref(geomCtx) + ")");
            add(entities,"SHAPE_DEFINITION_REPRESENTATION(" + ref(pds) + "," + ref(shapeRep) + ")");

            std::ostringstream  out;
            out << "ISO-10303-21;\n";
            out << "HEADER;\n";
            out << "FILE_DESCRIPTION(('FE Engine faceted BREP export'),'2;1');\n";
            out << "FILE_NAME('" << escape(fileName) << "','" << timeStamp() << "',(''),(''),'FE Engine','FE Engine','');\n";
            out << "FILE_SCHEMA(('CONFIG_CONTROL_DESIGN'));\n";
            out << "ENDSEC;\n";
            out << "DATA;\n";
            for (size_t i = 0; i < entities.size(); i++)
                out << "#" << (i + 1) << "=" << entities[i] << ";\n";
            out << "ENDSEC;\n";
            out << "END-ISO-10303-21;\n";
            return  out.str();
        }
        /// <summary>
        /// 递归收集节点树中的网格,并烘焙父级世界变换
        /// </summary>
        /// <param name="node">当前节点</param>
        /// <param name="parent">父级世界矩阵</param>
        /// <param name="solids">输出实体列表</param>
        void    collect(const FENode* node,const mat4r& parent,Solids& solids)
        {
            if (node == nullptr)
                return;

            const   mat4r   world   =   parent * node->localTransform();
            Mesh            mesh    =   node->mesh();
            if (mesh != nullptr)
            {
                Solid   solid;
                solid._name =   node->name() != nullptr ? node->name() : ("solid_" + std::to_string(solids.size()));
                /// 优先按参数化几何输出精确实体,失败(未绑定几何/开放轮廓/非均匀变换)再回退三角面片
                if (buildExact(mesh.get(),world,solid))
                    solids.push_back(std::move(solid));
                else if (extractTriangles(mesh.get(),world,solid._tris) && !solid._tris.empty())
                    solids.push_back(std::move(solid));
            }
            for (auto& var : node->children())
                collect(var.get(),world,solids);
        }
        /// <summary>
        /// 引擎坐标(Y-up)转 STEP 坐标(Z-up)
        /// </summary>
        /// <param name="p">引擎空间坐标</param>
        /// <returns>STEP 空间坐标</returns>
        static  real3   toStep(const real3& p)
        {
            return  real3(p.x,-p.z,p.y);
        }
        /// <summary>
        /// 世界变换是否为均匀缩放+旋转+平移(无剪切/镜像),扫掠体表示的前提
        /// </summary>
        /// <param name="m">世界变换矩阵</param>
        /// <returns>true 表示可直接用扫掠体表达变换后的几何</returns>
        static  bool    uniformFrame(const mat4r& m)
        {
            const   real3   c0  =   real3(m * real4(real(1),real(0),real(0),real(0)));
            const   real3   c1  =   real3(m * real4(real(0),real(1),real(0),real(0)));
            const   real3   c2  =   real3(m * real4(real(0),real(0),real(1),real(0)));
            const   real    l0  =   glm::length(c0);
            const   real    l1  =   glm::length(c1);
            const   real    l2  =   glm::length(c2);
            if (l0 <= real(1e-12) || l1 <= real(1e-12) || l2 <= real(1e-12))
                return  false;
            const   real    tol =   l0 * real(1e-4);
            if (std::abs(l1 - l0) > tol || std::abs(l2 - l0) > tol)
                return  false;
            const   real    sq  =   l0 * l0 * real(1e-4);
            if (std::abs(glm::dot(c0,c1)) > sq || std::abs(glm::dot(c0,c2)) > sq || std::abs(glm::dot(c1,c2)) > sq)
                return  false;
            /// 镜像(行列式为负)会反转轮廓绕向,扫掠体法线朝内,回退面片
            return  glm::dot(glm::cross(c0,c1),c2) > real(0);
        }
        /// <summary>
        /// 尝试按参数化几何生成精确扫掠实体
        /// </summary>
        /// <param name="mesh">源网格(取绑定的 FEGeometry)</param>
        /// <param name="world">世界变换矩阵</param>
        /// <param name="solid">输出实体</param>
        /// <returns>true 表示可表示为 EXTRUDED/REVOLVED_AREA_SOLID</returns>
        bool    buildExact(FEMesh* mesh,const mat4r& world,Solid& solid)
        {
            FEGeometry*     geo =   mesh != nullptr ? mesh->geometry() : nullptr;
            if (geo == nullptr || !uniformFrame(world))
                return  false;

            /// 均匀缩放系数(uniformFrame 已保证三轴一致)
            const   real    scale   =   glm::length(real3(world * real4(real(1),real(0),real(0),real(0))));
            auto    xf  =   [&](const real3& p) -> real3
            {
                return  toStep(real3(world * real4(p,real(1.0))));
            };
            auto    xd  =   [&](const real3& d) -> real3
            {
                const   real3   v   =   toStep(real3(world * real4(d,real(0))));
                const   real    len =   glm::length(v);
                return  len > real(1e-12) ? v / len : real3(real(0));
            };

            real3s  profile;
            if (auto box = dynamic_cast<FEGeometryBox*>(geo))
            {
                const   auto&   p   =   box->param();
                const   real    hx  =   real(p._size.x) * real(0.5);
                const   real    hy  =   real(p._size.y) * real(0.5);
                const   real    hz  =   real(p._size.z) * real(0.5);
                if (hx <= real(0) || hy <= real(0) || hz <= real(0))
                    return  false;
                /// 矩形轮廓位于 z=-hz,沿 +Z 拉伸 2*hz,得到以原点为中心的立方体
                profile =   {   real3(-hx,-hy,-hz), real3(hx,-hy,-hz), real3(hx,hy,-hz), real3(-hx,hy,-hz)   };
                for (auto& pt : profile)
                    pt  =   xf(pt);
                solid._shape    =   EShape::Extruded;
                solid._dir      =   xd(real3(0,0,1));
            }
            else if (auto extrude = dynamic_cast<FEGeometryExtrude*>(geo))
            {
                const   auto&   p   =   extrude->param();
                /// 只有闭合且带端盖的拉伸才是实体,开放轮廓回退面片
                if (!p.closed || !p.capped || p.depth <= 0.0f || p.points.size() < 3)
                    return  false;
                profile.reserve(p.points.size());
                for (auto& pt : p.points)
                    profile.emplace_back(xf(real3(real(pt.x),real(pt.y),real(0))));
                solid._shape    =   EShape::Extruded;
                solid._dir      =   xd(real3(0,0,1));
            }
            else if (auto pyramid = dynamic_cast<FEGeometryPyramid*>(geo))
            {
                /// 四棱锥(金字塔): 圆柱的 radialSegments=4 特化,输出平面多面体
                const   auto&   p   =   pyramid->param();
                const   real    h   =   real(p.height) * real(0.5);
                const   real    rb  =   real(p.radiusBottom);
                const   real    rt  =   real(p.radiusTop);
                if (p.radialSegments != 4 || p.openEnded || h <= real(0) || rb <= real(0) || rt < real(0)
                    || std::abs(double(p.thetaLength) - double(TWO_PI)) > 1e-4)
                    return  false;
                real3s  bot(4);
                for (uint k = 0; k < 4; k++)
                {
                    const   real    th  =   real(p.thetaStart) + real(k) * real(PI) * real(0.5);
                    bot[k]  =   real3(rb * std::sin(th), -h, rb * std::cos(th));
                }
                for (auto& pt : bot)
                    pt  =   xf(pt);
                solid._faces.push_back({ bot });
                if (rt > real(0))
                {
                    real3s  top(4);
                    for (uint k = 0; k < 4; k++)
                    {
                        const   real    th  =   real(p.thetaStart) + real(k) * real(PI) * real(0.5);
                        top[k]  =   xf(real3(rt * std::sin(th), h, rt * std::cos(th)));
                    }
                    solid._faces.push_back({ top });
                    for (uint k = 0; k < 4; k++)
                    {
                        const   uint    n   =   (k + 1) % 4;
                        solid._faces.push_back(Face{ real3s{ bot[k], bot[n], top[n], top[k] } });
                    }
                }
                else
                {
                    const   real3   apex    =   xf(real3(real(0),h,real(0)));
                    for (uint k = 0; k < 4; k++)
                        solid._faces.push_back(Face{ real3s{ bot[k], bot[(k + 1) % 4], apex } });
                }
                orientFaces(solid._faces);
                solid._shape    =   EShape::Brep;
            }
            else if (auto cylinder = dynamic_cast<FEGeometryCylinder*>(geo))
            {
                /// 圆柱与圆锥共用参数(圆锥的 radiusTop 为 0)
                const   auto&   p   =   cylinder->param();
                const   real    h   =   real(p.height) * real(0.5);
                const   real    rb  =   real(p.radiusBottom);
                const   real    rt  =   real(p.radiusTop);
                if (p.openEnded || h <= real(0) || rb < real(0) || rt < real(0) || (rb <= real(0) && rt <= real(0)))
                    return  false;
                /// REVOLVED_AREA_SOLID 只表达整圈回转,部分圆柱回退面片
                if (std::abs(double(p.thetaLength) - double(TWO_PI)) > 1e-4)
                    return  false;
                if (rb > real(0) && rt > real(0))
                    profile =   {   real3(0,-h,0), real3(rb,-h,0), real3(rt,h,0), real3(0,h,0)   };
                else if (rb > real(0))
                    profile =   {   real3(0,-h,0), real3(rb,-h,0), real3(0,h,0)   };
                else
                    profile =   {   real3(0,-h,0), real3(rt,h,0), real3(0,h,0)   };
                for (auto& pt : profile)
                    pt  =   xf(pt);
                solid._shape        =   EShape::Revolved;
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,1,0));
            }
            else if (auto sphere = dynamic_cast<FEGeometrySphere*>(geo))
            {
                const   auto&   p   =   sphere->param();
                const   real    r   =   real(p.radius);
                /// 只有完整球面可由整圈回转表达
                if (r <= real(0)
                    || std::abs(double(p.phiLength) - double(TWO_PI))  > 1e-4
                    || std::abs(double(p.thetaStart))                  > 1e-4
                    || std::abs(double(p.thetaLength) - double(PI))    > 1e-4)
                    return  false;

                /// 轮廓 = 过 +X 的半圆弧 + 沿 Y 轴的直径线段,绕 Y 轴回转成球
                solid._shape        =   EShape::Revolved;
                solid._profileKind  =   EProfile::Arc;
                solid._arcCenter    =   xf(real3(real(0)));
                solid._arcXDir      =   xd(real3(1,0,0));
                solid._arcNormal    =   xd(real3(0,0,1));
                solid._arcRadius    =   r * scale;
                solid._arcRadius2   =   solid._arcRadius;
                solid._arcStart     =   real(-PI) * real(0.5);
                solid._arcEnd       =   real(PI) * real(0.5);
                profile             =   {   xf(real3(0,r,0)), xf(real3(0,-r,0))   };
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,1,0));
            }
            else if (auto lathe = dynamic_cast<FEGeometryLathe*>(geo))
            {
                const   auto&   p   =   lathe->param();
                if (p.points.size() < 2 || std::abs(double(p.phiLength) - double(TWO_PI)) > 1e-4)
                    return  false;
                /// 轮廓两端必须落在旋转轴上,回转面才闭合为实体
                if (std::abs(p.points.front().x) > 1e-4f || std::abs(p.points.back().x) > 1e-4f)
                    return  false;
                profile.reserve(p.points.size());
                for (auto& pt : p.points)
                {
                    if (pt.x < 0.0f)
                        return  false;
                    profile.emplace_back(xf(real3(real(pt.x),real(pt.y),real(0))));
                }
                solid._shape        =   EShape::Revolved;
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,1,0));
            }
            else if (auto prcn = dynamic_cast<FEGeometryPRCN*>(geo))
            {
                const   auto&   p   =   prcn->param();
                const   real    h   =   real(p.height) * real(0.5);
                const   real    rb  =   real(p.bottomRadius);
                const   real    rt  =   real(p.topRadius);
                /// 上下圆同轴且不倾斜时才是回转体
                if (h <= real(0) || rb < real(0) || rt < real(0) || (rb <= real(0) && rt <= real(0))
                    || std::abs(p.xOffset) > 1e-6f || std::abs(p.yOffset) > 1e-6f
                    || std::abs(p.bottomTiltX) > 1e-6f || std::abs(p.bottomTiltY) > 1e-6f
                    || std::abs(p.topTiltX) > 1e-6f || std::abs(p.topTiltY) > 1e-6f)
                    return  false;
                if (rb > real(0) && rt > real(0))
                    profile =   {   real3(0,-h,0), real3(rb,-h,0), real3(rt,h,0), real3(0,h,0)   };
                else if (rb > real(0))
                    profile =   {   real3(0,-h,0), real3(rb,-h,0), real3(0,h,0)   };
                else
                    profile =   {   real3(0,-h,0), real3(rt,h,0), real3(0,h,0)   };
                for (auto& pt : profile)
                    pt  =   xf(pt);
                solid._shape        =   EShape::Revolved;
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,1,0));
            }
            else if (auto prrt = dynamic_cast<FEGeometryPRRT*>(geo))
            {
                const   auto&   p   =   prrt->param();
                const   real    h   =   real(p.height) * real(0.5);
                const   real    ri  =   real(p.innerRadius);
                const   real    ro  =   real(p.outerRadius);
                if (h <= real(0) || ri < real(0) || ro <= ri
                    || std::abs(double(p.arcAngle) - double(TWO_PI)) > 1e-4)
                    return  false;
                profile =   {   real3(ri,-h,0), real3(ro,-h,0), real3(ro,h,0), real3(ri,h,0)   };
                for (auto& pt : profile)
                    pt  =   xf(pt);
                solid._shape        =   EShape::Revolved;
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,1,0));
            }
            else if (auto torus = dynamic_cast<FEGeometryTorus*>(geo))
            {
                const   auto&   p   =   torus->param();
                if (real(p.radius) <= real(0) || real(p.tube) <= real(0)
                    || std::abs(double(p.arc) - double(TWO_PI)) > 1e-4)
                    return  false;
                /// 截面圆位于 XZ 平面,圆心偏轴 radius,绕 Z 轴回转成圆环
                solid._shape        =   EShape::Revolved;
                solid._profileKind  =   EProfile::Circle;
                solid._arcCenter    =   xf(real3(real(p.radius),real(0),real(0)));
                solid._arcXDir      =   xd(real3(1,0,0));
                solid._arcNormal    =   xd(real3(0,1,0));
                solid._arcRadius    =   real(p.tube) * scale;
                solid._arcRadius2   =   solid._arcRadius;
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,0,1));
            }
            else if (auto prdh = dynamic_cast<FEGeometryPRDH*>(geo))
            {
                const   auto&   p   =   prdh->param();
                const   real    r   =   real(p.radius);
                const   real    h   =   real(p.height);
                if (r <= real(0) || h <= real(0))
                    return  false;
                /// 赤道半径 r、极轴半轴 h 的半椭圆绕 Y 轴回转成椭球
                solid._shape        =   EShape::Revolved;
                solid._profileKind  =   EProfile::Arc;
                solid._arcCenter    =   xf(real3(real(0)));
                solid._arcXDir      =   xd(real3(1,0,0));
                solid._arcNormal    =   xd(real3(0,0,1));
                solid._arcRadius    =   r * scale;
                solid._arcRadius2   =   h * scale;
                solid._arcStart     =   real(-PI) * real(0.5);
                solid._arcEnd       =   real(PI) * real(0.5);
                profile             =   {   xf(real3(0,h,0)), xf(real3(0,-h,0))   };
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,1,0));
            }
            else if (auto prcp = dynamic_cast<FEGeometryPRCP*>(geo))
            {
                const   auto&   p   =   prcp->param();
                const   real    R   =   real(p.radius);
                const   real    cap =   real(p.height);
                if (R <= real(0) || cap <= real(0) || cap >= R * real(2))
                    return  false;
                /// 球心 (0, -(R-cap)), 球冠顶点 (0, cap), 底面圆位于 y=0
                const   real    cosT    =   (R - cap) / R;
                const   real    thetaMax=   std::acos((std::min)(real(1), (std::max)(real(-1), cosT)));
                const   real    rim     =   R * std::sin(thetaMax);
                const   real    tStart  =   std::atan2(R - cap, rim);
                if (rim <= real(0))
                    return  false;
                solid._shape        =   EShape::Revolved;
                solid._profileKind  =   EProfile::Arc;
                solid._arcCenter    =   xf(real3(real(0),-(R - cap),real(0)));
                solid._arcXDir      =   xd(real3(1,0,0));
                solid._arcNormal    =   xd(real3(0,0,1));
                solid._arcRadius    =   R * scale;
                solid._arcRadius2   =   solid._arcRadius;
                solid._arcStart     =   tStart;
                solid._arcEnd       =   real(PI) * real(0.5);
                /// 闭合线: 顶点 → 底面圆心 → 底面圆边缘(与圆弧起点重合)
                profile             =   {   xf(real3(real(0),cap,real(0))), xf(real3(real(0))), xf(real3(rim,real(0),real(0)))   };
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,1,0));
            }
            else if (auto ellipsoid = dynamic_cast<FEGeometryEllipsoidEGM*>(geo))
            {
                const   auto&   p   =   ellipsoid->param();
                const   real    a   =   real(p._size.x) * real(0.5);
                const   real    b   =   real(p._size.y) * real(0.5);
                const   real    c   =   real(p._size.z) * real(0.5);
                /// 只有 X/Z 半轴相等时才是绕 Y 轴的回转椭球
                if (a <= real(0) || b <= real(0) || c <= real(0) || std::abs(a - c) > real(1e-6))
                    return  false;
                solid._shape        =   EShape::Revolved;
                solid._profileKind  =   EProfile::Arc;
                solid._arcCenter    =   xf(real3(real(0)));
                solid._arcXDir      =   xd(real3(1,0,0));
                solid._arcNormal    =   xd(real3(0,0,1));
                solid._arcRadius    =   a * scale;
                solid._arcRadius2   =   b * scale;
                solid._arcStart     =   real(-PI) * real(0.5);
                solid._arcEnd       =   real(PI) * real(0.5);
                profile             =   {   xf(real3(0,b,0)), xf(real3(0,-b,0))   };
                solid._axisOrigin   =   xf(real3(real(0)));
                solid._axisDir      =   xd(real3(0,1,0));
            }
            else if (auto prpy = dynamic_cast<FEGeometryPRPY*>(geo))
            {
                /// 棱台: 上下矩形面 + 4 个梯形侧面
                const   auto&   p   =   prpy->param();
                const   real    h   =   real(p.height) * real(0.5);
                const   real    bx  =   real(p.bottomXlen) * real(0.5);
                const   real    by  =   real(p.bottomYlen) * real(0.5);
                const   real    tx  =   real(p.topXlen) * real(0.5);
                const   real    ty  =   real(p.topYlen) * real(0.5);
                const   real    ox  =   real(p.xOffset);
                const   real    oy  =   real(p.yOffset);
                if (h <= real(0) || bx <= real(0) || by <= real(0) || tx <= real(0) || ty <= real(0))
                    return  false;
                const   real3s  b   =   {   xf(real3(-bx,-h,-by)), xf(real3(bx,-h,-by)), xf(real3(bx,-h,by)), xf(real3(-bx,-h,by))   };
                const   real3s  t   =   {   xf(real3(-tx+ox,h,-ty+oy)), xf(real3(tx+ox,h,-ty+oy)), xf(real3(tx+ox,h,ty+oy)), xf(real3(-tx+ox,h,ty+oy))   };
                solid._faces.push_back(Face{ real3s{ b[0], b[1], b[2], b[3] } });
                solid._faces.push_back(Face{ real3s{ t[0], t[1], t[2], t[3] } });
                for (uint k = 0; k < 4; k++)
                {
                    const   uint    n   =   (k + 1) % 4;
                    solid._faces.push_back(Face{ real3s{ b[k], b[n], t[n], t[k] } });
                }
                orientFaces(solid._faces);
                solid._shape    =   EShape::Brep;
            }
            else if (auto plane = dynamic_cast<FEGeometryPlane*>(geo))
            {
                /// 平面面片: XY 平面上的矩形,输出曲面模型
                const   auto&   p   =   plane->param();
                const   real    w   =   real(p._width) * real(0.5);
                const   real    hh  =   real(p._height) * real(0.5);
                if (w <= real(0) || hh <= real(0))
                    return  false;
                solid._faces.push_back(Face{ real3s{ xf(real3(-w,-hh,real(0))), xf(real3(w,-hh,real(0))), xf(real3(w,hh,real(0))), xf(real3(-w,hh,real(0))) } });
                solid._shape    =   EShape::Surface;
            }
            else if (auto sweep = dynamic_cast<FEGeometrySweep*>(geo))
            {
                /// 扫掠曲面: 直接按网格顶点切分截面环,输出直纹曲面壳
                const   auto&   p   =   sweep->param();
                if (p.profile.size() < 2)
                    return  false;
                const   uint    tubular =   (std::max)(1u,p.tubularSegments);
                if (!buildRings(mesh,world,tubular + 1,uint(p.profile.size()),p.closedProfile,solid._rings))
                    return  false;
                solid._closedProfile    =   p.closedProfile;
                solid._shape            =   EShape::Shell;
            }
            else if (auto tube = dynamic_cast<FEGeometryTube*>(geo))
            {
                /// 管道曲面: 圆截面环,输出直纹曲面壳
                const   auto&   p   =   tube->param();
                if (real(p.radius) <= real(0))
                    return  false;
                const   uint    tubular =   (std::max)(1u,p.tubularSegments);
                const   uint    radial  =   (std::max)(3u,p.radialSegments);
                if (!buildRings(mesh,world,tubular + 1,radial,true,solid._rings))
                    return  false;
                solid._closedProfile    =   true;
                solid._shape            =   EShape::Shell;
            }
            else if (auto loft = dynamic_cast<FEGeometryLoft*>(geo))
            {
                /// 放样曲面: 截面点直接作为环,输出直纹曲面壳
                const   auto&   p   =   loft->param();
                if (p.sections.size() < 2 || p.sections[0].size() < 2)
                    return  false;
                const   size_t  m   =   p.sections[0].size();
                for (auto& s : p.sections)
                {
                    if (s.size() != m)
                        return  false;
                }
                for (auto& s : p.sections)
                {
                    real3s  r;
                    r.reserve(m);
                    for (auto& q : s)
                        r.push_back(xf(real3(q)));
                    solid._rings.push_back(std::move(r));
                }
                if (p.closed)
                    solid._rings.push_back(solid._rings.front());
                solid._closedProfile    =   p.closedProfile;
                solid._shape            =   EShape::Shell;
            }
            else
                return  false;

            solid._profile  =   std::move(profile);
            return  true;
        }
        /// <summary>
        /// 读取网格的独立位置属性并烘焙世界变换
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="world">世界变换矩阵</param>
        /// <param name="out">输出顶点(STEP 坐标系)</param>
        /// <returns>true 表示读取成功</returns>
        bool    meshPositions(const FEMesh* mesh,const mat4r& world,real3s& out)
        {
            const   float3* positions   =   nullptr;
            uint            count       =   0;
            for (auto& var : mesh->buffers())
            {
                if (var.attr().slot() == IS_VERTEX_POS && var.attr().format() == FMT_R32G32B32_FLOAT)
                {
                    positions   =   (const float3*)var.data();
                    count       =   var.count();
                    break;
                }
            }
            if (positions == nullptr || count == 0)
                return  false;
            out.reserve(count);
            for (uint i = 0; i < count; i++)
            {
                const   float3& p   =   positions[i];
                out.push_back(toStep(real3(world * real4(real(p.x),real(p.y),real(p.z),real(1.0)))));
            }
            return  true;
        }
        /// <summary>
        /// 按截面环切分网格顶点(闭合截面在每环末尾多一个重复点)
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="world">世界变换矩阵</param>
        /// <param name="ringCount">环数量</param>
        /// <param name="ringSize">每环有效点数(不含重复首点)</param>
        /// <param name="closedProfile">截面是否闭合</param>
        /// <param name="rings">输出截面环列表</param>
        /// <returns>true 表示顶点数与布局匹配</returns>
        bool    buildRings(const FEMesh* mesh,const mat4r& world,uint ringCount,uint ringSize,bool closedProfile,Rings& rings)
        {
            real3s  pts;
            if (!meshPositions(mesh,world,pts))
                return  false;
            const   size_t  stride  =   size_t(ringSize) + (closedProfile ? 1u : 0u);
            if (stride == 0 || pts.size() != size_t(ringCount) * stride)
                return  false;
            rings.clear();
            rings.resize(ringCount);
            for (uint r = 0; r < ringCount; r++)
            {
                rings[r].reserve(ringSize);
                for (uint j = 0; j < ringSize; j++)
                    rings[r].push_back(pts[r * stride + j]);
            }
            return  true;
        }
        /// <summary>
        /// 计算多边形环的单位法线(Newell 法)
        /// </summary>
        /// <param name="loop">多边形顶点环</param>
        /// <returns>单位法线,退化时返回零向量</returns>
        static  real3   polygonNormal(const real3s& loop)
        {
            real3           n   =   real3(real(0));
            const   size_t  m   =   loop.size();
            for (size_t i = 0; i < m; i++)
            {
                const   real3&  a   =   loop[i];
                const   real3&  b   =   loop[(i + 1) % m];
                n.x += (a.y - b.y) * (a.z + b.z);
                n.y += (a.z - b.z) * (a.x + b.x);
                n.z += (a.x - b.x) * (a.y + b.y);
            }
            const   real    len =   glm::length(n);
            return  len > real(1e-12) ? n / len : real3(real(0));
        }
        /// <summary>
        /// 统一平面多面体的面绕向,使法线朝外
        /// </summary>
        /// <param name="faces">多边形面列表(就地修改)</param>
        static  void    orientFaces(Faces& faces)
        {
            real3           center  =   real3(real(0));
            size_t          total   =   0;
            for (auto& f : faces)
            {
                for (auto& p : f._loop)
                {
                    center += p;
                    total++;
                }
            }
            if (total == 0)
                return;
            center /= real(total);
            for (auto& f : faces)
            {
                if (f._loop.size() < 3)
                    continue;
                real3   fc  =   real3(real(0));
                for (auto& p : f._loop)
                    fc += p;
                fc /= real(f._loop.size());
                const   real3   n   =   polygonNormal(f._loop);
                if (glm::dot(n,fc - center) < real(0))
                    std::reverse(f._loop.begin(),f._loop.end());
            }
        }
        /// <summary>
        /// 从网格提取三角面片并烘焙世界变换
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="world">世界变换矩阵</param>
        /// <param name="tris">输出三角面片</param>
        /// <returns>true 表示提取到至少一个面片</returns>
        bool    extractTriangles(const FEMesh* mesh,const mat4r& world,Triangles& tris)
        {
            /// 仅支持独立存放的 float3 位置属性(与 glTF 写出器约定一致)
            const   float3* positions   =   nullptr;
            uint            count       =   0;
            for (auto& var : mesh->buffers())
            {
                if (var.attr().slot() == IS_VERTEX_POS && var.attr().format() == FMT_R32G32B32_FLOAT)
                {
                    positions   =   (const float3*)var.data();
                    count       =   var.count();
                    break;
                }
            }
            if (positions == nullptr || count == 0)
            {
                LOG_DBG("STEP: skip mesh without float3 position attribute");
                return  false;
            }

            uints   indices;
            for (auto& var : mesh->primitives())
            {
                /// 只输出三角形图元,其余拓扑跳过
                if (var->primitive() != PRI_TRIANGLES)
                    continue;
                if (auto p = dynamic_cast<const FEDrawElementUint8*>(var.get()))
                    indices.insert(indices.end(),p->index().begin(),p->index().end());
                else if (auto p16 = dynamic_cast<const FEDrawElementUint16*>(var.get()))
                    indices.insert(indices.end(),p16->index().begin(),p16->index().end());
                else if (auto p32 = dynamic_cast<const FEDrawElementUint32*>(var.get()))
                    indices.insert(indices.end(),p32->index().begin(),p32->index().end());
            }
            if (indices.empty())
                indices.resize(count);

            auto    transform   =   [&](uint32 index) -> real3
            {
                const   float3& p   =   positions[index];
                const   real4   wp  =   world * real4(real(p.x),real(p.y),real(p.z),real(1.0));
                return  toStep(real3(wp));
            };

            for (size_t i = 0; i + 2 < indices.size(); i += 3)
            {
                if (indices[i] >= count || indices[i + 1] >= count || indices[i + 2] >= count)
                    continue;
                Triangle    tri;
                tri._p[0]   =   transform(indices[i]);
                tri._p[1]   =   transform(indices[i + 1]);
                tri._p[2]   =   transform(indices[i + 2]);
                tris.push_back(tri);
            }
            return  !tris.empty();
        }
        /// <summary>
        /// 输出一个 faceted_brep 实体(顶点焊接 + 三角面片壳)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">面片实体数据</param>
        /// <returns>FACETED_BREP 实体编号,无有效面片时返回 0</returns>
        uint32  emitSolid(Strings& entities,const Solid& solid)
        {
            /// 参数化几何优先输出精确扫掠实体
            if (solid._shape == EShape::Extruded)
                return  emitExtruded(entities,solid);
            if (solid._shape == EShape::Revolved)
                return  emitRevolved(entities,solid);
            if (solid._shape == EShape::Brep)
                return  emitPlanarSolid(entities,solid);
            if (solid._shape == EShape::Surface)
                return  emitPlanarSurface(entities,solid);
            if (solid._shape == EShape::Shell)
                return  emitShell(entities,solid);

            /// 量化坐标 -> VERTEX_POINT 实体编号,复用以保证壳内边共享
            VertexMap   vertices;
            uints   faces;

            auto    vertexOf    =   [&](const real3& p) -> uint32
            {
                const   VertexKey   key =
                {
                    int64(std::llround(p.x * 1e6)),
                    int64(std::llround(p.y * 1e6)),
                    int64(std::llround(p.z * 1e6))
                };
                auto    itr =   vertices.find(key);
                if (itr != vertices.end())
                    return  itr->second;

                const   uint32  point   =   add(entities,"CARTESIAN_POINT('',(" + num(p.x) + "," + num(p.y) + "," + num(p.z) + "))");
                const   uint32  vertex  =   add(entities,"VERTEX_POINT(''," + ref(point) + ")");
                vertices.emplace(key,vertex);
                return  vertex;
            };

            for (auto& tri : solid._tris)
            {
                const   uint32  a   =   vertexOf(tri._p[0]);
                const   uint32  b   =   vertexOf(tri._p[1]);
                const   uint32  c   =   vertexOf(tri._p[2]);
                /// 焊接后退化的三角形跳过,避免非法环
                if (a == b || b == c || a == c)
                    continue;

                const   uint32  loop    =   add(entities,"POLY_LOOP('',(" + ref(a) + "," + ref(b) + "," + ref(c) + "," + ref(a) + "))");
                const   uint32  bound   =   add(entities,"FACE_OUTER_BOUND(''," + ref(loop) + ",.T.)");
                faces.push_back(add(entities,"FACE('',(" + ref(bound) + "),.T.)"));
            }
            if (faces.empty())
                return  0;

            String  faceRefs;
            for (size_t i = 0; i < faces.size(); i++)
            {
                if (i != 0)
                    faceRefs += ",";
                faceRefs += ref(faces[i]);
            }
            const   uint32  shell   =   add(entities,"CLOSED_SHELL('',(" + faceRefs + "))");
            return  add(entities,"FACETED_BREP('" + escape(solid._name) + "'," + ref(shell) + ")");
        }
        /// <summary>
        /// 输出平面多面体(共享顶点/边的 MANIFOLD_SOLID_BREP)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">多面体数据</param>
        /// <returns>MANIFOLD_SOLID_BREP 实体编号,失败返回 0</returns>
        uint32  emitPlanarSolid(Strings& entities,const Solid& solid)
        {
            if (solid._faces.size() < 4)
                return  0;

            VertexMap       vertices;
            VertexPointMap  pointOf;
            VertexCoordMap  coords;
            EdgeMap         edges;
            uints           faces;

            auto    vertexOf    =   [&](const real3& p) -> uint32
            {
                const   VertexKey   key =
                {
                    int64(std::llround(p.x * 1e6)),
                    int64(std::llround(p.y * 1e6)),
                    int64(std::llround(p.z * 1e6))
                };
                auto    itr =   vertices.find(key);
                if (itr != vertices.end())
                    return  itr->second;
                const   uint32  point   =   add(entities,"CARTESIAN_POINT('',(" + num(p.x) + "," + num(p.y) + "," + num(p.z) + "))");
                const   uint32  vertex  =   add(entities,"VERTEX_POINT(''," + ref(point) + ")");
                vertices.emplace(key,vertex);
                pointOf.emplace(vertex,point);
                coords.emplace(vertex,p);
                return  vertex;
            };
            auto    edgeOf  =   [&](uint32 a,uint32 b) -> uint32
            {
                const   uint32  lo  =   (std::min)(a,b);
                const   uint32  hi  =   (std::max)(a,b);
                const   EdgeKey key =   { lo,hi };
                auto    itr =   edges.find(key);
                if (itr != edges.end())
                    return  itr->second;
                const   real3   pa  =   coords[lo];
                const   real3   d   =   coords[hi] - pa;
                const   real    len =   glm::length(d);
                if (len <= real(1e-12))
                    return  0;
                const   uint32  dir =   add(entities,"DIRECTION('',(" + num(d.x / len) + "," + num(d.y / len) + "," + num(d.z / len) + "))");
                const   uint32  vec =   add(entities,"VECTOR(''," + ref(dir) + "," + num(len) + ")");
                const   uint32  line=   add(entities,"LINE(''," + ref(pointOf[lo]) + "," + ref(vec) + ")");
                const   uint32  edge=   add(entities,"EDGE_CURVE(''," + ref(lo) + "," + ref(hi) + "," + ref(line) + ",.T.)");
                edges.emplace(key,edge);
                return  edge;
            };

            for (auto& f : solid._faces)
            {
                /// 顶点焊接并去除相邻重复点
                uints   loop;
                loop.reserve(f._loop.size());
                for (auto& p : f._loop)
                {
                    const   uint32  v   =   vertexOf(p);
                    if (loop.empty() || loop.back() != v)
                        loop.push_back(v);
                }
                while (loop.size() > 1 && loop.front() == loop.back())
                    loop.pop_back();
                if (loop.size() < 3)
                    continue;

                uints   oriented;
                bool    ok  =   true;
                for (size_t i = 0; i < loop.size(); i++)
                {
                    const   uint32  a   =   loop[i];
                    const   uint32  b   =   loop[(i + 1) % loop.size()];
                    const   uint32  e   =   edgeOf(a,b);
                    if (e == 0)
                    {
                        ok  =   false;
                        break;
                    }
                    const   bool    fwd =   a < b;
                    oriented.push_back(add(entities,"ORIENTED_EDGE('',*,*," + ref(e) + ",." + String(fwd ? "T" : "F") + ".)"));
                }
                if (!ok || oriented.size() < 3)
                    continue;

                String  loopRefs;
                for (size_t i = 0; i < oriented.size(); i++)
                {
                    if (i != 0)
                        loopRefs += ",";
                    loopRefs += ref(oriented[i]);
                }
                const   uint32  loopId  =   add(entities,"EDGE_LOOP('',(" + loopRefs + "))");
                const   uint32  bound   =   add(entities,"FACE_OUTER_BOUND(''," + ref(loopId) + ",.T.)");

                const   real3   n       =   polygonNormal(f._loop);
                const   real3   xdir    =   f._loop.size() >= 2 ? glm::normalize(f._loop[1] - f._loop[0]) : real3(real(0));
                if (glm::length(n) <= real(1e-12) || glm::length(xdir) <= real(1e-12))
                    continue;
                const   uint32  pt      =   add(entities,"CARTESIAN_POINT('',(" + num(f._loop[0].x) + "," + num(f._loop[0].y) + "," + num(f._loop[0].z) + "))");
                const   uint32  nd      =   add(entities,"DIRECTION('',(" + num(n.x) + "," + num(n.y) + "," + num(n.z) + "))");
                const   uint32  xd      =   add(entities,"DIRECTION('',(" + num(xdir.x) + "," + num(xdir.y) + "," + num(xdir.z) + "))");
                const   uint32  pl      =   add(entities,"AXIS2_PLACEMENT_3D(''," + ref(pt) + "," + ref(nd) + "," + ref(xd) + ")");
                const   uint32  plane   =   add(entities,"PLANE(''," + ref(pl) + ")");
                faces.push_back(add(entities,"ADVANCED_FACE('',(" + ref(bound) + ")," + ref(plane) + ",.T.)"));
            }
            if (faces.empty())
                return  0;

            String  faceRefs;
            for (size_t i = 0; i < faces.size(); i++)
            {
                if (i != 0)
                    faceRefs += ",";
                faceRefs += ref(faces[i]);
            }
            const   uint32  shell   =   add(entities,"CLOSED_SHELL('',(" + faceRefs + "))");
            return  add(entities,"MANIFOLD_SOLID_BREP('" + escape(solid._name) + "'," + ref(shell) + ")");
        }
        /// <summary>
        /// 输出单个平面面片(独立顶点/边)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="loop">多边形环</param>
        /// <returns>ADVANCED_FACE 实体编号,失败返回 0</returns>
        uint32  emitPlanarFace(Strings& entities,const real3s& loop)
        {
            if (loop.size() < 3)
                return  0;

            uints   verts;
            verts.reserve(loop.size());
            for (auto& p : loop)
            {
                const   uint32  point   =   add(entities,"CARTESIAN_POINT('',(" + num(p.x) + "," + num(p.y) + "," + num(p.z) + "))");
                verts.push_back(add(entities,"VERTEX_POINT(''," + ref(point) + ")"));
            }

            uints   oriented;
            for (size_t i = 0; i < loop.size(); i++)
            {
                const   real3&  a   =   loop[i];
                const   real3&  b   =   loop[(i + 1) % loop.size()];
                const   real3   d   =   b - a;
                const   real    len =   glm::length(d);
                if (len <= real(1e-12))
                    return  0;
                const   uint32  pt  =   add(entities,"CARTESIAN_POINT('',(" + num(a.x) + "," + num(a.y) + "," + num(a.z) + "))");
                const   uint32  dir =   add(entities,"DIRECTION('',(" + num(d.x / len) + "," + num(d.y / len) + "," + num(d.z / len) + "))");
                const   uint32  vec =   add(entities,"VECTOR(''," + ref(dir) + "," + num(len) + ")");
                const   uint32  line=   add(entities,"LINE(''," + ref(pt) + "," + ref(vec) + ")");
                const   uint32  edge=   add(entities,"EDGE_CURVE(''," + ref(verts[i]) + "," + ref(verts[(i + 1) % loop.size()]) + "," + ref(line) + ",.T.)");
                oriented.push_back(add(entities,"ORIENTED_EDGE('',*,*," + ref(edge) + ",.T.)"));
            }

            String  loopRefs;
            for (size_t i = 0; i < oriented.size(); i++)
            {
                if (i != 0)
                    loopRefs += ",";
                loopRefs += ref(oriented[i]);
            }
            const   uint32  loopId  =   add(entities,"EDGE_LOOP('',(" + loopRefs + "))");
            const   uint32  bound   =   add(entities,"FACE_OUTER_BOUND(''," + ref(loopId) + ",.T.)");

            const   real3   n       =   polygonNormal(loop);
            const   real3   xdir    =   glm::normalize(loop[1] - loop[0]);
            if (glm::length(n) <= real(1e-12) || glm::length(xdir) <= real(1e-12))
                return  0;
            const   uint32  pt      =   add(entities,"CARTESIAN_POINT('',(" + num(loop[0].x) + "," + num(loop[0].y) + "," + num(loop[0].z) + "))");
            const   uint32  nd      =   add(entities,"DIRECTION('',(" + num(n.x) + "," + num(n.y) + "," + num(n.z) + "))");
            const   uint32  xd      =   add(entities,"DIRECTION('',(" + num(xdir.x) + "," + num(xdir.y) + "," + num(xdir.z) + "))");
            const   uint32  pl      =   add(entities,"AXIS2_PLACEMENT_3D(''," + ref(pt) + "," + ref(nd) + "," + ref(xd) + ")");
            const   uint32  plane   =   add(entities,"PLANE(''," + ref(pl) + ")");
            return  add(entities,"ADVANCED_FACE('',(" + ref(bound) + ")," + ref(plane) + ",.T.)");
        }
        /// <summary>
        /// 输出开放平面面片模型
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">面片数据</param>
        /// <returns>SHELL_BASED_SURFACE_MODEL 实体编号</returns>
        uint32  emitPlanarSurface(Strings& entities,const Solid& solid)
        {
            uints   faces;
            for (auto& f : solid._faces)
            {
                const   uint32  id  =   emitPlanarFace(entities,f._loop);
                if (id != 0)
                    faces.push_back(id);
            }
            if (faces.empty())
                return  0;

            String  faceRefs;
            for (size_t i = 0; i < faces.size(); i++)
            {
                if (i != 0)
                    faceRefs += ",";
                faceRefs += ref(faces[i]);
            }
            const   uint32  shell   =   add(entities,"OPEN_SHELL('',(" + faceRefs + "))");
            return  add(entities,"SHELL_BASED_SURFACE_MODEL('" + escape(solid._name) + "',(" + ref(shell) + "))");
        }
        /// <summary>
        /// 输出直纹曲面壳(截面环两两之间生成双线性曲面片)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">截面环数据</param>
        /// <returns>SHELL_BASED_SURFACE_MODEL 实体编号</returns>
        uint32  emitShell(Strings& entities,const Solid& solid)
        {
            if (solid._rings.size() < 2)
                return  0;
            const   size_t  n   =   solid._rings.front().size();
            if (n < 2)
                return  0;

            uints   faces;
            for (size_t i = 0; i + 1 < solid._rings.size(); i++)
            {
                if (solid._rings[i].size() != n || solid._rings[i + 1].size() != n)
                    return  0;
                const   size_t  segs    =   solid._closedProfile ? n : n - 1;
                for (size_t j = 0; j < segs; j++)
                {
                    const   size_t  j2  =   (j + 1) % n;
                    const   uint32  id  =   emitBilinearFace(entities,solid._rings[i][j],solid._rings[i][j2],
                                                            solid._rings[i + 1][j2],solid._rings[i + 1][j]);
                    if (id != 0)
                        faces.push_back(id);
                }
            }
            if (faces.empty())
                return  0;

            String  faceRefs;
            for (size_t i = 0; i < faces.size(); i++)
            {
                if (i != 0)
                    faceRefs += ",";
                faceRefs += ref(faces[i]);
            }
            const   uint32  shell   =   add(entities,"OPEN_SHELL('',(" + faceRefs + "))");
            return  add(entities,"SHELL_BASED_SURFACE_MODEL('" + escape(solid._name) + "',(" + ref(shell) + "))");
        }
        /// <summary>
        /// 输出双线性曲面片(1x1 次 B 样条曲面 + 四条直线边)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="p00">角点</param>
        /// <param name="p10">角点</param>
        /// <param name="p11">角点</param>
        /// <param name="p01">角点</param>
        /// <returns>ADVANCED_FACE 实体编号,退化时返回 0</returns>
        uint32  emitBilinearFace(Strings& entities,const real3& p00,const real3& p10,const real3& p11,const real3& p01)
        {
            if (glm::length(p10 - p00) <= real(1e-12) || glm::length(p01 - p00) <= real(1e-12))
                return  0;

            auto    pointOf =   [&](const real3& p) -> uint32
            {
                return  add(entities,"CARTESIAN_POINT('',(" + num(p.x) + "," + num(p.y) + "," + num(p.z) + "))");
            };
            const   uint32  c00 =   pointOf(p00);
            const   uint32  c10 =   pointOf(p10);
            const   uint32  c11 =   pointOf(p11);
            const   uint32  c01 =   pointOf(p01);
            const   uint32  surf=   add(entities,"B_SPLINE_SURFACE_WITH_KNOTS('',1,1,((" + ref(c00) + "," + ref(c01) + "),(" + ref(c10) + "," + ref(c11) + ")),.UNSPECIFIED.,.F.,.F.,.F.,(2,2),(2,2),(0.,1.),(0.,1.),.UNSPECIFIED.)");

            auto    edgeOf  =   [&](const real3& a,const real3& b) -> uint32
            {
                const   real3   d   =   b - a;
                const   real    len =   glm::length(d);
                if (len <= real(1e-12))
                    return  0;
                const   uint32  pa  =   pointOf(a);
                const   uint32  pb  =   pointOf(b);
                const   uint32  va  =   add(entities,"VERTEX_POINT(''," + ref(pa) + ")");
                const   uint32  vb  =   add(entities,"VERTEX_POINT(''," + ref(pb) + ")");
                const   uint32  dir =   add(entities,"DIRECTION('',(" + num(d.x / len) + "," + num(d.y / len) + "," + num(d.z / len) + "))");
                const   uint32  vec =   add(entities,"VECTOR(''," + ref(dir) + "," + num(len) + ")");
                const   uint32  line=   add(entities,"LINE(''," + ref(pa) + "," + ref(vec) + ")");
                return  add(entities,"EDGE_CURVE(''," + ref(va) + "," + ref(vb) + "," + ref(line) + ",.T.)");
            };
            const   uint32  e0  =   edgeOf(p00,p10);
            const   uint32  e1  =   edgeOf(p10,p11);
            const   uint32  e2  =   edgeOf(p11,p01);
            const   uint32  e3  =   edgeOf(p01,p00);
            if (e0 == 0 || e1 == 0 || e2 == 0 || e3 == 0)
                return  0;

            const   uint32  loopId  =   add(entities,"EDGE_LOOP('',(" + ref(e0) + "," + ref(e1) + "," + ref(e2) + "," + ref(e3) + "))");
            const   uint32  bound   =   add(entities,"FACE_OUTER_BOUND(''," + ref(loopId) + ",.T.)");
            return  add(entities,"ADVANCED_FACE('',(" + ref(bound) + ")," + ref(surf) + ",.T.)");
        }
        /// <summary>
        /// 输出折线(POLYLINE)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="points">折线点</param>
        /// <param name="closed">是否闭合(末尾重复首点)</param>
        /// <returns>POLYLINE 实体编号</returns>
        uint32  emitPolyline(Strings& entities,const real3s& points,bool closed)
        {
            uints   ids;
            ids.reserve(points.size());
            for (auto& pt : points)
                ids.push_back(add(entities,"CARTESIAN_POINT('',(" + num(pt.x) + "," + num(pt.y) + "," + num(pt.z) + "))"));

            String  list;
            for (size_t i = 0; i < ids.size(); i++)
            {
                if (i != 0)
                    list += ",";
                list += ref(ids[i]);
            }
            if (closed && !ids.empty())
                list += "," + ref(ids.front());
            return  add(entities,"POLYLINE('',(" + list + "))");
        }
        /// <summary>
        /// 输出闭合折线轮廓(末尾重复首点)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="points">轮廓点(首点不重复)</param>
        /// <returns>POLYLINE 实体编号</returns>
        uint32  emitClosedPolyline(Strings& entities,const real3s& points)
        {
            return  emitPolyline(entities,points,true);
        }
        /// <summary>
        /// 输出拉伸实体(闭合轮廓 + 拉伸方向)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">拉伸体数据</param>
        /// <returns>EXTRUDED_AREA_SOLID 实体编号</returns>
        uint32  emitExtruded(Strings& entities,const Solid& solid)
        {
            const   uint32  polyline =   emitClosedPolyline(entities,solid._profile);
            const   uint32  dir      =   add(entities,"DIRECTION('',(" + num(solid._dir.x) + "," + num(solid._dir.y) + "," + num(solid._dir.z) + "))");
            return  add(entities,"EXTRUDED_AREA_SOLID('" + escape(solid._name) + "'," + ref(polyline) + "," + ref(dir) + ")");
        }
        /// <summary>
        /// 输出旋转实体(折线/整圆/圆弧轮廓)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">旋转体数据</param>
        /// <returns>REVOLVED_AREA_SOLID 实体编号</returns>
        uint32  emitRevolved(Strings& entities,const Solid& solid)
        {
            const   uint32  profile =   emitProfileCurve(entities,solid);
            const   uint32  origin  =   add(entities,"CARTESIAN_POINT('',(" + num(solid._axisOrigin.x) + "," + num(solid._axisOrigin.y) + "," + num(solid._axisOrigin.z) + "))");
            const   uint32  axisDir =   add(entities,"DIRECTION('',(" + num(solid._axisDir.x) + "," + num(solid._axisDir.y) + "," + num(solid._axisDir.z) + "))");
            const   uint32  axis    =   add(entities,"AXIS1_PLACEMENT(''," + ref(origin) + "," + ref(axisDir) + ")");
            return  add(entities,"REVOLVED_AREA_SOLID('" + escape(solid._name) + "'," + ref(profile) + "," + ref(axis) + ")");
        }
        /// <summary>
        /// 输出旋转轮廓曲线(折线/整圆/圆弧+闭合折线)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">旋转体数据</param>
        /// <returns>轮廓曲线实体编号</returns>
        uint32  emitProfileCurve(Strings& entities,const Solid& solid)
        {
            if (solid._profileKind == EProfile::Circle)
                return  emitConic(entities,solid);
            if (solid._profileKind == EProfile::Arc)
                return  emitArcProfile(entities,solid);
            return  emitClosedPolyline(entities,solid._profile);
        }
        /// <summary>
        /// 输出圆/椭圆基础曲线
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">旋转体数据</param>
        /// <returns>CIRCLE/ELLIPSE 实体编号</returns>
        uint32  emitConic(Strings& entities,const Solid& solid)
        {
            /// 轮廓所在平面:法线 + 参数 0 度方向
            const   uint32  center  =   add(entities,"CARTESIAN_POINT('',(" + num(solid._arcCenter.x) + "," + num(solid._arcCenter.y) + "," + num(solid._arcCenter.z) + "))");
            const   uint32  normal  =   add(entities,"DIRECTION('',(" + num(solid._arcNormal.x) + "," + num(solid._arcNormal.y) + "," + num(solid._arcNormal.z) + "))");
            const   uint32  xdir    =   add(entities,"DIRECTION('',(" + num(solid._arcXDir.x) + "," + num(solid._arcXDir.y) + "," + num(solid._arcXDir.z) + "))");
            const   uint32  plane   =   add(entities,"AXIS2_PLACEMENT_3D(''," + ref(center) + "," + ref(normal) + "," + ref(xdir) + ")");

            /// 两半轴相等时输出圆,否则输出椭圆
            const   real    big     =   (std::max)(solid._arcRadius,solid._arcRadius2);
            if (std::abs(solid._arcRadius - solid._arcRadius2) <= big * real(1e-9))
                return  add(entities,"CIRCLE(''," + ref(plane) + "," + num(solid._arcRadius) + ")");
            return  add(entities,"ELLIPSE(''," + ref(plane) + "," + num(solid._arcRadius) + "," + num(solid._arcRadius2) + ")");
        }
        /// <summary>
        /// 输出圆弧/椭圆弧轮廓:弧 + 闭合折线组成复合曲线
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="solid">旋转体数据</param>
        /// <returns>TRIMMED_CURVE/COMPOSITE_CURVE 实体编号</returns>
        uint32  emitArcProfile(Strings& entities,const Solid& solid)
        {
            const   uint32  basis   =   emitConic(entities,solid);
            const   uint32  arc     =   add(entities,"TRIMMED_CURVE(''," + ref(basis)
                                                     + ",(PARAMETER_VALUE(" + num(solid._arcStart) + "))"
                                                     + ",(PARAMETER_VALUE(" + num(solid._arcEnd) + "))"
                                                     + ",.T.,.PARAMETER.)");
            /// 没有闭合折线时直接返回圆弧
            if (solid._profile.size() < 2)
                return  arc;

            const   uint32  segArc  =   add(entities,"COMPOSITE_CURVE_SEGMENT('',.T.," + ref(arc) + ")");
            const   uint32  line    =   emitPolyline(entities,solid._profile,false);
            const   uint32  segLine =   add(entities,"COMPOSITE_CURVE_SEGMENT('',.T.," + ref(line) + ")");
            return  add(entities,"COMPOSITE_CURVE('',(" + ref(segArc) + "," + ref(segLine) + "),.F.)");
        }
    protected:
        /// <summary>
        /// 追加实体并返回其编号(从 1 开始)
        /// </summary>
        /// <param name="entities">实体表</param>
        /// <param name="body">实体体文本(不含 #id= 与分号)</param>
        /// <returns>实体编号</returns>
        static  uint32  add(Strings& entities,const String& body)
        {
            entities.push_back(body);
            return  uint32(entities.size());
        }
        /// <summary>
        /// 实体引用字符串,形如 "#12"
        /// </summary>
        /// <param name="id">实体编号</param>
        /// <returns>引用文本</returns>
        static  String  ref(uint32 id)
        {
            return  "#" + std::to_string(id);
        }
        /// <summary>
        /// STEP 实数格式(9 位有效数字科学计数法)
        /// </summary>
        /// <param name="value">实数值</param>
        /// <returns>格式化文本</returns>
        static  String  num(real value)
        {
            char    buf[64] =   {0};
            if (!std::isfinite(double(value)))
                value   =   real(0.0);
            std::snprintf(buf,sizeof(buf),"%.9E",double(value));
            return  buf;
        }
        /// <summary>
        /// 转义 STEP 字符串中的单引号
        /// </summary>
        /// <param name="text">原始文本</param>
        /// <returns>转义后的文本</returns>
        static  String  escape(const String& text)
        {
            String  result;
            result.reserve(text.size());
            for (char ch : text)
            {
                result.push_back(ch);
                if (ch == '\'')
                    result.push_back('\'');
            }
            return  result;
        }
        /// <summary>
        /// 当前时间戳(ISO 8601)
        /// </summary>
        /// <returns>形如 2026-12-09T12:00:00 的文本</returns>
        static  String  timeStamp()
        {
            const   std::time_t now =   std::time(nullptr);
            std::tm             tm  =   {};
#if defined(_MSC_VER)
            localtime_s(&tm,&now);
#else
            localtime_r(&now,&tm);
#endif
            char    buf[32] =   {0};
            std::strftime(buf,sizeof(buf),"%Y-%m-%dT%H:%M:%S",&tm);
            return  buf;
        }
        /// <summary>
        /// 取文件名部分(不含目录)
        /// </summary>
        /// <param name="file">完整路径</param>
        /// <returns>文件名</returns>
        static  String  fileNameOf(const String& file)
        {
            const   size_t  pos =   file.find_last_of("/\\");
            return  pos == String::npos ? file : file.substr(pos + 1);
        }
    };
}
