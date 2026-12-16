#pragma once

#include <QColor>
#include <QMap>
#include <QString>
#include <QVector>
#include <QVariantMap>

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

// 曝光边缘噪声模型（P1；默认 Spatial 与旧版逐位一致）。
enum class EdgeNoiseType {
    Spatial, // 空间相关（按图形特征采样，现状）
    White    // 逐体素独立白噪声
};

// 曝光掩膜几何与边缘噪声选项（P1）。全部默认值 = 旧行为。
struct MaskNoiseOptions {
    double dimensionalBiasNm = 0.0;  // 尺寸偏差（正值开口变宽）
    double maskShiftXNm = 0.0;       // 掩膜位移 X（正值图形右移）
    double maskShiftYNm = 0.0;       // 掩膜位移 Y（正值图形下移）
    EdgeNoiseType noiseType = EdgeNoiseType::Spatial;
    double corrLengthNm = 0.0;       // 噪声相关长度；0 = 按图形特征采样（现状）
    int noiseSeed = 0;               // 随机种子；0 = 默认盐值（现状）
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
    // —— P1：掩膜几何与边缘噪声（默认值 = 旧行为）——
    double dimensionalBiasNm = 0.0;
    double maskShiftXNm = 0.0;
    double maskShiftYNm = 0.0;
    EdgeNoiseType noiseType = EdgeNoiseType::Spatial;
    double corrLengthNm = 0.0;
    int noiseSeed = 0;
};

struct EtchParameters {
    int targetMaterialId = 2;
    int resistMaterialId = 3;
    int depth = 3;
    int resistLoss = 1;
    double sidewallAngleDegrees = 82.0;
    double depthNonuniformityPercent = 8.0;
    double sidewallRoughnessNm = 25.0;
    // —— P1：轮廓变体（false = 锥形侧壁，旧行为）——
    bool straightProfile = false;
};

struct DepositionParameters {
    int filmMaterialId = 4;
    int resistMaterialId = 3;
    int thickness = 2;
    bool stripResistFirst = true;
    // —— P1：沉积变体（false = 共形沉积，旧行为）——
    bool planarizingMode = false;
};

struct PlanarizationParameters {
    int overPolishDepth = 0;
    // —— P1：停止规则变体（0 = 最低顶面停止，旧行为）——
    int stopMaterialId = 0;
    double dishingNm = 0.0;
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
    bool applyProcess(const QString& typeId, const QVariantMap& parameters,
                      int branchResistMaterialId = 3, QString* error = nullptr);
    bool applyCoat(const CoatParameters& parameters, QString* error = nullptr);
    bool applyExposure(const ExposureParameters& parameters, QString* error = nullptr);
    bool applyThresholdDevelopment(const QVariantMap& parameters, QString* error = nullptr);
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
                                          double edgeRoughnessNm,
                                          const MaskNoiseOptions& noise = {}) const;
    void appendSnapshot(QString title, QString description, VoxelGrid grid,
                        QMap<QString, QString> metrics);

    int m_width;
    int m_depth;
    int m_height;
    QVector<MaterialDefinition> m_materials;
    QVector<Snapshot> m_snapshots;
};
