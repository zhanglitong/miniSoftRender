/// test.texture.sys
/// 纹理管理系统单测:
///   1. 归类边界: 键含 格式/宽/高/mip/层数, 任一不同即拆组; cube 固定 6 层; 非法键拒绝登记
///   2. 组内排序: 纹理按 uuid 升序存放, 下标即层顺序
///   3. 添加/移除: 重复添加幂等, 移除后容器仍有序, 空组立即回收
///   4. 合并转换: 层顺序(uuid 升序)、cube 拒绝、mip 拷贝、缓存命中与失效、产物像素
/// 用法: test.texture.sys.exe [--vulkan|--webgpu]

#include    <algorithm>
#include    <iostream>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEPath.hpp"
#include    "../../../inc/graphic/FEOffscreenRenderer.h"
#include    "../../../inc/graphic/FETextureSys.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

static  int     g_passed    =   0;
static  int     g_failed    =   0;

static  void    check(bool condition,const char* message)
{
    if (condition)
    {
        ++g_passed;
    }
    else
    {
        ++g_failed;
        std::cerr << "[FAILED] " << message << std::endl;
    }
}

/// <summary>
/// 按 uuid 升序整理一份纹理列表, 作为组内顺序的预期值
/// </summary>
static  TexPtrs    sortedByUuid(TexPtrs textures)
{
    std::sort(textures.begin(),textures.end(),TextureLessFunc);
    return  textures;
}

/// <summary>
/// 判断组内顺序是否与预期列表逐项一致
/// </summary>
static  bool        sameOrder(const TextureGroupPtr& group,const TexPtrs& expected)
{
    if (group == nullptr || group->liveCount() != expected.size())
        return  false;
    for (size_t i = 0; i < expected.size(); ++i)
    {
        if (group->textureAt(uint32(i)) != expected[i])
            return  false;
    }
    return  true;
}

/// <summary>
/// 创建一张 RGBA8 纹理; solid 为真时上传纯色 level0
/// </summary>
static  TexPtr  makeTexture(FEContext&    ctx
                           ,uint          width
                           ,uint          height
                           ,uint8         r
                           ,uint8         g
                           ,uint8         b
                           ,bool          solid   =   true
                           ,uint8         mips    =   1
                           ,bool          cube    =   false
                           ,uint          layers  =   1)
{
    TexPtr  texture =   ctx.device().createTexture();
    if (texture == nullptr)
        return  nullptr;
    FETexture::CreateInfo   info;
    info._width     =   width;
    info._height    =   height;
    info._format    =   FMT_R8G8B8A8_UNORM;
    info._mips      =   mips;
    info._cube      =   cube;
    info._layers    =   layers;
    info._array     =   layers > 1;
    if (!texture->create(info))
        return  texture;
    if (!solid)
        return  texture;

    /// 按层主序、层内 mip 顺序拼接紧凑像素, 与 VKTexture::update 的约定一致
    const   uint    bytesPerPixel   =   4;
    const   uint    faceCount       =   cube ? 6 : layers;
    uint64          total           =   0;
    std::vector<uint8>  pixels;
    for (uint face = 0; face < faceCount; ++face)
    {
        uint    mipW    =   width;
        uint    mipH    =   height;
        for (uint mip = 0; mip < mips; ++mip)
        {
            const size_t    plane   =   size_t(mipW) * mipH * bytesPerPixel;
            pixels.resize(size_t(total) + plane);
            for (size_t i = 0; i < plane; i += bytesPerPixel)
            {
                pixels[size_t(total) + i + 0]   =   r;
                pixels[size_t(total) + i + 1]   =   g;
                pixels[size_t(total) + i + 2]   =   b;
                pixels[size_t(total) + i + 3]   =   0xFF;
            }
            total  +=   plane;
            mipW    =   mipW > 1 ? mipW >> 1 : 1;
            mipH    =   mipH > 1 ? mipH >> 1 : 1;
        }
    }
    texture->update(pixels.data(),total);
    return  texture;
}

/// <summary>
/// 纯色纹理的期望像素(与 makeTexture 的 rgb 参数一一对应)
/// </summary>
static  void    colorOf(const TexPtr& texture,const TexPtr& t0,const TexPtr& t1,const TexPtr& t2
                       ,uint8& r,uint8& g,uint8& b)
{
    if (texture == t0)      { r = 10; g = 20; b = 30; }
    else if (texture == t1) { r = 40; g = 50; b = 60; }
    else                    { r = 70; g = 80; b = 90; }
}

int     main(int argc,char** argv)
{
    FEUuid  rendererId  =   RS_VULKAN;
    for (int i = 1; i < argc; ++i)
    {
        const char* arg =   argv[i];
        if (_stricmp(arg,"--webgpu") == 0 || _stricmp(arg,"-webgpu") == 0)
            rendererId  =   RS_WEBGPU;
        else if (_stricmp(arg,"--vulkan") == 0 || _stricmp(arg,"-vulkan") == 0)
            rendererId  =   RS_VULKAN;
    }

    FEContext&  ctx     =   FEContext::instance();
    const String    path    =   FE::exeDir().string();

    OffscreenRenderer   renderer    =   new FEOffscreenRenderer(ctx);
    FEOffscreenRenderer::CreateInfo renderInfo  =   {};
    renderInfo._width       =   32;
    renderInfo._height      =   32;
    renderInfo._rendererId  =   rendererId;
    renderInfo._workPath    =   path;
    renderInfo._resourcePath=   path + "/../";
    if (!renderer->create(renderInfo))
    {
        std::cerr << "FEOffscreenRenderer::create failed" << std::endl;
        renderer    =   nullptr;
        return  1;
    }
    Scene   scene   =   renderer->scene();
    check(scene != nullptr,"renderer->scene() == nullptr");
    if (scene == nullptr)
        return  1;

    FETextureSys&   texSys  =   scene->textureSys();

    /// ---- 用例 1: 键字段与归类边界 ----
    TexPtr  a0  =   makeTexture(ctx,8,8,255,0,0,true,1,false);      ///< 8x8 mips1 普通
    TexPtr  a1  =   makeTexture(ctx,8,8,0,255,0,false,1,false);     ///< 同上参数(仅 uuid 不同)
    TexPtr  a2  =   makeTexture(ctx,8,8,0,0,255,false,1,false);     ///< 同上参数(仅 uuid 不同)
    TexPtr  bm  =   makeTexture(ctx,8,8,0,255,255,false,2,false);   ///< 8x8 mips2
    TexPtr  bc  =   makeTexture(ctx,8,8,255,0,255,false,1,true);    ///< 8x8 cubemap(6 层)
    TexPtr  dd  =   makeTexture(ctx,8,9,255,255,0,false,1,false);   ///< 8x9
    check(a0 != nullptr && a1 != nullptr && a2 != nullptr && bm != nullptr
        && bc != nullptr && dd != nullptr,"texture create failed");
    if (a0 == nullptr || a1 == nullptr || a2 == nullptr || bm == nullptr
        || bc == nullptr || dd == nullptr)
        return  1;

    check(texSys.addTextures({a0,a1,a2}) == 3,"addTextures(a0,a1,a2) != 3");
    check(texSys.groupCount() == 1,"同参数纹理未落入同一分组");
    check(texSys.textureCount() == 3,"textureCount != 3");

    auto    groupA  =   texSys.group(FMT_R8G8B8A8_UNORM,8,8,1,1,false);
    check(groupA != nullptr,"group(8x8,mips1,layers1) == nullptr");
    check(groupA != nullptr && groupA->liveCount() == 3,"groupA liveCount != 3");

    /// 键字段自洽
    {
        const   FETextureKey    key =   FETextureKey::from(*a0);
        check(key.valid(),"从纹理构造的键无效");
        check(key.width()  == 8,"键宽 != 8");
        check(key.height() == 8,"键高 != 8");
        check(key.mips()   == 1,"键 mip != 1");
        check(key.layers() == 1,"键层数 != 1");
        check(key.format() == FMT_R8G8B8A8_UNORM,"键格式不正确");

        const   FETextureKey    cubeKey =   FETextureKey::from(*bc);
        check(cubeKey.layers() == 6,"cubemap 键层数 != 6");
        check(cubeKey != key,"cubemap 与普通纹理的键不应相同");
        check(FETextureKey::from(*bm) != key,"mips 不同却生成了相同键");

        /// 3D 标记独立占 1 位, 仅该位不同也必须视为不同键
        check(!key.volume(),"2D 纹理的 3D 标记应为 false");
        const   FETextureKey    volumeKey   =   FETextureKey::from(FMT_R8G8B8A8_UNORM,8,8,1,1,false,true);
        check(volumeKey.valid(),"3D 纹理的键应有效");
        check(volumeKey.volume(),"3D 标记未写入键");
        check(volumeKey != key,"3D 标记未参与键比较");
    }

    /// 组内按 uuid 升序存放: 下标顺序与插入顺序无关
    {
        const   TexPtrs expected    =   sortedByUuid({a0,a1,a2});
        check(sameOrder(groupA,expected),"组内纹理未按 uuid 升序存放");
        for (size_t i = 0; i < expected.size(); ++i)
            check(groupA != nullptr && groupA->indexOf(expected[i].get()) == uint32(i)
                ,"indexOf 与 uuid 顺序不一致");
    }

    /// mip 与层数参与归类: 每加一种参数就多一个分组
    check(texSys.addTexture(bm) == 1,"addTexture(bm) != 1");
    check(texSys.groupCount() == 2,"mips 不同未拆分为新分组");
    check(texSys.addTexture(bc) == 1,"addTexture(bc) != 1");
    check(texSys.groupCount() == 3,"cubemap(6 层)未拆分为新分组");
    check(texSys.addTexture(dd) == 1,"addTexture(dd) != 1");
    check(texSys.groupCount() == 4,"尺寸不同未拆分为新分组");

    /// ---- 用例 2: 非法键拒绝登记 ----
    {
        /// 键判定边界(纯键逻辑, 不触碰 GPU)
        check(!FETextureKey::from(FMT_NONE,8,8,1).valid(),"FMT_NONE 键不应有效");
        check(!FETextureKey::from(FMT_R8G8B8A8_UNORM,0,8,1).valid(),"宽 0 键不应有效");
        check(!FETextureKey::from(FMT_R8G8B8A8_UNORM,8,0,1).valid(),"高 0 键不应有效");
        check(!FETextureKey::from(FMT_R8G8B8A8_UNORM,65536,8,1).valid(),"宽 65536 键不应有效");
        check(!FETextureKey::from(FMT_R8G8B8A8_UNORM,8,8,256).valid(),"mip 256 键不应有效");
        check(!FETextureKey::from(FMT_R8G8B8A8_UNORM,8,8,1,65536).valid(),"层数 65536 键不应有效");
        check(!FETextureKey::from(FMT_R8G8B8A8_UNORM,8,8,1,4096).valid(),"层数 4096 超出 12 位, 键不应有效");
        check(!FETextureKey::from(FEFormat(2048),8,8,1).valid(),"格式 2048 超出 11 位, 键不应有效");
        check(FETextureKey::from(FMT_R8G8B8A8_UNORM,8,8,0,0).mips() == 1,"mip 0 未归一为 1");
        check(FETextureKey::from(FMT_R8G8B8A8_UNORM,8,8,1,0).layers() == 1,"层数 0 未归一为 1");

        const   int32   rejectedBefore  =   texSys.rejectedCount();
        const   uint32  groupBefore     =   texSys.groupCount();

        TexPtr  noSize  =   ctx.device().createTexture();          ///< 未创建: 宽高为 0
        check(texSys.addTexture(noSize) == 0,"宽高为 0 未被拒绝");
        check(texSys.rejectedCount() == rejectedBefore + 1,"rejectedCount 未递增");
        check(texSys.groupCount() == groupBefore,"非法键改变了分组数");
    }

    /// ---- 用例 3: 重复添加幂等 ----
    {
        const   int32   countBefore =   texSys.textureCount();
        check(texSys.addTexture(a0) == 0,"重复添加未返回 0");
        check(texSys.textureCount() == countBefore,"重复添加改变了 textureCount");
        check(groupA != nullptr && groupA->liveCount() == 3,"重复添加改变了容器元素数");
    }

    /// ---- 用例 4: 移除中间纹理, 容器保持 uuid 有序 ----
    check(texSys.removeTexture(a1) == 1,"removeTexture(a1) != 1");
    check(groupA != nullptr && groupA->liveCount() == 2,"移除后元素数 != 2");
    check(sameOrder(groupA,sortedByUuid({a0,a2})),"移除后组内顺序与 uuid 序不一致");
    check(texSys.query(a2.get()) == a2,"移除后其余纹理查询失败");
    check(texSys.query(a1.get()) == nullptr,"已移除纹理仍可查询");

    /// ---- 用例 5: 移除组内最后一个纹理, 分组立即回收 ----
    check(texSys.removeTexture(a0) == 1,"removeTexture(a0) != 1");
    check(texSys.removeTexture(a2) == 1,"removeTexture(a2) != 1");
    check(texSys.group(FMT_R8G8B8A8_UNORM,8,8,1,1,false) == nullptr,"空分组未回收");
    check(texSys.groupCount() == 3,"分组数未回到 3");

    /// ---- 用例 6: 合并顺序与像素 ----
    const   uint32  kMergeSize  =   16;
    TexPtr  b0  =   makeTexture(ctx,kMergeSize,kMergeSize,10,20,30);
    TexPtr  b1  =   makeTexture(ctx,kMergeSize,kMergeSize,40,50,60);
    TexPtr  b2  =   makeTexture(ctx,kMergeSize,kMergeSize,70,80,90);
    check(b0 != nullptr && b1 != nullptr && b2 != nullptr,"合并用纹理创建失败");
    check(texSys.addTextures({b0,b1,b2}) == 3,"addTextures != 3");

    const   FETextureKey    mergeKey    =   FETextureKey::from(FMT_R8G8B8A8_UNORM,kMergeSize,kMergeSize,1,1,false);
    TexPtrs                 mergeSorted =   sortedByUuid({b0,b1,b2});

    FETextureMergeOptions   opts;
    FETextureArray          merged;
    check(texSys.mergeGroup(mergeKey,opts,merged),"mergeGroup(Slot) failed");
    check(merged._texture != nullptr,"合并产物为空");
    check(merged._layers.size() == 3,"合并层数 != 3");
    check(merged._layers == mergeSorted,"Slot 顺序的层映射未按 uuid 升序");
    check(merged._texture != nullptr && merged._texture->layers() == 3
        && merged._texture->isArray(),"合并产物不是 3 层数组纹理");
    check(merged._texture != nullptr && merged._texture->width() == kMergeSize
        && merged._texture->height() == kMergeSize,"合并产物尺寸与分组键不一致");

    /// 回读合并产物第 0 层: 内容应等于该层记录的源纹理纯色
    if (merged._texture != nullptr && merged._texture->image() != nullptr && !merged._layers.empty())
    {
        uint8   er  =   0;
        uint8   eg  =   0;
        uint8   eb  =   0;
        colorOf(merged._layers[0],b0,b1,b2,er,eg,eb);

        const   uint64  layerBytes  =   uint64(kMergeSize) * kMergeSize * 4;
        std::vector<uint8>  pixels(size_t(layerBytes),0);
        const   bool    readOk  =   ctx.device().readbackImage(merged._texture->image(),pixels.data(),layerBytes);
        check(readOk,"合并产物回读失败");
        if (readOk)
        {
            bool    same    =   true;
            for (size_t i = 0; i + 3 < pixels.size(); i += 4)
            {
                if (pixels[i + 0] != er || pixels[i + 1] != eg || pixels[i + 2] != eb)
                {
                    same    =   false;
                    break;
                }
            }
            check(same,"合并产物第 0 层像素与源纹理不一致");
        }
    }

    /// ---- 用例 7: 缓存命中与失效 ----
    {
        FETextureArray  again;
        check(texSys.mergeGroup(mergeKey,opts,again),"mergeGroup(缓存命中) failed");
        check(again._texture == merged._texture,"重复合并未命中缓存");

        check(texSys.removeTexture(b1) == 1,"removeTexture(b1) != 1");
        FETextureArray  refreshed;
        check(texSys.mergeGroup(mergeKey,opts,refreshed),"移除后重新合并失败");
        check(refreshed._texture != merged._texture,"分组变更后仍复用了旧缓存");
        check(refreshed._layers == sortedByUuid({b0,b2}),"重新合并的层顺序未按 uuid 升序");
    }

    /// ---- 用例 8: cubemap 拒绝 与 mip 级数拷贝 ----
    {
        /// cubemap 固定 6 层, 自成一组且不可合并成 2D 数组
        const   FETextureKey    cubeKey =   FETextureKey::from(FMT_R8G8B8A8_UNORM,8,8,1,1,true);
        FETextureMergeOptions   strictOpts;
        FETextureArray          strictOut;
        check(!texSys.mergeGroup(cubeKey,strictOpts,strictOut),"cubemap 分组的严格合并未失败");

        FETextureMergeOptions   looseOpts;
        looseOpts._strict   =   false;
        FETextureArray          looseOut;
        check(!texSys.mergeGroup(cubeKey,looseOpts,looseOut),"cubemap 分组没有可合并图层却合并成功");

        /// 多 mip 分组: 请求 2 级时按 2 级拷贝, 请求 0 时取组内最小级数
        const   uint32  kMipSize    =   64;
        TexPtr  d0  =   makeTexture(ctx,kMipSize,kMipSize,4,5,6,true,2);
        TexPtr  d1  =   makeTexture(ctx,kMipSize,kMipSize,7,8,9,true,2);
        check(texSys.addTextures({d0,d1}) == 2,"mips 用例 addTextures != 2");

        const   FETextureKey    mipKey  =   FETextureKey::from(FMT_R8G8B8A8_UNORM,kMipSize,kMipSize,2,1,false);
        FETextureMergeOptions   mipOpts;
        mipOpts._mips       =   2;
        mipOpts._cache      =   false;
        FETextureArray          mipOut;
        check(texSys.mergeGroup(mipKey,mipOpts,mipOut),"多 mip 合并失败");
        check(mipOut._mips == 2,"合并产物 mip 级数 != 2");
        check(mipOut._texture != nullptr && mipOut._texture->mips() == 2,"合并产物纹理 mips != 2");

        FETextureMergeOptions   minOpts =   mipOpts;
        minOpts._mips       =   0;
        FETextureArray          minOut;
        check(texSys.mergeGroup(mipKey,minOpts,minOut),"按最小 mip 合并失败");
        check(minOut._mips == 2,"最小 mip 级数 != 2");

        FETextureMergeOptions   oneMip  =   mipOpts;
        oneMip._mips        =   1;
        FETextureArray          oneOut;
        check(texSys.mergeGroup(mipKey,oneMip,oneOut),"仅 level0 合并失败");
        check(oneOut._mips == 1,"仅 level0 合并的 mip 级数 != 1");
    }

    /// ---- 用例 9: 全量清理 ----
    {
        texSys.clearTextures();
        check(texSys.textureCount() == 0,"clearTextures 后 textureCount != 0");
        check(texSys.groupCount() == 0,"clearTextures 后 groupCount != 0");
        check(texSys.bytes() == 0,"clearTextures 后 bytes != 0");
    }

    /// 释放测试持有的全部纹理引用: 设备销毁前必须归还 GPU 资源
    merged  =   FETextureArray{};
    mergeSorted.clear();
    a0      =   nullptr;
    a1      =   nullptr;
    a2      =   nullptr;
    bm      =   nullptr;
    bc      =   nullptr;
    dd      =   nullptr;
    b0      =   nullptr;
    b1      =   nullptr;
    b2      =   nullptr;

    renderer    =   nullptr;
    scene       =   nullptr;

    std::cout << "=== " << g_passed << " passed, " << g_failed << " failed ===" << std::endl;
    return  g_failed == 0 ? 0 : 1;
}
