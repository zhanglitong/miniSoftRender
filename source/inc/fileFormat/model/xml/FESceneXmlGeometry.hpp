#pragma     once

#include    <string>
#include    <type_traits>

#include    "FESceneXml.hpp"

#include    "../../../geometry/FEGeometryParam.hpp"
#include    "../../../geometry/FEGeometrySphere.hpp"
#include    "../../../geometry/FEGeometryBox.hpp"
#include    "../../../geometry/FEGeometryAabb.hpp"
#include    "../../../geometry/FEGeometryCircle.hpp"
#include    "../../../geometry/FEGeometryCylinder.hpp"
#include    "../../../geometry/FEGeometryEllipsoidEGM.hpp"
#include    "../../../geometry/FEGeometryExtrude.hpp"
#include    "../../../geometry/FEGeometryGrid.hpp"
#include    "../../../geometry/FEGeometryLathe.hpp"
#include    "../../../geometry/FEGeometryLoft.hpp"
#include    "../../../geometry/FEGeometryNurbsSurface.hpp"
#include    "../../../geometry/FEGeometryPlane.hpp"
#include    "../../../geometry/FEGeometryPRCN.hpp"
#include    "../../../geometry/FEGeometryPRCP.hpp"
#include    "../../../geometry/FEGeometryPRDH.hpp"
#include    "../../../geometry/FEGeometryPRPY.hpp"
#include    "../../../geometry/FEGeometryPRRT.hpp"
#include    "../../../geometry/FEGeometryRing.hpp"
#include    "../../../geometry/FEGeometrySweep.hpp"
#include    "../../../geometry/FEGeometryTorus.hpp"
#include    "../../../geometry/FEGeometryTorusKnot.hpp"
#include    "../../../geometry/FEGeometryTube.hpp"
#include    "../../../geometry/FEGeometrySVG.hpp"

namespace   FE
{
    /// <summary>
    /// 参数化几何体的明文映射:把每种几何体的参数结构体逐个字段映射为 XML 属性,
    /// 读写共用同一份字段表,保证属性名一致、不会漏字段
    /// </summary>
    namespace   sceneXmlGeometry
    {
        /// <summary>
        /// 球体参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器,签名为 v(字段名,字段引用)</param>
        template<class V> inline  void    visitFields(FEParamSphere& p,V&& v)
        {
            v("radius",         p.radius);
            v("widthSegments",  p.widthSegments);
            v("heightSegments", p.heightSegments);
            v("phiStart",       p.phiStart);
            v("phiLength",      p.phiLength);
            v("thetaStart",     p.thetaStart);
            v("thetaLength",    p.thetaLength);
        }
        /// <summary>
        /// 盒体参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamBox& p,V&& v)
        {
            v("size",   p._size);
            v("segs",   p._segs);
        }
        /// <summary>
        /// 包围盒参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamAabb& p,V&& v)
        {
            v("size",   p._size);
            v("color",  p._color);
        }
        /// <summary>
        /// 圆参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamCircle& p,V&& v)
        {
            v("radius",         p.radius);
            v("thetaStart",     p.thetaStart);
            v("thetaLength",    p.thetaLength);
            v("segments",       p.segments);
        }
        /// <summary>
        /// 圆柱参数(圆锥/棱锥复用同一结构)
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamCylinder& p,V&& v)
        {
            v("radiusTop",      p.radiusTop);
            v("radiusBottom",   p.radiusBottom);
            v("height",         p.height);
            v("radialSegments", p.radialSegments);
            v("heightSegments", p.heightSegments);
            v("thetaStart",     p.thetaStart);
            v("thetaLength",    p.thetaLength);
            v("openEnded",      p.openEnded);
        }
        /// <summary>
        /// 椭球参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamEllipsoidEGM& p,V&& v)
        {
            v("size",   p._size);
            v("segs",   p._segs);
        }
        /// <summary>
        /// 挤出参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamExtrude& p,V&& v)
        {
            v("points", p.points);
            v("depth",  p.depth);
            v("steps",  p.steps);
            v("closed", p.closed);
            v("capped", p.capped);
        }
        /// <summary>
        /// 网格参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamGrid& p,V&& v)
        {
            v("size",   p._size);
            v("divs",   p._divs);
            v("color1", p._color1);
            v("color2", p._color2);
            v("color3", p._color3);
            v("color4", p._color4);
            v("dir",    p._dir);
        }
        /// <summary>
        /// 旋转体参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamLathe& p,V&& v)
        {
            v("points",     p.points);
            v("segments",   p.segments);
            v("phiStart",   p.phiStart);
            v("phiLength",  p.phiLength);
        }
        /// <summary>
        /// 放样参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamLoft& p,V&& v)
        {
            v("sections",       p.sections);
            v("closedProfile",  p.closedProfile);
            v("closed",         p.closed);
        }
        /// <summary>
        /// NURBS 曲面参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamNurbsSurface& p,V&& v)
        {
            v("rows",           p.rows);
            v("cols",           p.cols);
            v("degreeU",        p.degreeU);
            v("degreeV",        p.degreeV);
            v("controlPoints",  p.controlPoints);
            v("weights",        p.weights);
            v("knotsU",         p.knotsU);
            v("knotsV",         p.knotsV);
            v("segmentsU",      p.segmentsU);
            v("segmentsV",      p.segmentsV);
        }
        /// <summary>
        /// 平面参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamPlane& p,V&& v)
        {
            v("width",  p._width);
            v("height", p._height);
            v("wSegs",  p._wSegs);
            v("hSegs",  p._hSegs);
        }
        /// <summary>
        /// 圆台(带偏移/倾斜)参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamPRCN& p,V&& v)
        {
            v("bottomRadius",   p.bottomRadius);
            v("topRadius",      p.topRadius);
            v("height",         p.height);
            v("xOffset",        p.xOffset);
            v("yOffset",        p.yOffset);
            v("bottomTiltX",    p.bottomTiltX);
            v("bottomTiltY",    p.bottomTiltY);
            v("topTiltX",       p.topTiltX);
            v("topTiltY",       p.topTiltY);
            v("radialSegments", p.radialSegments);
        }
        /// <summary>
        /// 胶囊参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamPRCP& p,V&& v)
        {
            v("radius",         p.radius);
            v("height",         p.height);
            v("radialSegments", p.radialSegments);
            v("heightSegments", p.heightSegments);
        }
        /// <summary>
        /// 碟形参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamPRDH& p,V&& v)
        {
            v("radius",         p.radius);
            v("height",         p.height);
            v("widthSegments",  p.widthSegments);
            v("heightSegments", p.heightSegments);
        }
        /// <summary>
        /// 棱台参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamPRPY& p,V&& v)
        {
            v("bottomXlen", p.bottomXlen);
            v("bottomYlen", p.bottomYlen);
            v("topXlen",    p.topXlen);
            v("topYlen",    p.topYlen);
            v("xOffset",    p.xOffset);
            v("yOffset",    p.yOffset);
            v("height",     p.height);
        }
        /// <summary>
        /// 圆环体(矩形截面)参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamPRRT& p,V&& v)
        {
            v("innerRadius",    p.innerRadius);
            v("outerRadius",    p.outerRadius);
            v("height",         p.height);
            v("arcAngle",       p.arcAngle);
            v("radialSegments", p.radialSegments);
        }
        /// <summary>
        /// 环参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamRing& p,V&& v)
        {
            v("innerRadius",    p.innerRadius);
            v("outerRadius",    p.outerRadius);
            v("thetaStart",     p.thetaStart);
            v("thetaLength",    p.thetaLength);
            v("thetaSegments",  p.thetaSegments);
            v("phiSegments",    p.phiSegments);
        }
        /// <summary>
        /// 扫掠参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamSweep& p,V&& v)
        {
            v("type",           p.type);
            v("points",         p.points);
            v("profile",        p.profile);
            v("tubularSegments",p.tubularSegments);
            v("closed",         p.closed);
            v("closedProfile",  p.closedProfile);
            v("catmullType",    p.catmullType);
            v("tension",        p.tension);
        }
        /// <summary>
        /// 圆环参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamTorus& p,V&& v)
        {
            v("radius",         p.radius);
            v("tube",           p.tube);
            v("radialSegments", p.radialSegments);
            v("tubularSegments",p.tubularSegments);
            v("arc",            p.arc);
        }
        /// <summary>
        /// 环面纽结参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamTorusKnot& p,V&& v)
        {
            v("radius",         p.radius);
            v("tube",           p.tube);
            v("tubularSegments",p.tubularSegments);
            v("radialSegments", p.radialSegments);
            v("p",              p.p);
            v("q",              p.q);
        }
        /// <summary>
        /// 管道参数
        /// </summary>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FEParamTube& p,V&& v)
        {
            v("type",           p.type);
            v("points",         p.points);
            v("radius",         p.radius);
            v("tubularSegments",p.tubularSegments);
            v("radialSegments", p.radialSegments);
            v("closed",         p.closed);
            v("catmullType",    p.catmullType);
            v("tension",        p.tension);
        }
        /// <summary>
        /// SVG 细分选项
        /// </summary>
        /// <param name="p">选项结构体</param>
        /// <param name="v">字段访问器</param>
        template<class V> inline  void    visitFields(FESVGGeometryOptions& p,V&& v)
        {
            v("curveSegments",  p._curveSegments);
            v("flipY",          p._flipY);
            v("center",         p._center);
            v("fill",           p._fill);
            v("stroke",         p._stroke);
            v("strokeScale",    p._strokeScale);
            v("strokeSegments", p._strokeSegments);
        }
        /// <summary>
        /// 只读访问重载:参数结构体为只读时转成可写引用(访问器只做读取)
        /// </summary>
        /// <typeparam name="P">参数结构体类型</typeparam>
        /// <typeparam name="V">访问器类型</typeparam>
        /// <param name="p">参数结构体</param>
        /// <param name="v">字段访问器</param>
        template<class P,class V> inline  void    visitFieldsConst(const P& p,V&& v)
        {
            visitFields(const_cast<P&>(p),v);
        }
        /// <summary>
        /// 写出几何体参数(不含对象头),未知类型写出 note 说明
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="geo">几何体对象</param>
        /// <param name="depth">缩进层级</param>
        /// <returns>true 表示参数已写出</returns>
        inline  bool    writeGeometryParam(std::string& out,FEGeometryParam* geo,int depth)
        {
            if (geo == nullptr)
                return  false;

            std::string     attrs;
            auto    add =   [&attrs](const char* name,auto& val)
            {
                attrs += ' ';
                attrs += name;
                attrs += "=\"";
                FESceneXml::value(attrs,val);
                attrs += '"';
            };
            auto    addSvg = [&add](FESVGGeometryOptions& opt)
            {
                sceneXmlGeometry::visitFields(opt,add);
            };

            FEGeometryParam*    param   =   geo;
            if (auto* sphere = dynamic_cast<FEGeometrySphere*>        (param))  visitFieldsConst(sphere->param(),add);
            else if (auto* box = dynamic_cast<FEGeometryBox*>       (param))  visitFieldsConst(box->param(),add);
            else if (auto* aabb = dynamic_cast<FEGeometryAabb*>      (param))  visitFieldsConst(aabb->param(),add);
            else if (auto* circle = dynamic_cast<FEGeometryCircle*>    (param))  visitFieldsConst(circle->param(),add);
            else if (auto* cylinder = dynamic_cast<FEGeometryCylinder*>  (param))  visitFieldsConst(cylinder->param(),add);
            else if (auto* ellipsoidEGM = dynamic_cast<FEGeometryEllipsoidEGM*>(param))visitFieldsConst(ellipsoidEGM->param(),add);
            else if (auto* extrude = dynamic_cast<FEGeometryExtrude*>   (param))  visitFieldsConst(extrude->param(),add);
            else if (auto* grid = dynamic_cast<FEGeometryGrid*>      (param))  visitFieldsConst(grid->param(),add);
            else if (auto* lathe = dynamic_cast<FEGeometryLathe*>     (param))  visitFieldsConst(lathe->param(),add);
            else if (auto* loft = dynamic_cast<FEGeometryLoft*>      (param))  visitFieldsConst(loft->param(),add);
            else if (auto* nurbsSurface = dynamic_cast<FEGeometryNurbsSurface*>(param))visitFieldsConst(nurbsSurface->param(),add);
            else if (auto* plane = dynamic_cast<FEGeometryPlane*>     (param))  visitFieldsConst(plane->param(),add);
            else if (auto* prcn = dynamic_cast<FEGeometryPRCN*>      (param))  visitFieldsConst(prcn->param(),add);
            else if (auto* prcp = dynamic_cast<FEGeometryPRCP*>      (param))  visitFieldsConst(prcp->param(),add);
            else if (auto* prdh = dynamic_cast<FEGeometryPRDH*>      (param))  visitFieldsConst(prdh->param(),add);
            else if (auto* prpy = dynamic_cast<FEGeometryPRPY*>      (param))  visitFieldsConst(prpy->param(),add);
            else if (auto* prrt = dynamic_cast<FEGeometryPRRT*>      (param))  visitFieldsConst(prrt->param(),add);
            else if (auto* ring = dynamic_cast<FEGeometryRing*>      (param))  visitFieldsConst(ring->param(),add);
            else if (auto* sweep = dynamic_cast<FEGeometrySweep*>     (param))  visitFieldsConst(sweep->param(),add);
            else if (auto* torus = dynamic_cast<FEGeometryTorus*>     (param))  visitFieldsConst(torus->param(),add);
            else if (auto* torusKnot = dynamic_cast<FEGeometryTorusKnot*> (param))  visitFieldsConst(torusKnot->param(),add);
            else if (auto* tube = dynamic_cast<FEGeometryTube*>      (param))  visitFieldsConst(tube->param(),add);
            else if (auto* svg = dynamic_cast<FEGeometrySVG*>       (param))
            {
                addSvg(svg->options());
            }
            else
            {
                return  false;
            }

            FESceneXml::indent(out,depth);
            out +=  "<param";
            out +=  attrs;
            out +=  "/>\n";
            return  true;
        }
        /// <summary>
        /// 从 &lt;param&gt; 元素读回几何体参数(与 writeGeometryParam 共用字段表)
        /// </summary>
        /// <param name="param">参数元素</param>
        /// <param name="geo">目标几何体对象</param>
        /// <returns>true 表示参数已回填</returns>
        inline  bool    readGeometryParam(XMLNode* param,FEGeometryParam* geo)
        {
            if (param == nullptr || geo == nullptr)
                return  false;

            auto    apply   =   [param](const char* name,auto& val)
            {
                const   char*   text    =   FESceneXml::attrOf(param,name);
                if (text != nullptr)
                    FESceneXml::value(text,val);
            };

            FEGeometryParam*    base    =   geo;
            if (auto* sphere = dynamic_cast<FEGeometrySphere*>          (base))         visitFields(sphere->param(),apply);
            else if (auto* box = dynamic_cast<FEGeometryBox*>           (base))         visitFields(box->param(),apply);
            else if (auto* aabb = dynamic_cast<FEGeometryAabb*>         (base))         visitFields(aabb->param(),apply);
            else if (auto* circle = dynamic_cast<FEGeometryCircle*>     (base))         visitFields(circle->param(),apply);
            else if (auto* cylinder = dynamic_cast<FEGeometryCylinder*> (base))         visitFields(cylinder->param(),apply);
            else if (auto* ellipsoidEGM = dynamic_cast<FEGeometryEllipsoidEGM*>(base))  visitFields(ellipsoidEGM->param(),apply);
            else if (auto* extrude = dynamic_cast<FEGeometryExtrude*>   (base))         visitFields(extrude->param(),apply);
            else if (auto* grid = dynamic_cast<FEGeometryGrid*>         (base))         visitFields(grid->param(),apply);
            else if (auto* lathe = dynamic_cast<FEGeometryLathe*>       (base))         visitFields(lathe->param(),apply);
            else if (auto* loft = dynamic_cast<FEGeometryLoft*>         (base))         visitFields(loft->param(),apply);
            else if (auto* nurbsSurface = dynamic_cast<FEGeometryNurbsSurface*>(base))  visitFields(nurbsSurface->param(),apply);
            else if (auto* plane = dynamic_cast<FEGeometryPlane*>       (base))         visitFields(plane->param(),apply);
            else if (auto* prcn = dynamic_cast<FEGeometryPRCN*>         (base))         visitFields(prcn->param(),apply);
            else if (auto* prcp = dynamic_cast<FEGeometryPRCP*>         (base))         visitFields(prcp->param(),apply);
            else if (auto* prdh = dynamic_cast<FEGeometryPRDH*>         (base))         visitFields(prdh->param(),apply);
            else if (auto* prpy = dynamic_cast<FEGeometryPRPY*>         (base))         visitFields(prpy->param(),apply);
            else if (auto* prrt = dynamic_cast<FEGeometryPRRT*>         (base))         visitFields(prrt->param(),apply);
            else if (auto* ring = dynamic_cast<FEGeometryRing*>         (base))         visitFields(ring->param(),apply);
            else if (auto* sweep = dynamic_cast<FEGeometrySweep*>       (base))         visitFields(sweep->param(),apply);
            else if (auto* torus = dynamic_cast<FEGeometryTorus*>       (base))         visitFields(torus->param(),apply);
            else if (auto* torusKnot = dynamic_cast<FEGeometryTorusKnot*>(base))        visitFields(torusKnot->param(),apply);
            else if (auto* tube = dynamic_cast<FEGeometryTube*>         (base))         visitFields(tube->param(),apply);
            else if (auto* svg = dynamic_cast<FEGeometrySVG*>           (base))         visitFields(svg->options(),apply);
            else
            {
                return  false;
            }
            return  true;
        }
    }
}
