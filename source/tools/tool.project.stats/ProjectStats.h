#pragma     once

#include    <cstdint>
#include    <string>
#include    <vector>

namespace   STATS
{
    /// <summary>
    /// 文本类型别名
    /// </summary>
    using   Text    =   std::string;

    /// <summary>
    /// 单张纹理的统计信息
    /// </summary>
    struct  TextureRecord
    {
        /// <summary>
        /// 纹理名称
        /// </summary>
        Text        _name;
        /// <summary>
        /// 像素格式名称
        /// </summary>
        Text        _format;
        /// <summary>
        /// 纹理类型(2D / CUBE / 2D-Array)
        /// </summary>
        Text        _type;
        /// <summary>
        /// 纹理宽度
        /// </summary>
        uint32_t    _width      =   0;
        /// <summary>
        /// 纹理高度
        /// </summary>
        uint32_t    _height     =   0;
        /// <summary>
        /// mipmap 层数
        /// </summary>
        uint32_t    _mipmaps    =   1;
    };

    /// <summary>
    /// 按几何体类型聚合的统计项
    /// </summary>
    struct  GeometryTypeRecord
    {
        /// <summary>
        /// 类型名称(引擎类名或"三角网格")
        /// </summary>
        Text        _name;
        /// <summary>
        /// 类型中文说明
        /// </summary>
        Text        _alias;
        /// <summary>
        /// 是否为参数化几何体
        /// </summary>
        bool        _parametric =   false;
        /// <summary>
        /// 该类型数量
        /// </summary>
        uint64_t    _count      =   0;
    };

    /// <summary>
    /// 顶点格式统计项
    /// </summary>
    struct  VertexFormatRecord
    {
        /// <summary>
        /// 顶点布局说明,例如 POS:R32G32B32_FLOAT + NOR:R32G32B32_FLOAT
        /// </summary>
        Text        _layout;
        /// <summary>
        /// 单个顶点的字节数
        /// </summary>
        uint32_t    _stride =   0;
        /// <summary>
        /// 使用该布局的网格数量
        /// </summary>
        uint64_t    _count  =   0;
    };

    /// <summary>
    /// 按组件类型聚合的统计项
    /// </summary>
    struct  ComponentTypeRecord
    {
        /// <summary>
        /// 组件类名,取自 FEObject::className()
        /// </summary>
        Text        _name;
        /// <summary>
        /// 该类型组件数量
        /// </summary>
        uint64_t    _count  =   0;
    };

    /// <summary>
    /// 动画轨道类型聚合项
    /// </summary>
    struct  AnimationTrackRecord
    {
        /// <summary>
        /// 驱动属性名称
        /// </summary>
        Text        _property;
        /// <summary>
        /// 关键帧值类型名称
        /// </summary>
        Text        _valueType;
        /// <summary>
        /// 轨道数量
        /// </summary>
        uint64_t    _tracks =   0;
        /// <summary>
        /// 关键帧总数
        /// </summary>
        uint64_t    _keys   =   0;
    };

    /// <summary>
    /// 单个动画组件的统计信息
    /// </summary>
    struct  AnimationRecord
    {
        /// <summary>
        /// 所属节点名称
        /// </summary>
        Text        _node;
        /// <summary>
        /// 动画名称
        /// </summary>
        Text        _name;
        /// <summary>
        /// 轨道数量
        /// </summary>
        uint64_t    _tracks =   0;
        /// <summary>
        /// 关键帧数量
        /// </summary>
        uint64_t    _keys   =   0;
        /// <summary>
        /// 时间线起始时间(秒)
        /// </summary>
        double      _start  =   0.0;
        /// <summary>
        /// 时间线结束时间(秒)
        /// </summary>
        double      _end    =   0.0;
        /// <summary>
        /// 是否启用
        /// </summary>
        bool        _enabled =  true;
    };

    /// <summary>
    /// 动画统计汇总
    /// </summary>
    struct  AnimationSummary
    {
        /// <summary>
        /// 动画组件数量
        /// </summary>
        uint64_t    _animationCount        =   0;
        /// <summary>
        /// 去重后的动画剪辑数量
        /// </summary>
        uint64_t    _clipCount             =   0;
        /// <summary>
        /// 带动画的节点数量
        /// </summary>
        uint64_t    _animatedNodes         =   0;
        /// <summary>
        /// 轨道总数
        /// </summary>
        uint64_t    _trackCount            =   0;
        /// <summary>
        /// 关键帧总数
        /// </summary>
        uint64_t    _keyframeCount         =   0;
        /// <summary>
        /// 没有关键帧的动画数量
        /// </summary>
        uint64_t    _emptyAnimationCount   =   0;
        /// <summary>
        /// 被禁用的动画数量
        /// </summary>
        uint64_t    _disabledAnimationCount=   0;
        /// <summary>
        /// 时间线最早开始时间(秒)
        /// </summary>
        double      _start                 =   0.0;
        /// <summary>
        /// 时间线最晚结束时间(秒)
        /// </summary>
        double      _end                   =   0.0;
        /// <summary>
        /// 关键帧存储字节数估算
        /// </summary>
        uint64_t    _bytes                 =   0;
        /// <summary>
        /// 按属性与值类型聚合的轨道分布
        /// </summary>
        std::vector<AnimationTrackRecord>   _trackTypes;
        /// <summary>
        /// 动画明细,按关键帧数量降序
        /// </summary>
        std::vector<AnimationRecord>        _animations;
    };

    /// <summary>
    /// 运行时资源占用估算结果
    /// </summary>
    struct  RuntimeEstimate
    {
        /// <summary>
        /// 去重后的顶点总数
        /// </summary>
        uint64_t    _uniqueVertices     =   0;
        /// <summary>
        /// 去重后的三角面总数
        /// </summary>
        uint64_t    _uniqueFaces        =   0;
        /// <summary>
        /// 带几何体的节点数
        /// </summary>
        uint64_t    _nodesWithGeometry  =   0;
        /// <summary>
        /// 索引元素字节数(2 或 4)
        /// </summary>
        uint32_t    _indexElementSize   =   2;
        /// <summary>
        /// 估算采用的顶点字节数(按实际顶点布局加权平均)
        /// </summary>
        uint32_t    _vertexStride       =   32;
        /// <summary>
        /// 顶点池字节数
        /// </summary>
        uint64_t    _vertexBytes        =   0;
        /// <summary>
        /// 索引池字节数
        /// </summary>
        uint64_t    _indexBytes         =   0;
        /// <summary>
        /// 实例与绘制命令缓冲字节数
        /// </summary>
        uint64_t    _instanceBytes      =   0;
        /// <summary>
        /// 纹理字节数(含 mip 与立方体面)
        /// </summary>
        uint64_t    _textureBytes       =   0;
        /// <summary>
        /// CPU 侧三角面数据字节数
        /// </summary>
        uint64_t    _faceDataBytes      =   0;
        /// <summary>
        /// 场景对象结构开销字节数
        /// </summary>
        uint64_t    _objectBytes        =   0;
        /// <summary>
        /// 动画关键帧存储字节数
        /// </summary>
        uint64_t    _animationBytes     =   0;
        /// <summary>
        /// 估算显存字节数
        /// </summary>
        uint64_t    _videoMemoryBytes   =   0;
        /// <summary>
        /// 估算运行内存字节数
        /// </summary>
        uint64_t    _memoryBytes        =   0;
        /// <summary>
        /// 估算所采用的说明
        /// </summary>
        Text        _note;
    };

    /// <summary>
    /// 一个工程文件的统计结果
    /// </summary>
    struct  ProjectStatsResult
    {
        /// <summary>
        /// 输入文件显示路径(UTF-8)
        /// </summary>
        Text        _filePath;
        /// <summary>
        /// 文件格式描述
        /// </summary>
        Text        _fileFormat;
        /// <summary>
        /// 文件版本号描述
        /// </summary>
        Text        _fileVersion;
        /// <summary>
        /// 文件字节数
        /// </summary>
        uint64_t    _fileSize       =   0;
        /// <summary>
        /// 文件最后修改时间,格式 yyyy-MM-dd HH:mm:ss
        /// </summary>
        Text        _fileTime;
        /// <summary>
        /// 入口(根)对象数量
        /// </summary>
        uint64_t    _rootCount      =   0;
        /// <summary>
        /// 文件头记录的对象表条目数量
        /// </summary>
        uint64_t    _objectCount    =   0;
        /// <summary>
        /// 节点数量(含子节点)
        /// </summary>
        uint64_t    _nodeCount      =   0;
        /// <summary>
        /// 挂接网格的节点引用次数
        /// </summary>
        uint64_t    _meshRefCount   =   0;
        /// <summary>
        /// 去重后的网格数量
        /// </summary>
        uint64_t    _meshCount      =   0;
        /// <summary>
        /// 参数化几何体数量
        /// </summary>
        uint64_t    _parametricCount    =   0;
        /// <summary>
        /// 非参数化几何体数量
        /// </summary>
        uint64_t    _nonParametricCount =   0;
        /// <summary>
        /// 挂接材质的节点引用次数
        /// </summary>
        uint64_t    _materialRefCount   =   0;
        /// <summary>
        /// 去重后的材质数量
        /// </summary>
        uint64_t    _materialCount      =   0;
        /// <summary>
        /// 节点上的组件总数(含动画组件)
        /// </summary>
        uint64_t    _componentCount     =   0;
        /// <summary>
        /// 三角面数量
        /// </summary>
        uint64_t    _faceCount          =   0;
        /// <summary>
        /// 顶点数量
        /// </summary>
        uint64_t    _vertexCount        =   0;
        /// <summary>
        /// 三角图元数量
        /// </summary>
        uint64_t    _trianglePrimitiveCount =   0;
        /// <summary>
        /// 线图元数量
        /// </summary>
        uint64_t    _linePrimitiveCount     =   0;
        /// <summary>
        /// 点图元数量
        /// </summary>
        uint64_t    _pointPrimitiveCount    =   0;
        /// <summary>
        /// 索引数据实际字节数
        /// </summary>
        uint64_t    _indexBytesActual       =   0;
        /// <summary>
        /// 顶点字节数加权和(顶点数 × 顶点步长),用于估算加权平均步长
        /// </summary>
        uint64_t    _vertexStrideSum        =   0;
        /// <summary>
        /// 解析耗时(秒)
        /// </summary>
        double      _parseSeconds       =   0.0;
        /// <summary>
        /// 按类型聚合的几何体统计
        /// </summary>
        std::vector<GeometryTypeRecord>     _geometryTypes;
        /// <summary>
        /// 按顶点布局聚合的统计
        /// </summary>
        std::vector<VertexFormatRecord>     _vertexFormats;
        /// <summary>
        /// 按组件类名聚合的统计
        /// </summary>
        std::vector<ComponentTypeRecord>    _componentTypes;
        /// <summary>
        /// 纹理清单
        /// </summary>
        std::vector<TextureRecord>          _textures;
        /// <summary>
        /// 动画统计汇总
        /// </summary>
        AnimationSummary                    _animation;
        /// <summary>
        /// 运行时资源占用估算
        /// </summary>
        RuntimeEstimate                     _runtime;
        /// <summary>
        /// 解析过程中的告警信息
        /// </summary>
        Text        _warning;
        /// <summary>
        /// 解析失败原因
        /// </summary>
        Text        _error;
        /// <summary>
        /// 是否解析成功
        /// </summary>
        bool        _ok             =   false;
        /// <summary>
        /// 纹理总数
        /// </summary>
        /// <returns>纹理数量</returns>
        uint64_t    textureCount() const
        {
            return  (uint64_t)_textures.size();
        }
        /// <summary>
        /// 几何体总数
        /// </summary>
        /// <returns>参数化与非参数化几何体数量之和</returns>
        uint64_t    geometryCount() const
        {
            return  _parametricCount + _nonParametricCount;
        }
    };

    /// <summary>
    /// 把字节数格式化为易读字符串
    /// </summary>
    /// <param name="size">字节数</param>
    /// <returns>格式化结果,例如 12.34 MB</returns>
    Text    formatBytes(uint64_t size);

    /// <summary>
    /// 给整数添加千位分隔符
    /// </summary>
    /// <param name="value">原始数值</param>
    /// <returns>格式化结果,例如 1,234,567</returns>
    Text    formatNumber(uint64_t value);

    /// <summary>
    /// 把秒数格式化为保留三位的文本
    /// </summary>
    /// <param name="seconds">秒数</param>
    /// <returns>格式化结果,例如 1.234 s</returns>
    Text    formatSeconds(double seconds);

    /// <summary>
    /// 取文件最后修改时间的文本形式
    /// </summary>
    /// <param name="path">文件全路径</param>
    /// <returns>时间字符串 yyyy-MM-dd HH:mm:ss,读取失败返回空串</returns>
    Text    fileModifiedText(const Text& path);

    /// <summary>
    /// 把本机编码路径转换为 UTF-8,用于控制台与报告显示
    /// </summary>
    /// <param name="path">本机编码路径</param>
    /// <returns>UTF-8 文本</returns>
    Text    displayPath(const Text& path);

    /// <summary>
    /// 把顶点属性槽位转换为名称
    /// </summary>
    /// <param name="slot">槽位枚举值</param>
    /// <returns>槽位名称,例如 POS / NOR / UV0</returns>
    Text    inputSlotName(uint32_t slot);

    /// <summary>
    /// 把动画属性索引转换为名称
    /// </summary>
    /// <param name="prop">属性索引,取值见 FEPropertyIndex</param>
    /// <returns>属性名称,例如 Position.XYZ</returns>
    Text    propertyName(int prop);

    /// <summary>
    /// 把关键帧值数组的 variant 索引转换为类型名称
    /// </summary>
    /// <param name="index">variant 索引</param>
    /// <returns>类型名称,例如 real3 / quatr</returns>
    Text    valueTypeName(uint32_t index);

    /// <summary>
    /// 依据已解析的数据估算运行时内存与显存占用
    /// </summary>
    /// <param name="result">统计结果,写入其中的 _runtime 字段</param>
    void    computeRuntimeEstimate(ProjectStatsResult& result);
}
