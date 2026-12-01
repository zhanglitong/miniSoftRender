#pragma     once

#include    "../FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 轴位置类型:抓手摆放位置
    /// </summary>
    enum    AxisPosType
    {
        /// <summary>
        /// 包围盒中心
        /// </summary>
        APT_AabbCenter  =   0,
        /// <summary>
        /// 位移中心
        /// </summary>
        APT_Translation,
    };

    /// <summary>
    /// 编辑类型
    /// </summary>
    enum    AxisEditType
    {
        /// <summary>
        /// 对象
        /// </summary>
        AET_Object  =   0,
        /// <summary>
        /// 编辑轴
        /// </summary>
        AET_Axis,
    };

    /// <summary>
    /// 坐标系类型
    /// </summary>
    enum    AxisCoordType
    {
        /// <summary>
        /// 世界坐标系
        /// </summary>
        ACT_World   =   0,
        /// <summary>
        /// 父节点坐标系
        /// </summary>
        ACT_Parent,
        /// <summary>
        /// 对象局部坐标系
        /// </summary>
        ACT_Local,
        /// <summary>
        /// 屏幕空间坐标系
        /// </summary>
        ACT_Screen,
    };

    /// <summary>
    /// 变换中心类型:决定绕哪个点旋转/缩放
    /// </summary>
    enum    AxisCenterType
    {
        /// <summary>
        /// 包围盒中心(选中对象整体)
        /// </summary>
        ACE_AabbCenter  =   0,
        /// <summary>
        /// 位移中心(各对象自身位置)
        /// </summary>
        ACE_Translation,
        /// <summary>
        /// 各自原点
        /// </summary>
        ACE_SelfOrigin,
        /// <summary>
        /// 用户自定义轴心
        /// </summary>
        ACE_User,
    };

    /// <summary>
    /// 编辑轴配置(对应 Qt 版 AxisEditor.ui),由轴编辑器读取
    /// </summary>
    class   FEAxisSetting
    {
    public:
        /// <summary>
        /// 轴位置类型
        /// </summary>
        AxisPosType     posType     =   APT_AabbCenter;
        /// <summary>
        /// 编辑类型
        /// </summary>
        AxisEditType    editType    =   AET_Object;
        /// <summary>
        /// 坐标系类型
        /// </summary>
        AxisCoordType   coordType   =   ACT_World;
        /// <summary>
        /// 中心类型
        /// </summary>
        AxisCenterType  centerType  =   ACE_AabbCenter;
        /// <summary>
        /// 用户自定义轴心(世界空间)
        /// </summary>
        real3           userCenter  =   real3(0);
        /// <summary>
        /// 自定义轴向(未归一化)
        /// </summary>
        real3           customAxis  =   real3(0,1,0);
        /// <summary>
        /// 禁用X轴
        /// </summary>
        bool            disableX    =   false;
        /// <summary>
        /// 禁用Y轴
        /// </summary>
        bool            disableY    =   false;
        /// <summary>
        /// 禁用Z轴
        /// </summary>
        bool            disableZ    =   false;
    public:
        /// <summary>
        /// 按索引判断某个轴是否被禁用(0=X,1=Y,2=Z)
        /// </summary>
        /// <param name="index">轴索引(0=X,1=Y,2=Z)</param>
        /// <returns>true 表示该轴被禁用</returns>
        inline  bool    axisDisabled(int index) const
        {
            switch(index)
            {
            case    0:  return  disableX;
            case    1:  return  disableY;
            case    2:  return  disableZ;
            default:    return  false;
            }
        }
        /// <summary>
        /// 按世界方向判断是否被禁用:只有与某个世界主轴几乎对齐时才按该轴处理
        /// 仅用于旋转轴向判断(球面/屏幕圆等任意方向、以及旋转后的局部轴不参与禁用),
        /// 其余工具应使用 axisDisabled(int) 配合各自的 AXIS 枚举
        /// </summary>
        /// <param name="axis">世界空间轴向(单位向量)</param>
        /// <returns>true 表示该方向对应的世界主轴被禁用</returns>
        inline  bool    axisDisabled(const real3& axis) const
        {
            const   real    kEps    =   real(0.999);
            real3   a               =   glm::abs(axis);
            if  (a.x >= kEps)   return  disableX;
            if  (a.y >= kEps)   return  disableY;
            if  (a.z >= kEps)   return  disableZ;
            return  false;
        }
        /// <summary>
        /// 计算某对象的旋转中心(世界空间)
        /// </summary>
        /// <param name="editorPos">抓手中心(整个选区)</param>
        /// <param name="objectPos">对象的世界位置</param>
        /// <returns>该类中心类型下使用的旋转中心(世界空间)</returns>
        inline  real3   rotationCenter(const real3& editorPos,const real3& objectPos) const
        {
            switch(centerType)
            {
            case    ACE_AabbCenter: return  editorPos;
            case    ACE_Translation:return  objectPos;
            case    ACE_SelfOrigin: return  objectPos;
            case    ACE_User:       return  userCenter;
            default:                return  editorPos;
            }
        }
    };
}
