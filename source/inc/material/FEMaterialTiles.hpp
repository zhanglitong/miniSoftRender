#pragma     once

#include    "../graphic/FEConstUuid.h"
#include    "../graphic/FEDevice.h"
#include    "FEMaterial.hpp"


namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialTiles,"{7C4E9A3B-1D62-4F08-B5A7-83E6D24C9F71}");
    /// <summary>
    /// 倾斜摄影材质:贴图直出管线(tiles/*)。
    /// 倾斜摄影模型的纹理已烘焙光照,渲染只需顶点位置 + 纹理坐标 + 实例变换,
    /// 不再采样法线/金属度/粗糙度等 PBR 贴图,也不参与光照计算。
    /// 贴图通过 combined image sampler 绑定到 SB_Material(4)。
    /// </summary>
    class   FE_API  FEMaterialTiles:public FEMaterial
    {
    public:
        IMPLEMENT_CLASS_REFLECT_MINI(FEMaterialTiles)
    public:
        /// <summary>
        /// 以渲染上下文构造倾斜摄影材质并完成管线初始化
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterialTiles(FEContext& ctx)
            :FEMaterial(ctx)
        {
            setup("tiles");
            /// <summary>
            /// 自动将内置 UBO(camera/全局 UBO)与 shader 反射绑定关联
            /// </summary>
            autoAttach();

            auto    cameraUBO   =   ctx.device().queryCache(FEConstUuid::CameraUBOId);
            bind(0,SB_Camera,   {cameraUBO});
            /// 天空环境(昼夜门控):与其他非 UI 材质共用同一份 SkyUBO
            bindSkyEnvironment();
            /// 默认白图占位:管线声明了 uTex,描述符必须始终有效,
            /// 否则未带 baseColorTexture 的瓦片会触发 Vulkan 校验错误
            _texture    =   _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            bindTexture(0,SB_Material, _texture);

            /// <summary>
            /// 同步数据到显卡
            /// </summary>
            update();
        }

        /// <summary>
        /// 拷贝构造:复制贴图引用并重新绑定描述符
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialTiles(const FEMaterialTiles& other)
            :FEMaterial(other)
        {
            _texture    =   other._texture;
            if (_texture == nullptr)
                _texture    =   _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            bindTexture(0,SB_Material, _texture);
            update();
        }
        /// <summary>
        /// 析构:退订纹理通知并释放贴图引用
        /// </summary>
        virtual ~FEMaterialTiles()
        {
            /// 先退订纹理通知,再释放贴图引用
            unwatchTexture(_texture.get());
            /// 成员析构发生在本体之后,先持锁释放贴图引用
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            _texture    =   nullptr;
        }
        /// <summary>
        /// 设置漫反射贴图(内部完成描述符绑定与上传)
        /// </summary>
        /// <param name="texture">漫反射贴图指针</param>
        inline  void    setTexture(TexPtr texture)
        {
            TexPtr  old     =   _texture;
            /// 传空时恢复默认白图,保证 uTex 描述符始终有效
            _texture    =   (texture != nullptr) ? texture
                                                 : _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            if (old.get() != _texture.get())
                unwatchTexture(old.get());
            bindTexture(0,SB_Material, _texture);
            update();
        }
        /// <summary>
        /// 获取漫反射贴图
        /// </summary>
        inline  const   TexPtr& texture() const
        {
            return  _texture;
        }
    protected:
        /// <summary>
        /// 漫反射贴图(绑定到 SB_Material)
        /// </summary>
        TexPtr      _texture    =   nullptr;
    };
}
