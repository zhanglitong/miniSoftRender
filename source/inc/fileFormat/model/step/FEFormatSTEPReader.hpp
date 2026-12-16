#pragma     once
#include    <cctype>
#include    <cmath>
#include    <cstdio>
#include    <cstdlib>
#include    <cstring>
#include    <map>
#include    <string_view>
#include    <unordered_map>
#include    "../../../FEStreamReader.hpp"
#include    "../../../node/FENode.hpp"
#include    "../../../mesh/FEMeshBuilder.hpp"
#include    "../../../material/FEMaterialPBR.hpp"
#include    "../../../math/FEEarcut.hpp"
#include    "FEFormatSTEP.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatSTEPReader,"{3C61E2B7-58D4-4A9F-8E13-7B2D46C05A98}");

    /// <summary>
    /// STEP(ISO-10303-21)读取器,覆盖 FEFormatSTEPWriter 输出的全部实体类型,并兼容通用 AP203/AP214 BREP:
    ///   1. FACETED_BREP / MANIFOLD_SOLID_BREP → 逐面取边界环并三角化
    ///   2. SHELL_BASED_SURFACE_MODEL → 开放壳逐面三角化
    ///   3. EXTRUDED_AREA_SOLID → 轮廓环沿方向拉伸 depth,生成侧壁与两端盖
    ///   4. REVOLVED_AREA_SOLID → 轮廓曲线(折线/圆/椭圆/裁剪弧/复合曲线)绕轴旋转成回转体
    /// 面三角化分两条路径:平面按 Newell 法投影后切耳(区分外环/内环,支持孔洞),
    /// 四边 B 样条曲面按四条边界曲线(三次/有理 B 样条求值采样)做 Coons 细分。
    /// 坐标系按 STEP(Z-up)反变换回引擎(Y-up),并按文件的 LENGTH_UNIT 换算到米(SI 前缀/英寸等换算单位)。
    /// 装配按 REPRESENTATION_RELATIONSHIP_WITH_TRANSFORMATION(ITEM_DEFINED_TRANSFORMATION)构建实例树,
    /// 同一实体被多次引用时共享同一网格与材质,实例位姿写入节点局部变换。
    /// 颜色按 STYLED_ITEM→PRESENTATION_STYLE_ASSIGNMENT→…→COLOUR_RGB/DRAUGHTING_PRE_DEFINED_COLOUR 解析后写入 PBR 漫反射,
    /// 没有样式的实体挂默认 PBR 材质;不解析贴图。
    /// </summary>
    class   FEFormatSTEPReader :public FEStreamReader
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatSTEPReader)
    public:
        /// <summary>
        /// 构造 STEP 读取器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatSTEPReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        /// <summary>
        /// 拷贝构造:只复制基类状态,不共享本次解析缓存
        /// </summary>
        /// <param name="other">被拷贝的读取器</param>
        FEFormatSTEPReader(const FEFormatSTEPReader& other)
            :FEStreamReader(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>该读取器支持的格式列表(.step)</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 从文件加载 STEP 模型
        /// </summary>
        /// <param name="files">待加载的文件路径列表</param>
        /// <returns>每个文件解析出的根节点列表</returns>
        virtual Objects readFiles(const Strings& files) override
        {
            Objects result;
            for (auto& file : files)
            {
                Buffer  buffer  =   FEBuffer::loadFile(_ctx,file.c_str());
                if (buffer == nullptr || buffer->length() == 0)
                {
                    LOG_ERR("STEP: open file failed: %s",file.c_str());
                    continue;
                }
                Node    root    =   parse(buffer->data(),size_t(buffer->length()),fileStem(file));
                if (root != nullptr)
                    result.emplace_back(root);
            }
            setProgress(real(1));
            return  result;
        }
        /// <summary>
        /// 从内存加载 STEP 模型
        /// </summary>
        /// <param name="buffers">待解析的内存缓冲区列表</param>
        /// <returns>每个缓冲区解析出的根节点列表</returns>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            Objects result;
            for (auto& buffer : buffers)
            {
                if (buffer == nullptr || buffer->length() == 0)
                    continue;
                Node    root    =   parse(buffer->data(),size_t(buffer->length()),"step");
                if (root != nullptr)
                    result.emplace_back(root);
            }
            /// 解析完成后释放内部引用:读取器可能比场景存活更久
            _data       =   nullptr;
            _size       =   0;
            _material   =   nullptr;
            _offsets.clear();
            _styledColors.clear();
            _materials.clear();
            _definitions.clear();
            _repSolids.clear();
            _edges.clear();
            _emitted.clear();
            _solidIds.clear();
            setProgress(real(1));
            return  result;
        }
    public:
        /// <summary>
        /// 生成读取器支持的格式描述列表
        /// </summary>
        /// <returns>格式描述列表(.step)</returns>
        static  Formats formatList()
        {
            return  FESTEPFormat::formats(UUIDOF(FEFormatSTEPReader));
        }
    protected:
        /// <summary>
        /// 三角面片(三个角点,坐标为 STEP 空间)
        /// </summary>
        struct  Triangle
        {
            /// <summary>
            /// 三个角点坐标
            /// </summary>
            real3   _p[3]   =   {};
        };
        /// <summary>
        /// 三角面片数组别名
        /// </summary>
        using   Triangles   =   std::vector<Triangle>;
        /// <summary>
        /// 点环数组(面的多个边界环、回转体的多圈截面)
        /// </summary>
        using   Loops       =   std::vector<real3s>;
        /// <summary>
        /// 参数文本视图数组(顶层参数切分结果)
        /// </summary>
        using   StringViews =   std::vector<std::string_view>;
        /// <summary>
        /// 面环边数组(边编号 + 与环方向是否一致)
        /// </summary>
        using   LoopEdges   =   std::vector<std::pair<uint32,bool>>;
        /// <summary>
        /// 实体编号到标记的映射(递归防环与已输出去重)
        /// </summary>
        using   FlagsMap    =   std::unordered_map<uint32,uint8>;
        /// <summary>
        /// 实体编号到文本偏移的映射
        /// </summary>
        using   OffsetMap   =   std::unordered_map<uint32,size_t>;
        /// <summary>
        /// 被样式实体编号到颜色的映射
        /// </summary>
        using   ColorMap    =   std::unordered_map<uint32,real3>;
        /// <summary>
        /// 几何实体编号到定义节点的映射
        /// </summary>
        using   NodeMap     =   std::unordered_map<uint32,Node>;
        /// <summary>
        /// 形状表示编号到其几何实体编号列表的映射
        /// </summary>
        using   RepSolidMap =   std::unordered_map<uint32,uints>;
        /// <summary>
        /// 装配关系边:父表示引用子表示及其变换
        /// </summary>
        struct  RepEdge
        {
            /// <summary>
            /// 父表示编号
            /// </summary>
            uint32  _parent     =   0;
            /// <summary>
            /// 子表示编号
            /// </summary>
            uint32  _child      =   0;
            /// <summary>
            /// 子件坐标系到父装配坐标系的变换
            /// </summary>
            mat4r   _xform      =   mat4r(real(1));
        };
        /// <summary>
        /// 装配关系边数组
        /// </summary>
        using   RepEdges    =   std::vector<RepEdge>;
        /// <summary>
        /// 实体视图:类型名与参数文本(不含最外层括号),指向源文本不拷贝
        /// </summary>
        struct  EntityRef
        {
            /// <summary>
            /// 实体类型名(复杂实体为空)
            /// </summary>
            std::string_view    _type;
            /// <summary>
            /// 最外层括号内的参数文本
            /// </summary>
            std::string_view    _args;
            /// <summary>
            /// 视图是否有效
            /// </summary>
            /// <returns>true 表示找到了对应实体</returns>
            bool    valid() const
            {
                return  !_type.empty() || !_args.empty();
            }
        };
    protected:
        /// <summary>
        /// 解析 STEP 文本并生成节点树
        /// </summary>
        /// <param name="data">文本起始地址</param>
        /// <param name="size">文本字节数</param>
        /// <param name="name">根节点名</param>
        /// <returns>根节点,没有可识别实体时返回 nullptr</returns>
        Node    parse(const uint8* data,size_t size,const String& name)
        {
            _data   =   reinterpret_cast<const char*>(data);
            _size   =   size;
            _definitions.clear();
            _repSolids.clear();
            _edges.clear();
            _emitted.clear();
            _solidIds.clear();
            indexEntities();
            if (_offsets.empty())
                return  nullptr;
            indexStyledColors();
            resolveUnits();

            /// 先按编号为每个几何实体建一个"定义节点",装配里被多次引用的实体共享同一网格与材质
            for (uint32 id : sortedIds())
            {
                Node    def =   solidNode(id,entity(id));
                if (def != nullptr)
                {
                    _definitions.emplace(id,def);
                    _solidIds.push_back(id);
                }
            }
            if (_definitions.empty())
                return  nullptr;

            Node    root    =   new FENode(_ctx);
            root->setName(name);

            indexRepresentations();
            indexAssemblyEdges();
            if (_edges.empty())
            {
                /// 无装配关系:每个实体独立成节点(与原扁平输出一致)
                for (uint32 id : _solidIds)
                    root->addChild(instanceNode(_definitions[id],mat4r(real(1))));
            }
            else
            {
                buildAssembly(root.get());
            }
            if (root->children().empty())
                return  nullptr;
            return  root;
        }
        /// <summary>
        /// 把单个几何实体三角化成定义节点(不做装配定位)
        /// </summary>
        /// <param name="id">实体编号</param>
        /// <param name="ent">实体视图</param>
        /// <returns>节点,不是可识别实体或三角化失败时返回 nullptr</returns>
        Node    solidNode(uint32 id,const EntityRef& ent)
        {
            Triangles   tris;
            bool        analytic    =   false;
            if (ent._type == "FACETED_BREP")
            {
                if (!shellTriangles(refOf(argAt(ent._args,1)),tris))
                    return  nullptr;
            }
            else if (ent._type == "MANIFOLD_SOLID_BREP")
            {
                if (!shellTriangles(refOf(argAt(ent._args,1)),tris))
                    return  nullptr;
            }
            else if (ent._type == "SHELL_BASED_SURFACE_MODEL")
            {
                if (!shellTriangles(refOf(argAt(ent._args,1)),tris))
                    return  nullptr;
            }
            else if (ent._type == "EXTRUDED_AREA_SOLID")
            {
                if (!extrudedTriangles(ent,tris))
                    return  nullptr;
            }
            else if (ent._type == "REVOLVED_AREA_SOLID")
            {
                if (!revolvedTriangles(ent,tris))
                    return  nullptr;
                analytic    =   true;
            }
            else
                return  nullptr;

            String  solidName   =   decodeString(argAt(ent._args,0));
            if (solidName.empty())
                solidName   =   "solid_" + std::to_string(id);
            /// 诊断:FE_STEP_DEBUG=1 时输出每个实体的法线统计
            if (std::getenv("FE_STEP_DEBUG") != nullptr)
                dumpNormalStats(id,String(ent._type),solidName,tris);
            return  buildNode(solidName,tris,analytic,colorOf(id,ent));
        }
        /// <summary>
        /// 以 STEP 空间里的世界变换生成实例节点(共享定义节点的网格与材质)
        /// </summary>
        /// <param name="def">定义节点</param>
        /// <param name="stepWorld">STEP 坐标系下的实例变换</param>
        /// <returns>实例节点</returns>
        Node    instanceNode(const Node& def,const mat4r& stepWorld)
        {
            Node    node    =   new FENode(_ctx);
            node->setName(def->name() != nullptr ? def->name() : String());
            node->setMesh(def->mesh().get());
            node->setMaterial(def->material().get());

            /// 顶点在引擎侧按 toEngine 换轴并换算单位,节点变换需要共轭到引擎坐标系(Q*T*Q^-1),
            /// 平移分量还要乘上单位比例,否则实例会被放大到模型单位
            const   mat4r   basis   =   engineBasis();
            const   mat4r   local   =   basis * stepWorld * glm::inverse(basis);
            node->setLocalTranslation(real3(local[3]) * _unitScale);
            node->setLocalRotation(mat4ToQuat(local));
            return  node;
        }
        /// <summary>
        /// 解析形状表示(SHAPE_REPRESENTATION)的 items,建立"表示 → 几何实体"映射
        /// </summary>
        void    indexRepresentations()
        {
            for (uint32 id : sortedIds())
            {
                const   EntityRef   ent =   entity(id);
                if (ent._type != "SHAPE_REPRESENTATION"
                    && ent._type != "ADVANCED_BREP_SHAPE_REPRESENTATION"
                    && ent._type != "MANIFOLD_SURFACE_SHAPE_REPRESENTATION")
                    continue;

                uints   items;
                parseRefs(argAt(ent._args,1),items);
                for (uint32 item : items)
                {
                    if (_definitions.find(item) == _definitions.end())
                        continue;
                    auto    itr =   _repSolids.find(id);
                    if (itr == _repSolids.end())
                        itr =   _repSolids.emplace(id,uints()).first;
                    itr->second.push_back(item);
                }
            }
        }
        /// <summary>
        /// 解析装配关系,建立"父表示 → 子表示 + 变换"的边表
        /// </summary>
        void    indexAssemblyEdges()
        {
            for (uint32 id : sortedIds())
            {
                const   EntityRef   ent =   entity(id);
                const   std::string_view    rel =   unitArgs(ent,"REPRESENTATION_RELATIONSHIP");
                if (rel.empty())
                    continue;

                const   uint32  child   =   refOf(argAt(rel,2));
                const   uint32  parent  =   refOf(argAt(rel,3));
                if (child == 0 || parent == 0 || child == parent)
                    continue;

                RepEdge edge;
                edge._parent    =   parent;
                edge._child     =   child;
                const   uint32  idt =   refOf(unitArgs(ent,"REPRESENTATION_RELATIONSHIP_WITH_TRANSFORMATION"));
                if (idt != 0)
                    edge._xform =   itemTransform(idt);
                _edges.push_back(edge);
            }
        }
        /// <summary>
        /// 由 ITEM_DEFINED_TRANSFORMATION 求子件坐标系到父装配坐标系的刚体变换
        /// </summary>
        /// <param name="idtId">变换实体编号</param>
        /// <returns>子件到父装配的变换矩阵</returns>
        mat4r   itemTransform(uint32 idtId) const
        {
            const   EntityRef   ent =   entity(idtId);
            /// 语义:把子表示里的 item1 映射到父表示里的 item2,p父 = M2 * M1^-1 * p子;
            /// 本类文件 item1 恒为子表示原点(#11),因此等价于直接取子件在父装配中的放置
            const   mat4r       m1  =   placementMatrix(refOf(argAt(ent._args,2)));
            const   mat4r       m2  =   placementMatrix(refOf(argAt(ent._args,3)));
            return  m2 * glm::inverse(m1);
        }
        /// <summary>
        /// 取 AXIS2_PLACEMENT_3D 的局部矩阵(位置 + 三轴基)
        /// </summary>
        /// <param name="id">放置实体编号</param>
        /// <returns>局部矩阵,非放置实体时为单位阵</returns>
        mat4r   placementMatrix(uint32 id) const
        {
            const   EntityRef   ent =   entity(id);
            if (ent._type != "AXIS2_PLACEMENT_3D")
                return  mat4r(real(1));

            const   real3   origin  =   pointOf(refOf(argAt(ent._args,1)));
            real3           axis    =   directionOf(refOf(argAt(ent._args,2)));
            real3           refDir  =   directionOf(refOf(argAt(ent._args,3)));
            if (glm::length2(axis) < real(1e-12))
                axis    =   real3(real(0),real(0),real(1));
            if (glm::length2(refDir) < real(1e-12) || std::abs(glm::dot(refDir,axis)) > real(0.999))
            {
                refDir  =   std::abs(axis.x) < real(0.9) ? real3(real(1),real(0),real(0)) : real3(real(0),real(1),real(0));
            }
            const   real3   yDir    =   glm::normalize(glm::cross(axis,refDir));
            const   real3   xDir    =   glm::normalize(glm::cross(yDir,axis));

            mat4r   matrix(real(1));
            matrix[0]   =   real4(xDir,real(0));
            matrix[1]   =   real4(yDir,real(0));
            matrix[2]   =   real4(axis,real(0));
            matrix[3]   =   real4(origin,real(1));
            return  matrix;
        }
        /// <summary>
        /// 引擎坐标(Y-up)相对 STEP 坐标(Z-up)的旋转基
        /// </summary>
        /// <returns>坐标换轴矩阵</returns>
        static  mat4r   engineBasis()
        {
            /// 引擎 x = STEP x,引擎 y = STEP z,引擎 z = -STEP y
            mat4r   matrix(real(1));
            matrix[0]   =   real4(real(1),real(0),real(0),real(0));
            matrix[1]   =   real4(real(0),real(0),real(-1),real(0));
            matrix[2]   =   real4(real(0),real(1),real(0),real(0));
            matrix[3]   =   real4(real(0),real(0),real(0),real(1));
            return  matrix;
        }
        /// <summary>
        /// 按装配关系输出实例节点;同一子表示被多次引用时按各自变换重复输出
        /// </summary>
        /// <param name="root">根节点</param>
        void    buildAssembly(FENode* root)
        {
            /// 根表示:只作为父出现、从未作为子出现
            uints   roots;
            for (auto& edge : _edges)
            {
                bool    isChild =   false;
                for (auto& var : _edges)
                {
                    if (var._child == edge._parent)
                    {
                        isChild =   true;
                        break;
                    }
                }
                if (!isChild && std::find(roots.begin(),roots.end(),edge._parent) == roots.end())
                    roots.push_back(edge._parent);
            }

            FlagsMap    path;
            for (uint32 rep : roots)
            {
                path.emplace(rep,uint8(1));
                emitInstances(root,rep,mat4r(real(1)),path);
                path.erase(rep);
            }

            /// 没有进入装配关系的实体仍按扁平节点输出,避免丢件
            for (uint32 id : _solidIds)
            {
                if (_emitted.find(id) != _emitted.end())
                    continue;
                root->addChild(instanceNode(_definitions[id],mat4r(real(1))));
            }
        }
        /// <summary>
        /// 递归输出某表示下的实体实例与其子装配
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="rep">当前表示编号</param>
        /// <param name="world">当前表示到根的世界变换(STEP 空间)</param>
        /// <param name="path">递归路径(防环)</param>
        void    emitInstances(FENode* parent,uint32 rep,const mat4r& world,FlagsMap& path)
        {
            auto    solids  =   _repSolids.find(rep);
            if (solids != _repSolids.end())
            {
                for (uint32 id : solids->second)
                {
                    parent->addChild(instanceNode(_definitions[id],world));
                    _emitted.emplace(id,uint8(1));
                }
            }

            for (auto& edge : _edges)
            {
                if (edge._parent != rep || path.find(edge._child) != path.end())
                    continue;
                path.emplace(edge._child,uint8(1));
                emitInstances(parent,edge._child,world * edge._xform,path);
                path.erase(edge._child);
            }
        }
        /// <summary>
        /// 按编号升序返回实体编号表
        /// </summary>
        /// <returns>升序编号数组</returns>
        uints   sortedIds() const
        {
            uints   ids;
            ids.reserve(_offsets.size());
            for (auto& pair : _offsets)
                ids.push_back(pair.first);
            std::sort(ids.begin(),ids.end());
            return  ids;
        }
        /// <summary>
        /// 建立实体编号到文本偏移的索引(跳过字符串与注释,只记录 "#id=")
        /// </summary>
        void    indexEntities()
        {
            _offsets.clear();
            size_t  pos =   0;
            bool    inStr   =   false;
            while (pos < _size)
            {
                const   char    ch  =   _data[pos];
                if (inStr)
                {
                    if (ch == '\'')
                    {
                        if (pos + 1 < _size && _data[pos + 1] == '\'')
                        {
                            pos +=  2;
                            continue;
                        }
                        inStr   =   false;
                    }
                    ++  pos;
                    continue;
                }
                if (ch == '\'')
                {
                    inStr   =   true;
                    ++  pos;
                    continue;
                }
                if (ch == '/' && pos + 1 < _size && _data[pos + 1] == '*')
                {
                    pos +=  2;
                    while (pos + 1 < _size && !(_data[pos] == '*' && _data[pos + 1] == '/'))
                        ++  pos;
                    pos +=  2;
                    continue;
                }
                if (ch != '#')
                {
                    ++  pos;
                    continue;
                }
                size_t  j   =   pos + 1;
                uint64  id  =   0;
                bool    any =   false;
                while (j < _size && isDigit(_data[j]))
                {
                    id  =   id * 10 + uint64(_data[j] - '0');
                    ++  j;
                    any =   true;
                }
                if (!any)
                {
                    ++  pos;
                    continue;
                }
                while (j < _size && isSpace(_data[j]))
                    ++  j;
                if (j >= _size || _data[j] != '=')
                {
                    pos =   j;
                    continue;
                }
                ++  j;
                while (j < _size && isSpace(_data[j]))
                    ++  j;
                _offsets.emplace(uint32(id),j);
                pos =   j;
            }
        }
        /// <summary>
        /// 建立被样式实体编号到颜色的映射(扫描全部 STYLED_ITEM 的样式链)
        /// </summary>
        void    indexStyledColors()
        {
            _styledColors.clear();
            for (uint32 id : sortedIds())
            {
                const   EntityRef   ent =   entity(id);
                if (ent._type != "STYLED_ITEM")
                    continue;

                const   uint32  target  =   refOf(argAt(ent._args,2));
                if (target == 0)
                    continue;

                const   uint32  style   =   refOf(argAt(ent._args,1));
                real3           color;
                if (style != 0 && styleColor(style,color))
                    _styledColors.emplace(target,color);
            }
        }
        /// <summary>
        /// 沿样式链查找 COLOUR_RGB 颜色(广度优先,兼容多层样式实体)
        /// </summary>
        /// <param name="styleId">样式实体编号(PRESENTATION_STYLE_ASSIGNMENT 等)</param>
        /// <param name="out">输出颜色(RGB,0~1)</param>
        /// <returns>true 表示样式链里找到颜色</returns>
        bool    styleColor(uint32 styleId,real3& out) const
        {
            uints   queue;
            queue.push_back(styleId);

            /// 样式链正常情况下无环,仍做已访问保护避免异常文件死循环
            FlagsMap    visited;
            for (size_t head = 0; head < queue.size(); ++head)
            {
                const   uint32  id  =   queue[head];
                if (!visited.emplace(id,uint8(1)).second)
                    continue;

                const   EntityRef   ent =   entity(id);
                if (!ent.valid())
                    continue;
                if (ent._type == "COLOUR_RGB")
                {
                    out =   real3(firstNumber(argAt(ent._args,1))
                                 ,firstNumber(argAt(ent._args,2))
                                 ,firstNumber(argAt(ent._args,3)));
                    return  true;
                }
                if (ent._type == "DRAUGHTING_PRE_DEFINED_COLOUR")
                {
                    if (predefinedColor(decodeString(argAt(ent._args,0)),out))
                        return  true;
                }

                uints   refs;
                parseRefs(ent._args,refs);
                queue.insert(queue.end(),refs.begin(),refs.end());
            }
            return  false;
        }
        /// <summary>
        /// 预定义颜色名转 RGB(DRAUGHTING_PRE_DEFINED_COLOUR,ISO 10303-46)
        /// </summary>
        /// <param name="name">颜色名(red/green/blue/...)</param>
        /// <param name="out">输出颜色(0~1)</param>
        /// <returns>true 表示识别出颜色名</returns>
        static  bool    predefinedColor(const String& name,real3& out)
        {
            struct  Entry
            {
                const   char*   _name;
                real            _r;
                real            _g;
                real            _b;
            };
            static  const   Entry   kTable[]    =
            {
                {"red",     real(1),real(0),real(0)},
                {"green",   real(0),real(1),real(0)},
                {"blue",    real(0),real(0),real(1)},
                {"yellow",  real(1),real(1),real(0)},
                {"magenta", real(1),real(0),real(1)},
                {"cyan",    real(0),real(1),real(1)},
                {"black",   real(0),real(0),real(0)},
                {"white",   real(1),real(1),real(1)}
            };
            for (auto& var : kTable)
            {
                if (name == var._name)
                {
                    out =   real3(var._r,var._g,var._b);
                    return  true;
                }
            }
            return  false;
        }
        /// <summary>
        /// 取实体颜色:优先实体自身的样式,其次其壳的样式
        /// </summary>
        /// <param name="id">实体编号</param>
        /// <param name="ent">实体视图</param>
        /// <returns>颜色指针,没有样式时返回 nullptr</returns>
        const   real3*  colorOf(uint32 id,const EntityRef& ent) const
        {
            auto    itr =   _styledColors.find(id);
            if (itr != _styledColors.end())
                return  &itr->second;

            /// 部分 CAD 把样式挂在壳(CLOSED_SHELL/OPEN_SHELL)上而不是实体本身
            if (ent._type == "FACETED_BREP" || ent._type == "MANIFOLD_SOLID_BREP" || ent._type == "SHELL_BASED_SURFACE_MODEL")
            {
                itr =   _styledColors.find(refOf(argAt(ent._args,1)));
                if (itr != _styledColors.end())
                    return  &itr->second;
            }
            return  nullptr;
        }
        /// <summary>
        /// 取实体视图(按需从源文本解析类型名与参数文本)
        /// </summary>
        /// <param name="id">实体编号</param>
        /// <returns>实体视图,编号不存在时 valid() 为 false</returns>
        EntityRef   entity(uint32 id) const
        {
            auto    itr =   _offsets.find(id);
            if (itr == _offsets.end() || _data == nullptr)
                return  {};

            size_t  pos     =   itr->second;
            size_t  start   =   pos;
            while (pos < _size && (std::isalnum((unsigned char)_data[pos]) || _data[pos] == '_'))
                ++  pos;
            std::string_view    type(_data + start,pos - start);
            while (pos < _size && isSpace(_data[pos]))
                ++  pos;
            if (pos >= _size || _data[pos] != '(')
                return  { type,std::string_view() };

            const   size_t  argsBegin   =   pos + 1;
            int             depth       =   1;
            bool            inStr       =   false;
            ++  pos;
            while (pos < _size && depth > 0)
            {
                const   char    ch  =   _data[pos];
                if (inStr)
                {
                    if (ch == '\'')
                    {
                        if (pos + 1 < _size && _data[pos + 1] == '\'')
                        {
                            pos +=  2;
                            continue;
                        }
                        inStr   =   false;
                    }
                    ++  pos;
                    continue;
                }
                if (ch == '\'')
                    inStr   =   true;
                else if (ch == '(')
                    ++  depth;
                else if (ch == ')')
                    --  depth;
                ++  pos;
            }
            const   size_t  argsEnd =   pos > argsBegin ? pos - 1 : argsBegin;
            return  { type,std::string_view(_data + argsBegin,argsEnd - argsBegin) };
        }
        /// <summary>
        /// 取第 index 个顶层参数文本
        /// </summary>
        /// <param name="args">参数文本(不含最外层括号)</param>
        /// <param name="index">参数下标</param>
        /// <returns>参数文本视图,越界时为空</returns>
        static  std::string_view    argAt(std::string_view args,size_t index)
        {
            StringViews     parts;
            splitArgs(args,parts);
            return  index < parts.size() ? parts[index] : std::string_view();
        }
        /// <summary>
        /// 按顶层逗号切分参数文本(括号与字符串内的逗号不切分)
        /// </summary>
        /// <param name="text">参数文本</param>
        /// <param name="out">输出参数视图数组</param>
        static  void    splitArgs(std::string_view text,StringViews& out)
        {
            out.clear();
            if (text.empty())
                return;

            int     depth   =   0;
            bool    inStr   =   false;
            size_t  start   =   0;
            for (size_t i = 0; i < text.size(); ++i)
            {
                const   char    ch  =   text[i];
                if (inStr)
                {
                    if (ch == '\'' && i + 1 < text.size() && text[i + 1] == '\'')
                        ++  i;
                    else if (ch == '\'')
                        inStr   =   false;
                    continue;
                }
                if (ch == '\'')
                    inStr   =   true;
                else if (ch == '(')
                    ++  depth;
                else if (ch == ')')
                    --  depth;
                else if (ch == ',' && depth == 0)
                {
                    out.push_back(trim(text.substr(start,i - start)));
                    start   =   i + 1;
                }
            }
            out.push_back(trim(text.substr(start)));
        }
        /// <summary>
        /// 解析文本中的实体引用编号(#n)
        /// </summary>
        /// <param name="text">待扫描文本</param>
        /// <param name="out">输出编号数组</param>
        static  void    parseRefs(std::string_view text,uints& out)
        {
            out.clear();
            size_t  pos =   0;
            while (pos < text.size())
            {
                if (text[pos] != '#')
                {
                    ++  pos;
                    continue;
                }
                size_t  j   =   pos + 1;
                uint64  id  =   0;
                bool    any =   false;
                while (j < text.size() && isDigit(text[j]))
                {
                    id  =   id * 10 + uint64(text[j] - '0');
                    ++  j;
                    any =   true;
                }
                if (any)
                    out.push_back(uint32(id));
                pos =   j;
            }
        }
        /// <summary>
        /// 取文本中的第一个引用编号
        /// </summary>
        /// <param name="text">待扫描文本(可为 "#12" 或 "(#12)")</param>
        /// <returns>实体编号,未找到返回 0</returns>
        static  uint32  refOf(std::string_view text)
        {
            uints   ids;
            parseRefs(text,ids);
            return  ids.empty() ? 0 : ids.front();
        }
        /// <summary>
        /// 解析文本中出现的全部实数(按出现顺序)
        /// </summary>
        /// <param name="text">待扫描文本</param>
        /// <param name="out">输出实数数组</param>
        static  void    numbers(std::string_view text,reals& out)
        {
            out.clear();
            size_t  pos =   0;
            while (pos < text.size())
            {
                const   char    ch  =   text[pos];
                if (!isDigit(ch) && ch != '-' && ch != '+' && ch != '.')
                {
                    ++  pos;
                    continue;
                }
                const   size_t  start   =   pos;
                bool            digit   =   isDigit(ch);
                ++  pos;
                while (pos < text.size())
                {
                    const   char    c   =   text[pos];
                    if (isDigit(c))
                    {
                        digit   =   true;
                        ++  pos;
                    }
                    else if (c == '.' || c == 'e' || c == 'E')
                        ++  pos;
                    else if ((c == '+' || c == '-') && (text[pos - 1] == 'e' || text[pos - 1] == 'E'))
                        ++  pos;
                    else
                        break;
                }
                if (!digit)
                    continue;
                /// 数字字面量拷贝到栈缓冲再转换,避免逐个分配字符串
                char    token[96]   =   {0};
                const   size_t  len =   (std::min)(size_t(95),pos - start);
                std::memcpy(token,text.data() + start,len);
                out.push_back(real(std::strtod(token,nullptr)));
            }
        }
        /// <summary>
        /// 取文本中的第一个实数
        /// </summary>
        /// <param name="text">待扫描文本</param>
        /// <returns>第一个实数,没有时返回 0</returns>
        static  real    firstNumber(std::string_view text)
        {
            reals   values;
            numbers(text,values);
            return  values.empty() ? real(0) : values.front();
        }
        /// <summary>
        /// 解析 STEP 字符串参数(去掉单引号并把 '' 还原为 ')
        /// </summary>
        /// <param name="text">参数文本</param>
        /// <returns>解码后的字符串</returns>
        static  String  decodeString(std::string_view text)
        {
            text    =   trim(text);
            if (text.size() >= 2 && text.front() == '\'' && text.back() == '\'')
                text    =   text.substr(1,text.size() - 2);

            String  result;
            result.reserve(text.size());
            for (size_t i = 0; i < text.size(); ++i)
            {
                result.push_back(text[i]);
                if (text[i] == '\'' && i + 1 < text.size() && text[i + 1] == '\'')
                    ++  i;
            }
            return  result;
        }
        /// <summary>
        /// 是否空白字符
        /// </summary>
        /// <param name="ch">字符</param>
        /// <returns>true 表示空格/制表/换行</returns>
        static  bool    isSpace(char ch)
        {
            return  ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
        }
        /// <summary>
        /// 是否十进制数字
        /// </summary>
        /// <param name="ch">字符</param>
        /// <returns>true 表示 0~9</returns>
        static  bool    isDigit(char ch)
        {
            return  ch >= '0' && ch <= '9';
        }
        /// <summary>
        /// 去掉文本首尾空白
        /// </summary>
        /// <param name="text">原始文本</param>
        /// <returns>去空白后的文本视图</returns>
        static  std::string_view    trim(std::string_view text)
        {
            size_t  begin   =   0;
            size_t  end     =   text.size();
            while (begin < end && isSpace(text[begin]))
                ++  begin;
            while (end > begin && isSpace(text[end - 1]))
                --  end;
            return  text.substr(begin,end - begin);
        }
        /// <summary>
        /// 取文件名(不含目录与扩展名)
        /// </summary>
        /// <param name="file">完整路径</param>
        /// <returns>文件主名</returns>
        static  String  fileStem(const String& file)
        {
            size_t  begin   =   file.find_last_of("/\\");
            begin   =   begin == String::npos ? 0 : begin + 1;
            size_t  end     =   file.find_last_of('.');
            if (end == String::npos || end < begin)
                end     =   file.size();
            return  file.substr(begin,end - begin);
        }
    protected:
        /// <summary>
        /// 取 CARTESIAN_POINT 坐标
        /// </summary>
        /// <param name="id">实体编号</param>
        /// <returns>坐标,类型不匹配时为零向量</returns>
        real3   pointOf(uint32 id) const
        {
            const   EntityRef   ent =   entity(id);
            if (ent._type != "CARTESIAN_POINT")
                return  real3(real(0));
            reals   values;
            numbers(argAt(ent._args,1),values);
            if (values.size() < 3)
                return  real3(real(0));
            return  real3(values[0],values[1],values[2]);
        }
        /// <summary>
        /// 取 DIRECTION 单位方向
        /// </summary>
        /// <param name="id">实体编号</param>
        /// <returns>方向向量(已归一化),类型不匹配时为零向量</returns>
        real3   directionOf(uint32 id) const
        {
            const   EntityRef   ent =   entity(id);
            if (ent._type != "DIRECTION")
                return  real3(real(0));
            reals   values;
            numbers(argAt(ent._args,1),values);
            if (values.size() < 3)
                return  real3(real(0));
            real3   dir(values[0],values[1],values[2]);
            const   real    len =   glm::length(dir);
            return  len > real(1e-12) ? dir / len : real3(real(0));
        }
        /// <summary>
        /// 取 VERTEX_POINT 坐标
        /// </summary>
        /// <param name="id">实体编号</param>
        /// <returns>顶点坐标</returns>
        real3   vertexOf(uint32 id) const
        {
            const   EntityRef   ent =   entity(id);
            if (ent._type == "CARTESIAN_POINT")
                return  pointOf(id);
            return  pointOf(refOf(argAt(ent._args,1)));
        }
    protected:
        /// <summary>
        /// 展开壳(CLOSED_SHELL/OPEN_SHELL)为三角面片
        /// </summary>
        /// <param name="shellId">壳实体编号</param>
        /// <param name="tris">输出三角面片</param>
        /// <returns>true 表示至少三角化出一个面</returns>
        bool    shellTriangles(uint32 shellId,Triangles& tris) const
        {
            const   EntityRef   shell =   entity(shellId);
            if (!shell.valid())
                return  false;

            uints   faces;
            parseRefs(argAt(shell._args,1),faces);
            for (uint32 face : faces)
                faceTriangles(face,tris);
            return  !tris.empty();
        }
        /// <summary>
        /// 三角化单个面:四边 B 样条面按 Coons 网格细分,其余按平面切耳(带孔)
        /// </summary>
        /// <param name="faceId">面实体编号</param>
        /// <param name="tris">输出三角面片</param>
        void    faceTriangles(uint32 faceId,Triangles& tris) const
        {
            const   EntityRef   face    =   entity(faceId);
            if (!face.valid())
                return;

            const   EntityRef   surface =   entity(refOf(argAt(face._args,2)));
            const   bool        curved  =   !unitArgs(surface,"B_SPLINE_SURFACE").empty()
                                        || !unitArgs(surface,"B_SPLINE_SURFACE_WITH_KNOTS").empty();
            if (curved)
            {
                LoopEdges   edges;
                if (faceLoopEdges(faceId,edges) && coonsPatch(edges,tris))
                    return;
            }

            real3s          outer;
            Loops           holes;
            if (!faceLoops(faceId,outer,holes))
                return;
            polygonTriangles(outer,holes,tris);
        }
        /// <summary>
        /// 取面的外环边(仅支持单环四边形:外环为 EDGE_LOOP 且四条 ORIENTED_EDGE)
        /// </summary>
        /// <param name="faceId">面实体编号</param>
        /// <param name="edges">输出边编号与行进方向</param>
        /// <returns>true 表示是单环四边形</returns>
        bool    faceLoopEdges(uint32 faceId,LoopEdges& edges) const
        {
            const   EntityRef   face    =   entity(faceId);
            if (!face.valid())
                return  false;

            uints   bounds;
            parseRefs(argAt(face._args,1),bounds);
            if (bounds.size() != 1)
                return  false;
            const   EntityRef   bound   =   entity(bounds.front());
            if (!bound.valid())
                return  false;

            const   EntityRef   loop    =   entity(refOf(argAt(bound._args,1)));
            if (loop._type != "EDGE_LOOP")
                return  false;

            uints   items;
            parseRefs(argAt(loop._args,1),items);
            if (items.size() != 4)
                return  false;

            edges.clear();
            for (uint32 item : items)
            {
                const   EntityRef   ent =   entity(item);
                if (ent._type != "ORIENTED_EDGE")
                    return  false;
                edges.push_back({refOf(argAt(ent._args,3))
                                ,argAt(ent._args,4).find(".F.") == std::string_view::npos});
            }
            return  edges.size() == 4;
        }
        /// <summary>
        /// 四边曲面片按 Coons 插值细分:由四条边界曲线生成 (segments+1)^2 网格
        /// </summary>
        /// <param name="edges">四条边(按环顺序)</param>
        /// <param name="tris">输出三角面片</param>
        /// <returns>true 表示生成成功</returns>
        bool    coonsPatch(const LoopEdges& edges,Triangles& tris) const
        {
            /// 分段数按四条边界的弦高误差自适应确定,曲面片不会因固定段数而出现明显棱面
            uint            segments    =   8;
            real3s          probe[4];
            for (uint k = 0; k < 4; ++k)
            {
                edgePolyline(edges[k].first,edges[k].second,segments,probe[k]);
                if (probe[k].size() < 2)
                    return  false;
                real    length  =   0;
                for (size_t i = 1; i < probe[k].size(); ++i)
                    length  +=  glm::length(probe[k][i] - probe[k][i - 1]);
                const   real    tol =   glm::clamp(length * real(0.0015),real(1e-5),real(1e-3));
                segments    =   (std::max)(segments,fitSegments(probe[k],tol));
            }
            segments    =   (std::min)(segments,64u);

            real3s          curve[4];
            for (uint k = 0; k < 4; ++k)
            {
                edgePolyline(edges[k].first,edges[k].second,segments,curve[k]);
                if (curve[k].size() != segments + 1)
                    return  false;
            }

            /// e0 为 u 向 v=0,e2 反向为 u 向 v=1,e3 反向为 v 向 u=0,e1 为 v 向 u=1
            real3s  c0(segments + 1);
            real3s  c1(segments + 1);
            real3s  d0(segments + 1);
            real3s  d1(segments + 1);
            for (uint k = 0; k <= segments; ++k)
            {
                c0[k]   =   curve[0][k];
                c1[k]   =   curve[2][segments - k];
                d0[k]   =   curve[3][segments - k];
                d1[k]   =   curve[1][k];
            }

            for (uint i = 0; i < segments; ++i)
            {
                for (uint j = 0; j < segments; ++j)
                {
                    const   real3   a   =   coonsPoint(c0,c1,d0,d1,segments,i,j);
                    const   real3   b   =   coonsPoint(c0,c1,d0,d1,segments,i + 1,j);
                    const   real3   c   =   coonsPoint(c0,c1,d0,d1,segments,i + 1,j + 1);
                    const   real3   d   =   coonsPoint(c0,c1,d0,d1,segments,i,j + 1);
                    pushQuad(tris,a,b,c,d);
                }
            }
            return  true;
        }
        /// <summary>
        /// Coons 曲面片参数点
        /// </summary>
        /// <param name="c0">v=0 边界(u 向)</param>
        /// <param name="c1">v=1 边界(u 向)</param>
        /// <param name="d0">u=0 边界(v 向)</param>
        /// <param name="d1">u=1 边界(v 向)</param>
        /// <param name="segments">每边分段数</param>
        /// <param name="i">u 方向下标</param>
        /// <param name="j">v 方向下标</param>
        /// <returns>曲面点</returns>
        static  real3   coonsPoint(const real3s& c0
                                  ,const real3s& c1
                                  ,const real3s& d0
                                  ,const real3s& d1
                                  ,uint segments
                                  ,uint i
                                  ,uint j)
        {
            const   real    u   =   real(i) / real(segments);
            const   real    v   =   real(j) / real(segments);
            const   real3   ruled       =   c0[i] * (real(1) - v) + c1[i] * v + d0[j] * (real(1) - u) + d1[j] * u;
            const   real3   bilinear    =   c0.front() * ((real(1) - u) * (real(1) - v))
                                        +   c0.back()  * (u * (real(1) - v))
                                        +   c1.front() * ((real(1) - u) * v)
                                        +   c1.back()  * (u * v);
            return  ruled - bilinear;
        }
        /// <summary>
        /// 取面(FACE/ADVANCED_FACE)的全部边界环,区分外环与内环(孔)
        /// </summary>
        /// <param name="faceId">面实体编号</param>
        /// <param name="outer">输出外环点(首尾不重复)</param>
        /// <param name="holes">输出内环点集合(孔)</param>
        /// <returns>true 表示取到可用外环</returns>
        bool    faceLoops(uint32 faceId,real3s& outer,Loops& holes) const
        {
            const   EntityRef   face =   entity(faceId);
            if (!face.valid())
                return  false;

            uints   bounds;
            parseRefs(argAt(face._args,1),bounds);
            if (bounds.empty())
                return  false;

            /// 外环判定:显式 FACE_OUTER_BOUND 优先,否则取投影面积最大的环
            Loops   loops;
            reals   areas;
            size_t  outerIndex  =   0;
            bool    flagged     =   false;
            for (uint32 boundId : bounds)
            {
                const   EntityRef   bound   =   entity(boundId);
                if (!bound.valid())
                    continue;
                real3s  loop;
                if (!loopPoints(refOf(argAt(bound._args,1)),loop))
                    continue;

                loops.push_back(loop);
                areas.push_back(loopArea(loop));
                if (bound._type == "FACE_OUTER_BOUND" && !flagged)
                {
                    outerIndex  =   loops.size() - 1;
                    flagged     =   true;
                }
                else if (!flagged && areas.back() > areas[outerIndex])
                    outerIndex  =   loops.size() - 1;
            }
            if (loops.empty())
                return  false;

            outer   =   loops[outerIndex];
            holes.clear();
            for (size_t i = 0; i < loops.size(); ++i)
            {
                if (i == outerIndex || loops[i].size() < 3)
                    continue;
                holes.push_back(loops[i]);
            }
            return  true;
        }
        /// <summary>
        /// 环的投影面积(Newell 法法线长度的一半)
        /// </summary>
        /// <param name="loop">环点</param>
        /// <returns>面积</returns>
        static  real    loopArea(const real3s& loop)
        {
            real3   normal  =   real3(real(0));
            for (size_t i = 0; i < loop.size(); ++i)
            {
                const   real3&  a   =   loop[i];
                const   real3&  b   =   loop[(i + 1) % loop.size()];
                normal.x    +=  (a.y - b.y) * (a.z + b.z);
                normal.y    +=  (a.z - b.z) * (a.x + b.x);
                normal.z    +=  (a.x - b.x) * (a.y + b.y);
            }
            return  glm::length(normal) * real(0.5);
        }
        /// <summary>
        /// 展开环(POLY_LOOP / EDGE_LOOP)为有序轮廓点
        /// </summary>
        /// <param name="loopId">环实体编号</param>
        /// <param name="out">输出轮廓点</param>
        /// <returns>true 表示取到至少三个点</returns>
        bool    loopPoints(uint32 loopId,real3s& out) const
        {
            const   EntityRef   loop =   entity(loopId);
            if (!loop.valid())
                return  false;

            uints   items;
            parseRefs(argAt(loop._args,1),items);
            out.clear();
            out.reserve(items.size());
            for (uint32 item : items)
            {
                const   EntityRef   ent =   entity(item);
                if (!ent.valid())
                    continue;
                if (ent._type == "VERTEX_POINT" || ent._type == "CARTESIAN_POINT")
                {
                    /// POLY_LOOP:直接引用顶点
                    out.push_back(vertexOf(item));
                }
                else if (ent._type == "ORIENTED_EDGE")
                {
                    const   uint32  edgeId  =   refOf(argAt(ent._args,3));
                    const   bool    forward =   argAt(ent._args,4).find(".F.") == std::string_view::npos;
                    real3s          part;
                    edgePolyline(edgeId,forward,8,part);
                    /// 末端点由下一条边提供,避免重复
                    for (size_t k = 0; k + 1 < part.size(); ++k)
                        appendPoint(out,part[k]);
                }
                else if (ent._type == "EDGE_CURVE")
                {
                    out.push_back(vertexOf(refOf(argAt(ent._args,1))));
                }
            }
            return  out.size() >= 3;
        }
        /// <summary>
        /// B 样条曲线求值数据
        /// </summary>
        struct  SplineCurve
        {
            /// <summary>
            /// 控制点实体编号
            /// </summary>
            uints   _points;
            /// <summary>
            /// 权重(空表示非有理样条)
            /// </summary>
            reals   _weights;
            /// <summary>
            /// 展开多重度后的节点向量
            /// </summary>
            reals   _knots;
            /// <summary>
            /// 次数
            /// </summary>
            uint    _degree     =   0;
            /// <summary>
            /// 结构是否完整
            /// </summary>
            bool    _valid      =   false;
        };
        /// <summary>
        /// 解析 B 样条曲线(简单实体或 (BOUNDED_CURVE() B_SPLINE_CURVE(...) ...) 复杂实体)
        /// </summary>
        /// <param name="ent">曲线实体视图</param>
        /// <returns>求值数据,不支持的曲线 _valid 为 false</returns>
        SplineCurve splineCurve(const EntityRef& ent) const
        {
            SplineCurve curve;
            std::string_view    body;
            std::string_view    withKnots;
            uint                multIndex   =   0;
            uint                knotIndex   =   1;

            if (ent._type == "B_SPLINE_CURVE_WITH_KNOTS")
            {
                /// 简单实体是 B_SPLINE_CURVE + WITH_KNOTS 的合并参数表
                body        =   ent._args;
                withKnots   =   ent._args;
                multIndex   =   6;
                knotIndex   =   7;
            }
            else
            {
                body        =   unitArgs(ent,"B_SPLINE_CURVE");
                withKnots   =   unitArgs(ent,"B_SPLINE_CURVE_WITH_KNOTS");
            }
            if (body.empty())
                return  curve;

            curve._degree   =   uint(firstNumber(argAt(body,1)));
            parseRefs(argAt(body,2),curve._points);
            if (curve._points.size() < 2)
                return  curve;

            if (withKnots.empty())
                return  curve;

            reals   mult;
            reals   knots;
            numbers(argAt(withKnots,multIndex),mult);
            numbers(argAt(withKnots,knotIndex),knots);
            if (mult.size() != knots.size() || mult.empty())
                return  curve;
            for (size_t i = 0; i < knots.size(); ++i)
            {
                const   uint    count   =   uint((std::max)(real(0),mult[i]));
                for (uint k = 0; k < count; ++k)
                    curve._knots.push_back(knots[i]);
            }

            const   std::string_view    rational    =   unitArgs(ent,"RATIONAL_B_SPLINE_CURVE");
            if (!rational.empty())
            {
                numbers(argAt(rational,0),curve._weights);
                if (curve._weights.size() != curve._points.size())
                    curve._weights.clear();
            }
            curve._valid    =   curve._knots.size() == curve._points.size() + curve._degree + 1;
            return  curve;
        }
        /// <summary>
        /// 取边引用的 B 样条曲线(穿过 SURFACE_CURVE 取三维基曲线)
        /// </summary>
        /// <param name="edge">边实体视图</param>
        /// <returns>求值数据</returns>
        SplineCurve edgeSpline(const EntityRef& edge) const
        {
            const   EntityRef   curve   =   entity(refOf(argAt(edge._args,3)));
            if (!curve.valid())
                return  {};
            if (curve._type == "SURFACE_CURVE")
            {
                const   EntityRef   basis   =   entity(refOf(argAt(curve._args,1)));
                return  basis.valid() ? splineCurve(basis) : SplineCurve();
            }
            return  splineCurve(curve);
        }
        /// <summary>
        /// B 样条曲线参数求值(de Boor,支持有理样条)
        /// </summary>
        /// <param name="curve">曲线数据</param>
        /// <param name="t">参数</param>
        /// <returns>曲线上的点</returns>
        real3   evalSpline(const SplineCurve& curve,real t) const
        {
            const   uint    degree  =   curve._degree;
            const   uint    last    =   uint(curve._points.size()) - 1;
            const   real    lo      =   curve._knots[degree];
            const   real    hi      =   curve._knots[last + 1];
            t   =   (std::min)((std::max)(t,lo),hi);

            uint    span    =   last;
            for (uint i = degree; i <= last; ++i)
            {
                if (t < curve._knots[i + 1] || i == last)
                {
                    span    =   i;
                    break;
                }
            }

            real4s  points(degree + 1);
            for (uint j = 0; j <= degree; ++j)
            {
                const   uint    index   =   span - degree + j;
                const   real    weight  =   curve._weights.empty() ? real(1) : curve._weights[index];
                const   real3   p       =   pointOf(curve._points[index]);
                points[j]   =   real4(p * weight,weight);
            }
            for (uint r = 1; r <= degree; ++r)
            {
                for (uint j = degree; j >= r; --j)
                {
                    const   uint    index   =   span - degree + j;
                    const   real    den     =   curve._knots[index + degree - r + 1] - curve._knots[index];
                    const   real    a       =   den > real(0) ? (t - curve._knots[index]) / den : real(0);
                    points[j]   =   points[j - 1] * (real(1) - a) + points[j] * a;
                }
            }
            const   real4&  value   =   points[degree];
            return  value.w > real(1e-12) ? real3(value.x,value.y,value.z) / value.w : real3(value.x,value.y,value.z);
        }
        /// <summary>
        /// 找点集里距离目标最近的下标
        /// </summary>
        /// <param name="points">点集</param>
        /// <param name="target">目标点</param>
        /// <returns>最近点下标</returns>
        static  size_t  nearestPoint(const real3s& points,const real3& target)
        {
            size_t  best        =   0;
            real    bestDist    =   std::numeric_limits<real>::max();
            for (size_t i = 0; i < points.size(); ++i)
            {
                const   real    dist    =   glm::length2(points[i] - target);
                if (dist < bestDist)
                {
                    bestDist    =   dist;
                    best        =   i;
                }
            }
            return  best;
        }
        /// <summary>
        /// 点到线段的最近距离
        /// </summary>
        /// <param name="p">被测点</param>
        /// <param name="a">线段起点</param>
        /// <param name="b">线段终点</param>
        /// <returns>点到线段的距离</returns>
        static  real    pointSegmentDistance(const real3& p,const real3& a,const real3& b)
        {
            const   real3   ab  =   b - a;
            const   real    len =   glm::dot(ab,ab);
            real    t   =   len > real(0) ? glm::dot(p - a,ab) / len : real(0);
            t   =   glm::clamp(t,real(0),real(1));
            return  glm::length(p - (a + ab * t));
        }
        /// <summary>
        /// 按弦高误差确定折线分段数:在密集采样点上逐级加密,直到最大弦高误差不超过 tol
        /// </summary>
        /// <param name="pts">按顺序排列的密集采样点</param>
        /// <param name="tol">允许的最大弦高误差</param>
        /// <returns>分段数(1~64)</returns>
        static  uint    fitSegments(const real3s& pts,real tol)
        {
            if (pts.size() < 3)
                return  1;
            const   size_t  last    =   pts.size() - 1;
            uint            segs    =   1;
            while (segs < 64)
            {
                real    worst   =   0;
                for (uint k = 0; k < segs; ++k)
                {
                    const   size_t  i0  =   size_t(std::llround(real(last) * real(k) / real(segs)));
                    const   size_t  i1  =   size_t(std::llround(real(last) * real(k + 1) / real(segs)));
                    for (size_t i = i0; i <= i1; ++i)
                        worst   =   (std::max)(worst,pointSegmentDistance(pts[i],pts[i0],pts[i1]));
                }
                if (worst <= tol)
                    break;
                segs    *=  2;
            }
            return  (std::min)(segs,64u);
        }
        /// <summary>
        /// 采样一条边为折线(按环行进方向,含两端点)
        /// </summary>
        /// <param name="edgeId">边实体编号</param>
        /// <param name="forward">环方向是否与边方向一致</param>
        /// <param name="segments">分段数(至少 1)</param>
        /// <param name="out">输出折线点(segments+1 个)</param>
        void    edgePolyline(uint32 edgeId,bool forward,uint segments,real3s& out) const
        {
            out.clear();
            segments    =   (std::max)(1u,segments);

            const   EntityRef   edge    =   entity(edgeId);
            if (!edge.valid())
                return;

            const   real3   start   =   vertexOf(refOf(argAt(edge._args,forward ? 1 : 2)));
            const   real3   end     =   vertexOf(refOf(argAt(edge._args,forward ? 2 : 1)));
            const   SplineCurve spline  =   edgeSpline(edge);
            if (!spline._valid)
            {
                /// 直线或未支持曲线:端点线性插值
                for (uint i = 0; i <= segments; ++i)
                {
                    const   real    t   =   real(i) / real(segments);
                    out.push_back(start + (end - start) * t);
                }
                return;
            }

            const   real    lo      =   spline._knots[spline._degree];
            const   real    hi      =   spline._knots[spline._points.size()];
            const   uint    samples =   (std::max)(96u,segments * 8u);
            real3s          dense;
            dense.reserve(samples + 1);
            for (uint i = 0; i <= samples; ++i)
                dense.push_back(evalSpline(spline,lo + (hi - lo) * real(i) / real(samples)));

            const   size_t  from    =   nearestPoint(dense,start);
            const   size_t  to      =   nearestPoint(dense,end);
            uints           order;
            if (from <= to)
            {
                for (size_t i = from; i <= to; ++i)
                    order.push_back(uint32(i));
            }
            else
            {
                /// 跨尾:按闭合曲线回绕
                for (size_t i = from; i <= samples; ++i)
                    order.push_back(uint32(i));
                for (size_t i = 0; i <= to; ++i)
                    order.push_back(uint32(i));
            }
            if (order.size() < 2)
            {
                out.push_back(start);
                out.push_back(end);
                return;
            }

            /// 按弦高误差自适应加密:圆弧/样条边若按固定段数采样会渲染成粗糙多边形
            real3s  ordered;
            ordered.reserve(order.size());
            for (uint32 idx : order)
                ordered.push_back(dense[idx]);
            real    length  =   0;
            for (size_t i = 1; i < ordered.size(); ++i)
                length  +=  glm::length(ordered[i] - ordered[i - 1]);
            const   real    tol =   glm::clamp(length * real(0.0015),real(1e-5),real(1e-3));
            segments    =   (std::max)(segments,fitSegments(ordered,tol));

            for (uint k = 0; k <= segments; ++k)
            {
                const   size_t  step    =   size_t(std::lround(real(order.size() - 1) * real(k) / real(segments)));
                out.push_back(dense[order[(std::min)(order.size() - 1,step)]]);
            }
            /// 端点取精确顶点,避免重采样误差
            out.front() =   start;
            out.back()  =   end;
        }
        /// <summary>
        /// 读取 POLYLINE 折线点
        /// </summary>
        /// <param name="ent">POLYLINE 实体</param>
        /// <param name="out">输出折线点(去掉闭合重复末点)</param>
        /// <returns>true 表示取到至少两个点</returns>
        bool    polylinePoints(const EntityRef& ent,real3s& out) const
        {
            uints   ids;
            parseRefs(argAt(ent._args,1),ids);
            out.clear();
            out.reserve(ids.size());
            for (uint32 id : ids)
                out.push_back(pointOf(id));
            normalizeLoop(out);
            return  out.size() >= 2;
        }
        /// <summary>
        /// 读取旋转轮廓曲线为闭合点环
        /// </summary>
        /// <param name="ent">轮廓曲线实体(折线/圆/椭圆/裁剪曲线/复合曲线)</param>
        /// <param name="out">输出点环(首尾不重复)</param>
        /// <returns>true 表示取到可用轮廓</returns>
        bool    profileLoop(const EntityRef& ent,real3s& out) const
        {
            out.clear();
            if (!ent.valid())
                return  false;
            if (ent._type == "POLYLINE")
                return  polylinePoints(ent,out);
            if (ent._type == "CIRCLE" || ent._type == "ELLIPSE")
            {
                const   EntityRef   plane =   entity(refOf(argAt(ent._args,1)));
                if (!plane.valid())
                    return  false;
                const   real3   center  =   pointOf(refOf(argAt(plane._args,1)));
                const   real3   normal  =   directionOf(refOf(argAt(plane._args,2)));
                const   real3   xdir    =   directionOf(refOf(argAt(plane._args,3)));
                const   real    r1      =   firstNumber(argAt(ent._args,2));
                const   real    r2      =   ent._type == "CIRCLE" ? r1 : firstNumber(argAt(ent._args,3));
                const   uint    steps   =   64;
                sampleConic(center,normal,xdir,r1,r2,real(0),real(TWO_PI),steps,out);
                normalizeLoop(out);
                return  out.size() >= 3;
            }
            if (ent._type == "TRIMMED_CURVE")
            {
                const   EntityRef   basis   =   entity(refOf(argAt(ent._args,1)));
                if (!basis.valid())
                    return  false;
                const   real    start   =   firstNumber(argAt(ent._args,2));
                const   real    end     =   firstNumber(argAt(ent._args,3));
                const   real    span    =   std::abs(end - start);
                uint    steps   =   uint(std::lround(real(64) * span / real(TWO_PI)));
                steps   =   (std::max)(4u,(std::min)(256u,steps));
                return  sampleConicLoop(basis,start,end,steps,out);
            }
            if (ent._type == "COMPOSITE_CURVE")
            {
                uints   segs;
                parseRefs(argAt(ent._args,1),segs);
                for (uint32 segId : segs)
                {
                    const   EntityRef   seg =   entity(segId);
                    if (!seg.valid())
                        continue;
                    const   EntityRef   curve   =   entity(refOf(argAt(seg._args,2)));
                    real3s              part;
                    if (!profileLoop(curve,part))
                        continue;
                    for (auto& p : part)
                        appendPoint(out,p);
                }
                normalizeLoop(out);
                return  out.size() >= 3;
            }
            return  false;
        }
        /// <summary>
        /// 采样基础圆锥曲线(圆/椭圆)上的点
        /// </summary>
        /// <param name="center">圆心/椭圆心</param>
        /// <param name="normal">所在平面法线</param>
        /// <param name="xdir">参数 0 度方向</param>
        /// <param name="r1">参数 0 度方向半轴</param>
        /// <param name="r2">第二方向半轴</param>
        /// <param name="start">起始参数(弧度)</param>
        /// <param name="end">结束参数(弧度)</param>
        /// <param name="steps">分段数</param>
        /// <param name="out">输出点数组</param>
        static  void    sampleConic( const   real3&  center
                                    ,const   real3&  normal
                                    ,const   real3&  xdir
                                    ,real    r1
                                    ,real    r2
                                    ,real    start
                                    ,real    end
                                    ,uint    steps
                                    ,real3s& out)
        {
            out.clear();
            const   real    lenX    =   glm::length(xdir);
            const   real    lenN    =   glm::length(normal);
            if (lenX <= real(1e-12) || lenN <= real(1e-12) || steps == 0)
                return;
            const   real3   ex  =   xdir / lenX;
            const   real3   en  =   normal / lenN;
            const   real3   ey  =   glm::cross(en,ex);
            out.reserve(steps + 1);
            for (uint i = 0; i <= steps; ++i)
            {
                const   real    t   =   start + (end - start) * real(i) / real(steps);
                out.push_back(center + ex * (r1 * std::cos(t)) + ey * (r2 * std::sin(t)));
            }
        }
        /// <summary>
        /// 按裁剪参数采样基础曲线
        /// </summary>
        /// <param name="basis">基础曲线实体(CIRCLE/ELLIPSE)</param>
        /// <param name="start">起始参数</param>
        /// <param name="end">结束参数</param>
        /// <param name="steps">分段数</param>
        /// <param name="out">输出点数组</param>
        /// <returns>true 表示采样成功</returns>
        bool    sampleConicLoop(const EntityRef& basis,real start,real end,uint steps,real3s& out) const
        {
            if (basis._type != "CIRCLE" && basis._type != "ELLIPSE")
                return  false;
            const   EntityRef   plane =   entity(refOf(argAt(basis._args,1)));
            if (!plane.valid())
                return  false;
            const   real3   center  =   pointOf(refOf(argAt(plane._args,1)));
            const   real3   normal  =   directionOf(refOf(argAt(plane._args,2)));
            const   real3   xdir    =   directionOf(refOf(argAt(plane._args,3)));
            const   real    r1      =   firstNumber(argAt(basis._args,2));
            const   real    r2      =   basis._type == "CIRCLE" ? r1 : firstNumber(argAt(basis._args,3));
            sampleConic(center,normal,xdir,r1,r2,start,end,steps,out);
            return  out.size() >= 2;
        }
        /// <summary>
        /// 追加点并跳过与末点重合的点
        /// </summary>
        /// <param name="points">点数组</param>
        /// <param name="point">待追加点</param>
        static  void    appendPoint(real3s& points,const real3& point)
        {
            if (points.empty())
            {
                points.push_back(point);
                return;
            }
            const   real3   delta   =   points.back() - point;
            if (glm::dot(delta,delta) > real(1e-12))
                points.push_back(point);
        }
        /// <summary>
        /// 去掉相邻重复点与闭合重复点(容差随坐标量级自适应)
        /// </summary>
        /// <param name="points">点环(就地修改)</param>
        static  void    normalizeLoop(real3s& points)
        {
            if (points.size() < 2)
                return;
            real    scale   =   real(1);
            for (auto& p : points)
                scale   =   (std::max)(scale,(std::max)(std::abs(p.x),(std::max)(std::abs(p.y),std::abs(p.z))));
            const   real    eps     =   scale * real(1e-6);
            const   real    eps2    =   eps * eps;

            real3s  result;
            result.reserve(points.size());
            for (auto& p : points)
            {
                if (result.empty())
                {
                    result.push_back(p);
                    continue;
                }
                const   real3   delta   =   result.back() - p;
                if (glm::dot(delta,delta) > eps2)
                    result.push_back(p);
            }
            if (result.size() >= 2)
            {
                const   real3   delta   =   result.front() - result.back();
                if (glm::dot(delta,delta) <= eps2)
                    result.pop_back();
            }
            points.swap(result);
        }
    protected:
        /// <summary>
        /// 平面点环数组(切耳三角化的孔洞输入)
        /// </summary>
        using   Point2Loops =   std::vector<EarcutR::Point2s>;
        /// <summary>
        /// 把平面多边形环三角化(投影后切耳,支持凹多边形)
        /// </summary>
        /// <param name="loop">轮廓点(首尾可重复)</param>
        /// <param name="tris">输出三角面片</param>
        static  void    polygonTriangles(const real3s& loop,Triangles& tris)
        {
            polygonTriangles(loop,Loops(),tris);
        }
        /// <summary>
        /// 把带孔洞的平面多边形三角化(投影后切耳,外环逆时针、内环作孔)
        /// </summary>
        /// <param name="loop">外轮廓点(首尾可重复)</param>
        /// <param name="holes">内环点集合(孔)</param>
        /// <param name="tris">输出三角面片</param>
        static  void    polygonTriangles(const real3s& loop,const Loops& holes,Triangles& tris)
        {
            real3s  points  =   loop;
            normalizeLoop(points);
            if (points.size() < 3)
                return;
            if (points.size() == 3 && holes.empty())
            {
                pushTriangle(tris,points[0],points[1],points[2]);
                return;
            }

            /// Newell 法求平面法线
            real3   normal  =   real3(real(0));
            for (size_t i = 0; i < points.size(); ++i)
            {
                const   real3&  a   =   points[i];
                const   real3&  b   =   points[(i + 1) % points.size()];
                normal.x    +=  (a.y - b.y) * (a.z + b.z);
                normal.y    +=  (a.z - b.z) * (a.x + b.x);
                normal.z    +=  (a.x - b.x) * (a.y + b.y);
            }
            const   real    len =   glm::length(normal);
            if (len <= real(1e-12))
                return;
            normal  /=  len;

            const   real3   origin  =   points[0];
            real3           ex      =   points[1] - origin;
            const   real    lenX    =   glm::length(ex);
            if (lenX <= real(1e-12))
                return;
            ex  /=  lenX;
            const   real3   ey      =   glm::cross(normal,ex);

            EarcutR::Point2s    outer;
            outer.reserve(points.size());
            for (auto& p : points)
            {
                const   real3   d   =   p - origin;
                outer.push_back(EarcutR::Point2(glm::dot(d,ex),glm::dot(d,ey)));
            }

            Point2Loops     inner;
            inner.reserve(holes.size());
            for (auto& hole : holes)
            {
                real3s  ring    =   hole;
                normalizeLoop(ring);
                if (ring.size() < 3)
                    continue;
                EarcutR::Point2s    pts;
                pts.reserve(ring.size());
                for (auto& p : ring)
                {
                    const   real3   d   =   p - origin;
                    pts.push_back(EarcutR::Point2(glm::dot(d,ex),glm::dot(d,ey)));
                }
                inner.push_back(pts);
            }

            EarcutR::Point2s    outPoints;
            const   uints       ids =   EarcutR::triangulate(outer,inner,&outPoints);
            for (size_t i = 0; i + 2 < ids.size(); i += 3)
            {
                if (ids[i] >= outPoints.size() || ids[i + 1] >= outPoints.size() || ids[i + 2] >= outPoints.size())
                    continue;
                Triangle    tri;
                for (uint k = 0; k < 3; ++k)
                {
                    const   auto&   q   =   outPoints[ids[i + k]];
                    tri._p[k]   =   origin + ex * q.x + ey * q.y;
                }
                tris.push_back(tri);
            }
        }
        /// <summary>
        /// 追加一个三角面片
        /// </summary>
        /// <param name="tris">三角面片数组</param>
        /// <param name="a">角点</param>
        /// <param name="b">角点</param>
        /// <param name="c">角点</param>
        static  void    pushTriangle(Triangles& tris,const real3& a,const real3& b,const real3& c)
        {
            Triangle    tri;
            tri._p[0]   =   a;
            tri._p[1]   =   b;
            tri._p[2]   =   c;
            tris.push_back(tri);
        }
        /// <summary>
        /// 按四边形追加两个三角面片
        /// </summary>
        /// <param name="tris">三角面片数组</param>
        /// <param name="a">角点</param>
        /// <param name="b">角点</param>
        /// <param name="c">角点</param>
        /// <param name="d">角点</param>
        static  void    pushQuad(Triangles& tris,const real3& a,const real3& b,const real3& c,const real3& d)
        {
            pushTriangle(tris,a,b,c);
            pushTriangle(tris,a,c,d);
        }
    protected:
        /// <summary>
        /// 拉伸体三角化:闭合轮廓沿方向拉伸并补两端盖
        /// </summary>
        /// <param name="ent">EXTRUDED_AREA_SOLID 实体</param>
        /// <param name="tris">输出三角面片</param>
        /// <returns>true 表示三角化成功</returns>
        bool    extrudedTriangles(const EntityRef& ent,Triangles& tris) const
        {
            const   EntityRef   profile =   entity(refOf(argAt(ent._args,1)));
            if (!profile.valid())
                return  false;
            real3s  base;
            if (!polylinePoints(profile,base) || base.size() < 3)
                return  false;

            const   real3   dir     =   directionOf(refOf(argAt(ent._args,2)));
            const   real    depth   =   firstNumber(argAt(ent._args,3));
            if (glm::length(dir) <= real(1e-12) || depth <= real(0))
                return  false;

            real3s  top;
            top.reserve(base.size());
            for (auto& p : base)
                top.push_back(p + dir * depth);

            const   size_t  count   =   base.size();
            for (size_t i = 0; i < count; ++i)
            {
                const   size_t  j   =   (i + 1) % count;
                pushQuad(tris,base[i],base[j],top[j],top[i]);
            }
            /// 两端盖:反向复制轮廓环后切耳三角化
            real3s  reversed;
            reversed.reserve(count);
            for (auto itr = base.rbegin(); itr != base.rend(); ++itr)
                reversed.push_back(*itr);
            polygonTriangles(reversed,tris);
            polygonTriangles(top,tris);
            return  !tris.empty();
        }
        /// <summary>
        /// 旋转体三角化:轮廓曲线绕轴旋转一周(或指定角度)生成回转面
        /// </summary>
        /// <param name="ent">REVOLVED_AREA_SOLID 实体</param>
        /// <param name="tris">输出三角面片</param>
        /// <returns>true 表示三角化成功</returns>
        bool    revolvedTriangles(const EntityRef& ent,Triangles& tris) const
        {
            const   EntityRef   axis    =   entity(refOf(argAt(ent._args,2)));
            if (!axis.valid())
                return  false;
            const   real3   origin  =   pointOf(refOf(argAt(axis._args,1)));
            const   real3   axisDir =   directionOf(refOf(argAt(axis._args,2)));
            if (glm::length(axisDir) <= real(1e-12))
                return  false;

            const   EntityRef   profile =   entity(refOf(argAt(ent._args,1)));
            real3s              loop;
            if (!profileLoop(profile,loop))
                return  false;
            normalizeLoop(loop);
            if (loop.size() < 2)
                return  false;

            real    angle   =   firstNumber(argAt(ent._args,3));
            if (!(angle > real(0)))
                angle   =   real(TWO_PI);
            const   bool    full    =   std::abs(angle - real(TWO_PI)) <= real(1e-6);
            uint    steps   =   uint(std::lround(real(64) * angle / real(TWO_PI)));
            steps   =   (std::max)(8u,(std::min)(256u,steps));

            /// 预分解每个轮廓点:轴向坐标 + 径向基向量
            const   size_t      count   =   loop.size();
            reals               axial(count,real(0));
            reals               radius(count,real(0));
            real3s              radialX(count,real3(real(0)));
            real3s              radialY(count,real3(real(0)));
            for (size_t i = 0; i < count; ++i)
            {
                const   real3   v   =   loop[i] - origin;
                axial[i]    =   glm::dot(v,axisDir);
                const   real3   radial  =   v - axisDir * axial[i];
                radius[i]   =   glm::length(radial);
                if (radius[i] > real(1e-9))
                {
                    radialX[i]  =   radial / radius[i];
                    radialY[i]  =   glm::cross(axisDir,radialX[i]);
                }
            }

            Loops                   rings(size_t(steps) + 1);
            for (uint s = 0; s <= steps; ++s)
            {
                const   real    t       =   angle * real(s) / real(steps);
                const   real    cs      =   std::cos(t);
                const   real    sn      =   std::sin(t);
                real3s&         ring    =   rings[s];
                ring.resize(count);
                for (size_t i = 0; i < count; ++i)
                {
                    ring[i] =   origin + axisDir * axial[i]
                             + (radialX[i] * cs + radialY[i] * sn) * radius[i];
                }
            }
            /// 整圈回转时最后一环与首环重合,直接复用首环保证网格闭合
            /// 剖面在 (轴向 a,径向 r) 平面内的有向面积:决定环向,进而决定每段的外法线方向。
            /// 薄壁筒的内外壁外法线方向相反,不能用"一律远离轴"判断
            real    area2   =   real(0);
            for (size_t i = 0; i < count; ++i)
            {
                const   size_t  j   =   (i + 1) % count;
                area2   +=  axial[i] * radius[j] - axial[j] * radius[i];
            }
            const   real    ring    =   (area2 >= real(0)) ? real(1) : real(-1);
            reals   expectR(count,real(0));
            reals   expectA(count,real(0));
            for (size_t i = 0; i < count; ++i)
            {
                const   size_t  j   =   (i + 1) % count;
                const   real    da  =   axial[j] - axial[i];
                const   real    dr  =   radius[j] - radius[i];
                const   real    len =   std::sqrt(da * da + dr * dr);
                if (len <= real(1e-12))
                    continue;
                expectR[i]  =   ring * dr / len;
                expectA[i]  =   ring * (real(-1) * da / len);
            }

            for (uint s = 0; s < steps; ++s)
            {
                const   real3s& ring0  =   rings[s];
                const   real3s& ring1  =   (full && s + 1 == steps) ? rings[0] : rings[s + 1];
                for (size_t i = 0; i < count; ++i)
                {
                    const   size_t  j   =   (i + 1) % count;
                    const   size_t  from    =   tris.size();
                    pushQuad(tris,ring0[i],ring0[j],ring1[j],ring1[i]);
                    /// 按剖面环向给出的期望外法线校正绕向
                    for (size_t k = from; k < tris.size(); ++k)
                    {
                        Triangle&       tri =   tris[k];
                        const   real3   fc  =   (tri._p[0] + tri._p[1] + tri._p[2]) / real(3);
                        const   real3   v   =   fc - origin;
                        real3           rad =   v - axisDir * glm::dot(v,axisDir);
                        const   real    rl  =   glm::length(rad);
                        if (rl <= real(1e-9))
                            continue;
                        rad /=  rl;
                        const   real3   expect  =   rad * expectR[i] + axisDir * expectA[i];
                        const   real3   n       =   glm::cross(tri._p[1] - tri._p[0],tri._p[2] - tri._p[0]);
                        if (glm::dot(n,expect) < real(0))
                            std::swap(tri._p[1],tri._p[2]);
                    }
                }
            }
            return  !tris.empty();
        }
    protected:
        /// <summary>
        /// 诊断输出:三角面片法线相对整体质心的平均朝向(负值说明整体朝内)
        /// </summary>
        /// <param name="id">实体编号</param>
        /// <param name="type">实体类型</param>
        /// <param name="name">实体名</param>
        /// <param name="tris">三角面片</param>
        static  void    dumpNormalStats(uint32 id,const String& type,const String& name,const Triangles& tris)
        {
            if (tris.empty())
                return;
            real3   center  =   real3(real(0));
            for (auto& tri : tris)
                center  +=  tri._p[0] + tri._p[1] + tri._p[2];
            center  /=  real(tris.size() * 3);

            real    sum =   real(0);
            size_t  neg =   0;
            for (auto& tri : tris)
            {
                const   real3   fc  =   (tri._p[0] + tri._p[1] + tri._p[2]) / real(3);
                const   real3   n   =   glm::cross(tri._p[1] - tri._p[0],tri._p[2] - tri._p[0]);
                const   real    len =   glm::length(n);
                if (len <= real(1e-12))
                    continue;
                const   real    d   =   glm::dot(n / len,fc - center);
                sum +=  d;
                if (d < real(0))
                    ++  neg;
            }
            std::printf("[STEP] #%u %-24s %-36s tris=%zu avgDot=%+.3f neg=%zu\n"
                       ,id
                       ,type.c_str()
                       ,name.c_str()
                       ,tris.size()
                       ,double(sum / real(tris.size()))
                       ,neg);
        }
        /// <summary>
        /// 把三角面片转换成节点(坐标系反变换 + 绕向校正 + 生成网格)
        /// </summary>
        /// <param name="name">节点名</param>
        /// <param name="tris">三角面片(STEP 坐标系)</param>
        /// <param name="analyticOriented">true 表示绕向已按回转轴校正,跳过通用校正</param>
        /// <param name="color">实体样式颜色,没有样式时为 nullptr</param>
        /// <returns>节点,网格为空时返回 nullptr</returns>
        Node    buildNode(const String& name,const Triangles& tris,bool analyticOriented,const real3* color)
        {
            if (tris.empty())
                return  nullptr;
            Triangles   work    =   tris;
            for (auto& tri : work)
            {
                for (auto& p : tri._p)
                    p   =   toEngine(p);
            }
            /// 回转体已按回转轴逐面解析校正,不再让通用规则覆盖(薄壁筒/闭合判定误判会把绕向翻反);
            /// 其余网格:闭合按有向体积校正,开放壳按质心径向校正
            if (analyticOriented)
            {
                /// 保持 orientRadial 的结果
            }
            else if (isClosed(work))
                orientOutward(work);
            else
                orientByCentroid(work);

            Mesh    mesh    =   buildMesh(work);
            if (mesh == nullptr)
                return  nullptr;
            Node    node    =   new FENode(_ctx);
            node->setName(name);
            node->setMesh(mesh.get());
            node->setMaterial(color != nullptr ? colorMaterial(*color).get() : defaultMaterial().get());
            return  node;
        }
        /// <summary>
        /// 解析文件长度单位,得到 STEP 单位到引擎单位(米)的换算比例
        /// </summary>
        void    resolveUnits()
        {
            _unitScale  =   real(1);
            for (uint32 id : sortedIds())
            {
                real    scale   =   real(0);
                if (lengthScaleOf(entity(id),scale,0))
                {
                    if (scale > real(0))
                        _unitScale  =   scale;
                    return;
                }
            }
        }
        /// <summary>
        /// 取长度单位实体换算到米的比例(支持 SI 前缀与 INCH 等换算单位)
        /// </summary>
        /// <param name="ent">单位实体视图(简单或复杂实体)</param>
        /// <param name="out">输出比例(米/单位)</param>
        /// <param name="depth">换算单位递归深度</param>
        /// <returns>true 表示实体是长度单位</returns>
        bool    lengthScaleOf(const EntityRef& ent,real& out,int depth) const
        {
            const   std::string_view    si  =   unitArgs(ent,"SI_UNIT");
            if (!si.empty())
            {
                /// 只认长度单位,角度/立体角单位跳过
                if (argAt(si,1).find("METRE") == std::string_view::npos)
                    return  false;
                out =   siPrefixScale(argAt(si,0));
                return  true;
            }

            const   std::string_view    conv    =   unitArgs(ent,"CONVERSION_BASED_UNIT");
            if (conv.empty() || depth >= 4)
                return  false;

            const   EntityRef   measure =   entity(refOf(argAt(conv,1)));
            if (!measure.valid())
                return  false;

            const   real    factor  =   firstNumber(argAt(measure._args,0));
            const   EntityRef   base    =   entity(refOf(argAt(measure._args,1)));
            real            baseScale   =   real(0);
            if (!base.valid() || !lengthScaleOf(base,baseScale,depth + 1))
                return  false;
            out =   factor * baseScale;
            return  out > real(0);
        }
        /// <summary>
        /// 取实体中指定类型的参数文本(简单实体直接取,复杂实体按子类型查找)
        /// </summary>
        /// <param name="ent">实体视图</param>
        /// <param name="type">子实体类型名</param>
        /// <returns>参数文本,不存在时为空</returns>
        static  std::string_view    unitArgs(const EntityRef& ent,std::string_view type)
        {
            if (ent._type == type)
                return  ent._args;
            return  subArgs(ent._args,type);
        }
        /// <summary>
        /// SI 前缀换算比例(无前缀为 1)
        /// </summary>
        /// <param name="prefix">前缀标记,如 .MILLI. / $</param>
        /// <returns>该前缀对应的比例</returns>
        static  real    siPrefixScale(std::string_view prefix)
        {
            static  const   char* const kNames[] =
            {
                ".EXA.",".PETA.",".TERA.",".GIGA.",".MEGA.",".KILO.",".HECTO.",".DECA."
               ,".DECI.",".CENTI.",".MILLI.",".MICRO.",".NANO.",".PICO.",".FEMTO.",".ATTO."
            };
            static  const   real    kScales[]  =
            {
                real(1e18),real(1e15),real(1e12),real(1e9),real(1e6),real(1e3),real(1e2),real(1e1)
               ,real(1e-1),real(1e-2),real(1e-3),real(1e-6),real(1e-9),real(1e-12),real(1e-15),real(1e-18)
            };
            for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i)
            {
                if (prefix == kNames[i])
                    return  kScales[i];
            }
            return  real(1);
        }
        /// <summary>
        /// 在复杂实体参数文本中查找子实体的参数文本
        /// </summary>
        /// <param name="text">实体参数文本</param>
        /// <param name="type">子实体类型名</param>
        /// <returns>子实体括号内参数,未找到时为空</returns>
        static  std::string_view    subArgs(std::string_view text,std::string_view type)
        {
            size_t  pos =   0;
            while (pos < text.size())
            {
                pos =   text.find(type,pos);
                if (pos == std::string_view::npos)
                    return  {};
                /// 类型名必须是完整标识符(前一个字符不能是字母数字下划线)
                const   bool    head    =   pos == 0
                    || !(std::isalnum((unsigned char)text[pos - 1]) || text[pos - 1] == '_');
                size_t          open    =   pos + type.size();
                while (open < text.size() && isSpace(text[open]))
                    ++  open;
                if (!head || open >= text.size() || text[open] != '(')
                {
                    pos +=  type.size();
                    continue;
                }

                size_t  end     =   open + 1;
                int     depth   =   1;
                bool    inStr   =   false;
                while (end < text.size() && depth > 0)
                {
                    const   char    ch  =   text[end];
                    if (inStr)
                    {
                        if (ch == '\'')
                        {
                            if (end + 1 < text.size() && text[end + 1] == '\'')
                                ++  end;
                            else
                                inStr   =   false;
                        }
                    }
                    else if (ch == '\'')
                        inStr   =   true;
                    else if (ch == '(')
                        ++  depth;
                    else if (ch == ')')
                        --  depth;
                    if (depth > 0)
                        ++  end;
                }
                return  text.substr(open + 1,end > open + 1 ? end - open - 1 : 0);
            }
            return  {};
        }
        /// <summary>
        /// STEP 坐标(Z-up)转引擎坐标(Y-up),并换算到引擎单位(米)
        /// </summary>
        /// <param name="p">STEP 空间坐标</param>
        /// <returns>引擎空间坐标</returns>
        real3   toEngine(const real3& p) const
        {
            return  real3(p.x * _unitScale,p.z * _unitScale,-p.y * _unitScale);
        }
        /// <summary>
        /// 实体颜色键(RGB 分量按 0.001 量化,同色共用材质)
        /// </summary>
        using   ColorKey    =   std::array<int32,3>;
        /// <summary>
        /// 颜色键到 PBR 材质的映射(同色共享)
        /// </summary>
        using   MaterialMap =   std::map<ColorKey,Material>;
        /// <summary>
        /// 顶点量化键(1e-6 精度整数坐标)
        /// </summary>
        using   VertexKey   =   std::array<int64,3>;
        /// <summary>
        /// 顶点量化键哈希
        /// </summary>
        struct  VertexHash
        {
            /// <summary>
            /// 计算哈希值
            /// </summary>
            /// <param name="key">量化坐标</param>
            /// <returns>哈希值</returns>
            size_t  operator()(const VertexKey& key) const
            {
                return  size_t(key[0]) * size_t(73856093)
                    ^   size_t(key[1]) * size_t(19349663)
                    ^   size_t(key[2]) * size_t(83492791);
            }
        };
        /// <summary>
        /// 顶点量化键到顶点下标的映射(焊接重复顶点)
        /// </summary>
        using   WeldMap     =   std::unordered_map<VertexKey,uint32,VertexHash>;
        /// <summary>
        /// 无向边键到共享面数的映射(闭合判定)
        /// </summary>
        using   EdgeFaceMap =   std::unordered_map<uint64,uint32>;
        /// <summary>
        /// 三角面顶点下标组
        /// </summary>
        using   Index3      =   std::array<uint32,3>;
        /// <summary>
        /// 三角面下标数组
        /// </summary>
        using   Index3s     =   std::vector<Index3>;
        /// <summary>
        /// 顶点坐标量化
        /// </summary>
        /// <param name="p">顶点坐标</param>
        /// <returns>量化键</returns>
        static  VertexKey   vertexKey(const real3& p)
        {
            return  VertexKey { int64(std::llround(p.x * 1e6)),int64(std::llround(p.y * 1e6)),int64(std::llround(p.z * 1e6)) };
        }
        /// <summary>
        /// 判断网格是否闭合(每条无向边恰好被两个面共享)
        /// </summary>
        /// <param name="tris">三角面片</param>
        /// <returns>true 表示闭合</returns>
        bool    isClosed(const Triangles& tris) const
        {
            WeldMap         weld;
            EdgeFaceMap     edges;
            weld.reserve(tris.size() / 2 + 8);
            edges.reserve(tris.size() * 3);

            auto    indexOf =   [&](const real3& p) -> uint32
            {
                const   VertexKey   key =   vertexKey(p);
                auto    itr =   weld.find(key);
                if (itr != weld.end())
                    return  itr->second;
                const   uint32  index   =   uint32(weld.size());
                weld.emplace(key,index);
                return  index;
            };
            for (auto& tri : tris)
            {
                if (glm::length(glm::cross(tri._p[1] - tri._p[0],tri._p[2] - tri._p[0])) <= real(1e-12))
                    continue;
                uint32  index[3];
                for (uint k = 0; k < 3; ++k)
                    index[k]    =   indexOf(tri._p[k]);
                for (uint k = 0; k < 3; ++k)
                {
                    const   uint32  a   =   index[k];
                    const   uint32  b   =   index[(k + 1) % 3];
                    if (a == b)
                        continue;
                    const   uint64  key =   a < b ? (uint64(a) << 32) | b : (uint64(b) << 32) | a;
                    ++  edges[key];
                }
            }
            if (edges.empty())
                return  false;
            for (auto& pair : edges)
            {
                if (pair.second != 2)
                    return  false;
            }
            return  true;
        }
        /// <summary>
        /// 按回转轴校正三角面片绕向:法线应与"面心相对轴的径向"同向
        /// </summary>
        /// <param name="tris">三角面片</param>
        /// <param name="from">起始下标(之前的不要动)</param>
        /// <param name="origin">轴原点</param>
        /// <param name="axisDir">轴方向(单位向量)</param>
        static  void    orientRadial(Triangles& tris,size_t from,const real3& origin,const real3& axisDir)
        {
            for (size_t k = from; k < tris.size(); ++k)
            {
                Triangle&       tri     =   tris[k];
                const   real3   center  =   (tri._p[0] + tri._p[1] + tri._p[2]) / real(3);
                const   real3   v       =   center - origin;
                const   real3   radial  =   v - axisDir * glm::dot(v,axisDir);
                if (glm::length(radial) <= real(1e-9))
                    continue;
                const   real3   n   =   glm::cross(tri._p[1] - tri._p[0],tri._p[2] - tri._p[0]);
                if (glm::dot(n,radial) < real(0))
                    std::swap(tri._p[1],tri._p[2]);
            }
        }
        /// <summary>
        /// 开放壳按质心方向校正绕向:法线应与"面心相对整体质心"同向
        /// 用于极点退化导致不闭合的回转体与放样/扫掠曲面壳
        /// </summary>
        /// <param name="tris">三角面片(就地修改)</param>
        static  void    orientByCentroid(Triangles& tris)
        {
            real3   center  =   real3(real(0));
            real    total   =   real(0);
            for (auto& tri : tris)
            {
                center  +=  tri._p[0] + tri._p[1] + tri._p[2];
                total   +=  real(3);
            }
            if (total <= real(0))
                return;
            center  /=  total;
            for (auto& tri : tris)
            {
                const   real3   faceCenter  =   (tri._p[0] + tri._p[1] + tri._p[2]) / real(3);
                const   real3   radial      =   faceCenter - center;
                if (glm::length(radial) <= real(1e-9))
                    continue;
                const   real3   n   =   glm::cross(tri._p[1] - tri._p[0],tri._p[2] - tri._p[0]);
                if (glm::dot(n,radial) < real(0))
                    std::swap(tri._p[1],tri._p[2]);
            }
        }
        /// <summary>
        /// 按有向体积校正三角面片绕向,保证闭合网格法线朝外
        /// </summary>
        /// <param name="tris">三角面片(就地修改)</param>
        static  void    orientOutward(Triangles& tris)
        {
            real    volume  =   real(0);
            for (auto& tri : tris)
                volume  +=  glm::dot(tri._p[0],glm::cross(tri._p[1],tri._p[2]));
            if (volume >= real(0))
                return;
            for (auto& tri : tris)
                std::swap(tri._p[1],tri._p[2]);
        }
        /// <summary>
        /// 由三角面片生成索引三角网格(曲面平滑法线,硬边保留面法线)
        /// </summary>
        /// <param name="tris">三角面片</param>
        /// <returns>网格,没有有效面片时返回 nullptr</returns>
        Mesh    buildMesh(const Triangles& tris)
        {
            WeldMap     weld;
            real3s      positions;
            real3s      normalSum;
            positions.reserve(tris.size() * 3);
            normalSum.reserve(tris.size() * 3);

            auto    indexOf =   [&](const real3& p) -> uint32
            {
                const   VertexKey   key =   vertexKey(p);
                auto    itr =   weld.find(key);
                if (itr != weld.end())
                    return  itr->second;
                const   uint32  index   =   uint32(positions.size());
                positions.push_back(p);
                normalSum.push_back(real3(real(0)));
                weld.emplace(key,index);
                return  index;
            };

            Index3s     faces;
            real3s      faceNormals;
            faces.reserve(tris.size());
            faceNormals.reserve(tris.size());
            for (auto& tri : tris)
            {
                const   real3   normal  =   glm::cross(tri._p[1] - tri._p[0],tri._p[2] - tri._p[0]);
                const   real    len     =   glm::length(normal);
                if (len <= real(1e-12))
                    continue;
                const   Index3  index   =   { indexOf(tri._p[0]),indexOf(tri._p[1]),indexOf(tri._p[2]) };
                if (index[0] == index[1] || index[1] == index[2] || index[0] == index[2])
                    continue;
                faces.push_back(index);
                faceNormals.push_back(normal / len);
                /// 面积加权累积顶点法线
                for (uint k = 0; k < 3; ++k)
                    normalSum[index[k]] +=  normal;
            }
            if (faces.empty())
                return  nullptr;
            for (auto& normal : normalSum)
            {
                const   real    len =   glm::length(normal);
                normal  =   len > real(1e-12) ? normal / len : real3(real(0));
            }

            /// 平滑法线与面法线夹角超过 60 度时按硬边拆分顶点
            using   NormalKey   =   std::array<int64,4>;
            struct  NormalHash
            {
                /// <summary>
                /// 计算哈希值
                /// </summary>
                /// <param name="key">顶点索引 + 量化法线</param>
                /// <returns>哈希值</returns>
                size_t  operator()(const NormalKey& key) const
                {
                    return  size_t(key[0]) * size_t(73856093)
                        ^   size_t(key[1]) * size_t(19349663)
                        ^   size_t(key[2]) * size_t(83492791)
                        ^   size_t(key[3]) * size_t(2654435761);
                }
            };
            using   NormalMergeMap   =   std::unordered_map<NormalKey,uint32,NormalHash>;
            NormalMergeMap  merge;
            merge.reserve(faces.size() * 3);
            floats  poss;
            floats  nors;
            uints   indices;
            poss.reserve(faces.size() * 3 * 3);
            nors.reserve(faces.size() * 3 * 3);
            indices.reserve(faces.size() * 3);

            for (size_t f = 0; f < faces.size(); ++f)
            {
                const   real3   faceNormal  =   faceNormals[f];
                for (uint k = 0; k < 3; ++k)
                {
                    const   uint32  vertex  =   faces[f][k];
                    const   real3   smooth  =   normalSum[vertex];
                    const   real3   normal  =   (glm::length(smooth) > real(0.5) && glm::dot(faceNormal,smooth) >= real(0.5))
                                            ?   smooth : faceNormal;
                    const   VertexKey   nkey    =   vertexKey(normal);
                    const   NormalKey   key     =   { int64(vertex),nkey[0],nkey[1],nkey[2] };
                    auto    itr =   merge.find(key);
                    if (itr != merge.end())
                    {
                        indices.push_back(itr->second);
                        continue;
                    }
                    const   uint32  output  =   uint32(poss.size() / 3);
                    const   real3&  p       =   positions[vertex];
                    poss.push_back(float(p.x));
                    poss.push_back(float(p.y));
                    poss.push_back(float(p.z));
                    nors.push_back(float(normal.x));
                    nors.push_back(float(normal.y));
                    nors.push_back(float(normal.z));
                    indices.push_back(output);
                    merge.emplace(key,output);
                }
            }
            if (indices.empty())
                return  nullptr;

            const   Attrs   attrs   =   {
                FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT),
                FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT)
            };
            Mesh    mesh    =   FEMeshBuilder::makeMesh(_ctx,attrs,poss,nors,{},{},indices);
            if (mesh != nullptr)
                mesh->updateAabb();
            return  mesh;
        }
        /// <summary>
        /// 获取共享的默认材质(实体没有样式颜色时使用)
        /// </summary>
        /// <returns>PBR 材质</returns>
        Material    defaultMaterial()
        {
            /// 无图形设备时(纯数据加载/离屏测试)不能创建 GPU 材质,节点不挂材质
            if (!_ctx.hasDevice())
                return  nullptr;
            if (_material == nullptr)
            {
                _material   =   new FEMaterialPBR(_ctx);
                auto    pbr =   _material->as<FEMaterialPBR>();
                if (pbr != nullptr)
                {
                    auto&   value       =   pbr->data()._value;
                    value._diffuse      =   float4(0.72f,0.74f,0.78f,1.0f);
                    value._emissive     =   float4(0.0f,0.0f,0.0f,1.0f);
                    value._metallic     =   0.0f;
                    value._roughness    =   0.5f;
                    pbr->data().update();
                }
            }
            return  _material;
        }
        /// <summary>
        /// 按实体样式颜色取 PBR 材质(同色共享,颜色写入漫反射)
        /// </summary>
        /// <param name="color">RGB 颜色(0~1)</param>
        /// <returns>PBR 材质,无图形设备时返回 nullptr</returns>
        Material    colorMaterial(const real3& color)
        {
            if (!_ctx.hasDevice())
                return  nullptr;

            const   ColorKey    key =   { int32(std::lround(color.x * 1000.0))
                                        ,int32(std::lround(color.y * 1000.0))
                                        ,int32(std::lround(color.z * 1000.0)) };
            auto    itr =   _materials.find(key);
            if (itr != _materials.end())
                return  itr->second;

            Material    material    =   new FEMaterialPBR(_ctx);
            auto        pbr         =   material->as<FEMaterialPBR>();
            if (pbr != nullptr)
            {
                auto&   value       =   pbr->data()._value;
                value._diffuse      =   float4(float(color.x),float(color.y),float(color.z),1.0f);
                value._emissive     =   float4(0.0f,0.0f,0.0f,1.0f);
                value._metallic     =   0.0f;
                value._roughness    =   0.5f;
                pbr->data().update();
            }
            _materials.emplace(key,material);
            return  material;
        }
    protected:
        /// <summary>
        /// 源文本起始地址(仅在解析期间有效)
        /// </summary>
        const   char*   _data           =   nullptr;
        /// <summary>
        /// 源文本字节数
        /// </summary>
        size_t          _size           =   0;
        /// <summary>
        /// 实体编号到文本偏移的索引
        /// </summary>
        OffsetMap       _offsets;
        /// <summary>
        /// 被样式实体编号到颜色的映射
        /// </summary>
        ColorMap        _styledColors;
        /// <summary>
        /// 几何实体编号到定义节点的映射(装配实例共享)
        /// </summary>
        NodeMap         _definitions;
        /// <summary>
        /// 形状表示到其几何实体列表的映射
        /// </summary>
        RepSolidMap     _repSolids;
        /// <summary>
        /// 装配关系边表
        /// </summary>
        RepEdges        _edges;
        /// <summary>
        /// 已进入装配树的实体编号(用于补齐未装配实体)
        /// </summary>
        FlagsMap        _emitted;
        /// <summary>
        /// 几何实体编号表(按编号升序,保证输出顺序稳定)
        /// </summary>
        uints           _solidIds;
        /// <summary>
        /// STEP 单位到引擎单位(米)的换算比例
        /// </summary>
        real            _unitScale      =   real(1);
        /// <summary>
        /// 默认材质(同一次解析内共享)
        /// </summary>
        Material        _material;
        /// <summary>
        /// 样式颜色材质表(同色共享)
        /// </summary>
        MaterialMap     _materials;
    };
}
