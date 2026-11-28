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
                SharedPtr<T>    refObj  =   object->as<T>();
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
                SharedPtr<T>    refObj  =   object->as<T>();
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
            UNUSED(version);
            FEReaderHelper  helper(reader);
            FEChunkInf      infor       =   {};
            CLSId           clsId;
            uint            nVerison    =   0;
            const auto      nCur        =   reader.tell();
            Object          result      =   nullptr;
            do
            {
                if(reader.read(infor)  !=  sizeof(infor))
                {
                    LOG_ERR("readObject/chunk header truncated at %zu",nCur);
                    break;
                }
                if(reader.read(clsId)  !=  sizeof(clsId))
                {
                    LOG_ERR("readObject/chunk class id truncated at %zu",nCur);
                    break;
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
                    reader.skip(infor._length - sizeof(infor) - sizeof(clsId));
                    break;
                }
                /// 序列化的时候要从块的开始读取，所以要跳回块的开始
                reader.seek(nCur);
                /// 读取
                result->deserialize(reader,nVerison,xctx);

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

