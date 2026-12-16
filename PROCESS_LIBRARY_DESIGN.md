# PROCESS_LIBRARY_DESIGN — LithoPro 工艺库设计

> **依据**：`PROCESS_PROPERTIES_DESIGN.md`（2026-10-28，SEMulator3D 9.3 vlib 140 工艺项 / 51 工艺类型解析）+ 当前代码（`src/processmodel.h`、`src/mainwindow.cpp`、`src/workflowcanvas.h`、工程 JSON 存盘逻辑）。
> **文档性质**：设计方案（尚未实现）。标注【已确认】的为代码/既有文档事实；标注【设计】的为本方案决策；标注【推测】的为待验证判断。
> **配套**：光刻成像物理的接入见 `doc/litho-optical-integration.md`（lithorcwa）；参数对照与缺口清单见 `PROCESS_PROPERTIES_DESIGN.md` §7。

## 0. 一句话结论

把当前"5 个写死工艺类型 + 启用/重命名"的扁平工艺库，升级为 **工艺类型（ProcessType，带参数 schema）/ 工艺项（ProcessEntry，带预设参数）分离、schema 驱动 UI** 的结构，吸收 vlib 的三层参数结构与同族同构关系；物理求解器保持 Mock 不变，为 lithorcwa 与后续工艺族留出变体层扩展位。

## 1. 设计目标与非目标

### 1.1 目标

1. **结构吸收**：落地 `PROCESS_PROPERTIES_DESIGN.md` §3 的参数三层结构（公共流程层 → 工艺语义层 → 子模型变体层）与 §4 的工艺族同构关系。
2. **类型/条目分离**：对应 vlib 的"51 种类型 / 140 个条目"，允许同一工艺类型存在多个预设条目（如"浅槽刻蚀"与"深硅刻蚀"都是 Etch），调色板按条目展示。
3. **schema 驱动**：参数表单、默认值、校验、材料库/光刻胶库过滤全部由声明式 schema 生成，消除 `mainwindow.cpp` 中按类型写死的控件组与 `defaultParameters()` 硬编码。
4. **兼容不破坏**：工程 JSON（`LithoProProject` v1）、`Snapshot`/`VoxelGrid` 接口承诺、现有参数键名（`material`/`thickness`/`resist`/`depth`/…）全部保持。
5. **扩展位明确**：变体层（`type` 选择器）与新工艺族（掺杂/扩散、量测、晶圆操作）按 §9 分阶段预留，避免再次推倒重来。

### 1.2 非目标（本设计明确不做）

- 不实现 vlib 的分析/量测、电学/网表、输入输出、脚本族的求解能力（§4 后四行）——只留类型注册位。
- 不做 SEMulator3D vlib XML 的兼容导入导出。【设计】vlib 含大量 UI 占位与私有参数（§2），格式不属于我方资产，只借鉴其结构结论。
- 不改变任何 Mock 求解器的物理行为（P0 阶段行为等价重构）。
- 不引入运行时脚本（`CustomPython` 类）能力。

## 2. 现状盘点（已确认）

| 事实 | 位置 | 说明 |
|------|------|------|
| 工艺类型写死为枚举 6 值 | `workflowcanvas.h:11` | `Substrate, Deposition, Coat, Exposure, Etch, Planarization` |
| 工艺库仅 5 条目 | `mainwindow.cpp:1439` | `Substrate` 不进调色板，新建工程时自动创建唯一首节点 |
| 库配置 = 启用 + 重命名 | `configureProcessLibrary()` | 持久化在 QSettings `processLibrary/<int>/name|enabled`，作用于**类型** |
| 节点参数 = QVariantMap | `defaultParameters()` | 键名：`material thickness strip resist source wavelength dose sidewallAngle edgeRoughness pattern pitch opening target depth depthNonuniformity sidewallRoughness overPolish` |
| 工程 JSON | `saveProjectFile()` | `format=LithoProProject, version=1`；节点存 `type`(int) + `parameters`(JSON) |
| 参数编辑器按类型写死 | `mainwindow.h:115–137` | 每个类型一组 `m_*` 控件，`buildNodeEditor()` 手工排布 |
| 求解分发按类型 if/else | `mainwindow.cpp:2374–2404` | 调用 `applyDeposition/applyCoat/applyExposure/applyEtch/applyPlanarization` |
| `EtchParameters.resistLoss` 被硬编码为 1 | `mainwindow.cpp:2396` | UI 无对应控件，属"参数在结构体里但库层未暴露" |
| `LithographyParameters`/`applyLithography` 是遗留合并步骤 | `processmodel.h:123` | UI 已拆分为涂胶 + 曝光两步；保留在 API 但库层不再对应条目 |
| 单位约定 | README | 参数以 nm 输入，50 nm/voxel；`pitch/opening` 在存参数时是 nm，进求解器时 ×1/50 |

## 3. 概念模型：三层对象（类型 / 条目 / 实例）

| 概念 | vlib 对应 | litho_pro 落点 | 职责 |
|------|----------|---------------|------|
| **工艺类型 ProcessType** | 51 种工艺类型 | `ProcessTypeDefinition`（编译期内置表） | 承载参数 schema、变体分支、求解器绑定；不可增删 |
| **工艺项 ProcessEntry** | 140 个工艺项（步骤名） | `ProcessEntry`（可编辑列表） | type + 显示名 + 预设参数覆盖 + 启用状态；调色板按条目显示 |
| **节点 NodeInstance** | 流程图中的步骤实例 | `WorkflowNodeItem`（现状不变） | 工作台上拖入的实例，保存自己的参数值（初值来自条目预设） |

【设计】为什么拆开：现状的"启用/重命名"语义其实是条目级的（用户想改的是调色板里那一行叫什么、显不显示），但数据模型挂错了层（挂在类型上）。vlib 的 140/51 结构证明"同类型多条目"是真实需求（库内 `Sequence` 21 个实例、`Deposit` 16 个实例）。拆开后：

- 同一类型可有多个条目：`etch.浅槽`（depth=50）与 `etch.深硅`（depth=500）并列出现在调色板；
- 节点从条目创建时继承预设参数，之后与条目解耦（现状：从类型创建取 `defaultParameters()`，行为一致）；
- 类型表是代码资产，条目表是用户配置——**WHY**：类型 schema 随求解器演进必须与代码同步，条目是使用习惯应可持久化、可恢复默认。

【设计】ProcessType 支持**父工艺 / 子工艺**两级结构：`isGroup=true` 的父工艺只负责组织层级，不生成工艺项或节点；具体子工艺通过 `parentTypeId` 归属父工艺，各自持有独立参数 schema。参数集和停止机制不同的模型（如平坦化 Reference / Stopping）应拆为子工艺，不再用同一节点内的变体下拉框混合表达；`variantKey` 仅保留给同一工艺内部共享大部分参数的轻量分支。

## 4. 参数三层结构（映射 §3 到 litho_pro）

| 层 | vlib | litho_pro 设计 | 承载 |
|----|------|---------------|------|
| 公共流程层 | `stepName` `stepAction` `skipIf` `skipMask` | 条目/节点的 `title`（显示名）+ `enabled`（仅条目）；`skipIf` 留扩展位【设计】 | "这一步叫什么、显不显示" |
| 工艺语义层 | §2 六类：材料 / 几何 / 掺杂 / 工艺物理 / 掩模 / 分析 | `ParamSchema.category` 六类同名映射（掺杂类当前为空，留位） | "这一步做什么" |
| 子模型变体层 | `type`/`implantType`/`operation` 选择器分支 | 每族一个 `variantKey`（如 `etch.profile`），分支参数用 `visibleWhen` 条件显隐 | "用哪个模型做" |

【设计】变体参数的序列化策略（对齐 vlib"只有所选分支内参数才生效"）：

- 分支外参数**保留存储、不参与求解**——切回分支不丢历史值，与 vlib 行为一致；
- 工程 JSON 中旧节点没有变体键时按该类型的**默认分支**解释（见 §7.3 兼容规则）。

## 5. 工艺族与工艺类型清单（当前范围）

按 §4 同构关系把现有 6 个 legacy 工作流步骤归族；平坦化进一步拆为一个父工艺和两个具体子工艺。ID 为稳定字符串（工程 JSON 用），legacy 枚举用于兼容。

| 族 | 类型 ID | legacy 枚举 | 求解器绑定 | 变体键（分支） | 备注 |
|----|---------|------------|-----------|---------------|------|
| 晶圆设置 | `substrate.setup` | `Substrate` | `reset()` | — | 自动建首节点，**不进调色板**（保持现状） |
| Deposition（沉积） | `deposition` | `Deposition` | `applyDeposition()` | `mode`: `conformal`(默认) / `planarizing`(预留) | 父工艺组；对应 `Deposit`；`strip` 保留（vlib 无直接对应，流程语义见 §7.1） |
| Deposition（沉积） | `deposition.conformal` / `deposition.planar` | `Deposition` | `applyDeposition()` | — | 共形 / 平面沉积；`smoothing`/`straight`/`visibility` 为预留（`available=false`） |
| Deposition（沉积） | `coat` | `Coat` | `applyCoat()` | — | Resist Coat 涂光刻胶；语义 = 光刻胶的平面化沉积（§7.1 已对齐 vlib `Deposit.type=planarizing`） |
| Lithography（光刻） | `exposure` | `Exposure` | `applyExposure()` | `imaging`: `mockTemplate`(默认) / `rcwa`(预留) | 父工艺组；对应 `ExposeMaterial` 的 `mask`+`lithography` 子树 |
| Etch（刻蚀） | `etch` / `etch.basic` / `etch.straight` / `etch.taper` | `Etch` | `applyEtch()` | Basic 带 `profile`: `straight` / `taper`(默认) | 父工艺组 `etch`（旧工程/旧库 typeId 解析到默认子工艺 `etch.basic`）；Straight/Taper 共用同一 schema 仅轮廓默认值不同；对齐 Coventor 命名 |
| Etch（刻蚀） | `etch.profile` / `etch.sweep` / `etch.crystal` / `etch.multi` | — | — | — | 预留（`available=false`），对齐 Coventor；P3 整族接入 |
| CMP（化学机械抛光） | `planarization` | `Planarization` | — | — | 父工艺组，仅组织层级，不可实例化；命名对齐 Coventor vlib 的 `CMP` |
| CMP（化学机械抛光） | `planarization.reference` | `Planarization` | `applyPlanarization()` | — | Reference CMP（参考面停止）：最低顶面参考停止；对应旧 `stop=lowestPlane` |
| CMP（化学机械抛光） | `planarization.stopping` | `Planarization` | `applyPlanarization()` | — | Stopping CMP（停止层抛光）：指定材料层停止；对应旧 `stop=onMaterial` |
| Doping（掺杂） | `doping.implant` / `doping.diffusion` | — | — | — | 预留（`available=false`），对齐 Coventor `Doping / Implant / Diffusion`；P3 整族接入 |

【设计】`LithographyParameters`/`applyLithography` 不注册为工艺条目（遗留 API，涂胶+曝光已替代）；`EtchParameters.resistLoss` 升格为 `etch` schema 正式参数（默认 1，见 §6.4），消除"结构体有、UI 无"的暗参数。

### 5.1 各类型参数 schema

图例：类别 = 材料 M / 几何 G / 工艺物理 P / 掩模光刻 L / 流程 F / 分析 A；"vlib" 为对照（§7.1）。

#### `substrate.setup` — 设置基底

| key | 标签 | 类别 | 类型/单位 | 默认 | vlib |
|-----|------|------|----------|------|------|
| `material` | 基底材料 | M | MaterialRef | 1 | `WaferSetup.material` |
| `thickness` | 基底厚度 | G | Int / nm | 300 | `WaferSetup.thickness` |

#### `deposition` — 材料沉积

| key | 标签 | 类别 | 类型/单位 | 默认 | vlib / 说明 |
|-----|------|------|----------|------|------|
| `mode` | 沉积模式 | P | Enum: conformal/planarizing | conformal | `Deposit.type`；变体键 |
| `material` | 薄膜材料 | M | MaterialRef | 2 | `Deposit.material` |
| `thickness` | 膜厚 | G | Int / nm | 150 | `Deposit.thickness` |
| `strip` | 沉积前去胶 | F | Bool | true | 无直接对应（流程语义，见 §7.1） |
| *(预留)* `lateralRatio` | 横向比 | G | Double 0–2 | 1.0 | `Deposit.type=conformal.lateralRatio`；`mode=conformal` 时可见 |

#### `coat` — 涂光刻胶

| key | 标签 | 类别 | 类型/单位 | 默认 | vlib |
|-----|------|------|----------|------|------|
| `material` | 光刻胶 | M | ResistRef | 3 | `Deposit.material`（resist 类） |
| `thickness` | 胶厚 | G | Int / nm | 200 | `Deposit.thickness` |

#### `exposure` — 曝光（光源与掩膜）

| key | 标签 | 类别 | 类型/单位 | 默认 | vlib |
|-----|------|------|----------|------|------|
| `imaging` | 成像模型 | P | Enum: mockTemplate/rcwa | mockTemplate | 变体键（vlib 无；lithorcwa 接入位） |
| `resist` | 曝光胶 | M | ResistRef | 3 | `ExposeMaterial.material` |
| `pattern` | 掩膜图形 | L | Enum: LineSpace/ContactArray/Cross | LineSpace | `mask.name` |
| `pitch` | 节距 | G | Int / nm | 400 | 图形定义（工艺库层由图形携带） |
| `opening` | 开口 | G | Int / nm | 200 | 同上 |
| `source` | 光源 | P | Enum: i-line/KrF/ArF | KrF | **vlib 无**（成像模型层）→ lithorcwa |
| `wavelength` | 波长 | P | Double / nm | 248.0 | 同上 |
| `dose` | 剂量 | P | Double / mJ·cm⁻² | 25.0 | 同上 |
| `sidewallAngle` | 胶侧壁角 | G | Double / deg | 85.0 | `lithographyEmulation`（近似，§7.1 推测对应） |
| `edgeRoughness` | 线边粗糙度 | G | Double / nm | 25.0 | `lithography.edgeNoise.rmsAmplitude` |
| *(预留)* `bias`/`xBias`/`yBias` | 尺寸偏差 | L | Double / nm | 0 | `lithography.dimensionalBias` |
| *(预留)* `maskShiftX/Y` | 掩模位移 | L | Double / nm | 0 | `lithography.maskShift` |
| *(预留)* `noiseType`/`corrLength`/`noiseSeed` | 边缘噪声 | P | Enum/Double/Int | — | `lithography.edgeNoise` 全套 |

#### `etch` — 刻蚀

| key | 标签 | 类别 | 类型/单位 | 默认 | vlib |
|-----|------|------|----------|------|------|
| `profile` | 轮廓模式 | P | Enum: straight/taper | taper | `Etch.type`；变体键（现 sidewallAngle=82° 即 taper 语义） |
| `target` | 刻蚀目标 | M | MaterialRef | 2 | `Etch.materials` |
| `resist` | 刻蚀掩膜 | M | ResistRef | 3 | `Etch` 掩膜语义（选择比间接控制，§7.1） |
| `depth` | 刻蚀深度 | G | Int / nm | 150 | `Etch.depth` |
| `sidewallAngle` | 刻蚀侧壁角 | G | Double / deg | 82.0 | `Etch.type=taper.sidewallAngle`；`profile=straight` 时不可见 |
| `resistLoss` | 掩膜损耗 | P | Int / voxel | 1 | `Etch.selectivity` 间接对应；**由暗参数升格为正式参数** |
| `depthNonuniformity` | 深度非均匀性 | P | Double / % | 8.0 | **vlib 无**——Mock 统计参数，保留 |
| `sidewallRoughness` | 侧壁粗糙度 | G | Double / nm | 25.0 | **vlib 无**（edgeNoise 仅挂曝光）——Mock 统计参数，保留 |

#### `planarization.reference` — Reference（参考面）

| key | 标签 | 类别 | 类型/单位 | 默认 | 说明 |
|-----|------|------|----------|------|------|
| `overPolish` | 过抛深度 | G | Int / nm | 0 | 到达最低顶面参考平面后的追加去除量 |
| `dishing` | 碟形凹陷 | G | Double / nm | 0 | `Polish.dishing`（简化版） |

#### `planarization.stopping` — Stopping（材料停止）

| key | 标签 | 类别 | 类型/单位 | 默认 | 说明 |
|-----|------|------|----------|------|------|
| `stopMaterial` | 停止层材料 | M | MaterialRef | 2 | 仅 Stopping 持有，Reference 不显示该参数 |
| `overPolish` | 过抛深度 | G | Int / nm | 0 | 到达停止层后的追加去除量 |
| `dishing` | 碟形凹陷 | G | Double / nm | 0 | `Polish.dishing`（简化版） |

【设计】所有键名与 `defaultParameters()` 现状**逐字一致**（`material/thickness/strip/resist/source/wavelength/dose/sidewallAngle/edgeRoughness/pattern/pitch/opening/target/depth/depthNonuniformity/sidewallRoughness/overPolish`），新增键只有变体键与 `resistLoss`——WHY：工程 JSON v1 无需数据迁移即可读写。

## 6. 数据模型（C++ 草图）

### 6.1 Schema 与条目

```cpp
// processlibrary.h（新增，纯数据，不依赖 Qt Widgets）
enum class ParamKind { Int, Double, Bool, Enum, MaterialRef, ResistRef, MaskPatternRef };
enum class ParamCategory { Flow, Material, Geometry, Doping, Physics, Mask, Analysis };

struct ParamSchema {
    QString key;                 // 工程 JSON 键（§5.1 键名）
    QString label;               // UI 标签
    ParamKind kind;
    ParamCategory category;
    QString unit;                // "nm" | "deg" | "mJ/cm2" | "%"
    QVariant defaultValue;
    QVariant minValue, maxValue; // 可空
    QStringList enumKeys;        // kind==Enum 时有效
    QString visibleWhen;         // 形如 "mode==conformal"；空 = 恒可见
};

struct VariantBranch {
    QString value;               // 分支值，如 "taper"
    QString label;               // UI 标签，如 "锥形侧壁"
};

struct ProcessTypeDefinition {
    QString typeId;              // "etch"
    WorkflowStepType legacyType; // 枚举兼容（过渡期）
    QString family;              // "刻蚀"（调色板分组）
    QString defaultName;         // 条目默认显示名
    QString parentTypeId;        // 可空；所属父工艺
    bool isGroup = false;        // 父工艺只分组，不生成条目或节点
    QString variantKey;          // 可空；"profile" / "mode" / "imaging"
    QVector<VariantBranch> branches;
    QVector<ParamSchema> params;
};

struct ProcessEntry {                 // 工艺项（库条目）
    QString entryId;                  // "etch.deep"（稳定 ID）
    QString typeId;
    QString displayName;
    bool enabled = true;
    QVariantMap presetParameters;     // 只存与 schema 默认值的差异（覆盖）
};

class ProcessLibrary {
public:
    static const QVector<ProcessTypeDefinition>& builtinTypes();   // 编译期内置，只读
    QVector<ProcessEntry> entries() const;
    bool upsertEntry(const ProcessEntry&, QString* error);
    bool removeEntry(const QString& entryId, QString* error);      // 内置条目只允许停用
    void restoreEntryDefaults(const QString& entryId);
    QVariantMap effectiveParameters(const ProcessEntry&) const;    // 默认值 ⊕ preset
    bool loadUserConfig(QString* error);   // QSettings v2 + v1 迁移
    bool saveUserConfig(QString* error) const;
};
```

### 6.2 为什么 schema 放编译期代码而不放 JSON 资源

【设计】schema（类型表）是求解器的镜像——参数增删必须与 `applyXxx()` 同步发版，放外部文件只会制造"UI 有参数、求解器不认识"的漂移面。条目数据（用户配置）才需要持久化。WHY：vlib 的教训正是参数高度特化（169 个参数中 142 个单类型专属，§1），schema 与代码强耦合是事实而非缺陷。

### 6.3 求解器绑定

【设计】绑定放在分发表，不进 schema：

```cpp
// simulateWorkflow() 内，按 typeId 分发（替代 if/else 链）
static const QHash<QString, SolverFn> kSolvers{
    {"deposition",     applyDepositionSolver},      // → ProcessSimulator::applyDeposition
    {"coat",           applyCoatSolver},
    {"exposure",       applyExposureSolver},        // P2: imaging==rcwa 时走 lithorcwa 桥
    {"etch",           applyEtchSolver},
    {"planarization",  applyPlanarizationSolver},
};
```

`ProcessSimulator` 的 `applyXxx()` 签名与 `Snapshot`/`VoxelGrid` 不动（README「模型边界」的接口承诺）。

### 6.4 材料引用约束（现行规则入 schema）

| ParamKind | 可选库 | 适用参数 |
|-----------|--------|----------|
| `MaterialRef` | 材料库（非 resist） | `substrate.setup.material`、`deposition.material`、`etch.target` |
| `ResistRef` | 光刻胶库 | `coat.material`、`exposure.resist`、`etch.resist` |

【已确认】即 README"基底、沉积和刻蚀目标只能选择材料库，涂胶、曝光和刻蚀掩膜只能选择光刻胶库"的 schema 化；节点编辑器按 kind 自动过滤，不再手工维护两套 combo 数据源。

## 7. 持久化设计

### 7.1 用户工艺库配置（应用级，跨工程）

现状：QSettings `processLibrary/<int>/name|enabled`（按枚举 int）。【设计】升级为：

```text
processLibrary/v2/entries/<entryId>/name      QString
processLibrary/v2/entries/<entryId>/enabled   bool
processLibrary/v2/entries/<entryId>/params/<key>  QVariant
```

- **v1 → v2 迁移**：首次启动读到 v1 键时，按 `legacyType → 内置条目 entryId` 映射表迁移 name/enabled，随后保留 v1 键只读一个版本周期再清理。【设计】
- **为什么仍用 QSettings 不用 JSON 文件**：条目量小（个位数~几十）、无跨机器分发需求；材料库在工程 JSON、工艺库在应用级的不对称是**故意的**——材料/胶是工程数据（跟工程走），工艺条目是使用习惯（跟人走）。【设计】

### 7.2 工程 JSON（节点实例层）

| 字段 | 现状 | 设计 |
|------|------|------|
| `node.type` (int) | 保留 | **双写保留**（legacy 枚举），一个版本周期后可弃 |
| `node.typeId` (string) | 无 | 新增，写入 `etch` 等稳定 ID |
| `node.entryId` (string) | 无 | 新增（可空）——记录来源条目，仅用于"重置为条目默认"，不参与求解 |
| `node.title` | 保留 | 不变 |
| `node.parameters` | 保留 | 键名不变；未知键**透传保留**（前向兼容） |

### 7.3 兼容规则（读取）

1. 有 `typeId` 按 `typeId`；否则按 `type` int 映射 legacy 枚举（父工艺映射到默认子工艺）。
2. 参数缺变体键（如 `profile`）→ 取该类型默认分支；分支外的既有键（如 `sidewallAngle` 在 `straight` 下）保留存储不生效。
3. 旧 `typeId=planarization`：按 `parameters.stop` 迁移——`onMaterial` → `planarization.stopping`，其余/缺省 → `planarization.reference`；QSettings v2 旧条目采用同一规则，并补齐另一个内置子工艺。
4. `format/version`（`LithoProProject`/1）不升版；新字段全部可选。【设计】WHY：升 version 会触发旧版本拒载，而本次是加字段不是改语义。

## 8. UI 设计

### 8.1 「库 → 工艺库」对话框（升级现有 `configureProcessLibrary()`）

树形视图（对齐 Coventor Process Library）：顶层 = 工艺族节点（加粗、显示"共 N 项"），子节点 = 工艺项条目；列：`启用 | 显示名称 | 工艺类型 | 预设参数摘要`。预留项（`available=false`）在树内置灰显示"· 预留"，不进工作台、不可实例化。

- **新建工艺项**：选工艺类型 → schema 驱动表单编辑预设 → 生成 `entryId`（如 `etch.custom-1`）。
- **复制**：基于已有条目生成新条目（同类型多预设的主路径）。
- **删除**：仅用户条目可删；内置条目只能停用/改名/恢复默认（WHY：内置条目是教学与回归的锚点）。
- **恢复默认**：按条目恢复 `displayName + presetParameters`。
- 校验保留：显示名非空、至少启用一条目。

### 8.2 调色板（`refreshProcessPalette()`）

- 列出所有 `enabled` 条目（不再按类型去重），按 `family` 分组显示组标题。
- 拖拽创建节点：初始参数 = `effectiveParameters(entry)`，标题 = `displayName`；同一条目可拖多次（实例与条目解耦）。
- 双击快速添加（现状保留）。

### 8.3 节点编辑器（schema 驱动，替换 `buildNodeEditor()` 内容生成）

表单由 schema 生成，按 `ParamCategory` 分区：**材料 / 几何 / 工艺物理 / 掩模与光刻**（掺杂、分析分区当前为空不显示）。

- 变体键控件置顶（"轮廓模式：直壁/锥形"等），切换即时按 `visibleWhen` 显隐分支参数。
- `MaterialRef`/`ResistRef` 自动过滤对应材料库/光刻胶库（§6.4）。
- 单位换算集中在编辑器边界（nm 输入，保存 nm；求解时 ×1/50 转 voxel，保持 `voxelsFromNm` 现状）。
- 节点卡片摘要（`basicProperties()`）改为按 schema 生成，优先级取类别 M>G>P>L 的前若干项。

### 8.4 显式拓扑与工作台

不涉及：拓扑规则（单输入、多输出、禁环、正交走线）与工艺库正交，保持现状。

## 9. 分阶段落地路线

| 阶段 | 内容 | 验收 |
|------|------|------|
| **P0 行为等价重构** | `ProcessLibrary` 类型表 + 条目模型落地；QSettings v2 + v1 迁移；对话框/调色板按条目；节点编辑器 schema 驱动（控件与现在一致）；工程 JSON 双写 `typeId`；`resistLoss` 入 schema | 现有 demo 工程加载/保存/仿真结果逐位一致；`tests/test_processmodel.cpp` 原样通过 |
| **P1 变体层显式化 + 低成本语义补强** | `etch.profile`/`deposition.mode` 显式分支；平坦化拆为 `Reference`/`Stopping` 独立子工艺；吸收 vlib 小成本项：`dimensionalBias`、`maskShift`、`edgeNoise.noiseType/corrLength/seed`、`Polish.dishing`（简化曲线） | 子工艺参数集独立；变体切换不丢分支外参数；新参数有默认值且旧行为不变 |
| **P2 lithorcwa 接入**（见 `doc/litho-optical-integration.md`） | `exposure.imaging=rcwa` 分支：NA、σ 照明、偏振、Defocus、缩小倍率、浸没；QProcess 桥接参数进 schema 的"工艺物理"组；侧壁角/LER 仍归 Mock 显影 | RCWA 强度图阈值化替换 `applyExposure()` 掩膜来源；`Snapshot` 契约不变 |
| **P3 新族扩展位** | 按 §4 同构规则引入：掺杂/扩散族（`Implant`/`Diffusion`）、量测族（`Metrology` 与 `MeasurementRuler` 打通）、晶圆操作族（`WaferOperations` 简单版） | 每族引入 = 新 `ProcessTypeDefinition` + 求解器函数，不动库框架 |

## 10. 与 §7.2 缺口清单的对齐

| vlib 有 / litho_pro 有 | 决策 | 阶段 | 理由 |
|------------------------|------|------|------|
| `Polish.dishing`、`altPolish` | 采纳（简化） | P1 | 低成本，CMP 完整度明显提升 |
| 光刻 `dimensionalBias`/`maskShift` | 采纳 | P1 | 纯几何偏置，Mock 层可实现 |
| `edgeNoise.noiseType`/`corrLength` | 采纳 | P1 | 现有 LER 模型已有相关性概念，补类型/相关长度 |
| `MultiEtch.patternDependenceWrapper` | 暂缓 | P3 | 需图案密度统计与标定器，超出 Fast 级 |
| `Deposit.type=visibility`（`isotropicRatio`/`sourceSigma`） | 暂缓 | P3 | 注意与 lithorcwa 照明 `sourceSigma` **同名不同物**，引入时命名隔离（如 `visibilitySourceSigma`） |
| `CrystalEtch.etchRatios`/`overgrowthRatio` | 暂缓 | P3 | 需晶向数据与各向异性求解，当前体素场无晶向 |
| `Implant`/`Diffusion` 双模型 | 留族扩展位 | P3 | 新族整族引入，不在现有类型上打补丁 |
| `source`/`wavelength`/`dose`（litho_pro 有、vlib 工艺库层无） | 保留在 schema"工艺物理"组 | P2 | 这正是 lithorcwa 的参数位；vlib 缺它是因为成像在别处做 |
| `depthNonuniformityPercent`/`sidewallRoughnessNm`（litho_pro 自有统计量） | 保留并标注 Mock 来源 | — | 求解器未替换前不能删；schema 注释注明"vlib 无对应" |

## 11. 测试计划

1. **库层**：条目 CRUD + 序列化 round-trip；v1→v2 迁移（name/enabled 保真）；内置条目"恢复默认"；同类型多条目。
2. **schema 层**：每类型默认值完整性（`effectiveParameters` 无缺键）；`visibleWhen` 求值（含多条件）；MaterialRef/ResistRef 过滤正确性。
3. **兼容层**：v1 工程文件（无 `typeId`）加载 → 参数无损 → 保存双写后旧键仍在；未知参数键透传；缺变体键取默认分支。
4. **回归**：`tests/test_processmodel.cpp` 原样通过（P0 求解行为逐位一致）；demo 工作流（基底→沉积→涂胶→曝光→刻蚀 A/B）快照指标不变。
