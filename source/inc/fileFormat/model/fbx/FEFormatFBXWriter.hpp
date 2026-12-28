#pragma     once

#include    "../../../FEStreamWriter.hpp"
#include    "../../../skin/asset/FESkin.hpp"
#include    "../../../animation/FEAnimClip.hpp"
#include    "FEFormatFBX.hpp"
#include    "FEFbxBinary.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatFBXWriter,"{C27B8E51-6A3F-4D92-B718-3E9C1A65D0B2}");

    /// <summary>
    /// 将现有 FENode/FEMesh/FESkeleton/FEAnimation 反向序列化到标准二进制 FBX。
    /// 所有 FBX 节点、属性、连接均由本模块自行构造,不使用任何第三方 FBX 代码。
    /// </summary>
    class   FE_API  FEFormatFBXWriter :public FEStreamWriter
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatFBXWriter)
    public:
        /// <summary>
        /// 构造写入器
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEFormatFBXWriter(FEContext& ctx)
            :FEStreamWriter(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源写入器</param>
        FEFormatFBXWriter(const FEFormatFBXWriter& other)
            :FEStreamWriter(other)
        {}
        /// <summary>
        /// 获取支持格式
        /// </summary>
        /// <returns>FBX 格式描述</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 写 FBX 文件
        /// </summary>
        /// <param name="objects">待写入对象,通常为场景根节点</param>
        /// <param name="file">目标文件</param>
        /// <returns>true 表示成功</returns>
        virtual bool    writeFile(const Objects& objects,const String& file) override;
        /// <summary>
        /// 写 FBX 到字节流
        /// </summary>
        /// <param name="objects">待写入对象</param>
        /// <param name="writer">目标流</param>
        /// <returns>true 表示全部字节写入成功</returns>
        virtual bool    writeBuffer(const Objects& objects,FEWriter& writer) override;
        /// <summary>
        /// 指定输出版本,默认 7400
        /// </summary>
        /// <param name="version">FBX 版本,当前支持 7400/7500</param>
        void    setVersion(uint32 version)
        {
            _version    =   version;
        }
        /// <summary>
        /// 生成格式注册信息
        /// </summary>
        /// <returns>FBX 写入格式</returns>
        static  Formats formatList()
        {
            return  FEFbxFormat::formats(UUIDOF(FEFormatFBXWriter));
        }
    protected:
        /// <summary>
        /// 导出上下文,保存运行时对象到 FBX ID 的映射
        /// </summary>
        struct  ExportContext
        {
            /// <summary>
            /// 对象指针到 FBX 对象 ID 的映射
            /// </summary>
            template<typename T>
            using   IdMap   =   std::unordered_map<T,int64>;
            /// <summary>
            /// 动画片段到堆栈 ID 与层 ID 的映射
            /// </summary>
            using   AnimationClipMap    =   std::unordered_map<const FEAnimClip*,std::pair<int64,int64>>;
            /// <summary>
            /// 对象类型到数量的映射
            /// </summary>
            using   ObjectCountMap      =   std::map<String,int32>;

            /// <summary>
            /// 输出文档
            /// </summary>
            FEFbxDocument       _document;
            /// <summary>
            /// Objects 节点
            /// </summary>
            FEFbxNode*          _objects        =   nullptr;
            /// <summary>
            /// Connections 节点
            /// </summary>
            FEFbxNode*          _connections    =   nullptr;
            /// <summary>
            /// 下一个可用对象 ID
            /// </summary>
            int64               _nextId         =   100000000;
            /// <summary>
            /// 节点到 ID
            /// </summary>
            IdMap<FENode*>      _nodeIds;
            /// <summary>
            /// 网格到 ID
            /// </summary>
            IdMap<FEMesh*>      _meshIds;
            /// <summary>
            /// 材质到 ID
            /// </summary>
            IdMap<FEMaterial*>  _materialIds;
            /// <summary>
            /// 蒙皮数据到 Skin ID
            /// </summary>
            IdMap<const FESkeleton*> _skinIds;
            /// <summary>
            /// 节点到几何 ID
            /// </summary>
            IdMap<const FENode*> _geometryByNode;
            /// <summary>
            /// 节点到 Skin ID
            /// </summary>
            IdMap<const FENode*> _skinByNode;
            /// <summary>
            /// 动画 Clip 到共享的 Stack/Layer ID
            /// </summary>
            AnimationClipMap    _animationClips;
            /// <summary>
            /// 对象类型到数量,用于 Definitions 声明
            /// </summary>
            ObjectCountMap      _objectCounts;
        };
        /// <summary>
        /// 构建包含文件头、全局设置、对象和连接的完整 FBX 文档
        /// </summary>
        /// <param name="objects">待导出的场景对象</param>
        /// <param name="context">输出上下文</param>
        /// <returns>true 表示构建成功</returns>
        bool        buildDocument(const Objects& objects,ExportContext& context);
        /// <summary>
        /// 导出一个根节点及其全部子树
        /// </summary>
        /// <param name="context">导出上下文</param>
        /// <param name="node">根节点</param>
        void        exportNode(ExportContext& context,FENode* node);
        /// <summary>
        /// 导出节点变换和 Model 对象
        /// </summary>
        /// <param name="context">导出上下文</param>
        /// <param name="node">引擎节点</param>
        /// <returns>FBX 对象 ID</returns>
        int64       exportModel(ExportContext& context,FENode* node);
        /// <summary>
        /// 导出网格、图层和蒙皮
        /// </summary>
        /// <param name="context">导出上下文</param>
        /// <param name="node">网格节点</param>
        /// <param name="modelId">对应 Model ID</param>
        void        exportMeshAndSkin(ExportContext& context,FENode* node,int64 modelId);
        /// <summary>
        /// 导出一个动画组件
        /// </summary>
        /// <param name="context">导出上下文</param>
        /// <param name="node">目标节点</param>
        /// <param name="animation">动画组件</param>
        void        exportAnimation(ExportContext& context,FENode* node,FEAnimation* animation);
        /// <summary>
        /// 添加 OO 连接
        /// </summary>
        /// <param name="context">导出上下文</param>
        /// <param name="child">子对象 ID</param>
        /// <param name="parent">父对象 ID</param>
        void        connectOO(ExportContext& context,int64 child,int64 parent);
        /// <summary>
        /// 添加 OP 属性连接
        /// </summary>
        /// <param name="context">导出上下文</param>
        /// <param name="child">子对象 ID</param>
        /// <param name="parent">父对象 ID</param>
        /// <param name="property">父属性名</param>
        void        connectOP(ExportContext& context,int64 child,int64 parent,const String& property);
        /// <summary>
        /// 创建带 ID/名称/子类型的对象节点
        /// </summary>
        /// <param name="context">导出上下文</param>
        /// <param name="type">对象类型</param>
        /// <param name="name">对象名称</param>
        /// <param name="subType">子类型</param>
        /// <returns>对象 ID</returns>
        int64       newObject(ExportContext& context,const char* type,const String& name,const String& subType);
        /// <summary>
        /// 添加 Properties70 的向量属性
        /// </summary>
        /// <param name="object">对象节点</param>
        /// <param name="name">属性名</param>
        /// <param name="type">FBX 属性类型名,如 Lcl Translation</param>
        /// <param name="value">属性值</param>
        void        addPropertyVector( FEFbxNode& object,const char* name
                                     , const char* type,const real3& value);
        /// <summary>
        /// 添加 Properties70 的数值属性
        /// </summary>
        /// <param name="object">对象节点</param>
        /// <param name="name">属性名</param>
        /// <param name="value">属性值</param>
        void        addPropertyNumber(FEFbxNode& object,const char* name,double value);
        /// <summary>
        /// 添加 double 数组子节点
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="name">节点名</param>
        /// <param name="values">数组值</param>
        void        addDoubleArray(FEFbxNode& parent,const char* name,const FEFbxDoubles& values);
        /// <summary>
        /// 添加 int64 数组子节点
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="name">节点名</param>
        /// <param name="values">数组值</param>
        void        addInt64Array(FEFbxNode& parent,const char* name,const FEFbxInt64s& values);
        /// <summary>
        /// 添加 16 个 double 的矩阵节点
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="name">节点名</param>
        /// <param name="matrix">矩阵</param>
        void        addMatrix(FEFbxNode& parent,const char* name,const mat4r& matrix);
    protected:
        /// <summary>
        /// 输出 FBX 版本
        /// </summary>
        uint32      _version    =   7400;
    };
}
