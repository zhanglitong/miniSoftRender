#pragma     once

#include    "../FEContext.hpp"
#include    "../FEDelegate.hpp"
#include    "../FEFlags.hpp"
#include    "../FEMath.hpp"
#include    "../FEInputCom.hpp"

namespace   FE
{
    static  const float4    DisableColor = {0.3f, 0.3f, 0.3f, 1.0f};

    class   FECamera;
    /// <summary>
    /// 坐标轴基类:维护轴的全局变换矩阵与轴类型,提供轴向/位置访问
    /// </summary>
    class   FE_API  FEAxis :public FEInputCom
    {
    public:
        /// <summary>
        /// 轴类型:区分基本轴/编辑轴/浏览轴
        /// </summary>
        enum AxisType
        {
            /// <summary>
            /// 基本轴
            /// </summary>
            AxisTypeBase    =   0,
            /// <summary>
            /// 编辑轴
            /// </summary>
            AxisTypeEdit    =   1,
            /// <summary>
            /// 浏览轴
            /// </summary>
            AxisTypeBrowse  =   2,
        };
    protected:
        /// <summary>
        /// 轴的全局变换矩阵(位置/旋转/切变/缩放)
        /// </summary>
        mat4r           _gloabalMat;
        /// <summary>
        /// 当前轴类型
        /// </summary>
        AxisType        _axisType;
    public:
        /// <summary>
        /// 获取世界空间 X 轴单位方向
        /// </summary>
        /// <returns>X 轴单位向量(1,0,0)</returns>
        static const real3 AxisX()
        {
            return real3(1.0, 0.0, 0.0);
        }
        /// <summary>
        /// 获取世界空间 Y 轴单位方向
        /// </summary>
        /// <returns>Y 轴单位向量(0,1,0)</returns>
        static const real3 AxisY()
        {
            return real3(0.0, 1.0, 0.0);
        }
        /// <summary>
        /// 获取世界空间 Z 轴单位方向
        /// </summary>
        /// <returns>Z 轴单位向量(0,0,1)</returns>
        static const real3 AxisZ()
        {
            return real3(0.0, 0.0, 1.0);
        }
    public:
        /// <summary>
        /// 构造坐标轴:记录轴类型并绑定输入系统上下文
        /// </summary>
        /// <param name="type">轴类型(基本轴/编辑轴/浏览轴)</param>
        /// <param name="ctx">引擎上下文</param>
        FEAxis(AxisType type, FEContext& ctx);

        /// <summary>
        /// 析构坐标轴
        /// </summary>
        virtual ~FEAxis();
    public:
        /// <summary>
        /// 获取轴类型
        /// </summary>
        /// <returns>具体请查看 AxisType 类型</returns>
        inline AxisType axisType()const
        {
            return _axisType;
        }
        /// <summary>
        /// 设置轴变换矩阵
        /// 理论来说，这个矩阵应该包含
        /// TMat(位置,决定轴显示的位置)
        /// RMat(旋转,决定轴的朝向)
        /// SHMat(切变,会导致轴两两不垂直,但对于包含切变矩阵的模型来说，这是正常现象)
        /// SMat(缩放,但不会因为缩放而改变轴的大小,也就是说缩放是不会生效的)
        /// </summary>
        /// <param name="transform">轴变换矩阵</param>
        inline void     setTransform(const mat4r& transform)
        {
            if (_gloabalMat == transform)
                return;
            _gloabalMat = transform;
            _internalFlags.addFlag(InteralFlag_Update);
            _ctx.requireNextFrame();
        }
        /// <summary>
        /// 只修改位置部分
        /// </summary>
        /// <param name="trans">新的世界空间位置</param>
        inline  void    setTranslation(const real3& trans)
        {
            /// 位置没变化时不请求重绘,避免编辑器每帧同步造成无效刷新
            if (_gloabalMat[3][0] == trans.x
                && _gloabalMat[3][1] == trans.y
                && _gloabalMat[3][2] == trans.z)
                return;
            _gloabalMat[3] = glm::vec4(trans, 1.0f);
            _internalFlags.addFlag(InteralFlag_Update);
            _ctx.requireNextFrame();
        }
        /// <summary>
        /// 在当前位置上叠加平移量(只改位移分量)
        /// </summary>
        /// <param name="trans">世界空间增量位移</param>
        inline  void    appTranslation(const real3& trans)
        {
            _gloabalMat[3]   += glm::vec4(trans, 0.0f);
            _gloabalMat[3].w =   1;
            _internalFlags.addFlag(InteralFlag_Update);
            _ctx.requireNextFrame();
        }
        /// <summary>
        /// 获取轴变换矩阵
        /// </summary>
        /// <returns>轴变换矩阵</returns>
        const mat4r&    transform() const
        {
            return _gloabalMat;
        }
        /// <summary>
        /// 获取轴的位置
        /// </summary>
        /// <returns>轴的位置</returns>
        inline real3    position() const
        {
            return real3(_gloabalMat[3][0], _gloabalMat[3][1], _gloabalMat[3][2]);
        }
        /// <summary>
        /// 获取X轴方向
        /// </summary>
        /// <returns>X轴方向</returns>
        inline real3    axisX() const
        {
            mat4r t = transform();
            t[3] = real4(real3(0.0), 1.0);
            real3 axis = normalize(real3(t * real4(AxisX(), 0.0)));
            return axis;
        }
        /// <summary>
        /// 获取Y轴方向
        /// </summary>
        /// <returns>Y轴方向</returns>
        inline real3    axisY() const
        {
            mat4r t = transform();
            t[3] = real4(real3(0.0), 1.0);
            real3 axis = normalize(real3(t * real4(AxisY(), 0.0)));
            return axis;
        }
        /// <summary>
        /// 获取Z轴方向
        /// </summary>
        /// <returns>Z轴方向</returns>
        inline real3    axisZ() const
        {
            mat4r t = transform();
            t[3] = real4(real3(0.0), 1.0);
            real3 axis = normalize(real3(t * real4(AxisZ(), 0.0)));
            return axis;
        }
    protected:
        /// <summary>
        /// 获取垂直于X轴的一个任意单位向量
        ///  理论上这里应该返回 axisY() 或 axisZ()
        ///  但是由于当前轴有可能发生切变导致 XYZ俩俩不垂直，因此需要从新计算
        /// </summary>
        /// <returns>垂直于X轴的一个任意单位向量</returns>
        real3   vectorPerpendicularToAxisX() const;
        /// <summary>
        /// 获取垂直于Y轴的一个任意单位向量
        ///  理论上这里应该返回 axisZ() 或 axisX()
        ///  但是由于当前轴有可能发生切变导致 XYZ俩俩不垂直，因此需要从新计算
        /// </summary>
        /// <returns>垂直于Y轴的一个任意单位向量</returns>
        real3   vectorPerpendicularToAxisY() const;
        /// <summary>
        /// 获取垂直于Z轴的一个任意单位向量
        ///  理论上这里应该返回 axisX() 或 axisY()
        ///  但是由于当前轴有可能发生切变导致 XYZ俩俩不垂直，因此需要从新计算
        /// </summary>
        /// <returns>垂直于Z轴的一个任意单位向量</returns>
        real3   vectorPerpendicularToAxisZ() const;
        /// <summary>
        /// 根据当前摄像机参数计算任意一个轴所在平面(最适合使用摄像机射线计算相交)
        /// </summary>
        /// <param name="camera">摄像机对象</param>
        /// <param name="axis">任意轴(单位向量)</param>
        /// <param name="outNor">结果平面的法线</param>
        /// <returns>返回true表示该平面存在，否则不存在(原因是摄像机与该轴共线(接近共线))</returns>
        bool    calcAxisPlaneNormalize(FECamera& camera, const real3& axis, real3& outNor) const;
    protected:
        /// <summary>
        /// 轴内部状态标志位
        /// </summary>
        enum InternalFlag
        {
            /// <summary>
            /// 无标志
            /// </summary>
            InteralFlag_None        =   0,
            /// <summary>
            /// 轴数据需要更新(变换或可见性变化)
            /// </summary>
            InteralFlag_Update      =   1 << 0,
            /// <summary>
            /// 轴当前可见
            /// </summary>
            InteralFlag_Visible     =   1 << 1,
        };
        using InternalFlags = FEFlags<InternalFlag, uint>;
        /// <summary>
        /// 轴内部状态标志集合
        /// </summary>
        InternalFlags _internalFlags;
    };
    /// <summary>
    /// 编辑坐标轴基类,提供编辑接口
    /// </summary>
    class   FE_API  FEEditAxis :public FEAxis
    {
    public:
        /// <summary>
        /// 编辑轴类型
        /// </summary>
        /// <summary>
        /// 编辑轴类型:移动/旋转/缩放及其单轴、面操作变体
        /// </summary>
        enum    EditAxisType
        {
            /// <summary>
            /// 基础类型(未细分)
            /// </summary>
            EditAxisTypeBase = 0,
            /// <summary>
            /// 移动
            /// </summary>
            EditAxisTypeMove,
            /// <summary>
            /// 旋转
            /// </summary>
            EditAxisTypeRotate,
            /// <summary>
            /// 缩放
            /// </summary>
            EditAxisTypeScale,
            /// <summary>
            /// 单轴移动
            /// </summary>
            EditAxisTypeSingleMove,
            /// <summary>
            /// 单轴旋转
            /// </summary>
            EditAxisTypeSingleRotate,
            /// <summary>
            /// 面移动
            /// </summary>
            EditAxisTypeFaceMove,
        };
        /// <summary>
        /// 编辑状态:一次拖拽从开始到结束的阶段
        /// </summary>
        enum    EditStatus
        {
            /// <summary>
            /// 开始编辑
            /// </summary>
            EditStart   =   0,
            /// <summary>
            /// 正在编辑
            /// </summary>
            Editting    =   1,
            /// <summary>
            /// 结束编辑
            /// </summary>
            EditEnd     =   2,
        };

        /// <summary>
        /// 轴 高亮状态改变 通知
        /// </summary>
        /// <param name="hovered">true表示轴被高亮 false 表示轴取消高亮</param>
        /// <param name="sender">发送者</param>
        using AxisHoveredChangedDelegage = FETMultiDelegate<void(bool hovered, FEEditAxis& sender)>;

        /// <summary>
        /// 轴 选中状态改变 通知
        /// </summary>
        /// <param name="selected">true表示轴被选中 false 表示轴取消选中</param>
        /// <param name="sender">发送者</param>
        using AxisSelectedChangedDelegate = FETMultiDelegate<void(bool selected, FEEditAxis& sender)>;

        /// <summary>
        /// 轴禁用/启用 通知
        /// </summary>
        /// <param name="selected">true表示轴被启用 false 表示轴被禁用</param>
        /// <param name="axis">轴枚举，具体值需要到子类中查看，比如移动轴的X轴枚举为 FEEditAxisMove::AXIS::AXIS_X;</param>
        /// <param name="sender">发送者</param>
        using AxisEnabledChangedDelegate = FETMultiDelegate<void(bool enabled, int axis, FEEditAxis& sender)>;

    protected:
        /// <summary>
        /// 编辑轴类型
        /// </summary>
        EditAxisType                _editAxisType;
        /// <summary>
        /// 轴高亮状态改变通知
        /// </summary>
        AxisHoveredChangedDelegage  _hoveredDelegate;
        /// <summary>
        /// 轴选中状态改变通知
        /// </summary>
        AxisSelectedChangedDelegate _selectedDelegate;
        /// <summary>
        /// 轴启用/禁用状态改变通知
        /// </summary>
        AxisEnabledChangedDelegate  _enabledDelegate;

    private:
        /// <summary>
        /// 内部轴禁用标志位(按 X/Y/Z 位记录被禁用的轴)
        /// </summary>
        enum InternalAxisFlag
        {
            /// <summary>
            /// 无标志
            /// </summary>
            IAF_None    =   0,
            /// <summary>
            /// X 轴被禁用
            /// </summary>
            IAF_Axis_X  =   1 << 0,
            /// <summary>
            /// Y 轴被禁用
            /// </summary>
            IAF_Axis_Y  =   1 << 1,
            /// <summary>
            /// Z 轴被禁用
            /// </summary>
            IAF_Axis_Z  =   1 << 2,
        };
        using InternalAxisFlags = FEFlags<InternalAxisFlag, int>;
        /// <summary>
        /// 当前被禁用轴的标志集合
        /// </summary>
        InternalAxisFlags _disabledAxices;
    public:
        /// <summary>
        /// 构造编辑轴:记录编辑轴类型并绑定输入系统上下文
        /// </summary>
        /// <param name="type">编辑轴类型</param>
        /// <param name="ctx">引擎上下文</param>
        FEEditAxis(EditAxisType type, FEContext& ctx);
        /// <summary>
        /// 析构编辑轴
        /// </summary>
        virtual ~FEEditAxis();
    public:
        /// <summary>
        /// 获取编辑轴类型
        /// </summary>
        inline EditAxisType editAxisType() const
        {
            return _editAxisType;
        }
        /// <summary>
        /// 获取轴 启用/禁用 通知
        /// </summary>
        inline AxisEnabledChangedDelegate& axisEnabledChangedDelegate()
        {
            return _enabledDelegate;
        }
        /// <summary>
        /// 轴禁用，默认情况下，所有轴都是启用状态
        /// </summary>
        /// <param name="axis">轴枚举，具体值需要到子类中查看，比如移动轴的X轴枚举为 FEEditAxisMove::AXIS::AXIS_X;</param>
        /// <param name="enabled">当值为true时，启用该轴，否则禁用该轴。</param>
        inline void     setEnabled(int axis, bool enabled)
        {
            if (enabled == this->enabled(axis))
                return;

            if (this->isEnumAxisX(axis))
            {
                enabled ? _disabledAxices.removeFlag(FEEditAxis::IAF_Axis_X) : _disabledAxices.addFlag(FEEditAxis::IAF_Axis_X);
                _enabledDelegate(enabled, axis, *this);
            }
            else if (this->isEnumAxisY(axis))
            {
                enabled ? _disabledAxices.removeFlag(FEEditAxis::IAF_Axis_Y) : _disabledAxices.addFlag(FEEditAxis::IAF_Axis_Y);
                _enabledDelegate(enabled, axis, *this);
            }
            else if (this->isEnumAxisZ(axis))
            {
                enabled ? _disabledAxices.removeFlag(FEEditAxis::IAF_Axis_Z) : _disabledAxices.addFlag(FEEditAxis::IAF_Axis_Z);
                _enabledDelegate(enabled, axis, *this);
            }
        }
        /// <summary>
        /// 获取某个轴是否被锁定
        /// </summary>
        /// <param name="axis">轴枚举，具体值需要到子类中查看，比如移动轴的X轴枚举为 FEEditAxisMove::AXIS::AXIS_X;</param>
        /// <returns>如果轴被禁用，返回false，否则返回true</returns>
        inline bool     enabled(int axis) const
        {
            if (this->isEnumAxisX(axis))
                return !_disabledAxices.hasFlag(FEEditAxis::IAF_Axis_X);
            else if (this->isEnumAxisY(axis))
                return !_disabledAxices.hasFlag(FEEditAxis::IAF_Axis_Y);
            else if (this->isEnumAxisZ(axis))
                return !_disabledAxices.hasFlag(FEEditAxis::IAF_Axis_Z);
            return false;
        }
    public:
        /// <summary>
        /// 获取轴高亮状态改变通知
        /// </summary>
        inline AxisHoveredChangedDelegage& axisHoveredChangedDelegate()
        {
            return _hoveredDelegate;
        }
        /// <summary>
        /// 获取轴选中状态改变通知
        /// </summary>
        inline AxisSelectedChangedDelegate& axisSelectedChangedDelegate()
        {
            return _selectedDelegate;
        }
        /// <summary>
        /// 是否有轴被高亮
        /// </summary>
        /// <returns>如果有轴被高亮，则返回true,否则返回false</returns>
        virtual bool    isAxisHovered() const = 0;
        /// <summary>
        /// 是否有轴被选中
        /// </summary>
        /// <returns>如果有轴被选中,则返回true,否则返回false</returns>
        virtual bool    isAxisSelected() const = 0;
        /// <summary>
        /// 取消轴的高亮状态
        /// </summary>
        virtual void    cancelHovered() = 0;
        /// <summary>
        /// 取消轴的选中状态
        /// </summary>
        virtual void    cancelSelected() = 0;
    protected:
        /// <summary>
        /// 判断某个值是否是X轴的枚举值,子类实现
        /// </summary>
        /// <param name="value">待判断的轴枚举值</param>
        /// <returns>true 表示该值代表 X 轴</returns>
        virtual bool    isEnumAxisX(int value) const = 0;
        /// <summary>
        /// 判断某个值是否是Y轴的枚举值,子类实现
        /// </summary>
        /// <param name="value">待判断的轴枚举值</param>
        /// <returns>true 表示该值代表 Y 轴</returns>
        virtual bool    isEnumAxisY(int value) const = 0;
        /// <summary>
        /// 判断某个值是否是Z轴的枚举值,子类实现
        /// </summary>
        /// <param name="value">待判断的轴枚举值</param>
        /// <returns>true 表示该值代表 Z 轴</returns>
        virtual bool    isEnumAxisZ(int value) const = 0;
    protected:
        /// <summary>
        /// 广播轴高亮状态改变通知,并请求下一帧重绘
        /// </summary>
        inline void     sendHoveredDelegate()
        {
            _ctx.requireNextFrame();
            _hoveredDelegate(this->isAxisHovered(), *this);
        }
        /// <summary>
        /// 广播轴选中状态改变通知,并请求下一帧重绘
        /// </summary>
        inline void     sendSelectedDelegate()
        {
            _ctx.requireNextFrame();
            _selectedDelegate(this->isAxisSelected(), *this);
        }
    };
}

