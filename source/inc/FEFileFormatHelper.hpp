#pragma     once
#include    "FEStreamReader.hpp"
#include    "FEStreamWriter.hpp"
#include    "FEObjectHelper.hpp"
#include    "FEFileFormatRegistry.hpp"

namespace   FE
{
    /// <summary>
    /// 文件格式辅助入口:按格式或扩展名查询注册表,
    /// 反射创建读取器/写入器并绑定输入输出参数,供加载/保存流程统一调用
    /// </summary>
    class   FEFileFormatHelper
    {
    public:
        using   Reader  =   SharedPtr<FEStreamReader>;
        using   Writer  =   SharedPtr<FEStreamWriter>;
    public:
        /// <summary>
        /// 创建任务
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        /// <param name="files">待读取的文件路径列表</param>
        /// <param name="fmt">指定格式,无效时按首个文件的扩展名推断</param>
        /// <returns>已绑定文件的读取器,失败返回 nullptr</returns>
        static  Reader  make(FEContext& ctx,const Strings& files,const Format& fmt = {})
        {
            namespace fs = std::filesystem;

            if (files.empty())
                return  nullptr;
            /// <summary>
            /// 1. 使用参数的格式
            /// </summary>
            Format  fmtIn   =   fmt;
            /// 2. 如果不可用，则根据扩展名获取
            if (!fmtIn.isValid())
            {
                fs::path    stdFile(files.front());
                auto        ext     =   stdFile.extension().string();
                strcpy(fmtIn.ext(),ext.c_str());
            }
            /// 3. 根据格式获取加载器
            auto        reader   =   queryReader(ctx,fmtIn);
            /// 4. 没有获取到
            if (reader == nullptr)
                return  nullptr;
            /// 5. 获取到了
            reader->setParam(TBReadFiles,files);
            return  reader.get();
        }
        /// <summary>
        /// 创建任务
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        /// <param name="buffers">待读取的内存缓冲列表</param>
        /// <param name="fmt">指定格式,用于查询内存读取器</param>
        /// <returns>已绑定缓冲的读取器,失败返回 nullptr</returns>
        static  Reader  make(FEContext& ctx,const Buffers& buffers,const Format& fmt)
        {
            if (buffers.empty())
                return  nullptr;
            /// 1. 根据格式获取加载器
            auto    reader  =   queryReader(ctx,fmt);
            /// 2. 没有获取到
            if (reader == nullptr)
                return  nullptr;
            /// 3. 获取到了
            reader->setParam(TBReadBuffers,buffers);
            return  reader;
        }
        /// <summary>
        /// 获取加载器
        /// </summary>
        /// <param name="_ctx">所属上下文(注册表数据存放在其中)</param>
        /// <param name="fmt">目标格式,按 toString() 查询并以模式位校验兼容性</param>
        /// <returns>新建的读取器,未注册/模式不兼容/创建失败均返回 nullptr</returns>
        static  Reader  queryReader(FEContext& _ctx,const Format& fmt)
        {
            const auto  key =   fmt.toString();
            Format  fFmt;
            FEFileFormatRegistry    formats(_ctx);
            if (!formats.queryReader(key,fFmt))
            {
                LOG_INF("formats.queryReader(%s) return false",key.c_str());
                return  nullptr;
            }
            /// 检测模式是否兼容,例如插件支持文件模式，不支持内存模式
            /// 但输入的是内存模式
            if (!fFmt._mode.containFlag(fmt._mode.data()))
            {
                LOG_INF("fFmt._mode.containFlag(%d) return false",fmt._mode.data());
                return  nullptr;
            }
            auto    result  =   FEObjectHelper::createObject(_ctx,fFmt.loaderId());
            if (result == nullptr)
                return  nullptr;
            auto    reader  =   result->cast<FEStreamReader>();
            if (reader == nullptr)
            {
                LOG_INF("result->cast<FEStreamReader>() return nullptr");
                return  nullptr;
            }
            return  reader;
        }
    public:
        /// <summary>
        /// 创建任务
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        /// <param name="file">输出文件路径</param>
        /// <param name="fmt">指定格式,无效时按文件扩展名推断</param>
        /// <returns>已绑定文件的写入器,失败返回 nullptr</returns>
        static  Writer  make(FEContext& ctx,const String& file,const Format& fmt = {})
        {
            namespace fs = std::filesystem;

            if (file.empty())
                return  nullptr;
            /// <summary>
            /// 1. 使用参数的格式
            /// </summary>
            Format  fmtIn   =   fmt;
            /// 2. 如果不可用，则根据扩展名获取
            if (!fmtIn.isValid())
            {
                fs::path    stdFile(file);
                auto        ext     =   stdFile.extension().string();
                strcpy(fmtIn.ext(),ext.c_str());
            }
            /// 3. 根据格式获取加载器
            auto    writer   =   queryWriter(ctx,fmtIn);
            /// 4. 没有获取到
            if (writer == nullptr)
                return  nullptr;
            /// 5. 获取到了
            writer->setParam(TBWriteFile,file);
            return  writer;
        }
        /// <summary>
        /// 创建任务
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        /// <param name="buffer">输出目标内存缓冲</param>
        /// <param name="fmt">指定格式,用于查询内存写入器</param>
        /// <returns>已绑定缓冲的写入器,失败返回 nullptr</returns>
        static  Writer  make(FEContext& ctx,const Buffer& buffer,const Format& fmt)
        {
            if (buffer == nullptr)
                return  nullptr;
            /// 1. 根据格式获取加载器
            auto    writer   =   queryWriter(ctx,fmt);
            /// 2. 没有获取到
            if (writer == nullptr)
                return  nullptr;
            /// 3. 获取到了
            writer->setParam(TBWriteBuffer,buffer);
            return  writer;
        }
        /// <summary>
        /// 获取加载器
        /// </summary>
        /// <param name="_ctx">所属上下文(注册表数据存放在其中)</param>
        /// <param name="fmt">目标格式,按 toString() 查询并以模式位校验兼容性</param>
        /// <returns>新建的写入器,未注册/模式不兼容/创建失败均返回 nullptr</returns>
        static  Writer  queryWriter(FEContext& _ctx,const Format& fmt)
        {
            const auto  key =   fmt.toString();
            Format      fFmt;
            FEFileFormatRegistry    formats(_ctx);
            if (!formats.queryWriter(key,fFmt))
            {
                LOG_INF("formats.queryWriter(%s) return false",key.c_str());
                return  nullptr;
            }
            /// 检测模式是否兼容,例如插件支持文件模式，不支持内存模式
            /// 但输入的是内存模式
            if (!fFmt._mode.containFlag(fmt._mode.data()))
            {
                LOG_INF("fFmt._mode.containFlag(%d) return false",fmt._mode.data());
                return  nullptr;
            }
            auto    result  =   FEObjectHelper::createObject(_ctx,fFmt.loaderId());
            if (result == nullptr)
                return  nullptr;
            auto    writer  =   result->cast<FEStreamWriter>();
            if (writer == nullptr)
            {
                LOG_INF("result->cast<FEStreamWriter>() return nullptr");
                return  nullptr;
            }
            return  writer;
        }
    };
}

