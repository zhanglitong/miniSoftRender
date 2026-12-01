#pragma     once
#include    "FEAxis.h"

/// <summary>
/// FEEditAxisRotate.h
/// 定义旋转编辑坐标轴
/// </summary>
namespace   FE
{
    /// <summary>
    /// 旋转编辑坐标轴:提供 X/Y/Z 单轴、球面与屏幕圆的旋转操作
    /// </summary>
    class FE_API FEEditAxisRotate:public FEEditAxis
    {
    public:
        /// <summary>
        /// 旋转轴标志:单轴(X/Y/Z)、球面(BL)、屏幕圆(SC)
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
            /// 球面旋转,三个坐标轴所在的球
            /// </summary>
            AXIS_BL,
            /// <summary>
            /// 与屏幕平行的圆
            /// </summary>
            AXIS_SC,
        };
        /// <summary>
        /// 旋转吸附标志
        /// </summary>
        enum AdsorptionFlag
        {
            /// <summary>
            /// 无
            /// </summary>
            AF_None = 0,
            /// <summary>
            /// 旋转角度吸附标志
            /// </summary>
            AF_Angle = 1 << 0,
        };
        using AdsorptionFlags = FEFlags<AdsorptionFlag, uint>;
        /// <summary>
        /// 旋转通知
        /// </summary>
        /// <param name="status">编辑状态</param>
        /// <param name="axis">旋转的轴(世界坐标)</param>
        /// <param name="relativeOffsetAngle">对应旋转轴旋转过的角度(相对偏移)</param>
        /// <param name="absoluteOffsetAngle">对应旋转轴旋转过的角度(绝对偏移)</param>
        /// <param name="sender">调用通知的轴对象</param>
        using MDelegate = FETMultiDelegate<void(EditStatus status
            , const real3& axis
            , real relativeOffsetAngle
            , real absoluteOffsetAngle
            , FEEditAxisRotate& sender)>;
    public:
        /// <summary>
        /// 构造旋转编辑轴
        /// </summary>
        /// <param name="context">引擎上下文</param>
        FEEditAxisRotate(FEContext& context);
        /// <summary>
        /// 拷贝构造旋转编辑轴
        /// </summary>
        /// <param name="other">被拷贝的旋转编辑轴</param>
        FEEditAxisRotate(const FEEditAxisRotate& other);
        /// <summary>
        /// 析构旋转编辑轴
        /// </summary>
        ~FEEditAxisRotate();
    public:
        /// <summary>
        /// 操作回调,当轴发生操作时，触发该回调
        /// </summary>
        /// <returns>旋转通知委托的引用</returns>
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
        /// 给定一个单位向量，计算当绕着该单位向量旋转时，旋转角度偏移量对于当前X轴旋转角度的权重
        /// </summary>
        inline real weightX(const real3& vec) const
        {
            return dot(vec, this->axisX());
        }
        /// <summary>
        /// 给定一个单位向量，计算当绕着该单位向量旋转时，旋转角度偏移量对于当前Y轴旋转角度的权重
        /// </summary>
        inline real weightY(const real3& vec) const
        {
            return dot(vec, this->axisY());
        }
        /// <summary>
        /// 给定一个单位向量，计算当绕着该单位向量旋转时，旋转角度偏移量对于当前Z轴旋转角度的权重
        /// </summary>
        inline real weightZ(const real3& vec) const
        {
            return dot(vec, this->axisZ());
        }
        /// <summary>
        /// 启用/禁用旋转吸附
        /// </summary>
        /// <param name="enabled">true 启用旋转吸附,false 关闭</param>
        void setAdsorptionEnabled(bool enabled);
        /// <summary>
        /// 获取旋转吸附是否启用
        /// </summary>
        /// <returns>true 表示旋转吸附已启用</returns>
        bool adsorptionEnabled() const;
        /// <summary>
        /// 获取旋转吸附标志
        /// </summary>
        /// <returns>当前吸附标志集合</returns>
        AdsorptionFlags adsorptionFlags() const;
        /// <summary>
        /// 设置旋转吸附标志
        /// </summary>
        /// <param name="flags">新的吸附标志集合</param>
        void setAdsorptionFlags(AdsorptionFlags flags) ;
        /// <summary>
        /// 获取旋转吸附角度
        /// </summary>
        /// <returns>吸附角度(度)</returns>
        real adsorptionAngle() const;
        /// <summary>
        /// 设置旋转吸附角度
        /// </summary>
        /// <param name="angle">吸附角度(度)</param>
        void setAdsorptionAngle(real angle) ;
        /// <summary>
        /// 获取当前累计旋转角度(度)
        /// </summary>
        inline  real    offAngle() const
        {
            return  _offAngle;
        }
    public:
        /// <summary>
        /// 每一帧调用,自动生成旋转轴顶点数据
        /// </summary>
        /// <param name="camera">当前摄像机,用于按视图生成旋转轴几何</param>
        void    update(FECamera& camera);
        /// <summary>
        /// 旋转轴顶点(6个: X/Y/Z 起止)
        /// </summary>
        /// <returns>旋转轴顶点数组引用</returns>
        const   float3 (&rotateAxis())[6];
        /// <summary>
        /// 屏幕圆顶点(62个: 球面31 + 大圆31)
        /// </summary>
        /// <returns>屏幕圆顶点数组引用</returns>
        const   float3 (&rotateScreenCircle())[62];
        /// <summary>
        /// 三轴圆弧顶点
        /// </summary>
        /// <returns>三组圆弧顶点数组引用</returns>
        const   float3s    (&rotateArcs())[3];
        /// <summary>
        /// 切线顶点(8个)
        /// </summary>
        /// <returns>切线顶点数组引用</returns>
        const   float3 (&tangent())[8];
        /// <summary>
        /// 获取旋转中扇形的顶点数据
        /// </summary>
        /// <returns>扇形顶点数组</returns>
        const   float3s&    fan() const;
        /// <summary>
        ///是否正在旋转(绘制扇形/切线用)
        /// </summary>
        inline  bool    isRotatting() const
        {
            return  _bRotatting;
        }
    public:
        /// <summary>
        /// 是否有轴被高亮
        /// </summary>
        virtual bool isAxisHovered() const override
        {
            return hoveredAxis() != FEEditAxisRotate::AXIS::AXIS_NULL;
        }
        /// <summary>
        /// 是否有轴被选中
        /// </summary>
        virtual bool isAxisSelected() const override
        {
            return selectedAxis() != FEEditAxisRotate::AXIS::AXIS_NULL;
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
            return value == FEEditAxisRotate::AXIS::AXIS_X;
        }
        /// <summary>
        /// 判断某个值是否是Y轴的枚举值,子类实现
        /// </summary>
        virtual bool isEnumAxisY(int value) const override
        {
            return value == FEEditAxisRotate::AXIS::AXIS_Y;
        }
        /// <summary>
        /// 判断某个值是否是Z轴的枚举值,子类实现
        /// </summary>
        virtual bool isEnumAxisZ(int value) const override
        {
            return value == FEEditAxisRotate::AXIS::AXIS_Z;
        }
    public:
        /// <summary>
        /// 消息处理:转发鼠标/触屏事件到旋转轴交互逻辑
        /// </summary>
        /// <param name="">输入消息</param>
        virtual void    onMessage(const FEMessage& ) override;
    private:
        /// <summary>
        /// 根据鼠标位置计算当前应高亮的旋转轴
        /// </summary>
        /// <param name="pos">屏幕坐标</param>
        /// <returns>高亮的轴枚举</returns>
        AXIS    hoverAxis(const int2& pos);
        /// <summary>
        /// 拾取鼠标位置命中的旋转轴
        /// </summary>
        /// <param name="pos">屏幕坐标</param>
        /// <returns>命中的轴枚举</returns>
        AXIS    pickAxis(const int2& pos);
        /// <summary>
        /// 拾取鼠标位置命中的球面手柄
        /// </summary>
        /// <param name="pos">屏幕坐标</param>
        /// <returns>命中的轴枚举</returns>
        AXIS    pickBall(const int2& pos);
        /// <summary>
        /// 拾取鼠标位置命中的屏幕圆手柄
        /// </summary>
        /// <param name="pos">屏幕坐标</param>
        /// <returns>命中的轴枚举</returns>
        AXIS    pickCricle(const int2& pos);
        /// <summary>
        /// 更新此次的旋转轴方向以及该旋转方向的权重
        /// </summary>
        void    updateRotationAxisAndWeight();
        /// <summary>
        /// 旋转计算:根据拖拽起止点算出本次旋转角度
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <param name="rAngle">输出本次旋转角度(度)</param>
        void    calcRotate(const int2& start, const int2& end, real& rAngle);
        /// <summary>
        /// 旋转平面上的真实夹角(度,相对拖拽起点),按上一次累计角做 ±360 展开
        /// 说明:旧实现用切线投影长度近似角度,拖拽超过 180 度后投影方向反转会回退
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <param name="axis">当前旋转轴(世界空间单位向量)</param>
        /// <returns>本次旋转角度(度)</returns>
        real    rotateOnPlane(const int2& start, const int2& end, const real3& axis);
        /// <summary>
        /// 切线投影方式(环面侧对视线时的退化处理),像素长度近似角度
        /// </summary>
        /// <param name="start">拖拽起点(屏幕坐标)</param>
        /// <param name="end">拖拽终点(屏幕坐标)</param>
        /// <param name="axis">当前旋转轴(世界空间单位向量)</param>
        /// <param name="radius">旋转圆半径(像素)</param>
        /// <returns>本次旋转角度(度)</returns>
        real    rotateByTangent(const int2& start, const int2& end, const real3& axis, real radius);
        /// <summary>
        /// 计算切线与扇形
        /// </summary>
        /// <param name="rotateAxis">当前旋转轴(世界空间单位向量)</param>
        /// <param name="radius">旋转圆半径</param>
        /// <param name="vtStart">输出拖拽起点的切线</param>
        /// <param name="vtEnd">输出拖拽终点的切线</param>
        void    calcTangentAndFan(const real3& rotateAxis, real radius, real3& vtStart, real3& vtEnd);
    protected:
        /// <summary>
        /// 鼠标按下:拾取并激活命中的旋转轴
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseButtonPress(const int2& pos)  ;
        /// <summary>
        /// 鼠标抬起:结束当前旋转拖拽
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseButtonRelease(const int2& pos);
        /// <summary>
        /// 鼠标移动:更新高亮或执行旋转拖拽
        /// </summary>
        /// <param name="pos">鼠标屏幕坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool mouseMove(const int2& pos)         ;
        /// <summary>
        /// 触屏按下:拾取并激活命中的旋转轴
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchDown(const int2& pos)         ;
        /// <summary>
        /// 触屏抬起:结束当前旋转拖拽
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchUp(const int2& pos)           ;
        /// <summary>
        /// 触屏移动:更新高亮或执行旋转拖拽
        /// </summary>
        /// <param name="pos">触屏坐标</param>
        /// <returns>true 表示事件已处理</returns>
        virtual bool touchMove(const int2& pos)         ;
    private:
        /// <summary>
        ///旋转轴
        /// </summary>
        float3      _rotateAxis[6];
        /// <summary>
        ///始终与屏幕平行的圆(球面31 + 大圆31)
        /// </summary>
        float3      _rotateScreenCricle[62];
        /// <summary>
        ///x, y, z 摄像机方向的圆弧
        /// </summary>
        float3s     _vRotateAxis[3];
        /// <summary>
        ///切线
        /// </summary>
        float3      _tangent[8];
        /// <summary>
        ///旋转中扇形
        /// </summary>
        float3s     _fan;

        /// <summary>
        ///球半径
        /// </summary>
        real        _radiusBall;
        /// <summary>
        ///大圆半径
        /// </summary>
        real        _radiusCircle;

        /// <summary>
        ///选中的轴
        /// </summary>
        AXIS        _selectedAxis;
        /// <summary>
        ///高亮的轴
        /// </summary>
        AXIS        _hoveredAxis;

        /// <summary>
        ///是否正在旋转
        /// </summary>
        bool        _bRotatting;
        /// <summary>
        ///此次的旋转轴
        /// </summary>
        real3       _rotationAxis;
        /// <summary>
        ///此次的旋转角权重
        /// </summary>
        real        _rotationAngleWeight;
        /// <summary>
        ///旋转过的角度
        /// </summary>
        real        _offAngle;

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
        ///旋转吸附是否启用
        /// </summary>
        bool                _adsorptionEnabled;
        /// <summary>
        ///旋转吸附标志
        /// </summary>
        AdsorptionFlags     _adsorptionFlags;
        /// <summary>
        ///旋转吸附角度
        /// </summary>
        real                _adsorptionAngle;

        /// <summary>
        ///回调
        /// </summary>
        MDelegate           _delegate;
    };

    using   EditAxisRotate    =   SharedPtr<FEEditAxisRotate>;
}
