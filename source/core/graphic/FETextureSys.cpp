#include    <algorithm>
#include    "../../inc/FEContext.hpp"
#include    "../../inc/graphic/FEDevice.h"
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

    FETextureType   textureTypeOf(const FETexture::CreateInfo& info)
    {
        /// 只有视图维度与采样数决定 shader 侧采样器类型: cubemap 单独成桶,
        /// 其余(含 2D 数组)归 2D; 3D 与多采样待 CreateInfo 补齐深度/采样数字段后接入
        if (info._cube)
            return  TEX_CUBE;
        return  TEX_2D;
    }
    FETextureType   textureTypeOf(const FETexture& texture)
    {
        return  textureTypeOf(texture.cInfo());
    }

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

    FETextureGroup::FETextureGroup(FEContext& ctx,FETextureType type,const FETextureKey& key)
            :FEObject(ctx)
            ,FEObjectsTemplate<TexPtr, TextureLess>(TextureLessFunc)
            ,_type(type)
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
    void    FETextureGroup::reset()
    {
        clearObjects();
        _objects.clear();
        _objects.shrink_to_fit();
    }

    FETextureSys::FETextureSys(FEContext& ctx)
        :FEObjectsTemplate<TexGrp, TextureGroupLess>(TextureGroupLessFunc)
        ,_ctx(ctx)
    {
        _texRefs.reserve(64);
    }
    FETextureSys::~FETextureSys()
    {
        clearTextures();
    }
    TexGrp FETextureSys::groupByValue(FETextureType type,uint64 keyValue) const
    {
        auto    itr =   std::lower_bound(_objects.begin(),_objects.end(),keyValue
            ,[type](const TexGrp& grp,uint64 value)
            {
                if (grp->type() != type)
                    return  grp->type() < type;
                return  grp->key().value() < value;
            });
        if (itr == _objects.end() || (*itr)->type() != type || (*itr)->key().value() != keyValue)
            return  nullptr;
        return  *itr;
    }
    size_t  FETextureSys::addObject(const TexGrp& object)
    {
        if (object == nullptr)
            return  0;
        TexGrp exist   =   group(object->type(),object->key());
        if (exist == object)
            return  0;
        if (exist != nullptr)
        {
            /// 同类型同键只允许一个分组: 把新分组携带的纹理并入已有分组, 不自建重复项
            TexGrp src     =   object;
            const   TexPtrs slots   =   src->objects();
            for (auto& tex : slots)
            {
                if (tex == nullptr || _texRefs.find(tex.get()) != _texRefs.end())
                    continue;
                if (exist->addObject(tex) == 0)
                    continue;
                _texRefs[tex.get()] =   {exist->type(),exist->key().value()};
                ++_textureCount;
            }
            src->reset();
            return  0;
        }
        return  FEObjectsTemplate<TexGrp, TextureGroupLess>::addObject(object);
    }
    size_t  FETextureSys::addObjects(const TexGrps& objects)
    {
        size_t  added   =   0;
        for (auto& var : objects)
            added  +=   addObject(var);
        return  added;
    }
    size_t  FETextureSys::removeObject(const TexGrp& object)
    {
        if (object == nullptr)
            return  0;
        /// 分组消失后其成员纹理的索引全部失效: 清掉该桶该键下的反向索引并同步计数
        const   GroupRef    ref =   {object->type(),object->key().value()};
        for (auto itr = _texRefs.begin(); itr != _texRefs.end(); )
        {
            if (itr->second._type == ref._type && itr->second._key == ref._key)
            {
                itr =   _texRefs.erase(itr);
                if (_textureCount > 0)
                    --_textureCount;
            }
            else
                ++itr;
        }
        return  FEObjectsTemplate<TexGrp, TextureGroupLess>::removeObject(object);
    }
    void    FETextureSys::clearObjects()
    {
        _texRefs.clear();
        _textureCount   =   0;
        FEObjectsTemplate<TexGrp, TextureGroupLess>::clearObjects();
    }
    void    FETextureSys::onAddObject(TexGrp object)
    {
        UNUSED(object);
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
                TexGrp grp =   groupByValue(itr->second._type,itr->second._key);
                if (grp != nullptr)
                    *index  =   grp->indexOf(texture.get());
            }
            return  0;
        }
        const   FETextureKey    key     =   FETextureKey::from(*texture);
        if (!key.valid())
        {
            ++_rejected;
            return  0;
        }
        /// 先定类型桶, 再在桶内按键分组
        const   FETextureType   type    =   textureTypeOf(*texture);
        TexGrp grp =   group(type,key);
        if (grp == nullptr)
        {
            grp =   new FETextureGroup(_ctx,type,key);
            if (addObject(grp) == 0)
            {
                /// 理论上不会走到这里(键此前不存在); 兜底重新取一次
                grp =   group(type,key);
                if (grp == nullptr)
                    return  0;
            }
        }
        /// 组内按 uuid 排序, 下标由容器决定, 管理器不再维护槽位号
        if (grp->addObject(texture) == 0)
            return  0;
        _texRefs[texture.get()] =   {type,key.value()};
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
        const   GroupRef    ref         =   itr->second;
        TexGrp     grp         =   groupByValue(ref._type,ref._key);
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
        TexGrp grp =   groupByValue(itr->second._type,itr->second._key);
        if (grp == nullptr)
            return  nullptr;
        return  grp->textureAt(grp->indexOf(texture));
    }
    TexGrp FETextureSys::group(FETextureType type,const FETextureKey& key) const
    {
        if (!key.valid())
            return  nullptr;
        return  groupByValue(type,key.value());
    }
    TexGrp FETextureSys::group(  FEFormat   format
                                ,uint32     width
                                ,uint32     height
                                ,uint32     mips
                                ,uint32     layers
                                ,bool       cube
                                ,bool       volume) const
    {
        /// 类型由创建参数决定: cube 单独一桶, 3D 一桶, 其余归 2D
        const   FETextureType   type    =   cube ? TEX_CUBE : (volume ? TEX_3D : TEX_2D);
        return  group(type,FETextureKey::from(format,width,height,mips,layers,cube,volume));
    }
    TexGrps    FETextureSys::groups(FETextureType type) const
    {
        TexGrps    result;
        auto    first   =   std::lower_bound(_objects.begin(),_objects.end(),type
            ,[](const TexGrp& grp,FETextureType value)
            {
                return  grp->type() < value;
            });
        for (auto itr = first; itr != _objects.end() && (*itr)->type() == type; ++itr)
            result.push_back(*itr);
        return  result;
    }
    uint32  FETextureSys::groupCount(FETextureType type) const
    {
        return  uint32(groups(type).size());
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
        TexGrps    empties;
        for (auto& var : _objects)
        {
            if (var != nullptr && var->liveCount() == 0)
                empties.push_back(var);
        }
        for (auto& var : empties)
            removeObject(var);
        /// 2. 收缩容量
        _objects.shrink_to_fit();
        if (_texRefs.bucket_count() > uint32(_textureCount > 0 ? _textureCount : 1) * 4 + 64)
            _texRefs.rehash(size_t(_textureCount > 0 ? _textureCount : 1));
    }

    FETextureTable::FETextureTable(FEContext& ctx)
        :_ctx(ctx)
    {}
    FETextureTable::~FETextureTable()
    {
        clear();
    }
    TexIndexs   FETextureTable::ensureBucket(FETextureType type)
    {
        Bucket& bucket  =   _buckets[type];
        if (!bucket._arrays.empty())
            return  bucket._arrays.back();
        if (!_ctx.hasDevice() || !_ctx.device().supportTextureIndex())
            return  nullptr;
        /// 本轮每类型桶只建单段:容量取设备硬上限,多段数组需同步改 shader 多 set/binding
        uint32  capacity    =   _ctx.device().textureIndexArrayLimit();
        TexIndexs   array   =   _ctx.device().createTextureIndexArray(capacity);
        if (array == nullptr)
            return  nullptr;
        bucket._arrays.push_back(array);
        return  array;
    }
    TexsSlot    FETextureTable::acquire(const TexPtr& texture)
    {
        if (texture == nullptr || !_ctx.hasDevice())
            return  TexsSlot{};
        /// 取一份非 const 引用:订阅纹理重建通知需要可写的 notify()
        TexPtr  tex =   texture;
        LockGuard    lock(_mutex);
        auto    itr =   _lookup.find(tex.get());
        if (itr != _lookup.end())
        {
            auto    entry   =   _entries.find(itr->second._slot);
            if (entry != _entries.end())
            {
                ++ entry->second._refs;
                return  itr->second;
            }
        }
        /// 上层按纹理类型桶取当前数组并由数组自身分配槽位;后端不支持时返回空句柄
        const   FETextureType   type    =   textureTypeOf(*tex);
        TexIndexs   array   =   ensureBucket(type);
        if (array == nullptr)
            return  TexsSlot{};
        const   uint32  slot    =   array->alloc();
        if (slot == 0)
            return  TexsSlot{};
        /// 槽位写入目标纹理(数组对象内部持锁,不与本索引表锁互斥)
        if (!array->write(slot,tex))
        {
            array->free(slot);
            return  TexsSlot{};
        }
        TexsSlot    handle;
        handle._texIndexs   =   array;
        handle._slot        =   uint16_t(slot);
        Entry   item;
        item._slot      =   handle;
        item._texture   =   texture;
        item._refs      =   1;
        _entries[slot]  =   item;
        _lookup[texture.get()]  =   handle;
        /// 纹理 GPU 视图重建(如上传完成重建 imageView)后重写该槽位的描述符,
        /// 否则描述符仍指向已被销毁的旧视图
        tex->notify()       +=  {this,[this,handle](Object sender)
        {
            if (sender == nullptr || handle._texIndexs == nullptr)
                return;
            LockGuard    lock(_mutex);
            auto    itr =   _entries.find(handle._slot);
            if (itr == _entries.end() || itr->second._texture == nullptr)
                return;
            if (!_ctx.hasDevice())
                return;
            handle._texIndexs->write(handle._slot,itr->second._texture);
        }};
        return  handle;
    }
    bool    FETextureTable::release(const TexsSlot& slot)
    {
        if (slot._texIndexs == nullptr || slot._slot == 0)
            return  false;
        LockGuard    lock(_mutex);
        auto    itr =   _entries.find(slot._slot);
        if (itr == _entries.end())
            return  false;
        if (itr->second._refs > 0)
            -- itr->second._refs;
        if (itr->second._refs > 0)
            return  true;
        /// 最后一个引用归零: 注销重建通知并把槽位归还数组自身的空闲链
        if (itr->second._texture != nullptr)
        {
            itr->second._texture->notify()  -=  this;
            _lookup.erase(itr->second._texture.get());
        }
        _entries.erase(itr);
        slot._texIndexs->free(slot._slot);
        return  true;
    }
    TexIndexs   FETextureTable::arrayOf(FETextureType type) const
    {
        const   Bucket& bucket  =   _buckets[type];
        if (bucket._arrays.empty())
            return  nullptr;
        return  bucket._arrays.back();
    }
    void    FETextureTable::clear()
    {
        LockGuard    lock(_mutex);
        for (auto& pair : _entries)
        {
            if (pair.second._texture != nullptr)
                pair.second._texture->notify()  -=  this;
        }
        _entries.clear();
        _lookup.clear();
        /// 类型桶数组整体释放:槽位不再复用,设备侧描述符集随数组析构回收
        for (auto& bucket : _buckets)
        {
            bucket._arrays.clear();
        }
    }
}
