#pragma     once
#include    "../../../FEStreamReader.hpp"
#include    "../../../FEDateTime.hpp"
#include    "../../../FEReaderHelper.hpp"
#include    "../../../FEConst.h"
#include    "../../../FEEntryList.hpp"
#include    "../../../FEFileInfor.hpp"
#include    "../../../FEFileSystem.hpp"
#include    "../../../material/FEMaterialLibrary.hpp"
#include    "../../../material/FEMaterialOptimizer.hpp"
#include    "../../../animation/FEAnimation.hpp"
#include    "../../../skin/asset/FESkin.hpp"
#include    "../../../graphic/FETexture.h"
#include    "../../../graphic/FEScene.h"
#include    "../../../FEFileBuffer.hpp"
#include    "../../../FEFormatHelper.hpp"
/// 解析期纹理缓存会话(命中复用已解码贴图,新建贴图交主线程入队)
#include    "../../../cache/FEAssetCache.hpp"
#include    "FEFormatGLTF.hpp"
/// 纹理来源对象 → GPU 纹理(解码 + mip 链)的公共实现,与工程反序列化共用
#include    "../../../../core/graphic/FETextureHelper.hpp"
/// 外部纹理数组(KTX/KTX2 2D 数组)加载:glTF 不引用时按 sidecar 导入
#include    "../../../image/FEImageHelper.hpp"

#include    <fstream>
#include    <cctype>

/// 该头文件默认自带 tinygltf/stb 实现。若同一模块(如 core DLL)有多个翻译单元
/// 包含本头文件, 需在除首个之外的翻译单元定义 FE_GLTF_IMPL_EXTERN,
/// 复用首个翻译单元导出的实现, 避免 multiple definition。
#ifndef     FE_GLTF_IMPL_EXTERN
    #define     TINYGLTF_IMPLEMENTATION
    #define     STB_IMAGE_IMPLEMENTATION
#endif
#define     TINYGLTF_NO_STB_IMAGE_WRITE
/// 外部图片由读取器自己按 FEFileBuffer 读取(见 createImageSource 路径 1),
/// 无需 tinygltf 再把文件读一遍并解码,关闭其外部图片加载可省 IO 与解码内存
#define     TINYGLTF_NO_EXTERNAL_IMAGE
#ifdef      VK_USE_PLATFORM_ANDROID_KHR
    #define     TINYGLTF_ANDROID_LOAD_FROM_ASSETS
#endif

#include    "tiny_gltf.h"
/// 读取器在材质扩展解析中直接使用 nlohmann::json;显式包含,
/// 避免 FE_GLTF_IMPL_EXTERN 模式下 tiny_gltf.h 未引入 json.hpp
#include    "json.hpp"
namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatGLTFReader,"{43E4FF48-6EC0-4BAA-97AE-6168B5FF1752}");

    /// <summary>
    /// tinygltf 图片加载回调:读取器始终使用原始压缩字节(外部文件 / bufferView / data URI),
    /// 不需要解码后的 RGBA 像素;直接返回成功而不解码,避免 stb 为每张贴图
    /// 额外分配 width*height*4 的常驻内存(倾斜摄影多瓦片场景收益明显)
    /// </summary>
    /// <returns>恒为 true,表示"加载成功但未解码"</returns>
    static  bool    gltfSkipImageDecode(tinygltf::Image*,const int,std::string*,std::string*
                                       ,int,int,const unsigned char*,int,void*)
    {
        return  true;
    }

    /// <summary>
    /// glTF 2.0 加载器:把 .gltf(文本)或 .glb(二进制)解析成引擎节点树
    /// (FENode/FEMesh/FEMaterial/纹理/动画/蒙皮),支持 KHR 材质扩展与材质变体
    /// </summary>
    class   FEFormatGLTFReader :public FEStreamReader
    {
    public:
        /// <summary>
        /// glTF 网格索引 → 该网格对应的全部图元网格
        /// </summary>
        using   MeshsIndex          =   std::map<int,Meshs>;
        /// <summary>
        /// glTF 材质索引 → 引擎材质
        /// </summary>
        using   MaterialIndex       =   std::map<int,Material>;
        /// <summary>
        /// glTF 节点索引 → 引擎节点
        /// </summary>
        using   NodeIndex           =   std::map<int,Node>;
        /// <summary>
        /// 动画缓存键 → 引擎动画组件(同一节点在不同 glTF 动画中独立成 clip)
        /// </summary>
        using   AnimatonIndex       =   std::map<int,Animation>;
        /// <summary>
        /// glTF texture 索引 → 引擎纹理
        /// </summary>
        using   TextureIndex        =   std::map<int,TexPtr>;
        /// <summary>
        /// glTF 材质索引 → (变体索引,目标材质索引) 列表
        /// </summary>
        using   VariantMappingIndex =   std::map<int,std::vector<std::pair<int,int>>>;
        /// <summary>
        /// 引用材质的节点及其 glTF 材质索引
        /// </summary>
        using   VariantNodeList     =   std::vector<std::pair<Node,int>>;
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatGLTFReader)
    protected:
        /// <summary>
        /// glTF texture 索引 → 引擎纹理缓存(每次 readBuffers 清空)
        /// </summary>
        TextureIndex            _texCache;
        /// <summary>
        /// 纹理内容键 → 纹理:来源字节相同且采样/格式参数一致的贴图只创建一次,
        /// 覆盖不同 texture/image 索引指向同一内容的情况(每次 readBuffers 清空)
        /// </summary>
        std::unordered_map<FEMd5Key,TexPtr>     _texContentCache;
        /// <summary>
        /// 当前 glTF 文件所在目录(解析图片 uri 相对路径用)
        /// </summary>
        String                  _currentDir;
        /// <summary>
        /// ===== KHR_materials_variants =====
        /// 变体名表(顺序即 glTF 扩展中 variants 数组顺序)
        /// </summary>
        Strings                 _variantNames;
        /// <summary>
        /// glTF 材质索引 → (变体索引,目标材质索引) 列表
        /// </summary>
        VariantMappingIndex     _variantMappings;
        /// <summary>
        /// 本次加载的全部材质(gltf 索引 → 引擎材质),变体切换时查询目标材质
        /// </summary>
        MaterialIndex           _variantMaterials;
        /// <summary>
        /// 引用了材质的节点及对应 glTF 材质索引(变体切换时更新)
        /// </summary>
        VariantNodeList         _variantNodes;
        /// <summary>
        /// 缺 POSITION 的图元只提示一次,避免压缩网格资产逐图元刷屏
        /// </summary>
        bool                    _warnedMissingPos   =   false;
        /// <summary>
        /// 可选的外部资源缓存会话(瓦片解析时注入;为空表示不参与缓存)
        /// </summary>
        FEAssetCacheSession*    _assetCache         =   nullptr;
        /// <summary>
        /// 目标纹理格式(来自加载参数;FMT_NONE 表示不转换)
        /// </summary>
        FEFormat                _targetFormat       =   FMT_NONE;
        /// <summary>
        /// mipmap 策略:-1=沿用 sampler 默认;1=CPU 生成完整链;0=不生成
        /// </summary>
        int                     _mipMode            =   -1;
        /// <summary>
        /// 是否计算 mesh 指纹并启用本次加载的网格去重缓存
        /// </summary>
        bool                    _computeFingerprint =   true;
        /// <summary>
        /// 是否跳过法线读取:倾斜摄影管线只用位置与纹理坐标,
        /// 不读法线可省去解析开销与常驻内存(默认 false,普通模型不受影响)
        /// </summary>
        bool                    _skipNormals        =   false;
        /// <summary>
        /// 是否把纹理坐标按 half 浮点存储(默认 false,保持 R32G32_FLOAT)
        /// </summary>
        bool                    _uvHalf             =   false;
    public:
        /// <summary>
        /// 构造加载器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatGLTFReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源加载器</param>
        FEFormatGLTFReader(const FEFormatGLTFReader& other)
            :FEStreamReader(other)
        {}
        /// <summary>
        /// 注入外部资源缓存会话:解析命中贴图时直接复用已解码纹理,
        /// 新建贴图登记到会话由主线程统一入队。为空表示不参与缓存。
        /// </summary>
        /// <param name="cache">缓存会话,可为 nullptr</param>
        inline  void    setAssetCache(FEAssetCacheSession* cache)
        {
            _assetCache =   cache;
        }
        /// <summary>
        /// 读取纹理格式 / mipmap / 指纹三项加载选项。
        /// 未设置任何参数时保持默认值(_targetFormat=FMT_NONE, _mipMode=-1,
        /// _computeFingerprint=true),与旧加载流程完全一致
        /// </summary>
        void        readLoadOptions()
        {
            _targetFormat       =   FMT_NONE;
            _mipMode            =   -1;
            _computeFingerprint =   true;
            _skipNormals        =   false;
            _uvHalf             =   false;

            auto    formatParam =   param("targetFormat");
            if  (std::holds_alternative<String>(formatParam))
            {
                const String&   name    =   std::get<String>(formatParam);
                if  (!name.empty())
                {
                    _targetFormat   =   FEFormatHelper::formatFromName(name.c_str());
                    if  (_targetFormat == FMT_NONE)
                        LOG_WAR("glTF: unknown texture format '%s', fallback to default",name.c_str());
                }
            }
            auto    mipParam    =   param("mipmaps");
            if  (std::holds_alternative<bool>(mipParam))
                _mipMode    =   std::get<bool>(mipParam) ? 1 : 0;
            auto    fpParam =   param("meshFingerprint");
            if  (std::holds_alternative<bool>(fpParam))
                _computeFingerprint =   std::get<bool>(fpParam);
            /// 倾斜摄影专用:跳过法线、纹理坐标 half 存储
            auto    norParam    =   param("skipNormals");
            if  (std::holds_alternative<bool>(norParam))
                _skipNormals    =   std::get<bool>(norParam);
            auto    uvParam     =   param("uvHalf");
            if  (std::holds_alternative<bool>(uvParam))
                _uvHalf         =   std::get<bool>(uvParam);
        }
        /// <summary>
        /// 构造对象查询/缓存回调(readFiles 与 readBuffers 共用):
        /// objectMap 提供 id→对象缓存;ctxRef 指向当前序列化上下文指针(可在回调外被替换);
        /// pReader/offset 用于按当前读取器位置累计进度
        /// </summary>
        /// <param name="self">加载器自身(用于上报进度)</param>
        /// <param name="ctxRef">当前序列化上下文指针的引用(可在回调外被替换)</param>
        /// <param name="objectMap">id → 对象的缓存表</param>
        /// <param name="pReader">当前读取器指针(引用,随查询切换)</param>
        /// <param name="offset">已读字节数累计(引用)</param>
        /// <returns>供 FESerializeCtx 使用的查询/缓存回调</returns>
        static  FESerializeCtx::QueryObject    makeQueryObject(   FEFormatGLTFReader*   self
                                                              ,   FESerializeCtx*&      ctxRef
                                                              ,   ObjectUMap&           objectMap
                                                              ,   FEReader*&            pReader
                                                              ,   uint64&               offset)
        {
            return [self,&ctxRef,&objectMap,&pReader,&offset](const FEUuid& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                switch(option)
                {
                case FESerializeCtx::O_Query:
                    {
                        auto    itr =   objectMap.find(id);
                        if (itr != objectMap.end())
                            return  {itr->second.get(),0};
                        return  {};
                    }
                case FESerializeCtx::O_Cache:
                    objectMap[id]   =   object;
                    return  {object,0};
                case FESerializeCtx::O_Progress:
                    return  {(FEProgress*)self,0};
                case FESerializeCtx::O_UpdateProgress:
                    {
                        FEReader*   reader  =   object ? object->as<FEReader>() : nullptr;
                        if (reader != nullptr && ctxRef->change)
                        {
                            offset          +=  pReader ? pReader->length() : 0;
                            pReader         =   reader;
                            ctxRef->change  =   false;
                        }
                        if (reader)
                            ctxRef->doByte  =   offset + reader->tell();
                        const   auto    per =   double(ctxRef->doByte)/(std::max)(1.0,double(ctxRef->allByte));
                        self->setProgress(per);
                    }
                    return  {(FEProgress*)self,0};
                default:
                    return  {};
                }
            };
        }
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>该加载器支持的格式列表</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 接口调用加载文件
        /// </summary>
        /// <param name="files">待加载的 glTF/glb 文件路径列表</param>
        /// <returns>解析出的顶层节点对象列表</returns>
        virtual Objects readFiles(const Strings& files) override
        {
            FESerializeCtx  xsCtx;
            ObjectUMap      objectMap;
            Objects         result;
            FEReader*       pReader =   nullptr;
            uint64          offset  =   0;
            /// 查询函数(与 readBuffers 共用)
            FESerializeCtx* xsCtxPtr = &xsCtx;
            xsCtx.query     =   makeQueryObject(this,xsCtxPtr,objectMap,pReader,offset);
            /// 计算所有文件大小
            for (auto& var : files)
            {
                xsCtx.allByte +=  FEFileInfor::fileSize(var);
            }
            setParam(TBCXSerialize,&xsCtx);

            for (auto& file : files)
            {
                FEReaderFile    reader(_ctx,file.c_str());
                if (!reader.isValid())
                    continue;
                FEReaderHelper  helper(reader);
                Buffer  buffer  =   helper.read(_ctx);
                reader.close();
                setParam("fileName",    file);
                auto    temp  =   readBuffers({buffer});
                result.insert(result.end(),temp.begin(),temp.end());
            }
            /// 加载完成,进度到 100%
            setProgress(real(1));
            return  result;
        }
        /// <summary>
        /// 输入多个buffer,从多个buffer中读取对象数据
        /// </summary>
        /// <param name="buffers">待解析的 glTF/glb 数据块列表</param>
        /// <returns>解析出的顶层节点对象列表</returns>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            FESerializeCtx  newCtx;
            FESerializeCtx* pCtx    =   &newCtx;
            ObjectUMap      objectMap;
            FEReader*       pReader =   nullptr;
            uint64          offset  =   0;
            for (auto var : buffers)
            {
                newCtx.allByte   +=  var->length();
            }
            /// 查询函数(与 readFiles 共用)
            newCtx.query        =   makeQueryObject(this,pCtx,objectMap,pReader,offset);
            /// 先查找是否已经设置了
            auto        parCtx  =   param(TBCXSerialize);
            /// 如果已经设置，则使用设置的
            if (!std::holds_alternative<std::monostate>(parCtx))
            {
                pCtx    =   std::get<FESerializeCtx*>(parCtx);
            }

            auto    fileNameParam   =   param("fileName");
            String  fileName;
            if (!std::holds_alternative<std::monostate>(fileNameParam))
            {
                fileName    =   std::get<std::string>(fileNameParam);
            }
            /// 模型名(文件名去扩展名),用作 playback 名前缀,避免不同模型的同名 clip 冲突
            String  modelName   =   FEFileSystem::fileName(fileName.c_str());
            const   String  modelExt    =   FEFileSystem::fileExtension(modelName.c_str());
            if (!modelExt.empty() && modelName.size() > modelExt.size())
            {
                modelName.resize(modelName.size() - modelExt.size());
            }
            /// 存储入口对象列表
            Objects         entryList;
            Objects         results;
            /// 加载选项(目标格式 / mip 策略 / mesh 指纹),未配置时保持默认
            readLoadOptions();
            for (auto var : buffers)
            {
                tinygltf::Model     gltfModel;
                tinygltf::TinyGLTF  gltfContext;
                /// 保留未知扩展的原始 JSON(KHR_materials_variants 等扩展解析依赖)
                gltfContext.SetStoreOriginalJSONForExtrasAndExtensions(true);
                /// 贴图只用原始压缩字节,禁用 tinygltf 的像素解码(省解码耗时与常驻内存)
                gltfContext.SetImageLoader(gltfSkipImageDecode,nullptr);
                String              error;
                String              warning;
                String              dir =   FEFileSystem::filePath(fileName.c_str());
                _currentDir         =   dir;
                /// .glb 由 12 字节头 + JSON/BIN 两个 chunk 组成,不能按 ASCII(.gltf)解析
                const   char*       rawData =   var->dataAs<char>();
                bool                loaded  =   false;
                if (var->length() >= 4 && rawData != nullptr
                    && rawData[0] == 'g' && rawData[1] == 'l' && rawData[2] == 'T' && rawData[3] == 'F')
                {
                    loaded  =   gltfContext.LoadBinaryFromMemory(   &gltfModel
                                                                ,   &error
                                                                ,   &warning
                                                                ,   (const unsigned char*)rawData
                                                                ,   (uint)var->length()
                                                                ,   dir);
                }
                else
                {
                    loaded  =   gltfContext.LoadASCIIFromString(   &gltfModel
                                                               ,   &error
                                                               ,   &warning
                                                               ,   rawData
                                                               ,   (uint)var->length()
                                                               ,   dir);
                }
                if(!loaded)
                {
                    /// 解析失败不再静默:带上文件名与 tinygltf 的错误文本
                    _ctx.log().error("gltf: load failed (%s): %s",fileName.c_str(),error.c_str());
                    continue;
                }
                if(!warning.empty())
                    _ctx.log().warning("gltf: %s: %s",fileName.c_str(),warning.c_str());
                /// 压缩网格扩展不支持,提前给出明确日志(否则图元被跳过表现为不可见)
                checkCompressedMesh(gltfModel,fileName);
                /// 进度:解析 JSON 完成 5%,网格 20%,材质/纹理 20%~80%,
                /// 节点 90%,动画 95%,蒙皮 98%(供进度条读取)
                setProgress(real(0.05));
                MeshsIndex          meshMap;
                MaterialIndex       matMap;
                AnimatonIndex       animations;
                NodeIndex           nodeMap;
                _texCache.clear();
                _texContentCache.clear();
                _variantNodes.clear();
                /// 本次模型使用的网格指纹索引:构建时收集,随作用域结束释放
                FEMeshFingerprints  fingerprints;
                gltfMesh2Mesh(gltfModel,meshMap,fingerprints);
                setProgress(real(0.20));
                gltfMat2Material(gltfModel,matMap);
                /// 外部纹理数组(sidecar)导入:把 2D 数组按 mesh 名拆层挂到材质 baseColor
                applyTextureArray(gltfModel,matMap,fileName);
                setProgress(real(0.80));
                parseVariants(gltfModel);
                setProgress(real(0.85));
                _variantMaterials   =   matMap;
                auto    nodes   =   parseNodes(gltfModel,meshMap,matMap,nodeMap);
                setProgress(real(0.90));
                /// animation;
                results.reserve(results.size() + nodes.size());
                createNodeAnimation(gltfModel,animations,nodeMap,modelName);
                setProgress(real(0.95));
                /// 骨骼蒙皮(skins)必须在节点表建立之后解析
                parseSkins(gltfModel,nodeMap);
                setProgress(real(0.98));
                /// 材质内容去重:同参数、同贴图内容的材质共享实例(蒙皮材质除外)
                if (dedupMaterialsEnabled())
                    FEMaterialOptimizer::dedup(nodes);

                for (auto& node : nodes)
                {
                    node->flags().addFlag(FLAG_NEEDS_UPDATE);
                    node->update();
                    results.push_back(node.get());
                }
            }
            return  results;
        }

        /// <summary>
        /// 检查压缩网格扩展:KHR_draco_mesh_compression / EXT_meshopt_compression
        /// 未接入解码器,命中时网格属性为空会被跳过,这里给出明确日志便于定位"看不到数据"
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="fileName">来源文件名(日志用)</param>
        void        checkCompressedMesh(const tinygltf::Model& model,const String& fileName)
        {
            for (const auto& name : model.extensionsUsed)
            {
                if (name == "KHR_draco_mesh_compression")
                    _ctx.log().error("gltf: %s uses KHR_draco_mesh_compression, mesh decoding is not supported",fileName.c_str());
                else if (name == "EXT_meshopt_compression")
                    _ctx.log().error("gltf: %s uses EXT_meshopt_compression, mesh decoding is not supported",fileName.c_str());
            }
        }
        /// <summary>
        /// 是否启用材质内容去重:默认开启,可通过 TBCXDedupMaterials 参数关闭
        /// </summary>
        /// <returns>true 表示启用</returns>
        bool    dedupMaterialsEnabled()
        {
            auto    value   =   param(TBCXDedupMaterials);
            if (std::holds_alternative<bool>(value))
                return  std::get<bool>(value);
            return  true;
        }
        /// <summary>
        /// 把 glTF 网格解析为引擎网格:逐图元读取 POSITION/NORMAL/TANGENT/UV/COLOR/JOINTS/WEIGHTS,
        /// 生成索引图元,并按内容指纹复用本次加载中已构建的网格
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="meshMap">输出的 glTF 网格索引 → 引擎网格列表</param>
        /// <param name="fingerprints">本次加载的网格指纹表(用于去重复用)</param>
        void        gltfMesh2Mesh(tinygltf::Model& model,MeshsIndex& meshMap,FEMeshFingerprints& fingerprints)
        {
            for (size_t i = 0; i < model.meshes.size(); ++i)
            {
                Meshs&  meshs   =   meshMap[int(i)];
                meshs.reserve(model.meshes[i].primitives.size());
                for (size_t j = 0; j < model.meshes[i].primitives.size(); ++j)
                {
                   auto&    primitive   =   model.meshes[i].primitives[j];

                    if (primitive.indices < 0)
                        continue;
                    /// 解析顶点 法线 UV和颜色数据
                    size_t      vertexCount = 0;
                    bool        skinned     = false;
                    floats      positionData;
                    floats      normalData;
                    floats      uvData;
                    floats      uvData1;
                    floats      tangentData;
                    uint8x4s    colorData;
                    Mesh    mesh    =   new FEMesh(_ctx);
                    auto    itr     =   primitive.attributes.find("POSITION");
                    assert(itr!= primitive.attributes.end());
                    if (itr ==  primitive.attributes.end())
                    {
                        /// 压缩网格(Draco/meshopt)会让属性表为空,只提示一次避免刷屏
                        if (!_warnedMissingPos)
                        {
                            _ctx.log().warning("gltf: primitive without POSITION skipped (compressed meshes are not supported)");
                            _warnedMissingPos   =   true;
                        }
                        continue;
                    }

                    const tinygltf::Accessor&   posAccessor     =   model.accessors[itr->second];
                    const tinygltf::BufferView& posView         =   model.bufferViews[posAccessor.bufferView];
                    const tinygltf::Buffer&     posBuffer       =   model.buffers[posView.buffer];

                    positionData    =   procData<3>(posAccessor,posView,posBuffer);
                    vertexCount     =   posAccessor.count;

                    auto&   buffer  =   mesh->getOrCreate({IS_VERTEX_POS,FMT_R32G32B32_FLOAT});
                    buffer.setBuffer(positionData.data(),positionData.size()* sizeof(positionData[0]));

                    /// 每个属性只做一次 find,后续直接复用迭代器
                    /// 倾斜摄影跳过法线:管线不声明 IS_VERTEX_NOR,读取结果不会被使用
                    auto    norItr  =   _skipNormals ?   primitive.attributes.end()
                                                     :   primitive.attributes.find("NORMAL");
                    if (norItr != primitive.attributes.end())
                    {
                        const auto&     norAccessor     =   model.accessors[norItr->second];
                        const auto&     norView         =   model.bufferViews[norAccessor.bufferView];
                        const auto&     norBuffer       =   model.buffers[norView.buffer];

                        normalData  =   procData<3>(norAccessor,norView,norBuffer);
                        auto&           buffer1         =   mesh->getOrCreate({IS_VERTEX_NOR,FMT_R32G32B32_FLOAT});
                        buffer1.setBuffer(normalData.data(),normalData.size()* sizeof(normalData[0]));
                    }
                    auto    tanItr  =   primitive.attributes.find("TANGENT");
                    if (tanItr != primitive.attributes.end())
                    {
                        const auto&     tanAccessor     =   model.accessors[tanItr->second];
                        const auto&     tanView         =   model.bufferViews[tanAccessor.bufferView];
                        const auto&     tanBuffer       =   model.buffers[tanView.buffer];
                        tangentData =   procData<3>(tanAccessor,tanView,tanBuffer);

                        auto&           buffer1          =   mesh->getOrCreate({IS_VERTEX_TANGENT,FMT_R32G32B32_FLOAT});
                        buffer1.setBuffer(tangentData.data(),tangentData.size()* sizeof(tangentData[0]));
                    }
                    auto    uv0Itr  =   primitive.attributes.find("TEXCOORD_0");
                    if (uv0Itr != primitive.attributes.end())
                    {
                        const auto&     uvAccessor     =   model.accessors[uv0Itr->second];
                        const auto&     uvView         =   model.bufferViews[uvAccessor.bufferView];
                        const auto&     uvBuffer       =   model.buffers[uvView.buffer];
                        uvData      =   procData<2>(uvAccessor,uvView,uvBuffer);

                        /// 倾斜摄影:纹理坐标按 half 存储,每顶点 8 字节降到 4 字节
                        if (_uvHalf)
                        {
                            uint8s  packed  =   FEFormatHelper::packFloats(uvData,FMT_R16G16_FLOAT,2);
                            auto&   buffer1 =   mesh->getOrCreate({IS_VERTEX_TEXCOORD0,FMT_R16G16_FLOAT});
                            buffer1.setBuffer(packed.data(),packed.size());
                        }
                        else
                        {
                            auto&           buffer1         =   mesh->getOrCreate({IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT});
                            buffer1.setBuffer(uvData.data(),uvData.size()* sizeof(uvData[0]));
                        }
                    }
                    auto    uv1Itr  =   primitive.attributes.find("TEXCOORD_1");
                    if (uv1Itr != primitive.attributes.end())
                    {
                        const auto&     uvAccessor     =   model.accessors[uv1Itr->second];
                        const auto&     uvView         =   model.bufferViews[uvAccessor.bufferView];
                        const auto&     uvBuffer       =   model.buffers[uvView.buffer];
                        uvData1     =   procData<2>(uvAccessor,uvView,uvBuffer);
                        auto&           buffer1     =   mesh->getOrCreate({IS_VERTEX_TEXCOORD1,FMT_R32G32_FLOAT});
                        buffer1.setBuffer(uvData1.data(),uvData1.size()* sizeof(uvData1[0]));
                    }
                    auto    colorItr    =   primitive.attributes.find("COLOR_0");
                    if (colorItr != primitive.attributes.end())
                    {
                        const auto&     colorAccessor  =   model.accessors[colorItr->second];
                        const auto&     colorView      =   model.bufferViews[colorAccessor.bufferView];
                        const auto&     colorBuffer    =   model.buffers[colorView.buffer];
                        if (colorAccessor.type == TINYGLTF_TYPE_VEC2)
                        {
                            colorData   =   procColor<2>(colorAccessor,colorView,colorBuffer);
                            auto&           buffer1     =   mesh->getOrCreate({IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM});
                            buffer1.setBuffer(colorData.data(),colorData.size()* sizeof(colorData[0]));
                        }
                        else if (colorAccessor.type == TINYGLTF_TYPE_VEC3)
                        {
                            colorData   =   procColor<3>(colorAccessor,colorView,colorBuffer);
                            auto&           buffer1     =   mesh->getOrCreate({IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM});
                            buffer1.setBuffer(colorData.data(),colorData.size()* sizeof(colorData[0]));
                        }

                        else if (colorAccessor.type == TINYGLTF_TYPE_VEC4)
                        {
                            colorData   =   procColor<4>(colorAccessor,colorView,colorBuffer);
                            auto&           buffer1     =   mesh->getOrCreate({IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM});
                            buffer1.setBuffer(colorData.data(),colorData.size()* sizeof(colorData[0]));
                        }
                    }
                    /// 骨骼蒙皮属性:JOINTS_0 / WEIGHTS_0
                    /// 不同 glTF 导出器的组件类型可能是 u8/u16/float,这里统一
                    /// 转换为管线固定的 R16G16B16A16_UINT + R32G32B32A32_FLOAT,
                    /// 否则与 pbrSkin.xml 声明的 stride 不一致会导致顶点错位
                    auto    jointsItr   =   primitive.attributes.find("JOINTS_0");
                    auto    weightsItr  =   primitive.attributes.find("WEIGHTS_0");
                    if (jointsItr != primitive.attributes.end() && weightsItr != primitive.attributes.end())
                    {
                        skinned =   true;
                        const auto&     jointAccessor   =   model.accessors[jointsItr->second];
                        const auto&     jointView       =   model.bufferViews[jointAccessor.bufferView];
                        const auto&     jointBuffer     =   model.buffers[jointView.buffer];
                        floats          jointValues     =   procData<4>(jointAccessor,jointView,jointBuffer);
                        uint16s         jointData(jointValues.size());
                        for (size_t k = 0;k < jointValues.size();++k)
                            jointData[k]    =   uint16(jointValues[k]);
                        auto&           jointBuf        =   mesh->getOrCreate({IS_VERTEX_BONE_INDEX,FMT_R16G16B16A16_UINT});
                        jointBuf.setBuffer(jointData.data(),jointData.size()* sizeof(uint16));

                        const auto&     weightAccessor  =   model.accessors[weightsItr->second];
                        const auto&     weightView      =   model.bufferViews[weightAccessor.bufferView];
                        const auto&     weightBuffer    =   model.buffers[weightView.buffer];
                        floats          weightData      =   procData<4>(weightAccessor,weightView,weightBuffer);
                        auto&           weightBuf       =   mesh->getOrCreate({IS_VERTEX_BONE_WEIGHT,FMT_R32G32B32A32_FLOAT});
                        weightBuf.setBuffer(weightData.data(),weightData.size()* sizeof(float));
                    }
                    /// 解析面的点索引数据，图元信息
                    Primitive   pri     =   parsePrimitive(primitive, model);
                    if(pri == nullptr)
                        continue;
                    mesh->setPrimitives({pri});
                    mesh->updateAabb();
                    /// 内容指纹命中本次加载的指纹表时直接复用已构建的网格,丢弃本次构建结果;
                    /// 蒙皮网格的骨骼绑定在节点侧,仍按内容复用会共用图元对象,故不参与
                    if (skinned || !_computeFingerprint)
                    {
                        meshs.emplace_back(mesh);
                        continue;
                    }
                    const   FEMd5Key    key     =   mesh->fingerprint();
                    FEMesh*             cached  =   fingerprints.find(key);
                    if (cached != nullptr)
                        mesh    =   cached;
                    else
                        fingerprints.insert(key,mesh.get());
                    meshs.emplace_back(mesh);
                }
            }
        }

        /// <summary>
        /// 把 glTF 材质解析为引擎 PBR 材质,并按材质数量推进加载进度
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="matMap">输出的 glTF 材质索引 → 引擎材质</param>
        void        gltfMat2Material(tinygltf::Model& model,MaterialIndex& matMap)
        {
            /// 倾斜摄影内容:纹理已烘焙光照,材质只保留 baseColor 贴图(不参与光照)
            bool    unlit   =   false;
            auto    typeParam   =   param("materialType");
            if (std::holds_alternative<String>(typeParam))
                unlit   =   std::get<String>(typeParam) == "tiles";
            const   size_t  count   =   model.materials.size();
            for (size_t i = 0; i < count; ++i)
            {
                Material    pMat    =   unlit   ?   parseMaterialTiles(model,int(i))
                                                :   parseMaterialPBR(model,int(i));
                matMap[int(i)]      =   pMat;
                /// 材质创建含纹理解码/上传,是加载最耗时的阶段,按材质数推进进度
                if (count > 0)
                    setProgress(real(0.20) + real(0.60) * real(i + 1) / real(count));
            }
        }
        /// <summary>
        /// 解析根级 KHR_materials_variants 扩展:
        ///   变体名表(extensions.KHR_materials_variants.variants)与
        ///   每个材质的 mappings([{material:目标材质索引, variants:[变体索引,...]}])
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        void        parseVariants(tinygltf::Model& model)
        {
            _variantNames.clear();
            _variantMappings.clear();
            auto    extItr  =   model.extensions.find("KHR_materials_variants");
            if (extItr == model.extensions.end())
                return;
            const auto& obj     =   extItr->second.Get<tinygltf::Value::Object>();
            auto    varItr      =   obj.find("variants");
            if (varItr == obj.end() || !varItr->second.IsArray())
                return;
            for (const auto& v : varItr->second.Get<tinygltf::Value::Array>())
            {
                /// 变体条目形如 {"name": "Carmine Candy"},也可能是纯字符串
                if (v.IsString())
                    _variantNames.push_back(v.Get<std::string>());
                else if (v.IsObject())
                {
                    const auto& vObj    =   v.Get<tinygltf::Value::Object>();
                    auto    nameItr     =   vObj.find("name");
                    if (nameItr != vObj.end() && nameItr->second.IsString())
                        _variantNames.push_back(nameItr->second.Get<std::string>());
                    else
                        _variantNames.push_back("variant" + std::to_string(_variantNames.size()));
                }
            }
            for (size_t m = 0; m < model.materials.size(); ++m)
            {
                auto    mitr    =   model.materials[m].extensions.find("KHR_materials_variants");
                if (mitr == model.materials[m].extensions.end())
                    continue;
                const auto& mobj    =   mitr->second.Get<tinygltf::Value::Object>();
                auto    mapItr      =   mobj.find("mappings");
                if (mapItr == mobj.end() || !mapItr->second.IsArray())
                    continue;
                auto&   mappings    =   _variantMappings[int(m)];
                for (const auto& mv : mapItr->second.Get<tinygltf::Value::Array>())
                {
                    if (!mv.IsObject())
                        continue;
                    const auto& mvObj   =   mv.Get<tinygltf::Value::Object>();
                    auto    matItr      =   mvObj.find("material");
                    auto    varItr2     =   mvObj.find("variants");
                    if (matItr == mvObj.end() || varItr2 == mvObj.end() || !varItr2->second.IsArray())
                        continue;
                    int     target      =   matItr->second.GetNumberAsInt();
                    for (const auto& vi : varItr2->second.Get<tinygltf::Value::Array>())
                        mappings.push_back({vi.GetNumberAsInt(),target});
                }
            }
            /// 规范位置:mappings 挂在每个 mesh primitive 的 extensions 上
            /// (上面的材质级解析作兼容保留);按源材质索引合并并去重
            /// (同一源材质可被多个 primitive 引用,映射相同)
            for (const auto& mesh : model.meshes)
            {
                for (const auto& pri : mesh.primitives)
                {
                    if (pri.material < 0)
                        continue;
                    auto    pitr    =   pri.extensions.find("KHR_materials_variants");
                    if (pitr == pri.extensions.end())
                        continue;
                    const auto& pobj    =   pitr->second.Get<tinygltf::Value::Object>();
                    auto    pmItr       =   pobj.find("mappings");
                    if (pmItr == pobj.end() || !pmItr->second.IsArray())
                        continue;
                    auto&   mappings    =   _variantMappings[pri.material];
                    for (const auto& mv : pmItr->second.Get<tinygltf::Value::Array>())
                    {
                        if (!mv.IsObject())
                            continue;
                        const auto& mvObj   =   mv.Get<tinygltf::Value::Object>();
                        auto    matItr      =   mvObj.find("material");
                        auto    varItr2     =   mvObj.find("variants");
                        if (matItr == mvObj.end() || varItr2 == mvObj.end() || !varItr2->second.IsArray())
                            continue;
                        int     target      =   matItr->second.GetNumberAsInt();
                        for (const auto& vi : varItr2->second.Get<tinygltf::Value::Array>())
                        {
                            int     varIdx  =   vi.GetNumberAsInt();
                            bool    exists  =   false;
                            for (auto& pr : mappings)
                            {
                                if (pr.first == varIdx && pr.second == target)
                                {
                                    exists  =   true;
                                    break;
                                }
                            }
                            if (!exists)
                                mappings.push_back({varIdx,target});
                        }
                    }
                }
            }
        }
        /// <summary>
        /// 切换 KHR_materials_variants 变体:
        /// 把引用了带映射材质的节点换成该变体的目标材质。
        /// 已进渲染工厂的节点需重新入组(先按旧材质摘除,再按新材质注册,
        /// 因为混合/双面材质可能属于不同管线的工厂)。
        /// </summary>
        /// <param name="nodes">当前加载的节点列表</param>
        /// <param name="variantIndex">目标变体索引(对应 _variantNames 下标)</param>
        /// <returns>true 表示至少有一个节点完成了材质切换</returns>
        bool        applyVariant(Nodes& nodes,int variantIndex)
        {
            UNUSED(nodes);
            if (variantIndex < 0 || variantIndex >= (int)_variantNames.size())
                return  false;
            FEScene*    scene   =   _ctx.scene();
            bool        applied =   false;
            for (auto& var : _variantNodes)
            {
                auto&   node    =   var.first;
                auto    mitr    =   _variantMappings.find(var.second);
                if (mitr == _variantMappings.end())
                    continue;
                /// 查找该变体的目标材质
                Material    newMat  =   nullptr;
                for (auto& mapping : mitr->second)
                {
                    if (mapping.first != variantIndex)
                        continue;
                    auto    mItr    =   _variantMaterials.find(mapping.second);
                    if (mItr != _variantMaterials.end())
                        newMat  =   mItr->second;
                    break;
                }
                if (newMat == nullptr || node->material() == newMat)
                    continue;
                /// 节点是否已注册到渲染工厂
                bool    inFactory   =   false;
                if (node->mesh())
                {
                    for (auto& pri : node->mesh()->primitives())
                    {
                        if (pri && pri->factory())
                        {
                            inFactory   =   true;
                            break;
                        }
                    }
                }
                if (scene != nullptr && inFactory)
                {
                    /// 拷贝工厂列表(FERef 的 const operator-> 返回 const 指针,无法调 removeNode)
                    RFactorys   factories  =   scene->factoryMgr().objects();
                    size_t      removed     =   0;
                    for (auto& factory : factories)
                        removed +=  factory->removeNode(node);
                    node->setMaterial(newMat.get());
                    auto    results =   FEFactoryRender::addNodesToFactory(*scene,{node});
                    for (auto& ret : results)
                        scene->factoryMgr().addObject(ret);
                }
                else
                {
                    node->setMaterial(newMat.get());
                }
                applied =   true;
            }
            return  applied;
        }
        /// <summary>
        /// 变体名表(KHR_materials_variants),顺序即变体索引
        /// </summary>
        /// <returns>变体名列表(只读引用)</returns>
        const   Strings&    variantNames() const
        {
            return  _variantNames;
        }
        /// <summary>
        /// 解码 glTF URI 中的百分号转义(%20 等),得到可直接访问的文件名
        /// </summary>
        /// <param name="uri">glTF 中的原始 URI 字符串</param>
        /// <returns>解码后的路径字符串</returns>
        static  String  decodeUri(const String& uri)
        {
            auto    hexValue    =   [](char ch)->int
            {
                if (ch >= '0' && ch <= '9') return  ch - '0';
                if (ch >= 'a' && ch <= 'f') return  ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return  ch - 'A' + 10;
                return  -1;
            };
            String  result;
            result.reserve(uri.size());
            for (size_t i = 0; i < uri.size(); ++i)
            {
                if (uri[i] == '%' && i + 2 < uri.size())
                {
                    const int   hi  =   hexValue(uri[i + 1]);
                    const int   lo  =   hexValue(uri[i + 2]);
                    if (hi >= 0 && lo >= 0)
                    {
                        result.push_back(char((hi << 4) | lo));
                        i += 2;
                        continue;
                    }
                }
                result.push_back(uri[i]);
            }
            return  result;
        }
        /// <summary>
        /// 是否绝对路径:以 / 或 \ 开头,或形如 C:/ (盘符)
        /// </summary>
        /// <param name="path">待判断的路径</param>
        /// <returns>true 表示绝对路径</returns>
        static  bool    isAbsolutePath(const String& path)
        {
            if (path.empty())
                return  false;
            if (path[0] == '/' || path[0] == '\\')
                return  true;
            return  path.size() > 1 && path[1] == ':';
        }
        /// <summary>
        /// 生成 glTF 图像的来源对象(纹理只引用它,不再克隆展开后的像素):
        ///   1. 外部 uri          → FEFileBuffer(直接读取原始压缩字节)
        ///   2. bufferView(glb)  → FEFileBuffer(截取内嵌的原始压缩字节)
        ///   3. data URI          → FEFileBuffer(base64 解出原始压缩字节)
        ///   4. 其它(解码像素可用) → FEImage(CPU 图像,体积大但保证不丢图)
        /// </summary>
        /// <param name="model">glTF 模型数据(取内嵌 bufferView)</param>
        /// <param name="image">glTF 图像定义</param>
        /// <param name="imageIndex">图像索引(用于生成默认名称)</param>
        /// <returns>纹理来源对象(FEFileBuffer 或 FEImage),无法生成时返回 nullptr</returns>
        Object      createImageSource(const tinygltf::Model& model,const tinygltf::Image& image,int imageIndex)
        {
            const   String  name    =   image.name.empty() ? ("image_" + std::to_string(imageIndex)) : image.name;
            /// 1. 外部文件(uri 相对 glTF 文件目录)
            if (!image.uri.empty() && !tinygltf::IsDataURI(image.uri))
            {
                /// URI 可能是相对路径且带百分号转义(%20 等),解码后再拼目录
                String  fileName    =   decodeUri(image.uri);
                if (!_currentDir.empty() && !isAbsolutePath(fileName))
                    fileName    =   _currentDir + "/" + fileName;
                auto    buffer  =   FEFileBuffer::loadFile(_ctx,fileName.c_str());
                if (buffer != nullptr)
                    return  Object(buffer.get());
            }
            /// 2. .glb 内嵌在 bufferView 中的图片
            if (image.bufferView >= 0 && image.bufferView < (int)model.bufferViews.size())
            {
                const auto& bView   =   model.bufferViews[image.bufferView];
                if (bView.buffer >= 0 && bView.buffer < (int)model.buffers.size())
                {
                    const auto&     buffer  =   model.buffers[bView.buffer];
                    const size_t    offset  =   size_t(bView.byteOffset);
                    if (offset < buffer.data.size() && offset + size_t(bView.byteLength) <= buffer.data.size())
                        return  Object(FEFileBuffer::create(_ctx,buffer.data.data() + offset,size_t(bView.byteLength),name).get());
                }
            }
            /// 3. data URI(把 base64 里的原始压缩字节取出来)
            if (tinygltf::IsDataURI(image.uri))
            {
                uint8s  bytes;
                String  mimeType;
                if (tinygltf::DecodeDataURI(&bytes,mimeType,image.uri,0,false) && !bytes.empty())
                    return  Object(FEFileBuffer::create(_ctx,bytes.data(),bytes.size(),name).get());
            }
            /// 4. 回退:已解码像素转成 CPU 图像(RGB 补 alpha=255)
            if (image.width <= 0 || image.height <= 0 || (image.component != 3 && image.component != 4))
                return  nullptr;
            if (image.image.empty())
                return  nullptr;
            ImagePtr    cpuImage    =   new FEImage(_ctx);
            FEImage::CreateInfo     ci;
            ci._extent  =   uint3(uint32(image.width),uint32(image.height),1);
            ci._format  =   FMT_R8G8B8A8_UNORM;
            ci._layers  =   1;
            ci._levels  =   1;
            ci._align   =   4;
            if (!cpuImage->create(ci))
                return  nullptr;
            auto            plane   =   cpuImage->plane(0,0);
            const size_t    count   =   size_t(image.width) * size_t(image.height);
            const uint8*    pixels  =   image.image.data();
            for (size_t p = 0; p < count; ++p)
            {
                uint8*  dst =   plane.dataOffset<uint8>(uint32(p / uint32(image.width)),uint32(p % uint32(image.width)));
                if (image.component == 4)
                    memcpy(dst,pixels + p * 4,4);
                else
                {
                    dst[0]  =   pixels[p * 3 + 0];
                    dst[1]  =   pixels[p * 3 + 1];
                    dst[2]  =   pixels[p * 3 + 2];
                    dst[3]  =   255;
                }
            }
            return  Object(cpuImage.get());
        }
        /// <summary>
        /// 取 glTF 图像对应的外部文件路径(内嵌 bufferView / data URI 返回 false)。
        /// 只有外部图片文件才有"跨瓦片共享"的复用价值,可作为纹理缓存键的来源。
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="imageIndex">glTF image 索引</param>
        /// <param name="path">输出拼接后的文件路径</param>
        /// <returns>true 表示是外部文件图片</returns>
        bool    imageFilePath(const tinygltf::Model& model,int imageIndex,String& path) const
        {
            if (imageIndex < 0 || imageIndex >= (int)model.images.size())
                return  false;
            const auto& image = model.images[imageIndex];
            if (image.uri.empty() || tinygltf::IsDataURI(image.uri))
                return  false;
            String  fileName    =   decodeUri(image.uri);
            if (!_currentDir.empty() && !isAbsolutePath(fileName))
                fileName    =   _currentDir + "/" + fileName;
            path    =   fileName;
            return  true;
        }
        /// <summary>
        /// 由 glTF 图像创建纹理:保存原始压缩字节(FEFileBuffer)作为来源,
        /// 并据此解码上传(含 mip 链);来源不可用时回退到解码后的 CPU 图像。
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="imageIndex">glTF image 索引</param>
        /// <param name="magFilter">放大过滤模式</param>
        /// <param name="minFilter">缩小过滤模式</param>
        /// <param name="addressMode">寻址模式</param>
        /// <param name="mips">mip 层数,0 表示按来源生成完整链</param>
        /// <param name="targetFormat">目标纹理格式(FMT_NONE 表示不转换)</param>
        /// <returns>创建出的纹理,失败返回 nullptr</returns>
        TexPtr      createTextureFromImage(   const tinygltf::Model&  model
                                          ,   int                     imageIndex
                                          ,   FEFilter                magFilter
                                          ,   FEFilter                minFilter
                                          ,   FEAddressMode           addressMode
                                          ,   uint                    mips
                                          ,   FEFormat                targetFormat = FMT_NONE)
        {
            if (imageIndex < 0 || imageIndex >= (int)model.images.size())
                return  nullptr;
            Object  source  =   createImageSource(model,model.images[imageIndex],imageIndex);
            if (source == nullptr)
                return  nullptr;
            /// 内容键:来源字节指纹 + 采样/格式参数。不同 image/texture 索引指向
            /// 相同内容时共享同一纹理实例,避免重复解码与上传
            const   FEMd5Key    content =   FETexture::sourceFingerprint(source);
            FEMd5Key            key;
            if (!content.isNull())
            {
                FEMD5   md5;
                md5.init();
                md5.update(content.data(),unsigned(sizeof(content)));
                const   uint32  options[]   =   {uint32(magFilter),uint32(minFilter),uint32(addressMode)
                                                ,uint32(mips),uint32(targetFormat)};
                md5.update(options,unsigned(sizeof(options)));
                md5.finalize();
                key =   md5.getKey();
                auto    itr =   _texContentCache.find(key);
                if (itr != _texContentCache.end())
                    return  itr->second;
            }
            TexPtr  tex =   FETextureHelper::createFromSource(_ctx,source,magFilter,minFilter,addressMode,mips,targetFormat);
            /// 内容不可判定(未知来源类型)时不做缓存,只按索引复用
            if (tex != nullptr && !key.isNull())
                _texContentCache.emplace(key,tex);
            return  tex;
        }
        /// <summary>
        /// 按 glTF texture 索引获取/创建纹理(带缓存,多张贴图共享同一 image 时只上传一次)
        /// 采样模式取自 model.samplers:magFilter/minFilter → FEFilter,wrapS → FEAddressMode;
        /// minFilter 显式声明为"非 mipmap"变体时不生成 mip 链,其余情况(含未指定)生成完整链
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="texIndex">glTF texture 索引</param>
        /// <returns>引擎纹理,索引非法或创建失败返回 nullptr</returns>
        TexPtr      getOrCreateTexture(const tinygltf::Model& model,int texIndex)
        {
            if (texIndex < 0 || texIndex >= (int)model.textures.size())
                return  nullptr;
            auto    itr =   _texCache.find(texIndex);
            if (itr != _texCache.end())
                return  itr->second;
            const auto& texture =   model.textures[texIndex];

            FEFilter        magFilter   =   FILTER_LINEAR;
            FEFilter        minFilter   =   FILTER_LINEAR;
            FEAddressMode   addressMode =   ADDRESS_REPEAT;
            /// 0 = 按来源生成完整 mip 链;1 = 不使用 mipmap
            uint            mips        =   0;
            if (texture.sampler >= 0 && texture.sampler < (int)model.samplers.size())
            {
                const auto& sampler =   model.samplers[texture.sampler];
                if (sampler.magFilter == TINYGLTF_TEXTURE_FILTER_NEAREST)
                    magFilter   =   FILTER_NEAREST;
                switch (sampler.minFilter)
                {
                case TINYGLTF_TEXTURE_FILTER_NEAREST:
                case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_NEAREST:
                case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_LINEAR:
                    minFilter   =   FILTER_NEAREST;
                    break;
                default:
                    minFilter   =   FILTER_LINEAR;
                    break;
                }
                /// 显式指定不带 mipmap 的过滤(9728/9729)时关闭 mip 链;-1(未指定)保持默认完整链
                if  (sampler.minFilter == TINYGLTF_TEXTURE_FILTER_NEAREST
                     || sampler.minFilter == TINYGLTF_TEXTURE_FILTER_LINEAR)
                    mips    =   1;
                switch (sampler.wrapS)
                {
                case TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT:
                    addressMode =   ADDRESS_MIRRORED_REPEAT;
                    break;
                case TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE:
                    addressMode =   ADDRESS_CLAMP_TO_EDGE;
                    break;
                default:
                    addressMode =   ADDRESS_REPEAT;
                    break;
                }
            }

            /// 显式配置优先于 sampler:1=强制完整链,0=不使用 mipmap
            if  (_mipMode > 0)
                mips    =   0;
            else if (_mipMode == 0)
                mips    =   1;

            /// ---- 纹理缓存:外部图片按 路径+mtime+大小+采样/格式参数 复用 ----
            /// 内嵌(bufferView)/data URI 的图片天然随所在 glb 走内容缓存,
            /// 单独建纹理键没有复用价值,这里只处理外部图片文件
            String  texPath;
            String  texKey;
            uint64  texVersion  =   0;
            bool    cacheable   =   false;
            if  (_assetCache != nullptr
                 && texture.source >= 0
                 && imageFilePath(model,texture.source,texPath))
            {
                const   String  options =   std::to_string(int(magFilter))      + "|"
                                        +   std::to_string(int(minFilter))      + "|"
                                        +   std::to_string(int(addressMode))    + "|"
                                        +   std::to_string(mips)                + "|"
                                        +   std::to_string(int(_targetFormat));
                cacheable   =   FEAssetCache::contentKey(texPath,options,texKey,texVersion);
            }
            if  (cacheable)
            {
                TexPtr  cached;
                if  (_assetCache->acquireTexture(texKey,cached) && cached != nullptr)
                {
                    _texCache[texIndex] =   cached;
                    return  cached;
                }
            }
            TexPtr      tex;
            if (texture.source >= 0 && texture.source < (int)model.images.size())
                tex =   createTextureFromImage(model,texture.source,magFilter,minFilter,addressMode,mips,_targetFormat);
            if  (cacheable && tex != nullptr)
            {
                /// 记账按顶层 RGBA8 估算;完整 mip 链约为顶层的 4/3
                uint64  texBytes    =   uint64(tex->width()) * uint64(tex->height()) * 4ull;
                if  (mips == 0)
                    texBytes    =   texBytes * 4ull / 3ull;
                _assetCache->stageTexture(texKey,tex,texBytes,texVersion);
            }
            _texCache[texIndex] =   tex;
            return  tex;
        }
        /// <summary>
        /// 纹理数组名称归一化:忽略 '.' '_' 空白与大小写
        /// (glTF 里 node 名常为 bush_01_002、mesh 名为 bush_01.002,需要能匹配同一层)
        /// </summary>
        /// <param name="name">原始名称</param>
        /// <returns>归一化后的名称</returns>
        static  String  normalizeTexName(const String& name)
        {
            String  out;
            out.reserve(name.size());
            for (char c : name)
            {
                if (c == '.' || c == '_' || c == ' ' || c == '\t')
                    continue;
                out.push_back(char(std::tolower(static_cast<unsigned char>(c))));
            }
            return  out;
        }
        /// <summary>
        /// 从 2D 数组图像中取出一层,生成单层 CPU 图像(保留完整 mip 链)
        /// </summary>
        /// <param name="src">源数组图像(FEImageHelper::loadKtx 读入,_layers>1)</param>
        /// <param name="layer">层索引</param>
        /// <returns>单层图像,失败返回 nullptr</returns>
        ImagePtr    sliceImageLayer(const FEImage& src,uint32 layer)
        {
            const auto&     ci          =   src.cInfo();
            const uint32    layerCount  =   ci._layers ? ci._layers : 1;
            const uint32    levels      =   ci._levels ? ci._levels : 1;
            const uint32    pixelByte   =   FEFormatHelper::sizeOf(ci._format);
            if (layer >= layerCount || pixelByte == 0)
                return  nullptr;
            ImagePtr        dst         =   new FEImage(_ctx);
            FEImage::CreateInfo sc;
            sc._extent  =   ci._extent;
            sc._format  =   ci._format;
            sc._layers  =   1;
            sc._levels  =   ci._levels;
            sc._align   =   ci._align;
            if (!dst->create(sc))
                return  nullptr;
            for (uint32 level = 0; level < levels; ++level)
            {
                auto    s   =   src.plane(level,layer);
                auto    d   =   dst->plane(level,0);
                if (s._buffer == nullptr || d._buffer == nullptr)
                    return  nullptr;
                const size_t    rowByte =   size_t(s.width()) * pixelByte;
                for (uint32 y = 0; y < s.height(); ++y)
                    std::memcpy(d.dataOffset<uint8>(y,0),s.dataOffset<uint8>(y,0),rowByte);
            }
            return  dst;
        }
        /// <summary>
        /// 外部纹理数组导入(sidecar):glTF 不支持 2D 数组,模型也可能没有 images/textures
        /// 引用,此时读取 &lt;模型文件名&gt;.texarray.json:
        ///   { "textureArray":"textures/plants.ktx", "alphaMode":"MASK", "alphaCutoff":0.5,
        ///     "layers":["trop_shrub_05","bush_01.002", ...] }
        /// layers 下标即数组层号,按 mesh 名(归一化)匹配;命中的材质若没有 baseColor 贴图,
        /// 就把该层拆成普通 2D 贴图挂到 baseColor,并按配置设置 alpha 裁剪。
        /// 全程不依赖着色器/管线改动(引擎纹理助手只支持 1/6 层)
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="matMap">glTF 材质索引 → 引擎材质</param>
        /// <param name="modelFileName">模型文件全路径(用于定位同目录 sidecar)</param>
        void        applyTextureArray(const tinygltf::Model& model,MaterialIndex& matMap,const String& modelFileName)
        {
            const   String  sidecarName =   FEFileSystem::fileName(modelFileName.c_str()) + ".texarray.json";
            const   fs::path sidecarPath=   fs::path(_currentDir) / sidecarName;
            if  (!FEFileSystem::fileExists(sidecarPath.string()))
                return;
            std::ifstream   file(sidecarPath);
            if  (!file.is_open())
                return;
            nlohmann::json  cfg;
            try
            {
                file  >>  cfg;
            }
            catch (...)
            {
                return;
            }
            if  (!cfg.is_object())
                return;
            auto            itrArray    =   cfg.find("textureArray");
            auto            itrLayers   =   cfg.find("layers");
            if  (itrArray == cfg.end() || itrLayers == cfg.end()
                 || !itrArray->is_string() || !itrLayers->is_array() || itrLayers->empty())
                return;
            const   auto&   layersJson  =   *itrLayers;

            /// 相对路径按模型所在目录解析
            fs::path        arrayPath   =   fs::path(itrArray->get<String>());
            if  (arrayPath.is_relative())
                arrayPath   =   fs::path(_currentDir) / arrayPath;
            /// alpha 裁剪:sidecar 声明 MASK 时对所有导入的材质生效
            float   alphaCutoff =   0.0f;
            auto    itrAlphaMode=   cfg.find("alphaMode");
            if  (itrAlphaMode != cfg.end() && itrAlphaMode->is_string()
                 && itrAlphaMode->get<String>() == "MASK")
                alphaCutoff =   cfg.value("alphaCutoff",0.5f);

            ImagePtr    arrayImage  =   FEImageHelper::loadKtx(_ctx,arrayPath.string().c_str(),FMT_R8G8B8A8_UNORM);
            if  (arrayImage == nullptr)
                return;
            const uint32    layerCount  =   arrayImage->cInfo()._layers;
            if  (layerCount <= 1)
                return;     /// 不是数组,交由普通 glTF 贴图流程处理

            std::map<String,uint32>     nameToLayer;
            for (uint32 i = 0; i < uint32(layersJson.size()) && i < layerCount; ++i)
            {
                if (layersJson[i].is_string())
                    nameToLayer[normalizeTexName(layersJson[i].get<String>())] = i;
            }

            /// 同一层只拆一次,多个材质共享
            std::map<uint32,TexPtr>     sliced;
            for (size_t mi = 0; mi < model.meshes.size(); ++mi)
            {
                const auto& mesh    =   model.meshes[mi];
                auto        itr     =   nameToLayer.find(normalizeTexName(mesh.name));
                if  (itr == nameToLayer.end() || mesh.primitives.empty())
                    continue;
                const int   matIndex=   mesh.primitives[0].material;
                if  (matIndex < 0 || matIndex >= (int)model.materials.size())
                    continue;
                auto        matItr  =   matMap.find(matIndex);
                if  (matItr == matMap.end() || matItr->second == nullptr)
                    continue;
                auto*       pbr     =   matItr->second->cast<FEMaterialPBR>();
                if  (pbr == nullptr)
                    continue;
                /// 已有 baseColor 贴图时不覆盖
                if  (model.materials[matIndex].pbrMetallicRoughness.baseColorTexture.index >= 0)
                    continue;
                TexPtr&     tex     =   sliced[itr->second];
                if  (tex == nullptr)
                {
                    ImagePtr    slice   =   sliceImageLayer(*arrayImage,itr->second);
                    if  (slice == nullptr)
                        continue;
                    tex =   FETextureHelper::create(_ctx,*slice,FILTER_LINEAR,FILTER_LINEAR,ADDRESS_REPEAT);
                }
                if  (tex == nullptr)
                    continue;
                pbr->setBaseColorMap(tex);
                if  (alphaCutoff > 0.0f)
                    pbr->setAlphaCutoff(alphaCutoff);
            }
        }
        /// <summary>
        /// 解析 glTF 动画:把 TRS 通道转换为绑定到节点的 FEAnimation clip
        /// (playback 名为 模型名_clip 名,避免不同模型的同名动画互相覆盖)
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="animas">动画缓存(动画索引×偏移+节点索引 → 动画组件)</param>
        /// <param name="nodeMap">glTF 节点索引 → 引擎节点</param>
        /// <param name="modelName">模型名(作为 playback 名前缀)</param>
        void        createNodeAnimation(   tinygltf::Model&  model
                                       ,   AnimatonIndex&    animas
                                       ,   NodeIndex&        nodeMap
                                       ,   const String&     modelName)
        {
            using       MapTime     =   std::map<int,RealsObject>;

            MapTime     timeMap;
            auto&       gltfAnim    =   model.animations;
            for (size_t animationIndex = 0;animationIndex < gltfAnim.size();++animationIndex)
            {
                auto&       var         =   gltfAnim[animationIndex];
                /// 动画名用于在 FEAnimationSys 中按 clip 分组播放
                const       String  animationName   =   var.name.empty()
                                                    ?   ("animation_" + std::to_string(animationIndex))
                                                    :   var.name;
                /// playback 名 = 模型名 + clip 名,避免不同模型的 Idle/Run 混进同一个播放器
                const       String  clipName    =   modelName.empty()
                                                ?   animationName
                                                :   (modelName + "_" + animationName);
                for (auto& channel: var.channels)
                {
                    auto    itr    =   nodeMap.find(channel.target_node);
                    if (itr == nodeMap.end())
                        continue;
                    Node    node    =   itr->second;

                    /// 只处理 TRS 通道:其它路径(如 morph weights)暂不支持,
                    /// 提前跳过,避免创建出没有 track 的空 clip
                    const   bool    isTRS   =   channel.target_path == "translation"
                                            ||  channel.target_path == "rotation"
                                            ||  channel.target_path == "scale";
                    if (!isTRS)
                        continue;

                    /// 同一节点在不同 glTF 动画中必须是独立的 FEAnimation/clip,
                    /// 否则多个动画的 track 会合并进同一个 clip 相互覆盖
                    const   int         animKey =   int(animationIndex) * 100000 + channel.target_node;
                    Animation   anim            =   animas[animKey];
                    if (anim == nullptr)
                    {
                        anim    =   new FEAnimation(_ctx);
                        anim->setName(clipName);
                        AnimClip    clip    =   new FEAnimClip(_ctx);
                        anim->setClip(clip);
                        bool    result  =   node->addComponent(anim.get());
                        UNUSED(result);
                        assert(result);
                        animas[animKey] =   anim;
                    }
                    AnimClip        clip        =   anim->clip();
                    const auto  samplerId       =   channel.sampler;
                    const auto& sampler         =   var.samplers[samplerId];

                    const auto& inputAccessor   =   model.accessors[sampler.input];
                    const auto& inputView       =   model.bufferViews[inputAccessor.bufferView];
                    const auto& inputBuffer     =   model.buffers[inputView.buffer];

                    const auto& outputAccessor  =   model.accessors[sampler.output];
                    const auto& outputView      =   model.bufferViews[outputAccessor.bufferView];
                    const auto& outputBuffer    =   model.buffers[outputView.buffer];

                    RealsObject timeLine        =   nullptr;
                    auto        timeItr         =   timeMap.find(sampler.input);
                    if (timeItr == timeMap.end())
                    {
                        timeLine    =   createTimeLine(inputAccessor,inputView,inputBuffer);
                        if (timeLine == nullptr)
                        {
                            node->removeComponent(anim.get());
                            /// 组件已摘除,缓存必须同步清理,否则后续通道会复用一个
                            /// 已经脱钩的动画,导致该节点的动画永久失效
                            animas.erase(animKey);
                        }
                        else
                            timeMap[sampler.input]  =   timeLine;
                    }
                    else
                    {
                        timeLine    =   timeItr->second;
                    }
                    if (timeLine == nullptr)
                        continue;
                    if (channel.target_path == "translation")
                        createTransTrack(outputAccessor,outputView,outputBuffer,clip,timeLine);
                    else if (channel.target_path == "scale")
                        createScaleTrack(outputAccessor,outputView,outputBuffer,clip,timeLine);
                    else if (channel.target_path == "rotation")
                        createQuatTrack(outputAccessor,outputView,outputBuffer,clip,timeLine);
                }
            }
        }
        /// <summary>
        /// 材质动画(animation pointer 扩展)暂未实现,仅尝试打印解析到的 pointer 字段
        /// </summary>
        /// <param name="">未命名的采样器参数(暂未使用)</param>
        /// <param name="channel">glTF 动画通道(读取其 target_extensions)</param>
        void        createMaterialAnim(const tinygltf::AnimationSampler&,const tinygltf::AnimationChannel& channel)
        {
            for (auto& var : channel.target_extensions)
            {
                const tinygltf::Value& extValue = var.second;

                // 3. 尝试获取 "pointer" 字段
                if (extValue.Has("pointer"))
                {
                    // 4. 检查字段类型并获取字符串值
                    const tinygltf::Value& pointerValue = extValue.Get("pointer");
                    if (pointerValue.IsString()) {
                        std::string pointer = pointerValue.Get<std::string>();
                        std::cout << "Found animation pointer: " << pointer << std::endl;
                        // 这里，你就可以用这个指针字符串去做进一步处理了
                    }
                }
            }
        }
        /// <summary>
        /// 把关键帧时间 accessor(float/double 标量)读入时间轴对象
        /// </summary>
        /// <param name="accessor">时间数据 accessor</param>
        /// <param name="view">时间数据所在 bufferView</param>
        /// <param name="buffer">时间数据所在 buffer</param>
        /// <returns>时间轴对象,类型不支持时返回 nullptr</returns>
        RealsObject createTimeLine(   const tinygltf::Accessor&   accessor
                                  ,   const tinygltf::BufferView& view
                                  ,   const tinygltf::Buffer&     buffer)
        {
            RealsObject timeLine    =   nullptr;
            switch (accessor.type)
            {
            case TINYGLTF_TYPE_SCALAR:
                switch (accessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        timeLine    =   new FERealsObject(_ctx);
                        readValues<real,float>(accessor,view,buffer,timeLine->values());
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                        timeLine    =   new FERealsObject(_ctx);
                        readValues<real,real>(accessor,view,buffer,timeLine->values());
                    }
                    break;
                default:
                    assert(0!=0 && "error!");
                    break;
                }
                break;
            }
            return  timeLine;
        }

        /// <summary>
        /// 创建平移轨道:按 accessor 分量类型(VEC3)写入 PROP_TRANSFORM_XYZ,
        /// 标量 VEC2 时拆成 X/Y 两条轨道
        /// </summary>
        /// <param name="accessor">平移数据 accessor</param>
        /// <param name="view">数据所在 bufferView</param>
        /// <param name="buffer">数据所在 buffer</param>
        /// <param name="clip">目标动画片段</param>
        /// <param name="times">关键帧时间轴</param>
        /// <returns>true 表示轨道创建成功</returns>
        bool    createTransTrack(   const tinygltf::Accessor&   accessor
                                ,   const tinygltf::BufferView& view
                                ,   const tinygltf::Buffer&     buffer
                                ,   AnimClip                    clip
                                ,   RealsObject                 times)
        {
            switch (accessor.type)
            {
            case TINYGLTF_TYPE_SCALAR:
                switch (accessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        RealsObject     values  =   new FERealsObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_TRANSFORM_X);
                        readValues<real,float>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        RealsObject     values  =   new FERealsObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_TRANSFORM_X);
                        readValues<real,real>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                default:
                    assert(0!=0);
                    return  false;
                }
                break;
            case TINYGLTF_TYPE_VEC2:
                switch (accessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        {
                            KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                            RealsObject     values  =   new FERealsObject(_ctx);
                            track->setTimeObject(times);
                            track->setValueObject(values);
                            track->setPropertyIndex(PROP_TRANSFORM_X);
                            readValues<real,float>(accessor,view,buffer,values->values());
                            clip->addTrack(track);
                        }
                        {
                            KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                            RealsObject     values  =   new FERealsObject(_ctx);
                            track->setTimeObject(times);
                            track->setValueObject(values);
                            track->setPropertyIndex(PROP_TRANSFORM_Y);
                            readValues<real,float>(accessor,view,buffer,values->values());
                            clip->addTrack(track);
                        }
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                       {
                            KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                            RealsObject     values  =   new FERealsObject(_ctx);
                            track->setTimeObject(times);
                            track->setValueObject(values);
                            track->setPropertyIndex(PROP_TRANSFORM_X);
                            readValues<real,real>(accessor,view,buffer,values->values());
                            clip->addTrack(track);
                       }
                       {
                           KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                           RealsObject     values  =   new FERealsObject(_ctx);
                           track->setTimeObject(times);
                           track->setValueObject(values);
                           track->setPropertyIndex(PROP_TRANSFORM_Y);
                           readValues<real,real>(accessor,view,buffer,values->values());
                           clip->addTrack(track);
                       }
                    }
                    break;
                default:
                    assert(0!=0);
                    return  false;
                }
                break;
            case TINYGLTF_TYPE_VEC3:
                switch (accessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        Real3sObject    values  =   new FEReal3sObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_TRANSFORM_XYZ);
                        readValues<real3,float3>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        Real3sObject    values  =   new FEReal3sObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_TRANSFORM_XYZ);
                        readValues<real3,real3>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                default:
                    assert(0!=0);
                    return  false;
                }
                break;
            default:
                assert(0!=0);
                return  false;
            }
            return  true;
        }
        /// <summary>
        /// 创建缩放轨道:VEC3 写入 PROP_SCALE_XYZ,标量写入 PROP_SCALE_X
        /// (VEC2 缩放暂不支持,直接返回失败)
        /// </summary>
        /// <param name="accessor">缩放数据 accessor</param>
        /// <param name="view">数据所在 bufferView</param>
        /// <param name="buffer">数据所在 buffer</param>
        /// <param name="clip">目标动画片段</param>
        /// <param name="times">关键帧时间轴</param>
        /// <returns>true 表示轨道创建成功</returns>
        bool    createScaleTrack(   const tinygltf::Accessor&   accessor
                                ,   const tinygltf::BufferView& view
                                ,   const tinygltf::Buffer&     buffer
                                ,   AnimClip                    clip
                                ,   RealsObject                 times)
        {
            switch (accessor.type)
            {
            case TINYGLTF_TYPE_SCALAR:
                switch (accessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        /// 引擎的缩放属性类型是 real(PROP_SCALE_X 取 real),轨道必须存 real
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        RealsObject     values  =   new FERealsObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_SCALE_X);
                        readValues<real,float>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        RealsObject     values  =   new FERealsObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_SCALE_X);
                        readValues<real,real>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                default:
                    assert(0!=0);
                    return  false;
                }
                break;
            case TINYGLTF_TYPE_VEC2:
                switch (accessor.componentType)
                {
                /// case TINYGLTF_COMPONENT_TYPE_FLOAT:
                ///     {
                ///         KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                ///         Float2sObject   values  =   new FEFloat2sObject(_ctx);
                ///         track->setTimeObject(times);
                ///         track->setValueObject(values);
                ///         track->setPropertyIndex(PROP_SCALE_XY);
                ///         readValues<float2,float2>(accessor,view,buffer,values->values());
                ///         clip->addTrack(track);
                ///     }
                ///     break;
                /// case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                ///     {
                ///         KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                ///         Float2sObject   values  =   new FEFloat2sObject(_ctx);
                ///         track->setTimeObject(times);
                ///         track->setValueObject(values);
                ///         track->setPropertyIndex(PROP_SCALE_XY);
                ///         readValues<float2,real2>(accessor,view,buffer,values->values());
                ///         clip->addTrack(track);
                ///     }
                ///     break;
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    assert(0!=0);
                    return  false;
                }
                break;
            case TINYGLTF_TYPE_VEC3:
                switch (accessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        /// PROP_SCALE_XYZ 取 real3,轨道必须存 real3
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        Real3sObject    values  =   new FEReal3sObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_SCALE_XYZ);
                        readValues<real3,float3>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        Real3sObject    values  =   new FEReal3sObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_SCALE_XYZ);
                        readValues<real3,real3>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                default:
                    assert(0!=0);
                    return  false;
                }
                break;
            default:
                assert(0!=0);
                return  false;
            }
            return  true;
        }
        /// <summary>
        /// 创建旋转轨道:VEC4 四元数写入 PROP_QUAT
        /// </summary>
        /// <param name="accessor">旋转数据 accessor</param>
        /// <param name="view">数据所在 bufferView</param>
        /// <param name="buffer">数据所在 buffer</param>
        /// <param name="clip">目标动画片段</param>
        /// <param name="times">关键帧时间轴</param>
        /// <returns>true 表示轨道创建成功</returns>
        bool    createQuatTrack(   const tinygltf::Accessor&   accessor
                               ,   const tinygltf::BufferView& view
                               ,   const tinygltf::Buffer&     buffer
                               ,   AnimClip                    clip
                               ,   RealsObject                 times)
        {
            switch (accessor.type)
            {
            case TINYGLTF_TYPE_VEC4:
                switch (accessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        QuatfsObject    values  =   new FEQuatfsObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_QUAT);
                        readValues<quatf,quatf>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                        KeyFrameTrack   track   =   new FEKeyFrameTrack(_ctx);
                        QuatfsObject    values  =   new FEQuatfsObject(_ctx);
                        track->setTimeObject(times);
                        track->setValueObject(values);
                        track->setPropertyIndex(PROP_QUAT);
                        readValues<quatf,quatr>(accessor,view,buffer,values->values());
                        clip->addTrack(track);
                    }
                    break;
                default:
                    assert(0!=0);
                    return  false;
                }
                break;
            default:
                assert(0!=0);
                return  false;
            }
            return  true;
        }

        /// <summary>
        /// 读取数据
        /// </summary>
        /// <typeparam name="TValue">存储类型</typeparam>
        /// <typeparam name="SValue">数据源数据类型</typeparam>
        /// <param name="accessor">访问器</param>
        /// <param name="view">buffer view</param>
        /// <param name="buffer">数据缓冲区</param>
        /// <param name="values">结果数据</param>
        template<typename TValue,typename SValue>
        void    readValues(   const tinygltf::Accessor&   accessor
                          ,   const tinygltf::BufferView& view
                          ,   const tinygltf::Buffer&     buffer
                          ,   std::vector<TValue>&        values)
        {
            const auto      pBuffer     =   &buffer.data[view.byteOffset + accessor.byteOffset];
            const SValue*   pSource     =   (const SValue*)pBuffer;
            values.resize(accessor.count);
            for (size_t i = 0; i < accessor.count; ++i)
            {
                values[i]   =   (TValue)pSource[i];
            }
        }
        /// <summary>
        /// 按 glTF 材质索引获取/创建引擎材质(带缓存):
        /// 蒙皮网格强制使用独立的 pbrSkin 材质,普通网格按顶点属性选择 PBR/V3/V3C4 管线
        /// </summary>
        /// <param name="matMap">glTF 材质索引 → 引擎材质缓存</param>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="matIndex">glTF 材质索引(可为 -1)</param>
        /// <param name="mesh">使用该材质的网格(按顶点属性选管线)</param>
        /// <param name="skinned">是否为蒙皮网格</param>
        /// <returns>引擎材质,索引非法时返回 nullptr</returns>
        Material    getOrCreate(MaterialIndex& matMap,const tinygltf::Model& model, int matIndex,Mesh mesh,bool skinned = false)
        {
            /// 蒙皮网格使用独立的 pbrSkin 材质实例:
            /// 蒙皮矩阵 SBO 绑定在材质 set0 上,共享材质会让多个实例互相覆盖
            if (skinned)
            {
                if (matIndex < 0 || matIndex >= (int)model.materials.size())
                    return  nullptr;
                return  parseMaterialPBR(model,matIndex,"pbrSkin");
            }
            auto    itr =   matMap.find(matIndex);
            if (itr != matMap.end())
                return  itr->second;

            if (model.materials.empty())
            {
                auto    mat         =   new FEMaterialV3(_ctx);
                matMap[matIndex]    =   mat;
                return  mat;
            }
            if (matIndex < 0 || matIndex >= (int)model.materials.size())
                return  nullptr;
            if (mesh->slotBits().hasFlag(IS_VERTEX_NOR))
            {
                auto    mat         =   parseMaterialPBR(model,matIndex);
                matMap[matIndex]    =   mat;
                return  mat;
            }
            if (mesh->slotBits().hasFlag(IS_VERTEX_COLOR0))
            {
                auto    mat         =   parseMaterialV3C4(model,matIndex);
                matMap[matIndex]    =   mat;
                return  mat;
            }
            {
                auto    mat         =   parseMaterialV3(model,matIndex);
                matMap[matIndex]    =   mat;
                return  mat;
            }
        }

        /// <summary>
        /// 创建默认材质(FEMaterialV3C4):仅用于无材质的网格
        /// </summary>
        /// <param name="model">glTF 模型数据(暂未使用)</param>
        /// <param name="matIndex">glTF 材质索引(暂未使用)</param>
        /// <returns>新建的默认材质</returns>
        Material    parseMaterialV3(const tinygltf::Model& model, int matIndex)
        {
            UNUSED(model);
            UNUSED(matIndex);
            /// auto&       material    =   model.materials[matIndex];
            auto        sysMat      =   new FEMaterialV3C4(_ctx);
            return      sysMat;
        }
        /// <summary>
        /// 创建顶点色材质(FEMaterialV3):用于带 COLOR_0 且无法线的网格
        /// </summary>
        /// <param name="model">glTF 模型数据(暂未使用)</param>
        /// <param name="matIndex">glTF 材质索引(暂未使用)</param>
        /// <returns>新建的顶点色材质</returns>
        Material    parseMaterialV3C4(const tinygltf::Model& model, int matIndex)
        {
            UNUSED(model);
            UNUSED(matIndex);
           ///  auto&       material    =   model.materials[matIndex];
            auto        sysMat      =   new FEMaterialV3(_ctx);
            return      sysMat;
        }

        /// <summary>
        /// 创建倾斜摄影材质(FEMaterialTiles):只取 baseColor 贴图,
        /// 倾斜摄影纹理已烘焙光照,不再采样 PBR 贴图/参与光照计算
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="matIndex">glTF 材质索引</param>
        /// <returns>新建的倾斜摄影材质</returns>
        Material    parseMaterialTiles(const tinygltf::Model& model, int matIndex)
        {
            auto        sysMat      =   new FEMaterialTiles(_ctx);
            if (matIndex >= 0 && matIndex < (int)model.materials.size())
            {
                const auto& material    =   model.materials[matIndex];
                const auto& pbr         =   material.pbrMetallicRoughness;
                if (pbr.baseColorTexture.index >= 0)
                    sysMat->setTexture(getOrCreateTexture(model,pbr.baseColorTexture.index));
            }
            return      sysMat;
        }
        /// <summary>
        /// 解析 glTF 金属度-粗糙度材质:基础 PBR 因子、全套贴图(含 KHR_texture_transform)、
        /// KHR clearcoat/transmission/volume/iridescence 扩展,并按 alpha/双面选择管线变体
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="matIndex">glTF 材质索引</param>
        /// <param name="pipelinePrefix">材质管线前缀(蒙皮网格传 pbrSkin)</param>
        /// <returns>新建的 PBR 材质</returns>
        Material    parseMaterialPBR(const tinygltf::Model& model, int matIndex,const String& pipelinePrefix = "pbr")
        {
            auto        texTransform        =   [](const tinygltf::ExtensionMap& extensions,float2& vScale,float2& vTrans,float& radian)
            {
                /// 检查扩展是否存在
                auto extIt = extensions.find("KHR_texture_transform");
                if (extIt != extensions.end())
                {
                    // 3. 获取扩展数据对象
                    const auto& extension   =   extIt->second;
                    const auto& obj         =   extension.Get<tinygltf::Value::Object>();

                    // 4. 读取 scale 数组
                    auto itr = obj.find("scale");
                    if (itr != obj.end() && itr->second.IsArray())
                    {
                        const auto& datas = itr->second.Get<tinygltf::Value::Array>();
                        if (datas.size() >= 2)
                        {
                            double valU =   datas[0].GetNumberAsDouble();
                            double valV =   datas[1].GetNumberAsDouble();
                            vScale      =   float2(valU,valV);
                        }
                    }
                    itr = obj.find("offset");
                    if (itr != obj.end() && itr->second.IsArray())
                    {
                        const auto& datas = itr->second.Get<tinygltf::Value::Array>();
                        if (datas.size() >= 2)
                        {
                            double valU =   datas[0].GetNumberAsDouble();
                            double valV =   datas[1].GetNumberAsDouble();
                            vTrans      =   float2(valU,valV);
                        }
                    }
                    itr = obj.find("rotation");
                    if (itr != obj.end())
                    {
                        double valU =   itr->second.GetNumberAsDouble();
                        radian      =   float(valU);
                    }
                    return  true;
                }
                return  false;
            };
            auto        getEmissiveStrength =   [](const tinygltf::ExtensionMap& extensions)
            {
                auto extIt = extensions.find("KHR_materials_emissive_strength");
                if (extIt != extensions.end())
                {
                    // 3. 获取扩展数据对象
                    const auto& extension   =   extIt->second;
                    const auto& objs        =   extension.Get<tinygltf::Value::Object>();
                    auto itr = objs.find("emissiveStrength");
                    if (itr != objs.end())
                    {
                        double  val =   itr->second.GetNumberAsDouble();
                        return  float(val);
                    }

                }
                return  1.0f;
            };
            auto&       material    =   model.materials[matIndex];
            /// glTF alphaMode=MASK:用 alphaCutoff 做镂空裁剪(见下方 setAlphaCutoff)
            bool        bTest       =   material.alphaMode == "MASK";
            auto        alphaRef    =   (float)material.alphaCutoff;
            const auto& pbr         =   material.pbrMetallicRoughness;
            UNUSED(pbr);
            auto        pbrMat      =   new FEMaterialPBR(_ctx,pipelinePrefix);

            pbrMat->data()._value._emissive     =   float4(1,1,1,1);
            pbrMat->data()._value._diffuse      =   float4(1,1,1,1);
            pbrMat->data()._value._spacular     =   float4(1,1,1,1);
            pbrMat->data()._value._roughness    =   0.3f;
            pbrMat->data()._value._metallic     =   0.7f;

            for (size_t i = 0 ;i <  material.emissiveFactor.size(); ++ i)
                pbrMat->data()._value._emissive[(int)i]  =   (float)material.emissiveFactor[i];

            for (size_t i = 0 ;i < material.pbrMetallicRoughness.baseColorFactor.size(); ++ i)
                pbrMat->data()._value._diffuse[(int)i]   =   (float)material.pbrMetallicRoughness.baseColorFactor[i];

            pbrMat->data()._value._metallic     =   (float)material.pbrMetallicRoughness.metallicFactor;
            pbrMat->data()._value._roughness    =   (float)material.pbrMetallicRoughness.roughnessFactor;

            pbrMat->data().update();

            /// ===== 全套贴图(glTF 金属度-粗糙度工作流) =====
            /// baseColor / metallicRoughness / normal / occlusion / emissive
            /// KHR_texture_transform(UV 变换)逐贴图解析后通过 setUvTransform 下发,
            /// shader 侧 applyUvTr(slot, uv) 在采样前应用(槽序 = PBRTexSlot)
            auto        applyTexTr  =   [&](const tinygltf::ExtensionMap& extensions,FEMaterialPBR::PBRTexSlot slot)
            {
                float2  vScale(1.0f,1.0f), vTrans(0.0f,0.0f);
                float   radian  =   0.0f;
                if (texTransform(extensions,vScale,vTrans,radian))
                    pbrMat->setUvTransform(uint(slot),vScale,vTrans,radian);
            };
            if (pbr.baseColorTexture.index >= 0)
            {
                pbrMat->setBaseColorMap(getOrCreateTexture(model,pbr.baseColorTexture.index));
                applyTexTr(pbr.baseColorTexture.extensions,FEMaterialPBR::SLOT_BASECOLOR);
            }
            if (pbr.metallicRoughnessTexture.index >= 0)
            {
                pbrMat->setMetallicRoughnessMap(getOrCreateTexture(model,pbr.metallicRoughnessTexture.index));
                applyTexTr(pbr.metallicRoughnessTexture.extensions,FEMaterialPBR::SLOT_METALLICROUGH);
            }
            if (material.normalTexture.index >= 0)
            {
                pbrMat->setNormalMap(getOrCreateTexture(model,material.normalTexture.index));
                pbrMat->setNormalScale((float)material.normalTexture.scale);
                applyTexTr(material.normalTexture.extensions,FEMaterialPBR::SLOT_NORMAL);
            }
            if (material.occlusionTexture.index >= 0)
            {
                pbrMat->setOcclusionMap(getOrCreateTexture(model,material.occlusionTexture.index));
                pbrMat->setOcclusionStrength((float)material.occlusionTexture.strength);
                applyTexTr(material.occlusionTexture.extensions,FEMaterialPBR::SLOT_OCCLUSION);
            }
            if (material.emissiveTexture.index >= 0)
            {
                pbrMat->setEmissiveMap(getOrCreateTexture(model,material.emissiveTexture.index));
                applyTexTr(material.emissiveTexture.extensions,FEMaterialPBR::SLOT_EMISSIVE);
            }
            pbrMat->setEmissiveStrength(getEmissiveStrength(material.extensions));

            /// ===== KHR 材质扩展 =====
            auto    getExtFloat =   [](const tinygltf::ExtensionMap& extensions,const char* extName,const char* key,float defVal)
            {
                auto    extItr  =   extensions.find(extName);
                if (extItr == extensions.end())
                    return  defVal;
                const auto& obj =   extItr->second.Get<tinygltf::Value::Object>();
                auto    itr     =   obj.find(key);
                if (itr == obj.end())
                    return  defVal;
                return  float(itr->second.GetNumberAsDouble());
            };
            /// KHR_materials_clearcoat 清漆层
            float   ccStrength  =   getExtFloat(material.extensions,"KHR_materials_clearcoat","clearcoatFactor",0.0f);
            if (ccStrength > 0.0f)
            {
                float   ccRoughness =   getExtFloat(material.extensions,"KHR_materials_clearcoat","clearcoatRoughnessFactor",0.0f);
                pbrMat->setClearcoat(ccStrength,ccRoughness);
            }
            /// KHR_materials_transmission 透射(无折射 pass,以 alpha 混合近似)
            float   transmission    =   getExtFloat(material.extensions,"KHR_materials_transmission","transmissionFactor",0.0f);
            if (transmission > 0.0f)
                pbrMat->setTransmission(transmission);
            /// KHR_materials_volume 体积(厚度/Beer-Lambert 吸收;配合 transmission)
            /// thicknessFactor>0 才有视觉效果;attenuationColor 默认白(不吸收),
            /// attenuationDistance 规范默认 +∞,这里以 0 表示"无穷大=不吸收"
            auto    volExtItr   =   material.extensions.find("KHR_materials_volume");
            if (volExtItr != material.extensions.end() && volExtItr->second.IsObject())
            {
                const auto& volObj  =   volExtItr->second.Get<tinygltf::Value::Object>();
                float   volThickness=   getExtFloat(material.extensions,"KHR_materials_volume","thicknessFactor",0.0f);
                float   volAttDist  =   getExtFloat(material.extensions,"KHR_materials_volume","attenuationDistance",0.0f);
                float3  volAttColor(1.0f,1.0f,1.0f);
                auto    colItr      =   volObj.find("attenuationColor");
                if (colItr != volObj.end() && colItr->second.IsArray())
                {
                    const auto& arr =   colItr->second.Get<tinygltf::Value::Array>();
                    for (int c = 0; c < 3 && c < (int)arr.size(); ++c)
                    {
                        if (arr[c].IsNumber())
                            volAttColor[c]  =   float(arr[c].GetNumberAsDouble());
                    }
                }
                if (volThickness > 0.0f)
                    pbrMat->setVolume(volThickness,volAttColor,volAttDist);
            }
            /// KHR_materials_iridescence 虹彩(薄膜干涉)
            float   iriFactor   =   getExtFloat(material.extensions,"KHR_materials_iridescence","iridescenceFactor",0.0f);
            if (iriFactor > 0.0f)
            {
                float   iriIor      =   getExtFloat(material.extensions,"KHR_materials_iridescence","iridescenceIor",1.3f);
                float   iriTmin     =   getExtFloat(material.extensions,"KHR_materials_iridescence","iridescenceThicknessMinimum",100.0f);
                float   iriTmax     =   getExtFloat(material.extensions,"KHR_materials_iridescence","iridescenceThicknessMaximum",400.0f);
                pbrMat->setIridescence(iriFactor,iriIor,iriTmin,iriTmax);

                /// iridescenceThicknessTexture(嵌套 textureInfo:index/texCoord/extensions,
                /// G 通道在 [tmin,tmax] 插值;CarConcept Paint 1 Pearl 即带此贴图)
                auto    iriExtItr   =   material.extensions.find("KHR_materials_iridescence");
                if (iriExtItr != material.extensions.end() && iriExtItr->second.IsObject())
                {
                    const auto& iriObj  =   iriExtItr->second.Get<tinygltf::Value::Object>();
                    auto        texItr  =   iriObj.find("iridescenceThicknessTexture");
                    if (texItr != iriObj.end() && texItr->second.IsObject())
                    {
                        const auto& texObj  =   texItr->second.Get<tinygltf::Value::Object>();
                        auto        idxItr  =   texObj.find("index");
                        const int   texIndex=   (idxItr != texObj.end() && idxItr->second.IsNumber())
                                                ? idxItr->second.GetNumberAsInt() : -1;
                        if (texIndex >= 0)
                        {
                            pbrMat->setIriThicknessMap(getOrCreateTexture(model,texIndex));
                            /// KHR_texture_transform(嵌套于 textureInfo.extensions;
                            /// tinygltf 中 Value::Object 与 ExtensionMap 同为 map<string,Value>)
                            auto    extTItr =   texObj.find("extensions");
                            if (extTItr != texObj.end() && extTItr->second.IsObject())
                                applyTexTr(extTItr->second.Get<tinygltf::Value::Object>(),FEMaterialPBR::SLOT_IRITHICKNESS);
                        }
                    }
                }
            }
            /// AO 贴图使用 TEXCOORD_1(CarConcept 即如此)
            if (material.occlusionTexture.index >= 0 && material.occlusionTexture.texCoord == 1)
                pbrMat->setOcclusionTexCoord(1);

            /// ===== 管线变体(放在最后,贴图/参数设置完成后再切管线,避免多次重绑)=====
            /// BLEND 或 transmission>0 → 混合管线(pbrBlend 本身双面);否则 doubleSided → 双面管线(pbr2s)
            if (material.alphaMode == "BLEND" || transmission > 0.0f)
                pbrMat->setAlphaBlend(true);
            else if (material.doubleSided)
                pbrMat->setDoubleSided(true);

            /// 树叶/纸片类卡片几何:alphaMode=BLEND 且 doubleSided 的网格普遍是
            /// 平铺的叶片卡片,顶点法线多被导出成整片树冠的平滑法线(与叶片真实
            /// 朝向偏差可达 80°)。这类法线参与 PBR 时,侧向观察会让几乎所有叶片
            /// 落在掠射区,菲涅尔把镜面反射推到最大、漫反射被 (1-F) 压掉,整片
            /// 树冠变成天空环境的白色反射。改用几何面法线(见 shader 的
            /// PBR_TEX_FLATNORMAL 分支)
            if (material.alphaMode == "BLEND" && material.doubleSided)
                pbrMat->setFlatNormal(true);

            /// glTF alphaMode=MASK:镂空贴图按阈值裁剪。仍走不透明管线(保留深度写),
            /// 避免 BLEND 在密集重叠(如树冠)下的排序花屏
            if (bTest)
                pbrMat->setAlphaCutoff(alphaRef > 0.0f ? alphaRef : 0.5f);

            return      pbrMat;

        }
        /// <summary>
        /// 进度通知(当前仅打印百分比)
        /// </summary>
        /// <param name="val">进度值(0~1)</param>
        void        onProgress(real val)
        {
            printf("progress:%lf\n", val * 100.0);
        }
    protected:
        /// <summary>
        /// 解析 glTF skins: joints + inverseBindMatrices,并把 FESkin 挂到 mesh 节点上。
        /// JOINTS_0 中的索引是 skin.joints 数组下标,所以关节顺序必须与
        /// inverseBindMatrices 一致;蒙皮矩阵由 FESkin::update 每帧计算。
        /// </summary>
        /// <param name="model">glTF 模型数据(取 skins 与节点)</param>
        /// <param name="nodeMap">glTF 节点索引 → 引擎节点(关节与网格节点都从这里查)</param>
        void        parseSkins(tinygltf::Model& model,NodeIndex& nodeMap)
        {
            for (size_t si = 0; si < model.skins.size(); ++si)
            {
                const tinygltf::Skin&   gltfSkin    =   model.skins[si];
                const size_t            jointCount  =   gltfSkin.joints.size();
                if (jointCount == 0)
                    continue;

                /// 骨骼:关节节点(索引即 JOINTS_0 的取值) + 逆绑定矩阵(缺省为单位矩阵)
                Bones   bones(jointCount);
                if (gltfSkin.inverseBindMatrices >= 0 && gltfSkin.inverseBindMatrices < (int)model.accessors.size())
                {
                    const tinygltf::Accessor&   accessor    =   model.accessors[gltfSkin.inverseBindMatrices];
                    if (accessor.bufferView >= 0)
                    {
                        const tinygltf::BufferView& view        =   model.bufferViews[accessor.bufferView];
                        const tinygltf::Buffer&     buffer      =   model.buffers[view.buffer];
                        const size_t                stride      =   view.byteStride > 0 ? view.byteStride : sizeof(float) * 16;
                        const uint8*                base        =   buffer.data.data() + view.byteOffset + accessor.byteOffset;
                        const size_t                count       =   std::min(jointCount,size_t(accessor.count));
                        for (size_t j = 0;j < count;++j)
                        {
                            const float*    values  =   (const float*)(base + j * stride);
                            /// glTF 矩阵为列主序,与引擎 mat4 一致;逆绑定矩阵按单精度存储
                            for (int e = 0;e < 16;++e)
                                bones[j].inverseBind[e / 4][e % 4]  =   float(values[e]);
                        }
                    }
                }
                for (size_t j = 0;j < jointCount;++j)
                {
                    auto    itr =   nodeMap.find(gltfSkin.joints[j]);
                    if (itr != nodeMap.end() && itr->second != nullptr)
                        bones[j].node   =   itr->second;
                }

                /// 一个 glTF skin 对应一份共享骨骼数据,所有引用它的 mesh 节点共用
                SharedPtr<FESkeleton>   skinData    =   new FESkeleton(_ctx);
                skinData->setBones(bones);

                /// 找到引用该 skin 的 mesh 节点,挂上蒙皮组件
                for (size_t ni = 0;ni < model.nodes.size();++ni)
                {
                    const tinygltf::Node&   gltfNode    =   model.nodes[ni];
                    if (gltfNode.skin != (int)si || gltfNode.mesh < 0)
                        continue;
                    auto    itr =   nodeMap.find((int)ni);
                    if (itr == nodeMap.end() || itr->second == nullptr)
                        continue;
                    Node                meshNode    =   itr->second;
                    /// 多 primitive 时实际网格挂在子节点上,父节点自身没有 mesh,
                    /// 不能挂蒙皮组件(否则会生成永远不会被 FESkinSys 使用的死组件)
                    if (meshNode->mesh() != nullptr && meshNode->objects<FESkin>().empty())
                    {
                        SharedPtr<FESkin>   skin        =   new FESkin(_ctx);
                        skin->setData(skinData);
                        meshNode->addComponent(skin.get());
                    }
                    /// 多 primitive 时实际网格在子节点上,子节点各挂一个蒙皮组件共享骨骼数据
                    /// (蒙皮矩阵含各自的 inverse(meshGlobal),不能共享同一个 FESkin 实例)
                    for (auto& child : meshNode->children())
                    {
                        if (child == nullptr || child->mesh() == nullptr)
                            continue;
                        /// 子节点可能已被自身 skin 或父级蒙皮挂接过,避免重复挂载
                        if (!child->objects<FESkin>().empty())
                            continue;
                        SharedPtr<FESkin>   childSkin   =   new FESkin(_ctx);
                        childSkin->setData(skinData);
                        child->addComponent(childSkin.get());
                    }
                }
            }
        }
        /// <summary>
        /// 解析场景节点:从每个 scene 的根节点递归构建引擎节点树(含网格/材质/子节点)
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="meshMap">glTF 网格索引 → 引擎网格列表</param>
        /// <param name="matMap">glTF 材质索引 → 引擎材质</param>
        /// <param name="nodeMap">输出的 glTF 节点索引 → 引擎节点</param>
        /// <returns>各场景根节点列表</returns>
        Nodes       parseNodes(tinygltf::Model& model,MeshsIndex& meshMap,MaterialIndex& matMap,NodeIndex& nodeMap)
        {
            Nodes   results;
            results.reserve(model.nodes.size());
            for (auto& scene : model.scenes)
            {
                for (size_t i = 0; i < scene.nodes.size(); ++i)
                {
                    auto    nodeId  =   scene.nodes[i] ;
                    assert( nodeId >= 0 && (nodeId < model.nodes.size()));

                    if(nodeId < 0 || nodeId > model.nodes.size())
                        continue;
                    auto&   gltfNode    =   model.nodes[nodeId];
                    auto    node        =   parseNode(model,gltfNode,nullptr,meshMap,matMap,nodeMap);
                    nodeMap[nodeId]     =   node;
                    results.push_back(node);
                }
            }
            return  results;
        }

        /// <summary>
        /// 递归解析单个 glTF 节点:名称、TRS 或 matrix 变换、网格与材质
        /// (多 primitive 时每个图元生成一个子节点),再递归处理子节点
        /// </summary>
        /// <param name="model">glTF 模型数据</param>
        /// <param name="node">当前 glTF 节点</param>
        /// <param name="parent">父节点(为空表示场景根节点)</param>
        /// <param name="meshMap">glTF 网格索引 → 引擎网格列表</param>
        /// <param name="matMap">glTF 材质索引 → 引擎材质</param>
        /// <param name="nodeMap">输出的 glTF 节点索引 → 引擎节点</param>
        /// <returns>新建的引擎节点</returns>
        Node        parseNode(   tinygltf::Model&      model
                             ,   const tinygltf::Node& node
                             ,   Node                  parent
                             ,   MeshsIndex&           meshMap
                             ,   MaterialIndex&        matMap
                             ,   NodeIndex&            nodeMap)
        {
            Node    pNode   =   new FENode(_ctx);
            if (node.name.empty())
                pNode->setName("test");
            else
                pNode->setName(node.name);
            real3   trans   =   real3(0.0);
            if (node.translation.size() >= 3)
            {
                trans.x = static_cast<double>(node.translation[0]);
                trans.y = static_cast<double>(node.translation[1]);
                trans.z = static_cast<double>(node.translation[2]);
                pNode->setLocalTranslation(trans);
            }
            quatr rotation  =    quatr();
            if (node.rotation.size() == 4)
            {
                rotation.x = static_cast<double>(node.rotation[0]);
                rotation.y = static_cast<double>(node.rotation[1]);
                rotation.z = static_cast<double>(node.rotation[2]);
                rotation.w = static_cast<double>(node.rotation[3]);

                pNode->setLocalRotation(rotation);
            }
            real3 scale = real3(0.0);
            if (node.scale.size() >= 3)
            {
                scale.x = static_cast<double>(node.scale[0]);
                scale.y = static_cast<double>(node.scale[1]);
                scale.z = static_cast<double>(node.scale[2]);
                pNode->setLocalScaling(scale);
            }
            //有可能只有matrix，没有上面的三项
            if(node.matrix.size() == 16)
            {
                mat4r   mat;
                /// glTF node.matrix 为列主序:元素 e = col*4+row,引擎 mat4r 同为列主序,直接填充
                for(int i = 0; i < node.matrix.size(); ++i)
                {
                    mat[i/4][i%4] = node.matrix[i];
                }

                FE::decompose(mat, trans, scale, rotation);
                pNode->setLocalTranslation(trans);
                pNode->setLocalScaling(scale);
                pNode->setLocalRotation(rotation);
            }

            auto    itr     =   meshMap.find(node.mesh);
            if (itr != meshMap.end())
            {
                auto&   meshs       =   itr->second;
                auto&   gltfMesh    =   model.meshes[node.mesh];

                if (meshs.size() == 1)
                {
                    auto    mesh    =   meshs.front();
                    auto    mat     =   getOrCreate(matMap,model,gltfMesh.primitives[0].material,mesh,node.skin >= 0);
                    /// 无材质时仍要保留网格与子节点,不能提前返回
                    pNode->setMesh(meshs.front());
                    if (mat != nullptr)
                    {
                        pNode->setMaterial(mat);
                        /// 变体:源材质带 KHR_materials_variants 映射时记录节点(供 applyVariant 切换)
                        if (_variantMappings.find(gltfMesh.primitives[0].material) != _variantMappings.end())
                            _variantNodes.push_back({pNode,gltfMesh.primitives[0].material});
                    }
                }
                else if (meshs.size() == gltfMesh.primitives.size() && !meshs.empty())
                {
                    for (size_t i = 0; i < gltfMesh.primitives.size(); ++i)
                    {
                        auto    mat =   getOrCreate(matMap,model,gltfMesh.primitives[i].material,meshs[i],node.skin >= 0);
                        Node        child   =   new FENode(_ctx);
                        child->setMesh(meshs[i]);
                        if (mat != nullptr)
                        {
                            child->setMaterial(mat);
                            /// 变体:同上,多 primitive 时记录到 child 节点
                            if (_variantMappings.find(gltfMesh.primitives[i].material) != _variantMappings.end())
                                _variantNodes.push_back({child,gltfMesh.primitives[i].material});
                        }

                        pNode->addChild(child.get());
                    }
                }
            }

            if (parent)
            {
                parent->addChild(pNode.get());
            }
            for (auto nodeId: node.children)
            {
                auto&   gltfNode    =   model.nodes[nodeId];
                auto    result      =   parseNode(model,gltfNode,pNode,meshMap,matMap,nodeMap);
                nodeMap[nodeId]     =   result;
            }
            return  pNode;
        }
        /// <summary>
        /// 解析图元索引数据:按 8/16/32 位分量类型生成对应引擎图元,
        /// LINE_LOOP 追加首索引以闭合线段
        /// </summary>
        /// <param name="primitive">glTF 图元</param>
        /// <param name="model">glTF 模型数据(取 accessor/bufferView/buffer)</param>
        /// <returns>引擎图元,无索引或不支持的类型返回 nullptr</returns>
        Primitive   parsePrimitive(const tinygltf::Primitive& primitive ,const tinygltf::Model& model)
        {
            FE::Primitive   pri             =   nullptr;
            const auto&     indexAccessor   =    model.accessors[primitive.indices];
            const auto&     indexBufferView =    model.bufferViews[indexAccessor.bufferView];
            const auto&     indexBuffer     =    model.buffers[indexBufferView.buffer];

            auto    getHostPrimitiveType     =   [](const tinygltf::Primitive& primitive)
            {
                switch (primitive.mode)
                {
                case TINYGLTF_MODE_POINTS:          return  PRI_POINTS;
                case TINYGLTF_MODE_LINE:            return  PRI_LINES;
                case TINYGLTF_MODE_LINE_LOOP:       return  PRI_LINE_STRIP;
                case TINYGLTF_MODE_LINE_STRIP:      return  PRI_LINE_STRIP;
                case TINYGLTF_MODE_TRIANGLES:       return  PRI_TRIANGLES;
                case TINYGLTF_MODE_TRIANGLE_STRIP:  return  PRI_TRIANGLE_STRIP;
                case TINYGLTF_MODE_TRIANGLE_FAN:    return  PRI_TRIANGLE_FAN;
                default:                            return  PRI_POINTS;
                }
            };

            if(indexAccessor.count <= 0)
                return nullptr;
            switch (indexAccessor.componentType)
            {
            case TINYGLTF_PARAMETER_TYPE_UNSIGNED_INT:
                {
                    auto    priObject   =   new FEDrawElementUint32(_ctx);
                    priObject->setPrimitive(getHostPrimitiveType(primitive));
                    auto    indices     =   reinterpret_cast<const uint32_t*> (&indexBuffer.data[indexAccessor.byteOffset + indexBufferView.byteOffset]);
                    uint    isLineLoop  =   TINYGLTF_MODE_LINE_LOOP == primitive.mode ? 1:0;
                    auto&   idxs        =   priObject->index();
                    idxs.resize(indexAccessor.count + isLineLoop);
                    for (size_t k = 0; k < indexAccessor.count; ++k)
                        idxs[k] = indices[k];
                    if (isLineLoop == 1)
                        idxs[indexAccessor.count]   =   indices[0];
                    return  priObject;
                }
                break;
            case TINYGLTF_PARAMETER_TYPE_UNSIGNED_SHORT:
                {
                    auto    priObject   =   new FEDrawElementUint16(_ctx);
                    priObject->setPrimitive(getHostPrimitiveType(primitive));
                    auto    indices     =   reinterpret_cast<const uint16_t*> (&indexBuffer.data[indexAccessor.byteOffset + indexBufferView.byteOffset]);
                    uint    isLineLoop  =   TINYGLTF_MODE_LINE_LOOP == primitive.mode ? 1:0;
                    auto&   idxs        =   priObject->index();
                    idxs.resize(indexAccessor.count + isLineLoop);
                    for (size_t k = 0; k < indexAccessor.count; ++k)
                        idxs[k] = indices[k];
                    if (isLineLoop == 1)
                        idxs[indexAccessor.count]   =   indices[0];
                    return  priObject;
                }
                break;
            case TINYGLTF_PARAMETER_TYPE_UNSIGNED_BYTE:
                {
                    auto    priObject   =   new FEDrawElementUint8(_ctx);
                    priObject->setPrimitive(getHostPrimitiveType(primitive));
                    auto    indices     =   reinterpret_cast<const uint8_t*> (&indexBuffer.data[indexAccessor.byteOffset + indexBufferView.byteOffset]);
                    uint    isLineLoop  =   TINYGLTF_MODE_LINE_LOOP == primitive.mode ? 1:0;
                    auto&   idxs        =   priObject->index();
                    idxs.resize(indexAccessor.count + isLineLoop);
                    for (size_t k = 0; k < indexAccessor.count; ++k)
                        idxs[k] = indices[k];
                    if (isLineLoop == 1)
                        idxs[indexAccessor.count]   =   indices[0];
                    return  priObject;
                }
                break;
            }
            return  nullptr;
        }
    protected:
        /// <summary>
        /// 按分量类型读取浮点顶点数据,支持归一化整数与 float/double 源
        /// </summary>
        /// <typeparam name="COMS">每个顶点读取的分量个数</typeparam>
        /// <param name="posAccessor">数据 accessor</param>
        /// <param name="posView">数据所在 bufferView</param>
        /// <param name="posBuffer">数据所在 buffer</param>
        /// <returns>展平后的浮点数据数组</returns>
        template<uint COMS>
        static  floats      procData(const tinygltf::Accessor&   posAccessor,const tinygltf::BufferView& posView,const tinygltf::Buffer&  posBuffer)
        {
            floats      result;
            const auto  dataPtr     =   &posBuffer.data[posView.byteOffset + posAccessor.byteOffset];
            size_t      byteStride  =   posAccessor.ByteStride(posView);

            result.reserve( posAccessor.count * COMS);

            for (size_t c = 0; c < posAccessor.count; ++c)
            {
                const unsigned char* address = dataPtr + (c * byteStride);
                switch (posAccessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_BYTE:
                    {
                        const int8_t* v = reinterpret_cast<const int8_t*>(address);
                        if (posAccessor.normalized)
                        {
                            for (size_t i = 0; i < COMS; i++)
                            {
                                float   x   =   (std::max)(v[i] * oneOver127F, -1.0f);
                                result.insert(result.end(),x);
                            }
                        }
                        else
                        {
                            for (size_t i = 0; i < COMS; i++)
                            {
                                result.insert(result.end(),v[i]);
                            }
                        }
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                    {
                        const uint8_t* v = reinterpret_cast<const uint8_t*>(address);
                        if (posAccessor.normalized)
                        {
                            for (size_t i = 0; i < COMS; i++)
                            {
                                float   x   =   (v[i] * oneOver255F);
                                result.insert(result.end(),x);
                            }
                        }
                        else
                        {
                            for (size_t i = 0; i < COMS; i++)
                            {
                                result.insert(result.end(),v[i]);
                            }
                        }
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_SHORT:
                    {
                        const int16_t* v = reinterpret_cast<const int16_t*>(address);
                        if (posAccessor.normalized)
                        {
                            for (size_t i = 0; i < COMS; i++)
                            {
                                float   x   =   (std::max<float>)(v[i] * oneOver32767F, -1.0f);
                                result.insert(result.end(),x);
                            }
                        }
                        else
                        {
                            for (size_t i = 0; i < COMS; i++)
                            {
                                result.insert(result.end(),v[i]);
                            }
                        }
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
                    {
                        const uint16_t* v = reinterpret_cast<const uint16_t*>(address);
                        if (posAccessor.normalized)
                        {
                            for (size_t i = 0; i < COMS; i++)
                            {
                                float   x   =   (v[i] * oneOver65535F);
                                result.insert(result.end(),x);
                            }
                        }
                        else
                        {
                            for (size_t i = 0; i < COMS; i++)
                            {
                                result.insert(result.end(),v[i]);
                            }
                        }
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        const auto* v   =   reinterpret_cast<const float*>(address);
                        for (size_t i = 0; i < COMS; i++)
                        {
                            result.insert(result.end(),v[i]);
                        }
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                        const auto  v =     reinterpret_cast<const double*>(address);
                        for (size_t i = 0; i < COMS; i++)
                        {
                            result.insert(result.end(),float(v[i]));
                        }
                    }
                    break;
                default:
                    break;
                }
            }
            return  result;
        };

        /// <summary>
        /// 按分量类型读取顶点颜色并转成 8 位 RGBA(未提供的分量补 255)
        /// </summary>
        /// <typeparam name="COMS">每个顶点的颜色分量个数(1~4)</typeparam>
        /// <param name="posAccessor">颜色数据 accessor</param>
        /// <param name="posView">数据所在 bufferView</param>
        /// <param name="posBuffer">数据所在 buffer</param>
        /// <returns>RGBA8 颜色数组</returns>
        template<uint COMS>
        static  uint8x4s    procColor(const tinygltf::Accessor&   posAccessor,const tinygltf::BufferView& posView,const tinygltf::Buffer& posBuffer)
        {
            static_assert(COMS <= 4);

            uint8x4s    result;
            const auto  dataPtr     =   &posBuffer.data[posView.byteOffset + posAccessor.byteOffset];
            size_t      byteStride  =   posAccessor.ByteStride(posView);

            result.reserve( posAccessor.count);

            static  constexpr   float   oneOver32767    =   (float)(1.0/32767.0);
            static  constexpr   float   oneOver65535    =   (float)(1.0/65535.0);      //  1.0f/1024.f;

            for (size_t c = 0; c < posAccessor.count; ++c)
            {
                const unsigned char* address = dataPtr + (c * byteStride);
                switch (posAccessor.componentType)
                {
                case TINYGLTF_COMPONENT_TYPE_BYTE:
                    {
                        auto    v   =   reinterpret_cast<const int8_t*>(address);
                        uint8x4 data(255,255,255,255);
                        for (uint i = 0; i < COMS; i++)
                        {
                            data[i] =   uint8_t(v[i]  + 128);
                        }
                        result.push_back(data);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                    {
                        auto    v   =   reinterpret_cast<const uint8_t*>(address);
                        uint8x4 data(255,255,255,255);
                        for (uint i = 0; i < COMS; i++)
                        {
                            data[i] = uint8_t(v[i]);
                        }
                        result.push_back(data);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_SHORT:
                    {
                        auto*   v = reinterpret_cast<const int16_t*>(address);
                        uint8x4 data(255,255,255,255);
                        for (uint i = 0; i < COMS; i++)
                        {
                            float   rf  =   (v[i] + 32768.0f) * oneOver255F;
                            data[i]     =   uint8_t(rf);
                        }
                        result.push_back(data);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
                    {
                        auto    v   =   reinterpret_cast<const uint16_t*>(address);
                        uint8x4 data(255,255,255,255);
                        for (uint i = 0; i < COMS; i++)
                        {
                            float   rf  =   (v[i]) * oneOver255F;
                            data[i]     =   uint8_t(rf);
                        }
                        result.push_back(data);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    {
                        auto    v   =   reinterpret_cast<const float*>(address);
                        uint8x4 data(255,255,255,255);
                        for (uint i = 0; i < COMS; i++)
                        {
                            float   rf  =   (v[i]) * 255.0f;
                            data[i]     =   uint8_t(rf);
                        }
                        result.push_back(data);
                    }
                    break;
                case TINYGLTF_COMPONENT_TYPE_DOUBLE:
                    {
                        auto    v   =     reinterpret_cast<const double*>(address);
                        uint8x4 data(255,255,255,255);
                        for (uint i = 0; i < COMS; i++)
                        {
                            float   rf  =   float(v[i]) * 255.0f;
                            data[i]     =   uint8_t(rf);
                        }
                        result.push_back(data);
                    }
                    break;
                default:
                    break;
                }
            }
            return  result;
        }
    public:
        /// <summary>
        /// 获取本加载器登记的格式列表
        /// </summary>
        /// <returns>格式描述数组(.gltf + .glb)</returns>
        static  Formats formatList()
        {
            return  FEGLTFFormat::formats(UUIDOF(FEFormatGLTFReader));
        }
    };
}
