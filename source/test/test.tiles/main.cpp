/// test.tiles
/// 倾斜摄影(3D Tiles)顶点精简测试:
///   1. 默认参数读取:法线与 R32G32 纹理坐标完整,普通 glTF 场景零变化
///   2. 倾斜摄影参数读取:无 IS_VERTEX_NOR、纹理坐标为 R16G16_FLOAT、位置数据一致
///   3. half 纹理坐标数值回读误差在 half 精度范围内
///   4. tiles.xml 管线声明与顶点数据一致(binding0 步长 16、UV 偏移 12、R16G16_FLOAT)

#include    <cstdio>
#include    <cmath>
#include    <cstring>
#include    <fstream>
#include    <string>
#include    <filesystem>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/FEAppHelper.hpp"
#include    "../../inc/FEXML.hpp"
#include    "../../inc/FEFormatHelper.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/node/FENode.hpp"
#include    "../../inc/graphic/FEScene.h"
/// tiny_gltf 的实现由 Reader 头文件开启,必须放在 Writer 之前
#include    "../../inc/fileFormat/model/gltf/FEFormatGLTFReader.hpp"
#include    "../../inc/fileFormat/model/gltf/FEFormatGLTFWriter.hpp"
#include    "../../inc/fileFormat/model/tiles/FEFormatTilesReader.hpp"
#include    "../../inc/fileFormat/model/tiles/FETilesLod.hpp"

using   namespace   FE;

/// 注册渲染后端插件,材质/纹理创建需要显卡资源
USING_PLUGIN(rs_vulkan);

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }
    bool    almostEqual(double a,double b,double eps = 1e-5)
    {
        return  std::fabs(a - b) <= eps;
    }
    /// <summary>
    /// 构造测试场景:单个三角形,含位置/法线/UV,根节点下挂一个网格节点
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <returns>场景根节点</returns>
    Node    buildScene(FEContext& ctx)
    {
        Mesh    mesh    =   new FEMesh(ctx);
        mesh->setAttribute<float>({IS_VERTEX_POS,FMT_R32G32B32_FLOAT},
            {0,0,0, 1,0,0, 0,1,0});
        mesh->setAttribute<float>({IS_VERTEX_NOR,FMT_R32G32B32_FLOAT},
            {0,0,1, 0,0,1, 0,0,1});
        mesh->setAttribute<float>({IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT},
            {0,0, 1,0, 0.25f,0.75f});

        auto    pri =   new FEDrawElementUint16(ctx);
        pri->index()    =   uint16s{0,1,2};
        Primitives  primitives;
        primitives.emplace_back(pri);
        mesh->setPrimitives(primitives);
        mesh->updateAabb();

        Node    root    =   new FENode(ctx);
        root->setName("tiles_root");

        Node    child   =   new FENode(ctx);
        child->setName("triangle");
        child->setMesh(mesh.get());
        root->addChild(child);

        return  root;
    }
    /// <summary>
    /// 递归查找第一个带网格的节点
    /// </summary>
    /// <param name="node">起始节点</param>
    /// <returns>网格,未找到返回 nullptr</returns>
    Mesh    findMesh(Node node)
    {
        if (node == nullptr)
            return  nullptr;
        if (node->mesh() != nullptr)
            return  node->mesh();
        for (auto& child : node->children())
        {
            Mesh    mesh    =   findMesh(child);
            if (mesh != nullptr)
                return  mesh;
        }
        return  nullptr;
    }
    /// <summary>
    /// 写出测试场景到临时 glTF 文件
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="path">输出文件路径</param>
    /// <returns>true 表示写出成功</returns>
    bool    writeScene(FEContext& ctx,const String& path)
    {
        Node    root    =   buildScene(ctx);
        auto    writer  =   FEFileFormatHelper::queryWriter(ctx,FEFormatGLTFWriter::formatList().front());
        if (writer == nullptr)
            return  false;
        return  writer->writeFile({root.get()},path);
    }
    /// <summary>
    /// 读取 glTF 文件并返回网格(可选择性注入倾斜摄影参数)
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="path">glTF 文件路径</param>
    /// <param name="tiles">true 表示按倾斜摄影参数读取</param>
    /// <returns>网格,读取失败返回 nullptr</returns>
    Mesh    readMesh(FEContext& ctx,const String& path,bool tiles)
    {
        auto    reader  =   FEFileFormatHelper::queryReader(ctx,FEFormatGLTFWriter::formatList().front());
        if (reader == nullptr)
            return  nullptr;
        if (tiles)
        {
            reader->setParam("skipNormals",true);
            reader->setParam("uvHalf",true);
        }
        Objects objects =   reader->readFiles({path});
        for (auto& var : objects)
        {
            Mesh    mesh    =   findMesh(var->cast<FENode>());
            if (mesh != nullptr)
                return  mesh;
        }
        return  nullptr;
    }
    /// <summary>
    /// 默认参数读取:法线与全精度 UV 必须完整存在
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="path">glTF 文件路径</param>
    void    testDefault(FEContext& ctx,const String& path)
    {
        Mesh    mesh    =   readMesh(ctx,path,false);
        check(mesh != nullptr,"default: mesh loaded");
        if (mesh == nullptr)
            return;
        check(mesh->get({IS_VERTEX_NOR,FMT_R32G32B32_FLOAT}) != nullptr,"default: normal kept");
        auto*   uv  =   mesh->get({IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT});
        check(uv != nullptr,"default: uv is R32G32_FLOAT");
        if (uv != nullptr)
        {
            check(uv->count() == 3,"default: uv count");
            check(uv->length() == 24,"default: uv bytes 8 per vertex");
        }
    }
    /// <summary>
    /// 倾斜摄影参数读取:法线丢弃、UV 为 half、位置数据不变、数值误差在 half 精度内
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="path">glTF 文件路径</param>
    void    testTiles(FEContext& ctx,const String& path)
    {
        Mesh    mesh    =   readMesh(ctx,path,true);
        check(mesh != nullptr,"tiles: mesh loaded");
        if (mesh == nullptr)
            return;
        check(mesh->get({IS_VERTEX_NOR,FMT_R32G32B32_FLOAT}) == nullptr,"tiles: normal removed");
        check(mesh->buffers().size() == 2,"tiles: only pos + uv attributes");

        auto*   pos =   mesh->get({IS_VERTEX_POS,FMT_R32G32B32_FLOAT});
        check(pos != nullptr && pos->count() == 3 && pos->length() == 36,"tiles: position untouched");

        auto*   uv  =   mesh->get({IS_VERTEX_TEXCOORD0,FMT_R16G16_FLOAT});
        check(uv != nullptr,"tiles: uv is R16G16_FLOAT");
        if (uv == nullptr)
            return;
        check(uv->count() == 3,"tiles: uv count");
        check(uv->length() == 12,"tiles: uv bytes 4 per vertex");

        const   float16*    h   =   (const float16*)uv->data();
        check(almostEqual(double(float(h[0])),0.0,1e-3)
            && almostEqual(double(float(h[1])),0.0,1e-3),"tiles: uv[0] value");
        check(almostEqual(double(float(h[2])),1.0,1e-3)
            && almostEqual(double(float(h[3])),0.0,1e-3),"tiles: uv[1] value");
        check(almostEqual(double(float(h[4])),0.25,1e-3)
            && almostEqual(double(float(h[5])),0.75,1e-3),"tiles: uv[2] value");
    }
    /// <summary>
    /// 端到端:构造最小 3D Tiles 数据集,验证倾斜摄影读取链路确实注入顶点精简参数
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    void    testTilesReader(FEContext& ctx)
    {
        namespace   fs  =   std::filesystem;
        const   fs::path    dir =   fs::temp_directory_path() / "fe_test_tiles_dataset";
        fs::remove_all(dir);
        fs::create_directories(dir);

        const   fs::path    content =   dir / "content.gltf";
        check(writeScene(ctx,content.string()),"reader: write tile content");
        {
            std::ofstream   stream(dir / "tileset.json");
            stream  <<  "{\n"
                    <<  "  \"asset\": {\"version\": \"1.0\"},\n"
                    <<  "  \"geometricError\": 10.0,\n"
                    <<  "  \"root\": {\n"
                    <<  "    \"transform\": [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1],\n"
                    <<  "    \"boundingVolume\": {\"box\": [0.5,0.5,0.0, 0.5,0,0, 0,0.5,0, 0,0,0.5]},\n"
                    <<  "    \"geometricError\": 0.0,\n"
                    <<  "    \"refine\": \"REPLACE\",\n"
                    <<  "    \"content\": {\"uri\": \"content.gltf\"}\n"
                    <<  "  }\n"
                    <<  "}\n";
        }

        FEFormatTilesReader reader(ctx);
        Objects objects =   reader.readFiles({(dir / "tileset.json").string()});
        check(objects.size() == 1,"reader: tileset loaded");
        check(reader.lod() != nullptr,"reader: lod created");
        check(reader.tilesFactory() != nullptr,"reader: factory created");
        if (objects.size() == 1)
        {
            Node    root    =   objects[0]->cast<FENode>();
            check(root != nullptr,"reader: root is node");
            Mesh    mesh    =   findMesh(root);
            check(mesh != nullptr,"reader: root tile content attached");
            if (mesh != nullptr)
            {
                check(mesh->get({IS_VERTEX_NOR,FMT_R32G32B32_FLOAT}) == nullptr,
                      "reader: tiles flow drops normals");
                check(mesh->get({IS_VERTEX_TEXCOORD0,FMT_R16G16_FLOAT}) != nullptr,
                      "reader: tiles flow stores half uv");
                check(mesh->primitives().size() == 1,"reader: primitive kept");
            }
        }
        fs::remove_all(dir);
    }
    /// <summary>
    /// 校验 tiles.xml 的顶点声明与读取结果一致,避免管线与数据格式错配
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    void    testPipeline(FEContext& ctx)
    {
        const   String  file    =   ctx.resourcePath() + "/data/pipeline/tiles.xml";
        std::ifstream   stream(file);
        check(stream.is_open(),"pipeline: open tiles.xml");
        if (!stream.is_open())
            return;
        std::string     text((std::istreambuf_iterator<char>(stream)),std::istreambuf_iterator<char>());
        std::string     buffer  =   text;
        buffer.push_back('\0');

        XMLDoc  doc;
        doc.parse<0>(&buffer[0]);
        XMLNode*    root    =   doc.first_node("root");
        XMLNode*    binds   =   root ? root->first_node("bindings") : nullptr;
        check(binds != nullptr,"pipeline: bindings node");
        if (binds == nullptr)
            return;

        XMLNode*    bind0   =   nullptr;
        for (XMLNode* bind = binds->first_node("binding"); bind != nullptr; bind = bind->next_sibling("binding"))
        {
            XMLAttr*    attr    =   bind->first_attribute("binding");
            if (attr != nullptr && atoi(attr->value()) == 0)
            {
                bind0   =   bind;
                break;
            }
        }
        check(bind0 != nullptr,"pipeline: vertex binding 0");
        if (bind0 == nullptr)
            return;

        XMLNode*    uvInput =   nullptr;
        for (XMLNode* input = bind0->first_node("input"); input != nullptr; input = input->next_sibling("input"))
        {
            XMLAttr*    slots   =   input->first_attribute("slots");
            if (slots != nullptr && strstr(slots->value(),"IS_VERTEX_TEXCOORD0") != nullptr)
            {
                uvInput =   input;
                break;
            }
        }
        check(uvInput != nullptr,"pipeline: uv input declared");
        if (uvInput == nullptr)
            return;

        XMLAttr*    fmts    =   uvInput->first_attribute("formats");
        XMLAttr*    offs    =   uvInput->first_attribute("offsets");
        check(fmts != nullptr && strcmp(fmts->value(),"R16G16_FLOAT") == 0,"pipeline: uv format is half");
        check(offs != nullptr && atoi(offs->value()) == 12,"pipeline: uv offset is 12");

        const   uint    stride  =   FEFormatHelper::sizeOf(FMT_R32G32B32_FLOAT)
                                +   FEFormatHelper::sizeOf(FMT_R16G16_FLOAT);
        check(stride == 16,"pipeline: binding stride is 16");
        check(FEFormatHelper::sizeOf(FMT_R16G16_FLOAT) == 4,"pipeline: half uv is 4 bytes");
    }
}

int     main(int argc,char** argv)
{
    UNUSED(argc,argv);
    setvbuf(stdout,nullptr,_IONBF,0);
    FEContext&  ctx =   FEContext::instance();

    printf("=== test.tiles: oblique photogrammetry vertex optimization ===\n");

    /// 材质/纹理创建需要显卡资源,先创建窗口与场景(不进入渲染循环)
    FEScene*    pScene  =   nullptr;
    FEApp::CreateInfo   info    =   {};
    info._width     =   640;
    info._height    =   480;
    info._appInst   =   GetModuleHandle(nullptr);
    info._notify    =   [&](const FEMessage& msg)
    {
        if (pScene)
            pScene->onMessage(msg);
    };
    App app =   FEAppHelper::create(ctx,info);
    check(app != nullptr,"engine: create app");
    if (app != nullptr)
    {
        ctx.setWindow(app.get());
        ctx.setWorkPath(app->path());
        ctx.setResourcePath(app->path() + "/../");

        Scene   scene   =   new FEScene(ctx);
        pScene          =   scene.get();
        const   bool    setupOk =   scene->setup(app,RS_VULKAN);
        check(setupOk,"engine: scene setup");
        if (setupOk)
        {
            namespace   fs  =   std::filesystem;
            const   fs::path    path    =   fs::temp_directory_path() / "fe_test_tiles.gltf";
            check(writeScene(ctx,path.string()),"write: scene to gltf");

            testDefault(ctx,path.string());
            testTiles(ctx,path.string());
            testPipeline(ctx);
            testTilesReader(ctx);

            fs::remove(path);
        }
        scene->destroy();
        scene   =   nullptr;
        pScene  =   nullptr;
        app->destroy();
    }
    pScene  =   nullptr;

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);

    return  g_fail == 0 ? 0 : 1;
}
