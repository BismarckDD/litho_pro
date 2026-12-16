#include "processmodel.h"
#include "processlibrary.h"
#include "opticalbridge.h"
#include <QJsonDocument>
#include <cmath>

#include <QQueue>
#include <QtMath>

#include <algorithm>
#include <array>

namespace {
QString thicknessText(int voxels)
{
    return QStringLiteral("%1 nm (%2 voxel)")
        .arg(voxels * ProcessSimulator::VoxelSizeNm, 0, 'f', 0)
        .arg(voxels);
}

quint32 spatialHash(int x, int y, int z, quint32 salt)
{
    quint32 value = salt ^ 0x9E3779B9u;
    const auto mix = [&value](quint32 coordinate) {
        value ^= coordinate + 0x9E3779B9u + (value << 6) + (value >> 2);
        value *= 0x85EBCA6Bu;
        value ^= value >> 13;
    };
    mix(static_cast<quint32>(x));
    mix(static_cast<quint32>(y));
    mix(static_cast<quint32>(z));
    return value;
}

double spatialNoise01(int x, int y, int z, quint32 salt)
{
    return static_cast<double>(spatialHash(x, y, z, salt) & 0x00FFFFFFu)
        / static_cast<double>(0x01000000u);
}

double spatialSignedNoise(int x, int y, int z, quint32 salt)
{
    return spatialNoise01(x, y, z, salt) * 2.0 - 1.0;
}

int stochasticRound(double value, int x, int y, int z, quint32 salt)
{
    const double magnitude = qAbs(value);
    const int whole = qFloor(magnitude);
    const double fraction = magnitude - whole;
    const int rounded = whole + (spatialNoise01(x, y, z, salt) < fraction ? 1 : 0);
    return value < 0.0 ? -rounded : rounded;
}
}

VoxelGrid::VoxelGrid(int width, int depth, int height, int emptyMaterial)
    : m_width(width), m_depth(depth), m_height(height),
      m_cells(static_cast<qsizetype>(width) * depth * height, emptyMaterial)
{
}

bool VoxelGrid::isInside(int x, int y, int z) const
{
    return x >= 0 && x < m_width && y >= 0 && y < m_depth && z >= 0 && z < m_height;
}

qsizetype VoxelGrid::index(int x, int y, int z) const
{
    return (static_cast<qsizetype>(z) * m_depth + y) * m_width + x;
}

int VoxelGrid::materialAt(int x, int y, int z) const
{
    return isInside(x, y, z) ? m_cells.at(index(x, y, z)) : 0;
}

void VoxelGrid::setMaterial(int x, int y, int z, int materialId)
{
    if (isInside(x, y, z)) {
        m_cells[index(x, y, z)] = materialId;
    }
}

int VoxelGrid::topOccupiedZ(int x, int y) const
{
    for (int z = m_height - 1; z >= 0; --z) {
        if (materialAt(x, y, z) != 0) {
            return z;
        }
    }
    return -1;
}

int VoxelGrid::countMaterial(int materialId) const
{
    return static_cast<int>(std::count(m_cells.cbegin(), m_cells.cend(), materialId));
}

int VoxelGrid::occupiedCount() const
{
    return static_cast<int>(std::count_if(m_cells.cbegin(), m_cells.cend(),
        [](int materialId) { return materialId != 0; }));
}

ProcessSimulator::ProcessSimulator(int width, int depth, int height)
    : m_width(width), m_depth(depth), m_height(height)
{
    setMaterials({
        {1, QStringLiteral("硅 (Si)"), QColor(QStringLiteral("#6885A5"))},
        {2, QStringLiteral("二氧化硅 (SiO₂)"), QColor(QStringLiteral("#65C6D4"))},
        {3, QStringLiteral("正性光刻胶"), QColor(QStringLiteral("#E0A13B"))},
        {4, QStringLiteral("铝 (Al)"), QColor(QStringLiteral("#CCD3DD"))}
    });
    reset(StackParameters{});
}

void ProcessSimulator::setMaterials(const QVector<MaterialDefinition>& materials)
{
    m_materials = materials;
}

const Snapshot& ProcessSimulator::currentSnapshot() const
{
    Q_ASSERT(!m_snapshots.isEmpty());
    return m_snapshots.constLast();
}

void ProcessSimulator::startFromSnapshot(const Snapshot& snapshot)
{
    m_snapshots = {snapshot};
}

void ProcessSimulator::replaceSnapshots(QVector<Snapshot> snapshots)
{
    m_snapshots = std::move(snapshots);
}

bool ProcessSimulator::materialExists(int materialId) const
{
    return std::any_of(m_materials.cbegin(), m_materials.cend(),
        [materialId](const MaterialDefinition& material) { return material.id == materialId; });
}

bool ProcessSimulator::applyProcess(const QString& typeId, const QVariantMap& parameters,
                                    int branchResistMaterialId, QString* error)
{
    if (!ProcessLibrary::validateExecution(typeId, parameters, error)) return false;
    const QString id = ProcessLibrary::resolveTypeId(typeId, parameters);
    QVariantMap p = ProcessLibrary::defaultParametersForType(id);
    for (auto it = parameters.cbegin(); it != parameters.cend(); ++it)
        p.insert(it.key(), it.value());
    const auto voxels = [](const QVariant& value) {
        return qRound(value.toDouble() / VoxelSizeNm);
    };
    if (id == QStringLiteral("substrate.setup")) {
        int fallback = p.value("material").toInt();
        for (const auto& material : m_materials)
            if (material.id != fallback) { fallback = material.id; break; }
        return reset({p.value("material").toInt(), fallback,
                      voxels(p.value("thickness")), 0}, error);
    }
    if (id == QStringLiteral("deposition.conformal") || id == QStringLiteral("deposition.planar"))
        return applyDeposition({p.value("material").toInt(), branchResistMaterialId,
                                voxels(p.value("thickness")), p.value("strip").toBool(),
                                id == QStringLiteral("deposition.planar")}, error);
    if (id == QStringLiteral("coat"))
        return applyCoat({p.value("material").toInt(), voxels(p.value("thickness"))}, error);
    if (id == QStringLiteral("exposure") && p.value("imaging").toString() == "rcwa")
        return applyThresholdDevelopment(p, error);
    if (id == QStringLiteral("exposure"))
        return applyExposure({p.value("resist").toInt(),
            static_cast<MaskPattern>(p.value("pattern").toInt()),
            voxels(p.value("pitch")), voxels(p.value("opening")),
            p.value("source").toString(), p.value("wavelength").toDouble(),
            p.value("dose").toDouble(), p.value("sidewallAngle").toDouble(),
            p.value("edgeRoughness").toDouble(), p.value("bias").toDouble(),
            p.value("maskShiftX").toDouble(), p.value("maskShiftY").toDouble(),
            p.value("noiseType").toString() == QStringLiteral("white")
                ? EdgeNoiseType::White : EdgeNoiseType::Spatial,
            p.value("corrLength").toDouble(), p.value("noiseSeed").toInt()}, error);
    if (id == QStringLiteral("etch.basic") || id == QStringLiteral("etch.straight")
        || id == QStringLiteral("etch.taper"))
        return applyEtch({p.value("target").toInt(), p.value("resist").toInt(),
            voxels(p.value("depth")), p.value("resistLoss").toInt(),
            p.value("sidewallAngle").toDouble(), p.value("depthNonuniformity").toDouble(),
            p.value("sidewallRoughness").toDouble(),
            id == QStringLiteral("etch.straight") || (id == QStringLiteral("etch.basic")
                && p.value("profile").toString() == QStringLiteral("straight"))}, error);
    if (id == QStringLiteral("planarization.reference") || id == QStringLiteral("planarization.stopping"))
        return applyPlanarization({voxels(p.value("overPolish")),
            id == QStringLiteral("planarization.stopping") ? p.value("stopMaterial").toInt() : 0,
            p.value("dishing").toDouble()}, error);
    if (error) *error = QStringLiteral("工艺“%1”没有对应的执行入口。").arg(id);
    return false;
}

void ProcessSimulator::appendSnapshot(QString title, QString description, VoxelGrid grid,
                                      QMap<QString, QString> metrics)
{
    m_snapshots.push_back({std::move(title), std::move(description), std::move(grid),
                           std::move(metrics)});
}

bool ProcessSimulator::reset(const StackParameters& parameters, QString* error)
{
    if (!materialExists(parameters.substrateMaterialId)
        || !materialExists(parameters.targetMaterialId)) {
        if (error) *error = QStringLiteral("衬底或目标膜材料不存在。");
        return false;
    }
    if (parameters.targetThickness > 0
        && parameters.substrateMaterialId == parameters.targetMaterialId) {
        if (error) *error = QStringLiteral("衬底与目标膜应使用不同材料。");
        return false;
    }
    const int totalThickness = parameters.substrateThickness + parameters.targetThickness;
    if (parameters.substrateThickness <= 0 || parameters.targetThickness < 0
        || totalThickness >= m_height - 2) {
        if (error) *error = QStringLiteral("初始膜栈厚度无效或超过仿真域高度。");
        return false;
    }

    VoxelGrid grid(m_width, m_depth, m_height, EmptyMaterial);
    for (int y = 0; y < m_depth; ++y) {
        for (int x = 0; x < m_width; ++x) {
            for (int z = 0; z < parameters.substrateThickness; ++z) {
                grid.setMaterial(x, y, z, parameters.substrateMaterialId);
            }
            for (int z = parameters.substrateThickness; z < totalThickness; ++z) {
                grid.setMaterial(x, y, z, parameters.targetMaterialId);
            }
        }
    }

    m_snapshots.clear();
    appendSnapshot(
        QStringLiteral("S0 · 材料定义与初始膜栈"),
        QStringLiteral("创建均匀衬底与待图形化薄膜。该快照是后续步骤的不可变起点。"),
        std::move(grid),
        {{QStringLiteral("网格"), QStringLiteral("%1 × %2 × %3").arg(m_width).arg(m_depth).arg(m_height)},
         {QStringLiteral("体素尺寸"), QStringLiteral("%1 nm").arg(VoxelSizeNm, 0, 'f', 0)},
         {QStringLiteral("衬底厚度"), thicknessText(parameters.substrateThickness)},
         {QStringLiteral("目标膜厚度"), thicknessText(parameters.targetThickness)}});
    return true;
}

bool ProcessSimulator::isMaskOpen(MaskPattern pattern, int x, int y, int pitch, int opening) const
{
    pitch = std::max(pitch, 2);
    opening = std::clamp(opening, 1, pitch - 1);

    if (pattern == MaskPattern::LineSpace) {
        const int localX = (x + pitch / 2) % pitch;
        return localX < opening;
    }

    if (pattern == MaskPattern::ContactArray) {
        const int cx = (x + pitch / 2) % pitch - pitch / 2;
        const int cy = (y + pitch / 2) % pitch - pitch / 2;
        const double radius = std::max(1.0, opening / 2.0);
        return cx * cx + cy * cy <= radius * radius;
    }

    const int half = std::max(1, opening / 2);
    return qAbs(x - m_width / 2) <= half || qAbs(y - m_depth / 2) <= half;
}

bool ProcessSimulator::isProfiledMaskOpen(MaskPattern pattern, int x, int y, int z,
                                          int pitch, int opening, double normalizedHeight,
                                          int resistThickness, double sidewallAngleDegrees,
                                          double edgeRoughnessNm,
                                          const MaskNoiseOptions& noise) const
{
    const double angleFromVertical = qDegreesToRadians(90.0 - sidewallAngleDegrees);
    const double taperVoxels = std::max(0.0, normalizedHeight)
        * std::max(1, resistThickness - 1) * qTan(angleFromVertical);
    const double roughnessVoxels = std::max(0.0, edgeRoughnessNm / VoxelSizeNm);

    const int featureX = pattern == MaskPattern::LineSpace ? 0 : x / std::max(2, pitch);
    const int featureY = pattern == MaskPattern::LineSpace ? y : y / std::max(2, pitch);

    // P1 噪声采样坐标：默认（Spatial + corrLength==0）与旧实现逐位一致。
    int nx = featureX;
    int ny = featureY;
    int nz = z;
    if (noise.noiseType == EdgeNoiseType::White) {
        nx = x;
        ny = y;
        nz = z;
    }
    if (noise.corrLengthNm > 0.0) {
        const int corrVoxels = std::max(1, qRound(noise.corrLengthNm / VoxelSizeNm));
        ny /= corrVoxels;
        nz /= corrVoxels;
    }
    // P1 噪声种子：seed==0 时 seedSalt==0，盐值不变（旧行为）。
    const quint32 seedSalt = static_cast<quint32>(noise.noiseSeed) * 0x9E3779B9u;
    const auto salt = [seedSalt](quint32 base) { return base ^ seedSalt; };

    const int expansion = stochasticRound(taperVoxels, nx, ny, nz, salt(0xA341316Cu));
    const int widthNoise = stochasticRound(
        spatialSignedNoise(nx, ny, nz, salt(0xC8013EA4u)) * roughnessVoxels,
        nx, ny, nz, salt(0xAD90777Du));
    const int shiftX = stochasticRound(
        spatialSignedNoise(nx, ny, nz, salt(0x7E95761Eu)) * roughnessVoxels,
        nx, ny, nz, salt(0x4CF5AD43u));
    const int shiftY = pattern == MaskPattern::LineSpace ? 0 : stochasticRound(
        spatialSignedNoise(nx, ny, nz, salt(0xB54CDA56u)) * roughnessVoxels,
        nx, ny, nz, salt(0x19E3779Bu));

    // P1 尺寸偏差与掩膜位移：默认 0 → 开口与采样位置不变。
    const int biasVoxels = qRound(noise.dimensionalBiasNm / VoxelSizeNm);
    const int maskShiftXVoxels = qRound(noise.maskShiftXNm / VoxelSizeNm);
    const int maskShiftYVoxels = qRound(noise.maskShiftYNm / VoxelSizeNm);

    const int profiledOpening = std::clamp(opening + biasVoxels + 2 * expansion + widthNoise,
                                           1, std::max(1, pitch - 1));
    return isMaskOpen(pattern, x + shiftX - maskShiftXVoxels, y + shiftY - maskShiftYVoxels,
                      pitch, profiledOpening);
}

bool ProcessSimulator::applyCoat(const CoatParameters& parameters, QString* error)
{
    if (m_snapshots.isEmpty() || !materialExists(parameters.resistMaterialId)) {
        if (error) *error = QStringLiteral("请先设置基底，并选择有效的光刻胶材料。");
        return false;
    }
    if (parameters.thickness <= 0) {
        if (error) *error = QStringLiteral("光刻胶厚度必须大于 0。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    int added = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            const int top = grid.topOccupiedZ(x, y);
            if (top + parameters.thickness >= grid.height()) {
                if (error) *error = QStringLiteral("涂胶后超出仿真域，请减小累计膜厚。");
                return false;
            }
            for (int dz = 1; dz <= parameters.thickness; ++dz) {
                grid.setMaterial(x, y, top + dz, parameters.resistMaterialId);
                ++added;
            }
        }
    }
    appendSnapshot(QStringLiteral("涂光刻胶"),
                   QStringLiteral("在当前三维表面生成均匀厚度的光刻胶层。"),
                   std::move(grid),
                   {{QStringLiteral("胶厚"), thicknessText(parameters.thickness)},
                    {QStringLiteral("新增胶体素"), QString::number(added)}});
    return true;
}

bool ProcessSimulator::applyThresholdDevelopment(const QVariantMap& p, QString* error)
{
    const auto fail = [error](const QString& message) { if (error) *error = message; return false; };
    if (m_snapshots.isEmpty()) return fail(QStringLiteral("请先涂覆光刻胶。"));
    const int resist = p.value("resist", 3).toInt();
    const double dose = p.value("dose", 25.).toDouble();
    const double threshold = p.value("developmentThreshold", 12.5).toDouble();
    if (!materialExists(resist) || !std::isfinite(dose) || dose <= 0
        || !std::isfinite(threshold) || threshold <= 0)
        return fail(QStringLiteral("简化显影需要有效光刻胶、正的有限曝光剂量和清胶阈值。"));
    if (p.value("pattern", 0).toInt() != 0 || p.value("bias", 0).toDouble() != 0
        || p.value("maskShiftX", 0).toDouble() != 0 || p.value("maskShiftY", 0).toDouble() != 0)
        return fail(QStringLiteral("RCWA 简化显影目前仅支持无偏差、无位移的居中线空图形。"));
    const auto result = QJsonObject::fromVariantMap(p.value("opticalResult").toMap());
    OpticalImage image; QString parseError;
    if (!OpticalImage::fromJson(QJsonDocument(result).toJson(), &image, &parseError))
        return fail(QStringLiteral("请选中曝光节点，通过“RCWA 光学预览”计算并应用光强。%1").arg(parseError));
    if (result.value("model").toString() != "single_point_unpolarized_dry_zero_defocus"
        || image.parameters.value("pattern").toString() != "line_space")
        return fail(QStringLiteral("简化显影只接受单点非偏振干式零离焦线空光强。"));
    for (const auto& pair : {qMakePair(QString("pitch"), QString("pitch_nm")),
                             qMakePair(QString("opening"), QString("opening_nm")),
                             qMakePair(QString("wavelength"), QString("wavelength_nm"))}) {
        const double expected = p.value(pair.first).toDouble();
        const double actual = image.parameters.value(pair.second).toDouble(-1);
        if (!std::isfinite(expected) || expected <= 0 || !std::isfinite(actual)
            || std::abs(expected-actual) > 1e-8*expected)
            return fail(QStringLiteral("曝光的节距、开口或波长已改变，请重新计算并应用 RCWA 光强。"));
    }
    VoxelGrid grid = currentSnapshot().grid;
    int exposed = 0, removed = 0, resistColumns = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            int top = grid.topOccupiedZ(x, y);
            if (top < 0 || grid.materialAt(x,y,top) != resist) continue;
            ++resistColumns;
            const double wx = (x+.5-grid.width()/2.)*VoxelSizeNm;
            const double wy = (y+.5-grid.depth()/2.)*VoxelSizeNm;
            if (dose*image.samplePeriodic(wx,wy) < threshold) continue;
            ++exposed;
            // Positive-tone, all-or-none clearing of surface-connected resist.
            // No depth absorption, sidewall prescription or chemical kinetics.
            while (top >= 0 && grid.materialAt(x,y,top) == resist) {
                grid.setMaterial(x,y,top--,EmptyMaterial); ++removed;
            }
        }
    }
    if (!resistColumns) return fail(QStringLiteral("没有表面可达的光刻胶可显影。"));
    appendSnapshot(QStringLiteral("RCWA 光学 + 简化阈值显影"),
        QStringLiteral("正胶简化模型：周期双线性采样晶圆面光强，在体素中心计算 剂量×I/I₀；"
                       "达到阈值的列整柱清除表面连续光刻胶。未计算胶内吸收、PEB、化学或显影动力学；形貌分辨率为 50 nm。"),
        std::move(grid), {{QStringLiteral("成像模型"), QStringLiteral("RCWA + 正胶阈值显影（简化）")},
            {QStringLiteral("曝光剂量"), QString::number(dose)+" mJ/cm²"},
            {QStringLiteral("清胶阈值"), QString::number(threshold)+" mJ/cm²"},
            {QStringLiteral("清胶列数"), QString::number(exposed)},
            {QStringLiteral("显影移除体素"), QString::number(removed)},
            {QStringLiteral("光强对比度"), QString::number(image.contrast)},
            {QStringLiteral("光学参数"), QString::fromUtf8(QJsonDocument(image.parameters).toJson(QJsonDocument::Compact))},
            {QStringLiteral("引擎版本"), result.value("engine_version").toString()},
            {QStringLiteral("引擎修订"), result.value("engine_revision").toString()}});
    return true;
}

bool ProcessSimulator::applyExposure(const ExposureParameters& parameters, QString* error)
{
    if (m_snapshots.isEmpty() || !materialExists(parameters.resistMaterialId)) {
        if (error) *error = QStringLiteral("曝光前需要有效的光刻胶状态。");
        return false;
    }
    if (parameters.pitch < 2 || parameters.opening <= 0
        || parameters.opening >= parameters.pitch || parameters.wavelengthNm <= 0.0
        || parameters.doseMjCm2 <= 0.0 || parameters.sidewallAngleDegrees < 45.0
        || parameters.sidewallAngleDegrees >= 90.0 || parameters.edgeRoughnessNm < 0.0) {
        if (error) *error = QStringLiteral(
            "曝光参数无效：开口应小于节距，波长和剂量应大于 0，胶侧壁角应在 45° 至 90° 之间。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    MaskNoiseOptions noise;
    noise.dimensionalBiasNm = parameters.dimensionalBiasNm;
    noise.maskShiftXNm = parameters.maskShiftXNm;
    noise.maskShiftYNm = parameters.maskShiftYNm;
    noise.noiseType = parameters.noiseType;
    noise.corrLengthNm = parameters.corrLengthNm;
    noise.noiseSeed = parameters.noiseSeed;
    int removed = 0;
    int openColumns = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            int resistBottom = grid.height();
            int resistTop = -1;
            for (int z = 0; z < grid.height(); ++z) {
                if (grid.materialAt(x, y, z) == parameters.resistMaterialId) {
                    resistBottom = std::min(resistBottom, z);
                    resistTop = std::max(resistTop, z);
                }
            }
            if (resistTop < 0) continue;
            const int resistThickness = resistTop - resistBottom + 1;
            bool openedColumn = false;
            for (int z = resistBottom; z <= resistTop; ++z) {
                if (grid.materialAt(x, y, z) != parameters.resistMaterialId) continue;
                const double normalizedHeight = resistThickness <= 1 ? 0.0
                    : static_cast<double>(z - resistBottom) / (resistThickness - 1);
                if (isProfiledMaskOpen(parameters.pattern, x, y, z,
                        parameters.pitch, parameters.opening, normalizedHeight,
                        resistThickness, parameters.sidewallAngleDegrees,
                        parameters.edgeRoughnessNm, noise)) {
                    grid.setMaterial(x, y, z, EmptyMaterial);
                    ++removed;
                    openedColumn = true;
                }
            }
            if (openedColumn) ++openColumns;
        }
    }
    if (removed == 0) {
        if (error) *error = QStringLiteral("曝光步骤前没有检测到可显影的光刻胶。");
        return false;
    }

    QString patternName = QStringLiteral("线/空阵列");
    if (parameters.pattern == MaskPattern::ContactArray) patternName = QStringLiteral("接触孔阵列");
    if (parameters.pattern == MaskPattern::Cross) patternName = QStringLiteral("十字开口");
    appendSnapshot(QStringLiteral("曝光与显影"),
                   QStringLiteral("Mock 光学曝光：按胶侧壁角形成上宽下窄的显影轮廓，并叠加可复现的空间线边粗糙度。"),
                   std::move(grid),
                   {{QStringLiteral("光源"), parameters.source},
                    {QStringLiteral("波长"), QStringLiteral("%1 nm").arg(parameters.wavelengthNm, 0, 'f', 1)},
                    {QStringLiteral("剂量"), QStringLiteral("%1 mJ/cm²").arg(parameters.doseMjCm2, 0, 'f', 1)},
                    {QStringLiteral("掩膜"), patternName},
                    {QStringLiteral("胶侧壁角"), QStringLiteral("%1°").arg(parameters.sidewallAngleDegrees, 0, 'f', 1)},
                    {QStringLiteral("线边粗糙度"), QStringLiteral("%1 nm").arg(parameters.edgeRoughnessNm, 0, 'f', 1)},
                    {QStringLiteral("显影移除体素"), QString::number(removed)},
                    {QStringLiteral("开口列"), QString::number(openColumns)}});
    return true;
}

bool ProcessSimulator::applyLithography(const LithographyParameters& parameters, QString* error)
{
    if (m_snapshots.isEmpty()) {
        if (error) *error = QStringLiteral("请先定义初始膜栈。");
        return false;
    }
    if (!materialExists(parameters.resistMaterialId)) {
        if (error) *error = QStringLiteral("光刻胶材料不存在。");
        return false;
    }
    if (parameters.resistThickness <= 0 || parameters.pitch < 2
        || parameters.opening <= 0 || parameters.opening >= parameters.pitch
        || parameters.sidewallAngleDegrees < 45.0 || parameters.sidewallAngleDegrees >= 90.0
        || parameters.edgeRoughnessNm < 0.0) {
        if (error) *error = QStringLiteral(
            "光刻参数无效：开口必须小于节距，厚度必须大于 0，胶侧壁角应在 45° 至 90° 之间。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    int coatedColumns = 0;
    int openColumns = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            const int top = grid.topOccupiedZ(x, y);
            if (top + parameters.resistThickness >= grid.height()) {
                if (error) *error = QStringLiteral("光刻胶超出仿真域，请减小厚度或初始膜栈。");
                return false;
            }
            bool coatedColumn = false;
            bool openedColumn = false;
            for (int dz = 1; dz <= parameters.resistThickness; ++dz) {
                const double normalizedHeight = parameters.resistThickness <= 1 ? 0.0
                    : static_cast<double>(dz - 1) / (parameters.resistThickness - 1);
                if (isProfiledMaskOpen(parameters.pattern, x, y, top + dz,
                        parameters.pitch, parameters.opening, normalizedHeight,
                        parameters.resistThickness, parameters.sidewallAngleDegrees,
                        parameters.edgeRoughnessNm)) {
                    openedColumn = true;
                    continue;
                }
                grid.setMaterial(x, y, top + dz, parameters.resistMaterialId);
                coatedColumn = true;
            }
            if (coatedColumn) ++coatedColumns;
            if (openedColumn) ++openColumns;
        }
    }

    QString patternName = QStringLiteral("线/空阵列");
    if (parameters.pattern == MaskPattern::ContactArray) patternName = QStringLiteral("接触孔阵列");
    if (parameters.pattern == MaskPattern::Cross) patternName = QStringLiteral("十字开口");

    appendSnapshot(
        QStringLiteral("S1 · 光刻（涂胶、曝光、显影）"),
        QStringLiteral("采用 %1 掩膜；显影轮廓包含胶侧壁倾斜和可复现的空间线边粗糙度。").arg(patternName),
        std::move(grid),
        {{QStringLiteral("光刻胶厚度"), thicknessText(parameters.resistThickness)},
         {QStringLiteral("掩膜节距"), thicknessText(parameters.pitch)},
         {QStringLiteral("开口宽度"), thicknessText(parameters.opening)},
         {QStringLiteral("胶侧壁角"), QStringLiteral("%1°").arg(parameters.sidewallAngleDegrees, 0, 'f', 1)},
         {QStringLiteral("线边粗糙度"), QStringLiteral("%1 nm").arg(parameters.edgeRoughnessNm, 0, 'f', 1)},
         {QStringLiteral("开口列"), QString::number(openColumns)},
         {QStringLiteral("覆胶列"), QString::number(coatedColumns)}});
    return true;
}

bool ProcessSimulator::applyEtch(const EtchParameters& parameters, QString* error)
{
    if (m_snapshots.isEmpty()) {
        if (error) *error = QStringLiteral("没有可刻蚀的状态。");
        return false;
    }
    if (!materialExists(parameters.targetMaterialId)
        || !materialExists(parameters.resistMaterialId)) {
        if (error) *error = QStringLiteral("刻蚀目标或光刻胶材料不存在。");
        return false;
    }
    if (parameters.depth <= 0 || parameters.sidewallAngleDegrees < 45.0
        || parameters.sidewallAngleDegrees >= 90.0
        || parameters.depthNonuniformityPercent < 0.0
        || parameters.depthNonuniformityPercent > 50.0
        || parameters.sidewallRoughnessNm < 0.0) {
        if (error) *error = QStringLiteral(
            "刻蚀参数无效：深度必须大于 0，侧壁角应在 45° 至 90° 之间，深度非均匀性应在 0% 至 50% 之间。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    int removedTarget = 0;
    int removedResist = 0;
    int protectedColumns = 0;
    int etchedColumns = 0;
    int shallowestEtch = parameters.depth * 2;
    int deepestEtch = 0;

    const int columnCount = grid.width() * grid.depth();
    QVector<quint8> openColumns(columnCount, 0);
    QVector<int> originalTops(columnCount, -1);
    const auto columnIndex = [&grid](int x, int y) { return y * grid.width() + x; };

    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            const int top = grid.topOccupiedZ(x, y);
            originalTops[columnIndex(x, y)] = top;
            const bool protectedByResist = top >= 0
                && grid.materialAt(x, y, top) == parameters.resistMaterialId;
            openColumns[columnIndex(x, y)] = protectedByResist ? 0 : 1;
            if (protectedByResist) ++protectedColumns;
        }
    }

    // P1 轮廓变体：straightProfile=true 时侧壁垂直（无横向收缩），旧行为为锥形。
    const double lateralRecessionPerLayer = parameters.straightProfile ? 0.0 : qTan(
        qDegreesToRadians(90.0 - parameters.sidewallAngleDegrees));
    const double roughnessVoxels = parameters.sidewallRoughnessNm / VoxelSizeNm;
    const double nonuniformity = parameters.depthNonuniformityPercent / 100.0;

    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            const int originalTop = originalTops[columnIndex(x, y)];
            const bool protectedByResist = !openColumns[columnIndex(x, y)];

            if (protectedByResist) {
                for (int loss = 0; loss < parameters.resistLoss; ++loss) {
                    const int top = grid.topOccupiedZ(x, y);
                    if (top >= 0 && grid.materialAt(x, y, top) == parameters.resistMaterialId) {
                        grid.setMaterial(x, y, top, EmptyMaterial);
                        ++removedResist;
                    }
                }
                continue;
            }

            const double localDepthValue = parameters.depth * (1.0
                + nonuniformity * spatialSignedNoise(x / 2, y / 2, 0, 0x243F6A88u));
            const int localDepth = std::max(1, stochasticRound(
                localDepthValue, x / 2, y / 2, 0, 0x85A308D3u));
            int removedInColumn = 0;
            for (int z = originalTop; z >= 0 && removedInColumn < localDepth; --z) {
                const int materialId = grid.materialAt(x, y, z);
                if (materialId == parameters.targetMaterialId) {
                    const double stochasticRadius = removedInColumn * lateralRecessionPerLayer
                        + roughnessVoxels * spatialSignedNoise(
                            x, y, removedInColumn, 0x13198A2Eu);
                    const int recessionRadius = std::max(0, stochasticRound(
                        stochasticRadius, x, y, removedInColumn, 0x03707344u));
                    bool accessible = true;
                    for (int dy = -recessionRadius; dy <= recessionRadius && accessible; ++dy) {
                        for (int dx = -recessionRadius; dx <= recessionRadius; ++dx) {
                            if (dx * dx + dy * dy > recessionRadius * recessionRadius) continue;
                            const int nx = x + dx;
                            const int ny = y + dy;
                            if (nx < 0 || nx >= grid.width() || ny < 0 || ny >= grid.depth()) continue;
                            if (!openColumns[columnIndex(nx, ny)]) {
                                accessible = false;
                                break;
                            }
                        }
                    }
                    if (!accessible) break;
                    grid.setMaterial(x, y, z, EmptyMaterial);
                    ++removedTarget;
                    ++removedInColumn;
                } else if (materialId != EmptyMaterial) {
                    break;
                }
            }
            if (removedInColumn > 0) {
                ++etchedColumns;
                shallowestEtch = std::min(shallowestEtch, removedInColumn);
                deepestEtch = std::max(deepestEtch, removedInColumn);
            }
        }
    }

    if (etchedColumns == 0) shallowestEtch = 0;

    appendSnapshot(
        QStringLiteral("S2 · 选择性刻蚀"),
        parameters.straightProfile
            ? QStringLiteral("带统计扰动的方向性刻蚀：直壁轮廓逐层垂直去除，无横向收缩，"
                             "并叠加空间相关的深度非均匀性与侧壁粗糙度。")
            : QStringLiteral("带统计扰动的方向性刻蚀：侧壁按设定角度逐层收缩，"
                             "并叠加空间相关的深度非均匀性与侧壁粗糙度。"),
        std::move(grid),
        {{QStringLiteral("目标刻蚀深度"), thicknessText(parameters.depth)},
         {QStringLiteral("刻蚀侧壁角"),
          parameters.straightProfile
              ? QStringLiteral("直壁 (90°)")
              : QStringLiteral("%1°").arg(parameters.sidewallAngleDegrees, 0, 'f', 1)},
         {QStringLiteral("深度非均匀性"), QStringLiteral("%1%").arg(parameters.depthNonuniformityPercent, 0, 'f', 1)},
         {QStringLiteral("侧壁粗糙度"), QStringLiteral("%1 nm").arg(parameters.sidewallRoughnessNm, 0, 'f', 1)},
         {QStringLiteral("实际深度范围"), QStringLiteral("%1 – %2").arg(thicknessText(shallowestEtch), thicknessText(deepestEtch))},
         {QStringLiteral("移除目标体素"), QString::number(removedTarget)},
         {QStringLiteral("光刻胶损耗体素"), QString::number(removedResist)},
         {QStringLiteral("受保护列"), QString::number(protectedColumns)}});
    return true;
}

bool ProcessSimulator::applyDeposition(const DepositionParameters& parameters, QString* error)
{
    if (m_snapshots.isEmpty()) {
        if (error) *error = QStringLiteral("没有可沉积的状态。");
        return false;
    }
    if (!materialExists(parameters.filmMaterialId)) {
        if (error) *error = QStringLiteral("沉积材料不存在。");
        return false;
    }
    if (parameters.thickness <= 0) {
        if (error) *error = QStringLiteral("沉积厚度必须大于 0。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    int strippedVoxels = 0;
    if (parameters.stripResistFirst) {
        for (int z = 0; z < grid.height(); ++z) {
            for (int y = 0; y < grid.depth(); ++y) {
                for (int x = 0; x < grid.width(); ++x) {
                    if (grid.materialAt(x, y, z) == parameters.resistMaterialId) {
                        grid.setMaterial(x, y, z, EmptyMaterial);
                        ++strippedVoxels;
                    }
                }
            }
        }
    }

    // P1 沉积变体：planarizingMode=true 时先填平沟槽再均匀增厚（平坦化沉积）；
    // 旧行为为共形沉积（所有暴露表面逐层包覆）。
    if (parameters.planarizingMode) {
        int globalMaxTop = -1;
        for (int y = 0; y < grid.depth(); ++y) {
            for (int x = 0; x < grid.width(); ++x) {
                globalMaxTop = std::max(globalMaxTop, grid.topOccupiedZ(x, y));
            }
        }
        if (globalMaxTop < 0) {
            if (error) *error = QStringLiteral("没有可沉积的表面。");
            return false;
        }
        const int targetTop = globalMaxTop + parameters.thickness;
        if (targetTop >= grid.height()) {
            if (error) *error = QStringLiteral("平坦化沉积超出仿真域，请减小膜厚。");
            return false;
        }
        int depositedVoxels = 0;
        int filledColumns = 0;
        for (int y = 0; y < grid.depth(); ++y) {
            for (int x = 0; x < grid.width(); ++x) {
                const int top = grid.topOccupiedZ(x, y);
                if (top < 0) continue;
                bool filled = false;
                for (int z = top + 1; z <= targetTop; ++z) {
                    if (grid.materialAt(x, y, z) == EmptyMaterial) {
                        grid.setMaterial(x, y, z, parameters.filmMaterialId);
                        ++depositedVoxels;
                        filled = true;
                    }
                }
                if (filled) ++filledColumns;
            }
        }
        appendSnapshot(
            QStringLiteral("S3 · 平坦化沉积"),
            QStringLiteral("先以新膜填平表面沟槽，再整体均匀增厚；"
                           "与共形沉积不同，侧壁与内角不单独包覆，最终顶面接近平面。"),
            std::move(grid),
            {{QStringLiteral("名义沉积厚度"), thicknessText(parameters.thickness)},
             {QStringLiteral("新增膜体素"), QString::number(depositedVoxels)},
             {QStringLiteral("去胶体素"), QString::number(strippedVoxels)},
             {QStringLiteral("沉积模式"), QStringLiteral("填平增厚（planarizing）")},
             {QStringLiteral("覆盖列"), QString::number(filledColumns)}});
        return true;
    }

    static constexpr std::array<std::array<int, 3>, 6> neighbors{{
        {{1, 0, 0}}, {{-1, 0, 0}}, {{0, 1, 0}},
        {{0, -1, 0}}, {{0, 0, 1}}, {{0, 0, -1}}
    }};

    int depositedVoxels = 0;
    for (int layer = 0; layer < parameters.thickness; ++layer) {
        const int cellCount = grid.width() * grid.depth() * grid.height();
        QVector<quint8> accessible(cellCount, 0);
        QQueue<std::array<int, 3>> queue;
        auto flatIndex = [&grid](int x, int y, int z) {
            return (z * grid.depth() + y) * grid.width() + x;
        };

        const int topZ = grid.height() - 1;
        for (int y = 0; y < grid.depth(); ++y) {
            for (int x = 0; x < grid.width(); ++x) {
                if (grid.materialAt(x, y, topZ) == EmptyMaterial) {
                    accessible[flatIndex(x, y, topZ)] = 1;
                    queue.enqueue({x, y, topZ});
                }
            }
        }

        while (!queue.isEmpty()) {
            const auto cell = queue.dequeue();
            for (const auto& delta : neighbors) {
                const int nx = cell[0] + delta[0];
                const int ny = cell[1] + delta[1];
                const int nz = cell[2] + delta[2];
                if (!grid.isInside(nx, ny, nz)
                    || grid.materialAt(nx, ny, nz) != EmptyMaterial) {
                    continue;
                }
                const int idx = flatIndex(nx, ny, nz);
                if (!accessible[idx]) {
                    accessible[idx] = 1;
                    queue.enqueue({nx, ny, nz});
                }
            }
        }

        QVector<std::array<int, 3>> additions;
        for (int z = 1; z < grid.height(); ++z) {
            for (int y = 0; y < grid.depth(); ++y) {
                for (int x = 0; x < grid.width(); ++x) {
                    if (!accessible[flatIndex(x, y, z)]) continue;
                    bool touchesSurface = false;
                    for (const auto& delta : neighbors) {
                        const int nx = x + delta[0];
                        const int ny = y + delta[1];
                        const int nz = z + delta[2];
                        if (grid.isInside(nx, ny, nz)
                            && grid.materialAt(nx, ny, nz) != EmptyMaterial) {
                            touchesSurface = true;
                            break;
                        }
                    }
                    if (touchesSurface) additions.push_back({x, y, z});
                }
            }
        }

        if (additions.isEmpty()) {
            if (error) *error = QStringLiteral("沉积未找到可达表面，或仿真域已填满。");
            return false;
        }
        for (const auto& cell : additions) {
            grid.setMaterial(cell[0], cell[1], cell[2], parameters.filmMaterialId);
        }
        depositedVoxels += additions.size();
    }

    appendSnapshot(
        QStringLiteral("S3 · 共形沉积"),
        QStringLiteral("从顶边界计算可达气相区域，并在所有暴露表面逐层生成新膜；可观察沟槽底部与侧壁覆盖。"),
        std::move(grid),
        {{QStringLiteral("名义沉积厚度"), thicknessText(parameters.thickness)},
         {QStringLiteral("新增膜体素"), QString::number(depositedVoxels)},
         {QStringLiteral("去胶体素"), QString::number(strippedVoxels)},
         {QStringLiteral("沉积模式"), QStringLiteral("可达表面共形生长")}});
    return true;
}

bool ProcessSimulator::applyPlanarization(const PlanarizationParameters& parameters,
                                          QString* error)
{
    if (m_snapshots.isEmpty()) {
        if (error) *error = QStringLiteral("没有可平坦化的材料状态。");
        return false;
    }
    if (parameters.overPolishDepth < 0) {
        if (error) *error = QStringLiteral("过抛深度不能小于 0。");
        return false;
    }
    if (parameters.dishingNm < 0.0) {
        if (error) *error = QStringLiteral("碟形凹陷深度不能小于 0。");
        return false;
    }
    if (parameters.stopMaterialId != 0 && !materialExists(parameters.stopMaterialId)) {
        if (error) *error = QStringLiteral("停止层材料不存在。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    int minimumTop = grid.height();
    int maximumTop = -1;
    // P1 停止规则：stopMaterialId!=0 时以该材料顶面为停止面（每列取其顶面中最低者）。
    int stopPlane = -1;
    if (parameters.stopMaterialId != 0) {
        for (int y = 0; y < grid.depth(); ++y) {
            for (int x = 0; x < grid.width(); ++x) {
                for (int z = grid.height() - 1; z >= 0; --z) {
                    if (grid.materialAt(x, y, z) == parameters.stopMaterialId) {
                        stopPlane = stopPlane < 0 ? z : std::min(stopPlane, z);
                        break;
                    }
                }
            }
        }
        if (stopPlane < 0) {
            if (error) *error = QStringLiteral("当前结构中未找到指定的停止层材料。");
            return false;
        }
    }
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            const int top = grid.topOccupiedZ(x, y);
            if (top < 0) {
                if (error) *error = QStringLiteral("存在完全空置的材料列，无法确定全局找平面。");
                return false;
            }
            minimumTop = std::min(minimumTop, top);
            maximumTop = std::max(maximumTop, top);
        }
    }

    // P1 碟形凹陷：在停止面基础上叠加径向抛物凹陷（中心最深），默认 0 = 旧行为。
    const double dishingVoxels = parameters.dishingNm / VoxelSizeNm;
    const int basePlane = parameters.stopMaterialId != 0 ? stopPlane : minimumTop;
    int targetTopGlobal = basePlane - parameters.overPolishDepth;

    int removedVoxels = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            int columnTarget = targetTopGlobal;
            if (dishingVoxels > 0.0) {
                const double nx = (grid.width() <= 1) ? 0.0
                    : (2.0 * x / (grid.width() - 1) - 1.0);
                const double ny = (grid.depth() <= 1) ? 0.0
                    : (2.0 * y / (grid.depth() - 1) - 1.0);
                const double radial = std::min(1.0, qSqrt(nx * nx + ny * ny));
                const double dish = dishingVoxels * (1.0 - radial * radial);
                columnTarget -= stochasticRound(dish, x, y, 0, 0x27D4EB2Fu);
            }
            if (columnTarget < 0) {
                if (error) *error = QStringLiteral("过抛或凹陷深度超过当前最薄材料列的高度。");
                return false;
            }
            for (int z = columnTarget + 1; z < grid.height(); ++z) {
                if (grid.materialAt(x, y, z) == EmptyMaterial) continue;
                grid.setMaterial(x, y, z, EmptyMaterial);
                ++removedVoxels;
            }
        }
    }

    // 处理后表面高差（凹陷存在时不再恒为 0）。
    int finalMin = grid.height();
    int finalMax = -1;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            const int top = grid.topOccupiedZ(x, y);
            finalMin = std::min(finalMin, top);
            finalMax = std::max(finalMax, top);
        }
    }

    QMap<QString, QString> metrics{
        {QStringLiteral("处理前表面高差"), thicknessText(maximumTop - minimumTop)},
        {QStringLiteral("过抛深度"), thicknessText(parameters.overPolishDepth)},
        {QStringLiteral("目标表面高度"), thicknessText(targetTopGlobal + 1)},
        {QStringLiteral("移除材料体素"), QString::number(removedVoxels)},
        {QStringLiteral("处理后表面高差"), thicknessText(finalMax - finalMin)}};
    if (parameters.dishingNm > 0.0) {
        metrics.insert(QStringLiteral("碟形凹陷"),
                       QStringLiteral("%1 nm").arg(parameters.dishingNm, 0, 'f', 0));
    }
    appendSnapshot(QStringLiteral("平坦化"),
                   parameters.dishingNm > 0.0
                       ? QStringLiteral("Mock CMP：以停止面为基准磨除高出材料，"
                                        "并叠加径向碟形凹陷（中心最深）。")
                       : QStringLiteral("Mock CMP：以处理前的最低顶面为停止面，磨除所有高出材料；"
                                        "可选过抛会在找平后继续均匀向下去除。"),
                   std::move(grid), std::move(metrics));
    return true;
}
