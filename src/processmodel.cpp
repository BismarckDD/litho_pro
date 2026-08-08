#include "processmodel.h"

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

bool ProcessSimulator::applyExposure(const ExposureParameters& parameters, QString* error)
{
    if (m_snapshots.isEmpty() || !materialExists(parameters.resistMaterialId)) {
        if (error) *error = QStringLiteral("曝光前需要有效的光刻胶状态。");
        return false;
    }
    if (parameters.pitch < 2 || parameters.opening <= 0
        || parameters.opening >= parameters.pitch || parameters.wavelengthNm <= 0.0
        || parameters.doseMjCm2 <= 0.0) {
        if (error) *error = QStringLiteral("曝光参数无效：开口应小于节距，波长和剂量应大于 0。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    int removed = 0;
    int openColumns = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            if (!isMaskOpen(parameters.pattern, x, y, parameters.pitch, parameters.opening)) continue;
            ++openColumns;
            for (int z = 0; z < grid.height(); ++z) {
                if (grid.materialAt(x, y, z) == parameters.resistMaterialId) {
                    grid.setMaterial(x, y, z, EmptyMaterial);
                    ++removed;
                }
            }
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
                   QStringLiteral("Mock 光学曝光：按光源和掩膜参数移除正胶曝光区，形成刻蚀窗口。"),
                   std::move(grid),
                   {{QStringLiteral("光源"), parameters.source},
                    {QStringLiteral("波长"), QStringLiteral("%1 nm").arg(parameters.wavelengthNm, 0, 'f', 1)},
                    {QStringLiteral("剂量"), QStringLiteral("%1 mJ/cm²").arg(parameters.doseMjCm2, 0, 'f', 1)},
                    {QStringLiteral("掩膜"), patternName},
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
        || parameters.opening <= 0 || parameters.opening >= parameters.pitch) {
        if (error) *error = QStringLiteral("光刻参数无效：开口必须小于节距，厚度必须大于 0。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    int coatedColumns = 0;
    int openColumns = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            if (isMaskOpen(parameters.pattern, x, y, parameters.pitch, parameters.opening)) {
                ++openColumns;
                continue;
            }
            const int top = grid.topOccupiedZ(x, y);
            if (top + parameters.resistThickness >= grid.height()) {
                if (error) *error = QStringLiteral("光刻胶超出仿真域，请减小厚度或初始膜栈。");
                return false;
            }
            for (int dz = 1; dz <= parameters.resistThickness; ++dz) {
                grid.setMaterial(x, y, top + dz, parameters.resistMaterialId);
            }
            ++coatedColumns;
        }
    }

    QString patternName = QStringLiteral("线/空阵列");
    if (parameters.pattern == MaskPattern::ContactArray) patternName = QStringLiteral("接触孔阵列");
    if (parameters.pattern == MaskPattern::Cross) patternName = QStringLiteral("十字开口");

    appendSnapshot(
        QStringLiteral("S1 · 光刻（涂胶、曝光、显影）"),
        QStringLiteral("采用 %1 掩膜；显影后保留光刻胶掩膜，并暴露待刻蚀区域。").arg(patternName),
        std::move(grid),
        {{QStringLiteral("光刻胶厚度"), thicknessText(parameters.resistThickness)},
         {QStringLiteral("掩膜节距"), thicknessText(parameters.pitch)},
         {QStringLiteral("开口宽度"), thicknessText(parameters.opening)},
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
    if (parameters.depth <= 0) {
        if (error) *error = QStringLiteral("刻蚀深度必须大于 0。");
        return false;
    }

    VoxelGrid grid = currentSnapshot().grid;
    int removedTarget = 0;
    int removedResist = 0;
    int protectedColumns = 0;

    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            const int originalTop = grid.topOccupiedZ(x, y);
            const bool protectedByResist = originalTop >= 0
                && grid.materialAt(x, y, originalTop) == parameters.resistMaterialId;

            if (protectedByResist) {
                ++protectedColumns;
                for (int loss = 0; loss < parameters.resistLoss; ++loss) {
                    const int top = grid.topOccupiedZ(x, y);
                    if (top >= 0 && grid.materialAt(x, y, top) == parameters.resistMaterialId) {
                        grid.setMaterial(x, y, top, EmptyMaterial);
                        ++removedResist;
                    }
                }
                continue;
            }

            int remaining = parameters.depth;
            for (int z = grid.topOccupiedZ(x, y); z >= 0 && remaining > 0; --z) {
                const int materialId = grid.materialAt(x, y, z);
                if (materialId == parameters.targetMaterialId) {
                    grid.setMaterial(x, y, z, EmptyMaterial);
                    ++removedTarget;
                    --remaining;
                } else if (materialId != EmptyMaterial) {
                    break;
                }
            }
        }
    }

    appendSnapshot(
        QStringLiteral("S2 · 选择性刻蚀"),
        QStringLiteral("光刻胶作为硬掩膜的简化方向性刻蚀；开放区域按设定深度移除目标材料。"),
        std::move(grid),
        {{QStringLiteral("目标刻蚀深度"), thicknessText(parameters.depth)},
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
