#pragma     once

#include    "FEAxis.h"
/// <summary>
/// FEEditAxisMove.h
/// 定义移动编辑坐标轴
/// </summary>
namespace   FE
{
    /// <summary>
    /// 移动编辑坐标轴:提供 X/Y/Z 单轴与 XY/YZ/XZ 平面拖拽的移动操作
    /// </summary>
    class   FE_API  FEEditAxisMove:public FEEditAxis
    {
    public:
        /// <summary>
        /// 移动轴标志:单轴(X/Y/Z)或平面(XY/YZ/XZ)
        /// </summary>
        enum AXIS
        {
            /// <summary>
            /// 无轴
            /// </summary>
            AXIS_NULL = 0,
            /// <summary>
            /// X 轴
            /// </summary>
            AXIS_X,
            /// <summary>
            /// Y 轴
            /// </summary>
            AXIS_Y,
            /// <summary>
            /// Z 轴
            /// </summary>
            AXIS_Z,
            /// <summary>
            /// XOY 平面
            /// </summary>
            AXIS_XY,
            /// <summary>
            /// YOZ 平面
            /// </summary>
            AXIS_YZ,
            /// <summary>
            /// XOZ 平面
            /// </summary>
            AXIS_XZ,
        };
        /// <summary>
        /// 移动通知
        /// </summary>
        /// <param name="status">编辑状态</param>
        /// <param name="relativeOffset">相对偏移量(世界坐标)</param>
        /// <param name="absoluteOffset">绝对偏移量(世界坐标)</param>
        /// <param name="sender">调用通知的轴对象</param>
        using MDelegate = FETMultiDelegate<void(EditStatus status
            , const real3& relativeOffset
            , const real3& absoluteOffset
            , FEEditAxisMove& sender)>;

    public:
        /// <summary>
        /// 构造移动编辑轴
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEEditAxisMove(FEContext& ctx);

        /// <summary>
        /// 拷贝构造移动编辑轴
        /// </summary>
        /// <param name="other">被拷贝的移动编辑轴</param>
        FEEditAxisMove(const FEEditAxisMove& other);

        /// <summary>
        /// 析构移动编辑轴
        /// </summary>
        ~FEEditAxisMove();
    public:
        /// <summary>
        /// 移动操作回调,当轴发生移动操作时，触发该回调
        /// </summary>
        MDelegate&  mDelegate();
        /// <summary>
        /// 获取当前已经被高亮的轴
        /// </summary>
        /// <returns>返回高亮的轴索引</returns>
        AXIS        hoveredAxis() const;
        /// <summary>
        /// 获取当前已经被选中的轴
        /// </summary>
        /// <returns>返回选中的轴索引</returns>
        AXIS        selectedAxis() const;
        /// <summary>
        /// 给定一个单位向量，计算当沿着着该单位向量移动时，移动偏移量相对于X轴的移动偏移量的权重
        /// </summary>
        inline real weightX(const real3& vec) const
        {
            return dot(vec, this->axisX());
        }
        /// <summary>
        /// 给定一个单位向量，计算当沿着着该单位向量移动时，移动偏移量相对于Y轴的移动偏移量的权重
        /// </summary>
        inline real weightY(const real3& vec) const
        {
            return dot(vec, this->axisY());
        }
        /// <summary>
        /// 给定一个单位向量，计算当沿着着该单位向量移动时，移动偏移量相对于Z轴的移动偏移量的权重
        /// </summary>
        inline real weightZ(const real3& vec) const
        {
            return dot(vec, this->axisZ());
        }
        /// <summary>
        /// 每一帧调用该函数,会自动生成 moveAxis,axisArray,indexs 数据
        /// </summary>
        /// <param name="camera">当前摄像机,用于按视图生成轴几何</param>
        void    update(FECamera& camera);
        /// <summary>
        /// 获取移动轴的轴杆顶点数据
        /// </summary>
        /// <returns>轴杆顶点数组</returns>
        const   float3s&    moveAxis() const;
        /// <summary>
        /// 获取轴向箭头的顶点数据
        /// </summary>
        /// <returns>箭头顶点数组</returns>
        const   float3s&    axisArray() const;
        /// <summary>
        /// 索引数据
        /// </summary>
        /// <returns>三角形索引数组</returns>
        const   uint16s&    indexs() const;
    public:
        /// <summary>
        /// 是否有轴被高亮
        /// </summary>
        /// <returns>如果有轴被高亮，则返回true,否则返回false</returns>
        virtual bool isAxisHovered() const override
        {
            return hoveredAxis() != FEEditAxisMove::AXIS::AXIS_NULL;
        }
        /// <summary>
        /// 是否有轴被选中
        /// </summary>
        /// <returns>如果有轴被选中,则返回true,否则返回false</returns>
        virtual bool isAxisSelected() const override
        {
            return selectedAxis() != FEEditAxisMove::AXIS::AXIS_NULL;
        }

        /// <summary>
        /// 取消轴的高亮状态
        /// </summary>
        virtual void cancelHovered() override;
        /// <summary>
        /// 取消轴的选中状态
        /// </summary>
        virtual void cancelSelected()override;
    protected:
        /// <summary>
        /// 判断某个值是否是X轴的枚举值,子类实现
        /// </summary>
        /// <param name="value">待判断的轴枚举值</param>
        /// <returns>true 表示该值代表 X 轴</returns>
        virtual bool isEnumAxisX(int value) const override
        {
            return value == FEEditAxisMove::AXIS::AXIS_X;
        }
        /// <summary>
        /// 判断某个值是否是Y轴的枚举值,子类实现
        /// </summary>
        /// <param name="value">待判断的轴枚举值</param>
        /// <returns>true 表示该值代表 Y 轴</returns>
        virtual bool isEnumAxisY(int value) const override
        {
            return value == FEEditAxisMove::AXIS::AXIS_Y;
        }
        /// <summary>
        /// 判断某个值是否是Z轴的枚举值,子类实现
        /// </summary>
        /// <param name="value">待判断的轴枚举值</param>
        /// <returns>true 表示该值代表 Z 轴</returns>
        virtual bool isEnumAxisZ(int value) const override
        {
            return value == FEEditAxisMove::AXIS::AXIS_Z;
        }
    public:
        /// <summary>
        /// 消息处理:转发鼠标/触屏事件到移动轴交互逻辑
        /// </summary>
        /// <param name="">输入消息</param>
        virtual void    onMessage(const FEMessage& ) override;
    private:
        /// <summary>
        /// 根据鼠标位置计算当前应高亮的轴
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="pos">屏幕坐标</param>
        /// <returns>高亮的轴枚举</returns>
        AXIS    hoverAxis(FEContext& context, const int2& pos);
        /// <summary>
        /// 拾取鼠标位置命中的轴
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="screen">屏幕坐标</param>
        /// <returns>命中的轴枚举</returns>
        AXIS    pickAxis(FEContext& context, const int2& screen);
        /// <summary>
        /// 拾取鼠标位置命中的平面手柄
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="screen">屏幕坐标</param>
        /// <returns>命中的平面轴枚举</returns>
        AXIS    pickFace(FEContext& context, const int2& screen);
        /// <summary>
        /// 计算沿 X 轴拖拽产生的世界位移
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>世界空间位移量</returns>
        real3   moveX(FEContext& context, const int2& start, const int2& end);
        /// <summary>
        /// 计算沿 Y 轴拖拽产生的世界位移
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>世界空间位移量</returns>
        real3   moveY(FEContext& context, const int2& start, const int2& end);
        /// <summary>
        /// 计算沿 Z 轴拖拽产生的世界位移
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>世界空间位移量</returns>
        real3   moveZ(FEContext& context, const int2& start, const int2& end);
        /// <summary>
        /// 计算在 XY 平面内拖拽产生的世界位移
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>世界空间位移量</returns>
        real3   moveXY(FEContext& context, const int2& start, const int2& end);
        /// <summary>
        /// 计算在 XZ 平面内拖拽产生的世界位移
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>世界空间位移量</returns>
        real3   moveXZ(FEContext& context, const int2& start, const int2& end);
        /// <summary>
        /// 计算在 YZ 平面内拖拽产生的世界位移
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>世界空间位移量</returns>
        real3   moveYZ(FEContext& context, const int2& start, const int2& end);
        /// <summary>
        /// 根据选中的轴计算移动偏移量
        /// </summary>
        /// <param name="context">引擎上下文</param>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>世界空间移动偏移量</returns>
        real3   calcMove(FEContext& context, const int2& start, const int2& end);
    protected:
        /// <summary>
        /// 鼠标按下:拾取并激活命中的轴
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseButtonPress(const int2& pos)  ;
        /// <summary>
        /// 鼠标抬起:结束当前拖拽
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseButtonRelease(const int2& pos);
        /// <summary>
        /// 鼠标移动:更新高亮或执行拖拽
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseMove(const int2& pos)         ;
        /// <summary>
        /// 触屏按下:拾取并激活命中的轴
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchDown(const int2& pos)         ;
        /// <summary>
        /// 触屏抬起:结束当前拖拽
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchUp(const int2& pos)           ;
        /// <summary>
        /// 触屏移动:更新高亮或执行拖拽
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchMove(const int2& pos)         ;
    private:
        /// <summary>
        ///轴顶点
        /// </summary>
        float3s             _moveAxis;
        /// <summary>
        ///箭头顶点
        /// </summary>
        float3s             _axisAr;
        /// <summary>
        /// 索引数据
        /// </summary>
        uint16s             _indexs;
        /// <summary>
        ///高亮的轴
        /// </summary>
        AXIS                _hoveredAxis;
        /// <summary>
        ///选择的轴
        /// </summary>
        AXIS                _selectedAxis;
        /// <summary>
        /// 本次拖拽累计的移动偏移量
        /// </summary>
        real3               _offMove;
        /// <summary>
        ///鼠标按下的最后位置
        /// </summary>
        int2                _downPos;
        /// <summary>
        ///开始时的鼠标位置
        /// </summary>
        int2                _startPos;

        /// <summary>
        ///触屏按下的最后位置
        /// </summary>
        int2                _touchDownPos;
        /// <summary>
        ///触屏开始时按下的位置
        /// </summary>
        int2                _touchStartPos;
        /// <summary>
        ///移动通知
        /// </summary>
        MDelegate           _delegate;
        /// <summary>
        ///鼠标按钮按下
        /// </summary>
        bool                _bMouseDown;
        /// <summary>
        ///触屏按下
        /// </summary>
        bool                _bTouchDown;
        /// <summary>
        ///触屏拾取轴
        /// </summary>
        bool                _bTouchPickup;
    };

    using   EditAxisMove    =   SharedPtr<FEEditAxisMove>;
}
