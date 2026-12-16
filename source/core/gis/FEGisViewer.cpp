#include    "../../inc/gis/FEGisWorld.hpp"

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEMessage.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// GIS 查看器:把世界更新与绘制挂到场景帧消息上,
        /// 与主相机共用同一个 Camera,因此不需要独立视口/FBO。
        /// </summary>
        class   FEGisViewer : public FEViewer
        {
        public:
            /// <summary>
            /// 构造 GIS 查看器
            /// </summary>
            /// <param name="ctx">引擎上下文</param>
            /// <param name="camera">场景相机</param>
            /// <param name="world">GIS 世界</param>
            FEGisViewer(FEContext& ctx,Camera camera,std::shared_ptr<FEGisWorld> world)
                : FEViewer(ctx,camera,nullptr,FEViewer::ViewerUsages(uint32(USAGE_Scene)))
                , _world(world)
            {
                setName("gis");
            }
            /// <summary>
            /// 拦截帧更新/渲染消息,其余输入消息交回基类处理
            /// </summary>
            /// <param name="msg">消息</param>
            void    onMessage(const FEMessage& msg) override
            {
                const   auto    msgId   =   msg.msgId();
                if (msgId == MSG_UPDATE)
                {
                    if (_world != nullptr && _world->alive())
                        _world->update();
                    return;
                }
                if (msgId == MSG_RENDER)
                {
                    const   auto&   info    =   static_cast<const MsgRender&>(msg)._info;
                    if (_world != nullptr && _world->alive()
                        && info._usages.hasFlag(USAGE_Scene)
                        && info._cmdBuffer != nullptr)
                    {
                        _world->render(*info._cmdBuffer);
                    }
                    return;
                }
                FEViewer::onMessage(msg);
            }
        private:
            std::shared_ptr<FEGisWorld> _world;     ///< GIS 世界
        };
    }

    Viewer  gisCreateViewer(FEContext& ctx,std::shared_ptr<FEGisWorld> world,Camera camera)
    {
        return  Viewer(new FEGisViewer(ctx,camera,world));
    }
}
