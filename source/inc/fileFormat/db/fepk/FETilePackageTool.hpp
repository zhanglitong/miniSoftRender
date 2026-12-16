#pragma     once
#include    <thread>
#include    <atomic>
#include    <memory>

#include    "FETilePackage.hpp"
#include    "../../../FECountSemaphore.hpp"
#include    "../../../FETask.hpp"
#include    "../../../FETaskMgr.hpp"


namespace   FE
{
    class   FEContext;

    /// <summary>
    /// 瓦片包工具:在 FETilePackage 的基础上提供线程化的打包/解包流程
    /// 移植自 FastEarth FETilePackageTool;
    /// 线程与任务系统改用本引擎的 std::thread + FETaskMgr
    /// </summary>
    class   FE_API  FETilePackageTool :public FETilePackage
    {
    public:
        using   ArrayInt    =   std::vector<int>;
    public:
        /// <summary>
        /// 单个瓦片处理通知
        /// </summary>
        using   PackEvent   =   std::function<void(FETilePackageTool*,const int3&)>;
        /// <summary>
        /// 解包通知(附带消息文本)
        /// </summary>
        using   UNPackEvent =   std::function<void(FETilePackageTool*,const int3&,const char*)>;
    public:
        /// <summary>
        /// 工具状态基类
        /// </summary>
        class   CTXState
        {
        public:
            /// <summary>
            /// 构造状态基类
            /// </summary>
            CTXState()
            {}
            /// <summary>
            /// 析构状态基类
            /// </summary>
            virtual ~CTXState()
            {}
        };

        using   StatePtr    =   std::shared_ptr<CTXState>;

        /// <summary>
        /// 打包/解包上下文
        /// </summary>
        class   CTXStatePack :public CTXState
        {
        public:
            /// <summary>
            /// 本次要处理的级别列表
            /// </summary>
            ArrayUint   _levs;
            /// <summary>
            /// 瓦片文件扩展名
            /// </summary>
            char        _ext[32];
            /// <summary>
            /// 瓦片文件所在/输出路径
            /// </summary>
            char        _path[FE_PATH_LENGTH];
            /// <summary>
            /// 当前处理的瓦片编号
            /// </summary>
            int3        _curTile;
            /// <summary>
            /// 当数据第一次下载完成后,有可能有失败的,需要多次下载,
            /// 该变量记录遍历的次数,当该次数 &lt;= 0 则不再遍历
            /// </summary>
            int         _checkerCnt;
            /// <summary>
            /// 下载是否已经完成
            /// </summary>
            bool        _downloadFinished;
        public:
            /// <summary>
            /// 构造打包/解包上下文
            /// </summary>
            CTXStatePack()
            {
                _downloadFinished   =   false;
                reset();
            }
            /// <summary>
            /// 重置当前瓦片与重试次数
            /// </summary>
            void    reset()
            {
                _curTile    =   int3(0,0,0);
                _checkerCnt =   3;
            }
        };

        /// <summary>
        /// 打包任务:携带瓦片编号、读取路径与结果缓冲区
        /// </summary>
        class   TileTask :public FE::FETask
        {
        public:
            /// <summary>
            /// 瓦片文件路径
            /// </summary>
            char                _path[FE_PATH_LENGTH];
            /// <summary>
            /// 要处理的瓦片编号
            /// </summary>
            int3                _tileId;
            /// <summary>
            /// 所属的工具对象
            /// </summary>
            FETilePackageTool*  _this;
            /// <summary>
            /// 瓦片数据缓冲区
            /// </summary>
            ArrayByte           _buffer;
            /// <summary>
            /// 处理结果
            /// </summary>
            int                 _result;
        public:
            /// <summary>
            /// 构造瓦片任务
            /// </summary>
            /// <param name="ctx">引擎上下文</param>
            TileTask(FEContext& ctx)
                :FE::FETask(ctx)
                ,_this(nullptr)
                ,_result(0)
            {
            }
        };
    public:
        /// <summary>
        /// 工具运行状态位
        /// </summary>
        enum
        {
            /// 未启动
            ST_NONE     =   1 << 0,
            /// 等待中
            ST_WAITING  =   1 << 1,
            /// 已停止
            ST_STOP     =   1 << 2,
            /// 运行中
            ST_RUN      =   1 << 3,
            /// 已暂停
            ST_PAUSE    =   1 << 4,
        };
    protected:
        /// <summary>
        /// 当前状态 @ST_xxx:工作线程与调用线程都会读写,使用原子变量
        /// </summary>
        std::atomic<uint>   _state;
        /// <summary>
        /// 打包/解包工作线程
        /// </summary>
        std::thread     _thread;
        /// <summary>
        /// 并发槽位信号量:等待可用的处理槽位
        /// </summary>
        FECountSemaphore    _pauseSem;
        /// <summary>
        /// 当前处理上下文
        /// </summary>
        StatePtr        _statePtr;
        /// <summary>
        /// true 打包,false 解包
        /// </summary>
        bool            _bPack;
        /// <summary>
        /// 工作线程数量(打包为并发任务数,解包为 1)
        /// </summary>
        size_t          _threadNumber;
        /// <summary>
        /// 引擎上下文,用于创建任务对象
        /// </summary>
        FEContext*      _ctx;
    public:
        /// <summary>
        /// 检测级别:非 0 时只处理不超过该级别的数据
        /// </summary>
        int             _checkLev;
        /// <summary>
        /// 整个流程完成信号:wait 返回时表示所有任务已处理完成并写入文件
        /// </summary>
        FECountSemaphore    _finished;
    public:
        /// <summary>
        /// 并行任务管理器(打包时使用)
        /// </summary>
        TaskMgr         _taskMgr;
        /// <summary>
        /// 打包通知,每一个瓦片都通知(工作线程回调,不要在其中直接操作 UI)
        /// </summary>
        PackEvent       _packEvt;
        /// <summary>
        /// 打包停止或者完成通知(工作线程回调)
        /// </summary>
        PackEvent       _packFinish;
        /// <summary>
        /// 解包通知,每一个瓦片都通知(调用线程回调)
        /// </summary>
        UNPackEvent     _unPackEvt;
        /// <summary>
        /// 解包停止或者完成通知
        /// </summary>
        UNPackEvent     _unPackFinish;
        /// <summary>
        /// 每次任务请求下载请求的最大次数,超过则停止
        /// 主要目的是避免下载过程中远程服务器侦测到异常下载
        /// </summary>
        int             _maxTimes;
    public:
        /// <summary>
        /// 构造瓦片包工具
        /// </summary>
        /// <param name="ctx">引擎上下文,用于创建任务对象</param>
        explicit    FETilePackageTool(FEContext& ctx);
        /// <summary>
        /// 析构瓦片包工具
        /// </summary>
        virtual     ~FETilePackageTool();
        /// <summary>
        /// 获取状态
        /// </summary>
        /// <returns>当前状态位 @ST_xxx</returns>
        uint    status() const
        {
            return  _state.load();
        }
        /// <summary>
        /// 设置最大请求次数
        /// </summary>
        /// <param name="times">最大请求次数</param>
        void    setMaxTimes(int times)
        {
            _maxTimes   =   times;
        }
        /// <summary>
        /// 获取当前上下文
        /// </summary>
        /// <returns>当前上下文的共享指针</returns>
        StatePtr    statePtr() const
        {
            return  _statePtr;
        }
        /// <summary>
        /// 设置当前上下文
        /// </summary>
        /// <param name="state">新的上下文</param>
        void        setState(const StatePtr& state)
        {
            _statePtr   =   state;
        }
        /// <summary>
        /// 启动线程执行打包任务
        /// </summary>
        /// <param name="destFile">目标 fepk 文件全路径</param>
        /// <param name="srcPath">瓦片源目录</param>
        /// <param name="ext">瓦片扩展名</param>
        /// <param name="stats">起始瓦片编号</param>
        /// <param name="nThread">并行任务数</param>
        /// <returns>true 表示打包线程启动成功</returns>
        bool    startThreadForPack(const char* destFile,const char* srcPath,const char* ext,const int3* stats,size_t nThread = 1);
        /// <summary>
        /// 不启动线程执行任务,即将给定的文件解压成单独的瓦片
        /// </summary>
        /// <param name="destFile">被处理的 fepk 文件全路径</param>
        /// <param name="srcPath">输出路径</param>
        /// <param name="ext">输出的文件扩展名</param>
        /// <param name="stats">状态,从哪一级的哪一个瓦片开始</param>
        /// <returns>true 表示解包成功</returns>
        bool    unPackStart(const char* destFile,const char* srcPath,const char* ext,const int3* stats);
        /// <summary>
        /// 不启动线程执行任务,即将给定的文件解压成单独的瓦片
        /// </summary>
        /// <param name="destFile">被处理的 fepk 文件全路径</param>
        /// <param name="srcPath">输出路径</param>
        /// <param name="ext">输出的文件扩展名</param>
        /// <param name="lev">导出哪些级别的瓦片</param>
        /// <param name="stats">状态,从哪一级的哪一个瓦片开始</param>
        /// <returns>true 表示解包成功</returns>
        bool    unPackStart(const char* destFile,const char* srcPath,const char* ext,const ArrayUint& lev,const int3* stats);
        /// <summary>
        /// 设置成等待状态
        /// </summary>
        void    queue()
        {
            _state  =   ST_WAITING;
        }
        /// <summary>
        /// 启动线程执行任务
        /// </summary>
        /// <param name="bPack">true 打包,false 解包</param>
        /// <param name="nThread">线程数量</param>
        /// <returns>true 表示启动成功</returns>
        virtual bool    start(bool bPack,size_t nThread = 1);
        /// <summary>
        /// 暂停
        /// </summary>
        /// <returns>true 表示暂停成功</returns>
        virtual bool    pause();
        /// <summary>
        /// 停止
        /// </summary>
        /// <returns>true 表示停止成功</returns>
        virtual bool    stop();
    protected:
        /// <summary>
        /// 执行打包任务
        /// </summary>
        /// <returns>true 表示流程正常结束</returns>
        bool    packProcess();
        /// <summary>
        /// 执行解包任务
        /// </summary>
        /// <returns>true 表示流程正常结束</returns>
        bool    unpackProcess();
        /// <summary>
        /// 执行任务函数(工作线程)
        /// </summary>
        /// <param name="task">要执行的任务对象</param>
        /// <returns>true 表示任务执行成功</returns>
        virtual bool    onTask(FE::FETask* task);
        /// <summary>
        /// 任务完成通知(工作线程)
        /// </summary>
        /// <param name="task">已完成的任务对象</param>
        /// <returns>true 表示处理成功</returns>
        virtual bool    onFinish(FE::FETask* task);
    };

    using   PackageToolPtr  =   FERef<FETilePackageTool>;
}
