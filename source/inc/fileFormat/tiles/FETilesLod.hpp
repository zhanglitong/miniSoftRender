#pragma     once

#include    <algorithm>
#include    <atomic>
#include    <chrono>
#include    <condition_variable>
#include    <cstdio>
#include    <cstring>
#include    <deque>
#include    <mutex>
#include    <thread>
#include    <unordered_set>
#include    <vector>

#include    "../../FEObject.h"
#include    "../../FEBuffer.hpp"
#include    "../../FECamera.hpp"
#include    "../../math/FEFrustum.hpp"
#include    "../../node/FENode.hpp"
#include    "../../graphic/FEScene.h"
#include    "../../graphic/FEFactoryTiles.hpp"
#include    "../../graphic/FEUpdateQueue.hpp"
#include    "../gltf/FEFormatGLTFReader.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FETilesLod,"{9A5C7E21-3F84-4B6D-8E10-2C7B5A9D4F63}");

    /// <summary>
    /// 3D Tiles 倾斜摄影 LOD 调度器。
    /// - 每帧按视锥 + 屏幕误差(geometricError)选出需要显示的瓦片；
    /// - 后台线程读取并解析 .glb(解析/解码/mip 生成都在工作线程),主线程只按帧预算挂接;
    /// - REPLACE 细化：所有直接子瓦片就绪后才隐藏父瓦片，避免加载期间出现空洞；
    /// - 长时间不可见或超出内存预算的瓦片会被卸载(从渲染工厂摘除)。
    /// GPU 资源创建由材质/纹理/上传器内部的锁串行化,场景树挂接只在主线程 update() 内完成。
    /// </summary>
    class   FETilesLod :public FEObject
    {
    public:
        /// <summary>
        /// 调度器句柄
        /// </summary>
        using   TilesLod    =   SharedPtr<FETilesLod>;
        /// <summary>
        /// 瓦片加载状态
        /// </summary>
        enum    NodeState :uint8
        {
            /// <summary>
            /// 空:尚未加载
            /// </summary>
            StateEmpty      =   0,
            /// <summary>
            /// 已投递后台读取, 等待结果
            /// </summary>
            StateQueued     =   1,
            /// <summary>
            /// 已加载并挂载网格
            /// </summary>
            StateReady      =   2,
        };
        /// <summary>
        /// 单个瓦片的静态信息(初始化后只读)与运行时状态(主线程)
        /// </summary>
        struct  NodeInfo
        {
            /// <summary>
            /// 内容文件(已解析为绝对路径)
            /// </summary>
            String      uri;
            /// <summary>
            /// 是否有内容
            /// </summary>
            bool        hasContent  =   false;
            /// <summary>
            /// 屏幕误差几何值
            /// </summary>
            double      geometricError  =   0.0;
            /// <summary>
            /// 世界坐标包围盒(已做 ENU→引擎世界旋转)
            /// </summary>
            aabb3dr     worldBox;
            /// <summary>
            /// 世界包围盒中心
            /// </summary>
            real3       center      =   real3(0.0);
            /// <summary>
            /// 世界包围球半径
            /// </summary>
            real        radius      =   0.0;
            /// <summary>
            /// 父瓦片下标(0xFFFFFFFF 表示根)
            /// </summary>
            uint32      parent      =   0xFFFFFFFFu;
            /// <summary>
            /// 子瓦片下标列表
            /// </summary>
            uint32s     children;
            /// <summary>
            /// 层级深度
            /// </summary>
            uint8       depth       =   0;
            /// <summary>
            /// 以下为运行时状态
            /// </summary>
            ///
            /// <summary>
            /// 当前加载状态
            /// </summary>
            NodeState   state       =   StateEmpty;
            /// <summary>
            /// 是否已挂接到场景工厂
            /// </summary>
            bool        dispatched  =   false;
            /// <summary>
            /// 当前是否显示
            /// </summary>
            bool        visible     =   false;
            /// <summary>
            /// 内容读取/解析失败:不能再作为父瓦片的替换数据
            /// </summary>
            bool        failed      =   false;
            /// <summary>
            /// 最近一次被选中的帧号
            /// </summary>
            uint64      lastWanted  =   0;
            /// <summary>
            /// 最近一次被选中/预取的秒数(按真实时间卸载,帧率无关)
            /// </summary>
            real        lastSeen    =   0.0;
            /// <summary>
            /// 内容占用字节数(glb 原始字节 + 解码后纹理估算,内存预算)
            /// </summary>
            uint64      dataSize    =   0;
            /// <summary>
            /// 相对于场景根节点的局部变换(已累积 tileset 层级变换与 glTF Y-up→Z-up 修正)。
            /// 瓦片节点改为按需创建:不为 2586 个瓦片预先常驻两万个空节点。
            /// </summary>
            real3       trans       =   real3(0.0);
            quatr       rot         =   quatr(1,0,0,0);
            real3       scale       =   real3(1.0);
            /// <summary>
            /// 内容包裹节点(加载时创建,卸载时销毁)
            /// </summary>
            Node        content;
            /// <summary>
            /// 已挂载的内容根节点(glb 解析结果)
            /// </summary>
            Nodes       meshes;
        };
    protected:
        /// <summary>
        /// 读取请求
        /// </summary>
        struct  LoadRequest
        {
            /// <summary>
            /// 瓦片下标
            /// </summary>
            uint32      index   =   0;
            /// <summary>
            /// 优先级(屏幕投影像素, 越大越先读)
            /// </summary>
            float       priority=   0.0f;
        };
        /// <summary>
        /// 读取结果(原始 .glb 字节)
        /// </summary>
        struct  LoadResult
        {
            /// <summary>
            /// 瓦片下标
            /// </summary>
            uint32      index   =   0;
            /// <summary>
            /// glb 原始字节数(用于内存预算,解析后原始字节即释放)
            /// </summary>
            uint64      bytes   =   0;
            /// <summary>
            /// 后台解析出的顶层节点(解析在工作线程完成,主线程只做挂接)
            /// </summary>
            Nodes       meshes;
            /// <summary>
            /// 读取是否成功
            /// </summary>
            bool        ok      =   false;
        };
    protected:
        /// <summary>
        /// 每帧最多挂接到场景的瓦片数(解析已在工作线程完成,这里只限制主线程挂接量)
        /// </summary>
        static  constexpr   uint32  kUploadsPerFrame     =   1;
        /// <summary>
        /// 同时在途的读取请求上限
        /// </summary>
        static  constexpr   uint32  kMaxInFlight         =   8;
        /// <summary>
        /// 后台结果队列上限
        /// </summary>
        static  constexpr   uint32  kMaxResults          =   8;
        /// <summary>
        /// 已加载内容的内存预算(glb + 解码纹理)
        /// </summary>
        static  constexpr   uint64  kMaxLoadedBytes      =   256ull * 1024ull * 1024ull;
        /// <summary>
        /// 常驻瓦片数上限:场景规模随视角变化,必须给瓦片数封顶,
        /// 否则一次远视角/回头视角就能把整份数据都留在内存里
        /// </summary>
        static  constexpr   uint32  kMaxResidentTiles    =   384;
        /// <summary>
        /// 屏幕像素超过该值则继续细化到子瓦片
        /// </summary>
        static  constexpr   real    kMaxSSE              =   8.0;
        /// <summary>
        /// 屏幕像素小于该值的瓦片不显示
        /// </summary>
        static  constexpr   real    kMinVisiblePixels    =   1.0;
        /// <summary>
        /// 不可见多少秒后卸载(按真实时间,低帧率下不会因帧数少而长时间不卸载)
        /// </summary>
        static  constexpr   real    kUnloadSeconds       =   8.0;
        /// <summary>
        /// 单个内容文件大小上限，防止损坏数据申请超大内存
        /// </summary>
        static  constexpr   uint64  kMaxTileBytes        =   256ull * 1024ull * 1024ull;
    protected:
        /// <summary>
        /// 全部瓦片信息, 按 tileset 深度优先顺序排列(根为 0)
        /// </summary>
        std::vector<NodeInfo>               _nodes;
        /// <summary>
        /// 本帧每个瓦片是否被选中(0/1)
        /// </summary>
        std::vector<uint8>                  _wanted;
        /// <summary>
        /// 本帧每个瓦片的调度优先级(屏幕投影像素)
        /// </summary>
        std::vector<float>                  _priority;
        /// <summary>
        /// 本帧细化时收集的预读取提示(子瓦片)
        /// </summary>
        std::vector<LoadRequest>            _hints;
        /// <summary>
        /// 当前帧号, 每次 update 自增
        /// </summary>
        uint64                              _frame          =   0;
        /// <summary>
        /// 累计运行秒数(用于按真实时间卸载)
        /// </summary>
        real                                _elapsed        =   0.0;
        /// <summary>
        /// 待提交给场景的瓦片(帧首统一执行)
        /// </summary>
        std::vector<uint32>                 _pendingReady;
        /// <summary>
        /// 待从场景摘除的瓦片(帧首统一执行)
        /// </summary>
        std::vector<uint32>                 _pendingRemove;
        /// <summary>
        /// 是否已投递帧首批量提交任务
        /// </summary>
        bool                                _flushQueued    =   false;
        /// <summary>
        /// 已加载内容的字节数合计
        /// </summary>
        uint64                              _loadedBytes    =   0;
        /// <summary>
        /// 瓦片纹理目标格式名(空=不转换,沿用默认 RGBA8)
        /// </summary>
        String                              _targetFormat;
        /// <summary>
        /// mipmap 策略:-1=沿用 sampler 默认;1=CPU 生成完整链;0=不生成
        /// </summary>
        int                                 _generateMipmaps    =   -1;
        /// <summary>
        /// 是否计算 mesh 指纹并启用本次加载的网格去重缓存
        /// </summary>
        bool                                _meshFingerprint    =   false;
        /// <summary>
        /// 瓦片专用逐节点工厂(由本模块持有)
        /// </summary>
        RFactory                            _factory;
        /// <summary>
        /// 瓦片内容的挂接根节点(tileset 场景根)
        /// </summary>
        Node                                _root;
        /// <summary>
        /// 后台读取请求队列(按优先级取最大者)
        /// </summary>
        std::vector<LoadRequest>            _requests;
        /// <summary>
        /// 后台读取结果队列(主线程消费)
        /// </summary>
        std::deque<LoadResult>              _results;
        /// <summary>
        /// 保护请求/结果队列的互斥锁
        /// </summary>
        std::mutex                          _mutex;
        /// <summary>
        /// 后台线程与主线程之间的条件变量
        /// </summary>
        std::condition_variable             _cv;
        /// <summary>
        /// 后台读取线程
        /// </summary>
        std::thread                         _thread;
        /// <summary>
        /// 停止标志
        /// </summary>
        std::atomic<bool>                   _stop           =   false;
    public:
        /// <summary>
        /// 构造 LOD 调度器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FETilesLod(FEContext& ctx) :FEObject(ctx)   {}
        /// <summary>
        /// 析构:停止后台线程
        /// </summary>
        virtual ~FETilesLod()
        {
            stop();
        }
        /// <summary>
        /// 获取全部瓦片信息(只读)
        /// </summary>
        /// <returns>瓦片信息数组引用</returns>
        inline  const   std::vector<NodeInfo>&  nodes() const
        {
            return  _nodes;
        }
        /// <summary>
        /// 设置瓦片专用渲染工厂
        /// </summary>
        /// <param name="factory">工厂实例</param>
        inline  void    setFactory(const RFactory& factory)
        {
            _factory    =   factory;
        }
        /// <summary>
        /// 设置瓦片内容挂接的根节点(只挂已加载瓦片,不再为整棵树预建空节点)
        /// </summary>
        /// <param name="root">场景根节点</param>
        inline  void    setRoot(Node root)
        {
            _root   =   root;
        }
        /// <summary>
        /// 设置瓦片内容解析选项(须在 attach / 开始加载之前调用)
        /// </summary>
        /// <param name="targetFormat">目标纹理格式名,空表示不转换</param>
        /// <param name="generateMipmaps">mipmap 策略:-1 默认,1 生成,0 不生成</param>
        /// <param name="meshFingerprint">是否计算 mesh 指纹并启用网格去重缓存</param>
        inline  void    setLoadOptions(const String& targetFormat,int generateMipmaps,bool meshFingerprint)
        {
            _targetFormat       =   targetFormat;
            _generateMipmaps    =   generateMipmaps;
            _meshFingerprint    =   meshFingerprint;
        }
        /// <summary>
        /// 获取瓦片专用渲染工厂
        /// </summary>
        /// <returns>工厂实例</returns>
        inline  RFactory factory() const
        {
            return  _factory;
        }
        /// <summary>
        /// 注册瓦片(子瓦片必须在父瓦片之后调用)
        /// </summary>
        /// <param name="info">瓦片静态信息</param>
        /// <returns>新瓦片下标</returns>
        uint32  addNode(const NodeInfo& info)
        {
            _nodes.emplace_back(info);
            _wanted.emplace_back(0);
            _priority.emplace_back(0.0f);
            return  uint32(_nodes.size() - 1);
        }
        /// <summary>
        /// 设置瓦片子节点列表(树构建完成后回填)
        /// </summary>
        /// <param name="index">瓦片下标</param>
        /// <param name="children">子瓦片下标列表</param>
        void    setChildren(uint32 index,const uint32s& children)
        {
            if (index < _nodes.size())
                _nodes[index].children    =   children;
        }
        /// <summary>
        /// 同步加载根瓦片内容:保证加载完成即有粗略轮廓与有效包围盒(供相机取景)
        /// </summary>
        /// <returns>true 表示根瓦片读取并挂载成功</returns>
        bool    loadRootSync()
        {
            if (_nodes.empty() || !_nodes[0].hasContent)
                return  false;
            NodeInfo&   n   =   _nodes[0];
            uint8s      raw;
            if (!readFileBytes(n.uri,raw))
                return  false;
            const   uint32  bytes   =   uint32(raw.size());
            Nodes   meshes  =   parseTileBuffer(std::move(raw),n.uri);
            if (meshes.empty())
                return  false;
            Node    contentNode =   ensureContent(n);
            for (auto& mesh : meshes)
                contentNode->addChild(mesh);
            contentNode->update();
            n.meshes        =   meshes;
            n.state         =   StateReady;
            n.dispatched    =   true;
            n.visible       =   true;
            n.dataSize      =   uint64(bytes) + estimateTextureBytes(meshes);
            n.lastSeen      =   _elapsed;
            _loadedBytes    +=  n.dataSize;
            setVisible(n,true);
            return  true;
        }
        /// <summary>
        /// 启动后台读取线程
        /// </summary>
        void    start()
        {
            if (_thread.joinable() || _nodes.empty())
                return;
            _stop   =   false;
            _thread =   std::thread(&FETilesLod::workerLoop,this);
        }
        /// <summary>
        /// 停止并回收后台线程(销毁前必须完成，之后不可再调用 update)
        /// </summary>
        void    stop()
        {
            {
                std::lock_guard<std::mutex> lock(_mutex);
                _stop   =   true;
                _requests.clear();
                _results.clear();
            }
            _cv.notify_all();
            if (_thread.joinable())
                _thread.join();
        }
        /// <summary>
        /// 每帧调度(主线程)
        /// </summary>
        /// <param name="scene">所属场景</param>
        void    update(FEScene& scene)
        {
            if (_nodes.empty())
                return;
            auto    camera  =   scene.camera();
            if (camera == nullptr)
                return;
            ++_frame;
            _elapsed    +=  real(_ctx.deltaTime());
            auto    updateBegin =   std::chrono::high_resolution_clock::now();
            drain();
            select(*camera);
            enqueue();
            evict();
            applyVisibility();
            /// 工厂的增删标记必须在"下一帧工厂更新"之前写入，
            /// 帧末会被统一清除，所以在帧首(场景 runable)再挂接/摘除瓦片
            queueFlush(scene);
            const   double  updateMs    =   std::chrono::duration<double,std::milli>(
                                                std::chrono::high_resolution_clock::now() - updateBegin).count();
            if (updateMs > 15.0)
                LOG_WAR("tiles update %.1f ms",updateMs);
        }
    public:
        /// <summary>
        /// 把调度器挂到场景更新队列(必须在主线程调用)
        /// </summary>
        /// <param name="scene">所属场景</param>
        /// <param name="lod">调度器实例</param>
        static  void    attach(FEScene& scene,TilesLod lod)
        {
            /// 更新回调会长期保存在场景队列中，捕获指针而不是引用
            FEScene*        target  =   &scene;
            FETilesLod*     self    =   lod.get();
            scene.updateQueue().addObject(lod.get(),[target,self](CMDPtr,FEUpdateObject&)
            {
                self->update(*target);
            });
            lod->_ctx.log().infor("3DTiles: LOD attached tiles=%u",uint32(lod->_nodes.size()));
        }
    protected:
        /// <summary>
        /// 读取瓦片文件原始字节
        /// </summary>
        /// <param name="path">文件路径</param>
        /// <param name="data">输出字节</param>
        /// <returns>true 表示读取成功</returns>
        static  bool    readFileBytes(const String& path,uint8s& data)
        {
            std::FILE*  fp  =   std::fopen(path.c_str(),"rb");
            if (fp == nullptr)
                return  false;
            _fseeki64(fp,0,SEEK_END);
            const   int64   size    =   _ftelli64(fp);
            _fseeki64(fp,0,SEEK_SET);
            if (size <= 0 || uint64(size) > kMaxTileBytes)
            {
                std::fclose(fp);
                return  false;
            }
            data.resize(size_t(size));
            const   size_t  got     =   std::fread(data.data(),1,size_t(size),fp);
            std::fclose(fp);
            return  got == size_t(size);
        }
        /// <summary>
        /// 解析 .glb 内容(复用 glTF 读取器,保持材质/贴图管线一致)。
        /// 在后台工作线程调用;GPU 创建由材质/纹理内部的 gpuMutex 串行化,
        /// 场景树挂接仍由主线程在 drain() 中完成。
        /// </summary>
        /// <param name="raw">glb 原始字节</param>
        /// <param name="uri">内容文件路径(用于解析外部纹理相对路径)</param>
        /// <returns>解析出的顶层节点</returns>
        Nodes   parseTileBuffer(uint8s&& raw,const String& uri)
        {
            Nodes   result;
            if (raw.empty())
                return  result;
            Buffer  buffer  =   new FEBuffer(_ctx);
            buffer->cInfo()._buffer    =   std::move(raw);
            FEFormatGLTFReader  reader(_ctx);
            reader.setParam("fileName",uri);
            /// 倾斜摄影纹理自带光照:使用贴图直出资质,不需要法线/PBR 贴图
            reader.setParam("materialType","tiles");
            /// 加载选项:目标纹理格式 / mipmap 策略 / mesh 指纹(未配置时保持默认行为)
            if  (!_targetFormat.empty())
                reader.setParam("targetFormat",_targetFormat);
            if  (_generateMipmaps >= 0)
                reader.setParam("mipmaps",_generateMipmaps > 0);
            if  (!_meshFingerprint)
                reader.setParam("meshFingerprint",false);
            Objects objects =   reader.readBuffers({buffer});
            for (auto& object : objects)
            {
                Node    node    =   object->cast<FENode>();
                if (node == nullptr)
                    continue;
                node->flags().addFlag(FLAG_NEEDS_UPDATE);
                node->update();
                result.emplace_back(node);
            }
            return  result;
        }
        /// <summary>
        /// 设置瓦片内容显隐(递归到全部网格节点)
        /// </summary>
        /// <param name="n">瓦片信息</param>
        /// <param name="visible">是否显示</param>
        /// <summary>
        /// 按需创建瓦片的内容包裹节点并挂到根节点下。
        /// 节点只在瓦片实际加载时存在,卸载后释放,场景节点数随之回落。
        /// </summary>
        /// <param name="n">瓦片运行时信息</param>
        /// <returns>内容包裹节点</returns>
        Node    ensureContent(NodeInfo& n)
        {
            if (n.content != nullptr)
                return  n.content;
            n.content   =   new FENode(_ctx);
            n.content->setName("tile_content");
            n.content->setLocalTranslation(n.trans);
            n.content->setLocalRotation(n.rot);
            n.content->setLocalScaling(n.scale);
            if (_root != nullptr)
                _root->addChild(n.content);
            n.content->update();
            return  n.content;
        }
        void    setVisible(NodeInfo& n,bool visible)
        {
            for (auto& mesh : n.meshes)
                setVisibleRecursive(mesh,visible);
            n.visible   =   visible;
        }
        /// <summary>
        /// 递归设置节点显隐:走 PROP_VISIBLE,工厂按实例状态增量刷新
        /// </summary>
        /// <param name="node">节点</param>
        /// <param name="visible">是否显示</param>
        static  void    setVisibleRecursive(Node node,bool visible)
        {
            if (node == nullptr)
                return;
            /// FENode 的 setProperty 收窄为 protected, 通过 FEObject 公共接口调用
            static_cast<FEObject*>(node.get())->setProperty(PROP_VISIBLE,uint8(visible ? 1 : 0));
            for (auto& child : node->children())
            {
                auto    item    =   child->as<FENode>();
                setVisibleRecursive(item,visible);
            }
        }
        /// <summary>
        /// 判断瓦片子树的显示内容是否全部就绪
        /// </summary>
        /// <param name="index">瓦片下标</param>
        /// <returns>true 表示子树内容已就绪</returns>
        bool    isReadySubtree(uint32 index) const
        {
            if (index >= _nodes.size())
                return  true;
            const   NodeInfo&   n   =   _nodes[index];
            if (!n.hasContent)
            {
                /// 既无内容也无子节点:不能作为可显示的替换数据
                if (n.children.empty())
                    return  false;
                for (uint32 child : n.children)
                {
                    if (!isReadySubtree(child))
                        return  false;
                }
                return  true;
            }
            /// 必须"已解析且已提交到渲染工厂"才算可替换:
            /// 仅 StateReady 不够, 瓦片在帧首 flush 之前还没有实例/绘制命令,
            /// 此时若隐藏父瓦片会出现一帧空洞并闪烁。
            return  n.state == StateReady && n.dispatched && !n.failed;
        }
        /// <summary>
        /// 判断瓦片在视锥内的直接子瓦片内容是否全部就绪(REPLACE 细化前提)。
        /// 只检查可见子瓦片, 避免视锥外的兄弟瓦片永远不加载导致父瓦片无法细化。
        /// </summary>
        /// <param name="index">瓦片下标</param>
        /// <returns>true 表示可见子瓦片都可显示</returns>
        bool    childrenReady(uint32 index) const
        {
            if (index >= _nodes.size() || _nodes[index].children.empty())
                return  false;
            bool    anyVisible  =   false;
            for (uint32 child : _nodes[index].children)
            {
                if (!boxInFrustum(_nodes[child],_frustum))
                    continue;
                anyVisible  =   true;
                if (!isReadySubtree(child))
                    return  false;
            }
            return  anyVisible;
        }
        /// <summary>
        /// 判断瓦片是否在视锥内
        /// </summary>
        /// <param name="n">瓦片信息</param>
        /// <param name="frustum">视锥</param>
        /// <returns>true 表示在视锥内</returns>
        static  bool    boxInFrustum(const NodeInfo& n,const FrustumR& frustum)
        {
            const   auto&   mn  =   n.worldBox.getMinimum();
            const   auto&   mx  =   n.worldBox.getMaximum();
            return  frustum.cubeInFrustum(mn.x,mx.x,mn.y,mx.y,mn.z,mx.z);
        }
        /// <summary>
        /// 点到包围盒的距离(盒内返回 0)
        /// </summary>
        /// <param name="point">点</param>
        /// <param name="box">包围盒</param>
        /// <returns>距离</returns>
        static  real    distanceToBox(const real3& point,const aabb3dr& box)
        {
            const   auto&   mn  =   box.getMinimum();
            const   auto&   mx  =   box.getMaximum();
            const   real    dx  =   (std::max)({mn.x - point.x, real(0.0), point.x - mx.x});
            const   real    dy  =   (std::max)({mn.y - point.y, real(0.0), point.y - mx.y});
            const   real    dz  =   (std::max)({mn.z - point.z, real(0.0), point.z - mx.z});
            return  std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        /// <summary>
        /// 收集某个瓦片需要预读取的内容(用于父瓦片细化)
        /// </summary>
        /// <param name="index">瓦片下标</param>
        /// <param name="frustum">视锥</param>
        /// <param name="pxScale">像素/世界单位比例</param>
        void    collectLoads(uint32 index,const FrustumR& frustum,real pxScale)
        {
            if (index >= _nodes.size())
                return;
            NodeInfo&   n   =   _nodes[index];
            if (!boxInFrustum(n,frustum))
                return;
            if (n.hasContent)
            {
                if (n.state == StateEmpty)
                {
                    const   real    dist    =   (std::max)(real(0.1),distanceToBox(_eye,n.worldBox));
                    const   real    px      =   real(n.geometricError) * pxScale / dist;
                    /// 低于可见阈值的瓦片本帧不会被显示,预取它只会白占上传预算
                    if (px >= kMinVisiblePixels)
                        _hints.push_back({index,float(px)});
                }
                return;
            }
            for (uint32 child : n.children)
                collectLoads(child,frustum,pxScale);
        }
        /// <summary>
        /// 视锥 + 屏幕误差选择
        /// </summary>
        /// <param name="camera">当前相机</param>
        void    select(FECamera& camera)
        {
            std::fill(_wanted.begin(),_wanted.end(),uint8(0));
            std::fill(_priority.begin(),_priority.end(),0.0f);
            _hints.clear();
            _eye        =   camera.getEye();
            const   real    viewH   =   (std::max)(real(1.0),camera.getViewSize().y);
            /// 距离 1 处的像素/世界单位比例
            _pxScale    =   camera.getProject()[1][1] * viewH * real(0.5);
            _frustum    =   camera.extract();
            selectTile(0);
        }
        /// <summary>
        /// 递归选择单个瓦片
        /// </summary>
        /// <param name="index">瓦片下标</param>
        /// <returns>true 表示该子树有内容被选中</returns>
        bool    selectTile(uint32 index)
        {
            if (index >= _nodes.size())
                return  false;
            NodeInfo&   n   =   _nodes[index];
            if (!boxInFrustum(n,_frustum))
                return  false;
            /// 无内容的组织节点:自身不显示, 向下选择并预读可见子瓦片
            if (!n.hasContent)
            {
                for (uint32 child : n.children)
                    collectLoads(child,_frustum,_pxScale);
                bool    any =   false;
                for (uint32 child : n.children)
                    any |=  selectTile(child);
                return  any;
            }
            const   real    dist    =   (std::max)(real(0.1),distanceToBox(_eye,n.worldBox));
            const   real    px      =   real(n.geometricError) * _pxScale / dist;
            const   bool    refine  =   (px > kMaxSSE && !n.children.empty());
            if (refine && childrenReady(index))
            {
                bool    any =   false;
                for (uint32 child : n.children)
                    any |=  selectTile(child);
                return  any;
            }
            /// 当前瓦片尚未加载:先把自己加入预读取(父瓦片为空时不能只读孙子瓦片)
            /// 低于可见阈值的瓦片不会显示,预取只会白占上传预算
            if (n.state != StateReady && px >= kMinVisiblePixels)
                _hints.push_back({index,float(px)});
            if (refine)
            {
                /// 子瓦片尚未全部就绪:保留父瓦片,同时预读可见子瓦片
                for (uint32 child : n.children)
                    collectLoads(child,_frustum,_pxScale);
            }
            /// 未提交到工厂的瓦片不能标记为显示(否则只改可见性但没有任何绘制)
            if (n.state == StateReady && n.dispatched && !n.failed && px >= kMinVisiblePixels)
            {
                _wanted[index]      =   1;
                _priority[index]    =   float(px);
                n.lastWanted        =   _frame;
                n.lastSeen          =   _elapsed;
                return  true;
            }
            return  false;
        }
        /// <summary>
        /// 估算一组内容节点的纹理显存占用(按 RGBA8 计,去重同一纹理)。
        /// 倾斜摄影瓦片的 glb 只有几百 KB,但解码后的贴图是 MB 级,
        /// 内存预算必须把纹理算进去,否则永远不会触发卸载。
        /// </summary>
        /// <param name="meshes">解析出的内容节点</param>
        /// <returns>纹理字节数估算</returns>
        uint64  estimateTextureBytes(const Nodes& meshes) const
        {
            uint64                      bytes   =   0;
            std::unordered_set<const FETexture*>  seen;
            for (auto& mesh : meshes)
            {
                if (mesh == nullptr)
                    continue;
                auto    mat     =   mesh->material();
                auto    tilesMat=   (mat != nullptr) ? mat->as<FEMaterialTiles>() : nullptr;
                if (tilesMat == nullptr)
                    continue;
                auto    tex     =   tilesMat->texture();
                if (tex == nullptr || !seen.insert(tex.get()).second)
                    continue;
                bytes   +=  uint64(tex->width()) * uint64(tex->height()) * 4ull;
            }
            return  bytes;
        }
        /// <summary>
        /// 主线程:取出读取结果并解析挂载
        /// </summary>
        void    drain()
        {
            std::deque<LoadResult>  batch;
            {
                std::lock_guard<std::mutex> lock(_mutex);
                while (!_results.empty() && batch.size() < kUploadsPerFrame)
                {
                    batch.emplace_back(std::move(_results.front()));
                    _results.pop_front();
                }
            }
            /// 结果队列腾出空位，唤醒可能等待的后台线程
            _cv.notify_all();
            for (auto& result : batch)
            {
                if (result.index >= _nodes.size())
                    continue;
                NodeInfo&   n   =   _nodes[result.index];
                if (!result.ok)
                {
                    /// 读取失败不再逐帧重试;标记失败,父瓦片继续兜底显示而不是被替换
                    n.state         =   StateReady;
                    n.dispatched    =   true;
                    n.failed        =   true;
                    n.lastWanted    =   _frame;
                    n.lastSeen      =   _elapsed;
                    continue;
                }
                const   uint32  bytes   =   uint32(result.bytes);
                Nodes   meshes  =   std::move(result.meshes);
                if (meshes.empty())
                {
                    n.state         =   StateReady;
                    n.dispatched    =   true;
                    n.failed        =   true;
                    n.lastWanted    =   _frame;
                    n.lastSeen      =   _elapsed;
                    continue;
                }
                Node    contentNode =   ensureContent(n);
                for (auto& mesh : meshes)
                    contentNode->addChild(mesh);
                contentNode->update();
                n.meshes        =   meshes;
                n.state         =   StateReady;
                n.dispatched    =   false;
                /// 内存预算必须计入解码后的纹理:glb 只有几百 KB,
                /// 但一张 2K RGBA 贴图就是 16MB,只按 glb 计费会让预算永远打不满
                n.dataSize      =   uint64(bytes) + estimateTextureBytes(meshes);
                /// 预取(非 wanted)瓦片也要刷新 lastWanted,
                /// 否则 lastWanted 为 0 会被 evict 当帧判为"长期不可见"而立刻卸载,
                /// 造成"每帧解析一个瓦片又卸载一个瓦片"的死循环,上传预算永远被浪费
                n.lastWanted    =   _frame;
                n.lastSeen      =   _elapsed;
                _loadedBytes    +=  n.dataSize;
                setVisible(n,_wanted[result.index] != 0);
                _pendingReady.emplace_back(result.index);
            }
        }
        /// <summary>
        /// 主线程:把可见但未加载的瓦片按优先级投递给工作线程
        /// </summary>
        void    enqueue()
        {
            std::vector<LoadRequest>    candidates;
            for (uint32 i = 0; i < uint32(_nodes.size()); ++i)
            {
                if (_wanted[i] == 0 || _nodes[i].state != StateEmpty)
                    continue;
                candidates.push_back({i,_priority[i]});
            }
            /// 常驻已到上限时只补可见瓦片,停止后台预取,避免内存/节点数持续上涨
            uint32  resident    =   0;
            for (auto& n : _nodes)
            {
                if (n.state == StateReady)
                    ++ resident;
            }
            if (resident < kMaxResidentTiles * 3 / 4)
            {
                for (auto& hint : _hints)
                {
                    if (hint.index >= _nodes.size() || _nodes[hint.index].state != StateEmpty)
                        continue;
                    candidates.push_back(hint);
                }
            }
            if (candidates.empty())
                return;
            std::sort(candidates.begin(),candidates.end(),[](const LoadRequest& a,const LoadRequest& b)
            {
                return  a.priority > b.priority;
            });
            candidates.erase(std::unique(candidates.begin(),candidates.end(),
                                         [](const LoadRequest& a,const LoadRequest& b)
                                         {
                                             return  a.index == b.index;
                                         }),candidates.end());
            std::lock_guard<std::mutex> lock(_mutex);
            if (_stop.load())
                return;
            /// 在途 = 待读取请求 + 已读取待上传结果，两者合计受 kMaxInFlight 限制
            const   uint32  inFlight    =   uint32(_requests.size() + _results.size());
            const   uint32  space       =   inFlight < kMaxInFlight
                                            ?   uint32(kMaxInFlight - inFlight) : 0;
            for (uint32 i = 0; i < candidates.size() && i < space; ++i)
            {
                NodeInfo&   n   =   _nodes[candidates[i].index];
                if (n.state != StateEmpty)
                    continue;
                n.state         =   StateQueued;
                n.failed        =   false;
                _requests.emplace_back(candidates[i]);
            }
            _cv.notify_one();
        }
        /// <summary>
        /// 判断瓦片是否有已加载的后代。父瓦片是子树的兜底显示数据,
        /// 有后代常驻时不能先释放父瓦片,否则后代卸载后会出现空洞。
        /// </summary>
        /// <param name="index">瓦片下标</param>
        /// <returns>true 表示存在已加载后代</returns>
        bool    hasLoadedDescendant(uint32 index) const
        {
            if (index >= _nodes.size())
                return  false;
            for (uint32 child : _nodes[index].children)
            {
                if (child >= _nodes.size())
                    continue;
                const   NodeInfo&   c   =   _nodes[child];
                if ((c.state == StateReady && !c.failed) || hasLoadedDescendant(child))
                    return  true;
            }
            return  false;
        }
        /// <summary>
        /// 判断瓦片是否有"已加载并已提交"的内容祖先。
        /// 根到该瓦片之间若没有可显示的内容瓦片, 它本身就是该区域的唯一兜底数据,
        /// 卸载后无父级可显示, 必须常驻。
        /// 只判断 hasContent 不够: 祖先可能尚未加载或已被卸载,
        /// 此时卸载本瓦片会让整片区域没有任何可绘制数据(级联卸载出空洞)。
        /// </summary>
        /// <param name="index">瓦片下标</param>
        /// <returns>true 表示存在已加载的内容祖先</returns>
        bool    hasLoadedContentfulAncestor(uint32 index) const
        {
            uint32  p   =   _nodes[index].parent;
            while (p != 0xFFFFFFFFu && p < _nodes.size())
            {
                const   NodeInfo&   a   =   _nodes[p];
                if (a.hasContent && a.state == StateReady && a.dispatched && !a.failed)
                    return  true;
                p   =   a.parent;
            }
            return  false;
        }
        /// <summary>
        /// 卸载长时间不可见或超出预算的瓦片
        /// </summary>
        void    evict()
        {
            auto    tryEvict    =   [this](uint32 index) -> bool
            {
                if (index == 0)
                    return  false;
                NodeInfo&   n   =   _nodes[index];
                /// 失败瓦片没有数据可释放, 保留失败标记避免反复重读
                if (n.state != StateReady || n.visible || n.failed)
                    return  false;
                /// 本帧刚被选中但还没走到 applyVisibility 的瓦片不能卸载,
                /// 否则会出现"本帧要显示、却被当帧摘掉"的空洞
                if (_wanted[index] != 0)
                    return  false;
                /// 有已加载后代时父瓦片必须留着兜底
                if (hasLoadedDescendant(index))
                    return  false;
                /// 没有"已加载"的内容祖先时, 本瓦片就是该区域当前唯一可显示数据
                if (!hasLoadedContentfulAncestor(index))
                    return  false;
                n.state         =   StateEmpty;
                _loadedBytes    -=  (std::min)(_loadedBytes,uint64(n.dataSize));
                _pendingRemove.emplace_back(index);
                return  true;
            };
            /// 1. 长期不可见(按真实时间, 低帧率下也能及时卸载)
            for (uint32 i = 1; i < uint32(_nodes.size()); ++i)
            {
                NodeInfo&   n   =   _nodes[i];
                if (n.state == StateReady && _wanted[i] == 0
                    && _elapsed - n.lastSeen > kUnloadSeconds)
                {
                    tryEvict(i);
                }
            }
            /// 2. 常驻瓦片数/内存预算超限:优先卸载最久未见的瓦片
            uint32  resident    =   0;
            std::vector<uint32> candidates;
            for (uint32 i = 1; i < uint32(_nodes.size()); ++i)
            {
                if (_nodes[i].state != StateReady)
                    continue;
                ++ resident;
                if (_wanted[i] == 0)
                    candidates.emplace_back(i);
            }
            const   bool    overCount   =   resident > kMaxResidentTiles;
            const   bool    overBytes   =   _loadedBytes > kMaxLoadedBytes;
            if (!overCount && !overBytes)
                return;
            std::sort(candidates.begin(),candidates.end(),[this](uint32 a,uint32 b)
            {
                return  _nodes[a].lastSeen < _nodes[b].lastSeen;
            });
            for (size_t i = 0; i < candidates.size(); ++i)
            {
                /// 数量与字节都回到水线以下才停
                if (resident <= kMaxResidentTiles && _loadedBytes <= kMaxLoadedBytes * 3 / 4)
                    break;
                if (tryEvict(candidates[i]))
                    -- resident;
            }
        }
        /// <summary>
        /// 应用本帧显隐结果(走实例状态增量刷新)
        /// </summary>
        void    applyVisibility()
        {
            for (uint32 i = 0; i < uint32(_nodes.size()); ++i)
            {
                NodeInfo&   n   =   _nodes[i];
                if (n.state != StateReady)
                    continue;
                const   bool    visible =   (_wanted[i] != 0);
                if (visible == n.visible)
                    continue;
                setVisible(n,visible);
            }
        }
        /// <summary>
        /// 主线程帧首:把上一帧选出的瓦片增删提交给场景。
        /// 必须早于工厂更新，否则帧末统一清标记时会被丢弃。
        /// </summary>
        /// <param name="scene">所属场景</param>
        void    flushToScene(FEScene& scene)
        {
            /// 1. 先摘除,避免同一帧内被重新挂接后又被移除
            Nodes   removed;
            for (uint32 index : _pendingRemove)
            {
                NodeInfo&   n   =   _nodes[index];
                for (auto& mesh : n.meshes)
                    removed.emplace_back(mesh);
            }
            if (!removed.empty())
                scene.removeNodesFromSystem(removed);
            for (uint32 index : _pendingRemove)
            {
                NodeInfo&   n   =   _nodes[index];
                if (n.content != nullptr)
                {
                    for (auto& mesh : n.meshes)
                        n.content->removeChild(mesh);
                }
                n.meshes.clear();
                /// 卸载后销毁内容包裹节点,否则即使内容已释放,
                /// 每个加载过的瓦片仍会永久留下一个空节点(2586 个)
                if (n.content != nullptr)
                {
                    if (_root != nullptr)
                        _root->removeChild(n.content);
                    n.content   =   nullptr;
                }
                n.dispatched    =   false;
                n.visible       =   false;
            }
            _pendingRemove.clear();

            /// 2. 再挂接本帧已就绪的瓦片
            Nodes   added;
            Nodes   updated;
            for (uint32 index : _pendingReady)
            {
                NodeInfo&   n   =   _nodes[index];
                if (n.state != StateReady || n.meshes.empty())
                    continue;
                for (auto& mesh : n.meshes)
                {
                    if (n.dispatched)
                        updated.emplace_back(mesh);
                    else
                        added.emplace_back(mesh);
                }
                n.dispatched    =   true;
            }
            if (!added.empty())
            {
                /// 瓦片几何互不相同、运行期频繁增删:显式指定逐节点工厂作为候选,
                /// 避免批量工厂每次增删都全量重建交错顶点缓冲
                if (_factory == nullptr)
                    _factory    =   new FEFactoryTiles(_ctx);
                DispatchOption  option;
                option._reuseExisting   =   true;
                option._factorys.emplace_back(_factory);
                scene.dispatchNodesToSystem(added,nullptr,option);
            }
            if (!updated.empty())
                scene.updateNodesToSystem(updated);
            _pendingReady.clear();
        }
        /// <summary>
        /// 把 flushToScene 投递到下一帧首执行
        /// </summary>
        /// <param name="scene">所属场景</param>
        void    queueFlush(FEScene& scene)
        {
            if (_flushQueued || (_pendingReady.empty() && _pendingRemove.empty()))
                return;
            _flushQueued    =   true;
            FEScene*        target  =   &scene;
            FETilesLod*     self    =   this;
            QueueItems      items;
            QueueItem       item    =   new FEQueueItem();
            item->_runable  +=  [target,self]()
            {
                self->_flushQueued  =   false;
                self->flushToScene(*target);
            };
            items.emplace_back(item);
            scene.postRunable(std::move(items));
        }
        /// <summary>
        /// 后台线程:按优先级读取瓦片字节，结果交给主线程
        /// </summary>
        void    workerLoop()
        {
            for (;;)
            {
                LoadRequest req;
                {
                    std::unique_lock<std::mutex>    lock(_mutex);
                    _cv.wait(lock,[this]
                    {
                        return  _stop.load() || !_requests.empty();
                    });
                    if (_stop.load())
                        break;
                    auto    best    =   _requests.begin();
                    for (auto itr = _requests.begin(); itr != _requests.end(); ++itr)
                    {
                        if (itr->priority > best->priority)
                            best    =   itr;
                    }
                    req =   *best;
                    _requests.erase(best);
                }
                LoadResult  result;
                result.index    =   req.index;
                if (req.index < _nodes.size())
                {
                    uint8s  raw;
                    result.ok   =   readFileBytes(_nodes[req.index].uri,raw);
                    if (result.ok)
                    {
                        result.bytes    =   uint64(raw.size());
                        /// glb 解析、图片解码、mip 生成都在工作线程完成:
                        /// 单瓦片耗时 30~120ms,留在主线程会直接造成掉帧
                        auto    parseBegin  =   std::chrono::high_resolution_clock::now();
                        result.meshes   =   parseTileBuffer(std::move(raw),_nodes[req.index].uri);
                        const   double  parseMs =   std::chrono::duration<double,std::milli>(
                                                        std::chrono::high_resolution_clock::now() - parseBegin).count();
                        if (parseMs > 15.0)
                            LOG_WAR("tiles parse %.1f ms: %s",parseMs,_nodes[req.index].uri.c_str());
                    }
                }
                {
                    /// 结果队列满时等待主线程取走，不能丢弃(否则瓦片会永远停在 Queued)
                    std::unique_lock<std::mutex>    lock(_mutex);
                    _cv.wait(lock,[this]
                    {
                        return  _stop.load() || _results.size() < kMaxResults;
                    });
                    if (_stop.load())
                        break;
                    _results.emplace_back(std::move(result));
                }
            }
        }
    protected:
        /// <summary>
        /// 当前帧相机位置(select 内使用)
        /// </summary>
        real3       _eye        =   real3(0.0);
        /// <summary>
        /// 当前帧像素/世界单位比例
        /// </summary>
        real        _pxScale    =   1.0;
        /// <summary>
        /// 当前帧视锥
        /// </summary>
        FrustumR    _frustum;
    };
    using   TilesLod    =   SharedPtr<FETilesLod>;
}
