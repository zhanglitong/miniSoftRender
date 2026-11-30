/// test.collision.bvh
/// 验证从 CELLBVHTreeHelper 移植过来的 BVH 碰撞/最近距离功能:
///   三角形最近距离与相交、节点最近距离、节点碰撞(单/多线程)、BVH 挂接与释放
/// 返回 0 全部通过, 非 0 存在失败项

#include <cstdio>
#include <cmath>
#include <atomic>

#include "../../inc/FEContext.hpp"
#include "../../inc/node/FENode.hpp"
#include "../../inc/geometry/FEGeometryBox.hpp"
#include "../../inc/collision/FEBVHTreeHelper.hpp"

using namespace FE;

namespace
{
    int g_pass = 0;
    int g_fail = 0;

    void check(bool ok, const char* label)
    {
        if (ok)
        {
            ++g_pass;
            printf("[PASS] %s\n", label);
        }
        else
        {
            ++g_fail;
            printf("[FAIL] %s\n", label);
        }
        fflush(stdout);
    }

    bool near(double actual, double expected, double tol)
    {
        return std::fabs(actual - expected) <= tol;
    }

    /// <summary>生成长方体网格</summary>
    Mesh makeBoxMesh(FEContext& ctx, real sx, real sy, real sz)
    {
        FEGeometryBox geo(ctx);
        geo.param()._size = float3(float(sx), float(sy), float(sz));
        geo.param()._segs = uint3(1, 1, 1);
        Mesh mesh         = geo.triangular({FEAttribute(IS_VERTEX_POS, FMT_R32G32B32_FLOAT)});
        if (mesh)
            mesh->updateAabb();
        return mesh;
    }

    /// <summary>创建带网格与平移的节点,并刷新变换/包围盒</summary>
    Node makeNode(FEContext& ctx, Mesh mesh, const real3& pos)
    {
        Node node = new FENode(ctx);
        node->setMesh(mesh.get());
        node->setLocalTranslation(pos);
        node->makeDirty();
        node->update();
        return node;
    }
}

int main(int, char**)
{
    FEContext& ctx = FEContext::instance();
    printf("==== bvh collision / distance tests ====\n");

    /// ------------------------------------------------------------------
    /// 1. 三角形基础算法
    /// ------------------------------------------------------------------
    {
        /// 平行且投影重叠: 距离应为 2
        Triangle3r t0(real3(0, 0, 0), real3(2, 0, 0), real3(0, 2, 0));
        Triangle3r t1(real3(0, 0, 2), real3(2, 0, 2), real3(0, 2, 2));
        real3      p0;
        real3      p1;
        const real d = std::sqrt(distance2(t0, t1, p0, p1));
        check(near(d, 2.0, 1e-6), "三角形平行间距 = 2");

        /// 同一平面内错开: 最近点应落在相邻边上, 距离 2
        Triangle3r t2(real3(4, 0, 0), real3(6, 0, 0), real3(4, 2, 0));
        const real d2 = std::sqrt(distance2(t0, t2, p0, p1));
        check(near(d2, 2.0, 1e-6), "三角形共面错开间距 = 2");

        /// 垂直相交: 应判定相交
        Triangle3r t3(real3(1, -1, -1), real3(1, 3, 2), real3(1, 3, -1));
        check(intersect(t0, t3), "垂直三角形相交");

        /// 线段-线段: 相交/平行错开/退化为点
        Segment3r s0(real3(0, 0, 0), real3(2, 0, 0));
        Segment3r s1(real3(1, -1, 0), real3(1, 1, 0));
        check(near(s0.distance(s1), 0.0, 1e-9), "相交线段距离 = 0");

        Segment3r s2(real3(0, 1, 0), real3(2, 1, 0));
        check(near(s0.distance(s2), 1.0, 1e-9), "平行线段距离 = 1");

        Segment3r s3(real3(1, 2, 0), real3(1, 2, 0));
        check(near(s0.distance(s3), 2.0, 1e-9), "零长度线段退化为点距离 = 2");
    }

    /// ------------------------------------------------------------------
    /// 2. 节点最近距离
    /// ------------------------------------------------------------------
    Mesh box2    = makeBoxMesh(ctx, 2, 2, 2);
    Node nodeA   = makeNode(ctx, box2, real3(0, 0, 0));
    Node nodeB   = makeNode(ctx, box2, real3(5, 0, 0));
    Node nodeFar = makeNode(ctx, box2, real3(20, 0, 0));
    FEBVHTreeHelper::create(nodeA);
    FEBVHTreeHelper::create(nodeB);
    FEBVHTreeHelper::create(nodeFar);

    {
        real3                         pa;
        real3                         pb;
        FEBVHTreeDistance::NotifyData captured;
        captured._pointA = real3(999);
        captured._pointB = real3(999);
        auto notify      = [&](const FEBVHTreeDistance::NotifyData& data)
        {
            captured = data;
            return false;
        };

        /// 最小距离 3
        const bool bOK = FEBVHTreeHelper::checkDistanceST(nodeA.get(), nodeB.get(), real(4), true, notify);
        check(bOK, "节点距离 3 < 阈值 4");
        check(near(length(captured._pointA - captured._pointB), 3.0, 1e-5), "最近点距离 = 3");

        /// 阈值小于实际距离应返回 false
        check(!FEBVHTreeHelper::checkDistanceST(nodeA.get(), nodeB.get(), real(2.9), true, nullptr),
              "阈值 2.9 < 距离 3 不命中");
        /// 快速模式(不精确求最近距离)
        check(FEBVHTreeHelper::checkDistanceST(nodeA.get(), nodeB.get(), real(3.5), false, nullptr),
              "快速模式阈值 3.5 命中");
        check(!FEBVHTreeHelper::checkDistanceST(nodeA.get(), nodeFar.get(), real(5), false, nullptr),
              "远距离节点不命中");
    }

    /// ------------------------------------------------------------------
    /// 3. 节点碰撞
    /// ------------------------------------------------------------------
    {
        /// 斜向交叠: 面与面呈垂直交叉, 避免只发生边接触
        Mesh box2b   = makeBoxMesh(ctx, 2, 2, 2);
        Node nodeHit = makeNode(ctx, box2b, real3(1.5, 1.5, 0));
        FEBVHTreeHelper::create(nodeHit);

        std::atomic<uint> notifyCount(0);
        auto              notify = [&](const FEBVHTreeDistance::NotifyData& data) -> bool
        {
            ++notifyCount;
            /// 相交点应位于两个节点包围盒范围内
            const bool inA = nodeA->globalAabb().contains(real3(data._pointA)) || nodeHit->globalAabb().contains(real3(data._pointA));
            return !inA;
        };

        const uint stCount = FEBVHTreeHelper::checkCollisionST(nodeA.get(), nodeHit.get(), notify);
        check(stCount > 0, "交叠长方体单线程检测到相交");
        check(notifyCount.load() == stCount, "相交通知数量与返回数量一致");

        notifyCount        = 0;
        const uint mtCount = FEBVHTreeHelper::checkCollisionMT(nodeA.get(), nodeHit.get(), notify);
        check(mtCount == stCount, "多线程与单线程结果一致");

        /// 分离的节点不应报碰撞
        check(FEBVHTreeHelper::checkCollisionST(nodeA.get(), nodeB.get(), nullptr) == 0,
              "分离长方体无碰撞");

        /// 嵌套(包围盒相交但表面不相交)不应报碰撞
        Mesh bigBox  = makeBoxMesh(ctx, 6, 6, 6);
        Node nodeBig = makeNode(ctx, bigBox, real3(0, 0, 0));
        FEBVHTreeHelper::create(nodeBig);
        check(FEBVHTreeHelper::checkCollisionST(nodeBig.get(), nodeA.get(), nullptr) == 0,
              "完全包含的长方体表面无碰撞");
    }

    /// ------------------------------------------------------------------
    /// 4. 多线程最近距离与排除
    /// ------------------------------------------------------------------
    {
        const uint cnt = FEBVHTreeHelper::checkDistanceMT(nodeA.get(), nodeB.get(), nullptr, 0,
                                                          real(3.5), true, nullptr);
        check(cnt == 1, "多线程距离检测命中 1 对");

        NodeExclude exclude;
        exclude.a        = nodeA.get();
        exclude.b        = nodeB.get();
        const uint cntEx = FEBVHTreeHelper::checkDistanceMT(nodeA.get(), nodeB.get(), &exclude, 1,
                                                            real(3.5), true, nullptr);
        check(cntEx == 0, "排除节点对后不再命中");
    }

    /// ------------------------------------------------------------------
    /// 5. BVH 缓存/重建/释放
    /// ------------------------------------------------------------------
    {
        Mesh mesh = makeBoxMesh(ctx, 1, 1, 1);
        Node node = makeNode(ctx, mesh, real3(0, 0, 0));
        FEBVHTreeHelper::create(node);
        auto bvh = FEBVHTreeHelper::find(mesh);
        check(bvh != nullptr && bvh->_nodes.size() >= 1 && bvh->scene() != nullptr,
              "BVH 缓存可访问节点");
        check(bvh != nullptr && bvh->scene()->count() == 12, "长方体三角形数量 = 12");
        check(FEBVHTreeHelper::create(mesh) == bvh, "重复 create 命中同一缓存树");

        /// 再次 build 会重新解码当前几何,结果仍为 12
        if (bvh != nullptr)
            bvh->build();
        check(bvh != nullptr && bvh->scene()->count() == 12 && !bvh->empty(), "重复 build 后三角形数量仍为 12");

        /// rebuild 后缓存指向新树
        auto rebuilt = FEBVHTreeHelper::rebuild(mesh);
        check(rebuilt != nullptr && rebuilt != bvh && rebuilt->scene()->count() == 12,
              "rebuild 生成新树且三角形数量仍为 12");
        check(FEBVHTreeHelper::find(mesh) == rebuilt, "find 指向 rebuild 后的新树");

        /// 修改网格几何后 rebuild 应反映最新数据
        auto prims = mesh->primitives();
        prims.clear();
        mesh->setPrimitives(prims);
        auto emptyRebuilt = FEBVHTreeHelper::rebuild(mesh);
        check(emptyRebuilt != nullptr && emptyRebuilt->empty(), "几何变更后 rebuild 反映最新数据");

        /// 空树同样写入缓存,避免重复构建
        Mesh emptyMesh = new FEMesh(ctx);
        Node emptyNode = makeNode(ctx, emptyMesh, real3(0, 0, 0));
        FEBVHTreeHelper::create(emptyNode);
        auto emptyTree = FEBVHTreeHelper::find(emptyMesh);
        check(emptyTree != nullptr && emptyTree->empty(), "空网格缓存空树");
        check(FEBVHTreeHelper::create(emptyMesh) == emptyTree, "空网格重复 create 命中缓存");
        check(!FEBVHTreeHelper::checkDistanceST(emptyNode.get(), nodeA.get(), real(1000), false, nullptr),
              "空网格不参与距离检测");

        FEBVHTreeHelper::destroy(node);
        check(FEBVHTreeHelper::find(mesh) == nullptr, "BVH 释放后缓存为空");
    }

    /// ------------------------------------------------------------------
    /// 6. 自配对过滤
    /// ------------------------------------------------------------------
    {
        check(!FEBVHTreeHelper::checkDistanceST(nodeA.get(), nodeA.get(), real(100), true, nullptr),
              "单节点自配对距离检测不命中");
        check(FEBVHTreeHelper::checkDistanceMT(nodeA.get(), nodeA.get(), nullptr, 0, real(100), true, nullptr) == 0,
              "同组距离检测不产生自配对");
        check(FEBVHTreeHelper::checkCollisionST(nodeA.get(), nodeA.get(), nullptr) == 0,
              "单节点自配对碰撞检测为 0");
        check(FEBVHTreeHelper::checkCollisionMT(nodeA.get(), nodeA.get(), nullptr) == 0,
              "同组碰撞检测不产生自配对");
        check(FEBVHTreeHelper::checkDistanceMT(nodeA.get(), nodeB.get(), nullptr, 0, real(3.5), true, nullptr) == 1,
              "跨组距离检测仍命中 1 对");
    }

    printf("==== summary: %d passed, %d failed ====\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
