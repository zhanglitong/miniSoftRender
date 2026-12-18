
#include    <filesystem>

#include    "../../../../inc/fileFormat/db/fepk/FETilePackageTool.hpp"
#include    "../../../../inc/fileFormat/db/fepk/FEProjection3DWGS84.hpp"
#include    "../../../../inc/FEMutex.hpp"
#include    "../../../../inc/FETask.hpp"
#include    "../../../../inc/FETimestamp.hpp"
#include    "../../../../inc/FEContext.hpp"


namespace   FE
{
    /// <summary>
    /// 判断文件是否存在
    /// </summary>
    static  bool    toolFileExist(const char* fileName)
    {
        std::error_code ec;
        return  std::filesystem::exists(std::filesystem::u8path(fileName),ec);
    }

    FETilePackageTool::FETilePackageTool(FEContext& ctx)
        :_pauseSem(0x7FFFFFFF,0)
        ,_finished(0x7FFFFFFF,0)
    {
        _state         =   ST_NONE;
        _bPack         =   true;
        _threadNumber  =   1;
        _ctx           =   &ctx;
        _checkLev      =   0;
        _maxTimes      =   -1;
    }

    FETilePackageTool::~FETilePackageTool()
    {
        stop();
    }

    bool    FETilePackageTool::startThreadForPack(const char* destFile,const char* srcPath,const char* ext,const int3* stats,size_t nThread)
    {
        if (destFile == nullptr || srcPath == nullptr || ext == nullptr)
        {
            return  false;
        }
        if (_thread.joinable())
        {
            return  false;
        }
        /// 已存在的目标包:打开失败说明文件异常,直接失败而不是继续处理
        if (isFileExist(destFile) && !openForUpdate(destFile))
        {
            return  false;
        }
        /// 没有可打包的级别(目标包尚未创建)时直接失败,避免静默空跑
        if (_levels.empty())
        {
            return  false;
        }
        CTXStatePack*   pState  =   new CTXStatePack();
        strcpy(pState->_path,srcPath);
        strcpy(pState->_ext,ext);

        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            pState->_levs.push_back(itr->first);
        }
        if (stats)
        {
            pState->_curTile   =   *stats;
        }
        else
        {
            pState->_curTile   =   int3(0,0,0);
        }
        _statePtr   =   StatePtr(pState);
        _state      =   ST_RUN;
        /// 打包依赖并行任务系统,保证其已创建
        if (_taskMgr.get() == nullptr)
        {
            _threadNumber   =   (nThread == 0) ? 1 : nThread;
            _taskMgr        =   TaskMgr(new FETaskMgr((uint)_threadNumber));
            _pauseSem.set((long)_threadNumber);
        }
        _thread     =   std::thread([this]()
        {
            packProcess();
        });
        return  true;
    }

    bool    FETilePackageTool::unPackStart(const char* destFile,const char* srcPath,const char* ext,const int3* stats)
    {
        if (destFile == nullptr || srcPath == nullptr || ext == nullptr)
        {
            return  false;
        }
        if (!isFileExist(destFile) || !openForRead(destFile))
        {
            _state  =   ST_STOP;
            return  false;
        }
        /// 复位完成信号,支持重复使用
        _finished.create(0x7FFFFFFF,0);
        CTXStatePack*   pState  =   new CTXStatePack();
        strcpy(pState->_path,srcPath);
        strcpy(pState->_ext,ext);

        for (auto itr = _levels.begin(); itr != _levels.end(); ++itr)
        {
            pState->_levs.push_back(itr->first);
        }
        if (stats)
        {
            pState->_curTile   =   *stats;
        }
        else
        {
            pState->_curTile   =   int3(0,0,0);
        }
        _statePtr   =   StatePtr(pState);
        _state      =   ST_RUN;
        unpackProcess();
        return  true;
    }

    bool    FETilePackageTool::unPackStart(const char* destFile,const char* srcPath,const char* ext,const ArrayUint& lev,const int3* stats)
    {
        if (destFile == nullptr || srcPath == nullptr || ext == nullptr)
        {
            return  false;
        }
        if (!isFileExist(destFile) || !openForRead(destFile))
        {
            _state  =   ST_STOP;
            return  false;
        }
        /// 复位完成信号,支持重复使用
        _finished.create(0x7FFFFFFF,0);
        CTXStatePack*   pState  =   new CTXStatePack();
        strcpy(pState->_path,srcPath);
        strcpy(pState->_ext,ext);

        for (auto itr = lev.begin(); itr != lev.end(); ++itr)
        {
            pState->_levs.push_back(*itr);
        }
        if (stats)
        {
            pState->_curTile   =   *stats;
        }
        else
        {
            pState->_curTile   =   int3(0,0,0);
        }
        _statePtr   =   StatePtr(pState);
        _state      =   ST_RUN;
        unpackProcess();
        return  true;
    }

    bool    FETilePackageTool::start(bool bPack,size_t nThread)
    {
        FEMutex::ScopeLock  lk(FETilePackage::_mutex);

        if (_state == ST_RUN && _thread.joinable())
        {
            return  true;
        }
        _bPack  =   bPack;

        if (!_thread.joinable())
        {
            if (_fileIndex == 0 && _fileData == 0)
            {
                if (isFileExist(getFileName()))
                {
                    if (_bPack)
                    {
                        if (!openForUpdate(getFileName()))
                        {
                            return  false;
                        }
                    }
                    else
                    {
                        if (!openForRead(getFileName()))
                        {
                            return  false;
                        }
                    }
                }
                /// 打包模式支持创建文件,解包则文件必须存在
                else if (_bPack)
                {
                    ArrayUint   levs;
                    for (auto i = _levels.begin(); i != _levels.end(); ++i)
                    {
                        levs.push_back(i->first);
                    }
                    if (!create(_aabb._minimum,_aabb._maximum,levs,getFileName(),PK_IMAGE,isWGS84()))
                    {
                        return  false;
                    }
                }
                else
                {
                    return  false;
                }
            }
            if (_fileIndex == 0 || _fileData == 0)
            {
                return  false;
            }

            _threadNumber   =   (nThread == 0) ? 1 : nThread;
            if (bPack)
            {
                /// 打包:并行任务数 = 线程数,每个槽位先放一个信号量
                _taskMgr    =   TaskMgr(new FETaskMgr((uint)_threadNumber));
                _pauseSem.set((long)_threadNumber);
                _state      =   ST_RUN;
                _thread     =   std::thread([this]()
                {
                    packProcess();
                });
            }
            else
            {
                _threadNumber   =   1;
                _pauseSem.set(1);
                _state          =   ST_RUN;
                _thread         =   std::thread([this]()
                {
                    unpackProcess();
                });
            }
            return  true;
        }
        else if (_state == ST_PAUSE)
        {
            /// 恢复时必须归还与 pause 消费数量一致的槽位
            _pauseSem.set((long)_threadNumber);
            _state  =   ST_RUN;
            return  true;
        }
        return  false;
    }

    bool    FETilePackageTool::pause()
    {
        if (_state == ST_PAUSE)
        {
            return  true;
        }
        /// 消费一个,进入等待状态
        else if (_state == ST_RUN)
        {
            _state  =   ST_PAUSE;
            _pauseSem.wait((unsigned long)_threadNumber);
            return  true;
        }
        return  false;
    }

    bool    FETilePackageTool::stop()
    {
        if (_state == ST_STOP)
        {
            return  true;
        }
        if (_state == ST_RUN || _state == ST_PAUSE || _thread.joinable())
        {
            _state  =   ST_STOP;
            _pauseSem.set((long)_threadNumber);
            if (_thread.joinable())
            {
                /// 若在打包线程自身的回调里调用 stop,不能 join 自己
                if (_thread.get_id() == std::this_thread::get_id())
                {
                    _thread.detach();
                }
                else
                {
                    _thread.join();
                }
            }
            if (_taskMgr.get())
            {
                _taskMgr->stop();
                _taskMgr    =   TaskMgr();
            }
            /// 复位同步对象,便于 stop 之后重新 start
            _pauseSem.create(0x7FFFFFFF,0);
            _finished.create(0x7FFFFFFF,0);
            /// 关闭文件
            closeFile();
            return  true;
        }
        _state  =   ST_STOP;
        return  false;
    }

    bool    FETilePackageTool::packProcess()
    {
        CTXStatePack*       pState      =   (CTXStatePack*)_statePtr.get();
        if (pState == nullptr)
        {
            return  false;
        }
        /// 每次运行前重置完成信号,支持同一对象重复使用
        _finished.create(0x7FFFFFFF,0);
        const char*         dir         =   pState->_path;
        const char*         ext         =   pState->_ext;
        int3                vPos        =   pState->_curTile;
        bool                bFromState  =   !(vPos.x == 0 && vPos.y == 0 && vPos.z == 0);
        bool                bRun        =   _state == ST_RUN;
        int                 fromInx     =   0;
        int                 nHasRequest =   0;
        if (bFromState)
        {
            for (int i = 0; i < (int)pState->_levs.size(); ++i)
            {
                if (pState->_levs[i] == uint(vPos.z))
                {
                    fromInx =   i;
                    break;
                }
            }
        }

        FETimestamp tms;
        /// 数据清零
        for (auto i = _levels.begin(); i != _levels.end(); ++i)
        {
            i->second._hasProcess   =   0;
            i->second._noData       =   0;
            i->second._sucess       =   0;
        }

        for (int i = fromInx; i < (int)pState->_levs.size() && bRun; ++i)
        {
            uint    lev     =   pState->_levs[i];
            auto    itr     =   _levels.find(lev);

            if (itr == _levels.end())
            {
                continue;
            }
            /// 这里使用检测级别作为停止条件
            if (_checkLev != 0 && lev > uint(_checkLev))
            {
                break;
            }
            printf("start  level (%d)\n",lev);
            itr->second._hasProcess =   0;
            itr->second._noData     =   0;
            itr->second._sucess     =   0;

            int2    vStart      =   itr->second._start;
            int2    vEnd        =   itr->second._end;

            for (int c = (bFromState && i == fromInx) ? vPos.x : vStart.x; c <= vEnd.x && bRun; ++c)
            {
                if (_maxTimes > 0 && nHasRequest >= _maxTimes)
                {
                    break;
                }
                /// 更新状态
                bRun    =   _state == ST_RUN;

                for (int r = (bFromState && i == fromInx) ? vPos.y : vStart.y; r <= vEnd.y && bRun; ++r)
                {
                    /// 更新状态
                    bRun    =   _state == ST_RUN;
                    PKTLHeader  header;
                    /// 查找瓦片,没有则继续执行下一个
                    if (!getTileHeader(c,r,int(lev),header))
                    {
                        continue;
                    }
                    /// 如果已经有数据了,则执行下一个
                    if (header._offset != 0)
                    {
                        itr->second._hasProcess +=  1;
                        itr->second._sucess     +=  1;
                        continue;
                    }
                    /// 如果上一级数据不存在,则说明该块无数据,不读,
                    /// 解决 google 因无效请求过多造成的封 ip
                    if (_checkLev != 0 && lev > uint(_checkLev))
                    {
                        PKTLHeader  preHeader;
                        int     pLev    =   int(lev) - 1;
                        int     pCol    =   c / 2;
                        int     pRow    =   r / 2;
                        if (!getTileHeader(pCol,pRow,pLev,preHeader))
                        {
                            continue;
                        }
                        if (preHeader._offset == 0)
                        {
                            itr->second._hasProcess +=  1;
                            itr->second._noData     +=  1;
                            continue;
                        }
                    }

                    _pauseSem.wait();

                    TileTask*   pTask   =   new TileTask(*_ctx);
                    pTask->_tileId      =   int3(c,r,lev);
                    pTask->_this        =   this;
                    sprintf(pTask->_path,"%s\\%d\\%d\\%d%s",dir,int(lev + 1),c,r,ext);

                    pTask->setExec([this](FE::FETask& task)
                    {
                        return  onTask(&task);
                    });
                    pTask->setFinish([this](FE::FETask& task)
                    {
                        onFinish(&task);
                    });
                    if (!_taskMgr->addTask(Task(pTask)))
                    {
                        /// 提交被拒绝:归还槽位,避免流程卡死
                        _pauseSem.set();
                    }

                    if (tms.second() > 1.0)
                    {
                        double  per =   double(itr->second._hasProcess) / double(itr->second._allTiles) * 100;
                        printf("level(%d)----(%lld/%lld)----%lf%%----nodata(%lld)\r",lev,itr->second._hasProcess,itr->second._allTiles,per,itr->second._noData);
                        tms.update();
                    }
                    ++nHasRequest;
                    if (_maxTimes > 0 && nHasRequest >= _maxTimes)
                    {
                        break;
                    }
                }
            }
            double  per =   double(itr->second._hasProcess) / double(itr->second._allTiles) * 100;
            printf("end level(%d)----(%lld/%lld)----%lf%%----nodata(%lld)\r",lev,itr->second._hasProcess,itr->second._allTiles,per,itr->second._noData);
        }
        /// 正常结束时等待所有在飞任务归还槽位,保证完成通知代表全部处理完
        if (_state.load() == ST_RUN)
        {
            for (size_t i = 0; i < _threadNumber; ++i)
            {
                _pauseSem.wait();
            }
            for (size_t i = 0; i < _threadNumber; ++i)
            {
                _pauseSem.set();
            }
        }
        printf("\nfile finished\n");
        if (_packFinish)
        {
            _packFinish(this,pState->_curTile);
        }
        /// 释放信号
        _finished.set();
        return  true;
    }

    bool    FETilePackageTool::unpackProcess()
    {
        _pauseSem.set();
        CTXStatePack*       pState      =   (CTXStatePack*)_statePtr.get();
        if (pState == nullptr)
        {
            return  false;
        }
        const char*         dir         =   pState->_path;
        const char*         ext         =   pState->_ext;
        int3                vPos        =   pState->_curTile;
        bool                bFromState  =   !(vPos.x == 0 && vPos.y == 0 && vPos.z == 0);
        bool                bRun        =   _state == ST_RUN;
        int                 fromInx     =   0;
        if (bFromState)
        {
            for (int i = 0; i < (int)pState->_levs.size(); ++i)
            {
                if (pState->_levs[i] == uint(vPos.z))
                {
                    fromInx =   i;
                    break;
                }
            }
        }
        /// 数据清零
        for (auto i = _levels.begin(); i != _levels.end(); ++i)
        {
            i->second._hasProcess   =   0;
            i->second._noData       =   0;
            i->second._sucess       =   0;
        }
        FETimestamp tms;

        for (int i = fromInx; i < (int)pState->_levs.size() && bRun; ++i)
        {
            uint    lev     =   pState->_levs[i];
            auto    itr     =   _levels.find(lev);

            if (itr == _levels.end())
            {
                continue;
            }
            itr->second._hasProcess =   0;
            itr->second._noData     =   0;
            itr->second._sucess     =   0;

            int2    vStart      =   itr->second._start;
            int2    vEnd        =   itr->second._end;
            bRun                =   _state == ST_RUN;

            char    szDir[FE_PATH_LENGTH] =   {0};
            sprintf(szDir,"%s\\%d",dir,int(lev));
            createDir(szDir);

            printf("start  level (%d)\n",lev);

            for (int c = (bFromState && i == fromInx) ? vPos.x : vStart.x; c <= vEnd.x && bRun; ++c)
            {
                /// 更新状态
                bRun    =   _state == ST_RUN;
                for (int r = (bFromState && i == fromInx) ? vPos.y : vStart.y; r <= vEnd.y && bRun; ++r)
                {
                    ++itr->second._hasProcess;
                    /// 更新状态
                    bRun    =   _state == ST_RUN;
                    PKTLHeader  header;
                    if (tms.second() >= 1.0)
                    {
                        double  per =   double(itr->second._hasProcess) / double(itr->second._allTiles) * 100;
                        printf("start  level (%d)----(%lld/%lld)----%lf%%\r"
                            ,lev,itr->second._hasProcess
                            ,itr->second._allTiles
                            ,per);
                        tms.update();
                    }

                    if (!getTileHeader(c,r,int(lev),header))
                    {
                        continue;
                    }
                    if (header._offset == 0)
                    {
                        itr->second._noData =   0;
                        continue;
                    }
                    _pauseSem.wait();
                    sprintf(szDir,"%s\\%d\\%d",dir,int(lev),c);
                    if (!toolFileExist(szDir))
                    {
                        createDir(szDir);
                    }

                    char    szMsg[FE_PATH_LENGTH]   =   {0};
                    char    szPath[FE_PATH_LENGTH]  =   {0};
                    sprintf(szPath,"%s\\%d\\%d\\%d%s",dir,int(lev),c,r,ext);
                    /// 已经存在,不覆盖
                    if (toolFileExist(szPath))
                    {
                        _pauseSem.set();
                        continue;
                    }
                    ArrayByte   buffer;
                    if (readTile(c,r,int(lev),buffer))
                    {
                        FILE*   pFile   =   fopen(szPath,"wb");
                        if (pFile)
                        {
                            if (fwrite(buffer.data(),1,buffer.size(),pFile) == buffer.size())
                            {
                                sprintf(szMsg,"fwrite('%s',size:%d) success !",szPath,int(buffer.size()));
                                if (_unPackEvt)
                                {
                                    _unPackEvt(this,pState->_curTile,szMsg);
                                }
                                ++itr->second._sucess;
                            }
                            else
                            {
                                sprintf(szMsg,"fwrite('%s',size:%d) error !",szPath,int(buffer.size()));
                                if (_unPackEvt)
                                {
                                    _unPackEvt(this,pState->_curTile,szMsg);
                                }
                            }
                            fclose(pFile);
                        }
                        else
                        {
                            sprintf(szMsg,"fopen('%s','wb') error !",szPath);
                            if (_unPackEvt)
                            {
                                _unPackEvt(this,pState->_curTile,szMsg);
                            }
                        }
                    }
                    else
                    {
                        sprintf(szMsg,"readTile(%d,%d,%d) error!",c,r,int(lev));
                        if (_unPackEvt)
                        {
                            _unPackEvt(this,pState->_curTile,szMsg);
                        }
                    }

                    /// 记录状态信息
                    pState->_curTile    =   int3(c,r,int(lev));
                    /// 释放一个信号量
                    _pauseSem.set();
                }
            }

            double  per =   double(itr->second._hasProcess) / double(itr->second._allTiles) * 100;
            printf("end  level (%d)----(%lld/%lld)----%lf%%\n"
                ,lev
                ,itr->second._hasProcess
                ,itr->second._allTiles
                ,per);
        }
        printf("\nfile finished\n");
        if (_unPackFinish)
        {
            _unPackFinish(this,pState->_curTile,"finish");
        }
        /// 释放完成信号
        _finished.set();
        return  true;
    }

    bool    FETilePackageTool::onTask(FE::FETask* task)
    {
        TileTask*   pTask   =   (TileTask*)task;
        pTask->_result      =   readFile(pTask->_tileId,pTask->_path,pTask->_buffer,task);
        return  true;
    }

    bool    FETilePackageTool::onFinish(FE::FETask* task)
    {
        TileTask*   pTask   =   (TileTask*)task;
        bool        bRes    =   false;
        {
            FEMutex::ScopeLock  lk(FETilePackage::_mutex);

            auto    itr =   _levels.find(pTask->_tileId.z);
            if (itr != _levels.end())
            {
                /// 已经处理的数量
                itr->second._hasProcess +=  1;

                if (pTask->_result < 0)
                {
                    itr->second._noData +=  1;
                }
                else if (addDataIn(
                      pTask->_buffer.data()
                    , pTask->_result
                    , pTask->_tileId.x
                    , pTask->_tileId.y
                    , pTask->_tileId.z))
                {
                    itr->second._sucess +=  1;
                    bRes    =   true;
                }
            }
        }
        /// 无论成功失败都必须归还槽位,否则信号量泄漏会让打包流程永久卡死
        _pauseSem.set();
        /// 逐瓦片通知放在锁外,避免外部回调重入造成死锁
        if (_packEvt)
        {
            _packEvt(this,pTask->_tileId);
        }
        return  bRes;
    }
}
