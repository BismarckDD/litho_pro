# MATERIAL_PROCESS_PARITY_PLAN — 对标 SEMulator3D 材料管理与工艺管理

> **一手数据来源**（本机可直接复核，非二手资料）：
> - `C:\SEMulator3D9\apps\SEMulator3DMaterialsDatabase9.vmpd`（139 870 B，DocVersion 9.3.0.0，明文 XML）
> - `C:\SEMulator3D9\apps\SEMulator3DProcessLibrary9.vlib`（1 426 948 B）
> - `C:\SEMulator3D9\docs\Documentation\Content\Components\Libraries\Material\ML_Intro.htm`、`ML_ClassProps.htm`
> - `C:\SEMulator3D9\docs\Documentation\Content\Components\Libraries\Process\PL.htm`
> - `C:\SEMulator3D9\docs\Documentation\Content\Components\Editors\Process\PE_step_list.htm`
> - `C:\SEMulator3D9\docs\Documentation\Content\Modeling\Processes\PM_Sequences.htm`
>
> **调研日期**：2026-10-28 ｜ **文档性质**：设计方案（尚未实现）。
> 标注【已确认】= 由上述 vmpd/vlib/htm 直接解析或代码事实；【设计】= 本方案决策；【推测】= 待验证判断。
> **配套**：`PROCESS_PROPERTIES_DESIGN.md`（vlib 参数矩阵）、`PROCESS_LIBRARY_DESIGN.md`（工艺库 P0 已落地）、`doc/litho-optical-integration.md`（lithorcwa）。

---

## 0. 一句话结论

SEmulator3D 的材料管理是**独立 `.vmpd` 数据库 + 分组树 + 属性联合类型（conductor/dielectric）+ 表达式**，工艺管理是**只读原型库 → 用户条目库二级结构 + 序列/循环 + 变量**，两者由**同一套表达式引擎与引用机制**串起来。

litho_pro 的工艺侧已通过 `PROCESS_LIBRARY_DESIGN.md` 的 P0 补上了类型/条目分离（代码已落地 `src/processlibrary.*`）；**材料侧仍是 `{id, name, color}` 三字段平表**。因此本方案的重心是 **材料侧从零立骨架**，并补工艺侧三件高性价比缺口（反向入库、引用完整性、Sequence 分组），把 SE 最强的两件东西（表达式引擎、多文件库组织）明确列为**暂缓**并预留数据结构位。

---

## 1. 目标与非目标

### 1.1 目标

1. **材料立骨架**：把 `MaterialDefinition` 从三字段升级为「材料条目 + 分组树 + 属性 schema」三层，吸收 vmpd 的属性树与 union 分支结构。
2. **消灭技术债**：删掉靠材料名字猜 `resist` 的判定（§4.1），改为显式字段。
3. **引用完整性**：材料删除/改名时的级联保护，防止出现"工程里引用了不存在的材料"这类静默损坏。
4. **工艺侧补齐**：反向入库（节点→工艺条目）、多库管理位、Sequence 分组视觉容器。
5. **保持契约**：`Snapshot` / `VoxelGrid` 接口承诺不变，工程 JSON v1 仍可读。

### 1.2 非目标（本方案明确不做）

| 不做的东西 | WHY |
|-----------|-----|
| 实现 vmpd/vlib 文件导入导出 | 私有格式含大量 UI 占位与 UI 状态（§2.3），不属于我方资产；只借鉴**结构结论** |
| 完整表达式/变量引擎 | Fast 级原型无消费者；但预留 `expression + value` 双写字段（照抄 vmpd 自己的存法，§7） |
| 材料属性全部落地 | 无消费者的字段（密度/化学式的tbh物理求解）只在 P3 存储，不进 P1 UI |
| 独立外部材料库文件 | 破坏"一个 JSON 打开全部"的现有承诺；列 P4 可选项 |
| Sequence 的 looping（For/Until） | 会打破"每步一个静态不可变快照"的现有契约，见 §8.3 |
| 文件加密 / Master Mode / 序列锁定 | 企业权限体系，超出个人原型范围 |

---

## 2. SEMulator3D 材料管理：已确认事实

### 2.1 载体与定位【已确认】

- 材料库存放在独立 **`.vmpd`** 数据库文件里，**与工艺文件分离**；在 Process Editor 中把工艺与某个材料数据库文件关联，该文件里的材料列表才对工艺步骤可用。
- 多进程(not relevant)。用户可新建库，也可挑选并修改既有库；产品自带一个默认材料库，含"业界标准的材料分组、名称与颜色"。
- **版本策略是硬的**：2012 及更早版本的材料数据库无法在新版中打开。

### 2.2 数据结构【已确认，由 vmpd XML 解析】

```
___DocumentTree  "Material Database" [MaterialTreeRoot]
├── Materials [MainMaterialGroup]
│   └── MaterialGroup: Metals(16) Nitrides(5) Organics(7) Oxides(10) Silicon(5) III_V(1)  = 44
└── Dopants  [MainDopantGroup]
    └── DopantGroup: NType(As,P,Sb) PType(B,Ga,In) Neutrals(Ge,C,Xe)                      = 9
```

每个 Material 的属性树（`___Item[Material]` 下，`___Properties` 四大分支）：

| 分支 | 叶子 | 单位/形态 | 默认库取值统计 |
|------|------|----------|---------------|
| `visualProperties` | `color` | RGB 分量 `___red/green/blue` | 44/44 有值（如 `Si_Xtal`=(255,0,0)，`Resist`=(128,0,128)） |
| | `transparency` | 表达式 0–1 | 44/44 = 0（不透明） |
| | `visibility` | 布尔表达式 | 44/44 = true |
| `physicalProperties2` | `density` → union `massDensity`{`chemicalFormula`, `massDensity`} | g/cm³ | **44/44 取默认分支且未填值（`nan`）** |
| `type` → **union** | `conductor`：`bulkResistivity`、`metal_workfunction`、`sizeCorrection`→union{`none`\|`exponential`{`surfaceCorrection`,`meanFreePath`}}、`contactResistivities`（对每种其他 conductor 的界面值） | Ohm-cm / eV / Ohm-cm² | 16 个 conductor（`Cu`: ρ=1.72e-6, wf=4.6） |
| | `dielectric`：`dielectricConstant_` | 无量纲，≥1 | 28 个 dielectric（`Si_Xtal`=11.7、`SiO2_TEOS`=3.5、`Resist`=25） |
| `structuralProperties` | `materialStructureType` → union{`isotropicMatTable` \| `cubicAnisotropicMatTable`} | 各向异性刻蚀/生长率表 | **44/44 = isotropic 且为空表** |

节点元数据：每个材料带 `UUID`；`___Properties` 含 `ID`、`OrderUsed`、`VersionNumber=9.3.0.0`、`isEnable`。

> **一个关键观察**：默认库里 `massDensity` 全是 `nan`、各向异性结构表全是空、`sizeCorrection` 全是 `none`。这说明 vmpd 的**核心资产就是"分组 + 颜色 + 导电类型 + 介电常数/电阻率"**，其余 Advanced 表是用户在 Material Editor 里按项目填的。我们不必为那几张空表付出早期成本。

### 2.3 管理语义【已确认，由 htm 文档】

| 能力 | 事实 |
|------|------|
| 层级可增 | 右键 Add：`Main Material Group` / `Main Dopant Group` / `Material` / `Material Group`；组可以有子组 |
| **组作为选择器** | 若某组内若干材料在先前沉积步骤中出现过，后续刻蚀步骤可直接指定该**组**，则该组中所有已出现的材料都会被作用。**这是组的核心实用价值** |
| 复制改 | 支持 copy-paste 一个材料再改，便于创建属性相近的新材料 |
| 命名约束 | 全局唯一（不同组不能同名）、仅字母数字下划线、区分大小写、保留名 `Air`/`Void` 不可创建 |
| Variables | 材料属性（介电常数、扩散等）可用变量与表达式定义；库中暴露的变量可在 process/analysis 文件中使用 |
| Comment | 注释可挂在**数据库根**（注释整个库）或**单个材料**上 |
| 安全 | Master Mode（主密码）、File Encryption、Sequence Locking |
| UI | Material List / Material Properties / Variables / Comment Editor / 工具栏，全部可停靠；列表可切显示 Color、Type 列 |
| 标定配套 | `apps/ResistivityCalibrator.xlsx` 用于标定几何相关电阻率 |

---

## 3. SEMulator3D 工艺管理：已确认事实

### 3.1 二级库结构【已确认】

| 级 | 名称 | 性质 | 对应 litho_pro |
|----|------|------|----------------|
| 一级 | **Step Primitives Library** | **只读**原型清单，含当前版本全部工艺原型（即 `PROCESS_PROPERTIES_DESIGN.md` 里的 51 种类型） | `ProcessTypeDefinition`（`builtinTypes()`） |
| 二级 | **Process Library** | 用户添加/复制/重命名/定制默认值的条目（vlib 默认 140 项） | `ProcessEntry` |

- 同一原型可重复加入 Process Library 多次，各自定制重命名（文档示例：Etch 原型出现三次，各代表一种 Etch Type）——**与我们已实现的"同类型多条目"一致，属互相印证**。
- Properties 面板中的取值 = 之后拖入 Process Editor 的新步骤的**默认值**——对应我们的 `effectiveParameters()`。
- **反向入库**：可Copy Process Editor 里的步骤，粘贴回 Process Library，**且保留其中的 Materials / Wafer 定义**。→ 这是我们目前没有的能力，见 §8.1。
- 多个 `.vlib` 文件可并存，通过 `Tools > Options` 设定默认工艺库。

### 3.2 Process Editor 步骤列表【已确认】

电子表格式顺序视图，用户可右键列头配置显示列：

`Lock` | `Action` | `Name` | `Skip this Step If` | `Materials` | `Dopants` | `Depth` | `Mask Name` | `Mask Polarity` | `Wafer Name` | `Wafer Side` | `Lateral Ratio` | `Parameter Name` | `Comment`

搜索只搜**当前显示的列**（除非用 refined search）。这个"步骤列表即主视图"的形态，与我们把"工作台 Canvas 作为主视图"是**路线差异**，见 §9。

### 3.3 Sequence / 循环 / 条件【已确认】

- **Sequence**：步骤可有子步骤形成层级；可框选相邻多步 `Create Sequence`，或先建空 Sequence 再拖入。
- **Looping**：`For Loop`（迭代次数表达式）/ `Until Loop`（直到条件满足，含 `Maximum Iterations Fail Safe`）；循环内自动变量 `AutoLoopIndex`（可改名）。文档给的应用示例正是 **DRIE 的 etch/deposit 循环**，用自动变量 `THK_Si` 作为 Until 条件。
- **Save Type**：`Save All Steps` / `Save Every N Loops` / `Safe Wafer at End`；每次迭代成为编号子步（如 2.1.1、2.1.2）。
- **条件跳过**：`Skip this step if`（表达式）、`Skip this step if mask has no data`（版图无对象则跳过）。
- **Wafer**：步骤指派给某个 Wafer，并可指定 Wafer Side（正/背面）——vlib 中 `wafer` 参数覆盖 42/51 类。

---

## 4. litho_pro 现状差距矩阵

### 4.1 材料侧【已确认】（对比对象 `src/processmodel.h:8`、`src/mainwindow.cpp:69/847/1882`）

| SE 能力 | litho_pro 现状 | 差距等级 |
|---------|---------------|---------|
| 独立材料库文件 | 无；材料数组内嵌工程 JSON | 中（故意保留，§1.2） |
| 分组树（组可嵌套） | 无；两个平表 `m_materialTable` / `m_resistTable` | **高** |
| 组作为选择器 | 无；`etch.target` 单选一个 ID | 中 |
| 视觉三属性（色/透明度/可见性） | **透明度与可见性已存在**，但作为渲染会话状态（`render.materials[].opacity`）挂工程，不在材料定义上 | 中 |
| 物理属性（化学式/密度） | 无 | 低（无消费者） |
| 材料类型 union（conductor/dielectric） | 无 | 中（可作新的分类轴） |
| 结构表（各向异性） | 无 | 低（SE 默认库也是空表） |
| 变量/表达式 | 无 | 低（暂缓） |
| 注释 | 无 | 低 |
| 全局唯一命名约束 | 弱：只校验 ID 不重复 + 名字非空 | 低 |
| 引用完整性 | 无。删除材料不检查是否被节点参数/已有快照引用 | **高（工程卫生）** |
| **resist 判定** | **靠 `kind` 字段，缺失时按名字包含"光刻胶"/"resist"猜**（`mainwindow.cpp:858-862`） | **高（bug 级债）** |

### 4.2 工艺侧【已确认】（对比对象 `src/processlibrary.*`、`PROCESS_LIBRARY_DESIGN.md`）

| SE 能力 | litho_pro 现状 | 差距等级 |
|---------|---------------|---------|
| Primitives（只读类型表） | ✅ `builtinTypes()` 编译期内置 | — |
| Process Library（用户条目） | ✅ `ProcessEntry` + QSettings v2 + v1 迁移 | — |
| 同原型多条目、各自定制 | ✅ `makeEntryFromType()` 支持 | — |
| 变体分支 `type` 选择器 | ✅ `variantKey` + `VariantBranch{live}` + `visibleWhen` | — |
| Properties 值作为新步骤默认 | ✅ `effectiveParameters()` | — |
| **反向入库**（节点 → 条目） | ❌ | **高（低成本高回报）** |
| 多库文件 / 默认库 | ❌ 单份 QSettings | 中 |
| 多 Wafer / Wafer Side | ❌ 单晶圆 | 低 |
| Sequence 层级分组 | ❌ 扁平画布 | 中 |
| Looping / 自动变量 | ❌ | 低（会破坏快照契约，§8.3） |
| 条件跳过 `skipIf` | ❌（已在 PROCESS_LIBRARY_DESIGN 中留扩展位） | 低 |
| 步骤列表视图 | ❌ 用 Canvas（路线差异） | — |
| 文件加密 / 锁定 | ❌ | 低（非目标） |

---

## 5. 目标架构（材料侧）

### 5.1 三层对象

| 概念 | vmpd 对应 | litho_pro 落点 | 职责 |
|------|----------|---------------|------|
| **材料分组** MaterialGroup | `MaterialGroup`（可嵌套） | `MaterialGroup` | 树的容器节点；P2 起可作为参数选择器（§5.5） |
| **材料条目** MaterialEntry | `Material`（44 个） | `MaterialEntry` | 稳定 key + 显示名 + 视觉属性 + 角色 + 物理/电学属性（union） |
| **运行时材料** MaterialDefinition | — | `MaterialDefinition`（保留） | **不变**：`{int id, name, color}`，喂给 `VoxelGrid` 与渲染 |

> **为什么保留 `MaterialDefinition` 不动**：`VoxelGrid::m_cells` 是 `QVector<int>`，快照压缩也基于 int materialId。把材料标识换成字符串会让体素内存与序列化体积翻倍，违反 README「保持 `Snapshot` 和 `VoxelGrid` 接口」的承诺。
> **因此引入稳定 `key`（字符串）用于交换与引用，`id`（int）用于运行时**：加载工程时建立 `key ↔ id` 映射表。

### 5.2 C++ 草图

```cpp
// materiallibrary.h（新增，纯数据，不依赖 Qt Widgets）

// 材料语义角色。当前 UI 用它在 combo 里分流：
//   Bulk  -> 基底/沉积/刻蚀目标（ParamKind::MaterialRef）
//   Resist-> 涂胶/曝光胶/刻蚀掩膜（ParamKind::ResistRef）
enum class MaterialRole { Bulk, Resist };

// 视觉属性：现有渲染会话状态的材料化落点（render.materials[].opacity 上提）
struct VisualProperties {
    QColor color;
    double transparency = 0.0;   // 0 = 不透明（vmpd 同义）
    bool visible = true;         // vmpd: visibility
};

// 物理属性：SE 有、当前无消费者；P1 仅存 Group 名，P3 再填值
struct PhysicalProperties {
    QString chemicalFormula;     // vmpd: chemicalFormula（有语法，可推断化学计量比）
    double massDensity = 0.0;    // g/cm3；0 = 未填（vmpd 默认 nan）
};

// 电学属性 union：严格照抄 vmpd 的 type 分支结构
struct SizeCorrection {
    bool exponential = false;    // vmpd union: none / exponential
    double surfaceCorrection = 0.0;  // Ohm-cm
    double meanFreePath = 0.0;       // nm
};

struct ConductorProperties {
    double bulkResistivity = 0.0;    // Ohm-cm
    double metalWorkFunction = 0.0;  // eV
    SizeCorrection sizeCorrection;
    // QHash<QString /*other material key*/, double> contactResistivity;  // P3
};

struct DielectricProperties {
    double dielectricConstant = 1.0; // >= 1，无量纲
};

struct MaterialProperties {
    VisualProperties visual;
    PhysicalProperties physical;
    bool conductor = false;          // union 判别式（vmpd: ___activeMember）
    ConductorProperties conductorData;
    DielectricProperties dielectricData;
    bool anisotropic = false;        // P3：vmpd cubicAnisotropicMatTable 占位
};

struct MaterialEntry {
    QString key;              // 稳定标识，如 "si.xtal"；新增，用于引用与将来交换
    QString name;             // 显示名（现有 name）
    MaterialRole role = MaterialRole::Bulk;
    QString groupKey;         // 所属分组
    MaterialProperties properties;
    QString comment;          // P3：材料级注释（vmpd Comment Editor）
};

struct MaterialGroup {
    QString key;
    QString name;
    QString parentKey;        // 空 = 根级组
};

class MaterialLibrary {
public:
    const QVector<MaterialGroup>& groups() const;
    const QVector<MaterialEntry>& entries() const;
    const MaterialEntry* findByKey(const QString& key) const;
    const MaterialEntry* findById(int id) const;

    // key <-> int id 双向映射（工程加载时构建）
    int idFor(const QString& key) const;
    QString keyFor(int id) const;

    QVector<MaterialEntry> matches(const QString& groupKey) const;  // 组展开：含子组递归
    bool referencesIn(const QVariantMap& params) const;             // 引用完整性检查

    bool loadSettings(QSettings&);            // 跨工程共享的库 UI 状态，P3
    bool saveSettings(QSettings&) const;
    QJsonArray toJson() const;                // 工程 JSON（兼容 v1）
    bool fromJson(const QJsonArray&, QString* error);  // v1 缺字段按默认值补齐
};
```

### 5.3 解决 resist 判定技术债

【设计】现状：

```cpp
// mainwindow.cpp:858-862（隐患）
const QString kind = object.value("kind").toString();
if (kind == "resist"
    || (kind.isEmpty()
        && (material.id == 3
            || material.name.contains("光刻胶")
            || material.name.contains("resist", Qt::CaseInsensitive)))) {
    resistIds.insert(material.id);
}
```

只要用户把材料改名叫"我的光刻胶 A"还行，改成"PMMA"就**漏判**，改成"硅-XX-resist-测试"就**误判**。

**改为**：`MaterialEntry::role` 显式字段。迁移规则：读 v1 工程时若无 `role`，沿用现有启发式生成初值，**落盘即写入显式 `role`**（一次性收敛），之后不再猜。WHY：启发式只应存在于兼容读取路径，不应存在于新写的判断逻辑里。

> 【推测】更深一层：SE 其实**没有光刻胶概念**——`Resist` 在 vmpd 里就是一个放在 `Organics` 组的普通 dielectric（k=25），光刻胶的身份由工艺步骤语义（`Deposit` + `ExposeMaterial`）决定。我们保留独立的 `ResistRef` 分流是**UI 层的有用约束**（别让人在"基底材料"里选光刻胶），但它不需要两个平表来表达——一个 `role` 字段足够，且能与 SE 的"单树"形态对齐。这条路径是本方案的首选，因为它同时消灭了双表重复逻辑。

### 5.4 分组：先做容器，后做选择器

【设计】分两步，避免一次性改求解器语义：

- **P1 分组作为组织单位**：树形列表 + 折叠 + 按组过滤 combo。不改变任何求解行为，`etch.target` 仍是单选 `MaterialRef`。
- **P2 组作为选择器**（对齐 §2.3 的核心语义）：`etch.target` 从 `MaterialRef` 升级为 `MaterialOrGroupRef`，选中组时求解器在实际已出现的材料集合上展开。
  - **WHY 要推迟**：这会改变 Snapshot 的语义平面——"刻蚀一个组"意味着一次步骤作用于多个材料 ID，需要先明确三个问题：同深度还是分别控制、成员间是否相互遮挡、未出现成员是否忽略。放在 P1 稳定之后更安全。

### 5.5 引用完整性

【设计】新增 `MaterialLibrary::referencesIn()`，在两处调用：

1. **删除材料前**：扫描所有节点参数（`MaterialRef`/`ResistRef` 键）与工艺条目预设参数；命中则阻止并提示来源节点名。
2. **加载工程后**：校验所有 `*Ref` 参数指向存在的 key；孤引用降级为"无效材料"并在诊断区列出，**不静默丢节点**。

WHY：现有 `readMaterials()` 只校验 ID 重复与名字非空（`mainwindow.cpp:2032-2046`），材料删除路径没有反向检查，容易造出打开就失败的工程。

---

## 6. 目标架构（工艺侧补齐）

工艺库主干已由 `PROCESS_LIBRARY_DESIGN.md` P0 落地，**不推倒重来**，只补三件：

### 6.1 反向入库（节点 → 工艺条目）【设计】

对齐 §3.1 的 "copy from Process Editor → paste into Process Library"。在节点右键菜单加"保存为工艺条目…"：

```cpp
ProcessEntry ProcessEntryFromNode(const WorkflowNodeItem& node) {
    ProcessEntry e;
    e.typeId = node.typeId;
    e.displayName = node.title;            // 默认带过来，用户可改
    e.entryId = uniqueEntryId(e.typeId);   // 如 "etch.custom-3"，复用 makeEntryFromType 的防重逻辑
    e.enabled = true;
    e.builtin = false;
    // 只存与该类型 schema 默认值的差异，避免把无关键也固化成默认值
    e.presetParameters = diffAgainstDefaults(node.typeId, node.parameters);
    return e;
}
```

**WHY 优先做**：成本极低（复用现有 `ProcessEntry` 与 `effectiveParameters`），却直接兑现"实践中调好的一套参数 → 沉淀为可复用条目"这个工艺管理最有价值的工作流，也是 DEMO 最好讲的一段。

### 6.2 多库管理位【设计】

现状是单份 QSettings 全局条目。最小改动：QSettings 键从 `processLibrary/v2/entries/...` 升为 `processLibrary/v3/profiles/<profileName>/entries/...`，保留一个 `"default"` profile 语义不变，UI 只加"另存为/切换"（首版可只做 profile 选择 + 默认一条）。

**明确推迟完整多文件 .vlib 机制**——我们还没有"不同项目用不同工艺集合"的真实痛点，提前做只会增加"当前用的是哪个库"的心智负担。

### 6.3 Sequence：只要容器，不要 loop

【设计】做一个**视觉/语义容器** `Sequence`，可折叠、可作为整体移动删除，**展开后仍是 flat 的执行序列**：

- ✅ 提供：层级显示、折叠、批量操作、参数面板分组。
- ❌ 不做：For/Until 循环、AutoLoopIndex 自动变量、Save Every N Loops。

**WHY 不做 loop**：现有契约是「每个成功步骤一个不可变快照 + 步骤条与时间线一一对应」（README 已实现条目 24、30）。循环会把步骤数变成运行期动态结果，`Snapshot` 数组长度、`tests/test_processmodel.cpp` 的步骤断言、结果页的步骤跳转全部要跟着变。这是**契约级变更**，收益（DRIE 演示）配不上成本。**如果将来真要 DRIE，更省的做法是在工作流里展开 N 个节点并用 boarded UI 批量生成，而不是引入循环语义。**

---

## 7. 共性基础设施：表达式与变量

【设计】暂缓实现，但**数据结构现在就按 SE 的方式留好**，将来接入不必改 schema。

SE 在 vmpd 里的实际存法【已确认】：每个叶子属性**同时**存 `___expression`（字符串）与 `___lastKnownValue`（数值），例如 `Cu` 的 `bulkResistivity`：`___expression="1.72e-6"`、`___lastKnownValue="1.72e-06"`。

照抄这个双槽 хранение：

```cpp
struct ScalarProperty {
    double value = 0.0;        // 当前求值结果 / 纯数值输入
    QString expression;        // 非空时表示表达式来源（P4 才启用求值）
};
```

首版只用 `value`，`expression` 恒为空串。WHY：这样 P4 引入求值引擎时不用迁移任何已存工程；而如果现在只存裸 double，将来就要写数据迁移。

---

## 8. 持久化与兼容

### 8.1 工程 JSON

`materials` 数组按**追加可选字段**演进，`format/version` 保持 `LithoProProject`/1 不升版（与 `PROCESS_LIBRARY_DESIGN.md` §7.3 同一理由：升 version 会让旧版本拒载，而本次是加字段不是改语义）。

```json
{
  "id": 1,
  "name": "硅 (Si)",
  "color": "#6885A5",
  "key": "si.xtal",
  "role": "bulk",
  "group": "silicon",
  "properties": {
    "transparency": 0.0,
    "visible": true,
    "conductor": false,
    "dielectricConstant": 11.7
  }
}
```

- **读取**：`key`/`role`/`group`/`properties` 全部可选；缺失时 `key` 由 `id` 生成（如 `"legacy.1"`）、`role` 按 §5.3 启发式一次性迁移、`group` 取默认组、`properties` 取 schema 默认值。
- **保存**：新字段写出，旧 `"id"/"name"/"color"` 键名**逐字不变**——保证 v1 可读。

### 8.2 材料库存放位置

【设计】**继续内联工程 JSON**，不引入独立库文件。

WHY：① 现在材料是个位数规模、每个工程自制的，"一个 JSON 包含一切"的价值远大于跨工程复用；② 外部库会引入"打开工程时材料库丢失"的新失败模式，而这个失败模式对 DEMO 是致命的；③ SE 之所以用独立 `.vmpd`，是因为它的材料库是**企业级共享资产**（服务几十个工艺文件），我们尚未到达那个阶段。

若将来真需要，**最小代价路径**是在工程 JSON 加 `materialSource: {file, hash}`，工程仍存一份快照副本用于离线打开——列 P4。

### 8.3 存储成本预估

SE vmpd 里每个材料节点约 30 个 XML 元素；我们每个材料只落约 10 个字段。以 10 个材料估算，JSON 增加约 1–2 KB，对现有工程文件体积可忽略。

---

## 9. 路线差异：步骤列表 vs 工作流画布

【设计】**明确不移植 SE 的"电子表格步骤列表"作为主视图。**

SE 用 Excel 式步骤列表，是因为半导体工艺天然是**顺序**的；那里的一步 DAG 分支要靠 Sequence + Wafer 变通表达。litho_pro 的 Canvas DAG（单输入/多输出/禁环/正交走线）在表达"分支节点分别继承父节点快照"这类情形上更强，且这是 README 已实现条目的核心卖点。

**但把两件东西拿过来**（都是低成本高收益）：

1. **可配置列的信息密度**：SE 的步骤列表让用户一眼看到 `Materials / Depth / Mask / Wafer / Lateral Ratio`。我们节点卡片目前只显示 `basicPropertiesFor()` 的前几项 → 允许用户在节点属性里勾选"卡片显示哪些字段"，持久化到工程。
2. **步骤级注释**：SE 的 `Comment` 列 → 节点加备注字段，画布上可选显示。

---

## 10. 分阶段落地路线

| 阶段 | 内容 | 验收标准 |
|------|------|---------|
| **P0 消除材料技术债**（建议立即） | `MaterialEntry` + `role` 显式字段，替换名字猜 resist；读取期一次性迁移并落盘；补**引用完整性**检查（删除前扫描 + 加载后校验孤引用）；材料名唯一性校验加强 | 现有 4 个默认材料的 demo 工程加载后 `role` 全部显式；改名为"PMMA"仍正确识别为 resist；删除被引用材料被阻止并给出来源；`tests/test_processmodel.cpp` 原样通过 |
| **P1 材料分组树 + 属性面板** | `MaterialGroup` 树 + `MaterialProperties`（视觉三属性 + conductor/dielectric union）；library 对话框改左树右属性；`transparency`/`visible` 与现有渲染状态合并为材料默认值的可覆盖项；工艺侧补**反向入库** | 树可增删改移动；新建材料的 union 切换正确；现有 render opacity 覆盖语义不变（会话覆盖 > 材料默认）；反向入库生成的条目拖入后参数与原节点一致 |
| **P2 组作为选择器 + Sequence 容器** | `etch.target`（可评估是否扩展到 deposition）支持 `MaterialOrGroupRef`；Sequence 视觉容器（折叠/批量操作），执行期 flatten | 选中"Metals"组时只作用于已出现成员；Sequence 折叠/展开不改变仿真结果顺序；快照逐位一致回归 |
| **P3 元数据完善 + 多 profile** | `chemicalFormula` / `massDensity` / `contactResistivity` / 各向异性表占位；步骤级 Comment；工艺库 profile；节点卡片可配列 | 新字段往返无损；无消费者字段标注为"仅存储"；旧工程仍能打开 |
| **P4（可选）** | 表达式求值引擎（`ScalarProperty::expression` 启用）；外部材料库文件 + `materialSource`；Sequence 循环重新评估 | 表达式求值结果与直接数值一致；缺外部库文件时用工程内副本兜底 |

### 各阶段不建议做（再次强调）

- P0–P1 **不要**改 `VoxelGrid` / `Snapshot` 的存储与接口；
- P0–P2 **不要**升 `format/version`；
- 全流程 **不要**把 `MaterialDefinition` 的 `int id` 换成字符串主键。

---

## 11. 测试计划

1. **材料库层**：树 CRUD + 移动 + JSON round-trip；`key ↔ id` 映射双向一致；组递归展开正确。
2. **兼容层**：v1 工程（无 `key`/`role`/`group`）加载 → 结果无损 → 落盘后字段齐全；启发式 resist 初值与现状一致（回归锁定旧行为）。
3. **引用完整性**：删除被引用材料被阻止；孤立引用加载后进入诊断而非崩溃；改名后引用的 引用同步。
4. **union 层**：conductor↔dielectric 来回切换不丢另一分支的历史值（对齐 vlib"分支外参数保留不参与计算"的行为）。
5. **反向入库**：节点 → 条目 → 新拖节点，参数逐字段相等（`diffAgainstDefaults` 的对称性）。
6. **回归**：`tests/test_processmodel.cpp`、`tests/test_processlibrary.cpp` 全通过；demo 工作流（基底→沉积→涂胶→曝光→刻蚀 A/B）快照指标与 P0 前逐位一致。

---

## 12. 风险登记

| 风险 | 影响 | 缓解 |
|------|------|------|
| 引入材料树后 UI 复杂度上升，与"最小范围"偏好冲突 | 中 | P1 的树只做组织单位，不改任何求解语义；可只做一层分组，子组推迟 |
| `role` 迁移判断错误，把某材料错判为非 resist | 低 | 迁移只在读取旧文件时发生一次；UI 允许手工改 role；迁移后参数过滤显式可见 |
| 组作为选择器（P2）改变快照语义 | 中 | P2 排在 P1 行为稳定之后；配合"快照逐位一致"回归门禁 |
| 借鉴 vmpd 结构被误读为要兼容其格式 | 低 | §1.2 已明示不做导入导出；文档全程只谈结构结论 |
