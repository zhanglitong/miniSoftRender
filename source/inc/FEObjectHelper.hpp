#pragma     once

#include    "FEObject.h"
#include    "FEReaderHelper.hpp"
#include    "FEWriterHelper.hpp"
#include    "FEContext.hpp"

namespace   FE
{
    /// <summary>
    /// 对象辅助工具: 提供对象容器深拷贝与序列化标准创建/读取流程
    /// </summary>
    class   FEObjectHelper
    {
    public:
        /// <summary>
        /// 深拷贝对象容器: 逐个克隆元素并按 T 类型过滤
        /// </summary>
        /// <typeparam name="T">容器元素的对象类型</typeparam>
        /// <param name="others">源对象容器</param>
        /// <returns>克隆后的新容器(无法转换为 T 的元素被跳过)</returns>
        template<typename T>
        static  FEVector<SharedPtr<T>>      clone(const FEVector<SharedPtr<T>>& others)
        {
            FEVector<SharedPtr<T>>  result;
            result.reserve(others.size());
            for (auto& var : others)
            {
                auto            object  =   var->clone();
                if (object == nullptr)
                    continue;
                SharedPtr<T>    refObj  =   object->template as<T>();
                if (refObj == nullptr)
                    continue;
                result.emplace_back(refObj);
            }
            return  result;
        }

        /// <summary>
        /// 深拷贝标准 vector 容器: 逐个克隆元素并按 T 类型过滤
        /// </summary>
        /// <typeparam name="T">容器元素的对象类型</typeparam>
        /// <param name="others">源对象容器</param>
        /// <returns>克隆后的新容器(无法转换为 T 的元素被跳过)</returns>
        template<typename T>
        static  std::vector<SharedPtr<T>>   clone(const std::vector<SharedPtr<T>>& others)
        {
            std::vector<SharedPtr<T>>   result;
            result.reserve(others.size());
            for (auto& var : others)
            {
                auto            object  =   var->clone();
                if (object == nullptr)
                    continue;
                SharedPtr<T>    refObj  =   object->template as<T>();
                if (refObj == nullptr)
                    continue;
                result.emplace_back(refObj);
            }
            return  result;
        }
        /// <summary>
        /// 标准对象读取流程
        /// </summary>
        /// <param name="_ctx">应用上下文</param>
        /// <param name="reader">数据读取器</param>
        /// <param name="version">版本号输出</param>
        /// <param name="xctx">序列化上下文, 缓存上一次的类 ID 与构建器</param>
        /// <returns>读取到的对象, 失败返回 nullptr</returns>
        static  Object  readObject(FEContext& _ctx,FEReader& reader,uint& version,FESerializeCtx& xctx)
        {
            FEReaderHelper  helper(reader);
            FEChunkInf      infor       =   {};
            CLSId           clsId;
            const auto      nCur        =   reader.tell();
            Object          result      =   nullptr;
            /// 文本格式: 没有块头与块长, 对象节点由 beginTag 定位
            if (!reader.isBinary())
            {
                FEReader::HTag  handle  =   reader.beginTag(FEWriter::Tag{nullptr,"object","object",FEWriter::Tag::DD_ATTR});
                if (handle == nullptr)
                    return  nullptr;
                /// 文本格式不使用类映射表, 对象节点直接记录完整 classId
                reader.read(clsId, FEWriter::Tag{handle,"clsid","uuid",FEWriter::Tag::DD_ATTR});
                if (clsId == FEUuid::zero())
                {
                    LOG_ERR("readObject/xml object without clsid at %zu",nCur);
                    reader.endTag(handle);
                    return  nullptr;
                }
                if (clsId == xctx.preCLSId)
                    result  =   createObject(_ctx,clsId,&xctx.preCreator,nullptr);
                else
                {
                    xctx.preCLSId   =   clsId;
                    result          =   createObject(_ctx,clsId,nullptr,&xctx.preCreator);
                }
                if (result != nullptr)
                    result->deserialize(reader,version,xctx);
                reader.endTag(handle);
                return  result;
            }
            do
            {
                if(reader.read(infor)  !=  sizeof(infor))
                {
                    LOG_ERR("readObject/chunk header truncated at %zu",nCur);
                    break;
                }
                /// classId 可能是完整 UUID 或映射表索引,按块头标识还原
                uint64  nClassBytes =   sizeof(CLSId);
                if (infor._isClassIndex == 0)
                {
                    if(reader.read(clsId)  !=  sizeof(clsId))
                    {
                        LOG_ERR("readObject/chunk class id truncated at %zu",nCur);
                        break;
                    }
                }
                else
                {
                    nClassBytes =   (infor._isClassIndex == 1) ? 1 : ((infor._isClassIndex == 2) ? 2 : 4);
                    clsId       =   xctx.classIdOf(FESerializeCtx::readIndex(reader,infor._isClassIndex));
                    if (clsId == FEUuid::zero())
                    {
                        /// classId 缺失属于可恢复的坏块:按块长跳过并继续解析后续块,只记警告
                        LOG_WAR("readObject/class index out of table at %zu,skip chunk",nCur);
                        reader.skip(int64(infor._length - sizeof(infor) - nClassBytes));
                        break;
                    }
                }
                /// 相同,直接使用构建器
                if (clsId == xctx.preCLSId)
                {
                    result  =   createObject(_ctx,clsId,&xctx.preCreator,nullptr);
                }
                /// 不同,更新构建器
                else
                {
                    xctx.preCLSId   =   clsId;
                    result          =   createObject(_ctx,clsId,nullptr,&xctx.preCreator);
                }
                if (result == nullptr)
                {
                    LOG_ERR("readObject/failed to create object %s at %zu,skip chunk", clsId.toString().c_str(),nCur);
                    /// 块长度由写入端回填,按块长跳过剩余内容
                    reader.skip(int64(infor._length - sizeof(infor) - nClassBytes));
                    break;
                }
                /// 序列化的时候要从块的开始读取，所以要跳回块的开始
                reader.seek(nCur);
                /// 读取,版本号由反序列化统一写回初始版本
                result->deserialize(reader,version,xctx);

            } while (false);
            return  result;
        }
        /// <summary>
        /// 创建对象
        /// </summary>
        /// <param name="_ctx">应用上下文</param>
        /// <param name="clsId">类型Id</param>
        /// <param name="pIn">输入构建器</param>
        /// <param name="pOut">输出构建器</param>
        /// <returns>创建出的对象, 失败返回 nullptr</returns>
        static  Object  createObject(FEContext& _ctx,const CLSId& clsId,FECreator* pIn  = nullptr,FECreator* pOut = nullptr)
        {
            FECreator*  pCreator    =   nullptr;
            if (pIn)
                pCreator    =   pIn;
            else
                pCreator    =   FEContext::creators().isExist(clsId);
            if(pOut)
                *pOut   =   (pCreator !=nullptr) ? *pCreator : FECreator();

            if (pCreator == nullptr)
            {
                auto    name    =   clsId.toString();
                LOG_ERR("_ctx.objectCreator().isExist(%s) return nullptr",name.c_str());
                return  nullptr;
            }

            Object  result  =   (*pCreator)(_ctx,{});
            if (result == nullptr)
            {
                auto    name    =   clsId.toString();
                LOG_ERR("(*pCreator)(_ctx,{}) return nullptr for %s",name.c_str());
                return  nullptr;
            }
            return  result;
        }
    };

}

