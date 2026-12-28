
#include    "../inc/FEContext.hpp"
#include    "../inc/FECamera.hpp"
#include    "../inc/FEMath.hpp"
#include    "../inc/FEDateTime.hpp"
#include    "../inc/FESetting.hpp"
#include    "../inc/geometry/FEGeometry.hpp"
#include    "../inc/geometry/FEGeometryParam.hpp"
#include    "../inc/geometry/FEGeometryBox.hpp"
#include    "../inc/geometry/FEGeometryPlane.hpp"
#include    "../inc/geometry/FEGeometrySphere.hpp"
#include    "../inc/geometry/FEGeometryCylinder.hpp"
#include    "../inc/geometry/FEGeometryCircle.hpp"
#include    "../inc/geometry/FEGeometryRing.hpp"
#include    "../inc/geometry/FEGeometryTorus.hpp"
#include    "../inc/geometry/FEGeometryTorusKnot.hpp"
#include    "../inc/geometry/FEGeometryAabb.hpp"
#include    "../inc/geometry/FEGeometryEllipsoidEGM.hpp"
#include    "../inc/geometry/FEGeometryPRRT.hpp"
#include    "../inc/geometry/FEGeometryPRCN.hpp"
#include    "../inc/geometry/FEGeometryPRCP.hpp"
#include    "../inc/geometry/FEGeometryPRPY.hpp"
#include    "../inc/geometry/FEGeometryPRDH.hpp"
#include    "../inc/geometry/FEGeometryTube.hpp"
#include    "../inc/geometry/FEGeometryExtrude.hpp"
#include    "../inc/geometry/FEGeometryLathe.hpp"
#include    "../inc/geometry/FEGeometrySweep.hpp"
#include    "../inc/geometry/FEGeometryLoft.hpp"
#include    "../inc/geometry/FEGeometryNurbsSurface.hpp"
#include    "../inc/geometry/FEGeometrySVG.hpp"
#include    "../inc/FEStreamReader.hpp"
#include    "../inc/font/FEFontMgr.hpp"

#include    <filesystem>

#include    "../inc/mesh/FEAttribute.hpp"
#include    "../inc/mesh/FEPrimitive.hpp"
#include    "../inc/mesh/FEDrawArray.hpp"
#include    "../inc/mesh/FEDrawElementUint8.hpp"
#include    "../inc/mesh/FEDrawElementUint16.hpp"
#include    "../inc/mesh/FEDrawElementUint32.hpp"
#include    "../inc/mesh/FEMesh.hpp"
#include    "../inc/mesh/FEAttribyteBuffer.hpp"

#include    "../inc/node/FENode.hpp"
#include    "../inc/node/FENodeTree.hpp"
#include    "../inc/FEEntryList.hpp"

#include    "../inc/FEFileFormatLibrary.hpp"
#include    "../inc/FEFileFormatRegistry.hpp"

#include    "../inc/graphic/FEScene.h"
#include    "../inc/graphic/FEEnvironment.hpp"

#include    "../inc/image/FEImageHelper.hpp"
#include    "../inc/FEFileBuffer.hpp"
#include    "../inc/FEConst.h"
#include    "../inc/animation/FEAnimation.hpp"
#include    "../inc/animation/FEAnimationSys.hpp"
#include    "../inc/component/FESkyComponent.hpp"
#include    "../inc/FEProperty.hpp"
#include    "../inc/skin/system/FESkinSys.hpp"
#include    "../inc/skin/asset/FESkin.hpp"
#include    "../inc/animation/FEValueArrayObjects.hpp"
#include    "../inc/constraint/FEConstraintTrans.hpp"
#include    "../inc/constraint/FEConstraintLookAt.hpp"
#include    "../inc/constraint/FEConstraintPath.hpp"
#include    "../inc/constraint/FEConstraintFollow.hpp"
#include    "../inc/constraint/FEConstraintDrive.hpp"
#include    "../inc/constraint/FEConstraintSys.hpp"
#include    "../inc/FEInputSystem.hpp"
#include    "../inc/material/FEMaterialLibrary.hpp"
#include    "../inc/material/FEMaterialSystem.hpp"
#include    "../inc/FEAssetsMgr.h"
#include    "../inc/FEWindow.hpp"


namespace   FE
{
    void    regComSystemId(FEContext& )
    {
        /// 关联动画组件系统id,当有动画加入系统时候，会自动关联动画组件系统
        CLS_PROPERTY(FEAnimation).add(ComSysId,UUIDOF(FEAnimationSys));
        /// 骨骼蒙皮组件关联骨骼动画系统
        CLS_PROPERTY(FESkin).add(ComSysId,UUIDOF(FESkinSys));
        CLS_PROPERTY(FEInputCom).add(ComSysId,UUIDOF(FEInputSystem));
        /// 平移约束关联约束系统
        CLS_PROPERTY(FEConstraintTrans).add(ComSysId,UUIDOF(FEConstraintSys));
        /// 朝向约束关联约束系统
        CLS_PROPERTY(FEConstraintLookAt).add(ComSysId,UUIDOF(FEConstraintSys));
        /// 路径约束关联约束系统
        CLS_PROPERTY(FEConstraintPath).add(ComSysId,UUIDOF(FEConstraintSys));
        /// 跟随约束关联约束系统
        CLS_PROPERTY(FEConstraintFollow).add(ComSysId,UUIDOF(FEConstraintSys));
        /// 驱动约束关联约束系统
        CLS_PROPERTY(FEConstraintDrive).add(ComSysId,UUIDOF(FEConstraintSys));
    }
    void    systemInitializeCreator(FEContext& ctx)
    {
        UNUSED(ctx);
        DEFINE_CLASS_CREATOR(FEEntryList);
        DEFINE_CLASS_CREATOR(FEPrimitive);
        DEFINE_CLASS_CREATOR(FEDrawArray);
        DEFINE_CLASS_CREATOR(FEDrawElementUint8);
        DEFINE_CLASS_CREATOR(FEDrawElementUint16);
        DEFINE_CLASS_CREATOR(FEDrawElementUint32);
        DEFINE_CLASS_CREATOR(FEMesh);

        DEFINE_CLASS_CREATOR(FEGeometry);
        DEFINE_CLASS_CREATOR(FEGeometryBox);
        DEFINE_CLASS_CREATOR(FEGeometryPlane);
        DEFINE_CLASS_CREATOR(FEGeometrySphere);
        DEFINE_CLASS_CREATOR(FEGeometryCylinder);
        DEFINE_CLASS_CREATOR(FEGeometryCircle);
        DEFINE_CLASS_CREATOR(FEGeometryRing);
        DEFINE_CLASS_CREATOR(FEGeometryTorus);
        DEFINE_CLASS_CREATOR(FEGeometryTorusKnot);
        DEFINE_CLASS_CREATOR(FEGeometryAabb);
        DEFINE_CLASS_CREATOR(FEGeometryEllipsoidEGM);
        DEFINE_CLASS_CREATOR(FEGeometryPRRT);
        DEFINE_CLASS_CREATOR(FEGeometryPRCN);
        DEFINE_CLASS_CREATOR(FEGeometryPRCP);
        DEFINE_CLASS_CREATOR(FEGeometryPRPY);
        DEFINE_CLASS_CREATOR(FEGeometryPRDH);
        DEFINE_CLASS_CREATOR(FEGeometryTube);
        DEFINE_CLASS_CREATOR(FEGeometryExtrude);
        DEFINE_CLASS_CREATOR(FEGeometryLathe);
        DEFINE_CLASS_CREATOR(FEGeometrySweep);
        DEFINE_CLASS_CREATOR(FEGeometryLoft);
        DEFINE_CLASS_CREATOR(FEGeometryNurbsSurface);
        DEFINE_CLASS_CREATOR(FEGeometrySVG);

        DEFINE_CLASS_CREATOR(FEImage);
        DEFINE_CLASS_CREATOR(FEBuffer);
        DEFINE_CLASS_CREATOR(FEFileBuffer);
        DEFINE_CLASS_CREATOR(FENode);


        DEFINE_CLASS_CREATOR(FEFormatFepjReader);
        DEFINE_CLASS_CREATOR(FEFormatFepjWriter);

        DEFINE_CLASS_CREATOR(FEFormatGLTFReader);
        DEFINE_CLASS_CREATOR(FEFormatGLTFWriter);
        DEFINE_CLASS_CREATOR(FEFormatFBXReader);
        DEFINE_CLASS_CREATOR(FEFormatFBXWriter);
        DEFINE_CLASS_CREATOR(FEFormatSTEPWriter);
        DEFINE_CLASS_CREATOR(FEFormatSTEPReader);

        DEFINE_CLASS_CREATOR(FEFormatRVMReader);
        DEFINE_CLASS_CREATOR(FEFormatATTReader);
        DEFINE_CLASS_CREATOR(FEFormatLASReader);
        DEFINE_CLASS_CREATOR(FEFormatPCOReader);
        DEFINE_CLASS_CREATOR(FEFormatTilesReader);
        DEFINE_CLASS_CREATOR(FEFormatXMLReader);
        DEFINE_CLASS_CREATOR(FEFormatXMLWriter);
        DEFINE_CLASS_CREATOR(FEFormatAXMLReader);
        DEFINE_CLASS_CREATOR(FEFormatAXMLWriter);

        DEFINE_CLASS_CREATOR(FEMaterialV3C4);
        DEFINE_CLASS_CREATOR(FEMaterialV3N3);
        DEFINE_CLASS_CREATOR(FEMaterialV3N3C4);
        DEFINE_CLASS_CREATOR(FEMaterialPBR);
        DEFINE_CLASS_CREATOR(FEMaterialPoint);
        DEFINE_CLASS_CREATOR(FEMaterialPoint565);
        DEFINE_CLASS_CREATOR(FEMaterialV3);
        DEFINE_CLASS_CREATOR(FEMaterialTexture);
        DEFINE_CLASS_CREATOR(FEMaterialText);
        DEFINE_CLASS_CREATOR(FEMaterialCube);
        DEFINE_CLASS_CREATOR(FEMaterialSky);


        DEFINE_CLASS_CREATOR(FEPlayback);
        DEFINE_CLASS_CREATOR(FEAnimation);
        /// 骨骼蒙皮组件与其共享骨骼数据(fepj 反序列化需要)
        DEFINE_CLASS_CREATOR(FESkin);
        DEFINE_CLASS_CREATOR(FESkeleton);
        DEFINE_CLASS_CREATOR(FEAnimClip);
        DEFINE_CLASS_CREATOR(FEKeyFrameTrack);
        DEFINE_CLASS_CREATOR(FEProperty);
        DEFINE_CLASS_CREATOR(FESkyComponent);

        #define FE_REG_VALUE_ARRAY_OBJECT(ObjectClass, AliasName, ValueT, uuid)     DEFINE_CLASS_CREATOR(ObjectClass);

        FE_VALUE_ARRAY_OBJECT_LIST(FE_REG_VALUE_ARRAY_OBJECT)

        #undef  FE_REG_VALUE_ARRAY_OBJECT

    }
    void    systemInitializeReader(FEContext& ctx)
    {
        DEFINE_FORMAT_READER(ctx,FEFormatFepjReader);
        DEFINE_FORMAT_READER(ctx,FEFormatGLTFReader);
        DEFINE_FORMAT_READER(ctx,FEFormatFBXReader);
        DEFINE_FORMAT_WRITER(ctx,FEFormatFBXWriter);
        DEFINE_FORMAT_READER(ctx,FEFormatRVMReader);
        DEFINE_FORMAT_READER(ctx,FEFormatATTReader);
        DEFINE_FORMAT_READER(ctx,FEFormatLASReader);
        DEFINE_FORMAT_READER(ctx,FEFormatPCOReader);
        DEFINE_FORMAT_READER(ctx,FEFormatTilesReader);
        DEFINE_FORMAT_READER(ctx,FEFormatXMLReader);
        DEFINE_FORMAT_READER(ctx,FEFormatAXMLReader);
        DEFINE_FORMAT_READER(ctx,FEFormatSTEPReader);
    }
    void    systemInitializeWriter(FEContext& ctx)
    {
        DEFINE_FORMAT_WRITER(ctx,FEFormatFepjWriter);
        DEFINE_FORMAT_WRITER(ctx,FEFormatGLTFWriter);
        DEFINE_FORMAT_WRITER(ctx,FEFormatSTEPWriter);
        DEFINE_FORMAT_WRITER(ctx,FEFormatXMLWriter);
        DEFINE_FORMAT_WRITER(ctx,FEFormatAXMLWriter);
    }
    void    systemInitialize(FEContext& ctx)
    {
        UNUSED(ctx);
        systemInitializeCreator(ctx);
        systemInitializeReader(ctx);
        systemInitializeWriter(ctx);

        /// ע            Ӧ      ϵͳid
        regComSystemId(ctx);
    }
    FE_API  void    systemRegCreator(const FEUuid& id,const FECreator& creator)
    {
        assert(FEContext::creators().isExist(id) == nullptr);

        FEContext::creators().add(id,creator);
    }

    /// <summary>
    /// 如果有窗口系统，返回窗口的宽度和高度
    /// 如果没有返回UintMax32
    /// </summary>
    /// <returns></returns>
    uint32      FEContext::windowsWidth()  const
    {
        return  _window ? (_window->as<FEWindow>()->width()) : MaxUint32;
    }
    uint32      FEContext::windowsHeight() const
    {
        return  _window ? (_window->as<FEWindow>()->height()): MaxUint32;
    }

    FECreators& FEContext::creators()
    {
        static  FECreators    sInstance;
        return  sInstance;
    }
    void    FEContext::loadSetting()
    {
        _settingPath.clear();
        _appSettingLoaded   =   false;
        if (_args.empty())
            return;
        /// 配置文件名与应用一致,如 test.exe 对应 test.cfg
        std::filesystem::path   exe(_args.front());
        String                  name    =   exe.stem().string();
        if (name.empty())
            return;
        std::filesystem::path   dir(_workPath);
        if (dir.empty())
            dir =   exe.parent_path();
        std::filesystem::path   path    =   dir / (name + ".cfg");
        _settingPath    =   path.string();
        /// 层标记保证与系统默认配置的加载先后无关:App 层始终优先
        applySystemSetting();
        applyAppSetting();
    }
    void    FEContext::registerDefaults()
    {
        /// 重复调用安全:默认值只在未设置或仍为 Builtin 时写入。
        /// system/version 用于后续默认值迁移
        _setting.registerDefault("system/version",int32(1));
        /// UI 字体烘焙参数:Builtin 兜底,default.cfg(System) 与应用 cfg(App) 可覆盖。
        /// 字符集可内联(characters)或指向字符集文件(charactersFile,相对资源目录)
        _setting.registerDefault("font/ui/path",            String());
        _setting.registerDefault("font/ui/characters",      String(FEFontCreateInfo::uiCharacters()));
        _setting.registerDefault("font/ui/charactersFile",  String());
        _setting.registerDefault("font/ui/pixelSize",       uint32(64));
        _setting.registerDefault("font/ui/spread",          uint32(8));
        _setting.registerDefault("font/ui/pageSize",        uint32(512));
        _setting.registerDefault("font/ui/bitmap",          false);
        /// RVM 读取选项:默认移除 mesh 叶子节点(组内只有一个基本体时,
        /// 把该基本体的网格/材质/变换上提到组节点,减少节点层数)。
        /// 置 false 可保留完整的"组 -> 基本体"两层结构。
        _setting.registerDefault("fileFormat/rvm/removeMeshLeafNodes", true);
        /// GPU 选择:序号(gpuList 下标,-1 不按序号)、UUID(空不按 UUID)、
        /// 名称子串(空不按名称)依次匹配;三项皆空时按默认规则
        /// (独立显卡 → 集成显卡 → 列表首个)选择
        _setting.registerDefault("render/gpu/index", int32(-1));
        _setting.registerDefault("render/gpu/id",    String());
        _setting.registerDefault("render/gpu/name",  String());
        /// 场景信息面板字号(像素,有效范围 8~64,由 FESceneInfo::setTextSize 钳制)
        _setting.registerDefault("ui/sceneInfo/textSize", float(20));
    }
    void    FEContext::applySystemSetting()
    {
        if (_systemSettingLoaded || _resourcePath.empty())
            return;
        _systemSettingLoaded    =   true;
        registerDefaults();
        /// 系统默认配置随程序分发;缺失或损坏时只保留代码默认值
        std::filesystem::path   path(_resourcePath);
        path    =   path / "data" / "config" / "default.cfg";
        _setting.load(path,SettingLayer::System);
    }
    void    FEContext::applyAppSetting()
    {
        if (_appSettingLoaded || _settingPath.empty())
            return;
        _appSettingLoaded   =   true;
        registerDefaults();
        _setting.load(_settingPath,SettingLayer::App);
    }
    void    FEContext::updateAssetsRootPath()
    {
        /// 内嵌资源 key 相对资源根目录下的 data 目录(如 "pipeline/pbr.xml")
        FEAssetsMgr::instance().setRootPath(_resourcePath + "/data");
    }
    void    FEContext::saveSetting()
    {
        if (_settingPath.empty())
            return;
        /// 只落盘应用层差异,不把系统默认值固化进应用配置
        _setting.save(_settingPath,SettingLayer::App);
        /// 只落盘一次,析构里再走 destroy 时不再重复写
        _settingPath.clear();
    }
    void    FEContext::destroy()
    {
        /// 内建环境(IBL 环境/辐照度/BRDF 贴图)持有 GPU 贴图,必须先归还:
        /// 设备虽由本函数最后销毁,但环境清理涉及 PBR 材质重绑,应在场景还在时完成
        if (_environment != nullptr)
        {
            _environment->as<FEEnvironment>()->clear();
            _environment    =   nullptr;
        }
        /// 字体持有图集纹理,同样先于设备释放(场景内已提前清一次,这里兜底)
        FEFontMgr::instance().clear();
        /// 以下释放顺序不可调换:材质/纹理等 GPU 资源必须先于场景与设备归还。
        /// 材质类型缓存的母版管线/趟变体管线与材质实例的 GPU 缓冲都属于设备资源,
        /// 场景销毁只断开设备引用,设备的实际销毁在本函数末尾统一进行
        _materialSystem.reset();
        /// 场景最后释放:交换链、渲染图、纹理等场景资源随场景一起销毁;
        /// 材质实例析构(onReleaseSegments / ~FEMaterialPBR)需要向句柄表归还纹理槽,
        /// 因此句柄表必须晚于材质系统与场景释放,但早于设备销毁
        _scene  =   nullptr;
        _textureTable.reset();
        /// 场景已把相机等状态写回 _setting,这里统一落盘
        saveSetting();
        /// 设备最后销毁:材质/纹理/环境/字体与场景资源都已归还,设备必须比它们
        /// 活得更久;渲染系统持有实例与表面,又必须比设备活得更久
        if (_device != nullptr)
        {
            FEDevice*   device  =   _device->as<FEDevice>();
            if (device != nullptr && !device->isDestroyed())
                device->destroy();
            _device =   nullptr;
        }
        _renderSys  =   nullptr;
        _window =   nullptr;
        _anchor =   nullptr;
        _log    =   nullptr;
        _nodeTree   =   nullptr;
    }
    FEContext&  FEContext::instance()
    {
        static  FEContext   sInsance;
        return  sInsance;
    }

    FEContext::FEContext()
    {
        _log        =   new FELog(*this,"log.txt");
        _anchor     =   new FEAnchor(*this);
        /// 节点树与场景平级:数据侧独立存在,不依赖 FEScene 是否创建
        _nodeTree   =   new FENodeTree(*this);
        /// 内建环境与场景无关,全局唯一
        _environment    =   new FEEnvironment(*this);
        /// 材质管理系统只登记类型表,不创建 GPU 资源
        _materialSystem =   std::make_unique<FEMaterialSystem>(*this);
        /// 纹理句柄表只登记索引与层号,不持有 GPU 资源
        _textureTable   =   std::make_unique<FETextureTable>(*this);
        systemInitialize(*this);
        /// 代码级默认值最先就位,后续两层文件在此基础上叠加
        registerDefaults();
    }
    FEContext::~FEContext()
    {
        destroy();
    }

    FEDevice&   FEContext::device()
    {
        return  *_device->as<FEDevice>();
    }

    bool        FEContext::hasDevice() const
    {
        /// 设备对象还在不代表可用:退出阶段场景销毁会先把后端设备销毁,
        /// 之后只剩空壳,任何 GPU 调用都会访问失效句柄
        return  _device != nullptr && !_device->as<FEDevice>()->isDestroyed();
    }

    FEScene*    FEContext::scene()
    {
        /// 无场景时返回空(数据读取等场景无关流程会用到)
        return  _scene != nullptr ? _scene->as<FEScene>() : nullptr;
    }
    FENodeTree& FEContext::nodeTree()
    {
        return  *_nodeTree->as<FENodeTree>();
    }
    FEEnvironment&  FEContext::environment()
    {
        return  *_environment->as<FEEnvironment>();
    }
    FEMaterialSystem&   FEContext::materialSystem()
    {
        assert(_materialSystem != nullptr);
        return  *_materialSystem;
    }
    FETextureTable&     FEContext::textureTable()
    {
        assert(_textureTable != nullptr);
        return  *_textureTable;
    }
    void        FEContext::requireNextFrame()
    {
    }
    mat4r   FEContext::mvp()
    {
        FECamera&   cam =   activeCamera();
        return  cam.getProject() * cam.getView();
    }

    FECamera&   FEContext::activeCamera()
    {
        assert(_scene != nullptr);
        return  *_scene->as<FEScene>()->camera();
    }
}
