#include    "FepjStatsParser.h"

#include    <algorithm>
#include    <chrono>
#include    <cstdio>
#include    <cstring>
#include    <filesystem>
#include    <map>
#include    <set>
#include    <type_traits>
#include    <unordered_map>
#include    <unordered_set>
#include    <utility>
#include    <variant>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEEncoding.hpp"
#include    "../../../inc/FEFileBuffer.hpp"
#include    "../../../inc/FEFormatHelper.hpp"
#include    "../../../inc/FEObjectHelper.hpp"
#include    "../../../inc/animation/FEAnimClip.hpp"
#include    "../../../inc/animation/FEAnimation.hpp"
#include    "../../../inc/animation/FEKeyFrameTrack.hpp"
#include    "../../../inc/fileFormat/model/fepj/FEFormatFepjReader.hpp"
#include    "../../../inc/graphic/FETexture.h"
#include    "../../../inc/material/FEMaterial.hpp"
#include    "../../../inc/material/FEMaterialPBR.hpp"
#include    "../../../inc/material/FEMaterialTexture.hpp"
#include    "../../../inc/mesh/FEDrawArray.hpp"
#include    "../../../inc/mesh/FEDrawElementUint8.hpp"
#include    "../../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../../inc/mesh/FEDrawElementUint32.hpp"
#include    "../../../inc/mesh/FEMesh.hpp"
#include    "../../../inc/node/FENode.hpp"

namespace
{
    /// <summary>
    /// 节点递归深度上限,避免异常文件导致栈溢出
    /// </summary>
    constexpr   int     kMaxNodeDepth   =   4096;
    /// <summary>
    /// 动画明细最多保留的条数
    /// </summary>
    constexpr   size_t  kMaxAnimations  =   200;
    /// <summary>
    /// 面数区间宽度
    /// </summary>
    constexpr   uint64_t    kFaceRangeWidth =   1000;
    /// <summary>
    /// 面数区间数量:0-999 至 4000-4999,最后一档为 5000 以上
    /// </summary>
    constexpr   size_t      kFaceRangeCount =   6;

    /// <summary>
    /// 静默的 fepj 读取器:工具模式不需要打印读取进度
    /// </summary>
    class   FESilentFepjReader : public FE::FEFormatFepjReader
    {
    public:
        using   FEFormatFepjReader::FEFormatFepjReader;

        virtual void    onProgress(FE::real) override
        {}
    };

    /// <summary>
    /// 单个网格在遍历过程中的聚合信息
    /// </summary>
    struct  MeshInfo
    {
        /// <summary>
        /// 已登记的节点路径集合,按路径段序列去重
        /// </summary>
        using   PathSet =   std::set<STATS::Texts>;
        /// <summary>
        /// 在异常网格明细中的下标,SIZE_MAX 表示未入选
        /// </summary>
        size_t      _warningIndex   =   SIZE_MAX;
        /// <summary>
        /// 已登记的引用路径,避免同一节点被重复遍历时重复输出
        /// </summary>
        PathSet     _reportedPaths;
    };

    /// <summary>
    /// 遍历过程中的去重集合与聚合表
    /// </summary>
    struct  Walk
    {
        /// <summary>
        /// 网格指针到聚合信息的映射
        /// </summary>
        using   MeshMap             =   std::unordered_map<const void*,MeshInfo>;
        /// <summary>
        /// 对象指针集合
        /// </summary>
        using   ObjectPtrSet        =   std::unordered_set<const void*>;
        /// <summary>
        /// 名称到结果下标映射
        /// </summary>
        using   NameIndexMap        =   std::map<STATS::Text,size_t>;
        /// <summary>
        /// 输出统计结果
        /// </summary>
        STATS::ProjectStatsResult&  _result;
        /// <summary>
        /// 已统计网格的聚合信息,同时用于引用节点路径登记
        /// </summary>
        MeshMap                     _meshes;
        /// <summary>
        /// 当前递归路径上的节点名称,从根节点到当前节点
        /// </summary>
        STATS::Texts                _nodePath;
        /// <summary>
        /// 已统计的材质
        /// </summary>
        ObjectPtrSet                _materials;
        /// <summary>
        /// 已统计的纹理
        /// </summary>
        ObjectPtrSet                _textures;
        /// <summary>
        /// 已统计的动画剪辑
        /// </summary>
        ObjectPtrSet                _clips;
        /// <summary>
        /// 已统计的共享时间数组
        /// </summary>
        ObjectPtrSet                _timeArrays;
        /// <summary>
        /// 已统计的动画节点
        /// </summary>
        ObjectPtrSet                _animatedNodes;
        /// <summary>
        /// 几何体类型名称到下标
        /// </summary>
        NameIndexMap                _geometryIndex;
        /// <summary>
        /// 顶点布局到下标
        /// </summary>
        NameIndexMap                _formatIndex;
        /// <summary>
        /// 组件类名到下标
        /// </summary>
        NameIndexMap                _componentIndex;
        /// <summary>
        /// 轨道属性+值类型到下标
        /// </summary>
        NameIndexMap                _trackIndex;

        Walk(STATS::ProjectStatsResult& result)
            : _result(result)
        {}
    };

    /// <summary>
    /// 读取 fepj 文件头,获取版本与文件头记录的节点/对象数量
    /// </summary>
    /// <param name="fileName">文件全路径</param>
    /// <param name="result">统计结果,写入版本与对象数量</param>
    /// <param name="headerNodeCnt">文件头记录的节点数量</param>
    /// <returns>true 表示魔数校验通过</returns>
    bool    readHeader(const STATS::Text& fileName,STATS::ProjectStatsResult& result,
                       uint64_t& headerNodeCnt)
    {
        headerNodeCnt   =   0;
        FILE*   file    =   fopen(fileName.c_str(), "rb");
        if (file == nullptr)
        {
            result._error   =   "无法打开文件";
            return  false;
        }
        FE::FEFepjHeader::Header    header;
        const   size_t  readBytes   =   fread(&header, 1, sizeof(header), file);
        fclose(file);
        if (readBytes != sizeof(header) || strncmp(header._magic, "fepj", 4) != 0)
        {
            result._error   =   "不是有效的 fepj 文件(文件头校验失败)";
            return  false;
        }
        const   uint    version     =   header._version;
        char    szVersion[32]       =   {0};
        sprintf(szVersion, "%u.%u.%u.%u",
                (version >> 24) & 0xFF,
                (version >> 16) & 0xFF,
                (version >> 8)  & 0xFF,
                version         & 0xFF);
        result._fileVersion     =   szVersion;
        result._objectCount     =   header._objectCnt;
        headerNodeCnt           =   header._nodeCnt;
        return  true;
    }

    /// <summary>
    /// 把一个值数组对象的字节数加入统计,只统计非空且未统计过的时间数组
    /// </summary>
    /// <param name="values">关键帧值 variant</param>
    /// <returns>该轨道值数组的字节数</returns>
    uint64_t    valuesBytes(const FE::ValueObject& values)
    {
        return  std::visit([](const auto& object) -> uint64_t
        {
            using   ObjectType  =   typename std::decay<decltype(object)>::type;
            if constexpr (std::is_same_v<ObjectType, std::monostate>)
            {
                return  0;
            }
            else
            {
                const   auto&   array   =   object->values();
                using   ValueType       =   typename std::decay<decltype(array)>::type::value_type;
                return  uint64_t(array.size()) * sizeof(ValueType);
            }
        }, values);
    }

    /// <summary>
    /// 把网格的顶点布局拼成可读字符串,同时累计顶点数与顶点步长
    /// </summary>
    /// <param name="mesh">待统计的网格</param>
    /// <param name="vertexCount">输出顶点数量</param>
    /// <param name="layout">输出布局说明</param>
    /// <param name="stride">输出单顶点字节数</param>
    void    collectVertexLayout(FE::FEMesh* mesh,uint64_t& vertexCount,
                                STATS::Text& layout,uint32_t& stride)
    {
        vertexCount =   0;
        stride      =   0;
        layout.clear();

        /// 按槽位排序,保证同一布局得到同一字符串
        using   BufferMap   =   std::map<uint32_t,const FE::FEAttribyteBuffer*>;
        BufferMap   sortedBuffers;
        for (auto& buffer : mesh->buffers())
        {
            if (buffer.buffer() == nullptr)
                continue;
            sortedBuffers[buffer.attr().slot()]  =   &buffer;
        }
        for (auto& pair : sortedBuffers)
        {
            const   FE::FEAttribyteBuffer*  buffer  =   pair.second;
            const   FE::FEAttribute         attr    =   buffer->attr();
            const   uint32_t                slot    =   attr.slot();

            if (!layout.empty())
                layout  +=  " + ";
            layout  +=  STATS::inputSlotName(slot);
            layout  +=  ":";
            layout  +=  FE::FEFormatHelper::enumName(attr.format());
            layout  +=  "(";
            layout  +=  std::to_string(attr.stride());
            layout  +=  ")";
            stride  +=  attr.stride();

            if (slot == FE::IS_VERTEX_POS)
                vertexCount =   buffer->count();
        }
        if (vertexCount == 0)
        {
            /// 没有 POS 槽位时退化为最大的缓冲元素数量
            for (auto& pair : sortedBuffers)
                vertexCount =   std::max<uint64_t>(vertexCount, pair.second->count());
        }
        if (vertexCount == 0)
            layout  =   "无顶点数据";
    }

    /// <summary>
    /// 把当前节点路径栈拼接为完整路径文本
    /// </summary>
    /// <param name="walk">遍历上下文</param>
    /// <returns>从根节点到当前节点的路径,以 " / " 分隔</returns>
    STATS::Text currentNodePath(const Walk& walk)
    {
        STATS::Text path;
        for (auto& name : walk._nodePath)
        {
            if (!path.empty())
                path    +=  " / ";
            path    +=  name;
        }
        return  path;
    }

    /// <summary>
    /// 统计网格的顶点、图元与索引数据
    /// </summary>
    /// <param name="mesh">待统计的网格</param>
    /// <param name="info">输出该网格的聚合信息</param>
    /// <param name="walk">遍历上下文</param>
    void    collectMesh(FE::FEMesh* mesh,MeshInfo& info,Walk& walk)
    {
        STATS::ProjectStatsResult&  result  =   walk._result;

        uint64_t    vertexCount =   0;
        STATS::Text layout;
        uint32_t    stride      =   0;
        collectVertexLayout(mesh, vertexCount, layout, stride);

        /// 顶点格式分布
        auto    itr =   walk._formatIndex.find(layout);
        if (itr == walk._formatIndex.end())
        {
            walk._formatIndex[layout]   =   result._vertexFormats.size();
            STATS::VertexFormatRecord   record;
            record._layout  =   layout;
            record._stride  =   stride;
            record._count   =   1;
            result._vertexFormats.push_back(record);
        }
        else
        {
            result._vertexFormats[itr->second]._count    +=  1;
        }

        uint64_t    faceCount   =   0;
        uint64_t    indexBytes  =   0;
        for (auto& primitive : mesh->primitives())
        {
            if (!primitive)
                continue;
            uint64_t    elementCount    =   0;
            switch (primitive->type())
            {
            case FE::DRAW_ARRAY:
                {
                    const   FE::FEDrawArray*    array   =   static_cast<const FE::FEDrawArray*>(primitive.get());
                    elementCount    =   array->count();
                }
                break;
            case FE::DRAW_ELEMENT_UINT8:
                {
                    const   FE::FEDrawElementUint8*  element =   static_cast<const FE::FEDrawElementUint8*>(primitive.get());
                    elementCount    =   element->count();
                    indexBytes      +=  elementCount * 1;
                }
                break;
            case FE::DRAW_ELEMENT_UINT16:
                {
                    const   FE::FEDrawElementUint16* element =   static_cast<const FE::FEDrawElementUint16*>(primitive.get());
                    elementCount    =   element->count();
                    indexBytes      +=  elementCount * 2;
                }
                break;
            case FE::DRAW_ELEMENT_UINT32:
                {
                    const   FE::FEDrawElementUint32* element =   static_cast<const FE::FEDrawElementUint32*>(primitive.get());
                    elementCount    =   element->count();
                    indexBytes      +=  elementCount * 4;
                }
                break;
            default:
                break;
            }

            switch (primitive->primitive())
            {
            case FE::PRI_TRIANGLES:
                faceCount   +=  elementCount / 3;
                result._trianglePrimitiveCount  +=  1;
                break;
            case FE::PRI_TRIANGLE_STRIP:
            case FE::PRI_TRIANGLE_FAN:
                if (elementCount > 2)
                    faceCount   +=  elementCount - 2;
                result._trianglePrimitiveCount  +=  1;
                break;
            case FE::PRI_LINES:
                result._linePrimitiveCount  +=  elementCount / 2;
                break;
            case FE::PRI_LINE_STRIP:
                if (elementCount > 1)
                    result._linePrimitiveCount  +=  elementCount - 1;
                break;
            case FE::PRI_POINTS:
                result._pointPrimitiveCount +=  elementCount;
                break;
            default:
                break;
            }
        }

        /// 类型分布:参数化几何体按引擎类名归类,普通网格统一归类为三角网格
        FE::FEGeometry* geometry    =   mesh->geometry();
        STATS::Text     typeName;
        STATS::Text     alias;
        bool            parametric  =   false;
        if (geometry != nullptr)
        {
            parametric  =   true;
            typeName    =   geometry->className();
            result._parametricCount +=  1;
        }
        else
        {
            typeName    =   "FEMesh";
            alias       =   "三角网格";
            result._nonParametricCount  +=  1;
        }
        auto    geoItr  =   walk._geometryIndex.find(typeName);
        if (geoItr == walk._geometryIndex.end())
        {
            walk._geometryIndex[typeName]   =   result._geometryTypes.size();
            STATS::GeometryTypeRecord   record;
            record._name        =   typeName;
            record._alias       =   alias;
            record._parametric  =   parametric;
            record._count       =   1;
            result._geometryTypes.push_back(record);
        }
        else
        {
            result._geometryTypes[geoItr->second]._count    +=  1;
        }

        result._vertexCount         +=  vertexCount;
        result._faceCount           +=  faceCount;
        result._indexBytesActual    +=  indexBytes;
        result._vertexStrideSum     +=  vertexCount * stride;

        /// 面数区间按左闭右开归档,最后一档为 5000 以上(含 5000)
        size_t  rangeIndex  =   size_t(faceCount / kFaceRangeWidth);
        if (rangeIndex >= kFaceRangeCount)
            rangeIndex  =   kFaceRangeCount - 1;
        STATS::FaceRangeRecord& range   =   result._faceRanges[rangeIndex];
        if (parametric)
            range._parametric   +=  1;
        else
            range._nonParametric    +=  1;

        /// 仅非参数化几何体进入异常明细,面数或顶点数任一严格大于阈值即可
        if (!parametric &&
            (faceCount > STATS::kLargeMeshThreshold || vertexCount > STATS::kLargeMeshThreshold))
        {
            STATS::LargeMeshRecord  record;
            record._name        =   mesh->objectId().toString();
            record._faces       =   faceCount;
            record._vertices    =   vertexCount;
            info._warningIndex  =   result._largeMeshes.size();
            result._largeMeshes.push_back(std::move(record));
        }
    }

    /// <summary>
    /// 统计材质绑定的纹理
    /// </summary>
    /// <param name="material">待统计的材质</param>
    /// <param name="walk">遍历上下文</param>
    void    collectMaterial(FE::FEMaterial* material,Walk& walk)
    {
        STATS::ProjectStatsResult&  result  =   walk._result;
        if (!walk._materials.insert(material).second)
            return;
        result._materialCount   +=  1;

        /// 材质绑定表为受保护数据,按材质类型通过公开访问器取贴图
        FE::TexPtrs textures;
        FE::FEMaterialPBR*      pbr =   dynamic_cast<FE::FEMaterialPBR*>(material);
        if (pbr != nullptr)
        {
            textures    =
            {
                pbr->baseColorMap(),
                pbr->metallicRoughnessMap(),
                pbr->normalMap(),
                pbr->occlusionMap(),
                pbr->emissiveMap(),
                pbr->iriThicknessMap(),
                pbr->environmentMap(),
                pbr->irradianceMap(),
            };
        }
        else if (FE::FEMaterialTexture* textureMaterial = dynamic_cast<FE::FEMaterialTexture*>(material))
        {
            textures.push_back(textureMaterial->texture());
        }
        for (auto& texPtr : textures)
        {
            FE::FETexture*  texture =   texPtr.get();
            if (texture == nullptr)
                continue;
            if (!walk._textures.insert(texture).second)
                continue;
            /// 没有来源数据的纹理是设备默认纹理,不计入工程资源
            FE::Object  source  =   texture->source();
            if (!source)
                continue;

            STATS::TextureRecord    record;
            FE::FEFileBuffer*       fileBuffer  =   source->cast<FE::FEFileBuffer>();
            if (fileBuffer != nullptr)
                record._name    =   fileBuffer->fileName();
            if (record._name.empty())
                record._name    =   "内嵌纹理 #" + std::to_string(result._textures.size() + 1);
            record._format  =   FE::FEFormatHelper::enumName(texture->format());
            record._width   =   texture->width();
            record._height  =   texture->height();
            record._mipmaps =   texture->mips();
            if (texture->isCube())
                record._type    =   "CUBE";
            else if (texture->layers() > 1)
                record._type    =   "2D-Array";
            else
                record._type    =   "2D";
            result._textures.push_back(record);
        }
    }

    /// <summary>
    /// 统计单个动画组件及其轨道与关键帧
    /// </summary>
    /// <param name="node">动画所属节点</param>
    /// <param name="animation">动画组件</param>
    /// <param name="walk">遍历上下文</param>
    void    collectAnimation(FE::FENode* node,FE::FEAnimation* animation,Walk& walk)
    {
        STATS::ProjectStatsResult&  result  =   walk._result;
        STATS::AnimationSummary&    summary =   result._animation;

        summary._animationCount +=  1;
        if (!animation->isEnable())
            summary._disabledAnimationCount +=  1;
        if (walk._animatedNodes.insert(node).second)
            summary._animatedNodes  +=  1;

        STATS::AnimationRecord  record;
        const   char*           nodeName    =   node->name();
        record._node    =   (nodeName != nullptr) ? nodeName : "";
        record._name    =   animation->name();
        record._enabled =   animation->isEnable();

        FE::AnimClip    clip    =   animation->clip();
        if (clip)
        {
            if (walk._clips.insert(clip.get()).second)
                summary._clipCount  +=  1;

            for (auto& track : clip->tracks())
            {
                if (!track)
                    continue;
                ++ record._tracks;
                summary._trackCount +=  1;

                FE::RealsObject times   =   track->times();
                uint64_t        keys    =   times ? times->values().size() : 0;
                record._keys        +=  keys;
                summary._keyframeCount  +=  keys;

                /// 共享时间轴只统计一次,避免时间数组重复计费
                if (times && walk._timeArrays.insert(times.get()).second)
                    summary._bytes  +=  keys * sizeof(FE::real);
                summary._bytes  +=  valuesBytes(track->values());

                STATS::Text property    =   STATS::propertyName(track->propertyIndex());
                STATS::Text valueType   =   STATS::valueTypeName(uint32_t(track->values().index()));
                STATS::Text key         =   property + " / " + valueType;
                auto        itr         =   walk._trackIndex.find(key);
                if (itr == walk._trackIndex.end())
                {
                    walk._trackIndex[key]   =   summary._trackTypes.size();
                    STATS::AnimationTrackRecord typeRecord;
                    typeRecord._property    =   property;
                    typeRecord._valueType   =   valueType;
                    typeRecord._tracks      =   1;
                    typeRecord._keys        =   keys;
                    summary._trackTypes.push_back(typeRecord);
                }
                else
                {
                    STATS::AnimationTrackRecord&    typeRecord  =   summary._trackTypes[itr->second];
                    typeRecord._tracks  +=  1;
                    typeRecord._keys    +=  keys;
                }
            }
        }

        const   FE::real2   range   =   animation->range();
        record._start   =   range.x;
        record._end     =   range.y;
        if (record._keys > 0 || record._tracks > 0)
        {
            if (summary._animationCount == 1)
            {
                summary._start  =   record._start;
                summary._end    =   record._end;
            }
            else
            {
                summary._start  =   std::min<double>(summary._start, record._start);
                summary._end    =   std::max<double>(summary._end,   record._end);
            }
        }
        if (record._tracks == 0 || record._keys == 0)
            summary._emptyAnimationCount    +=  1;

        summary._animations.push_back(record);
    }

    /// <summary>
    /// 递归遍历节点树,统计节点、网格、材质与动画
    /// </summary>
    /// <param name="node">当前节点</param>
    /// <param name="walk">遍历上下文</param>
    /// <param name="depth">当前递归深度</param>
    void    visitNode(FE::FENode* node,Walk& walk,int depth)
    {
        if (node == nullptr)
            return;
        if (depth > kMaxNodeDepth)
        {
            if (walk._result._warning.empty())
                walk._result._warning   =   "节点层级超过上限,后续节点已被跳过";
            return;
        }
        STATS::ProjectStatsResult&  result  =   walk._result;
        result._nodeCount   +=  1;

        /// 路径包含当前节点,空名称用占位文本保证路径段数可辨
        const   char*   rawName =   node->name();
        STATS::Text     nodeName    =   (rawName != nullptr && rawName[0] != '\0') ? rawName : "<未命名节点>";
        walk._nodePath.push_back(nodeName);

        FE::Mesh    mesh    =   node->mesh();
        if (mesh != nullptr)
        {
            result._meshRefCount    +=  1;
            auto    meshItr =   walk._meshes.find(mesh.get());
            if (meshItr == walk._meshes.end())
            {
                result._meshCount   +=  1;
                MeshInfo    info;
                meshItr =   walk._meshes.emplace(mesh.get(), std::move(info)).first;
                collectMesh(mesh.get(), meshItr->second, walk);
            }
            MeshInfo&   info    =   meshItr->second;
            if (info._warningIndex != SIZE_MAX)
            {
                if (info._reportedPaths.insert(walk._nodePath).second)
                {
                    result._largeMeshes[info._warningIndex]._nodePaths.push_back(currentNodePath(walk));
                }
            }
        }

        FE::Material    material    =   node->material();
        if (material != nullptr)
        {
            result._materialRefCount    +=  1;
            collectMaterial(material.get(), walk);
        }

        /// 统计节点上所有 FEComponent 派生对象,组件类型由 className() 动态获取
        for (auto& component : node->components())
        {
            if (!component)
                continue;
            result._componentCount  +=  1;
            const   char*   typeName    =   component->className();
            STATS::Text     componentType   =   (typeName != nullptr) ? typeName : "未知组件";
            auto            componentItr    =   walk._componentIndex.find(componentType);
            if (componentItr == walk._componentIndex.end())
            {
                walk._componentIndex[componentType] =   result._componentTypes.size();
                STATS::ComponentTypeRecord  record;
                record._name    =   componentType;
                record._count   =   1;
                result._componentTypes.push_back(record);
            }
            else
            {
                result._componentTypes[componentItr->second]._count   +=  1;
            }
        }

        auto    animations  =   node->objects<FE::FEAnimation>();
        for (FE::FEAnimation* animation : animations)
            collectAnimation(node, animation, walk);

        for (auto& child : node->children())
        {
            if (!child)
                continue;
            visitNode(child->cast<FE::FENode>(), walk, depth + 1);
        }
        walk._nodePath.pop_back();
    }

    /// <summary>
    /// 输出统计表的排序规则:数量降序,名称升序
    /// </summary>
    /// <param name="left">左值</param>
    /// <param name="right">右值</param>
    /// <returns>true 表示左值排在前面</returns>
    template<class T>
    bool    countGreater(const T& left,const T& right)
    {
        if (left._count != right._count)
            return  left._count > right._count;
        return  left._name < right._name;
    }
}

namespace   STATS
{
    bool    parseFepj(FE::FEContext& ctx,const Text& fileName,ProjectStatsResult& result)
    {
        result  =   ProjectStatsResult();
        result._filePath    =   displayPath(fileName);

        std::error_code ec;
        result._fileSize    =   (uint64_t)std::filesystem::file_size(std::filesystem::path(fileName), ec);
        if (ec)
            result._fileSize    =   0;
        result._fileTime    =   fileModifiedText(fileName);
        result._fileFormat  =   "由工程文件(.fepj)嵌入对象统计";

        uint64_t    headerNodeCnt   =   0;
        if (!readHeader(fileName, result, headerNodeCnt))
            return  false;

        const   auto    beginTime   =   std::chrono::steady_clock::now();

        FESilentFepjReader  reader(ctx);
        FE::Objects         objects =   reader.readFiles({fileName});
        if (objects.empty())
        {
            result._error   =   "文件没有可用的入口对象";
            return  false;
        }

        Walk    walk(result);
        result._faceRanges.reserve(kFaceRangeCount);
        for (size_t index = 0; index < kFaceRangeCount; ++index)
        {
            STATS::FaceRangeRecord  range;
            range._minFaces =   index * kFaceRangeWidth;
            if (index + 1 < kFaceRangeCount)
            {
                range._maxFaces =   (index + 1) * kFaceRangeWidth;
                if (index == 0)
                    range._label    =   "<1000";
                else
                    range._label    =   std::to_string(range._minFaces) + "-" +
                                        std::to_string(range._maxFaces);
            }
            else
            {
                range._maxFaces =   0;
                range._label    =   "5000以上";
            }
            result._faceRanges.push_back(range);
        }
        result._rootCount   =   objects.size();
        for (auto& object : objects)
        {
            if (!object)
                continue;
            visitNode(object->cast<FE::FENode>(), walk, 0);
        }

        /// 释放对象要在渲染设备销毁之前完成
        objects.clear();

        result._parseSeconds    =   std::chrono::duration<double>(std::chrono::steady_clock::now() - beginTime).count();

        if (headerNodeCnt > 0 && headerNodeCnt != result._nodeCount && result._warning.empty())
        {
            char    szBuf[256]  =   {0};
            sprintf(szBuf, "文件头记录 %llu 个节点,实际遍历 %llu 个(可能存在共享节点或空节点)",
                    (unsigned long long)headerNodeCnt,
                    (unsigned long long)result._nodeCount);
            result._warning =   szBuf;
        }

        /// 异常网格按规模降序,同规模按名称升序;引用路径按字典序稳定排列
        for (auto& record : result._largeMeshes)
            std::sort(record._nodePaths.begin(), record._nodePaths.end());
        std::sort(result._largeMeshes.begin(), result._largeMeshes.end(),
                  [](const STATS::LargeMeshRecord& left, const STATS::LargeMeshRecord& right)
        {
            const   uint64_t    leftSize    =   std::max(left._faces, left._vertices);
            const   uint64_t    rightSize   =   std::max(right._faces, right._vertices);
            if (leftSize != rightSize)
                return  leftSize > rightSize;
            return  left._name < right._name;
        });

        /// 排序:数量降序
        std::sort(result._geometryTypes.begin(), result._geometryTypes.end(), countGreater<GeometryTypeRecord>);
        std::sort(result._componentTypes.begin(), result._componentTypes.end(), countGreater<ComponentTypeRecord>);
        std::sort(result._vertexFormats.begin(), result._vertexFormats.end(),
                  [](const VertexFormatRecord& left, const VertexFormatRecord& right)
        {
            if (left._count != right._count)
                return  left._count > right._count;
            return  left._layout < right._layout;
        });
        std::sort(result._textures.begin(), result._textures.end(), [](const TextureRecord& left, const TextureRecord& right)
        {
            return  left._name < right._name;
        });
        std::sort(result._animation._trackTypes.begin(), result._animation._trackTypes.end(),
                  [](const AnimationTrackRecord& left, const AnimationTrackRecord& right)
        {
            if (left._keys != right._keys)
                return  left._keys > right._keys;
            return  left._property < right._property;
        });
        std::sort(result._animation._animations.begin(), result._animation._animations.end(),
                  [](const AnimationRecord& left, const AnimationRecord& right)
        {
            if (left._keys != right._keys)
                return  left._keys > right._keys;
            return  left._name < right._name;
        });
        if (result._animation._animations.size() > kMaxAnimations)
            result._animation._animations.resize(kMaxAnimations);

        computeRuntimeEstimate(result);
        result._ok  =   true;
        return  true;
    }
}
