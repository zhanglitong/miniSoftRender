#pragma     once

#include    <type_traits>
#include    <functional>
#include    "../FEMath.hpp"
#include    "../FEObject.h"
namespace   FE
{

    /// <summary>
    /// 单级 LOD 信息:起始下标、元素数量与切换距离
    /// </summary>
    struct  FELodInf
    {
        /// <summary>
        /// 起始下标(索引绘制为索引起点,非索引为顶点起点)
        /// </summary>
        uint    start       =   {};
        /// <summary>
        /// 元素数量,0 表示该级无效
        /// </summary>
        uint    count       =   {};
        /// <summary>
        /// 切换距离(相机距离大于该值时切到下一级)
        /// </summary>
        float   dist        =   {};
    };
    /// <summary>
    /// 一个mesh 对应一个FELod,也可以没有
    /// 目前LOD 最大四级
    /// 默认情况下，按照距离填写，从小到大
    /// 如果不不足4级，后面的重复，例如只有三级别，那么第四级数据用第三级数据填充
    /// </summary>
    class   FELod :public FEObject
    {
    public:
        /// <summary>
        /// 构造 LOD 对象
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        FELod(FEContext&ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源 LOD</param>
        FELod(const FELod& other)
            :FEObject(other)
        {
            _lod[0] =   other._lod[0];
            _lod[1] =   other._lod[1];
            _lod[2] =   other._lod[2];
            _lod[3] =   other._lod[3];
        }
    public:
        /// <summary>
        /// 校验 LOD 数据是否自洽。total 为该图元的几何总量
        /// (索引绘制取索引数,非索引绘制取顶点数,与命令 count 同单位):
        /// - L0 必须有效(count>0),否则 shader 会把命令的 count 清成 0,物体消失
        /// - 有效级必须连续在前(shader 遇到 count==0 即停止)
        /// - start+count 不能超出 total(否则 GPU 越界读 IBO / 顶点流)
        /// - dist 必须非降序(shader 按"最后一个 dist<=距离"选级,乱序会选错)
        /// </summary>
        /// <param name="total">该图元的几何总量(索引数或顶点数)</param>
        /// <returns>数据自洽返回 true</returns>
        bool    valid(uint total) const
        {
            if (total == 0 || _lod[0].count == 0)
                return  false;
            float   lastDist    =   -1.0f;
            bool    tail        =   false;
            for (uint i = 0; i < 4; ++ i)
            {
                const FELodInf& inf =   _lod[i];
                if (inf.count == 0)
                {
                    tail    =   true;
                    continue;
                }
                /// 有效项必须连续在前
                if (tail)
                    return  false;
                if (uint64(inf.start) + inf.count > total)
                    return  false;
                if (inf.dist < lastDist)
                    return  false;
                lastDist    =   inf.dist;
            }
            return  true;
        }
    public:
        /// <summary>
        /// 四级 LOD 数据,不足四级时后续级别重复前一级
        /// </summary>
        FELodInf    _lod[4]   =   {};
    };
   using    Lod     =   SharedPtr<FELod>;
}

