#pragma     once
#include    "../FEBuffer.hpp"
#include    "RSObject.h"
#include    "FEGraphicEnums.h"
namespace   FE
{
    /// <summary>
    /// GPU 缓冲抽象基类,统一管理顶点/索引/统一/存储等各类缓冲
    /// </summary>
    class   FE_API  FEGPUBuffer :public RSObject
    {
    public:
        /// <summary>
        /// 缓冲创建参数
        /// </summary>
        struct  CreateInfo
        {
            uint64          _length     =   0;              ///< 缓冲长度(字节)
            MemoryUsages    _memUsages  =   DEVICE_DEFAULT_BIT;     ///< 内存使用类型
            BufferUsages    _bufUsages  =   TRANSFER_DST_BIT | TRANSFER_SRC_BIT ;   ///< 缓冲用途位
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="usage">缓冲主用途</param>
        FEGPUBuffer(FEContext& ctx,BufferUsages usage= BufferUsage::VERTEX_BUFFER_BIT)
            :RSObject(ctx)
            ,_bufferUsage(usage)
        {}

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源缓冲</param>
        FEGPUBuffer(const FEGPUBuffer& other)
            :RSObject(other)
        {
            _cInfo          =   other._cInfo;
            _bufferUsage    =   other._bufferUsage;
        }
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGPUBuffer()
        {}
    public:
        /// <summary>
        /// 获取缓冲创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }

        /// <summary>
        /// 创建缓冲
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& info)  =   0;
        /// <summary>
        /// 更新缓冲数据
        /// </summary>
        /// <param name="data">源数据指针</param>
        /// <param name="length">数据长度(字节)</param>
        /// <param name="offset">目标偏移</param>
        /// <returns>是否更新成功</returns>
        virtual bool    update(const void* data,uint64 length,uint64 offset)  =   0;
        /// <summary>
        /// 调整缓冲长度
        /// </summary>
        /// <param name="length">新的长度(字节)</param>
        /// <returns>是否调整成功</returns>
        virtual bool    resize(uint64 length)   =   0;
        /// <summary>
        /// 锁定缓冲以获得 CPU 可写指针
        /// </summary>
        /// <param name="length">锁定长度(字节)</param>
        /// <param name="offset">锁定起始偏移</param>
        /// <returns>映射到的主机内存指针</returns>
        virtual void*   lock(uint64 length,uint64 offset)   =   0;
        /// <summary>
        /// 刷新锁定区间数据到 GPU
        /// </summary>
        /// <param name="length">刷新长度(字节)</param>
        /// <param name="offset">刷新起始偏移</param>
        /// <returns>是否刷新成功</returns>
        virtual bool    flush(uint64 length,uint64 offset)  =   0;
        /// <summary>
        /// 解锁缓冲
        /// </summary>
        virtual void    unlock()    =   0;
        /// <summary>
        /// 模板方法，方便使用
        /// </summary>
        /// <typeparam name="TValue">视图数据类型</typeparam>
        /// <param name="length">锁定长度(字节)</param>
        /// <param name="offset">锁定起始偏移</param>
        /// <returns>按 TValue 解释的内存指针</returns>
        template<typename TValue>
        inline  TValue* lockAs(uint64 length,uint64 offset)
        {
            return  (TValue*)lock(length,offset);
        }
        /// <summary>
        /// 获取主用途
        /// </summary>
        /// <returns>缓冲主用途</returns>
        inline  auto    bufferUsage() const
        {
            return  _bufferUsage;
        }

    protected:
        CreateInfo      _cInfo;         ///< 缓冲创建参数
        /// <summary>
        /// 缓冲区主要用途
        /// </summary>
        BufferUsages    _bufferUsage;
    };

    /// <summary>
    /// GPU 缓冲智能指针别名
    /// </summary>
    using   GPUBuffer   =   SharedPtr<FEGPUBuffer>;

    /// <summary>
    /// 顶点缓冲别名
    /// </summary>
    using   VBO         =   GPUBuffer;
    /// <summary>
    /// 索引缓冲别名
    /// </summary>
    using   IBO         =   GPUBuffer;
    /// <summary>
    /// 统一缓冲别名
    /// </summary>
    using   UBO         =   GPUBuffer;
    /// <summary>
    /// 间接绘制缓冲别名
    /// </summary>
    using   ITO         =   GPUBuffer;
    /// <summary>
    /// 存储缓冲别名
    /// </summary>
    using   SBO         =   GPUBuffer;

    /// <summary>
    /// 顶点缓冲列表
    /// </summary>
    using   VBOs        =   std::vector<VBO>;
    /// <summary>
    /// 索引缓冲列表
    /// </summary>
    using   IBOs        =   std::vector<IBO>;
    /// <summary>
    /// 统一缓冲列表
    /// </summary>
    using   UBOs        =   std::vector<UBO>;
    /// <summary>
    /// 间接绘制缓冲列表
    /// </summary>
    using   ITOs        =   std::vector<ITO>;
    /// <summary>
    /// 存储缓冲列表
    /// </summary>
    using   SBOs        =   std::vector<SBO>;
}
