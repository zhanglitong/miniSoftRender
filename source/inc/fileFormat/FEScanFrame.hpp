#pragma     once

namespace   FE
{
    /// <summary>
    /// 扫描坐标(工程坐标) → 引擎世界坐标的固定换算。
    /// 约定(点云/模型/矢量数据共用):
    /// - 原始扫描坐标: 毫米、Z-up、右手系;
    /// - 引擎世界坐标: 米、Y-up、右手系;
    /// - 换算: engine = (x, z, -y) * 0.001，
    ///   工程 X 轴保持为引擎 X 轴，工程 Z 轴映射为引擎 Y 轴，
    ///   工程 Y 轴取反后映射为引擎 Z 轴(保持右手系，不产生镜像)。
    /// 读取器在构建节点变换/包围盒前统一调用本类，量化点数据本身保持原单位不变，
    /// 保证节点平移、节点缩放、LOD 包围盒与点大小使用同一套换算。
    /// 对已经是米制(如带投影单位的 .shp)的数据，只用下面不含 kUnitScale 的轴向函数。
    /// </summary>
    struct  FEScanFrame
    {
        /// <summary>
        /// 长度单位换算: 毫米 → 米
        /// </summary>
        static  constexpr   double  kUnitScale  =   0.001;
        /// <summary>
        /// 长度换算(毫米 → 米)
        /// </summary>
        static  inline  double  length(double mm)
        {
            return  mm * kUnitScale;
        }
        /// <summary>
        /// 点/平移换算: 轴向重排 + 符号 + 单位
        /// </summary>
        static  inline  void    point(const double src[3],double dst[3])
        {
            const   double  x   =   src[0] * kUnitScale;
            const   double  y   =   src[2] * kUnitScale;
            const   double  z   =   -src[1] * kUnitScale;
            dst[0]  =   x;
            dst[1]  =   y;
            dst[2]  =   z;
        }
        /// <summary>
        /// 方向/无量纲偏移换算(轴向重排 + 符号，不做单位换算)。
        /// 节点本地平移相对父节点立方体的半边长归一化后即为无量纲量，
        /// 与节点缩放相乘后才得到世界长度，故此处不能乘 kUnitScale。
        /// 已是米制的数据也可直接使用本函数。
        /// </summary>
        static  inline  void    vector(const double src[3],double dst[3])
        {
            const   double  x   =   src[0];
            const   double  y   =   src[2];
            const   double  z   =   -src[1];
            dst[0]  =   x;
            dst[1]  =   y;
            dst[2]  =   z;
        }
        /// <summary>
        /// 逐轴绝对长度(毫米)换算为引擎轴向长度(米), 用于节点世界缩放
        /// </summary>
        static  inline  void    scale(const double src[3],double dst[3])
        {
            const   double  x   =   src[0] * kUnitScale;
            const   double  y   =   src[2] * kUnitScale;
            const   double  z   =   src[1] * kUnitScale;
            dst[0]  =   x;
            dst[1]  =   y;
            dst[2]  =   z;
        }
        /// <summary>
        /// 无量纲三元组(如节点局部缩放比值)仅做轴向重排，不做单位换算
        /// </summary>
        static  inline  void    axes(const double src[3],double dst[3])
        {
            const   double  x   =   src[0];
            const   double  y   =   src[2];
            const   double  z   =   src[1];
            dst[0]  =   x;
            dst[1]  =   y;
            dst[2]  =   z;
        }
        /// <summary>
        /// 轴对齐包围盒换算: 工程 Y 轴取反后成为引擎 -Z，该轴的 min/max 需要交换
        /// </summary>
        static  inline  void    bounds(const double minIn[3],const double maxIn[3],
                                       double minOut[3],double maxOut[3])
        {
            const   double  minX    =   minIn[0] * kUnitScale;
            const   double  maxX    =   maxIn[0] * kUnitScale;
            const   double  minY    =   minIn[2] * kUnitScale;
            const   double  maxY    =   maxIn[2] * kUnitScale;
            const   double  minZ    =   -maxIn[1] * kUnitScale;
            const   double  maxZ    =   -minIn[1] * kUnitScale;
            minOut[0]   =   minX;
            minOut[1]   =   minY;
            minOut[2]   =   minZ;
            maxOut[0]   =   maxX;
            maxOut[1]   =   maxY;
            maxOut[2]   =   maxZ;
        }
    };
}
