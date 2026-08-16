#include "snapshotserialization.h"

#include <QJsonArray>

QJsonObject snapshotToJson(const Snapshot& snapshot)
{
    const VoxelGrid& grid = snapshot.grid;
    QJsonArray runs;
    int currentMaterial = ProcessSimulator::EmptyMaterial;
    int runLength = 0;
    const auto flushRun = [&] {
        if (runLength > 0) runs.append(QJsonArray{currentMaterial, runLength});
    };
    for (int z = 0; z < grid.height(); ++z) {
        for (int y = 0; y < grid.depth(); ++y) {
            for (int x = 0; x < grid.width(); ++x) {
                const int material = grid.materialAt(x, y, z);
                if (runLength == 0) {
                    currentMaterial = material;
                    runLength = 1;
                } else if (material == currentMaterial) {
                    ++runLength;
                } else {
                    flushRun();
                    currentMaterial = material;
                    runLength = 1;
                }
            }
        }
    }
    flushRun();
    QJsonObject metrics;
    for (auto it = snapshot.metrics.cbegin(); it != snapshot.metrics.cend(); ++it)
        metrics[it.key()] = it.value();
    return QJsonObject{
        {QStringLiteral("title"), snapshot.title},
        {QStringLiteral("description"), snapshot.description},
        {QStringLiteral("metrics"), metrics},
        {QStringLiteral("grid"), QJsonObject{
            {QStringLiteral("width"), grid.width()},
            {QStringLiteral("depth"), grid.depth()},
            {QStringLiteral("height"), grid.height()},
            {QStringLiteral("runs"), runs}
        }}
    };
}

bool snapshotFromJson(const QJsonObject& object, const QSet<int>& materialIds,
                      Snapshot* snapshot, QString* error)
{
    if (!snapshot || !object.value(QStringLiteral("grid")).isObject()
        || !object.value(QStringLiteral("metrics")).isObject()) {
        if (error) *error = QStringLiteral("仿真快照字段不完整。");
        return false;
    }
    const QJsonObject gridObject = object.value(QStringLiteral("grid")).toObject();
    const int width = gridObject.value(QStringLiteral("width")).toInt(-1);
    const int depth = gridObject.value(QStringLiteral("depth")).toInt(-1);
    const int height = gridObject.value(QStringLiteral("height")).toInt(-1);
    const qint64 cellCount = static_cast<qint64>(width) * depth * height;
    if (width <= 0 || depth <= 0 || height <= 0 || width > 256 || depth > 256
        || height > 256 || cellCount > 4'000'000
        || !gridObject.value(QStringLiteral("runs")).isArray()) {
        if (error) *error = QStringLiteral("仿真快照网格尺寸无效。");
        return false;
    }
    VoxelGrid grid(width, depth, height);
    qint64 cursor = 0;
    for (const QJsonValue& value : gridObject.value(QStringLiteral("runs")).toArray()) {
        const QJsonArray run = value.toArray();
        if (run.size() != 2) {
            if (error) *error = QStringLiteral("仿真快照包含无效的体素压缩数据。");
            return false;
        }
        const int material = run.at(0).toInt(-1);
        const int count = run.at(1).toInt(-1);
        if (count <= 0 || cursor + count > cellCount
            || (material != ProcessSimulator::EmptyMaterial && !materialIds.contains(material))) {
            if (error) *error = QStringLiteral("仿真快照包含无效的体素压缩数据。");
            return false;
        }
        for (int offset = 0; offset < count; ++offset) {
            const qint64 index = cursor + offset;
            const int x = static_cast<int>(index % width);
            const int y = static_cast<int>((index / width) % depth);
            const int z = static_cast<int>(index / (static_cast<qint64>(width) * depth));
            grid.setMaterial(x, y, z, material);
        }
        cursor += count;
    }
    if (cursor != cellCount) {
        if (error) *error = QStringLiteral("仿真快照体素数量不完整。");
        return false;
    }
    snapshot->title = object.value(QStringLiteral("title")).toString();
    snapshot->description = object.value(QStringLiteral("description")).toString();
    snapshot->grid = std::move(grid);
    snapshot->metrics.clear();
    const QJsonObject metrics = object.value(QStringLiteral("metrics")).toObject();
    for (auto it = metrics.begin(); it != metrics.end(); ++it)
        snapshot->metrics.insert(it.key(), it.value().toString());
    return true;
}
