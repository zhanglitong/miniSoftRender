#pragma     once

typedef void*   FEPKFile;

#pragma  pack (push,1)
/// 该文件不可以被修改
typedef unsigned __int64        uint64;
typedef unsigned short          ushort;
typedef unsigned int            uint;
typedef double                  real;;


struct  FEPHHeader
{
    /// 有无数据标记,即服务器上是否有该数据 0,无，1，有
    uint64  _data : 2;
    /// 在本文件中是否已经存储 0,无，1，有
    uint64  _stored : 2;
    /// 状态,
    uint64  _state : 6;
    /// 数据地址,使用50个bit最大 2^54
    /// 单个文件最大16 K T
    uint64  _offset : 54;
    /// 如果该值!= 0xFFFF,则有效，否则无效,
    /// 使用该字段的意义在于解决网络读取问题，比如在云盘上
    /// 先读取索引，如果没有数据大小，或者数据大小存储在数据文件中，则需要
    /// 再次访问数据文件，才可以得大小，增加额外的IO，同时兼顾大小，该变量最大可以存储64K
    /// 如果超过了64K，那么一样的需要访问数据文件获取大小
    ushort  _dataSize;
};
#pragma pack(pop)


/// <summary>
/// 使用说明
///   FEPKFile    file    =   fepkOpenFile("x:/xx/yy/abc/world0-8.fepk");
///   if (file == nullptr)
///   {
///       return;
///   }
///   FEPHHeader  header;
///   uint        nSize   =   0;
///   if(!fepkReadHeader(file,0,0,0,&header))
///   {
///       return;
///   }
///
///   if(!fepkReadDataSize(file,&header,&nSize))
///   {
///       return;
///   }
///   char*   pBuf    =   new char[nSize];
///   if(!fepkReadData(file,&header,pBuf,nSize))
///   {
///       delete  []pBuf;
///   }
/// </summary>

