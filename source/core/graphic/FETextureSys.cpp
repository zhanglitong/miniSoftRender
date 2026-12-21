#include    <algorithm>
#include    "../../inc/FEContext.hpp"
#include    "../../inc/graphic/FEDevice.h"
#include    "../../inc/graphic/FECmdBuffer.h"
#include    "../../inc/graphic/FETextureSys.hpp"

namespace   FE
{
    /// <summary>
    /// 估算单张纹理的 mip 链字节数(按格式、尺寸与级数, 不含对齐填充)
    /// </summary>
    /// <param name="width">像素宽</param>
    /// <param name="height">像素高</param>
    /// <param name="format">像素格式</param>
    /// <param name="mips">mip 级数</param>
    /// <param name="layers">层数</param>
    /// <returns>字节数</returns>
    static  uint64  mipChainBytes(uint32 width,uint32 height,FEFormat format,uint32 mips,uint32 layers)
    {
        const uint64    bpp     =   FEFormatHelper::sizeOf(format);
        uint64          total   =   0;
        for (uint32 mip = 0; mip < mips; ++mip)
        {
            total   +=  uint64(width) * uint64(height) * bpp;
            width   =   width  > 1 ? width  >> 1 : 1;
            height  =   height > 1 ? height >> 1 : 1;
        }
        return  total * (layers > 0 ? layers : 1);
    }

    // ==================== FETextureKey ====================
    FETextureKey    FETextureKey::from(   FEFormat    format
                                         ,uint32     width
                                         ,uint32     height
                                         ,uint32     mips
                                         ,uint32     layers
                                         ,bool       cube
                                         ,bool       volume)
    {
        FETextureKey    key;
        if (mips == 0)
            mips    =   1;
        if (cube)
            layers  =   6;
        else if (layers == 0)
            layers  =   1;
        /// 非法键直接返回零值: 调用方据 valid() 拒绝登记, 不做截断, 避免不同参数折叠成同一键
        if (  format == FMT_NONE
            ||uint32(format) > kMaxFormat
            ||width  == 0
            ||height == 0
            ||width  > kMaxDim
            ||height > kMaxDim
            ||mips   > kMaxMips
            ||layers > kMaxLayers)
            return  key;
        key._fields._width  =   width;
        key._fields._height =   height;
        key._fields._layers =   layers;
        key._fields._format =   uint32(format);
        key._fields._volume =   volume ? 1 : 0;
        key._fields._mips   =   mips;
        return  key;
    }
    FETextureKey    FETextureKey::from(const FETexture& texture)
    {
        return  from( texture.format()
                     ,texture.width()
                     ,texture.height()
                     ,texture.mips()
                     ,texture.layers()
                     ,texture.isCube());
    }

    // ==================== FETextureGroup ====================
    FETextureGroup::FETextureGroup(FEContext& ctx,const FETextureKey& key)
        :FEObject(ctx)
        ,FEObjectsTemplate<TexPtr, TextureLess>(TextureLessFunc)
        ,_key(key)
    {}
    TexPtr  FETextureGroup::textureAt(uint32 index) const
    {
        const   auto&   list    =   objects();
        if (index >= list.size())
            return  nullptr;
        return  list[index];
    }
    uint32  FETextureGroup::indexOf(const FETexture* texture) const
    {
        if (texture == nullptr)
            return  kInvalidIndex;
        /// 容器按 uuid 有序, 这里用同一比较函数二分定位; 指针只用于最终身份确认
        TexPtr          key     =   const_cast<FETexture*>(texture);
        const   auto&   list    =   objects();
        auto            itr     =   std::lower_bound(list.begin(),list.end(),key,TextureLessFunc);
        if (itr == list.end() || itr->get() != texture)
            return  kInvalidIndex;
        return  uint32(itr - list.begin());
    }
    uint64  FETextureGroup::bytes() const
    {
        uint64  total   =   0;
        for (auto& var : objects())
        {
            /// 常量迭代下 operator-> 返回常量指针, 这里取一份引用以便访问非 const 接口
            TexPtr  tex =   var;
            if (tex == nullptr)
                continue;
            const   uint32  mips    =   tex->mips() > 0 ? tex->mips() : 1;
            total  +=   mipChainBytes(tex->width(),tex->height(),tex->format(),mips,tex->layers());
        }
        return  total;
    }
    uint32  FETextureGroup::mergeableCount() const
    {
        uint32  count   =   0;
        for (auto& var : objects())
        {
            TexPtr  tex =   var;
            /// cube 的面语义与数组层不等价, 多层纹理的层语义会与数组层冲突, 均不参与合并
            if (  tex != nullptr
                &&!tex->isCube()
                &&tex->layers() == 1
                &&tex->image()  != nullptr)
                ++count;
        }
        return  count;
    }
    void    FETextureGroup::reset()
    {
        clearObjects();
        _objects.clear();
        _objects.shrink_to_fit();
    }
    void    FETextureGroup::onAddObject(TexPtr object)
    {
        UNUSED(object);
        /// 组内纹理集合变化: 版本号自增, 使既有合并产物缓存失效
        ++_version;
    }
    void    FETextureGroup::onRemoveObject(TexPtr object)
    {
        UNUSED(object);
        /// 组内纹理集合变化: 版本号自增, 使既有合并产物缓存失效
        ++_version;
    }
    FEDevice* FETextureGroup::device() const
    {
        /// 设备已销毁时拒绝一切 GPU 操作(合并需要 createTexture/copyImage)
        FEContext&  context =   const_cast<FEContext&>(ctx());
        if (!context.hasDevice())
            return  nullptr;
        return  &context.device();
    }
    bool    FETextureGroup::copyLayersByGpu(const TexPtrs& layers,TexPtr dst,uint32 mips,CMDPtr cmd)
    {
        FEDevice*   pDevice =   device();
        if (pDevice == nullptr || dst == nullptr || dst->image() == nullptr)
            return  false;

        CMDPtr  recorder    =   cmd;
        const   bool    ownCmd  =   (recorder == nullptr);
        if (ownCmd)
        {
            CMDPool pool    =   pDevice->graphicCmdPool();
            if (pool == nullptr)
                return  false;
            recorder    =   pool->createCmd();
            if (recorder == nullptr)
                return  false;
            /// 先把挂起的纹理上传提交掉, 否则拷贝读到的是未上传内容
            pDevice->flushUploads();
            if (recorder->begin(true) != FEResult::ER_SUCCESS)
                return  false;
        }

        bool    ok  =   true;
        for (size_t layer = 0; layer < layers.size() && ok; ++layer)
        {
            TexPtr  tex =   layers[layer];
            if (tex == nullptr || tex->image() == nullptr)
            {
                ok  =   false;
                break;
            }
            FECmdBuffer::ImageCopys regions;
            regions.reserve(mips);
            uint32  width   =   dst->width();
            uint32  height  =   dst->height();
            for (uint32 mip = 0; mip < mips; ++mip)
            {
                FECmdBuffer::ImageCopy  region;
                region._srcMip      =   mip;
                region._srcLayer    =   0;
                region._dstMip      =   mip;
                region._dstLayer    =   uint32(layer);
                region._offset      =   uint3(0,0,0);
                region._extent      =   uint3(width,height,1);
                regions.push_back(region);
                width   =   width  > 1 ? width  >> 1 : 1;
                height  =   height > 1 ? height >> 1 : 1;
            }
            if (recorder->copyImage(tex->image(),dst->image(),regions) != FEResult::ER_SUCCESS)
                ok  =   false;
        }

        if (ownCmd)
        {
            recorder->end();
            if (ok)
            {
                Queue   queue   =   pDevice->queueGraphic();
                if (queue == nullptr || recorder->submit(queue) != FEResult::ER_SUCCESS)
                    ok  =   false;
            }
            if (ok)
                pDevice->waitIdle();
        }
        return  ok;
    }
    bool    FETextureGroup::copyLayersByCpu(const TexPtrs& layers,TexPtr dst,uint32 mips)
    {
        FEDevice*   pDevice =   device();
        if (pDevice == nullptr || dst == nullptr || mips > 1)
            return  false;
        const   uint32  bpp         =   FEFormatHelper::sizeOf(dst->format());
        const   uint64  layerBytes  =   uint64(dst->width()) * uint64(dst->height()) * bpp;
        if (bpp == 0 || layerBytes == 0)
            return  false;
        /// 回读前先落地挂起的上传, 保证读到已写入的像素
        pDevice->flushUploads();

        std::vector<uint8>  buffer(size_t(layerBytes * layers.size()));
        for (size_t layer = 0; layer < layers.size(); ++layer)
        {
            TexPtr  tex =   layers[layer];
            if (tex == nullptr || tex->image() == nullptr)
                return  false;
            if (!pDevice->readbackImage(tex->image(),buffer.data() + layerBytes * layer,layerBytes))
                return  false;
        }
        return  dst->update(buffer.data(),uint64(buffer.size()));
    }
    bool    FETextureGroup::toTextureArray(const FETextureMergeOptions&   opts
                                          ,FETextureArray&               out
                                          ,CMDPtr                        cmd)
    {
        out =   FETextureArray{};
        if (!_key.valid())
            return  false;
        /// 3D 纹理的层是体素切片, 语义不等价于 2D 数组层, 不参与合并
        if (_key.volume())
            return  false;

        /// 1. 候选列表: 容器本身按 uuid 升序, 层顺序因此固定为 uuid 序
        const   TexPtrs&    candidates  =   objects();

        /// 2. 兼容性扫描: cube / 多层 / 无 GPU 图像按 _strict 拒绝或跳过
        TexPtrs         layers;
        uint32          skipped     =   0;
        uint32          minMips     =   0xFFFFFFFF;
        layers.reserve(candidates.size());
        for (auto& var : candidates)
        {
            /// 常量迭代下 operator-> 返回常量指针, 这里取一份引用以便访问非 const 接口
            TexPtr  tex =   var;
            if (tex == nullptr)
            {
                ++skipped;
                continue;
            }
            if (  tex->isCube()
                ||tex->layers() != 1
                ||tex->image()  == nullptr)
            {
                if (opts._strict)
                    return  false;
                ++skipped;
                continue;
            }
            const   uint32  mips    =   tex->mips() > 0 ? tex->mips() : 1;
            if (mips < minMips)
                minMips =   mips;
            layers.push_back(tex);
        }
        if (layers.empty())
            return  false;

        /// 3. mip 级数: 0 = 组内最小级数; 超出源能力时严格模式失败, 否则降级为 level0
        uint32  mips    =   opts._mips == 0 ? minMips : opts._mips;
        if (mips == 0)
            mips    =   1;
        if (mips > minMips)
        {
            if (opts._strict)
                return  false;
            mips    =   1;
        }

        /// 4. CPU 回读只支持 level0
        if (!opts._preferGpu && mips > 1)
        {
            if (opts._strict)
                return  false;
            mips    =   1;
        }

        FEDevice*   pDevice =   device();
        if (pDevice == nullptr)
            return  false;

        /// 5. 创建目标数组纹理: 采样参数继承组内第一张源纹理
        const   auto&   srcInfo =   layers.front()->cInfo();
        FETexture::CreateInfo   info;
        info._width         =   _key.width();
        info._height        =   _key.height();
        info._format        =   _key.format();
        info._magFilter     =   srcInfo._magFilter;
        info._minFilter     =   srcInfo._minFilter;
        info._addressMode   =   srcInfo._addressMode;
        info._mips          =   uint8(mips > 0xFF ? 0xFF : mips);
        info._layers        =   uint32(layers.size());
        info._array         =   true;
        info._cube          =   false;

        TexPtr  dst =   pDevice->createTexture();
        if (dst == nullptr)
            return  false;
        if (!dst->create(info))
        {
            dst->destroy();
            return  false;
        }

        /// 6. 逐层写入: 优先 GPU 拷贝, 失败回退 CPU 回读(多 mip 时重建单 mip 目标)
        bool    done    =   false;
        if (opts._preferGpu)
            done    =   copyLayersByGpu(layers,dst,mips,cmd);
        if (!done)
        {
            if (mips > 1)
            {
                if (opts._strict)
                {
                    dst->destroy();
                    return  false;
                }
                mips            =   1;
                info._mips      =   1;
                dst->destroy();
                dst =   pDevice->createTexture();
                if (dst == nullptr)
                    return  false;
                if (!dst->create(info))
                {
                    dst->destroy();
                    return  false;
                }
            }
            done    =   copyLayersByCpu(layers,dst,mips);
        }
        if (!done)
        {
            dst->destroy();
            return  false;
        }

        /// 7. 产物
        out._texture    =   dst;
        out._layers     =   layers;
        out._key        =   _key;
        out._mips       =   mips;
        out._bytes      =   mipChainBytes(_key.width(),_key.height(),_key.format(),mips,uint32(layers.size()));
        out._skipped    =   skipped;
        return  true;
    }

    // ==================== FETextureSys ====================
    FETextureSys::FETextureSys(FEContext& ctx)
        :FEObjectsTemplate<TextureGroupPtr, TextureGroupLess>(TextureGroupLessFunc)
        ,_ctx(ctx)
    {
        _texRefs.reserve(64);
    }
    FETextureSys::~FETextureSys()
    {
        clearTextures();
    }
    TextureGroupPtr FETextureSys::groupByValue(uint64 keyValue) const
    {
        auto    itr =   std::lower_bound(_objects.begin(),_objects.end(),keyValue
            ,[](const TextureGroupPtr& grp,uint64 value)
            {
                return  grp->key().value() < value;
            });
        if (itr == _objects.end() || (*itr)->key().value() != keyValue)
            return  nullptr;
        return  *itr;
    }
    size_t  FETextureSys::addObject(const TextureGroupPtr& object)
    {
        if (object == nullptr)
            return  0;
        TextureGroupPtr exist   =   group(object->key());
        if (exist == object)
            return  0;
        if (exist != nullptr)
        {
            /// 同键只允许一个分组: 把新分组携带的纹理并入已有分组, 不自建重复项
            TextureGroupPtr src     =   object;
            const   TexPtrs slots   =   src->objects();
            for (auto& tex : slots)
            {
                if (tex == nullptr || _texRefs.find(tex.get()) != _texRefs.end())
                    continue;
                if (exist->addObject(tex) == 0)
                    continue;
                _texRefs[tex.get()] =   exist->key().value();
                ++_textureCount;
            }
            src->reset();
            return  0;
        }
        return  FEObjectsTemplate<TextureGroupPtr, TextureGroupLess>::addObject(object);
    }
    size_t  FETextureSys::addObjects(const TextureGroupPtrs& objects)
    {
        size_t  added   =   0;
        for (auto& var : objects)
            added  +=   addObject(var);
        return  added;
    }
    size_t  FETextureSys::removeObject(const TextureGroupPtr& object)
    {
        if (object == nullptr)
            return  0;
        /// 分组消失后其成员纹理的索引全部失效: 清掉该键下的反向索引并同步计数
        const   uint64  keyValue    =   object->key().value();
        for (auto itr = _texRefs.begin(); itr != _texRefs.end(); )
        {
            if (itr->second == keyValue)
            {
                itr =   _texRefs.erase(itr);
                if (_textureCount > 0)
                    --_textureCount;
            }
            else
                ++itr;
        }
        return  FEObjectsTemplate<TextureGroupPtr, TextureGroupLess>::removeObject(object);
    }
    void    FETextureSys::clearObjects()
    {
        _texRefs.clear();
        _mergeCache.clear();
        _textureCount   =   0;
        FEObjectsTemplate<TextureGroupPtr, TextureGroupLess>::clearObjects();
    }
    void    FETextureSys::onAddObject(TextureGroupPtr object)
    {
        UNUSED(object);
    }
    void    FETextureSys::onRemoveObject(TextureGroupPtr object)
    {
        if (object != nullptr)
            dropCache(object->key().value());
    }
    size_t  FETextureSys::dropCache(uint64 keyValue)
    {
        size_t  removed =   0;
        for (auto itr = _mergeCache.begin(); itr != _mergeCache.end(); )
        {
            if (itr->first._groupKey == keyValue)
            {
                itr =   _mergeCache.erase(itr);
                ++removed;
            }
            else
                ++itr;
        }
        return  removed;
    }
    size_t  FETextureSys::addTexture(const TexPtr& texture,uint32* index)
    {
        if (index != nullptr)
            *index  =   0;
        if (texture == nullptr)
            return  0;
        /// 同一指针重复添加: 幂等, 不重复入组、不重复计数
        auto    itr =   _texRefs.find(texture.get());
        if (itr != _texRefs.end())
        {
            if (index != nullptr)
            {
                TextureGroupPtr grp =   groupByValue(itr->second);
                if (grp != nullptr)
                    *index  =   grp->indexOf(texture.get());
            }
            return  0;
        }
        const   FETextureKey    key =   FETextureKey::from(*texture);
        if (!key.valid())
        {
            ++_rejected;
            return  0;
        }
        TextureGroupPtr grp =   group(key);
        if (grp == nullptr)
        {
            grp =   new FETextureGroup(_ctx,key);
            if (addObject(grp) == 0)
            {
                /// 理论上不会走到这里(键此前不存在); 兜底重新取一次
                grp =   group(key);
                if (grp == nullptr)
                    return  0;
            }
        }
        /// 组内按 uuid 排序, 下标由容器决定, 管理器不再维护槽位号
        if (grp->addObject(texture) == 0)
            return  0;
        _texRefs[texture.get()] =   key.value();
        ++_textureCount;
        /// 装载因子超过 1 时扩容一次, 避免长链退化
        if (uint32(_textureCount) > _texRefs.bucket_count())
            _texRefs.reserve(uint32(_textureCount) * 2);
        if (index != nullptr)
            *index  =   grp->indexOf(texture.get());
        return  1;
    }
    size_t  FETextureSys::addTextures(const TexPtrs& textures)
    {
        size_t  added   =   0;
        for (auto& var : textures)
            added  +=   addTexture(var);
        return  added;
    }
    size_t  FETextureSys::removeTexture(const TexPtr& texture)
    {
        if (texture == nullptr)
            return  0;
        auto    itr =   _texRefs.find(texture.get());
        if (itr == _texRefs.end())
            return  0;
        const   uint64  keyValue    =   itr->second;
        TextureGroupPtr grp         =   groupByValue(keyValue);
        _texRefs.erase(itr);
        --_textureCount;
        if (grp == nullptr)
            return  1;
        grp->removeObject(texture);
        /// 组内最后一个纹理被移除: 同调用内回收分组, 不存在空分组驻留
        if (grp->liveCount() == 0)
            removeObject(grp);
        return  1;
    }
    size_t  FETextureSys::removeTextures(const TexPtrs& textures)
    {
        size_t  removed =   0;
        for (auto& var : textures)
            removed +=  removeTexture(var);
        return  removed;
    }
    TexPtr  FETextureSys::query(const FETexture* texture) const
    {
        if (texture == nullptr)
            return  nullptr;
        auto    itr =   _texRefs.find(texture);
        if (itr == _texRefs.end())
            return  nullptr;
        TextureGroupPtr grp =   groupByValue(itr->second);
        if (grp == nullptr)
            return  nullptr;
        return  grp->textureAt(grp->indexOf(texture));
    }
    TextureGroupPtr FETextureSys::group(const FETextureKey& key) const
    {
        if (!key.valid())
            return  nullptr;
        return  groupByValue(key.value());
    }
    TextureGroupPtr FETextureSys::group(   FEFormat    format
                                           ,uint32     width
                                           ,uint32     height
                                           ,uint32     mips
                                           ,uint32     layers
                                           ,bool       cube
                                           ,bool       volume) const
    {
        return  group(FETextureKey::from(format,width,height,mips,layers,cube,volume));
    }
    uint64  FETextureSys::bytes() const
    {
        uint64  total   =   0;
        for (auto& var : _objects)
        {
            if (var != nullptr)
                total  +=   var->bytes();
        }
        return  total;
    }
    void    FETextureSys::clearTextures()
    {
        clearObjects();
        _objects.shrink_to_fit();
    }
    void    FETextureSys::gc()
    {
        /// 1. 空分组(正常流程已在移除时回收, 这里兜底)
        TextureGroupPtrs    empties;
        for (auto& var : _objects)
        {
            if (var != nullptr && var->liveCount() == 0)
                empties.push_back(var);
        }
        for (auto& var : empties)
            removeObject(var);
        /// 2. 版本号过期的合并缓存(分组已增删, 旧产物的层映射不再可信)
        for (auto itr = _mergeCache.begin(); itr != _mergeCache.end(); )
        {
            TextureGroupPtr grp =   groupByValue(itr->first._groupKey);
            if (grp == nullptr || grp->revision() != itr->first._version)
                itr =   _mergeCache.erase(itr);
            else
                ++itr;
        }
        /// 3. 收缩容量
        _objects.shrink_to_fit();
        if (_texRefs.bucket_count() > uint32(_textureCount > 0 ? _textureCount : 1) * 4 + 64)
            _texRefs.rehash(size_t(_textureCount > 0 ? _textureCount : 1));
    }
    bool    FETextureSys::mergeGroup(   const FETextureKey&             key
                                       ,const FETextureMergeOptions&    opts
                                       ,FETextureArray&                 out
                                       ,CMDPtr                          cmd)
    {
        out =   FETextureArray{};
        if (!key.valid())
            return  false;
        TextureGroupPtr grp =   group(key);
        if (grp == nullptr || grp->liveCount() == 0)
            return  false;

        /// 1. 合并缓存: 键含分组版本号, 分组增删后旧产物自然失效
        MergeCacheKey   cacheKey;
        cacheKey._groupKey  =   key.value();
        cacheKey._strict    =   opts._strict ? 1 : 0;
        cacheKey._mips      =   opts._mips;
        cacheKey._version   =   grp->revision();
        if (opts._cache)
        {
            auto    itr =   _mergeCache.find(cacheKey);
            if (itr != _mergeCache.end() && itr->second._texture != nullptr)
            {
                out =   itr->second;
                return  true;
            }
        }

        /// 2. 委托分组完成实际的转换成数组纹理
        if (!grp->toTextureArray(opts,out,cmd))
            return  false;

        /// 3. 写入缓存
        if (opts._cache)
            _mergeCache[cacheKey]   =   out;
        return  true;
    }
    size_t  FETextureSys::mergeGroups(const FETextureKeys&            keys
                                     ,const FETextureMergeOptions&   opts
                                     ,FETextureArrays&               outs
                                     ,CMDPtr                         cmd)
    {
        outs.clear();
        outs.reserve(keys.size());
        size_t  count   =   0;
        for (auto& key : keys)
        {
            FETextureArray  item;
            if (mergeGroup(key,opts,item,cmd))
            {
                outs.push_back(item);
                ++count;
            }
        }
        return  count;
    }
    size_t  FETextureSys::releaseMerged(const FETextureKey& key)
    {
        if (!key.valid())
            return  0;
        return  dropCache(key.value());
    }

    // ==================== FETextureTable ====================
    FETextureTable::FETextureTable(FEContext& ctx)
        :_ctx(ctx)
    {}
    FETextureTable::~FETextureTable()
    {
        clear();
    }
    uint32  FETextureTable::acquire(const TexPtr& texture)
    {
        if (texture == nullptr || !_ctx.hasDevice())
            return  0;
        /// 取一份非 const 引用:订阅纹理重建通知需要可写的 notify()
        TexPtr  tex =   texture;
        auto    itr =   _lookup.find(tex.get());
        if (itr != _lookup.end())
        {
            auto    entry   =   _entries.find(itr->second);
            if (entry != _entries.end())
            {
                ++ entry->second._refs;
                return  itr->second;
            }
        }
        /// 设备侧分配描述符数组下标;后端不支持 descriptor index 时返回 0
        const   uint32  index   =   _ctx.device().acquireTextureIndex(tex);
        if (index == 0)
            return  0;
        Entry   item;
        item._texture   =   texture;
        item._refs      =   1;
        _entries[index] =   item;
        _lookup[texture.get()]  =   index;
        /// 纹理 GPU 视图重建(如上传完成重建 imageView)后重写该索引的描述符,
        /// 否则描述符仍指向已被销毁的旧视图
        tex->notify()       +=  {this,[this,index](Object sender)
        {
            if (sender == nullptr)
                return;
            auto    itr =   _entries.find(index);
            if (itr == _entries.end() || itr->second._texture == nullptr)
                return;
            if (!_ctx.hasDevice())
                return;
            _ctx.device().refreshTextureIndex(index,itr->second._texture);
        }};
        return  index;
    }
    bool    FETextureTable::release(uint32 index)
    {
        auto    itr =   _entries.find(index);
        if (itr == _entries.end())
            return  false;
        if (itr->second._refs > 0)
            -- itr->second._refs;
        if (itr->second._refs > 0)
            return  true;
        /// 最后一个引用归零: 注销重建通知并把描述符索引归还设备
        if (itr->second._texture != nullptr)
        {
            itr->second._texture->notify()  -=  this;
            _lookup.erase(itr->second._texture.get());
        }
        _entries.erase(itr);
        if (_ctx.hasDevice())
            _ctx.device().releaseTextureIndex(index);
        return  true;
    }
    bool    FETextureTable::valid(uint32 index) const
    {
        auto    itr =   _entries.find(index);
        return  itr != _entries.end() && itr->second._texture != nullptr;
    }
    TexPtr  FETextureTable::texture(uint32 index) const
    {
        auto    itr =   _entries.find(index);
        if (itr == _entries.end())
            return  nullptr;
        return  itr->second._texture;
    }
    uint32  FETextureTable::indexOf(const FETexture* texture) const
    {
        if (texture == nullptr)
            return  0;
        auto    itr =   _lookup.find(texture);
        return  (itr != _lookup.end()) ? itr->second : 0;
    }
    void    FETextureTable::clear()
    {
        const   bool    hasDevice   =   _ctx.hasDevice();
        for (auto& pair : _entries)
        {
            if (pair.second._texture != nullptr)
                pair.second._texture->notify()  -=  this;
            if (hasDevice)
                _ctx.device().releaseTextureIndex(pair.first);
        }
        _entries.clear();
        _lookup.clear();
    }
}
