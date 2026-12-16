#pragma     once

#include    <functional>
#include    "../node/FENodeTree.hpp"
#include    "FEAxisSetting.hpp"
#include    "FEEditAxisRotate.h"
#include    "../FEInputSystem.hpp"

namespace   FE
{
    /// <summary>
    /// 节点旋转编辑工具
    /// </summary>
    DEFINE_CLASS_UUID(FENodeRotateEditor, "{C3A18540-5CD3-4A69-9A36-5BD6C6250602}");

    class   FE_API  FENodeRotateEditor:public FEEditAxisRotate
    {
        IMPLEMENT_CLASS_REFLECT(FENodeRotateEditor)
    public:
        /// <summary>
        /// 构造节点旋转编辑工具
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FENodeRotateEditor(FEContext& ctx);
        /// <summary>
        /// 拷贝构造节点旋转编辑工具
        /// </summary>
        /// <param name="other">被拷贝的节点旋转编辑工具</param>
        FENodeRotateEditor(const FENodeRotateEditor& other);
        /// <summary>
        /// 析构节点旋转编辑工具
        /// </summary>
        virtual ~FENodeRotateEditor();
    public:
        /// <summary>
        /// 编辑状态通知(开始/进行/结束),宿主据此记录撤销起点与终点
        /// </summary>
        using   EditNotify  =   std::function<void(EditStatus status)>;
        /// <summary>
        /// 设置编辑状态通知回调
        /// </summary>
        inline  void    setEditNotify(EditNotify notify)
        {
            _editNotify =   std::move(notify);
        }
        /// <summary>
        /// 设置要编辑的对象
        /// </summary>
        /// <param name="objects">被旋转的节点集合</param>
        void    setObjects(const Objects& objects);
        /// <summary>
        /// 获取当前正在编辑的对象列表
        /// </summary>
        /// <returns>被编辑节点的集合</returns>
        const   Objects&   objects()   const
        {
            return  _objects;
        }
        /// <summary>
        /// 同步更新编辑器到节点的包围盒中心
        /// </summary>
        void    sync();
        /// <summary>
        /// 设置编辑轴配置(坐标轴编辑窗口修改后由编辑器每帧推送)
        /// </summary>
        /// <param name="setting">编辑轴配置指针(可为 nullptr)</param>
        inline  void    setAxisSetting(FEAxisSetting* setting)
        {
            _axisSetting    =   setting;
            applyAxisEnabled();
            const   bool    userCenter      =   _axisSetting != nullptr
                                            &&  _axisSetting->centerType == ACE_User;
            /// 用户轴心模式下抓手跟随自定义轴心;其余情况在非拖拽时重新同步
            if (userCenter)
                applyTransform(_axisSetting->userCenter);
            else if (!isRotatting())
                sync();
        }
        /// <summary>
        /// 获取编辑轴配置
        /// </summary>
        /// <returns>编辑轴配置指针(可为 nullptr)</returns>
        inline  FEAxisSetting*  axisSetting() const
        {
            return  _axisSetting;
        }
    protected:
        /// <summary>
        /// 把抓手摆到指定位置,同时按坐标系类型设置朝向
        /// </summary>
        /// <param name="pos">抓手的世界空间位置</param>
        void    applyTransform(const real3& pos);
        /// <summary>
        /// 拖拽开始时把本次旋转的轴心写入节点属性(父空间),供动画回放重建圆弧
        /// </summary>
        void    recordRotationCenter();
        /// <summary>
        /// 按编辑轴配置启用/禁用 XYZ 轴
        /// </summary>
        inline  void    applyAxisEnabled()
        {
            const   bool    x       =   _axisSetting == nullptr || !_axisSetting->axisDisabled(0);
            const   bool    y       =   _axisSetting == nullptr || !_axisSetting->axisDisabled(1);
            const   bool    z       =   _axisSetting == nullptr || !_axisSetting->axisDisabled(2);
            setEnabled(FEEditAxisRotate::AXIS_X,x);
            setEnabled(FEEditAxisRotate::AXIS_Y,y);
            setEnabled(FEEditAxisRotate::AXIS_Z,z);
        }
        /// <summary>
        /// 旋转轴通知回调:把旋转角度应用到被编辑节点并转发编辑状态
        /// </summary>
        /// <param name="status">编辑状态(开始/进行/结束)</param>
        /// <param name="axis">本次旋转轴(世界空间)</param>
        /// <param name="relativeOffsetAngle">相对旋转角度(度)</param>
        /// <param name="absoluteOffsetAngle">绝对旋转角度(度)</param>
        /// <param name="sender">触发通知的旋转轴</param>
        void    onRAxis ( EditStatus status
                        , const real3& axis
                        , real relativeOffsetAngle
                        , real absoluteOffsetAngle
                        , FEEditAxisRotate& sender);
    protected:
        /// <summary>
        /// 被编辑的节点集合
        /// </summary>
        Objects         _objects;
        /// <summary>
        /// 编辑轴配置(不持有,由编辑器 UI 生命周期管理)
        /// </summary>
        FEAxisSetting*  _axisSetting    =   nullptr;
        /// <summary>
        /// 编辑状态通知回调(不持有宿主)
        /// </summary>
        EditNotify      _editNotify;
    };

    using   NodeRotateEditor  =   SharedPtr<FENodeRotateEditor>;
}
