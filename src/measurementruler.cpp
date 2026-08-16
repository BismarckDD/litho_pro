#include "measurementruler.h"

#include <QtMath>

#include <algorithm>
#include <cmath>

namespace {
int materialAtPoint(const VoxelGrid& grid, const QVector3D& point)
{
    const int x = static_cast<int>(std::floor(point.x()));
    const int y = static_cast<int>(std::floor(point.y()));
    const int z = static_cast<int>(std::floor(point.z()));
    return grid.materialAt(x, y, z);
}
}

MeasurementResult measureMaterialSpan(const Snapshot& snapshot,
                                      const MeasurementRuler& ruler)
{
    MeasurementResult result;
    if (!ruler.enabled) {
        result.message = QStringLiteral("标尺未启用");
        return result;
    }

    const VoxelGrid& grid = snapshot.grid;
    const QVector3D center = ruler.centerNm / static_cast<float>(ProcessSimulator::VoxelSizeNm);
    if (center.x() < 0.0f || center.y() < 0.0f || center.z() < 0.0f
        || center.x() >= grid.width() || center.y() >= grid.depth()
        || center.z() >= grid.height()) {
        result.message = QStringLiteral("中心点超出仿真区域");
        return result;
    }

    QVector3D direction = ruler.direction;
    if (direction.lengthSquared() < 1.0e-8f) {
        result.message = QStringLiteral("标尺方向不能为零向量");
        return result;
    }
    direction.normalize();
    result.materialId = materialAtPoint(grid, center);
    if (result.materialId == ProcessSimulator::EmptyMaterial) {
        result.message = QStringLiteral("中心点处没有材料");
        return result;
    }

    // Half-nanometre samples give stable results on the 50 nm voxel grid while
    // still supporting arbitrary three-dimensional ruler directions.
    constexpr float stepVoxels = 0.01f;
    const float maximumDistance = std::sqrt(
        static_cast<float>(grid.width() * grid.width()
                           + grid.depth() * grid.depth()
                           + grid.height() * grid.height())) + 2.0f;
    const auto distanceToBoundary = [&](float sign) {
        float previous = 0.0f;
        for (float distance = stepVoxels; distance <= maximumDistance;
             distance += stepVoxels) {
            const QVector3D point = center + direction * (sign * distance);
            if (materialAtPoint(grid, point) != result.materialId)
                return 0.5f * (previous + distance);
            previous = distance;
        }
        return previous;
    };

    const float backward = distanceToBoundary(-1.0f);
    const float forward = distanceToBoundary(1.0f);
    result.startVoxel = center - direction * backward;
    result.endVoxel = center + direction * forward;
    result.lengthNm = (backward + forward) * ProcessSimulator::VoxelSizeNm;
    result.valid = result.lengthNm > 0.0;
    result.message = result.valid ? QStringLiteral("测量完成") : QStringLiteral("未找到连续材料");
    return result;
}
