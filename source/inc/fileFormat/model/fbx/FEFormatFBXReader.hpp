#pragma     once

#include    "../../../FEStreamReader.hpp"
#include    "../../../FEFileSystem.hpp"
#include    "../../../FEMathUtil.hpp"
#include    "../../../animation/FEAnimation.hpp"
#include    "../../../animation/FEPlayback.hpp"
#include    "../../../material/FEMaterialPBR.hpp"
#include    "../../../skin/asset/FESkin.hpp"
#include    "../../../mesh/FEMeshBuilder.hpp"
#include    "../../../../core/graphic/FETextureHelper.hpp"
#include    "FEFormatFBX.hpp"
#include    "FEFbxBinary.hpp"

#include    <unordered_map>
#include    <unordered_set>

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatFBXReader,"{B16A74E2-4B8D-4F63-9E57-2C8A0D93F7A1}");

    /// <summary>
    /// 完全自研的 FBX 场景读取器。直接解释 FBX Objects/Connections 节点树,
    /// 转换为现有 FENode/FEMesh/FEMaterialPBR/FESkeleton/FEAnimation 对象。
    /// 不链接 FBX SDK、Assimp、zlib 或任何第三方 FBX 处理代码。
    /// </summary>
    class   FE_API  FEFormatFBXReader :public FEStreamReader
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatFBXReader)
    public:
        /// <summary>
        /// 单个 FBX 对象的 ID 与原始节点
        /// </summary>
        struct  ObjectEntry
        {
            /// <summary>
            /// FBX 全局对象 ID
            /// </summary>
            int64                   _id         =   0;
            /// <summary>
            /// 对象原始节点
            /// </summary>
            const FEFbxNode*        _node       =   nullptr;
            /// <summary>
            /// 对象名称(不含 FBX 的 \x00\x01Class 后缀)
            /// </summary>
            String                  _name;
            /// <summary>
            /// 对象子类型,如 Mesh、LimbNode、Skin、Cluster
            /// </summary>
            String                  _subType;
        };
        /// <summary>
        /// 双精度三分量向量
        /// </summary>
        using   FbxVec3     =   tvec3<double>;
        /// <summary>
        /// 双精度四分量向量
        /// </summary>
        using   FbxVec4     =   tvec4<double>;
        /// <summary>
        /// real 数值数组
        /// </summary>
        using   Reals       =   reals;
        /// <summary>
        /// 对象 ID 到对象条目的映射
        /// </summary>
        using   ObjectMap   =   std::unordered_map<int64,ObjectEntry>;
        /// <summary>
        /// 子对象 ID 列表
        /// </summary>
        using   IdList      =   int64s;
        /// <summary>
        /// 父对象 ID 到子对象 ID 列表的映射
        /// </summary>
        using   ConnectionMap   =   std::unordered_map<int64,IdList>;
        /// <summary>
        /// 属性连接键(父对象 ID + 属性名)对应的子对象 ID
        /// </summary>
        using   PropertyConnections =   std::unordered_map<String,IdList>;
        /// <summary>
        /// FBX 模型 ID 到引擎节点的映射
        /// </summary>
        using   NodeMap     =   std::unordered_map<int64,Node>;
        /// <summary>
        /// 一个材质组对应的网格及蒙皮迁移数据
        /// </summary>
        struct  GeometryPart
        {
            /// <summary>
            /// 引擎网格
            /// </summary>
            Mesh    _mesh;
            /// <summary>
            /// 每个展开顶点对应的源控制点
            /// </summary>
            uints   _controls;
            /// <summary>
            /// 材质连接顺序索引
            /// </summary>
            int64   _materialIndex  =   0;
        };
        /// <summary>
        /// 材质组网格部件列表
        /// </summary>
        using   GeometryParts   =   std::vector<GeometryPart>;
        /// <summary>
        /// 模型与几何组合 ID 到材质组网格列表的映射;几何补偿随模型变化,不能跨实例共用
        /// </summary>
        using   MeshMap     =   std::map<std::pair<int64,int64>,GeometryParts>;
        /// <summary>
        /// FBX 材质 ID 到引擎材质的映射
        /// </summary>
        using   MaterialMap =   std::unordered_map<int64,Material>;
        /// <summary>
        /// FBX 骨架 ID 到共享蒙皮数据的映射
        /// </summary>
        using   SkinMap     =   std::unordered_map<int64,SharedPtr<FESkeleton>>;
        /// <summary>
        /// 诊断统计,用于全量模型验证与自动化测试
        /// </summary>
        struct  Statistics
        {
            /// <summary>
            /// 对象总数
            /// </summary>
            size_t  _objects       =   0;
            /// <summary>
            /// 连接总数
            /// </summary>
            size_t  _connections   =   0;
            /// <summary>
            /// 成功创建的节点数
            /// </summary>
            size_t  _nodes         =   0;
            /// <summary>
            /// 成功创建的网格数
            /// </summary>
            size_t  _meshes        =   0;
            /// <summary>
            /// 展开后的顶点总数
            /// </summary>
            size_t  _vertices      =   0;
            /// <summary>
            /// 三角形总数
            /// </summary>
            size_t  _triangles     =   0;
            /// <summary>
            /// 骨骼簇数量
            /// </summary>
            size_t  _clusters      =   0;
            /// <summary>
            /// 动画堆栈数量
            /// </summary>
            size_t  _stacks        =   0;
            /// <summary>
            /// 动画曲线数量
            /// </summary>
            size_t  _curves        =   0;
            /// <summary>
            /// 动画关键帧数量
            /// </summary>
            size_t  _keys          =   0;
            /// <summary>
            /// 被跳过的不受支持对象数
            /// </summary>
            size_t  _unsupported   =   0;
        };
    public:
        /// <summary>
        /// 本次导入创建的播放器列表
        /// </summary>
        using   Playbacks               =   std::vector<Playback>;
    public:
        /// <summary>
        /// 构造 FBX 读取器
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEFormatFBXReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        /// <summary>
        /// 拷贝构造读取器,不复制解析缓存与诊断结果
        /// </summary>
        /// <param name="other">源读取器</param>
        FEFormatFBXReader(const FEFormatFBXReader& other)
            :FEStreamReader(other)
        {}
        /// <summary>
        /// 获取支持的格式
        /// </summary>
        /// <returns>FBX 格式描述</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 从磁盘加载 FBX 文件,同时建立用于解析相对贴图的当前目录
        /// </summary>
        /// <param name="files">文件路径列表</param>
        /// <returns>每个文件的场景根节点</returns>
        virtual Objects readFiles(const Strings& files) override;
        /// <summary>
        /// 从内存缓冲区加载 FBX;内存模式下相对贴图基于进程当前工作目录
        /// </summary>
        /// <param name="buffers">FBX 字节缓冲区列表</param>
        /// <returns>解析出的场景根节点</returns>
        virtual Objects readBuffers(const Buffers& buffers) override;
        /// <summary>
        /// 获取最近一次导入的统计
        /// </summary>
        /// <returns>统计常量引用</returns>
        const   Statistics& statistics() const
        {
            return  _statistics;
        }
        /// <summary>
        /// 获取最近一次导入的警告信息
        /// </summary>
        /// <returns>警告列表</returns>
        const   Strings& warnings() const
        {
            return  _warnings;
        }
        /// <summary>
        /// 获取最近一次导入创建的动画播放器;播放器不属于场景根节点列表
        /// </summary>
        /// <returns>播放器列表引用</returns>
        Playbacks&  playbacks()
        {
            return  _playbacks;
        }
        /// <summary>
        /// 获取最近一次导入创建的动画播放器;播放器不属于场景根节点列表
        /// </summary>
        /// <returns>播放器列表常量引用</returns>
        const   Playbacks& playbacks() const
        {
            return  _playbacks;
        }
        /// <summary>
        /// 生成格式注册信息
        /// </summary>
        /// <returns>FBX 格式描述</returns>
        static  Formats formatList()
        {
            return  FEFbxFormat::formats(UUIDOF(FEFormatFBXReader));
        }
    protected:
        /// <summary>
        /// 已解码动画曲线,供全部采样帧复用
        /// </summary>
        struct  CurveData
        {
            /// <summary>
            /// 秒制关键帧时间
            /// </summary>
            Reals       _times;
            /// <summary>
            /// 原始曲线值
            /// </summary>
            Reals       _values;
            /// <summary>
            /// 每段插值类型
            /// </summary>
            uint32s     _types;
            /// <summary>
            /// 每段切线数据
            /// </summary>
            FEFbxDoubles _tangents;
        };
        /// <summary>
        /// 解析上下文:一个文件的对象表、连接表与转换缓存
        /// </summary>
        struct  Scene
        {
            /// <summary>
            /// OP 子对象 ID 到父对象 ID 与属性名的映射
            /// </summary>
            using   PropertyParentMap   =   std::unordered_map<int64,std::pair<int64,String>>;
            /// <summary>
            /// 动画曲线 ID 到解码数据的映射
            /// </summary>
            using   CurveMap            =   std::unordered_map<int64,CurveData>;
            /// <summary>
            /// 模型 ID 到几何补偿矩阵的映射
            /// </summary>
            using   TransformMap        =   std::unordered_map<int64,dmat4>;

            /// <summary>
            /// 原始文档,生命周期覆盖整个转换过程
            /// </summary>
            FEFbxDocument               _document;
            /// <summary>
            /// ID 对象表
            /// </summary>
            ObjectMap                   _objects;
            /// <summary>
            /// OO 父到子连接
            /// </summary>
            ConnectionMap               _children;
            /// <summary>
            /// OO 子到父连接
            /// </summary>
            ConnectionMap               _parents;
            /// <summary>
            /// OP 连接键(对象 ID:属性名)到子对象 ID
            /// </summary>
            PropertyConnections         _propertyChildren;
            /// <summary>
            /// OP 子对象 ID 到(父对象 ID,属性名)
            /// </summary>
            PropertyParentMap          _propertyParents;
            /// <summary>
            /// 模型到引擎节点
            /// </summary>
            NodeMap                     _nodes;
            /// <summary>
            /// 几何到网格
            /// </summary>
            MeshMap                     _meshes;
            /// <summary>
            /// 材质到引擎材质
            /// </summary>
            MaterialMap                 _materials;
            /// <summary>
            /// 骨架 ID 到共享皮肤
            /// </summary>
            SkinMap                     _skins;
            /// <summary>
            /// 动画曲线 ID 到解码缓存
            /// </summary>
            CurveMap                    _curves;
            /// <summary>
            /// 当前文件所在目录
            /// </summary>
            String                      _directory;
            /// <summary>
            /// 模型 ID 到几何补偿矩阵,供蒙皮绑定空间换算使用
            /// </summary>
            TransformMap                _geometricTransforms;
            /// <summary>
            /// 源文件单位换算到米的比例
            /// </summary>
            double                      _unitScale     =   1.0;
            /// <summary>
            /// 源文件 UpAxis(0=X,1=Y,2=Z)
            /// </summary>
            int                         _upAxis        =   1;
            /// <summary>
            /// UpAxis 符号
            /// </summary>
            int                         _upSign        =   1;
            /// <summary>
            /// FrontAxis(0=X,1=Y,2=Z)
            /// </summary>
            int                         _frontAxis     =   2;
            /// <summary>
            /// CoordAxis(0=X,1=Y,2=Z)
            /// </summary>
            int                         _coordAxis     =   0;
            /// <summary>
            /// 坐标系是否为右手
            /// </summary>
            bool                        _rightHanded   =   true;
            /// <summary>
            /// 根节点的坐标修正矩阵
            /// </summary>
            dmat4                       _axisTransform =   dmat4(1.0);
        };
        /// <summary>
        /// 图层元素的统一索引访问器
        /// </summary>
        struct  LayerChannel
        {
            /// <summary>
            /// 通道节点
            /// </summary>
            const FEFbxNode*        _node           =   nullptr;
            /// <summary>
            /// 映射方式,如 ByPolygonVertex/ByControlPoint/AllSame
            /// </summary>
            String                  _mapping;
            /// <summary>
            /// 引用方式,Direct/IndexToDirect
            /// </summary>
            String                  _reference;
            /// <summary>
            /// 值数组节点名,如 Normals/UV/Colors/Materials
            /// </summary>
            String                  _valueName;
            /// <summary>
            /// 索引数组节点名
            /// </summary>
            String                  _indexName;
        };
        /// <summary>
        /// 顶点蒙皮累加值
        /// </summary>
        struct  SkinInfluence
        {
            /// <summary>
            /// 单条骨骼索引与权重
            /// </summary>
            using   Weight      =   std::pair<uint16,float>;
            /// <summary>
            /// 骨骼影响列表
            /// </summary>
            using   Weights     =   std::vector<Weight>;

            /// <summary>
            /// 骨骼索引与权重
            /// </summary>
            Weights             _weights;
        };
        /// <summary>
        /// 解析一个已读入的文档
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="rootName">动画片段名前缀</param>
        /// <returns>根节点列表</returns>
        Nodes       convert(Scene& scene,const String& rootName);
        /// <summary>
        /// 建立对象 ID 表和连接索引
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <returns>true 表示存在 Objects 节点</returns>
        bool        indexObjects(Scene& scene);
        /// <summary>
        /// 读取全局单位与坐标设置
        /// </summary>
        /// <param name="scene">场景上下文</param>
        void        parseGlobalSettings(Scene& scene);
        /// <summary>
        /// 创建全部 Model 节点并递归建立父子关系
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <returns>场景根模型列表</returns>
        Nodes       createNodes(Scene& scene);
        /// <summary>
        /// 递归创建模型节点
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="id">模型对象 ID</param>
        /// <param name="parent">引擎父节点</param>
        /// <returns>新建或已存在的节点</returns>
        Node        createNode(Scene& scene,int64 id,Node parent);
        /// <summary>
        /// 将 FBX 模型局部变换转换为引擎 TRS
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="entry">模型对象</param>
        /// <param name="node">目标节点</param>
        void        applyNodeTransform(Scene& scene,const ObjectEntry& entry,Node node);
        /// <summary>
        /// 转换几何对象并挂接到模型
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="modelEntry">模型对象</param>
        /// <param name="node">目标节点</param>
        void        attachGeometry(Scene& scene,const ObjectEntry& modelEntry,Node node);
        /// <summary>
        /// 将一个 FBX Geometry 按材质组转换为引擎网格
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="entry">几何对象</param>
        /// <param name="modelEntry">使用该几何的模型,提供几何补偿</param>
        /// <returns>网格部件列表;无有效多边形时为空</returns>
        GeometryParts createMesh( Scene& scene,const ObjectEntry& entry
                                 , const ObjectEntry& modelEntry);
        /// <summary>
        /// 读取图层通道
        /// </summary>
        /// <param name="geometry">几何节点</param>
        /// <param name="type">通道类型,如 LayerElementNormal</param>
        /// <param name="valueName">值节点名</param>
        /// <param name="indexName">索引节点名</param>
        /// <returns>通道信息;不存在时 _node 为空</returns>
        LayerChannel findChannel(const FEFbxNode& geometry,const char* type,const char* valueName,const char* indexName) const;
        /// <summary>
        /// 读取 Properties70 中指定名称的向量属性
        /// </summary>
        /// <param name="node">对象节点</param>
        /// <param name="name">属性名</param>
        /// <param name="fallback">缺省值</param>
        /// <returns>三分量属性值</returns>
        FbxVec3     propertyVector(const FEFbxNode& node,const char* name,const FbxVec3& fallback = FbxVec3(0.0)) const;
        /// <summary>
        /// 读取 Properties70 中指定名称的标量属性
        /// </summary>
        /// <param name="node">对象节点</param>
        /// <param name="name">属性名</param>
        /// <param name="fallback">缺省值</param>
        /// <returns>属性值</returns>
        double      propertyNumber(const FEFbxNode& node,const char* name,double fallback = 0.0) const;
        /// <summary>
        /// 读取 Properties70 属性的完整节点
        /// </summary>
        /// <param name="node">对象节点</param>
        /// <param name="name">属性名</param>
        /// <returns>属性节点;不存在时为空</returns>
        const FEFbxNode* findProperty(const FEFbxNode& node,const char* name) const;
        /// <summary>
        /// 转换材质及其贴图连接
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="id">材质 ID</param>
        /// <returns>引擎材质</returns>
        Material    createMaterial(Scene& scene,int64 id);
        /// <summary>
        /// 创建或取得材质
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="id">材质 ID</param>
        /// <returns>材质;ID 无效时为空</returns>
        Material    material(Scene& scene,int64 id);
        /// <summary>
        /// 读取 Texture/Video 的文件名并加载贴图
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="textureId">Texture 对象 ID</param>
        /// <returns>纹理对象;文件缺失或解码失败时为空</returns>
        TexPtr      createTexture(Scene& scene,int64 textureId);
        /// <summary>
        /// 转换 Skin/Cluster 并挂接蒙皮组件
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="geometryId">几何 ID</param>
        /// <param name="modelNode">使用该几何的模型节点</param>
        /// <param name="controlPointCount">几何控制点数量</param>
        /// <param name="cornerControlPoints">每个展开顶点的控制点索引</param>
        /// <param name="vertexCount">展开顶点数量</param>
        /// <param name="createComponent">是否向模型节点添加蒙皮组件</param>
        /// <returns>true 表示存在并成功处理皮肤</returns>
        bool        attachSkin( Scene& scene
                              , int64 geometryId
                              , Node modelNode
                              , size_t controlPointCount
                              , const uints& cornerControlPoints
                              , size_t vertexCount
                              , bool createComponent = true);
        /// <summary>
        /// 转换动画堆栈为节点上的 FEAnimation/FEAnimClip
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="clipPrefix">片段名前缀</param>
        void        createAnimations(Scene& scene,const String& clipPrefix);
        /// <summary>
        /// 单文件导入的根节点及内容类型
        /// </summary>
        struct  ContentRoots
        {
            /// <summary>文件转换出的根节点</summary>
            Nodes   _roots;
            /// <summary>播放器名称</summary>
            String  _name;
            /// <summary>是否只含动画而不含网格</summary>
            bool    _animationOnly  =   false;
        };
        /// <summary>
        /// 合并独立动作文件并生成最终返回给场景的根对象
        /// </summary>
        /// <param name="contents">按输入顺序排列的文件内容</param>
        /// <returns>模型根及无法完整合并的动作根</returns>
        Objects     assembleResults(const std::vector<ContentRoots>& contents);
        /// <summary>
        /// 将独立动作文件中的动画按节点名称迁移到模型骨骼
        /// </summary>
        /// <param name="actionRoots">动作文件的临时骨骼根节点</param>
        /// <param name="modelRoots">已加载模型的根节点</param>
        /// <param name="mergedRoots">输出无法完整合并、需要保留的动作根</param>
        /// <returns>成功迁移的动画组件数量</returns>
        size_t      mergeActionNodes( const Nodes& actionRoots
                                     , const Nodes& modelRoots
                                     , Nodes& mergedRoots);
        /// <summary>
        /// 收集节点子树中的动画并创建独立播放器
        /// </summary>
        /// <param name="roots">该文件转换出的根节点</param>
        /// <param name="name">播放器名称(通常为文件名或动画片段名)</param>
        /// <returns>包含全部动画的播放器;没有动画时返回空</returns>
        Playback    createPlayback(const Nodes& roots,const String& name);
        /// <summary>
        /// 按给定时间采样动画曲线,线性与常量路径保留 FBX 语义;
        /// 贝塞尔路径使用 KeyAttrDataFloat 的控制点做区间三次插值
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="curveId">动画曲线 ID</param>
        /// <param name="time">秒制采样时间</param>
        /// <returns>采样值;无关键帧时为 0</returns>
        double      sampleCurve(Scene& scene,int64 curveId,double time);
        /// <summary>
        /// 计算某模型在指定本地 TRS 下的完整 FBX 局部矩阵
        /// </summary>
        /// <param name="entry">模型对象</param>
        /// <param name="translation">平移</param>
        /// <param name="rotationEuler">欧拉角(度)</param>
        /// <param name="scale">缩放</param>
        /// <returns>FBX 约定的列主序局部矩阵</returns>
        dmat4       evaluateLocalMatrix( const ObjectEntry& entry
                                       , const FbxVec3& translation
                                       , const FbxVec3& rotationEuler
                                       , const FbxVec3& scale) const;
        /// <summary>
        /// 读取曲线的时间、数值和插值类型
        /// </summary>
        /// <param name="curve">AnimationCurve 对象</param>
        /// <param name="times">输出秒制时间</param>
        /// <param name="values">输出原始曲线值</param>
        /// <param name="types">输出每段插值类型</param>
        /// <returns>关键帧数量</returns>
        size_t      readCurveKeys( const ObjectEntry& curve
                                 , Reals& times
                                 , Reals& values
                                 , uint32s& types);
        /// <summary>
        /// 将路径转为可访问的绝对或相对路径
        /// </summary>
        /// <param name="scene">场景上下文</param>
        /// <param name="path">FBX 中保存的路径</param>
        /// <returns>候选磁盘路径</returns>
        String      resolvePath(Scene& scene,String path) const;
        /// <summary>
        /// 记录一次非致命警告
        /// </summary>
        /// <param name="message">警告内容</param>
        void        warn(const String& message);
    protected:
        /// <summary>
        /// 几何 ID 到控制点数量的映射
        /// </summary>
        using   ControlPointCountMap    =   std::unordered_map<int64,size_t>;
        /// <summary>
        /// 纹理 ID 到 GPU 纹理的映射
        /// </summary>
        using   TextureMap              =   std::unordered_map<int64,TexPtr>;

        /// <summary>
        /// 最近一次导入创建的播放器
        /// </summary>
        Playbacks   _playbacks;

        /// <summary>
        /// 最近一次导入统计
        /// </summary>
        Statistics  _statistics;
        /// <summary>
        /// 最近一次导入警告
        /// </summary>
        Strings     _warnings;
        /// <summary>
        /// 每个几何控制点数量
        /// </summary>
        ControlPointCountMap _controlPointCounts;
        /// <summary>
        /// 纹理 ID 到 GPU 纹理的缓存
        /// </summary>
        TextureMap  _textureCache;
    };
}
