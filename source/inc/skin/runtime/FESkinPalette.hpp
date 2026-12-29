#pragma     once
#include    <cstdint>
#include    <memory>
#include    "../../FEContext.hpp"
#include    "../../FEMath.hpp"
#include    "../../graphic/FEGPUBuffer.h"
#include    "../asset/FESkeleton.hpp"
#include    "FESkeletonInstance.hpp"

namespace   FE
{
    /// <summary>
    /// 蒙皮 palette(对应参考实现的 SkinPalette):
    /// 把关节世界矩阵与逆绑定矩阵合成为
    ///   P[j] = jointGlobal[j] * inverseBind[j],
    /// 同一份骨骼数据的所有 mesh 节点共享这一份结果与同一块 storage buffer;
    /// 节点相关的 inverse(meshGlobal) 与朝向修正 worldRotation 合并为节点参数,
    /// 在各自 FESkin 的第二级 compute 中一次应用:
    ///   skinMatrix[j] = inverse(meshGlobal) * worldRotation * P[j],
    /// 顶点着色器、精度方案与 SB_Skin 绑定语义保持不变。
    /// </summary>
    class   FE_API  FESkinPalette
    {
    public:
        /// <summary>
        /// 构造 palette
        /// </summary>
        /// <param name="data">共享骨骼数据(可为空,后续经 setData 挂接)</param>
        explicit    FESkinPalette(SkeletonPtr data);
        /// <summary>
        /// 更换共享骨骼数据并作废已上传内容
        /// </summary>
        /// <param name="data">新的共享骨骼数据</param>
        void            setData(const SkeletonPtr& data);
        /// <summary>
        /// 获取当前挂接的共享骨骼数据
        /// </summary>
        /// <returns>共享骨骼数据指针(可能为空)</returns>
        inline  const   SkeletonPtr&    data() const
        {
            return  _data;
        }
        /// <summary>
        /// 朝向修正的 float 矩阵:按骨骼数据修订号缓存,
        /// 避免每帧每个 mesh 节点重复做 4x4 double->float 转换
        /// </summary>
        /// <returns>朝向修正矩阵(数据为空时为单位矩阵)</returns>
        const   mat4&   worldRotationMatrix();
        /// <summary>
        /// 由关节快照与逆绑定矩阵重算 palette;输入未变化时直接返回,不重复计算
        /// </summary>
        /// <param name="instance">本骨骼数据的运行期关节快照</param>
        /// <returns>本次是否重算了 palette</returns>
        bool            update(const FESkeletonInstance& instance);
        /// <summary>
        /// 确保 palette storage buffer 可用,并在内容变化时上传一次
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <returns>缓冲就绪返回 true</returns>
        bool            upload(FEContext& ctx);
        /// <summary>
        /// 共享 palette storage buffer(compute binding 0)
        /// </summary>
        /// <returns>palette 缓冲常量引用</returns>
        inline  const   SBO&    buffer() const
        {
            return  _buffer;
        }
        /// <summary>
        /// 缓冲创建/重建版本,用于让各 FESkin 惰性刷新描述符
        /// </summary>
        /// <returns>当前缓冲版本</returns>
        inline  uint64  version() const
        {
            return  _version;
        }
        /// <summary>
        /// palette 内容版本,每次重算后递增,供各 FESkin 判定是否需要重新派发
        /// </summary>
        /// <returns>当前内容版本</returns>
        inline  uint64  stamp() const
        {
            return  _stamp;
        }
        /// <summary>
        /// palette 关节数量
        /// </summary>
        /// <returns>当前已合成的矩阵数量</returns>
        inline  size_t  count() const
        {
            return  _matrices.size();
        }
    protected:
        /// <summary>
        /// 共享骨骼数据
        /// </summary>
        SkeletonPtr             _data;
        /// <summary>
        /// palette 矩阵中转缓冲(float,与 compute 输入缓冲同格式)
        /// </summary>
        mat4s                   _matrices;
        /// <summary>
        /// 共享 palette storage buffer
        /// </summary>
        SBO                     _buffer;
        /// <summary>
        /// 缓冲创建/重建版本
        /// </summary>
        uint64                  _version            =   0;
        /// <summary>
        /// 内容版本,每次重算递增
        /// </summary>
        uint64                  _stamp              =   0;
        /// <summary>
        /// 上次合成时对应的关节采集版本
        /// </summary>
        uint64                  _sourceStamp        =   ~uint64(0);
        /// <summary>
        /// 上次合成时对应的骨骼数据修订号(逆绑定矩阵变化)
        /// </summary>
        uint64                  _sourceRevision     =   ~uint64(0);
        /// <summary>
        /// 朝向修正的 float 矩阵缓存(按修订号刷新)
        /// </summary>
        mat4                    _worldRotMatrix     =   mat4(1.0);
        /// <summary>
        /// 朝向修正缓存对应的骨骼数据修订号
        /// </summary>
        uint64                  _worldRotRevision   =   ~uint64(0);
        /// <summary>
        /// 内容已重算但尚未写入缓冲
        /// </summary>
        bool                    _uploadDirty        =   true;
    };
    /// <summary>
    /// 蒙皮 palette 指针类型(同一份骨骼数据的多个组件共用一份)
    /// </summary>
    using   SkinPalettePtr  =   std::shared_ptr<FESkinPalette>;
}
