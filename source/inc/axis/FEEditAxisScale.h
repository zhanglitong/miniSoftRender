#pragma     once
#include    "FEAxis.h"

/// <summary>
/// FEEditAxisScale.h
/// 定义缩放编辑坐标轴
/// </summary>
namespace   FE
{
    /// <summary>
    /// 缩放编辑坐标轴:提供 X/Y/Z 单轴、平面与整体缩放操作
    /// </summary>
    class FE_API FEEditAxisScale:public FEEditAxis
    {
    public:
        /// <summary>
        /// 缩放轴标志:单轴(X/Y/Z)、平面(XY/YZ/XZ)、整体(XYZ)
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
            /// XY 双轴缩放
            /// </summary>
            AXIS_XY,
            /// <summary>
            /// YZ 双轴缩放
            /// </summary>
            AXIS_YZ,
            /// <summary>
            /// XZ 双轴缩放
            /// </summary>
            AXIS_XZ,
            /// <summary>
            /// XYZ 整体缩放
            /// </summary>
            AXIS_XYZ,
        };
        /// <summary>
        /// 缩放通知
        /// </summary>
        /// <param name="status">编辑状态</param>
        /// <param name="relativeOffset">轴向缩放偏移(相对偏移)</param>
        /// <param name="absoluteOffset">轴向缩放偏移(绝对偏移)</param>
        /// <param name="sender">调用通知的轴对象</param>
        using MDelegate = FETMultiDelegate<void(EditStatus status
            , const real3& relativeOffset
            , const real3& absoluteOffset
            , FEEditAxisScale& sender)>;
    public:
        /// <summary>
        /// 构造缩放编辑轴
        /// </summary>
        /// <param name="context">引擎上下文</param>
        FEEditAxisScale(FEContext& context);
        /// <summary>
        /// 拷贝构造缩放编辑轴
        /// </summary>
        /// <param name="other">被拷贝的缩放编辑轴</param>
        FEEditAxisScale(const FEEditAxisScale& other);
        /// <summary>
        /// 析构缩放编辑轴
        /// </summary>
        ~FEEditAxisScale();
    public:
        /// <summary>
        /// 操作回调,当轴发生操作时，触发该回调
        /// </summary>
        /// <returns>缩放通知委托的引用</returns>
        MDelegate& mDelegate();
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
        /// 给定一个单位向量，计算当沿着该单位向量缩放时，缩放偏移量对于当前X轴缩放偏移量的权重
        /// </summary>
        inline real weightX(const real3& vec) const
        {
            return dot(vec, this->axisX());
        }
        /// <summary>
        /// 给定一个单位向量，计算当沿着该单位向量缩放时，缩放偏移量对于当前Y轴缩放偏移量的权重
        /// </summary>
        inline real weightY(const real3& vec) const
        {
            return dot(vec, this->axisY());
        }
        /// <summary>
        /// 给定一个单位向量，计算当沿着该单位向量缩放时，缩放偏移量对于当前Z轴缩放偏移量的权重
        /// </summary>
        inline real weightZ(const real3& vec) const
        {
            return dot(vec, this->axisZ());
        }
    public:
        /// <summary>
        /// 每一帧调用,自动生成缩放轴顶点数据
        /// </summary>
        /// <param name="camera">当前摄像机,用于按视图生成缩放轴几何</param>
        void    update(FECamera& camera);
        /// <summary>
        /// 缩放轴顶点(16个)
        /// </summary>
        /// <returns>缩放轴顶点数组引用</returns>
        const   float3 (&scaleAxis())[16];
        /// <summary>
        /// 箭头顶点(15个)
        /// </summary>
        /// <returns>箭头顶点数组引用</returns>
        const   float3 (&scaleAxisArr())[15];
        /// <summary>
        /// 是否正在进行缩放
        /// </summary>
        /// <returns>true 表示正在拖拽缩放</returns>
        inline  bool    isScaleing() const
        {
            return  _bScaleing;
        }
    public:
        /// <summary>
        /// 是否有轴被高亮
        /// </summary>
        virtual bool isAxisHovered() const override
        {
            return hoveredAxis() != FEEditAxisScale::AXIS::AXIS_NULL;
        }
        /// <summary>
        /// 是否有轴被选中
        /// </summary>
        virtual bool isAxisSelected() const override
        {
            return selectedAxis() != FEEditAxisScale::AXIS::AXIS_NULL;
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
        virtual bool isEnumAxisX(int value) const override
        {
            return value == FEEditAxisScale::AXIS::AXIS_X;
        }
        /// <summary>
        /// 判断某个值是否是Y轴的枚举值,子类实现
        /// </summary>
        virtual bool isEnumAxisY(int value) const override
        {
            return value == FEEditAxisScale::AXIS::AXIS_Y;
        }
        /// <summary>
        /// 判断某个值是否是Z轴的枚举值,子类实现
        /// </summary>
        virtual bool isEnumAxisZ(int value) const override
        {
            return value == FEEditAxisScale::AXIS::AXIS_Z;
        }
    public:
        /// <summary>
        /// 消息处理:转发鼠标/触屏事件到缩放轴交互逻辑
        /// </summary>
        /// <param name="">输入消息</param>
        virtual void    onMessage(const FEMessage& ) override;
    private:
        /// <summary>
        /// 根据鼠标位置计算当前应高亮的缩放轴
        /// </summary>
        /// <param name="pos">屏幕坐标</param>
        /// <returns>高亮的轴枚举</returns>
        AXIS    hoverAxis(const int2& pos);
        /// <summary>
        /// 缩放计算:根据拖拽起止点算出本次缩放偏移
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>三轴缩放偏移量</returns>
        real3   calcScale(const int2& start, const int2& end);
        /// <summary>
        /// 计算轴朝向
        /// </summary>
        /// <param name="camera">当前摄像机</param>
        /// <returns>缩放轴的世界朝向向量</returns>
        real3   calcAxisDir(FECamera& camera);
        /// <summary>
        /// 拾取三轴汇聚三角面
        /// </summary>
        /// <param name="screen">屏幕坐标</param>
        /// <returns>命中的轴枚举</returns>
        AXIS    pickTriMin(const int2& screen);
        /// <summary>
        /// 拾取三轴外三角面
        /// </summary>
        /// <param name="screen">屏幕坐标</param>
        /// <returns>命中的轴枚举</returns>
        AXIS    pickTriMax(const int2& screen);
        /// <summary>
        /// 拾取坐标轴
        /// </summary>
        /// <param name="screen">屏幕坐标</param>
        /// <returns>命中的轴枚举</returns>
        AXIS    pickAxis(const int2& screen);
        /// <summary>
        /// 计算沿 X 轴拖拽产生的缩放量
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>X 轴缩放量</returns>
        real    scaleX(const int2& start, const int2& end);
        /// <summary>
        /// 计算沿 Y 轴拖拽产生的缩放量
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>Y 轴缩放量</returns>
        real    scaleY(const int2& start, const int2& end);
        /// <summary>
        /// 计算沿 Z 轴拖拽产生的缩放量
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>Z 轴缩放量</returns>
        real    scaleZ(const int2& start, const int2& end);
        /// <summary>
        /// 计算 XY 双轴拖拽产生的缩放量
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>双轴缩放量</returns>
        real    scaleXY(const int2& start, const int2& end);
        /// <summary>
        /// 计算 YZ 双轴拖拽产生的缩放量
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>双轴缩放量</returns>
        real    scaleYZ(const int2& start, const int2& end);
        /// <summary>
        /// 计算 XZ 双轴拖拽产生的缩放量
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>双轴缩放量</returns>
        real    scaleXZ(const int2& start, const int2& end);
        /// <summary>
        /// 计算整体(XYZ)拖拽产生的缩放量
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <returns>整体缩放量</returns>
        real    scaleXYZ(const int2& start, const int2& end);
        /// <summary>
        /// 按拖拽位移与指定平面/轴计算缩放值
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <param name="faceNor">拖拽所在平面法线</param>
        /// <param name="axis">缩放轴向</param>
        /// <param name="retS">输出缩放值</param>
        /// <param name="limit">缩放值的下限保护</param>
        /// <returns>true 表示计算成功</returns>
        bool    calcScaleValue(const int2& start, const int2& end
                    , const real3& faceNor, const real3& axis
                    , real& retS, real limit = 1.0);
    protected:
        /// <summary>
        /// 鼠标按下:拾取并激活命中的缩放轴
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseButtonPress(const int2& pos)  ;
        /// <summary>
        /// 鼠标抬起:结束当前缩放拖拽
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseButtonRelease(const int2& pos);
        /// <summary>
        /// 鼠标移动:更新高亮或执行缩放拖拽
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseMove(const int2& pos)         ;
        /// <summary>
        /// 触屏按下:拾取并激活命中的缩放轴
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchDown(const int2& pos)         ;
        /// <summary>
        /// 触屏抬起:结束当前缩放拖拽
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchUp(const int2& pos)           ;
        /// <summary>
        /// 触屏移动:更新高亮或执行缩放拖拽
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchMove(const int2& pos)         ;
    private:
        /// <summary>
        ///缩放轴
        /// </summary>
        float3      _scaleAxis[16];
        /// <summary>
        ///箭头
        /// </summary>
        float3      _scaleAxisArr[15];
        /// <summary>
        ///当前选中轴
        /// </summary>
        AXIS        _selectedAxis;
        /// <summary>
        ///当前高亮的轴
        /// </summary>
        AXIS        _hoveredAxis;

        /// <summary>
        ///是否正在进行缩放
        /// </summary>
        bool        _bScaleing;
        /// <summary>
        ///缩放偏移
        /// </summary>
        real3       _offScale;

        /// <summary>
        ///保持把坐标轴的屁股不朝向屏幕
        /// </summary>
        real3       _dir;

        /// <summary>
        ///轴长度
        /// </summary>
        real        _axisSize;

        /// <summary>
        ///鼠标按钮按下
        /// </summary>
        bool        _bMouseDown;
        /// <summary>
        ///鼠标按下的最后位置
        /// </summary>
        int2        _downPos;
        /// <summary>
        ///开始时的鼠标位置
        /// </summary>
        int2        _startPos;

        /// <summary>
        ///触屏按下
        /// </summary>
        bool        _bTouchDown;
        /// <summary>
        ///触屏拾取轴
        /// </summary>
        bool        _bTouchPickup;
        /// <summary>
        ///触屏按下的最后位置
        /// </summary>
        int2        _touchDownPos;
        /// <summary>
        ///触屏开始时按下的位置
        /// </summary>
        int2        _touchStartPos;

        /// <summary>
        ///回调
        /// </summary>
        MDelegate   _delegate;
    };

    using   EditAxisScale    =   SharedPtr<FEEditAxisScale>;
}
