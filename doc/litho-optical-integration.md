# litho-optical-dev（lithorcwa）能力盘点与 LithoPro 接入分析

> 分析对象：`C:/workplace/litho-optical-dev`（包名 `lithorcwa`）与 `C:/workplace/litho_pro`（LithoPro Mini Loop）
> 日期：2026-10-27

---

## 1. litho-optical-dev 是什么

**lithorcwa（Lithography RCWA）** 是一个混合 C++/Python 包，用严格耦合波分析（RCWA / FMM，傅里叶模方法）仿真**周期性掩膜结构**在任意照明下的衍射，并把衍射级投影成像到晶圆面。

已确认的架构事实（`docs/architecture.rst`）：

| 事实 | 说明 |
|---|---|
| 核心物理在纯 Python（NumPy） | `mask/solver.py`、`mask/scattering.py`、`imaging/ctf.py` 等全部是 Python |
| C++ 只是加速原语 | `lithorcwalib/` 仅 `linalg_ops.cc/h`（线代）、`pymodules.cc`（pybind11 绑定），**不含 RCWA 求解器** |
| 求解流水线 | MaskStack → FourierMaskStack → 逐层本征解 → S 矩阵（Redheffer 星积）→ 衍射级振幅 → imaging 投影 → 空焦成像 |
| 尺度约定（ADR-0001） | 用户侧所有 `*_nm` 输入是**晶圆尺度**；掩膜尺度内部换算（乘缩小倍率 α） |
| 材料库 | `materials.py` 的 `MaterialDatabase`，193 nm 预定义材料 (n, k) |
| 运行要求 | Python 3.10+、CMake 3.18+、依赖 numpy / loguru / gdstk / pyyaml |

---

## 2. 可用于 LithoPro 的功能（按价值排序）

### 2.1 最高价值：补上 LithoPro 明确缺失的光学成像内核

LithoPro 的 `README.md`「模型边界」原文列出了缺口：

> 尚未包含 **Hopkins/Abbe 成像**、Dill/PEB/Mack 化学、Level Set、通量输运……**后续可在保持 `Snapshot` 和 `VoxelGrid` 接口的前提下替换各步骤求解器**。

lithorcwa 恰好覆盖第一项（也是最核心的一项）：

| lithorcwa 能力 | 具体内容 | 对应 LithoPro 缺口 |
|---|---|---|
| **MaskStage（RCWA 严格衍射）** | 多层膜栈（基底/均匀层/图形层/环境）、真实 (n,k) 介电常数、三种介电分解（`inverse` Li 1997 默认 / `direct` Laurent / `curve` 曲线法向矢量场） | 曝光步骤的**掩膜透射**目前是理想几何开口（`isMaskOpen()`） |
| **ImagingStage（矢量成像）** | 投影系统 NA、缩小倍率、浸没；瞳函数分解为孔径×光阑×像差（含 **Defocus**）×Jones；相干传递函数；斜照射校正 | 曝光步骤完全没有投影成像 |
| **空焦成像 Aerial Image** | `I(x,y) = \|Ex\|²+\|Ey\|²+\|Ez\|²`（ADR-0006），输出 `(Ny, Nx)` 浮点数组 + 晶圆坐标轴 | 「参数化掩膜 + 侧壁角 + LER」模板的**物理依据** |
| **照明模型** | `PointSource` / `ExtendedSource`（`CircleSource`/`AnnularSource` 环形照明）、偏振（Stokes/Jones，Global/Azimuthal/Radial，TE/TM/S/P/X/Y）、剂量 | `ExposureParameters` 只有 `source="KrF"` + 波长 + 剂量，无 σ、无偏振 |

注意：lithorcwa 走的是 **Abbe 源点分解**（多点非相干叠加）路线而非 Hopkins TCC，物理结果等价，但算法形态不同。

### 2.2 参数层几乎一一对应（接入改造成本低）

`src/processmodel.h` 的 `ExposureParameters` 与 lithorcwa 输入天然对齐：

| LithoPro 字段（`ExposureParameters`） | 默认值 | lithorcwa 对应 | 换算 |
|---|---|---|---|
| `wavelengthNm` | 248.0 | `IlluminationConfig(wavelength_nm=...)` | 直传 |
| `doseMjCm2` | 25.0 | `Source.dose`（mJ/cm²） | 直传 |
| `source`（"KrF"） | KrF | 波长约定（ArF=193 / KrF=248 / i-line=365） | 仅作 UI 标签 |
| `pattern` = `LineSpace` | — | `LineSpacePattern` | — |
| `pattern` = `ContactArray` | — | `ContactSquarePattern` | — |
| `pattern` = `Cross` | — | 布尔组合（`union`/`XOR`）或 `CustomPolygonPattern` | 需适配 |
| `pitch`（voxel 单位） | 8 | `wafer_pitch_x_nm` | **× 50**（`VoxelSizeNm`） |
| `opening`（voxel 单位） | 4 | `wafer_line_width_nm` | **× 50** |
| `sidewallAngleDegrees` | 85.0 | ❌ 无（显影轮廓，留 LithoPro 现有 `isProfiledMaskOpen()`） | — |
| `edgeRoughnessNm` | 25.0 | ❌ 无（LER 统计模型，留 LithoPro） | — |
| *（未暴露）* | — | NA、σ 照明、偏振、缩小倍率 α、浸没、Defocus、截断阶数 Mx/My | 接入后可新增 |

**结论**：现有参数是 lithorcwa 输入的真子集；接入时现有工程 JSON 契约不用改，只需后续选择性暴露新物理参数。

### 2.3 其他可复用能力

| 能力 | 位置 | 用法 |
|---|---|---|
| 材料库 `MaterialDatabase` | `lithorcwa/materials.py` | 未来给 LithoPro 材料库扩展光学常数 (n,k)（目前 LithoPro 材料只是标签+颜色） |
| GDS 支持 | `gds_reader.py`、`patterns/layout.py`（`LayoutPattern.from_gds`）、`read_gds`/`write_gds` | 掩膜图形从 3 种参数化图形扩展为任意 GDS 版图 |
| MTF/MRF 掩膜近场 | `mask/evaluations/`（107 个评估器） | 调试视图：掩膜近场透射/反射图 |
| 衍射效率/场/相位评估器 | `mask/evaluations/` + `imaging/evaluations/`（42 个） | 指标面板扩展：图像对比度、归一化强度、衍射效率 |
| openframe 归一化 | `diff_T_*_openframe`、`intensity_T*_src_openframe` | 与基底/光源无关的可复现对比指标（ADR-0003） |
| 性能与线程控制 | `SystemConfig(profile=True, threads=N)`、`RCWAProfiler` | 求解性能剖析、BLAS 线程数控制 |
| 解析验证基准 | 测试集：Fresnel、Fabry-Perot、Bragg、checkerboard、线/空间、方孔阵列 | LithoPro 单元测试的物理参考值 |
| 教材 | `textbook/lithorcwa教材.md`、`lithorcwa习题解答.md` | 理论背景与教学材料 |

### 2.4 覆盖不了的（两边都缺，勿指望）

| LithoPro 缺口 | lithorcwa 是否覆盖 | 备注 |
|---|---|---|
| Dill/PEB/Mack 光刻胶化学 | ❌ | lithorcwa 路线图里 "Resist processing stage (PEB, develop)" 同样是 **Planned**（`docs/project-status.rst`），并预留了 "Exposure stage" seam |
| Level Set / 刻蚀形貌 | ❌ | 非光学问题 |
| CMP 材料选择比与局部压力 | ❌ | 非光学问题 |
| 非周期有限掩膜窗口 | ❌ | lithorcwa 求解**单周期**结构，跨周期耦合的非周期效应不覆盖 |
| 网格收敛/实验标定 | 部分 | lithorcwa 有收敛性测试与 baseline 机制，但不提供实验标定 |

---

## 3. 如何接入

### 3.1 关键约束（决定方案选型）

**lithorcwa 的 RCWA 内核是 Python，不是 C++。** `lithorcwa_core` 静态库只含线代原语，把 C++ 库链进 Qt 工程**得不到** RCWA 能力。因此必须跨语言边界，三条路：

| 方案 | 做法 | 优点 | 缺点 | 适用 |
|---|---|---|---|---|
| **A. 子进程桥接（推荐）** | `QProcess` 调 venv Python 跑适配脚本，JSON/raw 文件交换 | 改动最小、解耦、易调试、不碰 Qt 构建链 | 每次仿真有进程启动开销 | 现阶段（Fast 原型） |
| B. 嵌入 CPython | Qt 进程内 `Py_Initialize` + import lithorcwa | 无进程开销、交互流畅 | 打包地狱（windeployqt 不部署 Python）、ABI 风险 | 产品化后优化 |
| C. C++ 重写 RCWA | 把 Python 内核移植进 `lithocore` | 原生 | 等于重写整个求解器，工作量巨大 | 不建议 |

### 3.2 推荐方案 A：桥接脚本 + 开关式替换曝光内核

设计原则（对齐 LithoPro README 的接口承诺）：**保持 `Snapshot` 与 `VoxelGrid` 接口不变，只替换 `applyExposure()` 内部的"开孔图来源"**。

```text
LithoPro (C++/Qt)                          桥接脚本 (Python)                lithorcwa
──────────────────                         ─────────────────                ────────────────
ExposureParameters                          exposure_cli.py
  wavelengthNm=248, dose=25,                  ① 解析 JSON 参数               IlluminationConfig
  pattern/pitch/opening(voxel)                ② voxel → nm (×50)             PointSource/AnnularSource
  [+] na, sigma, defocus...                                                   ProjectionSystem(NA, α, immersion)
        │                                     ③ 构造 LithoSystem                MaskStack(LineSpacePattern...)
        │  QProcess (json in)                    enable_stages("mask","imaging")
        ├──────────────────────────────────►   ④ run_process()                 → step_1.mask_result
                                               ⑤ evaluate(intensity_T_src)     → step_2.imaging_result
                                               ⑥ 阈值化 → 2D 开孔二值图          wafer_grid 分辨率可配
                                               ⑦ 平铺到 32×24 域，写 .npy/JSON
        │  开孔图 (32×24 uint8)                 （沿用 sidewallAngle/LER 于 C++ 侧）
        ◄──────────────────────────────────
  applyExposure():
    isMaskOpen() 查表替换为"开孔图[x,y]"
    isProfiledMaskOpen() 沿 z 叠侧壁角 + LER   ← 逻辑完全不动
    → 快照照旧（游程压缩持久化不变）
```

**C++ 侧改动点（最小集）**：

1. `ProcessSimulator::applyExposure()`（`src/processmodel.cpp`）：将内部"理想几何开孔"替换为外部传入的开孔图（`QVector<uint8_t>` 或 `std::vector`，尺寸 32×24），`isProfiledMaskOpen()`（侧壁角 + LER 生成）保持不变，只改它查询的 mask 来源。
2. 新增一个薄封装类（如 `RcwaExposureBackend`）：构造 JSON 参数 → `QProcess::start("python", {bridge.py, ...})` → 读回开孔图。失败时回退到现有 mock 路径。
3. `ExposureParameters` 增加可选字段（不破坏现有 JSON：旧工程缺省即走 mock）：`na`、`sigmaInner/sigmaOuter`、`illumination`（环形/圆形/点）、`polarization`、`defocusNm`、`useOpticalModel`。

**Python 桥接脚本核心（骨架）**：

```python
# tools/exposure_cli.py — 桥接脚本骨架
import json, sys
import numpy as np
from lithorcwa.illumination import Global, PointSource, AnnularSource, PolarizationState, IlluminationConfig
from lithorcwa.imaging import ProjectionSystem, Pupil, ProjectionConfig
from lithorcwa.mask import SemiInfiniteBottomLayer, SemiInfiniteTopLayer, HomogeneousLayer, HeterogeneousLayer, MaskStack
from lithorcwa.mask.config import MaskConfig
from lithorcwa.mask.evaluations import evaluate, EvaluationPlan
from lithorcwa.patterns import LineSpacePattern, ContactSquarePattern
from lithorcwa.metrology import MetrologyConfig
from lithorcwa.system import LithoSystem

p = json.load(open(sys.argv[1]))           # ← C++ 传入的参数

metro = MetrologyConfig(
    wafer_period_x_nm=p["pitch_voxel"] * 50.0,   # voxel → nm
    wafer_period_y_nm=p["pitch_voxel"] * 50.0,
)
illum_cfg = IlluminationConfig(wavelength_nm=p["wavelength_nm"])
illum = PointSource(0.0, 0.0, config=illum_cfg,
                    polarization=Global(PolarizationState.linear(0)))
proj_cfg = ProjectionConfig(illumination_cfg=illum_cfg)   # reduction_factor / immersion 可配
proj = ProjectionSystem(pupil=Pupil(na=p.get("na", 0.9)), config=proj_cfg)

pattern = LineSpacePattern(
    wafer_pitch_x_nm=metro.wafer_period_x_nm,
    wafer_line_width_nm=p["opening_voxel"] * 50.0,
)
mask_cfg = MaskConfig(metrology_cfg=metro, illumination_cfg=illum_cfg,
                      projection_cfg=proj_cfg, Mx=p.get("Mx", 5), My=p.get("My", 5))
stack = MaskStack([
    SemiInfiniteBottomLayer(n=1.5),
    HeterogeneousLayer(pattern=pattern, wafer_thickness_nm=100.0),
    HomogeneousLayer(n=1.5, wafer_thickness_nm=25.0),
    SemiInfiniteTopLayer(n=1.0),
], config=mask_cfg)

system = LithoSystem(illumination=illum, projection=proj, mask_stack=stack)
system.enable_stages("mask", "imaging")
res = system.run_process()["step_2.imaging_result"]

img = evaluate(res, EvaluationPlan(
    names=["intensity_T_src"],
    options={"wafer_grid": {"wafer_resolution_x": 50.0}},   # 对齐 50 nm/voxel
))
I = img["intensity_T_src"]                       # (Ny, Nx) float
holes = (I > p.get("threshold", 0.3)).astype(np.uint8)   # 阈值 → 开孔
np.save(p["out"], holes)                          # C++ 读回
```

### 3.3 接入注意事项（已确认事实 + 推测标注）

| 事项 | 内容 | 性质 |
|---|---|---|
| **周期性假设** | lithorcwa 解一个周期 P_w = Λ/α；LithoPro 域宽 32 voxel = 1600 nm，pitch=8 voxel(400 nm) 时正好 4 个周期平铺。开孔图按周期平铺即可 | 已确认 |
| **非周期效应** | 有限掩膜窗口、孤立图形、跨周期耦合不在覆盖范围 | 已确认 |
| **单位换算** | LithoPro 是 voxel（50 nm/voxel），lithorcwa 是 nm 晶圆尺度；换算只在桥接层做一次 | 已确认 |
| **像差/离焦** | lithorcwa 有 `Defocus` 精确离焦波前，LithoPro 目前无此参数，接入后可新增 | 已确认 |
| **性能** | profiler 实测 K=121（Mx=My=5）一次求解约 2 s；交互式仿真需加**参数哈希缓存**，或离线预计算查表 | 已确认（README profiler 示例） |
| **空焦成像→胶轮廓** | 阈值化是简化桥接；真实的 Dill/Mack 光刻胶化学两边都未实现，阈值参数需标定 | 推测（桥接策略） |
| **Cross 图形** | 需用布尔组合或 `CustomPolygonPattern` 适配，无现成同名 pattern | 推测（基于 patterns 文档） |

### 3.4 分阶段落地

| 阶段 | 内容 | 触及文件 |
|---|---|---|
| **P1** | 桥接脚本 + `applyExposure` 开关（mock / rcwa 两路），仅 LineSpace；C++ 加 `RcwaExposureBackend` | `src/processmodel.{h,cpp}`、新增 `tools/exposure_cli.py` |
| **P2** | ContactArray/Cross 图形适配；属性面板暴露 NA、σ、偏振、Defocus；参数哈希缓存 | `src/mainwindow.{h,cpp}`、`ExposureParameters` |
| **P3** | GDS 导入掩膜（`LayoutPattern.from_gds`）；材料库扩展 (n,k)（`MaterialDatabase`） | `src/mainwindow`、材料库 JSON |
| **P4** | 可选：进程内嵌 CPython（方案 B）或 RCWA 结果离线预计算库 | 部署脚本、`CMakeLists.txt` |

---

## 4. 结论

1. **litho-optical-dev 对 LithoPro 的最大价值是补上 README 明说缺失的「Hopkins/Abbe 成像」**——它提供掩膜严格衍射 + 矢量投影成像 + 空焦成像的完整链路，正好把曝光步骤从"理想几何模板"升级为"物理光学开孔图"。
2. **参数层天然对齐**：`ExposureParameters` 的波长、剂量、图形、节距、开口是 lithorcwa 输入的真子集，只需 voxel→nm 换算；现有工程 JSON 契约可保持向后兼容。
3. **接入必须跨语言**：RCWA 内核在 Python，C++ 库只是线代原语 → 推荐**子进程桥接 + 保持 `Snapshot`/`VoxelGrid` 不变、只换 `applyExposure()` 开孔图来源**的最小改动方案，侧壁角/LER/快照持久化逻辑完全不动。
4. **两边都缺的**（光刻胶化学 Dill/PEB/Mack、Level Set、CMP 模型）不要指望 lithorcwa；它自己的路线图里 resist stage 也是 Planned，并预留了 "Exposure stage" seam——两个项目在路线图上是**互补**关系：lithorcwa 做光学内核，LithoPro 做工艺流程与三维形貌闭环。
