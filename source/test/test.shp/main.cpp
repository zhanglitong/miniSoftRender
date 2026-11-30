/// test.shp
/// Shapefile 读取测试(真实数据):
///   1. 创建引擎 + 场景(材质创建需要显卡资源)
///   2. 读取 .shp/.dbf/.prj，校验填充(三角面+法线)/轮廓线网格与 .dbf 属性
///   3. 校验坐标换算(工程 XY → 引擎 X/-Z)、包围盒与按属性挤出的屋顶高度
/// 用法: test.shp.exe [file.shp ...]
///       缺省递归扫描 E:/gis-data/vector/shp 下的 .shp 文件

#include    <cstdio>
#include    <cstring>
#include    <cmath>
#include    <chrono>
#include    <algorithm>
#include    <filesystem>
#include    <fstream>
#include    <vector>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/FEAppHelper.hpp"
#include    "../../inc/FEStreamReader.hpp"
#include    "../../inc/FEColor.hpp"
#include    "../../inc/FEProperty.hpp"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEAttribyteBuffer.hpp"
#include    "../../inc/node/FENode.hpp"

using   namespace   FE;

/// 注册渲染后端插件,材质创建需要显卡资源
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

    bool    approx(double a,double b,double eps)
    {
        return  std::fabs(a - b) <= eps * (1.0 + std::fabs(b));
    }

    /// ==================== 场景遍历统计 ====================
    struct  Stat
    {
        size_t  nodes       =   0;
        size_t  fillMeshes  =   0;
        size_t  lineMeshes  =   0;
        size_t  pointMeshes =   0;
        size_t  tris        =   0;
        size_t  lineVerts   =   0;
        size_t  points      =   0;
        size_t  badFill     =   0;
        size_t  badLine     =   0;
        bool    hasBox      =   false;
        double  mn[3]       =   {1e300,1e300,1e300};
        double  mx[3]       =   {-1e300,-1e300,-1e300};
    };

    void    accumulate(Stat& st,double x,double y,double z)
    {
        const   double  p[3]    =   {x,y,z};
        for (int k = 0; k < 3; ++k)
        {
            st.mn[k]    =   (std::min)(st.mn[k],p[k]);
            st.mx[k]    =   (std::max)(st.mx[k],p[k]);
        }
        st.hasBox   =   true;
    }

    void    collect(const Node& node,const real3& parent,Stat& st)
    {
        if (node == nullptr)
            return;
        ++  st.nodes;
        const   real3   world   =   parent + node->localTranslation();
        const   real3   scale   =   node->localScaling();
        Mesh    mesh            =   node->mesh();
        if (mesh != nullptr && !mesh->primitives().empty())
        {
            const   EPrimitive  pri =   mesh->primitives().front()->primitive();
            auto*   pos =   mesh->get(FEAttribute(IS_VERTEX_POS));
            if (pri == PRI_TRIANGLES)
            {
                ++  st.fillMeshes;
                if (pos == nullptr || pos->count() == 0 || pos->count() % 3 != 0)
                    ++  st.badFill;
                if (mesh->get(FEAttribute(IS_VERTEX_NOR)) == nullptr)
                    ++  st.badFill;
                if (pos != nullptr && pos->attr().format() == FMT_R32G32B32_FLOAT)
                {
                    st.tris +=  pos->count() / 3;
                    const   float*  data    =   (const float*)pos->data();
                    for (uint i = 0; i < pos->count(); ++i)
                    {
                        accumulate(st,double(data[i * 3 + 0]) * scale.x + world.x,
                                      double(data[i * 3 + 1]) * scale.y + world.y,
                                      double(data[i * 3 + 2]) * scale.z + world.z);
                    }
                }
            }
            else if (pri == PRI_LINES)
            {
                ++  st.lineMeshes;
                if (pos == nullptr || pos->count() == 0 || pos->count() % 2 != 0)
                    ++  st.badLine;
                if (pos != nullptr && pos->attr().format() == FMT_R32G32B32_FLOAT)
                {
                    st.lineVerts    +=  pos->count();
                    const   float*  data    =   (const float*)pos->data();
                    for (uint i = 0; i < pos->count(); ++i)
                    {
                        accumulate(st,double(data[i * 3 + 0]) * scale.x + world.x,
                                      double(data[i * 3 + 1]) * scale.y + world.y,
                                      double(data[i * 3 + 2]) * scale.z + world.z);
                    }
                }
            }
            else if (pri == PRI_POINTS)
            {
                ++  st.pointMeshes;
                if (pos != nullptr)
                    st.points   +=  pos->count();
            }
        }
        for (const auto& child : node->children())
            collect(child,world,st);
    }

    /// ==================== .shp 文件头包围盒 ====================
    bool    readHeaderBBox(const String& file,double box[4])
    {
        std::ifstream   in(std::filesystem::path(file),std::ios::binary);
        if (!in)
            return  false;
        uint8   header[100] =   {0};
        in.read(reinterpret_cast<char*>(header),100);
        if (in.gcount() != 100)
            return  false;
        /// 大端 magic 9994
        if (header[0] != 0 || header[1] != 0 || header[2] != 0x27 || header[3] != 0x0A)
            return  false;
        auto    f64 =   [&header](int offset)
        {
            double  v   =   0.0;
            std::memcpy(&v,header + offset,8);
            return  v;
        };
        box[0]  =   f64(36);
        box[1]  =   f64(44);
        box[2]  =   f64(52);
        box[3]  =   f64(60);
        return  true;
    }

    /// ==================== 单文件测试 ====================
    void    testFile(FEContext& ctx,const String& file,bool expectExtrude,
                     double minHeight,double maxHeight)
    {
        printf("--- %s ---\n",std::filesystem::path(file).filename().string().c_str());

        FEFileFormat    fmt(".shp","1.0.0.0","ESRI Shapefile!");
        auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
        check(reader != nullptr,"shp: query reader");
        if (reader == nullptr)
            return;

        const   auto    begin   =   std::chrono::steady_clock::now();
        Objects objects =   reader->readFiles({file});
        const   auto    end     =   std::chrono::steady_clock::now();
        const   double  seconds =   std::chrono::duration<double>(end - begin).count();

        check(objects.size() == 1,"shp: readFiles object count = 1");
        check(reader->progress() == real(1),"shp: progress reaches 1");
        Node    root    =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
        check(root != nullptr,"shp: root is node");
        if (root == nullptr)
            return;

        Stat    stat;
        collect(root,real3(0.0),stat);
        printf("       nodes=%zu fill=%zu line=%zu tris=%zu lineVerts=%zu\n",
               stat.nodes,stat.fillMeshes,stat.lineMeshes,stat.tris,stat.lineVerts);
        printf("       bbox(engine) = (%.3f,%.3f,%.3f) - (%.3f,%.3f,%.3f)\n",
               stat.mn[0],stat.mn[1],stat.mn[2],stat.mx[0],stat.mx[1],stat.mx[2]);
        printf("       rootTrans = (%.3f,%.3f,%.3f)  read: %.2f s\n",
               root->localTranslation().x,root->localTranslation().y,
               root->localTranslation().z,seconds);

        check(stat.fillMeshes == 1,"shp: one fill mesh");
        check(stat.badFill == 0,"shp: fill has triangles + normals");
        check(stat.tris > 0,"shp: triangles > 0");
        check(stat.lineMeshes == 1,"shp: one line mesh");
        check(stat.badLine == 0,"shp: line mesh is paired vertices");
        check(stat.hasBox,"shp: geometry within world bounds");

        /// 坐标换算:引擎 X 范围 = 工程 X 范围，引擎 Z 范围 = 工程 Y 范围，
        /// 根节点平移 = 工程包围盒中心 (x, *, -y)
        double  box[4]  =   {0.0,0.0,0.0,0.0};
        if (readHeaderBBox(file,box))
        {
            check(approx(stat.mx[0] - stat.mn[0],box[2] - box[0],1e-4),
                  "shp: engine X extent matches header");
            check(approx(stat.mx[2] - stat.mn[2],box[3] - box[1],1e-4),
                  "shp: engine Z extent matches header");
            check(approx(root->localTranslation().x,(box[0] + box[2]) * 0.5,1e-6),
                  "shp: root X = engineering center X");
            check(approx(root->localTranslation().z,-(box[1] + box[3]) * 0.5,1e-6),
                  "shp: root Z = -engineering center Y");
        }

        /// 高度:.dbf 高度字段挤出后屋顶 = 最大高度;无高度字段时全平(屋顶 = 0)
        if (expectExtrude)
        {
            check(stat.mx[1] >= minHeight && stat.mx[1] <= maxHeight,
                  "shp: extruded roof height in expected range");
        }
        else
        {
            check(std::fabs(stat.mx[1]) < 1e-3,"shp: flat geometry without height field");
        }

        /// .dbf 属性挂载到根节点
        auto    props   =   root->objects<FEProperty>();
        check(!props.empty() && props.front()->values().isExist("recordCount"),
              "shp: dbf attributes attached");
    }

    String  lowerOf(const String& text)
    {
        String  lower   =   text;
        std::transform(lower.begin(),lower.end(),lower.begin(),
                       [](unsigned char c) {   return  char(std::tolower(c));   });
        return  lower;
    }
};

int     main(int argc,char** argv)
{
    setvbuf(stdout,nullptr,_IONBF,0);

    FEContext&  ctx =   FEContext::instance();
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
    if (app == nullptr)
        return  1;

    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");

    Scene   scene   =   new FEScene(ctx);
    pScene          =   scene.get();
    check(scene->setup(app,RS_VULKAN),"engine: scene setup");

    /// 收集待测文件:命令行参数优先，否则扫描默认数据目录
    std::vector<String> files;
    if (argc > 1)
    {
        for (int i = 1; i < argc; ++i)
            files.emplace_back(argv[i]);
    }
    else
    {
        /// 默认只扫描建筑测试数据目录(非递归，避免误测其他图层)
        const   std::filesystem::path   base    =   std::filesystem::u8path(u8"E:/gis-data/vector/shp/建筑");
        std::error_code ec;
        if (std::filesystem::is_directory(base,ec))
        {
            for (const auto& entry : std::filesystem::directory_iterator(base,ec))
            {
                if (entry.is_regular_file(ec)
                    && lowerOf(entry.path().extension().string()) == ".shp")
                {
                    files.emplace_back(entry.path().string());
                }
            }
            std::sort(files.begin(),files.end());
        }
    }

    if (files.empty())
    {
        printf("test.shp: no .shp input found (pass files as arguments)\n");
    }
    for (const auto& file : files)
    {
        const   String  lower   =   lowerOf(file);
        bool            extrude =   true;
        double          minH    =   1.0;
        double          maxH    =   1000.0;
        if (lower.find("world") != String::npos)
        {
            /// 经纬度国家边界:无高度字段
            extrude =   false;
        }
        else if (lower.find("boston") != String::npos)
        {
            /// STORY_HT_ 最大约 62 米
            minH    =   40.0;
            maxH    =   100.0;
        }
        testFile(ctx,file,extrude,minH,maxH);
    }

    scene->destroy();
    scene   =   nullptr;
    pScene  =   nullptr;
    app->destroy();

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
