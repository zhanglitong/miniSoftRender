
#include    <cstdio>

#include    "../../inc/graphic/FERenderingDeviceGraph.hpp"

using   namespace   FE;

static  int     s_failures  =   0;

#define     CHECK(expr) \
    do { if (!(expr)) { std::printf("    [FAIL] %s:%d  %s\n", __FILE__, __LINE__, #expr); ++s_failures; } } while(0)

/// <summary>
/// 构造测试用图像描述
/// </summary>
/// <param name="format">图像格式，默认 RGBA8 UNORM</param>
/// <param name="width">宽度，默认 1280</param>
/// <param name="height">高度，默认 720</param>
/// <returns>填充好的图像描述</returns>
static  FERDGImageDesc  makeImageDesc(FEFormat format = FMT_R8G8B8A8_UNORM,uint32 width = 1280,uint32 height = 720)
{
    FERDGImageDesc  desc;
    desc._format    =   format;
    desc._width     =   width;
    desc._height    =   height;
    return  desc;
}

/// <summary>
/// 构造测试用缓冲描述
/// </summary>
/// <param name="size">字节数，默认 256</param>
/// <returns>填充好的缓冲描述</returns>
static  FERDGBufferDesc    makeBufferDesc(uint64 size = 256)
{
    FERDGBufferDesc desc;
    desc._size  =   size;
    return  desc;
}

/// <summary>
/// 打印图对象中累计的错误信息，便于定位失败原因
/// </summary>
/// <param name="graph">待检查的图对象</param>
static  void    printErrors(const FERenderingDeviceGraph& graph)
{
    for (const auto& e : graph.errors())
        std::printf("      error: %s\n",e.c_str());
}

/// <summary>
/// 附件描述 -> RenderInfo：颜色/解析/深度/清屏值/矩形
/// </summary>
static  void    testAttachmentRenderInfo()
{
    std::printf("  attachment render info\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(2);

    const   auto    color   =   graph.importImage(makeImageDesc(),nullptr,"color");
    const   auto    resolve =   graph.importImage(makeImageDesc(),nullptr,"resolve");
    const   auto    depth   =   graph.importImage(makeImageDesc(FMT_D32_S8_UNORM),nullptr,"depth");
    CHECK(color.isValid());
    CHECK(resolve.isValid());
    CHECK(depth.isValid());

    const   auto    pass    =   graph.addPass("main",RDG_PASS_GRAPHIC);

    FERDGColorAttachmentDesc    colorDesc;
    colorDesc._resource =   color;
    colorDesc._resolve  =   resolve;
    colorDesc._load     =   RDG_LOAD_CLEAR;
    colorDesc._store    =   RDG_STORE_STORE;
    colorDesc._clear    =   float4(0.1f,0.2f,0.3f,1.0f);
    CHECK(graph.color(pass,colorDesc));

    FERDGDepthAttachmentDesc    depthDesc;
    depthDesc._resource     =   depth;
    depthDesc._load         =   RDG_LOAD_CLEAR;
    depthDesc._store        =   RDG_STORE_DONT_CARE;
    depthDesc._clearDepth   =   0.5f;
    depthDesc._clearStencil =   3;
    CHECK(graph.depth(pass,depthDesc));

    RectU32 rect(4,8,644,368);
    CHECK(graph.setRect(pass,rect));

    const   bool    ok  =   graph.compile();
    if (!ok)
        printErrors(graph);
    CHECK(ok);

    FECmdBuffer::RenderInfo info;
    CHECK(graph.buildRenderInfo(pass,info));
    CHECK(info._colors.size() == 1);
    CHECK(info._colors[0] == nullptr);
    CHECK(info._resolveColors.size() == 1);
    CHECK(info._resolveColors[0] == nullptr);
    CHECK(info._colorCount == 1u);
    CHECK(info._colorFormats[0] == FMT_R8G8B8A8_UNORM);
    CHECK(info._depthFormat == FMT_D32_S8_UNORM);
    CHECK(info._sampleCount == 1u);
    CHECK(info._loadColor == false);
    CHECK(info._loadDepth == false);
    CHECK(info._clearColor.x == 0.1f);
    CHECK(info._clearColor.y == 0.2f);
    CHECK(info._clearColor.z == 0.3f);
    CHECK(info._clearDepth == 0.5f);
    CHECK(info._clearStencil == 3u);
    CHECK(info._rect.width() == 640u);
    CHECK(info._rect.height() == 360u);

    /// 非法句柄必须被拒绝
    FERDGPassId badPass;
    CHECK(!graph.setRect(badPass,rect));
    CHECK(!graph.buildRenderInfo(badPass,info));
}

/// <summary>
/// 基础 color()/depth() 重载仍工作，且不产生 resolve 列表
/// </summary>
static  void    testLegacyAttachmentOverloads()
{
    std::printf("  legacy attachment overloads\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(3);

    const   auto    color   =   graph.importImage(makeImageDesc(),nullptr,"color");
    const   auto    depth   =   graph.importImage(makeImageDesc(FMT_D32_S8_UNORM),nullptr,"depth");
    const   auto    pass    =   graph.addPass("main",RDG_PASS_GRAPHIC);

    CHECK(graph.color(pass,color,RDG_LOAD_CLEAR,RDG_STORE_STORE));
    CHECK(graph.depth(pass,depth,RDG_LOAD_LOAD,RDG_STORE_DONT_CARE));

    CHECK(graph.compile());

    FECmdBuffer::RenderInfo info;
    CHECK(graph.buildRenderInfo(pass,info));
    CHECK(info._colors.size() == 1);
    CHECK(info._resolveColors.empty());
    CHECK(info._colorCount == 1u);
    CHECK(info._depthFormat == FMT_D32_S8_UNORM);
    CHECK(info._loadColor == false);
    CHECK(info._loadDepth);
    /// 未显式设置矩形时由附件声明尺寸推导
    CHECK(info._rect.width() == 1280u);
    CHECK(info._rect.height() == 720u);
}

/// <summary>
/// 最小帧：Upload -> MainPass -> Present，验证依赖、附件、生命周期
/// </summary>
static  void    testMinimalFrame()
{
    std::printf("  minimal frame\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(0);

    const   auto    color   =   graph.importImage(makeImageDesc(),nullptr,"color");
    const   auto    depth   =   graph.createImage(makeImageDesc(FMT_D32_S8_UNORM),"depth");
    const   auto    camera  =   graph.importBuffer(makeBufferDesc(256),nullptr,"cameraUBO");

    CHECK(color.isValid());
    CHECK(depth.isValid());
    CHECK(camera.isValid());

    const   auto    upload  =   graph.addPass("upload",RDG_PASS_TRANSFER);
    CHECK(graph.write(upload,camera,RDG_USAGE_TRANSFER_DST));

    const   auto    mainPass    =   graph.addPass("main",RDG_PASS_GRAPHIC);
    CHECK(graph.read(mainPass,camera,RDG_USAGE_UNIFORM_READ));
    CHECK(graph.color(mainPass,color,RDG_LOAD_CLEAR,RDG_STORE_STORE));
    CHECK(graph.depth(mainPass,depth,RDG_LOAD_CLEAR,RDG_STORE_STORE));

    const   auto    present =   graph.addPass("present",RDG_PASS_PRESENT);
    CHECK(graph.present(present,color));

    const   bool    ok  =   graph.compile();
    if (!ok)
        printErrors(graph);
    CHECK(ok);
    CHECK(graph.passCount() == 3);
    CHECK(graph.resourceCount() == 3);

    CHECK(graph.passExecuteIndex(upload) < graph.passExecuteIndex(mainPass));
    CHECK(graph.passExecuteIndex(mainPass) < graph.passExecuteIndex(present));

    uint32  first   =   ~0u;
    uint32  last    =   ~0u;
    CHECK(graph.resourceLifetime(depth,first,last));
    CHECK(first == graph.passExecuteIndex(mainPass));
    CHECK(last == graph.passExecuteIndex(mainPass));

    const   String  text    =   graph.dump();
    CHECK(text.find("cameraUBO#1") != String::npos);
    CHECK(text.find("compiled=1") != String::npos);
    CHECK(text.find("lifetime=[") != String::npos);
}

/// <summary>
/// 同帧多次写 CameraUBO（探针/天空烘焙场景），读必须绑定各自版本
/// </summary>
static  void    testVersionChain()
{
    std::printf("  resource versions\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(1);

    const   auto    camera  =   graph.importBuffer(makeBufferDesc(),nullptr,"cameraUBO");

    CHECK(graph.update(camera));
    CHECK(graph.resourceVersion(camera) == 1);

    const   auto    probe0  =   graph.addPass("probe0",RDG_PASS_COMPUTE);
    CHECK(graph.read(probe0,camera,RDG_USAGE_UNIFORM_READ));

    CHECK(graph.update(camera));
    CHECK(graph.resourceVersion(camera) == 2);

    const   auto    probe1  =   graph.addPass("probe1",RDG_PASS_COMPUTE);
    CHECK(graph.read(probe1,camera,RDG_USAGE_UNIFORM_READ));

    const   bool    ok  =   graph.compile();
    if (!ok)
        printErrors(graph);
    CHECK(ok);
    CHECK(graph.passExecuteIndex(probe0) < graph.passExecuteIndex(probe1));

    const   String  text    =   graph.dump();
    CHECK(text.find("cameraUBO#1") != String::npos);
    CHECK(text.find("cameraUBO#2") != String::npos);
}

/// <summary>
/// 临时资源被读但没有生产者，必须编译失败
/// </summary>
static  void    testMissingProducer()
{
    std::printf("  missing producer\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(2);

    const   auto    tex     =   graph.createImage(makeImageDesc(),"sceneTex");
    const   auto    pass    =   graph.addPass("main",RDG_PASS_GRAPHIC);
    CHECK(graph.read(pass,tex,RDG_USAGE_SHADER_READ));

    CHECK(!graph.compile());
    CHECK(!graph.errors().empty());
}

/// <summary>
/// 用途与资源类型不匹配，声明时即失败
/// </summary>
static  void    testUsageKindMismatch()
{
    std::printf("  usage/kind mismatch\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(3);

    const   auto    image   =   graph.createImage(makeImageDesc(),"sceneTex");
    const   auto    pass    =   graph.addPass("main",RDG_PASS_GRAPHIC);

    CHECK(!graph.read(pass,image,RDG_USAGE_UNIFORM_READ));
    CHECK(!graph.errors().empty());

    const   auto    buffer  =   graph.createBuffer(makeBufferDesc(),"oitNodes");
    CHECK(!graph.write(pass,buffer,RDG_USAGE_COLOR_ATTACHMENT));
}

/// <summary>
/// beginFrame 之后旧句柄必须失效
/// </summary>
static  void    testStaleHandle()
{
    std::printf("  stale handle\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(4);

    const   auto    oldBuffer   =   graph.createBuffer(makeBufferDesc(),"oitNodes");

    graph.beginFrame(5);
    CHECK(graph.errors().empty());

    const   auto    pass    =   graph.addPass("reset",RDG_PASS_TRANSFER);
    CHECK(!graph.write(pass,oldBuffer,RDG_USAGE_TRANSFER_DST));
    CHECK(!graph.errors().empty());
}

/// <summary>
/// readWrite 资源自身产生版本；OIT 链表结构
/// </summary>
static  void    testReadWriteBuffer()
{
    std::printf("  readWrite buffer\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(6);

    const   auto    nodes   =   graph.createBuffer(makeBufferDesc(1 << 20),"oitNodes");
    /// 仅有 storage 读写、没有颜色/深度附件,按计算类 pass 声明
    const   auto    pass    =   graph.addPass("oit.geometry",RDG_PASS_COMPUTE);

    CHECK(graph.readWrite(pass,nodes,RDG_USAGE_STORAGE_READ | RDG_USAGE_STORAGE_WRITE));
    CHECK(graph.resourceVersion(nodes) == 1);

    const   bool    ok  =   graph.compile();
    if (!ok)
        printErrors(graph);
    CHECK(ok);

    uint32  first   =   ~0u;
    uint32  last    =   ~0u;
    CHECK(graph.resourceLifetime(nodes,first,last));
    CHECK(first == graph.passExecuteIndex(pass));
    CHECK(last == graph.passExecuteIndex(pass));
}

/// <summary>
/// 读后写（WAR）必须保证顺序：w1 -> r -> w2
/// </summary>
static  void    testWarOrdering()
{
    std::printf("  WAR ordering\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(7);

    const   auto    buffer  =   graph.createBuffer(makeBufferDesc(),"sceneData");

    const   auto    w1  =   graph.addPass("write1",RDG_PASS_TRANSFER);
    CHECK(graph.write(w1,buffer,RDG_USAGE_TRANSFER_DST));

    const   auto    r   =   graph.addPass("read",RDG_PASS_COMPUTE);
    CHECK(graph.read(r,buffer,RDG_USAGE_UNIFORM_READ));

    const   auto    w2  =   graph.addPass("write2",RDG_PASS_TRANSFER);
    CHECK(graph.write(w2,buffer,RDG_USAGE_TRANSFER_DST));

    const   bool    ok  =   graph.compile();
    if (!ok)
        printErrors(graph);
    CHECK(ok);
    CHECK(graph.passExecuteIndex(w1) < graph.passExecuteIndex(r));
    CHECK(graph.passExecuteIndex(r) < graph.passExecuteIndex(w2));
}

/// <summary>
/// 非法描述符必须被拒绝
/// </summary>
static  void    testInvalidDescriptor()
{
    std::printf("  invalid descriptor\n");

    FERenderingDeviceGraph  graph;
    graph.beginFrame(8);

    const   auto    image   =   graph.createImage(FERDGImageDesc(),"badImage");
    CHECK(!image.isValid());

    const   auto    buffer  =   graph.createBuffer(FERDGBufferDesc(),"badBuffer");
    CHECK(!buffer.isValid());

    CHECK(graph.errors().size() == 2);
}

/// <summary>
/// 测试入口：依次执行各组模型自测，并汇总失败数量
/// </summary>
/// <returns>全部通过返回 0，否则返回非 0</returns>
int     main(int,char**)
{
    std::printf("[test.rdg] render graph model self-test\n");

    testMinimalFrame();
    testAttachmentRenderInfo();
    testLegacyAttachmentOverloads();
    testVersionChain();
    testMissingProducer();
    testUsageKindMismatch();
    testStaleHandle();
    testReadWriteBuffer();
    testWarOrdering();
    testInvalidDescriptor();

    if (s_failures == 0)
    {
        std::printf("[test.rdg] all checks passed\n");
        return  0;
    }

    std::printf("[test.rdg] %d check(s) failed\n",s_failures);
    return  1;
}
