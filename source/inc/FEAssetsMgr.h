#pragma     once

#include    "FEMath.hpp"
#include    <array>
#include    "FEBuffer.hpp"
#include    "FEMutex.hpp"
#include    "FEObject.h"

namespace   FE
{
    /// <summary>
    /// 数据集合管理，单例对象，用来管理系统加载的所有资源数据
    /// </summary>
    class   FE_API  FEAssetsMgr:public FEReference<Flags>
    {
    public:
        friend  class   FEContext;
    public:
        using   BufferMap   =   std::map<std::string,BufferPtr>;
        using   String      =   std::string;
    protected:
        /// <summary>
        /// 已加载缓冲区映射(名称 → 缓冲区对象)
        /// </summary>
        BufferMap   _buffers;
        /// <summary>
        /// 保护 _buffers 的互斥锁
        /// </summary>
        FEMutex     _mutex;
        /// <summary>
        /// 资源根路径,用于把绝对路径转换为相对路径
        /// </summary>
        String      _rootPath;
    protected:
        /// <summary>
        /// 受保护构造,单例对象由 FEContext 创建
        /// </summary>
       FEAssetsMgr();
    public:
        /// <summary>
        /// 设置资源的根路径，用来提取相对路径使用
        /// </summary>
        /// <param name="path">资源根路径</param>
        void        setRootPath(const String& path);
        /// <summary>
        /// 获取相对于_rootPath 相对路径，如果不是相对于_rootPath 的路径，则返回"";
        /// case 0:
        /// _rootPath = C:/xxx/asss/
        /// path      = C:/xxx/asss/data/xxxxads.jpg
        /// return  data/xxxxads.jpg
        /// case 1:
        /// _rootPath = C:/xxx/tttt/
        /// path      = C:/xxx/asss/data/xxxxads.jpg
        /// return  nullptr
        /// case 2:
        /// _rootPath = C:\xxx\tttt\
        /// path      = C:/xxx/tttt/data/xxxxads.jpg
        /// return  data/xxxxads.jpg
        /// </summary>
        /// <param name="path">待转换的绝对路径</param>
        /// <returns>相对 _rootPath 的路径;不属于该根路径时返回空串</returns>
        PCSTR       getRelPath(const char* path) const;
        /// <summary>
        /// 添加缓冲区对象到系统中
        /// </summary>
        /// <param name="name">名称，唯一标志，系统会查询，如果存在则返回false</param>
        /// <param name="buffer">内存地址</param>
        /// <param name="length">长度</param>
        /// <param name="bFree">是否由缓冲区接管并负责释放该内存</param>
        /// <returns>如果已经存在同名对象，失败，否则true</returns>
        BufferPtr   addBuffer(const char* name,const void* buffer,size_t length,bool bFree) ;
        /// <summary>
        /// 添加缓冲区对象到系统中
        /// </summary>
        /// <param name="name">名称,唯一标志</param>
        /// <param name="ptr">已创建的缓冲区对象</param>
        /// <returns>成功返回该缓冲区,重名时返回空</returns>
        BufferPtr   addBuffer(const char* name,BufferPtr ptr) ;
        /// <summary>
        /// 替换缓冲区
        /// </summary>
        /// <param name="name">要替换的缓冲区名称</param>
        /// <param name="ptr">新缓冲区对象</param>
        /// <returns>被替换掉的旧缓冲区,不存在时为空</returns>
        BufferPtr   replaceBuffer(const char* name,BufferPtr ptr) ;
        /// <summary>
        /// 根据给定名称移除缓冲区对象
        /// </summary>
        /// <param name="name">要移除的缓冲区名称</param>
        /// <returns>true 表示成功移除</returns>
        bool        removeBuffer(const char* name) ;
        /// <summary>
        /// 获取缓冲区对象
        /// </summary>
        /// <param name="name">缓冲区名称</param>
        /// <returns>对应的缓冲区对象,不存在时为空</returns>
        BufferPtr   queryBuffer(const char* name) ;
        /// <summary>
        /// 清除所有缓存区对象
        /// </summary>
        void        clearBuffer() ;
        /// <summary>
        /// 返回所有buffer
        /// </summary>
        /// <returns>缓冲区映射表引用</returns>
        inline auto&    bufferMap()
        {
            return  _buffers;
        }
        /// <summary>
        /// 返回所有buffer
        /// </summary>
        /// <returns>缓冲区映射表常量引用</returns>
        inline auto&    bufferMap() const
        {
            return  _buffers;
        }
    public:
        /// <summary>
        /// 获取单实例对象
        /// </summary>
        /// <returns>资源管理器单例引用</returns>
        static  FEAssetsMgr&    instance();
    };


    using   AssetsMgr =   SharedPtr<FEAssetsMgr>;
}


