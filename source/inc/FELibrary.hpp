#pragma     once

#include    <string>
#include    "FEDefine.h"

namespace   FE
{
    /// <summary>
    /// 动态库加载器:Windows(package)/POSIX(dlopen)差异全部封装在 FELibrary.cpp,
    /// 头文件不包含任何平台头文件。
    /// 注意析构函数不会卸载,必须手动调用 unload 释放
    /// </summary>
    class   FE_API  FELibrary
    {
    public:
        /// <summary>
        /// 构造未加载状态的库对象
        /// </summary>
        FELibrary();
        /// <summary>
        /// 析构函数:不卸载已加载的库,需在销毁前手动调用 unload
        /// </summary>
        ~FELibrary();

        /// <summary>
        /// 禁止拷贝构造,库句柄不可复制
        /// </summary>
        FELibrary(const FELibrary&) = delete;
        /// <summary>
        /// 禁止拷贝赋值,库句柄不可复制
        /// </summary>
        FELibrary& operator=(const FELibrary&) = delete;
    public:
        /// <summary>
        /// 获取已加载库的路径
        /// </summary>
        inline  const   char*   path() const
        {
            return  _path.c_str();
        }
        /// <summary>
        /// 获取平台句柄(HMODULE / dlopen 返回的 void*)
        /// </summary>
        inline  void*   handle() const
        {
            return  _location;
        }
        /// <summary>
        /// 判断是否已经加载
        /// </summary>
        inline  bool    isLoad() const
        {
            return  _location != nullptr;
        }
        /// <summary>
        /// 加载库(会先卸载已加载的库)
        /// </summary>
        /// <param name="path">库文件路径</param>
        /// <returns>是否加载成功</returns>
        bool    load(const char* path);
        /// <summary>
        /// 卸载库
        /// </summary>
        /// <returns>是否卸载成功</returns>
        bool    unload();
        /// <summary>
        /// 获取导出函数地址
        /// </summary>
        /// <param name="funName">函数名</param>
        /// <returns>函数地址;未加载或不存在时返回 nullptr</returns>
        void*   getFunction(const char* funName) const;
    private:
        /// <summary>
        /// 已加载库的路径
        /// </summary>
        std::string _path;
        /// <summary>
        /// 平台句柄(HMODULE / dlopen 句柄),nullptr 表示未加载
        /// </summary>
        void*       _location   =   nullptr;
    };
}
