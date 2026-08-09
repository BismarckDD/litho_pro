#pragma once

#include <QColor>
#include <QMap>
#include <QString>
#include <QVector>

struct MaterialDefinition {
    int id = 0;
    QString name;
    QColor color;
};

class VoxelGrid {
public:
    VoxelGrid() = default;
    VoxelGrid(int width, int depth, int height, int emptyMaterial = 0);

    [[nodiscard]] int width() const { return m_width; }
    [[nodiscard]] int depth() const { return m_depth; }
    [[nodiscard]] int height() const { return m_height; }
    [[nodiscard]] bool isInside(int x, int y, int z) const;
    [[nodiscard]] int materialAt(int x, int y, int z) const;
    void setMaterial(int x, int y, int z, int materialId);
    [[nodiscard]] int topOccupiedZ(int x, int y) const;
    [[nodiscard]] int countMaterial(int materialId) const;
    [[nodiscard]] int occupiedCount() const;

private:
    [[nodiscard]] qsizetype index(int x, int y, int z) const;

    int m_width = 0;
    int m_depth = 0;
    int m_height = 0;
    QVector<int> m_cells;
};

enum class MaskPattern {
    LineSpace,
    ContactArray,
    Cross
};

struct StackParameters {
    int substrateMaterialId = 1;
    int targetMaterialId = 2;
    int substrateThickness = 6;
    int targetThickness = 3;
};

struct LithographyParameters {
    int resistMaterialId = 3;
    int resistThickness = 4;
    MaskPattern pattern = MaskPattern::LineSpace;
    int pitch = 8;
    int opening = 4;
    double sidewallAngleDegrees = 85.0;
    double edgeRoughnessNm = 25.0;
};

struct CoatParameters {
    int resistMaterialId = 3;
    int thickness = 4;
};

struct ExposureParameters {
    int resistMaterialId = 3;
    MaskPattern pattern = MaskPattern::LineSpace;
    int pitch = 8;
    int opening = 4;
    QString source = QStringLiteral("KrF");
    double wavelengthNm = 248.0;
    double doseMjCm2 = 25.0;
    double sidewallAngleDegrees = 85.0;
    double edgeRoughnessNm = 25.0;
};

struct EtchParameters {
    int targetMaterialId = 2;
    int resistMaterialId = 3;
    int depth = 3;
    int resistLoss = 1;
    double sidewallAngleDegrees = 82.0;
    double depthNonuniformityPercent = 8.0;
    double sidewallRoughnessNm = 25.0;
};

struct DepositionParameters {
    int filmMaterialId = 4;
    int resistMaterialId = 3;
    int thickness = 2;
    bool stripResistFirst = true;
};

struct PlanarizationParameters {
    int overPolishDepth = 0;
};

struct Snapshot {
    QString title;
    QString description;
    VoxelGrid grid;
    QMap<QString, QString> metrics;
};

class ProcessSimulator {
public:
    static constexpr int EmptyMaterial = 0;
    static constexpr double VoxelSizeNm = 50.0;

    ProcessSimulator(int width = 32, int depth = 24, int height = 24);

    void setMaterials(const QVector<MaterialDefinition>& materials);
    [[nodiscard]] const QVector<MaterialDefinition>& materials() const { return m_materials; }
    [[nodiscard]] const QVector<Snapshot>& snapshots() const { return m_snapshots; }
    [[nodiscard]] const Snapshot& currentSnapshot() const;
    void startFromSnapshot(const Snapshot& snapshot);
    void replaceSnapshots(QVector<Snapshot> snapshots);

    bool reset(const StackParameters& parameters, QString* error = nullptr);
    bool applyCoat(const CoatParameters& parameters, QString* error = nullptr);
    bool applyExposure(const ExposureParameters& parameters, QString* error = nullptr);
    bool applyLithography(const LithographyParameters& parameters, QString* error = nullptr);
    bool applyEtch(const EtchParameters& parameters, QString* error = nullptr);
    bool applyDeposition(const DepositionParameters& parameters, QString* error = nullptr);
    bool applyPlanarization(const PlanarizationParameters& parameters,
                            QString* error = nullptr);

private:
    [[nodiscard]] bool materialExists(int materialId) const;
    [[nodiscard]] bool isMaskOpen(MaskPattern pattern, int x, int y, int pitch, int opening) const;
    [[nodiscard]] bool isProfiledMaskOpen(MaskPattern pattern, int x, int y, int z,
                                          int pitch, int opening, double normalizedHeight,
                                          int resistThickness, double sidewallAngleDegrees,
                                          double edgeRoughnessNm) const;
    void appendSnapshot(QString title, QString description, VoxelGrid grid,
                        QMap<QString, QString> metrics);

    int m_width;
    int m_depth;
    int m_height;
    QVector<MaterialDefinition> m_materials;
    QVector<Snapshot> m_snapshots;
};
