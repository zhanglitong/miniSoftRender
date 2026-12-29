#pragma     once
#include    <map>
#include    <set>
#include    <sstream>
#include    <utility>
#include    <algorithm>
#include    <cctype>
#include    <cmath>
#include    <cstring>
#include    <limits>
#include    <tuple>
#include    "../../../FEStreamWriter.hpp"
#include    "../../../FEWriterHelper.hpp"
#include    "../../../FENodeHelper.hpp"
#include    "../../../FEDateTime.hpp"
#include    "../../../mesh/FEMesh.hpp"
#include    "../../../material/FEMaterialPBR.hpp"
#include    "../../../image/FEImage.h"
#include    "../../../animation/FEAnimation.hpp"
#include    "../../../skin/asset/FESkin.hpp"
#include    "FEFormatGLTF.hpp"
/// tiny_gltf.h 的实现段(TINYGLTF_IMPLEMENTATION)位于其头文件保护之外,
/// 同一翻译单元内重复包含会重定义,因此统一由 Reader 头文件引入
#include    "FEFormatGLTFReader.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatGLTFWriter,"{7C1A9E24-3B6D-4F58-8C2E-1D9A5B7E3F60}");

    /// <summary>
    /// glTF 2.0 保存器:把引擎节点树(FENode/FEMesh/FEPrimitive/FEMaterialPBR)
    /// 输出为 .gltf(内嵌 base64 二进制)或 .glb(二进制容器)
    /// 支持的 glTF 特性:
    ///   1. 节点层级 + TRS(默认值不写入)
    ///   2. 顶点属性 POSITION/NORMAL/TANGENT/TEXCOORD_n/COLOR_n/JOINTS_0/WEIGHTS_0
    ///   3. 索引图元(8/16/32 位)与 6 种拓扑模式
    ///   4. PBR 金属度-粗糙度材质 + 全套贴图(图像内嵌)+ KHR 材质扩展
    ///   5. 节点 TRS 关键帧动画(平移/旋转/缩放;贝塞尔与欧拉曲线自适应采样为 LINEAR)
    ///   6. 蒙皮(glTF skins: joints + inverseBindMatrices,含蒙皮朝向修正)
    /// </summary>
    class   FEFormatGLTFWriter :public FEStreamWriter
    {
    public:
        /// <summary>
        /// 输出上下文:缓存已输出的二进制数据与材质/网格,避免重复写入
        /// </summary>
        struct  OutputCtx
        {
            /// <summary>
            /// 缓冲区指针 → 字节偏移的映射表
            /// </summary>
            using   BufferOffsets   =   std::map<const FEBuffer*,size_t>;
            /// <summary>
            /// 引擎材质指针 → glTF 材质索引的映射表
            /// </summary>
            using   MaterialIndices =   std::map<const FEMaterial*,int>;
            /// <summary>
            /// (网格,材质) 组合 → glTF 网格索引的映射表
            /// </summary>
            using   MeshIndices     =   std::map<std::pair<const FEMesh*,const FEMaterial*>,int>;
            /// <summary>
            /// 引擎节点指针 → glTF 节点索引的映射表
            /// </summary>
            using   NodeIndices     =   std::map<const FENode*,int>;
            /// <summary>
            /// 已遍历节点集合,用于防止节点共享重复导出与父子成环无限递归
            /// </summary>

            using   NodeSet         =   std::set<const FENode*>;
            /// <summary>
            /// 引擎纹理指针 → glTF 纹理索引的映射表
            /// </summary>
            using   TextureIndices  =   std::map<const FETexture*,int>;
            /// <summary>
            /// 纹理来源对象(FEFileBuffer/FEImage) → glTF 图像索引的映射表,
            /// 多张纹理共享同一来源时只内嵌一份图像
            /// </summary>
            using   ImageIndices    =   std::map<const FEObject*,int>;
            /// <summary>
            /// 采样器参数组合:相同参数的纹理只登记一个 glTF sampler
            /// </summary>
            struct  SamplerKey
            {
                /// <summary>
                /// glTF magFilter 常量
                /// </summary>
                int     _mag    =   0;
                /// <summary>
                /// glTF minFilter 常量
                /// </summary>
                int     _min    =   0;
                /// <summary>
                /// glTF wrapS 常量
                /// </summary>
                int     _wrapS  =   0;
                /// <summary>
                /// glTF wrapT 常量
                /// </summary>
                int     _wrapT  =   0;
                /// <summary>
                /// 字典序比较,供 std::map 作键使用
                /// </summary>
                /// <param name="other">对比键</param>
                /// <returns>true 表示本键小于对比键</returns>
                bool    operator<(const SamplerKey& other) const
                {
                    return  std::tie(_mag,_min,_wrapS,_wrapT)
                        <   std::tie(other._mag,other._min,other._wrapS,other._wrapT);
                }
            };
            /// <summary>
            /// 采样器参数组合 → glTF 采样器索引的映射表
            /// </summary>
            using   SamplerIndices  =   std::map<SamplerKey,int>;
            /// <summary>
            /// 顶点属性缓冲区指针 → accessor 索引的映射表,
            /// 同一网格被多个材质复用时避免重复建 accessor/bufferView
            /// </summary>
            using   AttributeIndices=   std::map<const FEAttribyteBuffer*,int>;
            /// <summary>
            /// 图元指针 → 索引 accessor 的映射表
            /// </summary>
            using   IndexIndices    =   std::map<const FEPrimitive*,int>;
            /// <summary>
            /// 骨骼数据指针 → glTF 蒙皮索引的映射表,
            /// 多节点共享同一份骨骼数据时只输出一次 skins
            /// </summary>
            using   SkinIndices     =   std::map<const FESkeleton*,int>;
            /// <summary>
            /// FEBuffer → 顶点 bufferView 索引的映射表
            /// </summary>
            using   BufferViewIndices   =   std::map<const FEBuffer*,int>;
            /// <summary>
            /// FEBuffer → 在 glTF buffer 中的字节偏移
            /// </summary>
            BufferOffsets           _bufferOffsets;
            /// <summary>
            /// 材质 → glTF 材质索引
            /// </summary>
            MaterialIndices         _materials;
            /// <summary>
            /// (网格,材质) → glTF 网格索引,同一网格搭配同一材质只输出一次
            /// </summary>
            MeshIndices             _meshs;
            /// <summary>
            /// 引擎节点 → glTF 节点索引,供动画通道建立 target.node
            /// </summary>
            NodeIndices             _nodes;
            /// <summary>
            /// 已被 addNode 处理过的节点
            /// </summary>
            NodeSet                 _nodeVisited;
            /// <summary>
            /// 引擎纹理 → glTF 纹理索引
            /// </summary>
            TextureIndices          _textures;
            /// <summary>
            /// 纹理来源对象 → glTF 图像索引
            /// </summary>
            ImageIndices            _images;
            /// <summary>
            /// 采样器参数 → glTF 采样器索引
            /// </summary>
            SamplerIndices          _samplers;
            /// <summary>
            /// 顶点属性缓冲区 → accessor 索引
            /// </summary>
            AttributeIndices        _attributes;
            /// <summary>
            /// 图元 → 索引 accessor 索引
            /// </summary>
            IndexIndices            _indices;
            /// <summary>
            /// 骨骼数据 → glTF 蒙皮索引
            /// </summary>
            SkinIndices             _skins;
            /// <summary>
            /// 顶点缓冲 → bufferView 索引
            /// </summary>
            BufferViewIndices       _views;
            /// <summary>
            /// 实际写入的 KHR 材质扩展(用于 model.extensionsUsed)
            /// </summary>
            Strings                 _extensions;
        };
        /// <summary>
        /// 引擎顶点格式 → glTF accessor 分量信息
        /// </summary>
        struct  FormatMapping
        {
            /// <summary>
            /// glTF 分量类型(TINYGLTF_COMPONENT_TYPE_*)
            /// </summary>
            int     _componentType  =   TINYGLTF_COMPONENT_TYPE_FLOAT;
            /// <summary>
            /// glTF accessor 类型(TINYGLTF_TYPE_SCALAR/VEC2/VEC3/VEC4)
            /// </summary>
            int     _type           =   TINYGLTF_TYPE_SCALAR;
            /// <summary>
            /// 是否按归一化整数解释分量
            /// </summary>
            bool    _normalized     =   false;
        };
        /// <summary>
        /// 动画目标类型:顺序对应 glTF 的 translation/rotation/scale
        /// </summary>
        enum    AnimTarget
        {
            /// <summary>
            /// 平移通道
            /// </summary>
            AT_TRANSLATION,
            /// <summary>
            /// 旋转通道
            /// </summary>
            AT_ROTATION,
            /// <summary>
            /// 缩放通道
            /// </summary>
            AT_SCALE,
            /// <summary>
            /// 每节点支持的 TRS 目标数量
            /// </summary>
            AT_COUNT
        };
        /// <summary>
        /// 参与同一个 TRS 通道合并的源轨道
        /// </summary>
        struct  AnimTrackSource
        {
            /// <summary>
            /// 引擎关键帧轨道(所有权属于动画 clip,导出期间保持有效)
            /// </summary>
            const FEKeyFrameTrack*  _track  =   nullptr;
            /// <summary>
            /// 引擎属性索引
            /// </summary>
            PropIndex       _property   =   -1;
            /// <summary>
            /// 所属动画组件在时间线上的起始偏移(秒)
            /// </summary>
            real            _offset     =   0.0;
            /// <summary>
            /// 所属剪辑的局部有效时间范围(秒)
            /// </summary>
            real2           _range      =   real2(0.0,0.0);
        };
        /// <summary>
        /// 源轨道列表
        /// </summary>
        using   AnimTrackSources    =   std::vector<AnimTrackSource>;
        /// <summary>
        /// 一个节点在一种 TRS 目标上的全部源轨道
        /// </summary>
        struct  AnimTargetTracks
        {
            /// <summary>
            /// 源轨道列表,保持组件内的原始顺序
            /// </summary>
            AnimTrackSources    _tracks;
        };
        /// <summary>
        /// 一个节点的动画导出数据及未被轨道覆盖分量的静态基准
        /// </summary>
        struct  AnimNodeData
        {
            /// <summary>
            /// 目标节点
            /// </summary>
            const FENode*   _node   =   nullptr;
            /// <summary>
            /// 节点导出时的本地 TRS,作为单轴轨道和空通道的基准
            /// </summary>
            FETransform     _base;
            /// <summary>
            /// 三类目标的源轨道
            /// </summary>
            AnimTargetTracks _targets[AT_COUNT];
        };
        /// <summary>
        /// 节点动画数据列表
        /// </summary>
        using   AnimNodeDatas       =   std::vector<AnimNodeData>;
        /// <summary>
        /// 同名的一组节点动画,对应一个 glTF animation
        /// </summary>
        struct  AnimGroup
        {
            /// <summary>
            /// glTF 动画名称
            /// </summary>
            String              _name;
            /// <summary>
            /// 参与该动画的节点数据
            /// </summary>
            AnimNodeDatas       _nodes;
        };
        /// <summary>
        /// 动画分组列表
        /// </summary>
        using   AnimGroups          =   std::vector<AnimGroup>;
        /// <summary>
        /// 合并、采样后的一条 glTF 动画通道数据
        /// </summary>
        struct  AnimChannelData
        {
            /// <summary>
            /// 关键帧时间(秒)
            /// </summary>
            reals               _times;
            /// <summary>
            /// 每个时间点的输出值;旋转为 xyzw,平移/缩放使用 xyz
            /// </summary>
            real4s              _values;
            /// <summary>
            /// glTF 采样器插值名,仅使用 LINEAR/STEP
            /// </summary>
            String              _interpolation =   "LINEAR";
        };
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatGLTFWriter)
    public:
        /// <summary>
        /// 构造保存器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatGLTFWriter(FEContext& ctx)
            :FEStreamWriter(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源保存器</param>
        FEFormatGLTFWriter(const FEFormatGLTFWriter& other)
            :FEStreamWriter(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>该保存器支持的格式列表</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 写文件,扩展名 .glb 时输出二进制容器,否则输出内嵌二进制的文本 glTF
        /// </summary>
        /// <param name="objects">待保存的对象列表(取其 FENode 子树)</param>
        /// <param name="file">输出文件路径(.glb 走二进制容器)</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeFile(const Objects& objects,const String& file) override
        {
            tinygltf::Model     model;
            OutputCtx           ctx;
            build(model,ctx,objects);

            tinygltf::TinyGLTF  gltf;
            bool                binary  =   isBinary(file);
            /// 图片/缓冲区全部内嵌,生成单文件 glTF
            return  gltf.WriteGltfSceneToFile(&model,file,true,true,true,binary);
        }
        /// <summary>
        /// 写入内存(文本 glTF,二进制数据以 base64 data URI 内嵌)
        /// </summary>
        /// <param name="objects">待保存的对象列表(取其 FENode 子树)</param>
        /// <param name="writer">内存输出流</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeBuffer(const Objects& objects,FEWriter& writer) override
        {
            tinygltf::Model     model;
            OutputCtx           ctx;
            build(model,ctx,objects);

            std::ostringstream  stream;
            tinygltf::TinyGLTF  gltf;
            if (!gltf.WriteGltfSceneToStream(&model,stream,true,false))
                return  false;
            const   String  json    =   stream.str();
            return  writer.writeBuffer(json.data(),json.size()) == json.size();
        }
    public:
        /// <summary>
        /// 获取本保存器登记的格式列表
        /// </summary>
        /// <returns>格式描述数组(.gltf + .glb)</returns>
        static  Formats formatList()
        {
            return  FEGLTFFormat::formats(UUIDOF(FEFormatGLTFWriter));
        }
    protected:
        /// <summary>
        /// 是否输出二进制 .glb
        /// </summary>
        /// <param name="file">输出文件路径</param>
        /// <returns>true 表示扩展名为 .glb</returns>
        static  bool    isBinary(const String& file)
        {
            const   size_t  pos =   file.rfind('.');
            if (pos == String::npos)
                return  false;
            String  ext =   file.substr(pos);
            for (auto& ch : ext)
                ch  =   char(tolower(static_cast<unsigned char>(ch)));
            return  ext == ".glb";
        }
        /// <summary>
        /// 构建 glTF 模型
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="objects">待保存的对象列表</param>
        void    build(tinygltf::Model& model,OutputCtx& ctx,const Objects& objects)
        {
            model.asset.version     =   "2.0";
            model.asset.generator   =   "FE Engine glTF Writer";

            tinygltf::Scene scene;
            scene.name  =   "Scene";
            for (auto& var : objects)
            {
                auto    node    =   var->cast<FENode>();
                if (node == nullptr)
                    continue;
                /// 已被其它根节点作为子节点导出过时不再重复挂到场景根,
                /// 否则同一 glTF 节点会出现多个父节点
                if (ctx._nodeVisited.find(node) != ctx._nodeVisited.end())
                    continue;
                int     index   =   addNode(model,ctx,node);
                if (index >= 0)
                    scene.nodes.push_back(index);
            }
            model.scenes.push_back(std::move(scene));
            model.defaultScene  =   0;
            /// 蒙皮必须在全部节点入表之后导出:joints 需要引用已生成的节点索引
            exportSkins(model,ctx);
            exportAnimations(model,ctx,objects);
            model.extensionsUsed    =   ctx._extensions;

            /// 至少一个 buffer,写出时 tinygltf 会把数据放进 buffer[0]
            if (model.buffers.empty())
                model.buffers.emplace_back();
        }
        /// <summary>
        /// 追加节点(含子节点),返回 glTF 节点索引
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="node">待输出的节点(可含子节点)</param>
        /// <returns>glTF 节点索引,失败返回 -1</returns>
        int     addNode(tinygltf::Model& model,OutputCtx& ctx,const FENode* node)
        {
            if (node == nullptr)
                return  -1;
            /// 节点共享:同一节点被多个父节点引用时复用已生成的 glTF 节点;
            /// 父子成环时该节点尚未入表(索引仍为 -1),直接断开环
            if (!ctx._nodeVisited.insert(node).second)
            {
                auto    itr =   ctx._nodes.find(node);
                return  itr == ctx._nodes.end() ? -1 : itr->second;
            }

            tinygltf::Node  gltfNode;
            if (node->name() != nullptr)
                gltfNode.name  =   node->name();

            /// glTF 默认值:平移(0,0,0)/旋转(0,0,0,1)/缩放(1,1,1),默认时不写入
            const   real3   pos =   node->localTranslation();
            if (pos != real3(0,0,0))
                gltfNode.translation   =   {double(pos.x),double(pos.y),double(pos.z)};

            const   quatr   rot =   node->localRotation();
            if (rot != quatr(1,0,0,0))
                gltfNode.rotation      =   {double(rot.x),double(rot.y),double(rot.z),double(rot.w)};

            const   float3  scale   =   node->localScaling();
            if (scale != float3(1,1,1))
                gltfNode.scale         =   {double(scale.x),double(scale.y),double(scale.z)};

            ctx._nodes[node]    =   -1;
            if (node->mesh() != nullptr)
                gltfNode.mesh   =   addMesh(model,ctx,node->mesh().get(),node->material().get());

            /// 先递归子节点再入表:入表会使 model.nodes 扩容,不能持有其引用
            ints    childs;
            for (auto& var : node->children())
            {
                int     child   =   addNode(model,ctx,var.get());
                if (child >= 0)
                    childs.push_back(child);
            }
            gltfNode.children   =   std::move(childs);

            int     index   =   int(model.nodes.size());
            model.nodes.push_back(std::move(gltfNode));
            ctx._nodes[node]    =   index;
            return  index;
        }
        /// <summary>
        /// 判断网格是否带蒙皮所需的两组顶点属性(JOINTS_0 + WEIGHTS_0)
        /// </summary>
        /// <param name="mesh">待检查的网格</param>
        /// <returns>true 表示两组属性都存在,可导出 glTF 蒙皮</returns>
        static  bool    hasSkinAttributes(const FEMesh& mesh)
        {
            bool    joints  =   false;
            bool    weights =   false;
            for (auto& var : mesh.buffers())
            {
                const   FEInputSlot slot    =   var.attr().slot();
                if (slot == IS_VERTEX_BONE_INDEX)
                    joints  =   true;
                else if (slot == IS_VERTEX_BONE_WEIGHT)
                    weights =   true;
            }
            return  joints && weights;
        }
        /// <summary>
        /// 导出蒙皮:为挂有 FESkin 组件的网格节点生成 glTF skins,
        /// 并把生成的 skin 索引写回该节点的 node.skin。
        /// joints 顺序与 FESkeleton::bones() 一致,即 JOINTS_0 中的骨骼索引
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存(取节点索引表)</param>
        void    exportSkins(tinygltf::Model& model,OutputCtx& ctx)
        {
            for (auto& var : ctx._nodes)
            {
                const   FENode* node    =   var.first;
                const   int     index   =   var.second;
                if (node == nullptr || node->mesh() == nullptr
                    || index < 0 || index >= int(model.nodes.size()))
                    continue;
                for (auto& com : node->objects<FESkin>())
                {
                    if (com == nullptr)
                        continue;
                    const   SkeletonPtr data    =   com->data();
                    if (data == nullptr || data->bones().empty())
                        continue;
                    /// 蒙皮必须同时具备 JOINTS_0/WEIGHTS_0 顶点属性,否则 glTF 无法表达
                    if (!hasSkinAttributes(*node->mesh()))
                    {
                        LOG_WAR("glTF:蒙皮导出跳过,网格缺少 JOINTS_0/WEIGHTS_0 顶点属性");
                        continue;
                    }
                    /// 同一份骨骼数据(含蒙皮朝向修正)只输出一个 skin,其余节点直接复用索引
                    auto    skinItr =   ctx._skins.find(data.get());
                    if (skinItr != ctx._skins.end())
                    {
                        model.nodes[index].skin  =   skinItr->second;
                        continue;
                    }

                    tinygltf::Skin  gltfSkin;
                    if (node->name() != nullptr)
                        gltfSkin.name   =   String(node->name()) + "Skin";
                    /// 关节节点必须已作为 glTF 节点导出,否则 joints 索引无效
                    bool    valid   =   true;
                    for (auto& bone : data->bones())
                    {
                        auto    itr =   ctx._nodes.find(bone.node.get());
                        if (bone.node == nullptr || itr == ctx._nodes.end() || itr->second < 0)
                        {
                            valid   =   false;
                            break;
                        }
                        gltfSkin.joints.push_back(itr->second);
                    }
                    if (!valid)
                    {
                        /// 关节不在本次导出范围内(例如只导出网格子树),
                        /// glTF 无法表达该蒙皮,只能跳过
                        LOG_WAR("glTF:蒙皮导出跳过,存在不在导出范围内的关节");
                        continue;
                    }
                    gltfSkin.inverseBindMatrices    =   addSkinInverseBinds(model,data->bones()
                                                                            ,data->worldRotation());
                    model.skins.push_back(std::move(gltfSkin));
                    model.nodes[index].skin =   int(model.skins.size()) - 1;
                    ctx._skins[data.get()]  =   model.nodes[index].skin;
                }
            }
        }
        /// <summary>
        /// 追加蒙皮逆绑定矩阵 accessor(FLOAT MAT4,列主序)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="bones">骨骼绑定数组(顺序与 JOINTS_0 索引一致)</param>
        /// <param name="worldRot">蒙皮朝向修正(左乘到逆绑定矩阵,抵消导入时的坐标系修正)</param>
        /// <returns>accessor 索引</returns>
        int     addSkinInverseBinds(tinygltf::Model& model,const Bones& bones,const mat4r& worldRot)
        {
            floats  data(bones.size() * 16);
            for (size_t i = 0; i < bones.size(); ++i)
            {
                const   mat4r   matrix  =   worldRot * mat4r(bones[i].inverseBind);
                for (int e = 0; e < 16; ++e)
                    data[i * 16 + e]    =   float(matrix[e / 4][e % 4]);
            }
            const   size_t  length  =   data.size() * sizeof(float);
            const   size_t  offset  =   appendBytes(model,reinterpret_cast<const uint8*>(data.data()),length);
            const   int     view    =   addBufferView(model,offset,length,0);

            tinygltf::Accessor  accessor;
            accessor.bufferView     =   view;
            accessor.componentType  =   TINYGLTF_COMPONENT_TYPE_FLOAT;
            accessor.type           =   TINYGLTF_TYPE_MAT4;
            accessor.count          =   bones.size();
            model.accessors.push_back(std::move(accessor));
            return  int(model.accessors.size()) - 1;
        }
        /// <summary>
        /// 收集并导出场景中的节点关键帧动画
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="objects">待保存的对象列表</param>
        void    exportAnimations(tinygltf::Model& model,OutputCtx& ctx,const Objects& objects)
        {
            AnimGroups          groups;
            OutputCtx::NodeSet  visited;
            for (auto& object : objects)
            {
                const   FENode* root    =   object->cast<FENode>();
                if (root != nullptr)
                    collectAnimations(root,groups,&visited);
            }
            for (auto& group : groups)
            {
                for (auto& nodeData : group._nodes)
                {
                    for (int target = 0; target < AT_COUNT; ++target)
                    {
                        auto&   sources =   nodeData._targets[target]._tracks;
                        std::stable_sort(sources.begin(),sources.end(),
                            [](const AnimTrackSource& a,const AnimTrackSource& b)
                        {
                            if (a._offset != b._offset)
                                return  a._offset < b._offset;
                            return  propertyRank(a._property) < propertyRank(b._property);
                        });
                    }
                }
                addAnimation(model,ctx,group);
            }
        }
        /// <summary>
        /// 递归收集节点上的动画组件,按动画名称分组;同名组件视为同一个 glTF clip
        /// </summary>
        /// <param name="node">当前节点</param>
        /// <param name="groups">动画分组列表</param>
        /// <param name="visited">已收集节点集合,避免父子同时在 objects 中时重复导出</param>
        void    collectAnimations(const FENode* node,AnimGroups& groups
                                 ,OutputCtx::NodeSet* visited)
        {
            if (node == nullptr || (visited != nullptr && !visited->insert(node).second))
                return;
            for (auto& component : node->components())
            {
                const   FEAnimation*   animation   =   dynamic_cast<const FEAnimation*>(component.get());
                if (animation == nullptr || animation->clip() == nullptr
                    || animation->clip()->tracks().empty())
                    continue;

                const   String  name    =   animation->name().empty()
                                        ?   String("Animation") : animation->name();
                auto    groupIt =   std::find_if(groups.begin(),groups.end(),[&](const AnimGroup& group)
                {
                    return  group._name == name;
                });
                if (groupIt == groups.end())
                {
                    AnimGroup   group;
                    group._name =   name;
                    groups.push_back(std::move(group));
                    groupIt     =   groups.end() - 1;
                }

                auto    nodeIt  =   std::find_if(groupIt->_nodes.begin(),groupIt->_nodes.end(),
                    [node](const AnimNodeData& existing)
                {
                    return  existing._node == node;
                });
                if (nodeIt == groupIt->_nodes.end())
                {
                    AnimNodeData    data;
                    data._node      =   node;
                    data._base.setPosition(node->localTranslation());
                    data._base.setRotation(quatf(node->localRotation()));
                    data._base.setScale(node->localScaling());
                    data._base.adoptEuler(node->localEuler(),true);
                    groupIt->_nodes.push_back(std::move(data));
                    nodeIt  =   groupIt->_nodes.end() - 1;
                }

                for (auto& track : animation->clip()->tracks())
                {
                    if (!isExportableTrack(track))
                        continue;
                    AnimTarget  target;
                    if (!animTargetOf(track->propertyIndex(),target))
                        continue;
                    AnimTrackSource source;
                    source._track       =   track.get();
                    source._property    =   track->propertyIndex();
                    source._offset      =   animation->offset();
                    source._range       =   track->range();
                    nodeIt->_targets[target]._tracks.push_back(source);
                }
            }
            for (auto& child : node->children())
                collectAnimations(child.get(),groups,visited);
        }
        /// <summary>
        /// 判断轨道是否含可导出的关键帧数据,要求时间严格递增、值数量足够且至少一帧
        /// </summary>
        /// <param name="track">关键帧轨道</param>
        /// <returns>true 表示可以参与动画采样</returns>
        static  bool    isExportableTrack(const KeyFrameTrack& track)
        {
            if (track == nullptr || track->_times == nullptr)
                return  false;
            const   auto&   times   =   track->_times->values();
            if (times.empty() || !hasValueCount(track,times.size()))
                return  false;
            for (size_t i = 1; i < times.size(); ++i)
            {
                if (!(times[i] > times[i - 1]) || !std::isfinite(double(times[i])))
                    return  false;
            }
            return  std::isfinite(double(times.front()));
        }
        /// <summary>
        /// 检查轨道值数组是否存在且元素数不少于关键帧数
        /// </summary>
        /// <param name="track">关键帧轨道</param>
        /// <param name="count">关键帧数量</param>
        /// <returns>true 表示值数量足够</returns>
        static  bool    hasValueCount(const KeyFrameTrack& track,size_t count)
        {
            return  std::visit([count](auto&& values) -> bool
            {
                using   T   =   std::decay_t<decltype(values)>;
                if constexpr (std::is_same_v<T,std::monostate>)
                    return  false;
                else
                    return  values != nullptr && values->values().size() >= count;
            },track->_values);
        }
        /// <summary>
        /// 同一起始时间下的轨道覆盖优先级:整向量先写入,单轴后写入,四元数最后写入
        /// </summary>
        /// <param name="property">引擎属性索引</param>
        /// <returns>排序权重,越小越先参与合成</returns>
        static  int     propertyRank(PropIndex property)
        {
            switch (property)
            {
            case PROP_TRANSFORM_XYZ:
            case PROP_ROTATE_XYZ:
            case PROP_SCALE_XYZ:
                return  0;
            case PROP_TRANSFORM_X:
            case PROP_TRANSFORM_Y:
            case PROP_TRANSFORM_Z:
            case PROP_ROTATE_X:
            case PROP_ROTATE_Y:
            case PROP_ROTATE_Z:
            case PROP_SCALE_X:
            case PROP_SCALE_Y:
            case PROP_SCALE_Z:
                return  1;
            case PROP_QUAT:
                return  2;
            default:
                return  3;
            }
        }
        /// <summary>
        /// 引擎属性索引 → glTF TRS 目标
        /// </summary>
        /// <param name="property">引擎属性索引</param>
        /// <param name="target">输出目标类型</param>
        /// <returns>true 表示属于可导出的 TRS 属性</returns>
        static  bool    animTargetOf(PropIndex property,AnimTarget& target)
        {
            switch (property)
            {
            case PROP_TRANSFORM_X:
            case PROP_TRANSFORM_Y:
            case PROP_TRANSFORM_Z:
            case PROP_TRANSFORM_XYZ:
                target  =   AT_TRANSLATION;
                return  true;
            case PROP_ROTATE_X:
            case PROP_ROTATE_Y:
            case PROP_ROTATE_Z:
            case PROP_ROTATE_XYZ:
            case PROP_QUAT:
                target  =   AT_ROTATION;
                return  true;
            case PROP_SCALE_X:
            case PROP_SCALE_Y:
            case PROP_SCALE_Z:
            case PROP_SCALE_XYZ:
                target  =   AT_SCALE;
                return  true;
            default:
                return  false;
            }
        }
        /// <summary>
        /// 把一组节点的 TRS 轨道输出为一个 glTF animation
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="group">动画分组数据</param>
        void    addAnimation(tinygltf::Model& model,OutputCtx& ctx,const AnimGroup& group)
        {
            tinygltf::Animation animation;
            animation.name  =   group._name;
            real    origin  =   (std::numeric_limits<real>::max)();
            for (auto& nodeData : group._nodes)
            {
                for (int target = 0; target < AT_COUNT; ++target)
                {
                    for (auto& source : nodeData._targets[target]._tracks)
                    {
                        for (real time : source._track->_times->values())
                        {
                            const   real    global  =   time + source._offset;
                            if (std::isfinite(double(global)))
                                origin  =   (std::min)(origin,global);
                        }
                    }
                }
            }
            if (origin == (std::numeric_limits<real>::max)())
                return;
            /// 同一动画内各通道的时间轴通常逐位相同:按时间序列内容缓存 input accessor,
            /// 避免每个通道各写一份时间数据(156 个通道会多出 155 份冗余 accessor)
            std::map<reals,int> timeAccessors;
            for (auto& nodeData : group._nodes)
            {
                auto    nodeIt  =   ctx._nodes.find(nodeData._node);
                if (nodeIt == ctx._nodes.end() || nodeIt->second < 0)
                    continue;
                for (int target = 0; target < AT_COUNT; ++target)
                {
                    const   auto&   tracks  =   nodeData._targets[target];
                    if (tracks._tracks.empty())
                        continue;
                    AnimChannelData data;
                    buildChannel(nodeData,static_cast<AnimTarget>(target),tracks,origin,data);
                    if (data._times.empty() || data._values.size() != data._times.size())
                        continue;

                    tinygltf::AnimationSampler sampler;
                    auto    timeIt  =   timeAccessors.find(data._times);
                    if (timeIt == timeAccessors.end())
                    {
                        const   int accessor    =   addAnimationTimes(model,data._times);
                        timeIt  =   timeAccessors.emplace(data._times,accessor).first;
                    }
                    sampler.input           =   timeIt->second;
                    sampler.output          =   addAnimationValues(model,data._values
                                                                  ,static_cast<AnimTarget>(target));
                    sampler.interpolation   =   data._interpolation;

                    tinygltf::AnimationChannel  channel;
                    channel.sampler     =   int(animation.samplers.size());
                    channel.target_node =   nodeIt->second;
                    channel.target_path =   targetPath(static_cast<AnimTarget>(target));
                    animation.samplers.push_back(std::move(sampler));
                    animation.channels.push_back(std::move(channel));
                }
            }
            if (!animation.channels.empty())
                model.animations.push_back(std::move(animation));
        }
        /// <summary>
        /// 获取 glTF 通道目标路径字符串
        /// </summary>
        /// <param name="target">TRS 目标类型</param>
        /// <returns>glTF 标准路径名</returns>
        static  const char* targetPath(AnimTarget target)
        {
            switch (target)
            {
            case AT_TRANSLATION :   return  "translation";
            case AT_ROTATION    :   return  "rotation";
            case AT_SCALE       :   return  "scale";
            default             :   return  "";
            }
        }
        /// <summary>
        /// 合并同一目标的源轨道并生成统一时间轴与输出值
        /// </summary>
        /// <param name="nodeData">节点基准变换与轨道数据</param>
        /// <param name="target">TRS 目标类型</param>
        /// <param name="tracks">同目标源轨道列表</param>
        /// <param name="origin">整个 glTF 片段的最早关键帧时间</param>
        /// <param name="data">输出的 glTF 通道数据</param>
        void    buildChannel(   const AnimNodeData& nodeData,AnimTarget target
                             ,  AnimTargetTracks tracks,real origin,AnimChannelData& data)
        {
            reals   times;
            bool    allLinear   =   true;
            bool    allConstant =   true;
            bool    anyConstant =   false;
            bool    allQuat     =   target == AT_ROTATION;
            for (auto& source : tracks._tracks)
            {
                const   auto&   srcTimes   =   source._track->_times->values();
                for (real time : srcTimes)
                {
                    const   real    globalTime  =   time + source._offset;
                    if (std::isfinite(double(globalTime)))
                        times.push_back(globalTime);
                }
                allLinear   &=  source._track->_type == FEKeyFrameTrack::IT_Linear;
                allConstant &=  source._track->_type == FEKeyFrameTrack::IT_Constant;
                anyConstant |=  source._track->_type == FEKeyFrameTrack::IT_Constant;
                allQuat     &=  source._property == PROP_QUAT;
            }
            if (target == AT_ROTATION && !allConstant)
                seedRotationTimes(nodeData,tracks,times);
            sortUniqueTimes(times);
            if (times.empty())
                return;

            /// 整个 glTF 片段使用同一时间原点,保留各节点、各轨道的相对偏移
            for (real& time : times)
                time    -=  origin;
            for (auto& source : tracks._tracks)
                source._offset  -=  origin;
            if (times.front() > 0.0)
                times.insert(times.begin(),0.0);
            sortUniqueTimes(times);

            const   bool    exactConstantKeys  =   !allConstant && anyConstant;
            seedSourceEvents(tracks,times,exactConstantKeys);
            if (allConstant)
                data._interpolation =   "STEP";
            else
            {
                const   bool    canPreserveKeys =   allLinear && allQuat && tracks._tracks.size() == 1;
                if (!canPreserveKeys)
                    refineTimes(nodeData,target,tracks,times);
                data._interpolation =   "LINEAR";
            }
            data._times         =   std::move(times);
            data._values.reserve(data._times.size());
            for (size_t i = 0; i < data._times.size(); ++i)
            {
                const   real    time    =   data._times[i];
                FETransform transform   =   nodeData._base;
                sampleTransform(tracks,time,transform,allConstant || exactConstantKeys);
                data._values.push_back(transformValue(transform,target));
            }
            normalizeRotations(data._values,target);
        }
        /// <summary>
        /// 为延迟启动的轨道增加启动前保持点;混合插值时再为常量关键帧
        /// 增加“跳变前”采样点,避免 LINEAR 在区间内提前滑动
        /// </summary>
        /// <param name="tracks">已换算为片段相对时间的源轨道</param>
        /// <param name="times">输入输出:采样时间轴</param>
        /// <param name="constantJumps">是否保留常量轨道的离散跳变</param>
        static  void    seedSourceEvents(const AnimTargetTracks& tracks,reals& times,bool constantJumps)
        {
            const   real    epsilon =   1e-4;
            for (auto& source : tracks._tracks)
            {
                const   auto&   srcTimes   =   source._track->_times->values();
                const   real    start       =   srcTimes.front() + source._offset;
                if (start > epsilon)
                    times.push_back(start - epsilon);
                if (!constantJumps || source._track->_type != FEKeyFrameTrack::IT_Constant)
                    continue;
                for (size_t i = 1; i < srcTimes.size(); ++i)
                {
                    const   real    event   =   srcTimes[i] + source._offset;
                    const   real    previous=   srcTimes[i - 1] + source._offset;
                    if (event <= 0.0)
                        continue;
                    times.push_back((std::max)(previous,event - epsilon));
                    times.push_back(event);
                }
            }
            sortUniqueTimes(times);
        }
        /// <summary>
        /// 排序并去重时间轴,小于 1e-7 秒的相邻时间视为同一帧
        /// </summary>
        /// <param name="times">输入输出:关键帧时间数组</param>
        static  void    sortUniqueTimes(reals& times)
        {
            std::sort(times.begin(),times.end());
            times.erase(std::unique(times.begin(),times.end(),[](real a,real b)
            {
                return  float(a) == float(b);
            }),times.end());
        }
        /// <summary>
        /// 欧拉轨道可能在两个端点之间旋转多圈,而端点四元数相同;
        /// 按相邻原始欧拉关键帧的最大角度差预先插入均匀采样,防止自适应检测漏判整圈运动
        /// </summary>
        /// <param name="nodeData">节点基准变换</param>
        /// <param name="tracks">旋转源轨道列表</param>
        /// <param name="times">输入输出:待补充的时间轴</param>
        static  void    seedRotationTimes(const AnimNodeData& nodeData
                                         ,const AnimTargetTracks& tracks,reals& times)
        {
            constexpr real  maxAngleStep    =   30.0;
            for (auto& source : tracks._tracks)
            {
                if (source._property == PROP_QUAT || source._track->_times == nullptr)
                    continue;
                const   auto&   srcTimes   =   source._track->_times->values();
                for (size_t i = 1; i < srcTimes.size(); ++i)
                {
                    KFValue startValue;
                    KFValue endValue;
                    if (!trackValueAt(source,i - 1,startValue) || !trackValueAt(source,i,endValue))
                        continue;
                    const   real3  a   =   eulerValue(source._property,startValue,nodeData._base.euler());
                    const   real3  b   =   eulerValue(source._property,endValue,a);
                    const   real   delta=   (std::max)({std::fabs(b.x - a.x),
                                                        std::fabs(b.y - a.y),
                                                        std::fabs(b.z - a.z)});
                    const   size_t segments   =   std::min<size_t>(4096,
                                                    size_t(std::ceil(double(delta / maxAngleStep))));
                    if (segments <= 1)
                        continue;
                    const   real    start   =   srcTimes[i - 1] + source._offset;
                    const   real    end     =   srcTimes[i] + source._offset;
                    for (size_t s = 1; s < segments; ++s)
                        times.push_back(start + (end - start) * real(s) / real(segments));
                }
            }
        }
        /// <summary>
        /// 读取轨道指定索引的关键帧值,兼容 variant 中各向量类型
        /// </summary>
        /// <param name="source">源轨道</param>
        /// <param name="index">关键帧索引</param>
        /// <param name="value">输出关键帧值</param>
        /// <returns>true 表示读取成功</returns>
        static  bool    trackValueAt(const AnimTrackSource& source,size_t index,KFValue& value)
        {
            return  std::visit([index,&value](auto&& values) -> bool
            {
                using   T   =   std::decay_t<decltype(values)>;
                if constexpr (std::is_same_v<T,std::monostate>)
                    return  false;
                else
                {
                    if (values == nullptr || index >= values->values().size())
                        return  false;
                    value   =   KFValue(values->values()[index]);
                    return  true;
                }
            },source._track->_values);
        }
        /// <summary>
        /// 把欧拉轨道关键帧值转换为角度向量;单轴轨道只替换对应分量
        /// </summary>
        /// <param name="property">旋转属性索引</param>
        /// <param name="value">关键帧值</param>
        /// <param name="baseEuler">缺少整组值时使用的基准欧拉角</param>
        /// <returns>角度制欧拉向量</returns>
        static  real3   eulerValue(PropIndex property,const KFValue& value,const float3& baseEuler)
        {
            real3   result  =   real3(baseEuler);
            if (property == PROP_ROTATE_XYZ)
            {
                if (const auto* v = std::get_if<real3>(&value))
                    return  *v;
                if (const auto* f = std::get_if<float3>(&value))
                    return  real3(*f);
            }
            else if (property >= PROP_ROTATE_X && property <= PROP_ROTATE_Z)
            {
                if (const auto* r = std::get_if<real>(&value))
                    result[property - PROP_ROTATE_X]    =   *r;
                else if (const auto* f = std::get_if<float>(&value))
                    result[property - PROP_ROTATE_X]    =   *f;
            }
            return  result;
        }
        /// <summary>
        /// 在相邻关键帧之间自适应补样,直到导出折线与引擎采样曲线的误差满足阈值
        /// </summary>
        /// <param name="nodeData">节点基准变换与轨道数据</param>
        /// <param name="target">TRS 目标类型</param>
        /// <param name="tracks">同目标源轨道列表</param>
        /// <param name="times">输入输出:待细化的时间轴</param>
        void    refineTimes(const AnimNodeData& nodeData,AnimTarget target
                           ,const AnimTargetTracks& tracks,reals& times)
        {
            /// 限制最大采样密度,避免异常曲线导致导出数据无限增长
            const   size_t  maxSamples  =   65535;
            const   real    tolerance   =   target == AT_ROTATION ? 0.002 : 0.0005;
            size_t  index   =   0;
            while (index + 1 < times.size() && times.size() < maxSamples)
            {
                const   real    start   =   times[index];
                const   real    end     =   times[index + 1];
                const   real    middle  =   (start + end) * 0.5;
                FETransform tfStart =   nodeData._base;
                FETransform tfQuarter= nodeData._base;
                FETransform tfMiddle=   nodeData._base;
                FETransform tfThreeQuarter=nodeData._base;
                FETransform tfEnd   =   nodeData._base;
                sampleTransform(tracks,start,tfStart);
                sampleTransform(tracks,start + (end - start) * 0.25,tfQuarter);
                sampleTransform(tracks,middle,tfMiddle);
                sampleTransform(tracks,start + (end - start) * 0.75,tfThreeQuarter);
                sampleTransform(tracks,end,tfEnd);

                real    error   =   channelError(target,tfStart,tfQuarter,tfEnd,0.25);
                error           =   (std::max)(error,channelError(target,tfStart,tfMiddle,tfEnd,0.5));
                error           =   (std::max)(error,channelError(target,tfStart,tfThreeQuarter,tfEnd,0.75));
                if (error > tolerance && end - start > 1e-5 && times.size() + 1 < maxSamples)
                {
                    times.insert(times.begin() + index + 1,middle);
                    continue;
                }
                ++  index;
            }
        }
        /// <summary>
        /// 计算中点真实采样与两端线性插值之间的最大通道误差
        /// </summary>
        /// <param name="target">TRS 目标类型</param>
        /// <param name="start">起点变换</param>
        /// <param name="middle">插值位置的真实采样变换</param>
        /// <param name="end">终点变换</param>
        /// <param name="amount">当前位置在区间内的归一化参数</param>
        /// <returns>平移/缩放为最大分量误差,旋转为四元数夹角相关误差</returns>
        static  real    channelError(AnimTarget target,const FETransform& start
                                    ,const FETransform& middle,const FETransform& end,real amount)
        {
            if (target == AT_ROTATION)
            {
                quatr   a   =   quatr(start.rotation());
                quatr   b   =   quatr(middle.rotation());
                quatr   c   =   quatr(end.rotation());
                const   double  dot =   std::fabs(double(glm::dot(b,glm::slerp(a,c,double(amount)))));
                return  real(1.0 - std::min(1.0,dot));
            }
            const   float3  a   =   channelVector(start,target);
            const   float3  b   =   channelVector(middle,target);
            const   float3  c   =   channelVector(end,target);
            const   float3  linear  =   glm::mix(a,c,float(amount));
            return  (std::max)({std::fabs(real(b.x - linear.x)),
                                std::fabs(real(b.y - linear.y)),
                                std::fabs(real(b.z - linear.z))});
        }
        /// <summary>
        /// 读取变换中指定目标的三维分量
        /// </summary>
        /// <param name="transform">节点变换</param>
        /// <param name="target">TRS 目标类型</param>
        /// <returns>平移或缩放向量;旋转返回零向量</returns>
        static  float3  channelVector(const FETransform& transform,AnimTarget target)
        {
            if (target == AT_TRANSLATION)
                return  float3(transform.position());
            if (target == AT_SCALE)
                return  transform.scale();
            return  float3(0.0f);
        }
        /// <summary>
        /// 在指定全局剪辑时间采样同目标轨道并按顺序写入变换
        /// </summary>
        /// <param name="tracks">同目标源轨道列表</param>
        /// <param name="time">相对于 glTF 剪辑起点的时间(秒)</param>
        /// <param name="transform">输入输出:采样变换</param>
        /// <param name="stepAtKeys">true 表示 STEP 通道在关键帧位置直接取当前帧值</param>
        void    sampleTransform(const AnimTargetTracks& tracks,real time,FETransform& transform
                               ,bool stepAtKeys = false)
        {
            for (auto& source : tracks._tracks)
            {
                real    localTime   =   time - source._offset;
                if (localTime < source._range.x)
                    continue;
                /// 引擎在片段越界后不回退节点姿态;合并导出时保持该片段末帧贡献
                localTime   =   (std::min)(localTime,source._range.y);
                if (stepAtKeys && source._track->_type == FEKeyFrameTrack::IT_Constant)
                {
                    KFValue value;
                    if (constantValueAt(source,localTime,value))
                    {
                        applySampledProperty(transform,source._property,value);
                        continue;
                    }
                }
                FETrackResult   result;
                result._track   =   const_cast<FEKeyFrameTrack*>(source._track);
                result._prop    =   source._property;
                /// 现有 updateImpl 只写 _value,不写 _valid;以返回值判断采样是否成功
                if (!result._track->update(localTime,result))
                    continue;
                applySampledProperty(transform,source._property,result._value);
            }
        }
        /// <summary>
        /// 获取常量轨道在 glTF 关键帧位置应输出的阶跃值:
        /// 精确命中第 i 帧时取第 i 帧,位于区间内时取左侧帧
        /// </summary>
        /// <param name="source">常量源轨道</param>
        /// <param name="time">局部采样时间</param>
        /// <param name="value">输出关键帧值</param>
        /// <returns>true 表示找到可用帧值</returns>
        static  bool    constantValueAt(const AnimTrackSource& source,real time,KFValue& value)
        {
            const   auto&   times   =   source._track->_times->values();
            size_t  index   =   0;
            for (size_t i = 0; i < times.size(); ++i)
            {
                if (times[i] <= time + 1e-6)
                    index   =   i;
                if (times[i] > time + 1e-6)
                    break;
            }
            return  trackValueAt(source,index,value);
        }
        /// <summary>
        /// 将一条轨道的采样值写入临时变换,支持整向量与单轴属性
        /// </summary>
        /// <param name="transform">待修改变换</param>
        /// <param name="property">引擎属性索引</param>
        /// <param name="value">采样值</param>
        static  void    applySampledProperty(FETransform& transform,PropIndex property,const KFValue& value)
        {
            switch (property)
            {
            case PROP_TRANSFORM_X:
            case PROP_TRANSFORM_Y:
            case PROP_TRANSFORM_Z:
                if (const auto* v = std::get_if<real>(&value))
                {
                    real3   pos =   transform.position();
                    pos[property - PROP_TRANSFORM_X]    =   *v;
                    transform.setPosition(pos);
                }
                break;
            case PROP_TRANSFORM_XYZ:
                if (const auto* v = std::get_if<real3>(&value))
                    transform.setPosition(*v);
                else if (const auto* f = std::get_if<float3>(&value))
                    transform.setPosition(real3(*f));
                break;
            case PROP_SCALE_X:
            case PROP_SCALE_Y:
            case PROP_SCALE_Z:
                {
                    float3  scale   =   transform.scale();
                    if (assignScalar(scale[property - PROP_SCALE_X],value))
                        transform.setScale(scale);
                }
                break;
            case PROP_SCALE_XYZ:
                if (const auto* v = std::get_if<real3>(&value))
                    transform.setScale(float3(*v));
                else if (const auto* f = std::get_if<float3>(&value))
                    transform.setScale(*f);
                break;
            case PROP_ROTATE_X:
            case PROP_ROTATE_Y:
            case PROP_ROTATE_Z:
                {
                    float3  euler   =   transform.euler();
                    if (assignScalar(euler[property - PROP_ROTATE_X],value))
                        transform.setEuler(euler);
                }
                break;
            case PROP_ROTATE_XYZ:
                if (const auto* v = std::get_if<real3>(&value))
                    transform.setEuler(float3(*v));
                else if (const auto* f = std::get_if<float3>(&value))
                    transform.setEuler(*f);
                break;
            case PROP_QUAT:
                if (const auto* q = std::get_if<quatr>(&value))
                    transform.setRotation(quatf(*q));
                else if (const auto* f = std::get_if<quatf>(&value))
                    transform.setRotation(*f);
                break;
            default:
                break;
            }
        }
        /// <summary>
        /// 将 real/float 标量关键帧值写入 float 分量
        /// </summary>
        /// <param name="destination">目标分量</param>
        /// <param name="value">关键帧值</param>
        /// <returns>true 表示类型匹配并写入成功</returns>
        static  bool    assignScalar(float& destination,const KFValue& value)
        {
            if (const auto* r = std::get_if<real>(&value))
            {
                destination =   float(*r);
                return  true;
            }
            if (const auto* f = std::get_if<float>(&value))
            {
                destination =   *f;
                return  true;
            }
            return  false;
        }
        /// <summary>
        /// 将采样变换转换为 glTF 输出向量;旋转顺序为 x,y,z,w
        /// </summary>
        /// <param name="transform">采样变换</param>
        /// <param name="target">TRS 目标类型</param>
        /// <returns>统一的四分量容器,平移和缩放只使用前三分量</returns>
        static  real4   transformValue(const FETransform& transform,AnimTarget target)
        {
            if (target == AT_ROTATION)
            {
                const   quatr   q   =   quatr(transform.rotation());
                return  real4(q.x,q.y,q.z,q.w);
            }
            const   float3  v   =   channelVector(transform,target);
            return  real4(v.x,v.y,v.z,0.0);
        }
        /// <summary>
        /// 统一相邻四元数符号,避免等价 q/-q 触发查看器绕远路插值;并归一化旋转
        /// </summary>
        /// <param name="values">关键帧输出值</param>
        /// <param name="target">TRS 目标类型,仅旋转通道处理</param>
        static  void    normalizeRotations(real4s& values,AnimTarget target)
        {
            if (target != AT_ROTATION)
                return;
            for (size_t i = 0; i < values.size(); ++i)
            {
                real4&  q   =   values[i];
                const   real    length  =   std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
                if (length > 1e-12)
                    q   /=  length;
                else
                    q   =   real4(0.0,0.0,0.0,1.0);
                if (i > 0 && glm::dot(q,values[i - 1]) < 0.0)
                    q   =   -q;
            }
        }
        /// <summary>
        /// 追加动画时间 accessor(FLOAT SCALAR,带 min/max)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="times">严格递增、非负的秒数数组</param>
        /// <returns>accessor 索引</returns>
        int     addAnimationTimes(tinygltf::Model& model,const reals& times)
        {
            floats  data(times.size());
            for (size_t i = 0; i < times.size(); ++i)
                data[i] =   float(times[i]);
            const   size_t  length  =   data.size() * sizeof(float);
            const   size_t  offset  =   appendBytes(model,reinterpret_cast<const uint8*>(data.data()),length);
            const   int     view    =   addBufferView(model,offset,length,0);

            tinygltf::Accessor  accessor;
            accessor.bufferView     =   view;
            accessor.componentType  =   TINYGLTF_COMPONENT_TYPE_FLOAT;
            accessor.type           =   TINYGLTF_TYPE_SCALAR;
            accessor.count          =   times.size();
            accessor.minValues      =   {double(data.front())};
            accessor.maxValues      =   {double(data.back())};
            model.accessors.push_back(std::move(accessor));
            return  int(model.accessors.size()) - 1;
        }
        /// <summary>
        /// 追加动画输出 accessor(FLOAT VEC3/VEC4)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="values">关键帧输出值</param>
        /// <param name="target">TRS 目标类型</param>
        /// <returns>accessor 索引</returns>
        int     addAnimationValues(tinygltf::Model& model,const real4s& values,AnimTarget target)
        {
            const   size_t  components  =   target == AT_ROTATION ? 4 : 3;
            floats  data(values.size() * components);
            for (size_t i = 0; i < values.size(); ++i)
            {
                for (size_t c = 0; c < components; ++c)
                    data[i * components + c]    =   float(values[i][int(c)]);
            }
            const   size_t  length  =   data.size() * sizeof(float);
            const   size_t  offset  =   appendBytes(model,reinterpret_cast<const uint8*>(data.data()),length);
            const   int     view    =   addBufferView(model,offset,length,0);

            tinygltf::Accessor  accessor;
            accessor.bufferView     =   view;
            accessor.componentType  =   TINYGLTF_COMPONENT_TYPE_FLOAT;
            accessor.type           =   target == AT_ROTATION
                                    ?   TINYGLTF_TYPE_VEC4 : TINYGLTF_TYPE_VEC3;
            accessor.count          =   values.size();
            model.accessors.push_back(std::move(accessor));
            return  int(model.accessors.size()) - 1;
        }
        /// <summary>
        /// 追加网格(同一网格+同一材质只输出一次)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="mesh">待输出的网格</param>
        /// <param name="material">网格使用的材质(可为 nullptr)</param>
        /// <returns>glTF 网格索引,失败返回 -1</returns>
        int     addMesh(tinygltf::Model& model,OutputCtx& ctx,const FEMesh* mesh,const FEMaterial* material)
        {
            if (mesh == nullptr)
                return  -1;

            const   auto    key =   std::make_pair(mesh,material);
            auto            itr =   ctx._meshs.find(key);
            if (itr != ctx._meshs.end())
                return  itr->second;

            const   int     meshIndex   =   int(model.meshes.size());
            const   int     matIndex    =   addMaterial(model,ctx,material);
            ctx._meshs[key] =   meshIndex;

            tinygltf::Mesh  gltfMesh;
            gltfMesh.name   =   "mesh_" + std::to_string(meshIndex);

            const   auto&   primitives  =   mesh->primitives();
            if (primitives.empty())
            {
                /// 无图元(DRAW_ARRAY)时按三角形输出顶点属性
                tinygltf::Primitive pri;
                pri.mode        =   TINYGLTF_MODE_TRIANGLES;
                pri.material    =   matIndex;
                addAttributes(model,ctx,mesh->buffers(),pri);
                gltfMesh.primitives.push_back(std::move(pri));
            }
            else
            {
                for (auto& var : primitives)
                {
                    tinygltf::Primitive pri;
                    pri.mode        =   modeOf(var->primitive());
                    pri.material    =   matIndex;
                    addAttributes(model,ctx,mesh->buffers(),pri);
                    pri.indices     =   addIndices(model,ctx,var.get());
                    gltfMesh.primitives.push_back(std::move(pri));
                }
            }
            model.meshes.push_back(std::move(gltfMesh));
            return  meshIndex;
        }
        /// <summary>
        /// 输出顶点属性(一个属性一个 accessor),同一属性缓冲区只建一次 accessor
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="buffers">网格的属性缓冲区集合</param>
        /// <param name="pri">正在构建的 glTF 图元</param>
        void    addAttributes(   tinygltf::Model& model,OutputCtx& ctx
                             ,   const FEMesh::AttrBuffers& buffers,tinygltf::Primitive& pri)
        {
            for (auto& var : buffers)
            {
                const   char*   semantic    =   semanticOf(var.attr().slot());
                if (semantic == nullptr)
                    continue;
                /// 同一网格配多个材质时 buffers 会被重复传入,accessor 只建一次
                auto    itr =   ctx._attributes.find(&var);
                if (itr == ctx._attributes.end())
                {
                    const   bool    isPosition  =   strcmp(semantic,"POSITION") == 0;
                    const   int     accessor    =   addAttributeAccessor(model,ctx,var,isPosition);
                    itr =   ctx._attributes.emplace(&var,accessor).first;
                }
                if (itr->second >= 0)
                    pri.attributes[semantic]    =   itr->second;
            }
        }
        /// <summary>
        /// 输出一个顶点属性 accessor
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="attr">顶点属性缓冲区</param>
        /// <param name="isPosition">是否为 POSITION(需计算 min/max)</param>
        /// <returns>accessor 索引,失败返回 -1</returns>
        int     addAttributeAccessor(   tinygltf::Model& model,OutputCtx& ctx
                                    ,   const FEAttribyteBuffer& attr,bool isPosition)
        {
            const   Buffer  buffer  =   attr.buffer();
            if (buffer == nullptr || buffer->data() == nullptr)
                return  -1;

            FormatMapping   map;
            if (!mapFormat(attr.attr().format(),map))
                return  -1;

            const   int     count   =   int(attr.count());
            if (count <= 0)
                return  -1;

            /// 同一 FEBuffer 只登记一个顶点 bufferView,多个 accessor 共享
            int     view    =   -1;
            auto    viewItr =   ctx._views.find(buffer.get());
            if (viewItr != ctx._views.end())
                view    =   viewItr->second;
            else
            {
                const   size_t  offset  =   bufferOffset(model,ctx,buffer.get());
                const   size_t  length  =   size_t(buffer->length());
                /// 元素步长即属性格式大小;小于 4 字节的紧密排布不写 byteStride
                /// (glTF 规定 byteStride 最小 4 且为 4 的倍数,缺省即紧密排布)
                const   size_t  stride  =   size_t(attr.attr().stride());
                const   size_t  step    =   (stride >= 4 && stride % 4 == 0) ? stride : 0;
                view    =   addBufferView(model,offset,length,TINYGLTF_TARGET_ARRAY_BUFFER,step);
                ctx._views[buffer.get()]    =   view;
            }

            tinygltf::Accessor accessor;
            accessor.bufferView     =   view;
            accessor.byteOffset     =   0;
            accessor.componentType  =   map._componentType;
            accessor.type           =   map._type;
            accessor.normalized     =   map._normalized;
            accessor.count          =   size_t(count);
            /// POSITION 必须带 min/max,按 accessor 的分量类型与归一化语义计算
            if (isPosition)
                computeMinMax(accessor,attr.data(),count,size_t(attr.attr().stride()),map);

            model.accessors.push_back(accessor);
            return  int(model.accessors.size()) - 1;
        }
        /// <summary>
        /// 输出索引 accessor(8/16/32 位)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="pri">引擎图元(取索引数据)</param>
        /// <returns>accessor 索引,DRAW_ARRAY 无索引时返回 -1</returns>
        int     addIndices(tinygltf::Model& model,OutputCtx& ctx,const FEPrimitive* pri)
        {
            if (pri == nullptr)
                return  -1;
            /// 同一图元被多个网格复用时索引数据只写一次
            auto    cached  =   ctx._indices.find(pri);
            if (cached != ctx._indices.end())
                return  cached->second;

            const   void*   data        =   nullptr;
            size_t          length      =   0;
            size_t          count       =   0;
            int             component   =   TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT;

            if (auto p = dynamic_cast<const FEDrawElementUint8*>(pri))
            {
                data        =   p->index().data();
                count       =   p->index().size();
                length      =   count * sizeof(uint8);
                component   =   TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE;
            }
            else if (auto p16 = dynamic_cast<const FEDrawElementUint16*>(pri))
            {
                data        =   p16->index().data();
                count       =   p16->index().size();
                length      =   count * sizeof(uint16);
                component   =   TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT;
            }
            else if (auto p32 = dynamic_cast<const FEDrawElementUint32*>(pri))
            {
                data        =   p32->index().data();
                count       =   p32->index().size();
                length      =   count * sizeof(uint32);
                component   =   TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT;
            }
            else
            {
                /// DRAW_ARRAY 没有索引
                return  -1;
            }
            if (data == nullptr || count == 0)
                return  -1;

            const   size_t  offset  =   appendBytes(model,(const uint8*)data,length);
            const   int     view    =   addBufferView(model,offset,length,TINYGLTF_TARGET_ELEMENT_ARRAY_BUFFER);

            tinygltf::Accessor accessor;
            accessor.bufferView     =   view;
            accessor.byteOffset     =   0;
            accessor.componentType  =   component;
            accessor.type           =   TINYGLTF_TYPE_SCALAR;
            accessor.count          =   count;
            model.accessors.push_back(accessor);
            const   int     index   =   int(model.accessors.size()) - 1;
            ctx._indices[pri]   =   index;
            return  index;
        }
        /// <summary>
        /// 输出 PBR 材质的六个贴图槽(仅输出材质显式设置过的槽位)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="pbr">引擎 PBR 材质</param>
        /// <param name="gltfMat">正在构建的 glTF 材质</param>
        void    addMaterialTextures(   tinygltf::Model& model,OutputCtx& ctx
                                   ,   const FEMaterialPBR& pbr,tinygltf::Material& gltfMat)
        {
            const   auto&   ext     =   pbr.texParams()._value;
            const   uint    flags   =   ext._flags;
            if ((flags & FEMaterialPBR::PBR_TEX_BASECOLOR) != 0u)
            {
                const   int     tex =   addTexture(model,ctx,pbr.baseColorMap());
                if (tex >= 0)
                {
                    auto&   info    =   gltfMat.pbrMetallicRoughness.baseColorTexture;
                    info.index      =   tex;
                    addUvTransform(ctx,info.extensions,ext,FEMaterialPBR::SLOT_BASECOLOR);
                }
            }
            if ((flags & FEMaterialPBR::PBR_TEX_METALLICROUGH) != 0u)
            {
                const   int     tex =   addTexture(model,ctx,pbr.metallicRoughnessMap());
                if (tex >= 0)
                {
                    auto&   info    =   gltfMat.pbrMetallicRoughness.metallicRoughnessTexture;
                    info.index      =   tex;
                    addUvTransform(ctx,info.extensions,ext,FEMaterialPBR::SLOT_METALLICROUGH);
                }
            }
            if ((flags & FEMaterialPBR::PBR_TEX_NORMAL) != 0u)
            {
                const   int     tex =   addTexture(model,ctx,pbr.normalMap());
                if (tex >= 0)
                {
                    gltfMat.normalTexture.index =   tex;
                    gltfMat.normalTexture.scale =   double(ext._normalScale);
                    addUvTransform(ctx,gltfMat.normalTexture.extensions,ext
                                  ,FEMaterialPBR::SLOT_NORMAL);
                }
            }
            if ((flags & FEMaterialPBR::PBR_TEX_OCCLUSION) != 0u)
            {
                const   int     tex =   addTexture(model,ctx,pbr.occlusionMap());
                if (tex >= 0)
                {
                    gltfMat.occlusionTexture.index    =   tex;
                    gltfMat.occlusionTexture.strength =   double(ext._occlusionStrength);
                    /// AO 使用 TEXCOORD_1 时按读取端约定写出 texCoord
                    gltfMat.occlusionTexture.texCoord =   ext._aoTexCoord > 0.5f ? 1 : 0;
                    addUvTransform(ctx,gltfMat.occlusionTexture.extensions,ext
                                  ,FEMaterialPBR::SLOT_OCCLUSION);
                }
            }
            if ((flags & FEMaterialPBR::PBR_TEX_EMISSIVE) != 0u)
            {
                const   int     tex =   addTexture(model,ctx,pbr.emissiveMap());
                if (tex >= 0)
                {
                    gltfMat.emissiveTexture.index   =   tex;
                    addUvTransform(ctx,gltfMat.emissiveTexture.extensions,ext
                                  ,FEMaterialPBR::SLOT_EMISSIVE);
                }
            }
        }
        /// <summary>
        /// 输出纹理(sampler + image),同一纹理只登记一次
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="tex">引擎纹理(可为 nullptr)</param>
        /// <returns>glTF 纹理索引,无法导出时返回 -1</returns>
        int     addTexture(tinygltf::Model& model,OutputCtx& ctx,const TexPtr& tex)
        {
            if (tex == nullptr)
                return  -1;

            auto    itr =   ctx._textures.find(tex.get());
            if (itr != ctx._textures.end())
                return  itr->second;
            /// 先登记失败结果,避免同一张不可用纹理反复尝试
            ctx._textures[tex.get()]    =   -1;
            /// glTF 纹理只能是单层 2D 图像,cubemap 与 2D 数组无法表达
            if (tex->isCube() || tex->layers() > 1)
            {
                LOG_WAR("glTF:纹理导出跳过,cubemap/纹理数组无法用 glTF 纹理表达");
                return  -1;
            }

            const   int     image   =   addImage(model,ctx,*tex);
            if (image < 0)
                return  -1;

            tinygltf::Texture   gltfTexture;
            gltfTexture.name    =   "texture_" + std::to_string(model.textures.size());
            gltfTexture.source  =   image;
            gltfTexture.sampler =   addSampler(model,ctx,*tex);
            model.textures.push_back(std::move(gltfTexture));

            const   int     index   =   int(model.textures.size()) - 1;
            ctx._textures[tex.get()]    =   index;
            return  index;
        }
        /// <summary>
        /// 把纹理来源内嵌为 glTF 图像:FEFileBuffer 直接使用原始压缩字节(PNG/JPEG),
        /// FEImage 现场编码为 PNG;同一来源对象只内嵌一份
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="tex">引擎纹理(取来源对象)</param>
        /// <returns>glTF 图像索引,无可用来源时返回 -1</returns>
        int     addImage(tinygltf::Model& model,OutputCtx& ctx,const FETexture& tex)
        {
            const   Object  source  =   tex.source();
            if (source == nullptr)
            {
                LOG_WAR("glTF:图像导出跳过,纹理没有可序列化的来源");
                return  -1;
            }

            auto    itr =   ctx._images.find(source.get());
            if (itr != ctx._images.end())
                return  itr->second;
            ctx._images[source.get()]   =   -1;

            uint8s  bytes;
            String  mime;
            if (const auto* file = source->cast<FEFileBuffer>())
                encodeFileBuffer(*file,bytes,mime);
            else if (const auto* image = source->cast<FEImage>())
            {
                if (encodePngImage(*image,bytes))
                    mime    =   "image/png";
            }
            if (bytes.empty() || mime.empty())
            {
                LOG_WAR("glTF:图像导出跳过,来源不是可内嵌的 PNG/JPEG 数据");
                return  -1;
            }

            const   size_t  offset  =   appendBytes(model,bytes.data(),bytes.size());
            const   int     view    =   addBufferView(model,offset,bytes.size(),0);

            tinygltf::Image gltfImage;
            gltfImage.name          =   "image_" + std::to_string(model.images.size());
            gltfImage.bufferView    =   view;
            gltfImage.mimeType      =   mime;
            model.images.push_back(std::move(gltfImage));

            const   int     index   =   int(model.images.size()) - 1;
            ctx._images[source.get()]   =   index;
            return  index;
        }
        /// <summary>
        /// 输出采样器(采样参数相同的纹理共用一个 glTF sampler)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="tex">引擎纹理(取采样参数)</param>
        /// <returns>glTF 采样器索引</returns>
        int     addSampler(tinygltf::Model& model,OutputCtx& ctx,const FETexture& tex)
        {
            const   auto&   info    =   tex.cInfo();
            OutputCtx::SamplerKey   key;
            key._mag    =   filterOf(info._magFilter);
            key._min    =   minFilterOf(info._minFilter,info._mips);
            key._wrapS  =   wrapOf(info._addressMode);
            key._wrapT  =   key._wrapS;

            auto    itr =   ctx._samplers.find(key);
            if (itr != ctx._samplers.end())
                return  itr->second;

            tinygltf::Sampler   sampler;
            sampler.name        =   "sampler_" + std::to_string(model.samplers.size());
            sampler.magFilter   =   key._mag;
            sampler.minFilter   =   key._min;
            sampler.wrapS       =   key._wrapS;
            sampler.wrapT       =   key._wrapT;
            model.samplers.push_back(std::move(sampler));

            const   int     index   =   int(model.samplers.size()) - 1;
            ctx._samplers[key]  =   index;
            return  index;
        }
        /// <summary>
        /// 按引擎 UV 变换矩阵输出 KHR_texture_transform(单位变换时不写)
        /// </summary>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="extensions">贴图信息的扩展表</param>
        /// <param name="params">PBR 贴图参数(含 6 槽 UV 变换)</param>
        /// <param name="slot">贴图槽位(PBRTexSlot)</param>
        static  void    addUvTransform(   OutputCtx& ctx,tinygltf::ExtensionMap& extensions
                                      ,   const PBRParams& params,uint slot)
        {
            const   float*  p   =   params._uvTransform + slot * 8;
            if (p[0] == 1.0f && p[1] == 0.0f && p[2] == 0.0f && p[3] == 1.0f
                && p[4] == 0.0f && p[5] == 0.0f)
                return;
            /// 矩阵分解:scale 取两列长度,rotation 取第一列极角;
            /// 两列叉积为负说明 V 方向被镜像,用负的 scale.y 表达
            const   double  scaleX  =   std::sqrt(double(p[0]) * p[0] + double(p[2]) * p[2]);
            const   double  scaleY  =   std::sqrt(double(p[1]) * p[1] + double(p[3]) * p[3]);
            const   double  rotation=   std::atan2(double(p[2]),double(p[0]));
            const   double  sign    =   (double(p[0]) * p[3] - double(p[1]) * p[2]) < 0.0 ? -1.0 : 1.0;

            tinygltf::Value::Object obj;
            obj["offset"]   =   tinygltf::Value(tinygltf::Value::Array
            {
                tinygltf::Value(double(p[4])),
                tinygltf::Value(double(p[5]))
            });
            obj["rotation"] =   tinygltf::Value(rotation);
            obj["scale"]    =   tinygltf::Value(tinygltf::Value::Array
            {
                tinygltf::Value(scaleX),
                tinygltf::Value(sign * scaleY)
            });
            extensions["KHR_texture_transform"] =   tinygltf::Value(std::move(obj));
            pushExtension(ctx,"KHR_texture_transform");
        }
        /// <summary>
        /// 引擎过滤模式 → glTF magFilter
        /// </summary>
        /// <param name="filter">引擎过滤模式</param>
        /// <returns>glTF 过滤常量</returns>
        static  int     filterOf(FEFilter filter)
        {
            return  filter == FILTER_NEAREST ? TINYGLTF_TEXTURE_FILTER_NEAREST
                                             : TINYGLTF_TEXTURE_FILTER_LINEAR;
        }
        /// <summary>
        /// 引擎缩小过滤 + mip 级数 → glTF minFilter
        /// </summary>
        /// <param name="filter">引擎过滤模式</param>
        /// <param name="mips">mip 级数(<=1 表示无 mip 链)</param>
        /// <returns>glTF 过滤常量</returns>
        static  int     minFilterOf(FEFilter filter,uint mips)
        {
            if (mips <= 1)
                return  filterOf(filter);
            return  filter == FILTER_NEAREST ? TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_NEAREST
                                             : TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR;
        }
        /// <summary>
        /// 引擎寻址模式 → glTF wrap 常量
        /// </summary>
        /// <param name="mode">引擎寻址模式</param>
        /// <returns>glTF wrap 常量</returns>
        static  int     wrapOf(FEAddressMode mode)
        {
            switch (mode)
            {
            case ADDRESS_MIRRORED_REPEAT :   return  TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT;
            case ADDRESS_CLAMP_TO_EDGE   :
            case ADDRESS_CLAMP_TO_BORDER :   return  TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE;
            default                      :   return  TINYGLTF_TEXTURE_WRAP_REPEAT;
            }
        }
        /// <summary>
        /// 识别压缩图像字节的 MIME 并原样拷贝(PNG/JPEG)
        /// </summary>
        /// <param name="file">带文件名的原始字节缓冲</param>
        /// <param name="bytes">输出:内嵌字节</param>
        /// <param name="mime">输出:图像 MIME 类型</param>
        /// <returns>true 表示是可内嵌的 PNG/JPEG</returns>
        static  bool    encodeFileBuffer(const FEFileBuffer& file,uint8s& bytes,String& mime)
        {
            const   uint8*  data    =   file.data();
            const   size_t  length  =   size_t(file.length());
            if (data == nullptr || length == 0)
                return  false;
            if (length >= 8 && data[0] == 0x89 && data[1] == 'P'
                && data[2] == 'N' && data[3] == 'G')
                mime    =   "image/png";
            else if (length >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF)
                mime    =   "image/jpeg";
            else
                return  false;
            bytes.assign(data,data + length);
            return  true;
        }
        /// <summary>
        /// 把 CPU 图像(8 位 1/2/3/4 通道,取 level0/layer0)编码为 PNG 字节
        /// </summary>
        /// <param name="image">CPU 图像</param>
        /// <param name="bytes">输出:PNG 字节流</param>
        /// <returns>true 表示编码成功</returns>
        static  bool    encodePngImage(const FEImage& image,uint8s& bytes)
        {
            const   auto&   info        =   image.cInfo();
            const   uint32  width       =   info._extent.x;
            const   uint32  height      =   info._extent.y;
            const   uint32  channels    =   channelCountOf(info._format);
            if (width == 0 || height == 0 || channels == 0)
                return  false;
            const   auto    plane   =   image.plane(0,0);
            if (plane._buffer == nullptr)
                return  false;
            /// 源数据行按 _align 对齐,重排为紧凑行后再编码
            const   size_t  rowBytes    =   size_t(width) * channels;
            uint8s          pixels(rowBytes * height);
            for (uint32 y = 0; y < height; ++y)
                memcpy(pixels.data() + size_t(y) * rowBytes,plane.dataOffset<uint8>(y,0),rowBytes);
            return  encodePng(pixels.data(),width,height,channels,bytes);
        }
        /// <summary>
        /// 8 位逐通道图像格式 → 通道数,不支持时返回 0
        /// </summary>
        /// <param name="format">像素格式</param>
        /// <returns>通道数(1~4)</returns>
        static  uint32  channelCountOf(FEFormat format)
        {
            switch (format)
            {
            case FMT_R8_UNORM           :   return  1;
            case FMT_R8G8_UNORM         :   return  2;
            case FMT_R8G8B8_UNORM       :   return  3;
            case FMT_R8G8B8A8_UNORM     :
            case FMT_R8G8B8A8_SRGB      :   return  4;
            default                     :   return  0;
            }
        }
        /// <summary>
        /// 输出材质(PBR 因子 + KHR 材质扩展)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="material">引擎材质(可为 nullptr)</param>
        /// <returns>glTF 材质索引,失败返回 -1</returns>
        int     addMaterial(tinygltf::Model& model,OutputCtx& ctx,const FEMaterial* material)
        {
            if (material == nullptr)
                return  -1;

            auto    itr =   ctx._materials.find(material);
            if (itr != ctx._materials.end())
                return  itr->second;

            const   int     index   =   int(model.materials.size());
            ctx._materials[material]    =   index;

            tinygltf::Material  gltfMat;
            gltfMat.name    =   "material_" + std::to_string(index);
            /// 透明材质按 BLEND 输出;transmission>0 的材质在下方同样改写为 BLEND
            gltfMat.alphaMode   =   material->isTransparent() ? "BLEND" : "OPAQUE";

            auto    pbr =   dynamic_cast<const FEMaterialPBR*>(material);
            if (pbr != nullptr)
            {
                /// doubleSided 是 glTF 标准字段,不写出会导致 XML->glTF->XML 往返丢失双面状态
                gltfMat.doubleSided     =   pbr->doubleSided();
                const   auto&   value   =   pbr->data()._value;
                const   auto&   ext     =   pbr->texParams()._value;
                gltfMat.pbrMetallicRoughness.baseColorFactor    =
                {
                    double(value._diffuse.x),double(value._diffuse.y),
                    double(value._diffuse.z),double(value._diffuse.w)
                };
                gltfMat.pbrMetallicRoughness.metallicFactor     =   double(value._metallic);
                gltfMat.pbrMetallicRoughness.roughnessFactor    =   double(value._roughness);
                gltfMat.emissiveFactor                          =
                {
                    double(value._emissive.x),double(value._emissive.y),
                    double(value._emissive.z)
                };
                /// transmission>0 的材质按 BLEND 输出(与读取端约定一致)
                if (ext._transmissionFactor > 0.0f)
                    gltfMat.alphaMode   =   "BLEND";

                /// KHR_materials_transmission
                if (ext._transmissionFactor > 0.0f)
                {
                    tinygltf::Value::Object obj;
                    obj["transmissionFactor"]   =   tinygltf::Value(double(ext._transmissionFactor));
                    gltfMat.extensions["KHR_materials_transmission"]    =   tinygltf::Value(std::move(obj));
                    pushExtension(ctx,"KHR_materials_transmission");
                }
                /// KHR_materials_clearcoat
                if (ext._clearcoatStrength > 0.0f)
                {
                    tinygltf::Value::Object obj;
                    obj["clearcoatFactor"]           =   tinygltf::Value(double(ext._clearcoatStrength));
                    obj["clearcoatRoughnessFactor"]  =   tinygltf::Value(double(ext._clearcoatRoughness));
                    gltfMat.extensions["KHR_materials_clearcoat"]    =   tinygltf::Value(std::move(obj));
                    pushExtension(ctx,"KHR_materials_clearcoat");
                }
                /// KHR_materials_volume(厚度 > 0 才输出;attenuationDistance<=0 视为无穷大)
                if (ext._volume[0] > 0.0f)
                {
                    tinygltf::Value::Object obj;
                    obj["thicknessFactor"]  =   tinygltf::Value(double(ext._volume[0]));
                    obj["attenuationColor"] =   tinygltf::Value(tinygltf::Value::Array
                    {
                        tinygltf::Value(double(ext._volume[1])),
                        tinygltf::Value(double(ext._volume[2])),
                        tinygltf::Value(double(ext._volume[3]))
                    });
                    if (ext._volume[4] > 0.0f)
                        obj["attenuationDistance"]  =   tinygltf::Value(double(ext._volume[4]));
                    gltfMat.extensions["KHR_materials_volume"]   =   tinygltf::Value(std::move(obj));
                    pushExtension(ctx,"KHR_materials_volume");
                }
                /// KHR_materials_iridescence(强度 > 0 才输出)
                if (ext._iriFactor > 0.0f)
                {
                    tinygltf::Value::Object obj;
                    obj["iridescenceFactor"]            =   tinygltf::Value(double(ext._iriFactor));
                    obj["iridescenceIor"]               =   tinygltf::Value(double(ext._iriIor));
                    obj["iridescenceThicknessMinimum"]  =   tinygltf::Value(double(ext._iriTmin));
                    obj["iridescenceThicknessMaximum"]  =   tinygltf::Value(double(ext._iriTmax));
                    /// iridescenceThicknessTexture(嵌套 textureInfo:G 通道在 [tmin,tmax] 间插值)
                    const   int     thicknessTex    =   (ext._flags & FEMaterialPBR::PBR_TEX_IRITHICKNESS) != 0u
                                                    ?   addTexture(model,ctx,pbr->iriThicknessMap()) : -1;
                    if (thicknessTex >= 0)
                    {
                        tinygltf::Value::Object texObj;
                        texObj["index"] =   tinygltf::Value(thicknessTex);
                        tinygltf::ExtensionMap  texExt;
                        addUvTransform(ctx,texExt,ext,FEMaterialPBR::SLOT_IRITHICKNESS);
                        if (!texExt.empty())
                            texObj["extensions"]    =   tinygltf::Value(std::move(texExt));
                        obj["iridescenceThicknessTexture"]  =   tinygltf::Value(std::move(texObj));
                    }
                    gltfMat.extensions["KHR_materials_iridescence"]  =   tinygltf::Value(std::move(obj));
                    pushExtension(ctx,"KHR_materials_iridescence");
                }
                /// 贴图槽(baseColor/MR/NORMAL/AO/EMISSIVE + KHR_texture_transform)
                addMaterialTextures(model,ctx,*pbr,gltfMat);
            }
            model.materials.push_back(std::move(gltfMat));
            return  index;
        }
        /// <summary>
        /// 记录一次扩展使用(去重)
        /// </summary>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="name">KHR 扩展名</param>
        static  void    pushExtension(OutputCtx& ctx,const char* name)
        {
            for (auto& var : ctx._extensions)
            {
                if (var == name)
                    return;
            }
            ctx._extensions.emplace_back(name);
        }
        /// <summary>
        /// 把 FEBuffer 数据写入 glTF buffer[0],返回字节偏移(同一 buffer 只写一次)
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="ctx">输出上下文缓存</param>
        /// <param name="buffer">引擎顶点/索引缓冲区</param>
        /// <returns>该缓冲区数据在 glTF buffer 中的字节偏移</returns>
        size_t  bufferOffset(tinygltf::Model& model,OutputCtx& ctx,const FEBuffer* buffer)
        {
            auto    itr =   ctx._bufferOffsets.find(buffer);
            if (itr != ctx._bufferOffsets.end())
                return  itr->second;

            const   size_t  offset  =   appendBytes(model,buffer->data(),size_t(buffer->length()));
            ctx._bufferOffsets[buffer]  =   offset;
            return  offset;
        }
        /// <summary>
        /// 追加原始字节到 glTF buffer[0],按 4 字节对齐,返回起始偏移
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="data">原始字节数据</param>
        /// <param name="length">字节长度</param>
        /// <returns>数据在 buffer[0] 中的起始偏移</returns>
        static  size_t  appendBytes(tinygltf::Model& model,const uint8* data,size_t length)
        {
            if (model.buffers.empty())
                model.buffers.emplace_back();
            auto&   buffer  =   model.buffers[0];
            while (buffer.data.size() % 4 != 0)
                buffer.data.push_back(0);
            const   size_t  offset  =   buffer.data.size();
            /// 预分配一次性容量,避免大数据(顶点/图像)逐块 insert 触发多次扩容拷贝
            buffer.data.reserve(offset + length);
            buffer.data.insert(buffer.data.end(),data,data + length);
            return  offset;
        }
        /// <summary>
        /// 追加 bufferView
        /// </summary>
        /// <param name="model">输出目标 glTF 模型</param>
        /// <param name="offset">在 buffer[0] 中的字节偏移</param>
        /// <param name="length">字节长度</param>
        /// <param name="target">bufferView 用途(TINYGLTF_TARGET_*)</param>
        /// <param name="byteStride">元素字节步长,0 表示紧密排布</param>
        /// <returns>bufferView 索引</returns>
        static  int     addBufferView(   tinygltf::Model& model,size_t offset,size_t length
                                     ,   int target,size_t byteStride = 0)
        {
            tinygltf::BufferView view;
            view.buffer     =   0;
            view.byteOffset =   offset;
            view.byteLength =   length;
            view.byteStride =   byteStride;
            view.target     =   target;
            model.bufferViews.push_back(view);
            return  int(model.bufferViews.size()) - 1;
        }
        /// <summary>
        /// 生成 PNG 字节流:8 位逐通道、无滤波、deflate 使用存储块,
        /// 因此不依赖外部压缩库(仅用于把 CPU 图像内嵌进 glTF)
        /// </summary>
        /// <param name="pixels">紧凑排布的像素数据</param>
        /// <param name="width">图像宽</param>
        /// <param name="height">图像高</param>
        /// <param name="channels">通道数(1/2/3/4)</param>
        /// <param name="output">输出:PNG 字节流</param>
        /// <returns>true 表示编码成功</returns>
        static  bool    encodePng(   const uint8* pixels,uint32 width,uint32 height
                                 ,   uint32 channels,uint8s& output)
        {
            if (pixels == nullptr || width == 0 || height == 0)
                return  false;
            /// PNG 颜色类型:0=灰度,4=灰度+alpha,2=RGB,6=RGBA
            uint8   colorType   =   0;
            switch (channels)
            {
            case 1  :   colorType   =   0;  break;
            case 2  :   colorType   =   4;  break;
            case 3  :   colorType   =   2;  break;
            case 4  :   colorType   =   6;  break;
            default :   return  false;
            }

            output.clear();
            const   uint8   signature[8]    =   {0x89,'P','N','G',0x0D,0x0A,0x1A,0x0A};
            output.insert(output.end(),signature,signature + 8);

            /// IHDR:宽/高(大端)、位深 8、颜色类型、压缩/滤波/交错均为 0
            uint8   header[13]  =   {0};
            header[0]   =   uint8((width  >> 24) & 0xFF);
            header[1]   =   uint8((width  >> 16) & 0xFF);
            header[2]   =   uint8((width  >> 8)  & 0xFF);
            header[3]   =   uint8(width & 0xFF);
            header[4]   =   uint8((height >> 24) & 0xFF);
            header[5]   =   uint8((height >> 16) & 0xFF);
            header[6]   =   uint8((height >> 8)  & 0xFF);
            header[7]   =   uint8(height & 0xFF);
            header[8]   =   8;
            header[9]   =   colorType;
            appendPngChunk(output,"IHDR",header,13);

            /// 原始扫描行:每行前置 0 号过滤类型(无滤波)
            const   size_t  rowBytes    =   size_t(width) * channels;
            uint8s          raw((rowBytes + 1) * size_t(height));
            for (uint32 y = 0; y < height; ++y)
            {
                uint8*  row =   raw.data() + size_t(y) * (rowBytes + 1);
                row[0]      =   0;
                memcpy(row + 1,pixels + size_t(y) * rowBytes,rowBytes);
            }

            /// zlib 容器 + deflate 存储块(单块最大 65535 字节)
            uint8s  data;
            data.reserve(raw.size() + raw.size() / 65535 * 5 + 16);
            data.push_back(0x78);
            data.push_back(0x01);
            size_t  position    =   0;
            while (true)
            {
                const   size_t  block   =   (std::min)(size_t(65535),raw.size() - position);
                const   bool    last    =   position + block >= raw.size();
                data.push_back(last ? 1 : 0);
                data.push_back(uint8(block & 0xFF));
                data.push_back(uint8((block >> 8) & 0xFF));
                data.push_back(uint8(~block & 0xFF));
                data.push_back(uint8((~block >> 8) & 0xFF));
                data.insert(data.end(),raw.begin() + position,raw.begin() + position + block);
                position    +=  block;
                if (last)
                    break;
            }
            const   uint32  adler   =   adler32(raw.data(),raw.size());
            data.push_back(uint8((adler >> 24) & 0xFF));
            data.push_back(uint8((adler >> 16) & 0xFF));
            data.push_back(uint8((adler >> 8)  & 0xFF));
            data.push_back(uint8(adler & 0xFF));
            appendPngChunk(output,"IDAT",data.data(),data.size());
            appendPngChunk(output,"IEND",nullptr,0);
            return  true;
        }
        /// <summary>
        /// 追加一个 PNG 数据块:长度(大端) + 类型 + 数据 + CRC32
        /// </summary>
        /// <param name="output">输出字节流</param>
        /// <param name="type">4 字节块类型</param>
        /// <param name="data">块数据(可为 nullptr)</param>
        /// <param name="length">块数据字节数</param>
        static  void    appendPngChunk(uint8s& output,const char* type
                                       ,const uint8* data,size_t length)
        {
            const   uint8   head[4] =
            {
                uint8((length >> 24) & 0xFF),
                uint8((length >> 16) & 0xFF),
                uint8((length >> 8)  & 0xFF),
                uint8(length & 0xFF)
            };
            output.insert(output.end(),head,head + 4);
            output.insert(output.end(),type,type + 4);
            if (data != nullptr && length > 0)
                output.insert(output.end(),data,data + length);
            uint32  crc =   crc32(reinterpret_cast<const uint8*>(type),4,0);
            if (data != nullptr && length > 0)
                crc =   crc32(data,length,crc);
            const   uint8   tail[4] =
            {
                uint8((crc >> 24) & 0xFF),
                uint8((crc >> 16) & 0xFF),
                uint8((crc >> 8)  & 0xFF),
                uint8(crc & 0xFF)
            };
            output.insert(output.end(),tail,tail + 4);
        }
        /// <summary>
        /// 计算 CRC32(PNG 块校验),支持在已有校验值上续算
        /// </summary>
        /// <param name="data">数据指针</param>
        /// <param name="length">字节数</param>
        /// <param name="crc">上一次的校验值,0 表示从头开始</param>
        /// <returns>CRC32 校验值</returns>
        static  uint32  crc32(const uint8* data,size_t length,uint32 crc)
        {
            static  uint32  table[256];
            static  bool    ready   =   false;
            if (!ready)
            {
                for (uint32 i = 0; i < 256; ++i)
                {
                    uint32  value   =   i;
                    for (int bit = 0; bit < 8; ++bit)
                        value   =   (value & 1u) != 0u ? (0xEDB88320u ^ (value >> 1)) : (value >> 1);
                    table[i]    =   value;
                }
                ready   =   true;
            }
            uint32  value   =   crc ^ 0xFFFFFFFFu;
            for (size_t i = 0; i < length; ++i)
                value   =   table[(value ^ data[i]) & 0xFFu] ^ (value >> 8);
            return  value ^ 0xFFFFFFFFu;
        }
        /// <summary>
        /// 计算 Adler-32(zlib 尾部校验)
        /// </summary>
        /// <param name="data">数据指针</param>
        /// <param name="length">字节数</param>
        /// <returns>Adler-32 校验值</returns>
        static  uint32  adler32(const uint8* data,size_t length)
        {
            uint32  low     =   1;
            uint32  high    =   0;
            for (size_t i = 0; i < length; ++i)
            {
                low     =   (low + data[i]) % 65521u;
                high    =   (high + low) % 65521u;
            }
            return  (high << 16) | low;
        }
        /// <summary>
        /// 计算 POSITION 的 min/max:按 accessor 的分量类型与归一化语义逐分量读取,
        /// 覆盖 FLOAT / UNORM8 / UNORM16 / UINT8 / UINT16 / UINT32 全部可映射格式
        /// </summary>
        /// <param name="accessor">POSITION 的 accessor(写回 min/max)</param>
        /// <param name="data">顶点属性数据首地址</param>
        /// <param name="count">顶点数量</param>
        /// <param name="stride">单个元素的字节步长</param>
        /// <param name="map">分量映射(决定读取类型与归一化)</param>
        static  void    computeMinMax(   tinygltf::Accessor& accessor,const uint8* data
                                     ,   int count,size_t stride,const FormatMapping& map)
        {
            const   uint    components  =   componentCount(map._type);
            if (data == nullptr || count <= 0 || components == 0 || stride == 0)
                return;

            /// 按分量类型读取第 index 个分量,归一化整型按 glTF 语义折算到 [0,1]
            auto    readComponent   =   [&](const uint8* element,uint index) -> double
            {
                switch (map._componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        float   value   =   0.0f;
                        memcpy(&value,element + index * sizeof(float),sizeof(float));
                        return  double(value);
                    }
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                    {
                        const   double  value   =   double(element[index]);
                        return  map._normalized ? value / 255.0 : value;
                    }
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
                    {
                        uint16  value   =   0;
                        memcpy(&value,element + index * sizeof(uint16),sizeof(uint16));
                        return  map._normalized ? double(value) / 65535.0 : double(value);
                    }
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
                    {
                        uint32  value   =   0;
                        memcpy(&value,element + index * sizeof(uint32),sizeof(uint32));
                        return  double(value);
                    }
                default:
                    return  0.0;
                }
            };

            std::vector<double> mins(components,(std::numeric_limits<double>::max)());
            std::vector<double> maxs(components,(std::numeric_limits<double>::lowest)());
            for (int i = 0; i < count; ++i)
            {
                const   uint8*  element =   data + size_t(i) * stride;
                for (uint c = 0; c < components; ++c)
                {
                    const   double  value   =   readComponent(element,c);
                    mins[c] =   (std::min)(mins[c],value);
                    maxs[c] =   (std::max)(maxs[c],value);
                }
            }
            accessor.minValues  =   std::move(mins);
            accessor.maxValues  =   std::move(maxs);
        }
        /// <summary>
        /// glTF accessor 类型 → 分量个数
        /// </summary>
        /// <param name="type">accessor 类型(TINYGLTF_TYPE_*)</param>
        /// <returns>分量个数,非标量/向量类型返回 0</returns>
        static  uint    componentCount(int type)
        {
            switch (type)
            {
            case TINYGLTF_TYPE_SCALAR :   return  1;
            case TINYGLTF_TYPE_VEC2   :   return  2;
            case TINYGLTF_TYPE_VEC3   :   return  3;
            case TINYGLTF_TYPE_VEC4   :   return  4;
            default                   :   return  0;
            }
        }
        /// <summary>
        /// 引擎图元拓扑 → glTF mode
        /// </summary>
        /// <param name="pri">引擎图元拓扑</param>
        /// <returns>对应的 glTF 拓扑模式,未知时按三角形处理</returns>
        static  int     modeOf(EPrimitive pri)
        {
            switch (pri)
            {
            case PRI_POINTS         :   return  TINYGLTF_MODE_POINTS;
            case PRI_LINES          :   return  TINYGLTF_MODE_LINE;
            case PRI_LINE_STRIP     :   return  TINYGLTF_MODE_LINE_STRIP;
            case PRI_TRIANGLES      :   return  TINYGLTF_MODE_TRIANGLES;
            case PRI_TRIANGLE_STRIP :   return  TINYGLTF_MODE_TRIANGLE_STRIP;
            case PRI_TRIANGLE_FAN   :   return  TINYGLTF_MODE_TRIANGLE_FAN;
            default                 :   return  TINYGLTF_MODE_TRIANGLES;
            }
        }
        /// <summary>
        /// 引擎属性槽 → glTF 顶点语义,返回 nullptr 表示不支持
        /// </summary>
        /// <param name="slot">引擎属性槽</param>
        /// <returns>glTF 顶点语义字符串,不支持时返回 nullptr</returns>
        static  const   char*   semanticOf(FEInputSlot slot)
        {
            switch (slot)
            {
            case IS_VERTEX_POS          :   return  "POSITION";
            case IS_VERTEX_NOR          :   return  "NORMAL";
            case IS_VERTEX_TANGENT      :   return  "TANGENT";
            case IS_VERTEX_COLOR0       :   return  "COLOR_0";
            case IS_VERTEX_COLOR1       :   return  "COLOR_1";
            case IS_VERTEX_TEXCOORD0    :   return  "TEXCOORD_0";
            case IS_VERTEX_TEXCOORD1    :   return  "TEXCOORD_1";
            case IS_VERTEX_TEXCOORD2    :   return  "TEXCOORD_2";
            case IS_VERTEX_TEXCOORD3    :   return  "TEXCOORD_3";
            case IS_VERTEX_BONE_INDEX   :   return  "JOINTS_0";
            case IS_VERTEX_BONE_WEIGHT  :   return  "WEIGHTS_0";
            default                     :   return  nullptr;
            }
        }
        /// <summary>
        /// 引擎顶点格式 → glTF 分量类型
        /// </summary>
        /// <param name="fmt">引擎顶点格式</param>
        /// <param name="map">输出的分量映射</param>
        /// <returns>true 表示该格式可映射</returns>
        static  bool    mapFormat(FEFormat fmt,FormatMapping& map)
        {
            switch (fmt)
            {
            /// 32 位浮点族
            case FMT_R32_FLOAT          :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_FLOAT,1,false);
            case FMT_R32G32_FLOAT       :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_FLOAT,2,false);
            case FMT_R32G32B32_FLOAT    :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_FLOAT,3,false);
            case FMT_R32G32B32A32_FLOAT :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_FLOAT,4,false);
            /// 8 位无符号归一化族
            case FMT_R8_UNORM           :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE,1,true);
            case FMT_R8G8_UNORM         :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE,2,true);
            case FMT_R8G8B8A8_UNORM     :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE,4,true);
            /// 8 位无符号整数族
            case FMT_R8_UINT            :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE,1,false);
            case FMT_R8G8_UINT          :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE,2,false);
            case FMT_R8G8B8A8_UINT      :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE,4,false);
            /// 16 位无符号归一化族
            case FMT_R16_UNORM          :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,1,true);
            case FMT_R16G16_UNORM       :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,2,true);
            case FMT_R16G16B16_UNORM    :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,3,true);
            case FMT_R16G16B16A16_UNORM :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,4,true);
            /// 16 位无符号整数族(骨骼索引/权重)
            case FMT_R16_UINT           :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,1,false);
            case FMT_R16G16_UINT        :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,2,false);
            case FMT_R16G16B16A16_UINT  :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,4,false);
            /// 32 位无符号整数族
            case FMT_R32_UINT           :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT,1,false);
            case FMT_R32G32_UINT        :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT,2,false);
            case FMT_R32G32B32_UINT     :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT,3,false);
            case FMT_R32G32B32A32_UINT  :   return  setFormat(map,TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT,4,false);
            default                     :   return  false;
            }
        }
        /// <summary>
        /// 填写 FormatMapping
        /// </summary>
        /// <param name="map">输出的分量映射</param>
        /// <param name="componentType">glTF 分量类型</param>
        /// <param name="components">分量个数(1~4)</param>
        /// <param name="normalized">是否归一化</param>
        /// <returns>true 表示分量个数合法</returns>
        static  bool    setFormat(FormatMapping& map,int componentType,uint components,bool normalized)
        {
            map._componentType  =   componentType;
            map._normalized     =   normalized;
            switch (components)
            {
            case 1  :   map._type   =   TINYGLTF_TYPE_SCALAR;   return  true;
            case 2  :   map._type   =   TINYGLTF_TYPE_VEC2;     return  true;
            case 3  :   map._type   =   TINYGLTF_TYPE_VEC3;     return  true;
            case 4  :   map._type   =   TINYGLTF_TYPE_VEC4;     return  true;
            default :   return  false;
            }
        }
    };
}
