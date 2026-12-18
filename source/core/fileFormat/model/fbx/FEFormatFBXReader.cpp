#include    "../../../../inc/fileFormat/model/fbx/FEFormatFBXReader.hpp"
#include    "../../../../inc/FEReaderHelper.hpp"

#include    <algorithm>
#include    <cmath>
#include    <cstring>
#include    <filesystem>
#include    <map>
#include    <set>
#include    <glm/gtx/matrix_decompose.hpp>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// FBX 时间单位:每秒的 tick 数
        /// </summary>
        constexpr double FbxTicksPerSecond  =   46186158000.0;
        /// <summary>
        /// 角度转弧度
        /// </summary>
        constexpr double FbxDegToRad        =   3.14159265358979323846 / 180.0;
        /// <summary>
        /// 每个顶点保留的最大骨骼影响数
        /// </summary>
        constexpr size_t MaxBoneInfluences  =   4;
        /// <summary>
        /// FBX 对象 ID 集合
        /// </summary>
        using   FbxIdSet        =   std::unordered_set<int64>;
        /// <summary>
        /// 三分量通道名称数组
        /// </summary>
        using   AxisNames       =   std::array<const char*,3>;

        /// <summary>
        /// 安全读取 double 数组节点
        /// </summary>
        /// <param name="node">数组节点</param>
        /// <returns>转换后的数值</returns>
        FEFbxDoubles    doublesOf(const FEFbxNode* node)
        {
            if (node == nullptr || node->_properties.empty())
                return  {};
            return  node->_properties[0].toDoubles();
        }

        /// <summary>
        /// 安全读取 int64 数组节点
        /// </summary>
        /// <param name="node">数组节点</param>
        /// <returns>转换后的整数</returns>
        FEFbxInt64s intsOf(const FEFbxNode* node)
        {
            if (node == nullptr || node->_properties.empty())
                return  {};
            return  node->_properties[0].toInt64s();
        }

        /// <summary>
        /// 读取对象名称并去掉 FBX 名称后的 \0\1Class 标记
        /// </summary>
        /// <param name="value">原始名称</param>
        /// <returns>纯对象名称</returns>
        String  cleanName(String value)
        {
            const   size_t  marker  =   value.find('\0');
            if (marker != String::npos)
                value.resize(marker);
            return  value;
        }

        /// <summary>
        /// 从 FBX 矩阵数组构造 double 矩阵。FBX 与引擎均为列主序,
        /// 平移位于 data[12..14],因此不转置。
        /// </summary>
        /// <param name="values">16 个 double</param>
        /// <returns>矩阵;数量不足时为单位矩阵</returns>
        dmat4   matrixOf(const FEFbxDoubles& values)
        {
            dmat4   result(1.0);
            if (values.size() >= 16)
                std::memcpy(&result[0][0],values.data(),sizeof(double) * 16);
            return  result;
        }

        /// <summary>
        /// 按 X/Y/Z 顺序构造欧拉旋转矩阵
        /// </summary>
        /// <param name="degrees">角度(度)</param>
        /// <returns>旋转矩阵</returns>
        dmat4   rotationXyz(const tvec3<double>& degrees)
        {
            const   double  x   =   degrees.x * FbxDegToRad;
            const   double  y   =   degrees.y * FbxDegToRad;
            const   double  z   =   degrees.z * FbxDegToRad;
            return  glm::eulerAngleZ(z) * glm::eulerAngleY(y) * glm::eulerAngleX(x);
        }

        /// <summary>
        /// 按 FBX RotationOrder 构造欧拉矩阵
        /// </summary>
        /// <param name="order">FBX 旋转顺序枚举</param>
        /// <param name="degrees">角度(度)</param>
        /// <returns>旋转矩阵</returns>
        dmat4   rotationByOrder(int64 order,const tvec3<double>& degrees)
        {
            const   double  x   =   degrees.x * FbxDegToRad;
            const   double  y   =   degrees.y * FbxDegToRad;
            const   double  z   =   degrees.z * FbxDegToRad;
            switch (order)
            {
            case 0:     return  glm::eulerAngleZ(z) * glm::eulerAngleY(y) * glm::eulerAngleX(x);
            case 1:     return  glm::eulerAngleY(y) * glm::eulerAngleZ(z) * glm::eulerAngleX(x);
            case 2:     return  glm::eulerAngleZ(z) * glm::eulerAngleX(x) * glm::eulerAngleY(y);
            case 3:     return  glm::eulerAngleX(x) * glm::eulerAngleY(y) * glm::eulerAngleZ(z);
            case 4:     return  glm::eulerAngleX(x) * glm::eulerAngleZ(z) * glm::eulerAngleY(y);
            case 5:     return  glm::eulerAngleY(y) * glm::eulerAngleX(x) * glm::eulerAngleZ(z);
            default:    return  glm::eulerAngleZ(z) * glm::eulerAngleY(y) * glm::eulerAngleX(x);
            }
        }

        /// <summary>
        /// 构造平移矩阵
        /// </summary>
        /// <param name="translation">平移</param>
        /// <returns>矩阵</returns>
        dmat4   translate(const tvec3<double>& translation)
        {
            return  glm::translate(dmat4(1.0),translation);
        }

        /// <summary>
        /// 构造缩放矩阵
        /// </summary>
        /// <param name="scale">缩放</param>
        /// <returns>矩阵</returns>
        dmat4   scalingMatrix(const tvec3<double>& scale)
        {
            return  glm::scale(dmat4(1.0),scale);
        }

        /// <summary>
        /// 矩阵转 real 矩阵
        /// </summary>
        /// <param name="value">double 矩阵</param>
        /// <returns>real 矩阵</returns>
        mat4r   toReal(const dmat4& value)
        {
            return  mat4r(value);
        }

        /// <summary>
        /// 归一化四元数并固定符号,便于连续关键帧插值
        /// </summary>
        /// <param name="value">输入四元数</param>
        /// <returns>单位四元数</returns>
        quatr   normalized(quatr value)
        {
            const   real    length  =   FE::length(value);
            if (length <= real(1e-20))
                return  quatr(1,0,0,0);
            value   /=  length;
            return  value;
        }

    }

    /// <summary>
    /// 从磁盘依次读取 FBX 文件并转换为场景对象
    /// </summary>
    /// <param name="files">文件路径列表</param>
    /// <returns>成功解析的场景根对象</returns>
    Objects FEFormatFBXReader::readFiles(const Strings& files)
    {
        Objects result;
        _playbacks.clear();
        size_t  attempted   =   0;
        std::vector<ContentRoots>   contents;
        for (const auto& file : files)
        {
            FEReaderFile    reader(_ctx,file.c_str());
            if (!reader.isValid())
            {
                warn("open file failed: " + file);
                continue;
            }
            FEReaderHelper  helper(reader);
            Buffer          buffer  =   helper.read(_ctx);
            reader.close();
            if (buffer == nullptr)
                continue;
            ++attempted;

            Scene   scene;
            const   auto    path    =   std::filesystem::path(file);
            scene._directory        =   path.parent_path().string();
            FEFbxBinary     binary;
            if (!binary.parseDocument(scene._document,buffer->data(),buffer->length()))
            {
                warn(scene._document._error);
                continue;
            }
            ContentRoots    content;
            content._name           =   path.stem().string();
            content._roots          =   convert(scene,content._name);
            bool    hasGeometry     =   false;
            bool    hasAnimation    =   false;
            for (const auto& [objectId,object] : scene._objects)
            {
                (void)objectId;
                if (object._node == nullptr)
                    continue;
                if (object._node->_name == "Geometry")
                    hasGeometry     =   true;
                else if (object._node->_name == "AnimationStack")
                    hasAnimation    =   true;
            }
            content._animationOnly  =   hasAnimation && !hasGeometry;
            contents.push_back(std::move(content));
        }

        result  =   assembleResults(contents);
        setProgress(real(1));
        if (attempted > 0 && result.empty())
            setCode(-1);
        return  result;
    }

    /// <summary>
    /// 从内存缓冲区依次读取 FBX 数据并转换为场景对象
    /// </summary>
    /// <param name="buffers">FBX 字节缓冲区列表</param>
    /// <returns>成功解析的场景根对象</returns>
    Objects FEFormatFBXReader::readBuffers(const Buffers& buffers)
    {
        Objects result;
        _playbacks.clear();
        size_t  attempted   =   0;
        std::vector<ContentRoots>   contents;
        for (const auto& buffer : buffers)
        {
            ++attempted;
            if (buffer == nullptr || buffer->length() == 0)
                continue;
            Scene   scene;
            FEFbxBinary     binary;
            if (!binary.parseDocument(scene._document,buffer->data(),buffer->length()))
            {
                warn(scene._document._error);
                continue;
            }
            ContentRoots    content;
            content._name   =   "fbx";
            content._roots  =   convert(scene,content._name);
            bool    hasGeometry     =   false;
            bool    hasAnimation    =   false;
            for (const auto& [objectId,object] : scene._objects)
            {
                (void)objectId;
                if (object._node == nullptr)
                    continue;
                if (object._node->_name == "Geometry")
                    hasGeometry     =   true;
                else if (object._node->_name == "AnimationStack")
                    hasAnimation    =   true;
            }
            content._animationOnly  =   hasAnimation && !hasGeometry;
            contents.push_back(std::move(content));
        }

        result  =   assembleResults(contents);
        setProgress(real(1));
        if (attempted > 0 && result.empty())
            setCode(-1);
        return  result;
    }

    /// <summary>
    /// 建立 FBX 对象表和 OO/OP 连接索引
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <returns>true 表示存在 Objects 节点</returns>
    bool    FEFormatFBXReader::indexObjects(Scene& scene)
    {
        const   FEFbxNode*  objects =   nullptr;
        const   FEFbxNode*  connections =   nullptr;
        for (const auto& root : scene._document._roots)
        {
            if (root._name == "Objects")
                objects =   &root;
            else if (root._name == "Connections")
                connections =   &root;
        }
        if (objects == nullptr)
            return  false;

        for (const auto& node : objects->_children)
        {
            ObjectEntry entry;
            entry._id       =   node.int64At(0);
            entry._node     =   &node;
            entry._name     =   cleanName(node.stringAt(1));
            entry._subType  =   node.stringAt(2);
            if (entry._subType.empty() && node._properties.size() >= 3)
                entry._subType  =   node.stringAt(2);
            scene._objects[entry._id]   =   entry;
        }
        if (connections != nullptr)
        {
            for (const auto& connection : connections->_children)
            {
                if (connection._name != "C" || connection._properties.size() < 3)
                    continue;
                const   String  type    =   connection.stringAt(0);
                const   int64   child   =   connection.int64At(1);
                const   int64   parent  =   connection.int64At(2);
                ++_statistics._connections;
                if (type == "OO")
                {
                    scene._children[parent].push_back(child);
                    scene._parents[child].push_back(parent);
                }
                else if (type == "OP" && connection._properties.size() >= 4)
                {
                    const   String  property    =   connection.stringAt(3);
                    const   String  key         =   std::to_string(parent) + ":" + property;
                    scene._propertyChildren[key].push_back(child);
                    scene._propertyParents[child]   =   {parent,property};
                }
            }
        }
        _statistics._objects    =   scene._objects.size();
        return  true;
    }

    /// <summary>
    /// 查找 Properties70 中指定名称的属性节点
    /// </summary>
    /// <param name="node">对象节点</param>
    /// <param name="name">属性名</param>
    /// <returns>属性节点;不存在时返回 nullptr</returns>
    const FEFbxNode*    FEFormatFBXReader::findProperty(const FEFbxNode& node,const char* name) const
    {
        const   auto*   properties  =   node.find("Properties70");
        if (properties == nullptr)
            return  nullptr;
        for (const auto& property : properties->_children)
        {
            if (property.stringAt(0) == name)
                return  &property;
        }
        return  nullptr;
    }

    /// <summary>
    /// 读取 Properties70 中的数值属性
    /// </summary>
    /// <param name="node">对象节点</param>
    /// <param name="name">属性名</param>
    /// <param name="fallback">缺省值</param>
    /// <returns>找到的数值或缺省值</returns>
    double  FEFormatFBXReader::propertyNumber(const FEFbxNode& node,const char* name,double fallback) const
    {
        const   auto*   property    =   findProperty(node,name);
        if (property == nullptr)
            return  fallback;
        for (size_t i = 4; i < property->_properties.size(); ++i)
        {
            if (property->_properties[i].is<double>() || property->_properties[i].is<float>()
                || property->_properties[i].is<int32>() || property->_properties[i].is<int64>())
                return  property->_properties[i].asDouble();
        }
        return  fallback;
    }

    /// <summary>
    /// 读取 Properties70 中的三分量向量属性
    /// </summary>
    /// <param name="node">对象节点</param>
    /// <param name="name">属性名</param>
    /// <param name="fallback">缺省向量</param>
    /// <returns>读取到的向量或缺省值</returns>
    FEFormatFBXReader::FbxVec3  FEFormatFBXReader::propertyVector( const FEFbxNode& node
                                                                 , const char* name
                                                                 , const FbxVec3& fallback) const
    {
        const   auto*   property    =   findProperty(node,name);
        if (property == nullptr)
            return  fallback;
        FbxVec3 result  =   fallback;
        for (int i = 0; i < 3; ++i)
            result[i]   =   property->doubleAt(size_t(4 + i),fallback[i]);
        return  result;
    }

    /// <summary>
    /// 读取单位、向上轴和朝向设置并计算坐标修正矩阵
    /// </summary>
    /// <param name="scene">场景上下文</param>
    void    FEFormatFBXReader::parseGlobalSettings(Scene& scene)
    {
        for (const auto& root : scene._document._roots)
        {
            if (root._name != "GlobalSettings")
                continue;
            const   auto*   properties  =   root.find("Properties70");
            if (properties == nullptr)
                continue;
            for (const auto& property : properties->_children)
            {
                const   String  name    =   property.stringAt(0);
                const   double  value   =   property.doubleAt(4,0.0);
                if (name == "UpAxis")               scene._upAxis      =   int(value);
                else if (name == "UpAxisSign")      scene._upSign      =   value < 0 ? -1 : 1;
                else if (name == "FrontAxis")       scene._frontAxis   =   int(value);
                else if (name == "CoordAxis")       scene._coordAxis   =   int(value);
                else if (name == "UnitScaleFactor") scene._unitScale   =   value > 0.0 ? value * 0.01 : 1.0;
            }
        }
        /// 与参考导入器一致,统一转换到 3ds Max 的 Z-up 右手系。
        /// 轴编号:0=X、1=Y、2=Z;先把源 Up 转到 +Z,再按 Front/Coord 校正绕 Z 的朝向。
        if (scene._upAxis == 1)
            scene._axisTransform    =   rotationXyz(FbxVec3(90.0 * scene._upSign,0.0,0.0));
        else if (scene._upAxis == 0)
            scene._axisTransform    =   rotationByOrder(0,FbxVec3(0.0,90.0 * scene._upSign,0.0));
        else if (scene._upSign < 0)
            scene._axisTransform    =   rotationXyz(FbxVec3(180.0,0.0,0.0));
        else
            scene._axisTransform    =   dmat4(1.0);
    }

    /// <summary>
    /// 将已解析的 FBX 文档转换为引擎节点、网格、材质和动画
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="rootName">动画片段名前缀</param>
    /// <returns>场景根节点列表</returns>
    Nodes   FEFormatFBXReader::convert(Scene& scene,const String& rootName)
    {
        _statistics =   Statistics();
        _warnings.clear();
        _controlPointCounts.clear();
        _textureCache.clear();
        if (!indexObjects(scene))
        {
            warn("FBX has no Objects node");
            return  {};
        }
        parseGlobalSettings(scene);
        Nodes   roots   =   createNodes(scene);
        for (const auto& root : roots)
        {
            if (root == nullptr)
                continue;
            FENode* node    =   const_cast<FENode*>(root.get());
            node->updateTransform(0.0,true);
            /// 蒙皮网格的包围盒必须自底向上汇总后再交给调用方:
            /// 根节点(FBX_Axis)本身没有网格,不更新 AABB 时查看器会拿到空包围盒,
            /// 只能沿默认相机观察,模型看起来过大且被裁切。
            node->updateAabb(true);
        }
        createAnimations(scene,rootName);
        return  roots;
    }

    /// <summary>
    /// 创建全部模型节点、挂接几何并统一坐标系
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <returns>场景根模型列表</returns>
    Nodes   FEFormatFBXReader::createNodes(Scene& scene)
    {
        FbxIdSet    modelIds;
        for (const auto& [id,entry] : scene._objects)
        {
            if (entry._node->_name == "Model")
                modelIds.insert(id);
        }

        Nodes   roots;
        for (const auto id : modelIds)
        {
            const   auto    parentIt    =   scene._parents.find(id);
            int64           parentId    =   0;
            if (parentIt != scene._parents.end())
            {
                for (const auto candidate : parentIt->second)
                {
                    if (modelIds.find(candidate) != modelIds.end())
                    {
                        parentId    =   candidate;
                        break;
                    }
                }
            }
            if (parentId != 0 && modelIds.find(parentId) != modelIds.end())
                continue;
            Node    root    =   createNode(scene,id,nullptr);
            if (root != nullptr)
                roots.push_back(root);
        }

        /// 没有 OO 父连接的模型也必须保留,避免异常导出器导致整个对象丢失。
        for (const auto id : modelIds)
        {
            if (scene._nodes.find(id) != scene._nodes.end())
                continue;
            Node    root    =   createNode(scene,id,nullptr);
            if (root != nullptr)
                roots.push_back(root);
        }

        /// 所有 Model 必须先完成父子挂接,再处理 Geometry/Skin。
        /// 否则 attachSkin 可能把尚未递归创建的骨骼临时挂到根节点,之后缓存命中也无法回到真实父节点。
        for (const auto& root : roots)
            if (root != nullptr)
                const_cast<FENode*>(root.get())->updateTransform(0.0,true);
        IdList  geometryNodes;
        geometryNodes.reserve(scene._nodes.size());
        for (const auto& [id,node] : scene._nodes)
            geometryNodes.push_back(id);
        for (const int64 id : geometryNodes)
        {
            const   auto    nodeIt  =   scene._nodes.find(id);
            const   auto    objectIt=   scene._objects.find(id);
            if (nodeIt != scene._nodes.end() && objectIt != scene._objects.end() && nodeIt->second != nullptr)
                attachGeometry(scene,objectIt->second,nodeIt->second);
        }

        /// 所有顶层模型共用一个坐标容器,保证多根模型与骨骼处于同一空间。
        const   dmat4   axis    =   scene._axisTransform;
        if (axis != dmat4(1.0) && !roots.empty())
        {
            Node    wrapper =   new FENode(_ctx);
            wrapper->setName("FBX_Axis");
            FbxVec3 translation,scale,skew;
            tquat<double>   rotation;
            tvec4<double>   perspective;
            glm::decompose(axis,scale,rotation,translation,skew,perspective);
            wrapper->setLocalTranslation(real3(translation));
            wrapper->setLocalScaling(real3(scale));
            wrapper->setLocalRotation(quatr(rotation));
            for (const auto& root : roots)
                if (root != nullptr)
                    wrapper->addChild(const_cast<FENode*>(root.get()));
            roots.clear();
            roots.push_back(wrapper);
        }
        for (const auto& root : roots)
            if (root != nullptr)
                const_cast<FENode*>(root.get())->updateTransform(0.0,true);
        return  roots;
    }

    /// <summary>
    /// 递归创建或取得指定 FBX 模型对应的引擎节点
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="id">模型对象 ID</param>
    /// <param name="parent">父节点,可为空</param>
    /// <returns>引擎节点;对象无效时为空</returns>
    Node    FEFormatFBXReader::createNode(Scene& scene,int64 id,Node parent)
    {
        const   auto    existing    =   scene._nodes.find(id);
        if (existing != scene._nodes.end())
            return  existing->second;
        const   auto    objectIt    =   scene._objects.find(id);
        if (objectIt == scene._objects.end() || objectIt->second._node->_name != "Model")
            return  nullptr;

        const   ObjectEntry&    entry   =   objectIt->second;
        Node    node    =   new FENode(_ctx);
        String  modelName   =   entry._name;
        const   auto*   geometryAttribute   =   entry._node->find("Geometry");
        if (modelName.empty() && geometryAttribute != nullptr)
            modelName   =   geometryAttribute->stringAt(0);
        if (modelName.empty())
            modelName   =   "Model_" + std::to_string(id);
        node->setName(modelName);
        if (parent != nullptr)
            parent->addChild(node.get());
        scene._nodes[id]    =   node;
        ++_statistics._nodes;

        applyNodeTransform(scene,entry,node);
        const   FbxVec3 geometricTranslation  =   propertyVector(*entry._node,"GeometricTranslation");
        const   FbxVec3 geometricRotation     =   propertyVector(*entry._node,"GeometricRotation");
        const   FbxVec3 geometricScale        =   propertyVector(*entry._node,"GeometricScaling",FbxVec3(1.0));
        const   dmat4   geometric =   translate(geometricTranslation * scene._unitScale)
                                    * rotationXyz(geometricRotation)
                                    * scalingMatrix(geometricScale);
        scene._geometricTransforms[id]  =   geometric;

        const   auto    childrenIt  =   scene._children.find(id);
        if (childrenIt != scene._children.end())
        {
            for (const auto childId : childrenIt->second)
            {
                const   auto    childIt =   scene._objects.find(childId);
                if (childIt != scene._objects.end() && childIt->second._node->_name == "Model")
                    createNode(scene,childId,node);
            }
        }
        return  node;
    }

    /// <summary>
    /// 按 FBX 旋转顺序、偏移、轴心和缩放公式计算局部矩阵
    /// </summary>
    /// <param name="entry">模型对象</param>
    /// <param name="translation">平移</param>
    /// <param name="rotationEuler">欧拉旋转角(度)</param>
    /// <param name="scale">缩放</param>
    /// <returns>FBX 约定的列主序局部矩阵</returns>
    dmat4   FEFormatFBXReader::evaluateLocalMatrix( const ObjectEntry& entry
                                                  , const FbxVec3& translation
                                                  , const FbxVec3& rotationEuler
                                                  , const FbxVec3& scale) const
    {
        const   FbxVec3 rotationOffset  =   propertyVector(*entry._node,"RotationOffset");
        const   FbxVec3 rotationPivot   =   propertyVector(*entry._node,"RotationPivot");
        const   FbxVec3 scaleOffset     =   propertyVector(*entry._node,"ScalingOffset");
        const   FbxVec3 scalePivot      =   propertyVector(*entry._node,"ScalingPivot");
        const   FbxVec3 preRotation     =   propertyVector(*entry._node,"PreRotation");
        const   FbxVec3 postRotation    =   propertyVector(*entry._node,"PostRotation");
        const   int64   rotationOrder   =   int64(propertyNumber(*entry._node,"RotationOrder",0));

        const   dmat4   r   =   rotationByOrder(rotationOrder,rotationEuler);
        const   dmat4   pre =   rotationXyz(preRotation);
        const   dmat4   post=   rotationXyz(postRotation);
        /// FBX 变换公式:
        /// T * ROffset * RPivot * Rpre * R * Rpost * RPivot^-1
        /// * SOffset * SPivot * S * SPivot^-1
        dmat4   result  =   translate(translation)
                        *   translate(rotationOffset)
                        *   translate(rotationPivot)
                        *   pre * r * post
                        *   translate(-rotationPivot)
                        *   translate(scaleOffset)
                        *   translate(scalePivot)
                        *   scalingMatrix(scale)
                        *   translate(-scalePivot);
        return  result;
    }

    /// <summary>
    /// 将 FBX 模型局部变换分解并写入引擎节点
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="entry">模型对象</param>
    /// <param name="node">目标节点</param>
    void    FEFormatFBXReader::applyNodeTransform(Scene& scene,const ObjectEntry& entry,Node node)
    {
        FbxVec3 translation =   propertyVector(*entry._node,"Lcl Translation");
        FbxVec3 rotation    =   propertyVector(*entry._node,"Lcl Rotation");
        FbxVec3 scaling     =   propertyVector(*entry._node,"Lcl Scaling",FbxVec3(1.0));
        translation *=  scene._unitScale;

        const   dmat4   matrix  =   evaluateLocalMatrix(entry,translation,rotation,scaling);
        FbxVec3 position,skew;
        FbxVec4 perspective;
        tquat<double>   orientation;
        glm::decompose(matrix,scaling,orientation,position,skew,perspective);
        node->setLocalTranslation(real3(position));
        node->setLocalScaling(real3(scaling));
        node->setLocalRotation(quatr(orientation));
    }

    /// <summary>
    /// 转换模型关联的几何、材质和蒙皮并挂接到节点
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="modelEntry">模型对象</param>
    /// <param name="node">目标节点</param>
    void    FEFormatFBXReader::attachGeometry(Scene& scene,const ObjectEntry& modelEntry,Node node)
    {
        const   auto    childrenIt  =   scene._children.find(modelEntry._id);
        if (childrenIt == scene._children.end())
            return;
        IdList  materialIds;
        for (const auto childId : childrenIt->second)
        {
            const   auto    matObject   =   scene._objects.find(childId);
            if (matObject != scene._objects.end() && matObject->second._node->_name == "Material")
                materialIds.push_back(childId);
        }
        for (const auto childId : childrenIt->second)
        {
            const   auto    geometryIt  =   scene._objects.find(childId);
            if (geometryIt == scene._objects.end() || geometryIt->second._node->_name != "Geometry")
                continue;
            auto    parts   =   createMesh(scene,geometryIt->second,modelEntry);
            for (size_t pi = 0; pi < parts.size(); ++pi)
            {
                Node    target  =   node;
                if (pi != 0 || parts.size() > 1)
                {
                    target  =   new FENode(_ctx);
                    target->setName(String(node->name()) + "_part_" + std::to_string(pi));
                    node->addChild(target.get());
                }
                target->setMesh(parts[pi]._mesh.get());
                const   int64   materialIndex   =   parts[pi]._materialIndex;
                int64   selectedMaterial=   -1;
                if (materialIndex >= 0 && size_t(materialIndex) < materialIds.size())
                    selectedMaterial    =   materialIds[size_t(materialIndex)];
                else if (!materialIds.empty())
                    selectedMaterial    =   materialIds.front();

                const   auto    countIt =   _controlPointCounts.find(childId);
                const   size_t  controlCount    =   countIt == _controlPointCounts.end() ? 0 : countIt->second;
                const   bool    skinned =   attachSkin( scene,childId,target,controlCount
                                                      , parts[pi]._controls,parts[pi]._controls.size());
                if (selectedMaterial >= 0)
                {
                    Material    mat =   material(scene,selectedMaterial);
                    if (skinned && _ctx.hasDevice())
                    {
                        auto    pbr =   mat ? mat->as<FEMaterialPBR>() : nullptr;
                        if (pbr != nullptr)
                        {
                            /// 每个蒙皮网格独立材质:FESkinSys 会在绘制前更新该材质的 SB_Skin。
                            /// 若共享 FBX 材质 ID,head/eye 等共材质网格会互相覆盖骨骼矩阵。
                            SharedPtr<FEMaterialPBR> skinMaterial = new FEMaterialPBR(*pbr);
                            skinMaterial->setPipelinePrefix("pbrSkin");
                            mat =   skinMaterial.get();
                        }
                    }
                    target->setMaterial(mat.get());
                }
            }
        }
    }

    /// <summary>
    /// 读取指定图层通道的映射、引用和值节点名称
    /// </summary>
    /// <param name="geometry">几何节点</param>
    /// <param name="type">通道类型节点名</param>
    /// <param name="valueName">值数组节点名</param>
    /// <param name="indexName">索引数组节点名</param>
    /// <returns>通道访问信息;不存在时节点指针为空</returns>
    FEFormatFBXReader::LayerChannel FEFormatFBXReader::findChannel( const FEFbxNode& geometry
                                                                   , const char* type
                                                                   , const char* valueName
                                                                   , const char* indexName) const
    {
        LayerChannel    channel;
        channel._valueName  =   valueName;
        channel._indexName  =   indexName;
        for (const auto& child : geometry._children)
        {
            if (child._name != type)
                continue;
            channel._node   =   &child;
            channel._mapping=   child.find("MappingInformationType")
                                ? child.find("MappingInformationType")->stringAt(0) : "";
            channel._reference  =   child.find("ReferenceInformationType")
                                    ? child.find("ReferenceInformationType")->stringAt(0) : "";
            return  channel;
        }
        return  channel;
    }

    /// <summary>
    /// 按材质组展开几何角顶点并创建引擎网格
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="entry">几何对象</param>
    /// <param name="modelEntry">提供几何补偿的模型对象</param>
    /// <returns>材质组网格部件列表</returns>
    FEFormatFBXReader::GeometryParts FEFormatFBXReader::createMesh( Scene& scene
                                                , const ObjectEntry& entry
                                                , const ObjectEntry& modelEntry)
    {
        const   auto    cacheKey    =   std::make_pair(modelEntry._id,entry._id);
        const   auto    cached  =   scene._meshes.find(cacheKey);
        if (cached != scene._meshes.end())
            return  cached->second;

        const   auto*   verticesNode    =   entry._node->find("Vertices");
        const   auto*   polygonsNode    =   entry._node->find("PolygonVertexIndex");
        if (verticesNode == nullptr || polygonsNode == nullptr)
            return  {};
        const   auto    controlPoints   =   doublesOf(verticesNode);
        const   auto    polygonIndices  =   intsOf(polygonsNode);
        if (controlPoints.size() < 3 || polygonIndices.empty())
            return  {};

        struct  Corner
        {
            /// <summary>
            /// 控制点索引
            /// </summary>
            uint32  _control    =   0;
            /// <summary>
            /// 原多边形角索引
            /// </summary>
            uint32  _corner     =   0;
            /// <summary>
            /// 所属多边形索引
            /// </summary>
            uint32  _polygon    =   0;
        };
        /// <summary>
        /// 多边形角列表
        /// </summary>
        using   Corners =   std::vector<Corner>;
        Corners corners;
        corners.reserve(polygonIndices.size());
        uint32  polygon =   0;
        uint32  corner  =   0;
        for (const int64 rawIndex : polygonIndices)
        {
            const   int64   control =   rawIndex < 0 ? (-rawIndex - 1) : rawIndex;
            if (control < 0 || size_t(control) * 3 + 2 >= controlPoints.size())
                return  {};
            corners.push_back({uint32(control),corner,polygon});
            ++corner;
            if (rawIndex < 0)
            {
                ++polygon;
                corner  =   0;
            }
        }
        if (corners.empty() || polygon == 0)
            return  {};

        const   LayerChannel    normals =   findChannel(*entry._node,"LayerElementNormal","Normals","NormalIndex");
        const   LayerChannel    uvs     =   findChannel(*entry._node,"LayerElementUV","UV","UVIndex");
        const   LayerChannel    colors  =   findChannel(*entry._node,"LayerElementColor","Colors","ColorIndex");
        const   LayerChannel    materials=  findChannel(*entry._node,"LayerElementMaterial","Materials","");
        const   auto    normalValues    =   doublesOf(normals._node ? normals._node->find(normals._valueName.c_str()) : nullptr);
        const   auto    uvValues        =   doublesOf(uvs._node ? uvs._node->find(uvs._valueName.c_str()) : nullptr);
        const   auto    colorValues     =   doublesOf(colors._node ? colors._node->find(colors._valueName.c_str()) : nullptr);
        const   auto    materialValues  =   intsOf(materials._node ? materials._node->find("Materials") : nullptr);
        const   auto    normalIndices   =   intsOf(normals._node ? normals._node->find("NormalIndex") : nullptr);
        const   auto    uvIndices       =   intsOf(uvs._node ? uvs._node->find("UVIndex") : nullptr);
        const   auto    colorIndices    =   intsOf(colors._node ? colors._node->find("ColorIndex") : nullptr);

        const   size_t  controlCount    =   controlPoints.size() / 3;
        _controlPointCounts[entry._id]  =   controlCount;
        const   dmat4   geometric   =   [&]()
        {
            const   auto    transformIt =   scene._geometricTransforms.find(modelEntry._id);
            return  transformIt == scene._geometricTransforms.end() ? dmat4(1.0) : transformIt->second;
        }();
        const   dmat3   normalTransform =   dmat3(transpose(inverse(geometric)));
        auto    mappedIndex =   [](const LayerChannel& channel,const FEFbxInt64s& indices
                                   , uint32 cornerIndex,uint32 controlIndex,uint32 polygonIndex,size_t valueCount) -> size_t
        {
            if (valueCount == 0)
                return  0;
            size_t  index   =   0;
            if (channel._mapping == "ByControlPoint")       index   =   controlIndex;
            else if (channel._mapping == "ByPolygon")      index   =   polygonIndex;
            else if (channel._mapping == "AllSame")       index   =   0;
            else                                            index   =   cornerIndex;
            if (channel._reference == "IndexToDirect" && !indices.empty())
                index   =   size_t(index) < indices.size() ? size_t(indices[index]) : 0;
            return  std::min(index,valueCount - 1);
        };

        struct  VertexKey
        {
            /// <summary>
            /// 顶点指纹的 9 个 32 位字
            /// </summary>
            using   Words   =   std::array<uint32,9>;

            /// <summary>
            /// 控制点、法线、UV 与颜色的按位指纹
            /// </summary>
            Words   _words  =   {};
            /// <summary>
            /// 比较两个顶点键
            /// </summary>
            /// <param name="other">另一个键</param>
            /// <returns>字典序比较结果</returns>
            bool    operator<(const VertexKey& other) const
            {
                return  std::lexicographical_compare(_words.begin(),_words.end(),
                                                      other._words.begin(),other._words.end());
            }
        };
        struct  GroupData
        {
            /// <summary>
            /// 顶点键到共享顶点索引的映射
            /// </summary>
            using   VertexMap   =   std::map<VertexKey,uint32>;

            /// <summary>
            /// 展开位置
            /// </summary>
            floats      _positions;
            /// <summary>
            /// 展开法线
            /// </summary>
            floats      _normals;
            /// <summary>
            /// 展开 UV
            /// </summary>
            floats      _uvs;
            /// <summary>
            /// 展开颜色
            /// </summary>
            Rgba8s      _colors;
            /// <summary>
            /// 三角索引
            /// </summary>
            uints       _indices;
            /// <summary>
            /// 顶点对应的源控制点索引,供蒙皮迁移
            /// </summary>
            uints       _controls;
            /// <summary>
            /// 角顶点到共享顶点的去重表
            /// </summary>
            VertexMap   _vertexMap;
            /// <summary>
            /// 源材质索引
            /// </summary>
            int64       _material  =   0;
        };
        /// <summary>
        /// 材质索引到材质组展开数据的映射
        /// </summary>
        using   GroupMap    =   std::map<int64,GroupData>;
        GroupMap    groups;
        for (const auto& source : corners)
        {
            int64   materialIndex   =   0;
            if (!materialValues.empty())
            {
                const   size_t  mi  =   materials._mapping == "ByPolygon"
                                    ? std::min<size_t>(source._polygon,materialValues.size() - 1) : 0;
                materialIndex   =   materialValues[mi];
            }
            GroupData&  group   =   groups[materialIndex];
            group._material =   materialIndex;
        }

        /// 每个材质组独立展开。先用临时多边形列表保存角,随后统一扇形三角化。
        struct  PolygonCorners
        {
            /// <summary>
            /// 多边形角索引列表
            /// </summary>
            using   CornerIndices   =   uint32s;

            /// <summary>
            /// 该面的角
            /// </summary>
            CornerIndices   _corners;
            /// <summary>
            /// 材质索引
            /// </summary>
            int64           _material   =   0;
        };
        /// <summary>
        /// 按多边形顺序排列的角列表
        /// </summary>
        using   PolygonList =   std::vector<PolygonCorners>;
        PolygonList polygons(polygon);
        for (const auto& source : corners)
            polygons[source._polygon]._corners.push_back(source._corner);
        for (size_t pi = 0; pi < polygons.size(); ++pi)
        {
            auto&   face    =   polygons[pi];
            const   auto&   first   =   corners[face._corners.empty() ? 0 : face._corners.front()];
            UNUSED(first);
            int64   materialIndex   =   0;
            if (!materialValues.empty())
            {
                const   size_t  mi  =   materials._mapping == "ByPolygon"
                                    ? std::min(pi,materialValues.size() - 1) : 0;
                materialIndex   =   materialValues[mi];
            }
            face._material  =   materialIndex;
        }

        /// 重新按多边形顺序定位全局角索引。
        size_t  cornerBase  =   0;
        for (const auto& face : polygons)
        {
            if (face._corners.size() < 3)
            {
                cornerBase +=   face._corners.size();
                continue;
            }
            GroupData&  group   =   groups[face._material];
            size_t      count   =   face._corners.size();
            uint32s     expanded(count);
            for (size_t k = 0; k < count; ++k)
            {
                const   uint32  globalCorner    =   uint32(cornerBase + k);
                const   Corner& source  =   corners[globalCorner];
                VertexKey   key;
                key._words[0]   =   source._control;
                size_t  word    =   1;
                const   auto    appendFloat    =   [&key,&word](float value)
                {
                    uint32  bits    =   0;
                    std::memcpy(&bits,&value,sizeof(bits));
                    key._words[word++]  =   bits;
                };
                if (!normalValues.empty())
                {
                    const   size_t  ni  =   mappedIndex(normals,normalIndices,globalCorner,source._control
                                                       ,source._polygon,normalValues.size() / 3) * 3;
                    appendFloat(float(normalValues[ni]));
                    appendFloat(float(normalValues[ni + 1]));
                    appendFloat(float(normalValues[ni + 2]));
                }
                if (!uvValues.empty())
                {
                    const   size_t  ui  =   mappedIndex(uvs,uvIndices,globalCorner,source._control
                                                       ,source._polygon,uvValues.size() / 2) * 2;
                    appendFloat(float(uvValues[ui]));
                    appendFloat(float(uvValues[ui + 1]));
                }
                if (!colorValues.empty())
                {
                    const   size_t  colorOffset =   mappedIndex(colors,colorIndices,globalCorner,source._control
                                                               ,source._polygon,colorValues.size() / 4) * 4;
                    const   uint8   r   =   uint8(std::clamp(colorValues[colorOffset],0.0,1.0) * 255.0);
                    const   uint8   g   =   uint8(std::clamp(colorValues[colorOffset + 1],0.0,1.0) * 255.0);
                    const   uint8   b   =   uint8(std::clamp(colorValues[colorOffset + 2],0.0,1.0) * 255.0);
                    const   uint8   a   =   uint8(std::clamp(colorValues[colorOffset + 3],0.0,1.0) * 255.0);
                    key._words[word++]  =   uint32(r) | (uint32(g) << 8) | (uint32(b) << 16) | (uint32(a) << 24);
                }
                const   auto    existingVertex =   group._vertexMap.find(key);
                if (existingVertex != group._vertexMap.end())
                {
                    expanded[k] =   existingVertex->second;
                    continue;
                }
                const   uint32  newVertex   =   uint32(group._controls.size());
                group._vertexMap.emplace(key,newVertex);
                expanded[k] =   newVertex;
                group._controls.push_back(source._control);
                FbxVec3 sourcePosition(controlPoints[source._control * 3]
                                      ,controlPoints[source._control * 3 + 1]
                                      ,controlPoints[source._control * 3 + 2]);
                sourcePosition  *=  scene._unitScale;
                const   FbxVec3 position    =   FbxVec3(geometric * FbxVec4(sourcePosition,1.0));
                group._positions.push_back(float(position.x));
                group._positions.push_back(float(position.y));
                group._positions.push_back(float(position.z));

                if (!normalValues.empty())
                {
                    const   size_t  ni  =   mappedIndex(normals,normalIndices,globalCorner,source._control
                                                       ,source._polygon,normalValues.size() / 3) * 3;
                    FbxVec3 normal(normalValues[ni],normalValues[ni + 1],normalValues[ni + 2]);
                    normal  =   glm::normalize(normalTransform * normal);
                    group._normals.push_back(float(normal.x));
                    group._normals.push_back(float(normal.y));
                    group._normals.push_back(float(normal.z));
                }
                if (!uvValues.empty())
                {
                    const   size_t  ui  =   mappedIndex(uvs,uvIndices,globalCorner,source._control
                                                       ,source._polygon,uvValues.size() / 2) * 2;
                    group._uvs.push_back(float(uvValues[ui]));
                    group._uvs.push_back(float(uvValues[ui + 1]));
                }
                if (!colorValues.empty())
                {
                    const   uint32  packed =   key._words[word - 1];
                    group._colors.push_back(Rgba8(uint8(packed),uint8(packed >> 8),
                                                  uint8(packed >> 16),uint8(packed >> 24)));
                }
            }
            for (size_t k = 1; k + 1 < count; ++k)
            {
                group._indices.push_back(expanded[0]);
                group._indices.push_back(expanded[k]);
                group._indices.push_back(expanded[k + 1]);
            }
            cornerBase +=   count;
            _statistics._triangles  +=  count - 2;
        }

        GeometryParts   result;
        for (auto& [materialIndex,group] : groups)
        {
            if (group._indices.empty())
                continue;
            Attrs   attrs;
            attrs.push_back(FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT));
            if (group._normals.size() == group._positions.size())
                attrs.push_back(FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT));
            if (group._uvs.size() == group._controls.size() * 2)
                attrs.push_back(FEAttribute(IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT));
            if (group._colors.size() == group._controls.size())
                attrs.push_back(FEAttribute(IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM));
            Mesh    mesh    =   FEMeshBuilder::makeMesh( _ctx,attrs,group._positions,group._normals
                                                       ,group._colors,group._uvs,group._indices);
            if (mesh == nullptr)
                continue;
            mesh->updateAabb();
            GeometryPart    part;
            part._mesh          =   mesh;
            part._controls      =   group._controls;
            part._materialIndex =   materialIndex;
            result.push_back(std::move(part));
            _statistics._vertices   +=  group._controls.size();
            ++_statistics._meshes;
        }
        scene._meshes[cacheKey]    =   result;
        UNUSED(controlCount);
        return  result;
    }

    /// <summary>
    /// 取得或创建指定 FBX 材质的引擎材质缓存
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="id">材质对象 ID</param>
    /// <returns>引擎材质;ID 无效时为空</returns>
    Material    FEFormatFBXReader::material(Scene& scene,int64 id)
    {
        const   auto    cached  =   scene._materials.find(id);
        if (cached != scene._materials.end())
            return  cached->second;
        const   auto    it  =   scene._objects.find(id);
        if (it == scene._objects.end() || it->second._node->_name != "Material")
            return  nullptr;
        Material    result  =   createMaterial(scene,id);
        scene._materials[id]    =   result;
        return  result;
    }

    /// <summary>
    /// 创建 FBX 材质并转换漫反射颜色和贴图连接
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="id">材质对象 ID</param>
    /// <returns>引擎材质;对象无效时为空</returns>
    Material    FEFormatFBXReader::createMaterial(Scene& scene,int64 id)
    {
        const   auto    it  =   scene._objects.find(id);
        if (it == scene._objects.end())
            return  {};
        const   ObjectEntry&    entry   =   it->second;
        Material    result;
        if (_ctx.hasDevice())
            result  =   new FEMaterialPBR(_ctx);
        else
            result  =   new FEMaterial(_ctx);
        float4  diffuse(0.8f,0.8f,0.8f,1.0f);
        const   FbxVec3 color   =   propertyVector(*entry._node,"DiffuseColor",FbxVec3(0.8,0.8,0.8));
        diffuse.x   =   float(color.x);
        diffuse.y   =   float(color.y);
        diffuse.z   =   float(color.z);
        diffuse.w   =   float(1.0 - propertyNumber(*entry._node,"TransparencyFactor",0.0));
        if (_ctx.hasDevice())
        {
            auto    pbr =   result->as<FEMaterialPBR>();
            pbr->data()._value._diffuse     =   diffuse;
            pbr->data()._value._roughness   =   0.5f;
            pbr->data()._value._metallic    =   0.0f;
            pbr->data().update();
        }

        /// 3ds Max Physical Material 把漫反射贴图挂在 3dsMax|Parameters|base_color_map,
        /// 只匹配标准属性名会得到无贴图的灰色材质,因此一并尝试
        const   String  keys[]  =   { "DiffuseColor", "Diffuse", "BaseColor", "base_color"
                                    , "3dsMax|Parameters|base_color_map" };
        for (const auto& key : keys)
        {
            const   String  connectionKey  =   std::to_string(id) + ":" + key;
            const   auto    connected   =   scene._propertyChildren.find(connectionKey);
            if (connected == scene._propertyChildren.end())
                continue;
            for (const auto textureId : connected->second)
            {
                if (!_ctx.hasDevice())
                    break;
                TexPtr  texture =   createTexture(scene,textureId);
                if (texture != nullptr)
                {
                    result->as<FEMaterialPBR>()->setBaseColorMap(texture);
                    break;
                }
            }
        }
        return  result;
    }

    /// <summary>
    /// 将 FBX 贴图路径转换为当前文件目录下可访问的候选路径
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="path">FBX 中保存的路径</param>
    /// <returns>规范化后的绝对或相对候选路径</returns>
    String  FEFormatFBXReader::resolvePath(Scene& scene,String path) const
    {
        std::replace(path.begin(),path.end(),'\\','/');
        std::filesystem::path   source(path);
        std::error_code         error;
        if (source.is_absolute() && std::filesystem::exists(source,error))
            return  source.string();
        const   std::filesystem::path   base(scene._directory);
        const   auto    direct  =   base / source;
        if (std::filesystem::exists(direct,error))
            return  direct.string();
        /// 3ds Max 常保留完整源目录,但迁移后贴图与 FBX 放在同一目录。
        const   auto    fileName    =   source.filename();
        const   auto    nearby  =   base / fileName;
        if (std::filesystem::exists(nearby,error))
            return  nearby.string();
        /// 有些导出器把 Texture 目录写到了上一级,而资产实际位于 FBX 同级子目录。
        /// 仅在 FBX 所在目录内按文件名查找,不扫描盘符或其它资产目录。
        if (std::filesystem::is_directory(base,error))
        {
            std::error_code walkError;
            std::filesystem::recursive_directory_iterator it(
                base,std::filesystem::directory_options::skip_permission_denied,walkError);
            const   std::filesystem::recursive_directory_iterator end;
            while (!walkError && it != end)
            {
                if (it->is_regular_file(walkError) && it->path().filename() == fileName)
                    return  it->path().string();
                if (!walkError)
                    it.increment(walkError);
            }
        }
        return  direct.string();
    }

    /// <summary>
    /// 读取 Texture/Video 文件名并加载纹理,按对象 ID 缓存
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="textureId">Texture 对象 ID</param>
    /// <returns>纹理对象;文件缺失或加载失败时为空</returns>
    TexPtr  FEFormatFBXReader::createTexture(Scene& scene,int64 textureId)
    {
        const   auto    cached  =   _textureCache.find(textureId);
        if (cached != _textureCache.end())
            return  cached->second;

        const   auto    it  =   scene._objects.find(textureId);
        if (it == scene._objects.end())
            return  nullptr;
        const   FEFbxNode*  video   =   nullptr;
        for (const auto childId : scene._children[textureId])
        {
            const   auto    child   =   scene._objects.find(childId);
            if (child != scene._objects.end() && child->second._node->_name == "Video")
            {
                video   =   child->second._node;
                break;
            }
        }
        String  fileName;
        if (video != nullptr)
        {
            /// 7.x 导出器写成 Filename,旧导出器写成 FileName,两种都要识别
            const   FEFbxNode*  videoName   =   video->find("Filename");
            if (videoName == nullptr)
                videoName   =   video->find("FileName");
            if (videoName != nullptr)
                fileName    =   videoName->stringAt(0);
            /// 相对路径随资产一起迁移,优先于可能已失效的绝对路径
            if (const FEFbxNode* relative = video->find("RelativeFilename"))
            {
                const   String  value   =   relative->stringAt(0);
                if (!value.empty())
                    fileName    =   value;
            }
        }
        if (fileName.empty())
        {
            if (const FEFbxNode* textureName = it->second._node->find("FileName"))
                fileName    =   textureName->stringAt(0);
        }
        if (fileName.empty())
            return  nullptr;
        const   String  resolved    =   resolvePath(scene,fileName);
        TexPtr  texture =   _ctx.hasDevice() ? FETextureHelper::load(_ctx,resolved.c_str()) : nullptr;
        _textureCache[textureId]    =   texture;
        if (texture == nullptr)
            warn("texture load failed: " + resolved);
        return  texture;
    }

    /// <summary>
    /// 转换 Skin/Cluster、骨骼索引与权重并挂接蒙皮组件
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="geometryId">几何 ID</param>
    /// <param name="modelNode">使用该几何的模型节点</param>
    /// <param name="controlPointCount">几何控制点数量</param>
    /// <param name="cornerControlPoints">每个展开顶点的控制点索引</param>
    /// <param name="vertexCount">展开顶点数量</param>
    /// <param name="createComponent">是否向模型节点添加蒙皮组件</param>
    /// <returns>true 表示存在并成功处理 Skin</returns>
    bool    FEFormatFBXReader::attachSkin( Scene& scene
                                         , int64 geometryId
                                         , Node modelNode
                                         , size_t controlPointCount
                                         , const uints& cornerControlPoints
                                         , size_t vertexCount
                              , bool createComponent)
    {
        const   auto    childrenIt  =   scene._children.find(geometryId);
        if (childrenIt == scene._children.end())
            return  false;
        for (const auto deformerId : childrenIt->second)
        {
            const   auto    skinIt  =   scene._objects.find(deformerId);
            if (skinIt == scene._objects.end() || skinIt->second._subType != "Skin")
                continue;

            struct  ClusterData
            {
                /// <summary>
                /// 骨骼模型 ID
                /// </summary>
                int64       _boneId =   0;
                /// <summary>
                /// 控制点索引
                /// </summary>
                FEFbxInt64s _indices;
                /// <summary>
                /// 控制点权重
                /// </summary>
                FEFbxDoubles _weights;
                /// <summary>
                /// 文件记录的骨骼绑定全局矩阵
                /// </summary>
                dmat4       _link   =   dmat4(1.0);
            };
            /// <summary>
            /// 蒙皮簇数据列表
            /// </summary>
            using   Clusters    =   std::vector<ClusterData>;
            Clusters    clusters;
            const   auto    clusterChildren =   scene._children.find(deformerId);
            if (clusterChildren != scene._children.end())
            {
                for (const auto clusterId : clusterChildren->second)
                {
                    const   auto    clusterIt   =   scene._objects.find(clusterId);
                    if (clusterIt == scene._objects.end() || clusterIt->second._subType != "Cluster")
                        continue;
                    ClusterData data;
                    data._indices   =   intsOf(clusterIt->second._node->find("Indexes"));
                    data._weights   =   doublesOf(clusterIt->second._node->find("Weights"));
                    data._link      =   matrixOf(doublesOf(clusterIt->second._node->find("TransformLink")));
                    /// FBX 连接为 Bone(Model) -> Cluster,即骨骼是 Cluster 的子对象。
                    const   auto    boneChildren    =   scene._children.find(clusterId);
                    if (boneChildren != scene._children.end())
                    {
                        for (const auto boneId : boneChildren->second)
                        {
                            const   auto    boneObject  =   scene._objects.find(boneId);
                            if (boneObject != scene._objects.end() && boneObject->second._node->_name == "Model")
                            {
                                data._boneId    =   boneId;
                                break;
                            }
                        }
                    }
                    if (data._boneId != 0)
                    {
                        if (data._link == dmat4(1.0))
                            warn("Cluster missing TransformLink; using identity bind matrix");
                        clusters.push_back(std::move(data));
                    }
                }
            }
            if (clusters.empty())
                continue;

            /// <summary>
            /// 骨骼模型 ID 到骨骼索引的映射
            /// </summary>
            using   BoneIndexMap    =   std::unordered_map<int64,uint16>;
            Bones   bones;
            BoneIndexMap    boneIndices;
            modelNode->updateTransform(0.0,true);
            for (const auto& cluster : clusters)
                if (scene._nodes.find(cluster._boneId) != scene._nodes.end())
                    scene._nodes[cluster._boneId]->updateTransform(0.0,true);
            /// 此时 FBX_Axis 容器尚未创建,节点全局矩阵不含轴旋转,需与 link 一样左乘。
            const   dmat4   meshGlobal  =   scene._axisTransform * dmat4(modelNode->globalTransform());
            for (size_t bi = 0; bi < clusters.size(); ++bi)
            {
                const   int64   boneId  =   clusters[bi]._boneId;
                if (scene._nodes.find(boneId) == scene._nodes.end())
                    createNode(scene,boneId,nullptr);
                dmat4   link    =   clusters[bi]._link;
                link[3] *=  scene._unitScale;
                link    =   scene._axisTransform * link;
                /// Link 是文件中的绑定矩阵,不一定等于当前关节全局;
                /// 当前关节与 Link 不同所产生的差异正是源模型的绑定姿势矫正,不能强制为单位阵。
                bones.push_back({scene._nodes[boneId],mat4r(inverse(link) * meshGlobal)});
                boneIndices[boneId]    =   uint16(bi);
            }

            /// <summary>
            /// 每个控制点的骨骼影响列表
            /// </summary>
            using   ControlWeights  =   std::vector<SkinInfluence::Weights>;
            ControlWeights  controlWeights(controlPointCount);
            for (size_t bi = 0; bi < clusters.size(); ++bi)
            {
                const   auto&   cluster =   clusters[bi];
                const   size_t  count   =   std::min(cluster._indices.size(),cluster._weights.size());
                for (size_t k = 0; k < count; ++k)
                {
                    const   int64   control =   cluster._indices[k];
                    if (control >= 0 && size_t(control) < controlWeights.size() && cluster._weights[k] > 0.0)
                        controlWeights[control].push_back({uint16(bi),float(cluster._weights[k])});
                }
                ++_statistics._clusters;
            }

            uint16s jointIndices(vertexCount * 4,0);
            floats  jointWeights(vertexCount * 4,0.0f);
            for (size_t vi = 0; vi < vertexCount && vi < cornerControlPoints.size(); ++vi)
            {
                auto    influences  =   controlWeights[cornerControlPoints[vi]];
                std::sort(influences.begin(),influences.end(),[](const auto& a,const auto& b)
                {
                    return  a.second > b.second;
                });
                if (influences.size() > MaxBoneInfluences)
                    influences.resize(MaxBoneInfluences);
                float   sum =   0.0f;
                for (const auto& influence : influences)
                    sum +=  influence.second;
                if (sum <= 1e-8f)
                    continue;
                for (size_t k = 0; k < influences.size() && k < 4; ++k)
                {
                    jointIndices[vi * 4 + k]    =   influences[k].first;
                    jointWeights[vi * 4 + k]    =   influences[k].second / sum;
                }
            }

            /// 多材质组共享同一组骨骼;每个实际网格节点写入自己的角权重。
            auto    mesh    =   modelNode->mesh();
            if (mesh != nullptr)
            {
                auto&   joints  =   mesh->getOrCreate({IS_VERTEX_BONE_INDEX,FMT_R16G16B16A16_UINT});
                joints.setBuffer(jointIndices.data(),jointIndices.size() * sizeof(uint16));
                auto&   weights =   mesh->getOrCreate({IS_VERTEX_BONE_WEIGHT,FMT_R32G32B32A32_FLOAT});
                weights.setBuffer(jointWeights.data(),jointWeights.size() * sizeof(float));
            }
            SharedPtr<FESkinData>   skinData    =   new FESkinData(_ctx);
            skinData->setBones(bones);
            skinData->setWorldRotation(mat4r(1.0));
            scene._skins[deformerId]    =   skinData;
            if (createComponent)
            {
                SharedPtr<FESkin>       skin        =   new FESkin(_ctx);
                skin->setData(skinData);
                modelNode->addComponent(skin.get());
            }
            return  true;
        }
        return  false;
    }

    /// <summary>
    /// 读取动画曲线的时间、数值和插值标志
    /// </summary>
    /// <param name="curve">AnimationCurve 对象</param>
    /// <param name="times">输出秒制时间</param>
    /// <param name="values">输出原始曲线值</param>
    /// <param name="types">输出每段插值类型</param>
    /// <returns>读取到的关键帧数量</returns>
    size_t  FEFormatFBXReader::readCurveKeys( const ObjectEntry& curve
                                             , Reals& times
                                             , Reals& values
                                             , uint32s& types)
    {
        times.clear();
        values.clear();
        types.clear();
        const   auto*   timeNode    =   curve._node->find("KeyTime");
        const   auto*   valueNode   =   curve._node->find("KeyValueFloat");
        if (valueNode == nullptr)
            valueNode   =   curve._node->find("KeyValueDouble");
        if (timeNode == nullptr || valueNode == nullptr)
            return  0;
        const   auto    sourceTimes =   intsOf(timeNode);
        const   auto    sourceValues=   doublesOf(valueNode);
        const   auto    count       =   std::min(sourceTimes.size(),sourceValues.size());
        const   auto*   attrNode    =   curve._node->find("KeyAttrFlags");
        const   auto    flags       =   intsOf(attrNode);
        times.resize(count);
        values.resize(count);
        types.resize(count,0);
        for (size_t i = 0; i < count; ++i)
        {
            times[i]    =   real(double(sourceTimes[i]) / FbxTicksPerSecond);
            values[i]   =   real(sourceValues[i]);
            if (i < flags.size())
            {
                /// FBX AnimCurveDef:Constant=2,Linear=4,Cubic=8。
                if ((flags[i] & 0x00000002) != 0)       types[i]    =   2;
                else if ((flags[i] & 0x00000004) != 0)  types[i]    =   1;
                else                                    types[i]    =   0;
            }
        }
        return  count;
    }

    /// <summary>
    /// 在指定时间采样已缓存的动画曲线
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="curveId">动画曲线 ID</param>
    /// <param name="time">秒制采样时间</param>
    /// <returns>采样值;曲线不存在或无关键帧时为 0</returns>
    double  FEFormatFBXReader::sampleCurve(Scene& scene,int64 curveId,double time)
    {
        const   auto    cached  =   scene._curves.find(curveId);
        if (cached == scene._curves.end())
            return  0.0;
        const   auto&   times   =   cached->second._times;
        const   auto&   values  =   cached->second._values;
        const   auto&   types   =   cached->second._types;
        const   auto&   tangents=   cached->second._tangents;
        const   size_t  count   =   times.size();
        if (count == 0)
            return  0.0;
        if (time <= times.front())
            return  values.front();
        if (time >= times.back())
            return  values.back();
        const   auto    upper   =   std::upper_bound(times.begin(),times.end(),time);
        const   size_t  right   =   size_t(upper - times.begin());
        const   size_t  left    =   right - 1;
        if (types[left] == 2)
            return  values[left];
        const   double  duration=   std::max<double>(1e-12,times[right] - times[left]);
        const   double  t       =   std::clamp((time - times[left]) / duration,0.0,1.0);
        if (types[left] == 1)
            return  values[left] + (values[right] - values[left]) * t;

        /// KeyAttrDataFloat 每段通常为 4 个 float:右斜率/右权重/左斜率/左权重。
        /// 缺少可用切线时退化为 smoothstep,保持连续且不会产生直线外的跳变。
        if (tangents.size() >= count * 4)
        {
            const   double  outSlope    =   tangents[left * 4] * duration;
            const   double  inSlope     =   tangents[right * 4 + 2] * duration;
            const   double  t2  =   t * t;
            const   double  t3  =   t2 * t;
            const   double  h00 =   2 * t3 - 3 * t2 + 1;
            const   double  h10 =   t3 - 2 * t2 + t;
            const   double  h01 =   -2 * t3 + 3 * t2;
            const   double  h11 =   t3 - t2;
            return  h00 * values[left] + h10 * outSlope + h01 * values[right] + h11 * inSlope;
        }
        const   double  s   =   t * t * (3.0 - 2.0 * t);
        return  values[left] + (values[right] - values[left]) * s;
    }

    /// <summary>
    /// 合并独立动作并统一生成场景根对象与播放器
    /// </summary>
    Objects FEFormatFBXReader::assembleResults(const std::vector<ContentRoots>& contents)
    {
        struct PendingPlayback
        {
            Playback    _playback;
            bool        _animationOnly  =   false;
        };
        std::vector<PendingPlayback>    playbacks;
        Nodes   modelRoots;
        for (const auto& content : contents)
        {
            PendingPlayback pending;
            pending._playback       =   createPlayback(content._roots,content._name);
            pending._animationOnly  =   content._animationOnly;
            playbacks.push_back(std::move(pending));
            if (!content._animationOnly)
                modelRoots.insert(modelRoots.end(),content._roots.begin(),content._roots.end());
        }
        if (modelRoots.empty() && !contents.empty())
            modelRoots  =   contents.front()._roots;

        Objects result;
        for (const auto& content : contents)
            if (!content._animationOnly)
                for (const auto& root : content._roots)
                    result.emplace_back(const_cast<FENode*>(root.get()));

        size_t  contentIndex    =   0;
        for (const auto& content : contents)
        {
            if (content._animationOnly && !content._roots.empty())
            {
                if (!modelRoots.empty() && modelRoots != content._roots)
                {
                    Nodes   unmatched;
                    mergeActionNodes(content._roots,modelRoots,unmatched);
                    for (const auto& root : unmatched)
                        result.emplace_back(const_cast<FENode*>(root.get()));
                }
                else
                {
                    for (const auto& root : content._roots)
                        result.emplace_back(const_cast<FENode*>(root.get()));
                }
            }
            if (playbacks[contentIndex]._playback != nullptr)
                _playbacks.push_back(playbacks[contentIndex]._playback);
            ++contentIndex;
        }
        return  result;
    }

    /// <summary>
    /// 将动作文件中的同名动画迁移到模型骨骼
    /// </summary>
    size_t  FEFormatFBXReader::mergeActionNodes( const Nodes& actionRoots
                                                , const Nodes& modelRoots
                                                , Nodes& mergedRoots)
    {
        using   NamedNodeMap    =   std::unordered_map<String,Node>;
        NamedNodeMap    targets;
        Nodes           pending(modelRoots);
        while (!pending.empty())
        {
            Node    node    =   pending.back();
            pending.pop_back();
            if (node == nullptr)
                continue;
            const   String  name    =   node->name();
            if (!name.empty())
            {
                const   auto    found   =   targets.find(name);
                if (found == targets.end())
                    targets.emplace(name,node);
                else
                    found->second   =   nullptr;
            }
            for (const auto& child : node->children())
                pending.push_back(child);
        }

        size_t  merged  =   0;
        for (const auto& root : actionRoots)
        {
            if (root == nullptr)
                continue;
            size_t  unmatched   =   0;
            Nodes   stack   {root};
            while (!stack.empty())
            {
                Node    source  =   stack.back();
                stack.pop_back();
                if (source == nullptr)
                    continue;
                Components  animations;
                for (const auto& component : source->components())
                    if (component != nullptr && component->cast<FEAnimation>() != nullptr)
                        animations.push_back(component);
                if (!animations.empty())
                {
                    const   auto    target  =   targets.find(source->name());
                    Node    destination =   target == targets.end() ? nullptr : target->second;
                    if (destination == nullptr)
                    {
                        ++unmatched;
                        warn("animation target not found or ambiguous: " + String(source->name()));
                    }
                    else
                    {
                        /// 动画曲线使用各自动作文件的数值。文件单位或根缩放不同时,
                        /// 只换算缩放比例不同的节点;普通同名子骨骼的局部数值保持不变。
                        const   auto    localScale  =   [](const Node& node)
                        {
                            const   mat4r   matrix  =   node->localTransform();
                            return  real((length(real3(matrix[0])) + length(real3(matrix[1]))
                                         + length(real3(matrix[2]))) / 3.0);
                        };
                        const   real    sourceScale =   localScale(source);
                        const   real    targetScale =   localScale(destination);
                        const   real    ratio       =   sourceScale > real(0.000001)
                                                      ? targetScale / sourceScale : real(1);
                        bool    skeletonRoot=   true;
                        for (Node parent = source->parent(); parent != nullptr; parent = parent->parent())
                        {
                            bool parentAnimated =   false;
                            for (const auto& component : parent->components())
                                if (component != nullptr && component->cast<FEAnimation>() != nullptr)
                                {
                                    parentAnimated  =   true;
                                    break;
                                }
                            if (parentAnimated)
                            {
                                skeletonRoot    =   false;
                                break;
                            }
                        }
                        for (const auto& component : animations)
                        {
                            Animation   animation   =   component == nullptr ? nullptr
                                                      : Animation(const_cast<FEAnimation*>(component->cast<FEAnimation>()));
                            if (animation != nullptr && animation->clip() != nullptr && ratio != real(1))
                            {
                                for (auto track : animation->clip()->tracks())
                                {
                                    if (track == nullptr)
                                        continue;
                                    FEKeyFrameTrack*    mutableTrack    =   const_cast<FEKeyFrameTrack*>(track.get());
                                    const   auto    property    =   mutableTrack->propertyIndex();
                                    if (property != PROP_TRANSFORM_XYZ && property != PROP_SCALE_XYZ)
                                        continue;
                                    if (property == PROP_TRANSFORM_XYZ && !skeletonRoot)
                                        continue;
                                    auto*   values  =   std::get_if<Real3sObject>(&mutableTrack->values());
                                    if (values == nullptr || *values == nullptr)
                                        continue;
                                    for (auto& value : (*values)->values())
                                        value   *=  ratio;
                                    mutableTrack->setValueObject(*values);
                                }
                            }
                            source->removeComponent(component);
                            destination->addComponent(component);
                            ++merged;
                        }
                    }
                }
                for (const auto& child : source->children())
                    stack.push_back(child);
            }
            if (unmatched > 0)
                mergedRoots.push_back(root);
        }
        return  merged;
    }

    /// <summary>
    /// 收集节点子树中的动画并创建独立播放器
    /// </summary>
    /// <param name="roots">该文件转换出的根节点</param>
    /// <param name="name">播放器名称</param>
    /// <returns>包含全部动画的播放器;没有动画时返回空</returns>
    Playback    FEFormatFBXReader::createPlayback(const Nodes& roots,const String& name)
    {
        Playback    playback;
        Nodes       pending =   roots;
        while (!pending.empty())
        {
            Node    node    =   pending.back();
            pending.pop_back();
            if (node == nullptr)
                continue;
            for (const auto& component : node->components())
            {
                const   FEAnimation*    rawAnimation    =   component == nullptr ? nullptr : component->cast<FEAnimation>();
                Animation   animation   =   rawAnimation == nullptr ? nullptr
                                        : Animation(const_cast<FEAnimation*>(rawAnimation));
                if (animation == nullptr)
                    continue;
                if (playback == nullptr)
                {
                    playback    =   new FEPlayback(_ctx);
                    playback->setName(name);
                }
                playback->addObject(animation);
            }
            for (const auto& child : node->children())
                pending.push_back(child);
        }
        return  playback;
    }

    /// <summary>
    /// 遍历动画堆栈,采样 transform 曲线并创建引擎动画片段
    /// </summary>
    /// <param name="scene">场景上下文</param>
    /// <param name="clipPrefix">动画片段名前缀</param>
    void    FEFormatFBXReader::createAnimations(Scene& scene,const String& clipPrefix)
    {
        for (const auto& [stackId,stack] : scene._objects)
        {
            if (stack._node->_name != "AnimationStack")
                continue;
            bool    hasGeometry =   false;
            for (const auto& [objectId,object] : scene._objects)
            {
                (void)objectId;
                if (object._node != nullptr && object._node->_name == "Geometry")
                {
                    hasGeometry =   true;
                    break;
                }
            }
            ++_statistics._stacks;
            IdList  curveNodeIds;
            FbxIdSet    visited;
            IdList  pending {stackId};
            while (!pending.empty())
            {
                const   int64   current =   pending.back();
                pending.pop_back();
                if (!visited.insert(current).second)
                    continue;
                const   auto    it  =   scene._objects.find(current);
                if (it != scene._objects.end() && it->second._node->_name == "AnimationCurveNode")
                    curveNodeIds.push_back(current);
                const   auto    children    =   scene._children.find(current);
                if (children != scene._children.end())
                    pending.insert(pending.end(),children->second.begin(),children->second.end());
            }

            struct  NodeAnimation
            {
                /// <summary>
                /// 曲线节点 ID、属性名与通道号组成的轨道描述
                /// </summary>
                using   Channel     =   std::tuple<int64,String,int>;
                /// <summary>
                /// 节点动画的曲线通道列表
                /// </summary>
                using   Channels    =   std::vector<Channel>;

                /// <summary>
                /// 目标节点
                /// </summary>
                Node    _node;
                /// <summary>
                /// 动画组件
                /// </summary>
                Animation _animation;
                /// <summary>
                /// 曲线节点 ID 到属性名和通道
                /// </summary>
                Channels _channels;
                /// <summary>
                /// 已处理的 CurveNode,避免 X/Y/Z 多连接重复计数
                /// </summary>
                FbxIdSet _seenCurveNodes;
                /// <summary>
                /// 已采样的 Curve,避免重复读取
                /// </summary>
                FbxIdSet _seenCurves;
            };
            /// <summary>
            /// 目标节点 ID 到动画构建状态的映射
            /// </summary>
            using   AnimationMap    =   std::unordered_map<int64,NodeAnimation>;
            AnimationMap    animations;
            for (const auto curveNodeId : curveNodeIds)
            {
                const   auto    objectIt    =   scene._objects.find(curveNodeId);
                if (objectIt == scene._objects.end())
                    continue;
                const   auto    connections =   scene._propertyParents.find(curveNodeId);
                if (connections == scene._propertyParents.end())
                    continue;
                const   int64   targetId    =   connections->second.first;
                const   String  property    =   connections->second.second;
                const   auto    target  =   scene._nodes.find(targetId);
                if (target == scene._nodes.end())
                    continue;
                String  baseName    =   property;
                if (baseName.rfind("Lcl ",0) == 0)
                    baseName.erase(0,4);
                if (baseName == "T")      baseName =   "Translation";
                else if (baseName == "R") baseName =   "Rotation";
                else if (baseName == "S") baseName =   "Scaling";
                int channel =   -1;
                if (baseName.size() >= 2 && baseName[baseName.size() - 2] == '|')
                {
                    const   char    axis    =   baseName.back();
                    channel =   axis == 'Y' ? 1 : (axis == 'Z' ? 2 : 0);
                    baseName.resize(baseName.size() - 2);
                }
                /// 常见 FBX 7.x:CurveNode -> Model 的 OP 属性就是 Lcl Translation/Rotation/Scaling,
                /// X/Y/Z 三条 AnimationCurve 在第二阶段按 d|X/Y/Z 全部读取。
                if (baseName != "Translation" && baseName != "Rotation" && baseName != "Scaling")
                    continue;

                auto&   item    =   animations[targetId];
                if (!item._seenCurveNodes.insert(curveNodeId).second)
                    continue;
                if (item._node == nullptr)
                {
                    item._node  =   target->second;
                    item._animation =   new FEAnimation(_ctx);
                    const   String  name    =   clipPrefix + "_" + (stack._name.empty() ? "animation" : stack._name);
                    item._animation->setName(name);
                    item._animation->setClip(new FEAnimClip(_ctx));
                    target->second->addComponent(item._animation.get());
                }
                item._channels.push_back({curveNodeId,baseName,channel});

                const   AxisNames  axisNames { "d|X","d|Y","d|Z" };
                for (const char* axisName : axisNames)
                {
                    const   String  curveKey    =   std::to_string(curveNodeId) + ":" + axisName;
                    const   auto    connectedCurves =   scene._propertyChildren.find(curveKey);
                    if (connectedCurves == scene._propertyChildren.end())
                        continue;
                    for (const auto curveId : connectedCurves->second)
                    {
                        const   auto    curveIt =   scene._objects.find(curveId);
                        if (curveIt == scene._objects.end() || curveIt->second._node->_name != "AnimationCurve")
                            continue;
                        if (!item._seenCurves.insert(curveId).second)
                            continue;
                        ++_statistics._curves;
                        Reals   times,values;
                        uint32s types;
                        const   size_t  keyCount    =   readCurveKeys(curveIt->second,times,values,types);
                        _statistics._keys  +=  keyCount;
                        CurveData&  data    =   scene._curves[curveId];
                        data._times.assign(times.begin(),times.end());
                        data._values.assign(values.begin(),values.end());
                        data._types =   types;
                        if (const auto* tangentNode = curveIt->second._node->find("KeyAttrDataFloat"))
                            data._tangents  =   doublesOf(tangentNode);
                    }
                }
            }
            if (animations.empty())
                continue;

            for (auto& [targetId,item] : animations)
            {
                /// <summary>
                /// 升序排列的采样时间集合
                /// </summary>
                using   SampleTimes =   std::set<double>;
                /// <summary>
                /// 单通道曲线对象列表
                /// </summary>
                using   CurveList   =   std::vector<const ObjectEntry*>;
                /// <summary>
                /// X/Y/Z 三通道曲线列表
                /// </summary>
                using   AxisCurves  =   std::array<CurveList,3>;
                SampleTimes sampleTimes;
                AxisCurves  translation{};
                AxisCurves  rotation{};
                AxisCurves  scaling{};
                for (const auto& [curveNodeId,property,channel] : item._channels)
                {
                    const   auto    curveNode   =   scene._objects.find(curveNodeId);
                    if (curveNode == scene._objects.end())
                        continue;
                    auto&   destination =   property == "Translation" ? translation
                                          : property == "Rotation" ? rotation : scaling;
                    const   AxisNames  axisNames { "d|X","d|Y","d|Z" };
                    for (int axisIndex = 0; axisIndex < 3; ++axisIndex)
                    {
                        const   String  curveKey    =   std::to_string(curveNodeId) + ":" + axisNames[axisIndex];
                        const   auto    connectedCurves =   scene._propertyChildren.find(curveKey);
                        if (connectedCurves == scene._propertyChildren.end())
                            continue;
                        for (const auto curveId : connectedCurves->second)
                        {
                            const   auto    curveIt =   scene._objects.find(curveId);
                            if (curveIt == scene._objects.end() || curveIt->second._node->_name != "AnimationCurve")
                                continue;
                            destination[axisIndex].push_back(&curveIt->second);
                            const   auto    curveData   =   scene._curves.find(curveId);
                            if (curveData != scene._curves.end())
                                sampleTimes.insert(curveData->second._times.begin(),curveData->second._times.end());
                        }
                    }
                }

                if (sampleTimes.empty())
                    continue;
                FEFbxDoubles times(sampleTimes.begin(),sampleTimes.end());
                if (times.size() == 1)
                    times.push_back(times.front() + 1.0 / 30.0);
                const   auto    modelIt =   scene._objects.find(targetId);
                if (modelIt == scene._objects.end())
                    continue;

                Real3sObject    positions   =   new FEReal3sObject(_ctx);
                Real3sObject    rotations   =   new FEReal3sObject(_ctx);
                Real3sObject    scales      =   new FEReal3sObject(_ctx);
                RealsObject     timeObject  =   new FERealsObject(_ctx);
                auto&   outTimes    =   timeObject->values();
                outTimes.reserve(times.size());
                auto&   outPositions=   positions->values();
                auto&   outRotations=   rotations->values();
                auto&   outScales   =   scales->values();
                outPositions.reserve(times.size());
                outRotations.reserve(times.size());
                outScales.reserve(times.size());

                const   FbxVec3 baseTranslation =   propertyVector(*modelIt->second._node,"Lcl Translation");
                const   FbxVec3 baseRotation    =   propertyVector(*modelIt->second._node,"Lcl Rotation");
                const   FbxVec3 baseScale       =   propertyVector(*modelIt->second._node,"Lcl Scaling",FbxVec3(1.0));
                FbxVec3 previousEuler(0.0);
                for (const double time : times)
                {
                    FbxVec3 t   =   baseTranslation;
                    FbxVec3 r   =   baseRotation;
                    FbxVec3 s   =   baseScale;
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        if (!translation[axis].empty()) t[axis] =   sampleCurve(scene,translation[axis].front()->_id,time);
                        if (!rotation[axis].empty())    r[axis] =   sampleCurve(scene,rotation[axis].front()->_id,time);
                        if (!scaling[axis].empty())     s[axis] =   sampleCurve(scene,scaling[axis].front()->_id,time);
                    }
                    /// 独立动作文件的局部 TRS 直接对应同名骨骼;其 UnitScaleFactor 可能为 1,
                    /// 而模型为 100,但关键帧与静态骨骼仍使用同一套局部数值。只有含网格的文件
                    /// 才按场景单位换算,避免重定向时子骨骼平移被重复缩小。
                    if (hasGeometry)
                        t   *=  scene._unitScale;
                    const   dmat4   matrix  =   evaluateLocalMatrix(modelIt->second,t,r,s);
                    FbxVec3 position,skew;
                    FbxVec4 perspective;
                    tquat<double>   orientation;
                    glm::decompose(matrix,s,orientation,position,skew,perspective);
                    const   tvec3<double>   eulerRadians    =   glm::eulerAngles(glm::dquat(orientation));
                    FbxVec3 eulerDegrees( glm::degrees(eulerRadians.x)
                                        , glm::degrees(eulerRadians.y)
                                        , glm::degrees(eulerRadians.z));
                    for (int axis = 0; axis < 3; ++axis)
                        eulerDegrees[axis]  =   FETransform::unwrapAngle(eulerDegrees[axis],previousEuler[axis]);
                    previousEuler   =   eulerDegrees;
                    outTimes.push_back(real(time));
                    outPositions.push_back(real3(position));
                    outRotations.push_back(real3(eulerDegrees));
                    outScales.push_back(real3(s));
                }

                const   auto    addTrack    =   [&](PropIndex property,const ValueObject& values)
                {
                    KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                    track->setTimeObject(timeObject);
                    track->setValueObject(values);
                    track->setPropertyIndex(property);
                    FEKeyFrameTrack::InterpolateType   interpolation   =   FEKeyFrameTrack::IT_Bezier;
                    for (const auto& [curveNodeId,propertyName,channel] : item._channels)
                    {
                        const bool  matches = (property == PROP_TRANSFORM_XYZ && propertyName == "Translation")
                                            || (property == PROP_ROTATE_XYZ && propertyName == "Rotation")
                                            || (property == PROP_SCALE_XYZ && propertyName == "Scaling");
                        if (!matches)
                            continue;
                        const   String  curveKey    =   std::to_string(curveNodeId) + ":d|X";
                        const   auto    curves  =   scene._propertyChildren.find(curveKey);
                        if (curves == scene._propertyChildren.end())
                            continue;
                        for (const auto curveId : curves->second)
                        {
                            const   auto    data    =   scene._curves.find(curveId);
                            if (data == scene._curves.end() || data->second._types.empty())
                                continue;
                            if (data->second._types.front() == 2)
                                interpolation   =   FEKeyFrameTrack::IT_Constant;
                            else if (data->second._types.front() == 1 && interpolation == FEKeyFrameTrack::IT_Bezier)
                                interpolation   =   FEKeyFrameTrack::IT_Linear;
                        }
                    }
                    track->_type    =   interpolation == FEKeyFrameTrack::IT_Constant ? FEKeyFrameTrack::IT_Constant
                                        : interpolation == FEKeyFrameTrack::IT_Linear ? FEKeyFrameTrack::IT_Linear
                                        : FEKeyFrameTrack::IT_Bezier;
                    item._animation->clip()->addTrack(track);
                };
                addTrack(PROP_TRANSFORM_XYZ,positions);
                addTrack(PROP_ROTATE_XYZ,rotations);
                addTrack(PROP_SCALE_XYZ,scales);
            }
        }
    }

    /// <summary>
    /// 记录非致命导入警告并输出日志
    /// </summary>
    /// <param name="message">警告内容</param>
    void    FEFormatFBXReader::warn(const String& message)
    {
        _warnings.push_back(message);
        LOG_WAR("FBX: %s",message.c_str());
    }
}
