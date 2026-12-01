#pragma     once

#include    <string>

#include    "FEMesh.hpp"
#include    "../node/FENode.hpp"

namespace   FE
{
    /// <summary>
    /// 可识别的几何体类型
    /// </summary>
    enum    FEPrimitiveType
    {
        PT_NONE         =   0,      // 未识别
        PT_PLANE        =   1,      // 平面(零厚度)
        PT_BOX          =   2,      // 长方体/立方体
        PT_SPHERE       =   3,      // 球体
        PT_CYLINDER     =   4,      // 圆柱
        PT_CONE         =   5,      // 圆锥
        PT_FRUSTUM      =   6,      // 圆台
        PT_PRISM        =   7,      // 正棱柱(3~6 边)
        PT_RECT_FRUSTUM =   8,      // 矩形棱台
        PT_PYRAMID      =   9,      // 矩形棱锥
        PT_TUBE         =   10,     // 圆管(空心圆柱)
        PT_SPHERICAL_CAP=   11,     // 球冠
    };

    /// <summary>
    /// 识别结果:几何体参数 + 姿态
    /// 姿态约定:局部 +Z 为轴(圆柱/圆锥/圆台/正棱柱/圆管/矩形棱台/矩形棱锥/球冠)或法线(平面);
    ///          球的旋转无意义,恒为单位四元数
    /// 轴方向:从大半径端指向小半径端(圆台/圆锥),圆柱任取;
    ///        矩形棱锥从底面指向顶点,球冠从底面指向球顶,正棱柱/圆管/矩形棱台从 Z 小端指向 Z 大端
    /// </summary>
    struct  FE_API  FEPrimitiveShape
    {
        /// <summary>
        /// 识别出的类型,PT_NONE 表示未识别
        /// </summary>
        FEPrimitiveType _type           =   PT_NONE;
        /// <summary>
        /// 中心(与输入 mesh 同一空间)
        /// </summary>
        real3           _center         =   real3(0);
        /// <summary>
        /// 姿态(局部 +Z = 轴/法线)
        /// </summary>
        quatr           _rotation       =   quatr(1,0,0,0);
        /// <summary>
        /// 半尺寸:Box 为长宽高的一半;Plane 为平面内 X/Y 半尺寸,Z 为 0;
        /// 矩形棱台/矩形棱锥为底面 X/Y 半尺寸与 Z 半高;正棱柱/圆管/球冠为 X/Y 半径与 Z 半高
        /// </summary>
        real3           _extents        =   real3(0);
        /// <summary>
        /// 顶面半尺寸:矩形棱台为顶面 X/Y 半尺寸;矩形棱锥为 0
        /// </summary>
        real3           _topExtents     =   real3(0);
        /// <summary>
        /// 顶面中心相对底面中心的局部偏移(矩形棱台/矩形棱锥,局部 Z 分量为 0)
        /// </summary>
        real3           _topOffset      =   real3(0);
        /// <summary>
        /// 半径:球 / 圆柱 / 圆锥底 / 圆台底 / 正棱柱外接圆 / 圆管外半径 / 球冠球半径
        /// </summary>
        real            _radius         =   0.0;
        /// <summary>
        /// 顶半径:圆台;圆锥为 0
        /// </summary>
        real            _topRadius      =   0.0;
        /// <summary>
        /// 内半径:圆管
        /// </summary>
        real            _innerRadius    =   0.0;
        /// <summary>
        /// 底面圆半径:球冠
        /// </summary>
        real            _baseRadius     =   0.0;
        /// <summary>
        /// 边数:正棱柱
        /// </summary>
        uint32          _sides          =   0;
        /// <summary>
        /// 高:圆柱 / 圆锥 / 圆台 / 矩形棱台 / 矩形棱锥 / 正棱柱 / 圆管 / 球冠;平面为 0
        /// </summary>
        real            _height         =   0.0;
        /// <summary>
        /// 归一化残差(相对包围盒对角线)
        /// </summary>
        real            _residual       =   0.0;
        /// <summary>
        /// 置信度 0~1(越接近 1 越可靠)
        /// </summary>
        real            _confidence     =   0.0;
        /// <summary>
        /// 焊接后的唯一顶点数
        /// </summary>
        uint32          _vertices       =   0;
        /// <summary>
        /// 三角形数
        /// </summary>
        uint32          _triangles      =   0;

        /// <summary>
        /// 类型名称(用于日志/报告)
        /// </summary>
        /// <returns>类型名称字符串</returns>
        const   char*   typeName() const
        {
            switch (_type)
            {
            case PT_PLANE:      return  "Plane";
            case PT_BOX:        return  "Box";
            case PT_SPHERE:     return  "Sphere";
            case PT_CYLINDER:   return  "Cylinder";
            case PT_CONE:       return  "Cone";
            case PT_FRUSTUM:    return  "Frustum";
            case PT_PRISM:      return  "Prism";
            case PT_RECT_FRUSTUM:return "RectFrustum";
            case PT_PYRAMID:    return  "Pyramid";
            case PT_TUBE:       return  "Tube";
            case PT_SPHERICAL_CAP:return "SphericalCap";
            default:            return  "None";
            }
        }
    };

    /// <summary>
    /// 识别选项;默认偏严格,宁可漏检不可误检
    /// </summary>
    struct  FE_API  FEPrimitiveOption
    {
        /// <summary>
        /// 是否启用平面识别
        /// </summary>
        bool    _plane          =   true;
        /// <summary>
        /// 是否启用长方体识别
        /// </summary>
        bool    _box            =   true;
        /// <summary>
        /// 是否启用球体识别
        /// </summary>
        bool    _sphere         =   true;
        /// <summary>
        /// 是否启用轴对称体识别(圆柱/圆锥/圆台)
        /// </summary>
        bool    _axisymmetric   =   true;
        /// <summary>
        /// 是否启用矩形棱台识别
        /// </summary>
        bool    _rectFrustum    =   true;
        /// <summary>
        /// 是否启用矩形棱锥识别
        /// </summary>
        bool    _pyramid        =   true;
        /// <summary>
        /// 是否启用正棱柱识别(3~6 边)
        /// </summary>
        bool    _prism          =   true;
        /// <summary>
        /// 是否启用圆管识别
        /// </summary>
        bool    _tube           =   true;
        /// <summary>
        /// 是否启用球冠识别
        /// </summary>
        bool    _sphericalCap   =   true;
        /// <summary>
        /// 归一化残差容差(相对包围盒对角线)
        /// </summary>
        real    _tolerance      =   1e-4;
        /// <summary>
        /// 顶点焊接容差(相对包围盒对角线)
        /// </summary>
        real    _weldEpsilon    =   1e-5;
        /// <summary>
        /// 最少焊接顶点数
        /// </summary>
        uint32  _minVertices    =   4;
        /// <summary>
        /// 最少三角形数
        /// </summary>
        uint32  _minTriangles   =   1;
    };

    /// <summary>
    /// 场景级识别统计
    /// </summary>
    struct  FE_API  FEPrimitiveReportStats
    {
        /// <summary>
        /// 扫描的网格数量
        /// </summary>
        uint32      _meshes         =   0;
        /// <summary>
        /// 识别为平面的数量
        /// </summary>
        uint32      _plane          =   0;
        /// <summary>
        /// 识别为长方体的数量
        /// </summary>
        uint32      _box            =   0;
        /// <summary>
        /// 识别为球体的数量
        /// </summary>
        uint32      _sphere         =   0;
        /// <summary>
        /// 识别为圆柱的数量
        /// </summary>
        uint32      _cylinder       =   0;
        /// <summary>
        /// 识别为圆锥的数量
        /// </summary>
        uint32      _cone           =   0;
        /// <summary>
        /// 识别为圆台的数量
        /// </summary>
        uint32      _frustum        =   0;
        /// <summary>
        /// 识别为正棱柱的数量
        /// </summary>
        uint32      _prism          =   0;
        /// <summary>
        /// 识别为矩形棱台的数量
        /// </summary>
        uint32      _rectFrustum    =   0;
        /// <summary>
        /// 识别为矩形棱锥的数量
        /// </summary>
        uint32      _pyramid        =   0;
        /// <summary>
        /// 识别为圆管的数量
        /// </summary>
        uint32      _tube           =   0;
        /// <summary>
        /// 识别为球冠的数量
        /// </summary>
        uint32      _sphericalCap   =   0;
        /// <summary>
        /// 未能识别的数量
        /// </summary>
        uint32      _unknown        =   0;
        /// <summary>
        /// 识别过程中的最大归一化残差
        /// </summary>
        real        _maxResidual    =   0.0;
    };

    /// <summary>
    /// 几何体识别器:输入 FEMesh,输出几何参数 + 姿态
    /// 只读识别,不修改 mesh / 场景
    /// </summary>
    class   FE_API  FEPrimitiveRecognizer
    {
    public:
        /// <summary>
        /// 识别单个网格;失败返回 false,reason 给出原因(可为 nullptr)
        /// </summary>
        /// <param name="mesh">待识别的网格</param>
        /// <param name="option">识别选项</param>
        /// <param name="shape">识别结果输出</param>
        /// <param name="reason">失败原因输出(可为 nullptr)</param>
        /// <returns>识别成功返回 true</returns>
        static  bool    recognize(FEMesh& mesh,const FEPrimitiveOption& option,FEPrimitiveShape& shape,std::string* reason = nullptr);

        /// <summary>
        /// 使用默认选项识别
        /// </summary>
        /// <param name="mesh">待识别的网格</param>
        /// <param name="shape">识别结果输出</param>
        /// <returns>识别成功返回 true</returns>
        static  bool    recognize(FEMesh& mesh,FEPrimitiveShape& shape)
        {
            return  recognize(mesh,FEPrimitiveOption(),shape,(std::string*)nullptr);
        }

        /// <summary>
        /// 扫描节点树并统计各类型数量(相同网格只识别一次)
        /// </summary>
        /// <param name="roots">根节点列表</param>
        /// <param name="option">识别选项</param>
        /// <param name="logToConsole">是否输出统计日志</param>
        /// <returns>场景级识别统计</returns>
        static  FEPrimitiveReportStats  report(Nodes& roots,const FEPrimitiveOption& option,bool logToConsole = true);
    };
}
