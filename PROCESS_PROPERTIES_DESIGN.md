# MATERIAL_DESIGN — 工艺参数设计参考

> **来源**：`C:\SEMulator3D9\apps\SEMulator3DProcessLibrary9.vlib`（SEMulator3D 9.3.0.0 工艺库，XML 格式）
> **调研日期**：2026-10-28 ｜ **库内规模**：140 个工艺项 / 51 种工艺类型（含嵌套子项）
> **文档性质**：§1–§6 为工艺库参数的客观整理（已确认事实，全部由 vlib 直接解析，未做推断）；§7 为与 litho_pro 现有参数的对照分析（推测处已单独标注）。

## 1. 总览结论

- **各工艺的参数不相同。** 全部 51 类工艺共有的参数只有 4 个：`stepName`、`stepAction`、`skipIf`、`skipMask` —— 均为流程控制，无物理含义；`wafer` 覆盖 42 类（其余为分析/流程类步骤，不直接作用于晶圆）。
- 非 UI 参数名共 **169** 个，其中 **142** 个（约 84%）只出现在单一工艺类型中——参数按工艺高度特化，不存在"一套参数打天下"的扁平结构。
- 参数呈**三层结构**（§3）：公共流程层 → 工艺语义层（可分 6 类）→ 子模型变体层（由 `type` 选择器激活）。
- 同族工艺共享参数骨架：`Deposit` 与 `Growth` 顶层参数完全同构；刻蚀族共有 `depth + materials`，各成员再挂本族扩展参数（§4）。

## 2. 参数语义分类（工艺层 6 类 + 公共层 + UI 占位）

| 类别 | 语义 | 典型参数 |
|------|------|---------|
| **流程控制（公共层）** | 步骤元数据与执行条件，51/51 类共有 | `stepName` `stepAction` `skipIf` `skipMask` `wafer` `waferSide` |
| **材料参数** | 作用对象 / 生成材料 | `material` `materials` `targetMaterials` `exposedMaterial` `transparentMats` |
| **几何形貌参数** | 轮廓、尺寸、方向性 | `thickness` `depth` `lateralRatio` `sidewallAngle` `growthAmount` `size` |
| **掺杂参数** | 掺杂种类、剂量与分布 | `dopant` `dopants` `dopantEqs` `dose` |
| **工艺物理 / 模型参数** | 物理过程与经验模型（差异最大的一类） | `selectivity` `temperature` `time` `sourceSigma` `isotropicRatio` `etchRatios` `overgrowthRatio` |
| **掩模 / 图案参数** | 图形定义与光刻行为 | `mask` `pattern` `lithography` `globalMask` `localMask` |
| **分析 / 输出参数** | 量测、导出、后处理触发 | `runAfterStep` `outputFileName` `parameterName` `save3DData` |
| **UI 占位** | 纯界面 spacer，无物理意义 | `ui*Spacer*` 系列（本文其余部分一律忽略） |

## 3. 参数三层结构

1. **公共流程层**——每步都有：`stepName`、`stepAction`、`skipIf`、`skipMask`（+ `wafer`/`waferSide`）。对应"这一步叫什么、什么时候跳过"。
2. **工艺语义层**——按 §2 六类语义组织，决定"这一步做什么"：材料、几何、掺杂、物理模型、掩模、输出。同族工艺在此层共享骨架。
3. **子模型变体层**——由 `type`（或 `implantType`/`operation`）选择器激活，只有所选分支内的参数才生效，决定"用哪个经验/物理模型做"。详见 §5。

## 4. 工艺族与参数同构关系（按参数 schema 归族）

| 工艺族 | 成员 | 参数关系 |
|--------|------|---------|
| 增厚 / 生长 | `Deposit` `Growth` `AxisDependentDeposit` `ProfileDeposit` `DSADeposit` `InterfaceGrowth` `GrowOxide` | `Deposit` 与 `Growth` 顶层参数完全同构（`material`/`dopants`/`thickness`/`type`）；其余成员带本族扩展（`depositRatios`、`pattern`、`brushStrengths`、`birdsBeakLengthFactor`…） |
| 刻蚀 | `Etch` `MultiEtch` `CrystalEtch` `ProfileEtch` `MaskedConformalEtch` | 共有 `depth` + `materials`；`Etch` 带 `selectivity`+`type`；`MultiEtch` 带 `patternDependenceWrapper`/`sourceProperties`/`dopantEqs`；`CrystalEtch` 带 `etchRatios`/`overgrowthRatio` |
| 掺杂 / 扩散 | `Implant` `MaterialImplant` `Diffusion` | 语义不同：`Implant` 是 `dose`/`tiltAngle`/`twistAngles`/`implantType`；`MaterialImplant` 是几何注入（`depth`/`lateralScattering`/`sidewallAngle`/`blockingMaterials`）；`Diffusion` 是 `temperature`/`time` + 边界条件（`topAsInfinite`/`bottomAsInfinite`） |
| 光刻 / 图形 | `ExposeMaterial` `MaskOperations` | `ExposeMaterial` 携带 `mask` + `lithography` 子树（bias / maskShift / emulation / edgeNoise），是与光刻胶轮廓最相关的一类 |
| 平坦化 (CMP) | `Polish` | `type` 分支：`stopOnReferencePlane` / `stopOnMaterial`（`overpolish`、`dishing`） |
| 晶圆 / 材料操作 | `WaferSetup` `WaferOperations` `RemoveMaterials` `ReplaceMaterials` `FragmentOperations` `PlaceDefect` | 以操作选择器（`operation`/`type`）为主；`WaferSetup` 另有晶圆几何（`surfacePlane`/`waferBounds`/`notchVector`） |
| 分析 / 量测 | `Metrology` `Measurement` `StructureSearch` `DTC` `ElectricalMeasurement` `DefineCompoundMetrology` `ProfileSweep` `CrossSection` | 共有 `parameterName`/`runAfterStep`；量测内容由 `type` 分支选择 |
| 电学 / 网表 | `IdentifyTransistors` `ExtractNetlist` `NetlistValidation` `DeviceSimulation` `DielectricLeakage` `NamePorts` `NameNets` `NameLayers` | 独有物理参数（`bandGap` `mobility` `SRH` `relativePermittivity`…），与几何工艺参数完全分离 |
| 输入 / 输出 | `SaveModel` `ProfileExport` `VoxelDataExport` `VoxelDataImport` `MeshImport` `MeshExport` | 文件名 + 导出/变换选项 |
| 流程 / 脚本 | `Sequence` `AnalysisGroup` `Comment` `StopModelBuild` `CustomPython` | 仅公共层参数（`CustomPython` 另有 `pythonModule`/`pythonFunction`/`pythonParameters`） |

## 5. 子模型变体层（type 选择器分支，已确认）

### Deposit `type`

| 分支 | 分支参数 |
|------|---------|
| `straight` | `advanced` |
| `conformal` | `lateralRatio`（默认 1.0）、`advanced` |
| `planarizing` | `referencePlane` |
| `smoothPlanarizing` | `smoothingRadius`、`advanced` |
| `visibility` | `isotropicRatio`（默认 0.1）、`sourceSigma`（默认 0.5）、`waferTiltAndTwist`、`incrementalOutput` |

### Etch `type`

| 分支 | 分支参数 |
|------|---------|
| `straight` | `advanced` |
| `legacyBasic` / `basic` | `lateralRatio`、`patternDependenceWrapper`、`customOverhangRate`、`customLateralRates`、`disableSkirting`、`dopantEqs` |
| `taper` | `sidewallAngle`、`advanced` |
| `constrained` | `profile`、`sweepLocation`、`lateralRatio`、`patternDependenceWrapper`、`customOverhangRate`、`customLateralRates`、`disableSkirting`、`dopantEqs` |

### Growth `type`

| 分支 | 分支参数 |
|------|---------|
| `electroplate` | `targetMaterials` |
| `selectiveEpitaxy` | `targetMaterials`、`growthRatios`、`incrementalOutput` |

### Implant `implantType`

| 分支 | 分支参数 |
|------|---------|
| `analytical_implant` | `implantProfiles`、`ignoredMaterials`、`saveViewAsImplanted`、`advanced` |
| `mc_implant` | `energy`、`material_properties`、`number_of_simulated_ions`、`boundary_condition`、`post_process_type` |

### Polish `type`

| 分支 | 分支参数 |
|------|---------|
| `stopOnReferencePlane` | `referencePlane`、`distance` |
| `stopOnMaterial` | `materials`、`overpolish`、`dishing`（`dishingType`: exponential/custom、`anisoDishing`）、`altPolish`（条件停止）、`printWhy` |

### ExposeMaterial 子树（`mask` + `lithography`，对应光刻胶图形化）

| 子节点 | 参数 |
|--------|------|
| `mask` | `name`、`polarity` |
| `lithography.dimensionalBias` | `bias`、`xBias`、`yBias` |
| `lithography.maskShift` | `x`、`y` |
| `lithography.lithographyEmulation` | `sizeThreshold`、`convexityVariation`（`convexScaling`/`concaveScaling`）、`directionalAnisotropy`（`xScaling`/`yScaling`） |
| `lithography.edgeNoise` | `noiseType`、`rmsAmplitude`、`corrLength`、`advancedOptions.seed` |

### 其他常用 type 分支（摘要）

- `Metrology`：`criticalDimension` / `elevationChange` / `filmThickness` / `lineToLine` / `sidewallAngle` / `stepHeight` / `voidVolume` / `interfaceArea`
- `MultiEtch` 顶层扩展：`patternDependenceWrapper`（`calibrator`/`globalMask`/`localMask`）、`sourceProperties`（`visibilitySourceSigma`、`waferTiltAndTwist`: fixed/rotating）、`incrementalOutput.interval`、`advanced`（`acceleration`/`useImprovedNumerics`）
- `WaferOperations.operation`：`bond` / `copy` / `crop` / `liftOff` / `merge` / `mirror` / `rotate` / `translate` / `markVoids` / `voidTracking`

## 6. 全量工艺参数矩阵（51 种工艺类型）

> 每行的"工艺层参数"已除去 4 个公共层参数（`stepName` `stepAction` `skipIf` `skipMask`）和 UI 占位；`wafer`/`waferSide` 保留在列内以便区分直接作用于晶圆的步骤。实例数与示例名取自库文件。

### 增厚 / 生长

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `Deposit` | 16 | `Deposit6`、`Deposit61` | `dopants` `material` `thickness` `type` `wafer` `waferSide` |
| `Growth` | 5 | `Growth1`、`Growth4` | `dopants` `material` `thickness` `type` `wafer` `waferSide` |
| `InterfaceGrowth` | 3 | `Interface Growth2`、`Interface Growth211` | `airSide` `growthAmount` `growthDirectionality` `materials` `wafer` |
| `AxisDependentDeposit` | 1 | `Axis-dependent Deposit11` | `cornerType` `depositRatios` `material` `thickness` `wafer` `waferSide` `zDependentThicknessRatio` |
| `ProfileDeposit` | 1 | `Profile Deposit1` | `material` `pattern` `thickness` `wafer` `waferSide` |
| `DSADeposit` | 1 | `DSA Deposit1` | `advancedOptions` `annealTime` `brushStrengths` `domainSize` `incrementalOutput` `negativeMaterial` `positiveMaterial` `thickness` `volumeFractionB` `wafer` `waferSide` |
| `GrowOxide` | 1 | `Grow Oxide11` | `birdsBeakLengthFactor` `mask` `maskLateralOffset` `material` `targetMaterials` `thickness` `wafer` `waferSide` |

### 刻蚀

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `Etch` | 11 | `Etch4`、`Etch43` | `depth` `materials` `selectivity` `type` `wafer` `waferSide` |
| `MultiEtch` | 4 | `Multi Etch2`、`Multi Etch3` | `advanced` `depth` `dopantEqs` `incrementalOutput` `materials` `patternDependenceWrapper` `sourceProperties` `wafer` `waferSide` |
| `CrystalEtch` | 2 | `Crystal Etch2`、`Crystal Etch2` | `depth` `etchRatios` `incrementalOutput` `materials` `overgrowthRatio` `wafer` `waferSide` |
| `ProfileEtch` | 1 | `Profile Etch11` | `depth` `mask` `materials` `selectivity` `wafer` `waferSide` `warnUndefinedMask` |
| `MaskedConformalEtch` | 1 | `Masked Conformal Etch11` | `depth` `disableSkirting` `lateralRatio` `mask` `materials` `wafer` `waferSide` |

### 掺杂 / 扩散

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `Implant` | 5 | `Implant2`、`Implant22` | `dopant` `dose` `implantType` `tiltAngle` `twistAngles` `wafer` `waferSide` |
| `Diffusion` | 3 | `Diffusion2`、`Diffusion2` | `bottomAsInfinite` `dopants` `material` `temperature` `time` `topAsInfinite` `wafer` |
| `MaterialImplant` | 1 | `Material Implant11` | `blockingMaterials` `depth` `lateralScattering` `mask` `materials` `sidewallAngle` `wafer` `waferSide` |

### 光刻 / 图形

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `ExposeMaterial` | 3 | `Expose Material1`、`Expose Material1` | `exposeThroughSolids` `exposedMaterial` `lithography` `mask` `material` `thickness` `transparentMats` `wafer` `waferSide` |
| `MaskOperations` | 1 | `Mask Operations1` | `operations` `runAfterStep` |

### 平坦化 (CMP)

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `Polish` | 4 | `Polish11`、`Polish111` | `type` `wafer` `waferSide` |

### 晶圆 / 材料操作

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `WaferOperations` | 5 | `Wafer Operations12`、`Wafer Operations3` | `operation` `wafer` |
| `RemoveMaterials` | 2 | `Remove Materials11`、`Remove Materials1` | `materials` `updateVoids` `wafer` |
| `WaferSetup` | 1 | `Wafer Setup` | `dopants` `material` `notchDesignDirection` `notchVector` `printInfo` `surfacePlane` `thickness` `wafer` `waferBounds` |
| `ReplaceMaterials` | 1 | `Replace Materials11` | `materials` `updateVoids` `wafer` |
| `FragmentOperations` | 1 | `Fragment Operations11` | `fragmentSize` `operation` `output` `printInfoToLog` `useAdjacent` `useNonAdjacent` `wafer` |
| `PlaceDefect` | 1 | `Place Defect3` | `advanced` `anisoScaling` `defectType` `material` `placement` `size` `wafer` `zRotation` |

### 分析 / 量测

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `DefineCompoundMetrology` | 3 | `Define Compound Metrology11`、`Define Compound Metrology2` | `expressions` `runAfterStep` |
| `ElectricalMeasurement` | 2 | `Electrical Analysis1`、`Electrical Measurement1` | `advanced` `parameterBaseName` `runAfterStep` `save3DData` `type` `wafer` |
| `Metrology` | 1 | `Metrology2` | `mask` `parameterName` `runAfterStep` `showViewer` `type` `wafer` |
| `Measurement` | 1 | `Measurement2` | `outputFileName` `runAfterStep` `type` `wafer` |
| `StructureSearch` | 1 | `Structure Search2` | `ignoreFragments` `mask` `parameterName` `runAfterStep` `showMarkers` `threshold` `type` `wafer` |
| `DTC` | 1 | `DTC3` | `runAfterStep` `searchArea` `showMarkers` `stopBuildOnFailure` `type` |
| `ProfileSweep` | 1 | `Profile Sweep1` | `materials` `profile` `sweepLocation` `wafer` `waferSide` |
| `CrossSection` | 1 | `Cross Section11` | `type` `wafer` |

### 电学 / 网表

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `IdentifyTransistors` | 1 | `Identify Transistors1` | `activeRegionMask` `conductorMaterials` `extractTransistorParameters` `gateDielectricMaterials` `gateMask` `maxGateDielectricThickness` `nwellMask` `runAfterStep` `semiConductorMaterials` `transistorPrefix` `wafer` |
| `ExtractNetlist` | 1 | `Extract Netlist1` | `addAllRemainingPorts` `advanced` `autoPorts` `capacitance` `includeIdentifiedTransistors` `outputFileName` `parameterName` `ports` `runAfterStep` `save3DData` `subCircuit` `useNamedLayers` `wafer` |
| `NetlistValidation` | 1 | `Validate Netlist1` | `abortOnMatchFailure` `locationTolerance` `matchPortNames` `mergeTransistorParams` `nodeMapping` `parameterTolerance` `referenceNetlist` `runAfterStep` `semulatorNetlist` |
| `DeviceSimulation` | 1 | `Device Simulation1` | `BBT` `DeviceSimulationSpcacer3` `Nc` `Nv` `SRH` `advanced` `bandGap` `biasDefinition` `carrierSelection` `eleholcurrent` `elelctronAffinitiy` `fieldDepenedentMobility` `mobility` `nodeDefinition` `relativePermittivity` `runAfterStep` `semiconductorMaterials` `temperature` `threeDFieldOutputEnum` `wafer` |
| `DielectricLeakage` | 1 | `Dielectric Leakage Calculation1` | `DielectricLeakageSpcacer1` `DielectricLeakageSpcacer2` `DielectricLeakageSpcacer3` `DielectricLeakageSpcacer4` `DielectricLeakageSpcacer5` `DielectricLeakageSpcacer6` `DielectricLeakageSpcacer7` `ElectronMass` `HoleMass` `advanced` `currentType` `dielMaterials` `netsToInclude` `paramName` `runAfterStep` `sweepBias` `wafer` |
| `NamePorts` | 1 | `Name Ports2` | `ports` `runAfterStep` `stopBuildWhenPortInvalid` `wafer` |
| `NameNets` | 1 | `Name Nets1` | `nets` `netsToClear` `runAfterStep` `wafer` |
| `NameLayers` | 1 | `Name Layers1` | `label` `materialsNotToLabel` `runAfterStep` `wafer` |

### 输入 / 输出

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `SaveModel` | 2 | `Save Model11`、`Save Model12` | `outputType` `overrideOutputEnabledFlag` `saveType` `wafer` |
| `ProfileExport` | 1 | `Profile Export1` | `runAfterStep` `showViewer` `type` `wafer` |
| `VoxelDataExport` | 1 | `Voxel Data Export1` | `exportDopants` `exportPlaneEquations` `outputFileName` `runAfterStep` `wafer` |
| `VoxelDataImport` | 1 | `Voxel Data Import1` | `importDopants` `inputFileName` `newMaterials` `newWafer` |
| `MeshImport` | 1 | `Mesh Import1` | `cropping` `dopants` `inputFileName` `material` `overlapBehavior` `rotation` `scaling` `translation` `units` `wafer` |
| `MeshExport` | 1 | `Mesh Export2` | `exportUnits` `runAfterStep` `surfaceMeshOutputFile` `type` `wafer` |

### 流程 / 脚本

| 工艺类型 | 库内实例数 | 示例步骤名 | 工艺层参数（已除去公共层与 UI 占位） |
|----------|-----------|-----------|--------------------------------------|
| `Sequence` | 21 | `Sequence1`、`Sequence15` | `looping` |
| `CustomPython` | 15 | `Custom Python1122112111311`、`Custom Python21` | `pythonFunction` `pythonModule` `pythonParameters` `runAfterStep` |
| `AnalysisGroup` | 1 | `Analysis Sequence1` | （仅公共层参数） |
| `Comment` | 1 | `Comment11` | `wafer` |
| `StopModelBuild` | 1 | `Stop Model Build1` | （仅公共层参数） |

## 7. 与 litho_pro 现有参数的对照

> 依据 `src/processmodel.h` 的参数结构体（已确认字段名）。"关系"列为对照分析，推测处已标注。

### 7.1 映射表

| litho_pro（结构体.字段） | SEMulator3D 对应参数 | 关系 |
|--------------------------|---------------------|------|
| `StackParameters.substrateMaterialId` / `targetMaterialId` | `WaferSetup.material` | 直接对应 |
| `StackParameters.substrateThickness` / `targetThickness` | `WaferSetup.thickness`、`Deposit.thickness` | 直接对应 |
| `CoatParameters.resistMaterialId` / `thickness` | `Deposit`（material=光刻胶，type=planarizing）的 `material`/`thickness` | 语义对应；SEMulator3D 无独立"涂胶"工艺，用平面化沉积近似 |
| `ExposureParameters.pattern` / `pitch` / `opening` | `ExposeMaterial.mask.name` + 图形定义（`pitch`/`opening` 在工艺库层由图形携带） | 直接对应 |
| `ExposureParameters.source` / `wavelengthNm` / `doseMjCm2` | **无对应** | 已确认：vlib 工艺参数中不含光源/波长/剂量——成像物理不在工艺库参数层（正是 lithorcwa 接入要补的部分） |
| `ExposureParameters.sidewallAngleDegrees` | 无直接对应（轮廓由 `lithographyEmulation` 近似控制） | 推测对应，语义不完全一致 |
| `ExposureParameters.edgeRoughnessNm` | `lithography.edgeNoise.rmsAmplitude` / `corrLength` / `seed` | 对应；SEMulator3D 另有 `noiseType`（噪声类型） |
| `EtchParameters.depth` | `Etch.depth` | 直接对应 |
| `EtchParameters.sidewallAngleDegrees` | `Etch.type=taper` 的 `sidewallAngle` | 对应（taper 分支） |
| `EtchParameters.resistLoss` | `Etch.selectivity`（经材料选择比间接控制） | 间接对应 |
| `EtchParameters.depthNonuniformityPercent` | 无直接对应（`MultiEtch.patternDependenceWrapper` 是图案依赖，语义不同） | 缺口 |
| `EtchParameters.sidewallRoughnessNm` | 无直接对应（`edgeNoise` 仅挂在 `ExposeMaterial.lithography` 下） | 缺口 |
| `DepositionParameters.filmMaterialId` / `thickness` | `Deposit.material` / `thickness` | 直接对应 |
| `DepositionParameters.stripResistFirst` | `WaferOperations.operation=liftOff`（`sacrificialMaterials`） | 间接对应（先去胶再沉积的流程语义） |
| （共形沉积行为） | `Deposit.type=conformal` 的 `lateralRatio` | 对应 |
| `PlanarizationParameters.overPolishDepth` | `Polish.type=stopOnMaterial` 的 `overpolish` | 直接对应 |
| 测量标尺（`MeasurementRuler`） | `Metrology`（`filmThickness`/`stepHeight`/`criticalDimension`…） | 语义对应；SEMulator3D 分支更细 |

### 7.2 已确认差异与缺口（截至本次调研）

**litho_pro 有、SEMulator3D 工艺库层没有：**

1. 光源 / 波长 / 剂量（`source`/`wavelengthNm`/`doseMjCm2`）——属于成像模型层，不在工艺库参数中（对接 lithorcwa 的位置）。

**SEMulator3D 有、litho_pro 当前没有（可作后续扩展清单）：**

2. `Polish.dishing`（碟形凹陷，含 exponential/custom 曲线与各向异性）及 `altPolish` 条件停止。
3. 刻蚀图案依赖（`MultiEtch.patternDependenceWrapper`：calibrator、global/local mask）与源角分布（`sourceProperties.visibilitySourceSigma`、`waferTiltAndTwist`）。
4. 沉积可见性模型（`Deposit.type=visibility`：`isotropicRatio`、`sourceSigma`）。
5. 晶面各向异性刻蚀（`CrystalEtch.etchRatios`、`overgrowthRatio`）。
6. 注入的解析/Monte-Carlo 双模型（`Implant.implantType`）与扩散边界条件（`Diffusion.topAsInfinite`/`bottomAsInfinite`）。
7. 光刻偏差与掩模位移（`dimensionalBias`、`maskShift`）。

**litho_pro 有统计参数但语义不完全一致：** `depthNonuniformityPercent`、`sidewallRoughnessNm` 在 vlib 中没有同名/同义参数，属于 litho_pro Mock 层自有的统计量。
