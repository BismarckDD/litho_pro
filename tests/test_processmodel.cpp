#include "processmodel.h"
#include "processlibrary.h"
#include "measurementruler.h"
#include "snapshotserialization.h"
#include <QJsonArray>
#include <QJsonDocument>

#include <QtTest>

#include <algorithm>
#include <cmath>

class ProcessModelTest final : public QObject {
    Q_OBJECT

private slots:
    void createsInitialMaterialStack();
    void runsCompleteLoopAndKeepsSnapshotsImmutable();
    void supportsRepeatedWorkflowCycles();
    void rejectsInvalidLithographyParameters();
    void planarizationFlattensTheUpperSurface();
    void lithographyCreatesTaperedResistSidewalls();
    void etchCreatesTaperedMaterialSidewalls();
    void measurementRulerTracksMaterialSpan();
    void snapshotSerializationRoundTripsSimulationResult();
    // —— P1：变体分支与掩膜几何/噪声参数 ——
    void exposureBiasWidensOpenings();
    void maskShiftTranslatesPattern();
    void edgeNoiseSeedIsReproducible();
    void etchStraightProfileHasVerticalSidewalls();
    void planarizingDepositionFillsTrenches();
    void dishingDepressesTheCenter();
    void planarizationStopsOnMaterialLayer();
    void processDispatchMatchesLibraryAvailability();
    void planarProcessDispatchUsesPlanarSolver();
    void unavailableModelsLeaveSnapshotsUnchanged();
    void thresholdDevelopmentUsesDoseAndProtectsMaterial();
    void thresholdDevelopmentRejectsStaleInputs();
};

void ProcessModelTest::createsInitialMaterialStack()
{
    ProcessSimulator simulator(16, 12, 18);
    const Snapshot& initial = simulator.currentSnapshot();

    QCOMPARE(initial.grid.countMaterial(1), 16 * 12 * 6);
    QCOMPARE(initial.grid.countMaterial(2), 16 * 12 * 3);
    QCOMPARE(initial.grid.countMaterial(3), 0);
    QCOMPARE(simulator.snapshots().size(), 1);
}

void ProcessModelTest::runsCompleteLoopAndKeepsSnapshotsImmutable()
{
    ProcessSimulator simulator(16, 12, 18);
    const int initialOxide = simulator.currentSnapshot().grid.countMaterial(2);

    QString error;
    QVERIFY2(simulator.applyLithography(LithographyParameters{}, &error), qPrintable(error));
    const int resistAfterLithography = simulator.currentSnapshot().grid.countMaterial(3);
    QVERIFY(resistAfterLithography > 0);
    QVERIFY(resistAfterLithography < 16 * 12 * 4);

    QVERIFY2(simulator.applyEtch(EtchParameters{}, &error), qPrintable(error));
    const int oxideAfterEtch = simulator.currentSnapshot().grid.countMaterial(2);
    QVERIFY(oxideAfterEtch < initialOxide);
    QVERIFY(oxideAfterEtch > 0);

    QVERIFY2(simulator.applyDeposition(DepositionParameters{}, &error), qPrintable(error));
    QCOMPARE(simulator.snapshots().size(), 4);
    QCOMPARE(simulator.currentSnapshot().grid.countMaterial(3), 0);
    QVERIFY(simulator.currentSnapshot().grid.countMaterial(4) > 0);

    QCOMPARE(simulator.snapshots().at(0).grid.countMaterial(2), initialOxide);
    QCOMPARE(simulator.snapshots().at(1).grid.countMaterial(3), resistAfterLithography);
}

void ProcessModelTest::rejectsInvalidLithographyParameters()
{
    ProcessSimulator simulator;
    LithographyParameters parameters;
    parameters.pitch = 4;
    parameters.opening = 4;
    QString error;
    QVERIFY(!simulator.applyLithography(parameters, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(simulator.snapshots().size(), 1);
}

void ProcessModelTest::supportsRepeatedWorkflowCycles()
{
    ProcessSimulator simulator(16, 12, 24);
    QString error;
    QVERIFY2(simulator.reset({1, 2, 5, 0}, &error), qPrintable(error));
    QVERIFY2(simulator.applyDeposition({2, 3, 2, true}, &error), qPrintable(error));
    QVERIFY2(simulator.applyCoat({3, 3}, &error), qPrintable(error));
    QVERIFY2(simulator.applyExposure({3, MaskPattern::LineSpace, 8, 4,
                                      QStringLiteral("KrF"), 248.0, 25.0}, &error),
             qPrintable(error));
    QVERIFY2(simulator.applyEtch({2, 3, 2, 1}, &error), qPrintable(error));

    QVERIFY2(simulator.applyDeposition({4, 3, 2, true}, &error), qPrintable(error));
    QVERIFY2(simulator.applyCoat({3, 2}, &error), qPrintable(error));
    QVERIFY2(simulator.applyExposure({3, MaskPattern::ContactArray, 8, 3,
                                      QStringLiteral("ArF"), 193.0, 30.0}, &error),
             qPrintable(error));
    QVERIFY2(simulator.applyEtch({4, 3, 1, 1}, &error), qPrintable(error));

    QCOMPARE(simulator.snapshots().size(), 9);
    QVERIFY(simulator.currentSnapshot().grid.countMaterial(4) > 0);
    QCOMPARE(simulator.snapshots().first().grid.countMaterial(2), 0);
}

void ProcessModelTest::planarizationFlattensTheUpperSurface()
{
    ProcessSimulator simulator(16, 12, 18);
    QString error;
    QVERIFY2(simulator.applyLithography(LithographyParameters{}, &error), qPrintable(error));
    QVERIFY(simulator.currentSnapshot().grid.countMaterial(3) > 0);

    const VoxelGrid& patterned = simulator.currentSnapshot().grid;
    int minimumTop = patterned.height();
    int maximumTop = -1;
    for (int y = 0; y < patterned.depth(); ++y) {
        for (int x = 0; x < patterned.width(); ++x) {
            minimumTop = std::min(minimumTop, patterned.topOccupiedZ(x, y));
            maximumTop = std::max(maximumTop, patterned.topOccupiedZ(x, y));
        }
    }
    QVERIFY(maximumTop > minimumTop);

    QVERIFY2(simulator.applyPlanarization({0}, &error), qPrintable(error));
    const VoxelGrid& flattened = simulator.currentSnapshot().grid;
    for (int y = 0; y < flattened.depth(); ++y) {
        for (int x = 0; x < flattened.width(); ++x) {
            QCOMPARE(flattened.topOccupiedZ(x, y), minimumTop);
        }
    }
    QCOMPARE(flattened.countMaterial(3), 0);
    QCOMPARE(simulator.snapshots().size(), 3);
}

void ProcessModelTest::lithographyCreatesTaperedResistSidewalls()
{
    ProcessSimulator simulator(24, 16, 24);
    QString error;
    QVERIFY2(simulator.reset({1, 2, 5, 0}, &error), qPrintable(error));
    QVERIFY2(simulator.applyCoat({3, 6}, &error), qPrintable(error));

    ExposureParameters exposure;
    exposure.resistMaterialId = 3;
    exposure.pattern = MaskPattern::LineSpace;
    exposure.pitch = 8;
    exposure.opening = 4;
    exposure.sidewallAngleDegrees = 70.0;
    exposure.edgeRoughnessNm = 0.0;
    QVERIFY2(simulator.applyExposure(exposure, &error), qPrintable(error));

    const VoxelGrid& grid = simulator.currentSnapshot().grid;
    int bottomOpening = 0;
    int topOpening = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            if (grid.materialAt(x, y, 5) != 3) ++bottomOpening;
            if (grid.materialAt(x, y, 10) != 3) ++topOpening;
        }
    }
    QVERIFY(topOpening > bottomOpening);
}

void ProcessModelTest::etchCreatesTaperedMaterialSidewalls()
{
    ProcessSimulator simulator(24, 16, 24);
    QString error;
    QVERIFY2(simulator.reset({1, 2, 5, 4}, &error), qPrintable(error));

    LithographyParameters lithography;
    lithography.resistThickness = 4;
    lithography.pattern = MaskPattern::LineSpace;
    lithography.pitch = 8;
    lithography.opening = 4;
    lithography.sidewallAngleDegrees = 85.0;
    lithography.edgeRoughnessNm = 0.0;
    QVERIFY2(simulator.applyLithography(lithography, &error), qPrintable(error));

    EtchParameters etch;
    etch.targetMaterialId = 2;
    etch.resistMaterialId = 3;
    etch.depth = 4;
    etch.resistLoss = 0;
    etch.sidewallAngleDegrees = 70.0;
    etch.depthNonuniformityPercent = 0.0;
    etch.sidewallRoughnessNm = 0.0;
    QVERIFY2(simulator.applyEtch(etch, &error), qPrintable(error));

    const VoxelGrid& grid = simulator.currentSnapshot().grid;
    int removedAtTop = 0;
    int removedAtBottom = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            if (grid.materialAt(x, y, 8) == 0) ++removedAtTop;
            if (grid.materialAt(x, y, 5) == 0) ++removedAtBottom;
        }
    }
    QVERIFY(removedAtTop > removedAtBottom);
    QVERIFY(removedAtBottom > 0);
}

void ProcessModelTest::measurementRulerTracksMaterialSpan()
{
    Snapshot snapshot;
    snapshot.grid = VoxelGrid(10, 6, 6);
    for (int x = 2; x <= 4; ++x)
        snapshot.grid.setMaterial(x, 3, 2, 7);

    MeasurementRuler ruler;
    ruler.enabled = true;
    ruler.centerNm = QVector3D(175.0f, 175.0f, 125.0f);
    ruler.direction = QVector3D(1.0f, 0.0f, 0.0f);
    const MeasurementResult result = measureMaterialSpan(snapshot, ruler);
    QVERIFY(result.valid);
    QCOMPARE(result.materialId, 7);
    QVERIFY(std::abs(result.lengthNm - 150.0) < 2.0);

    ruler.centerNm = QVector3D(25.0f, 25.0f, 25.0f);
    const MeasurementResult emptyResult = measureMaterialSpan(snapshot, ruler);
    QVERIFY(!emptyResult.valid);
    QCOMPARE(emptyResult.materialId, ProcessSimulator::EmptyMaterial);
}

void ProcessModelTest::snapshotSerializationRoundTripsSimulationResult()
{
    ProcessSimulator simulator(12, 8, 16);
    QString error;
    QVERIFY2(simulator.applyCoat({3, 3}, &error), qPrintable(error));
    QVERIFY2(simulator.applyExposure({3, MaskPattern::LineSpace, 6, 3,
                                      QStringLiteral("KrF"), 248.0, 25.0}, &error),
             qPrintable(error));
    const Snapshot& original = simulator.currentSnapshot();
    const QJsonObject encoded = snapshotToJson(original);
    Snapshot restored;
    QVERIFY2(snapshotFromJson(encoded, QSet<int>{1, 2, 3, 4}, &restored, &error),
             qPrintable(error));
    QCOMPARE(restored.title, original.title);
    QCOMPARE(restored.description, original.description);
    QCOMPARE(restored.metrics, original.metrics);
    QCOMPARE(restored.grid.width(), original.grid.width());
    QCOMPARE(restored.grid.depth(), original.grid.depth());
    QCOMPARE(restored.grid.height(), original.grid.height());
    for (int z = 0; z < original.grid.height(); ++z)
        for (int y = 0; y < original.grid.depth(); ++y)
            for (int x = 0; x < original.grid.width(); ++x)
                QCOMPARE(restored.grid.materialAt(x, y, z), original.grid.materialAt(x, y, z));
}

// —— P1：变体分支与掩膜几何/噪声参数 ——

void ProcessModelTest::exposureBiasWidensOpenings()
{
    ProcessSimulator plain(16, 12, 18);
    ProcessSimulator biased(16, 12, 18);
    QString error;
    QVERIFY2(plain.applyCoat({3, 4}, &error), qPrintable(error));
    QVERIFY2(biased.applyCoat({3, 4}, &error), qPrintable(error));

    ExposureParameters exposure;
    exposure.pattern = MaskPattern::LineSpace;
    exposure.pitch = 8;
    exposure.opening = 4;
    exposure.edgeRoughnessNm = 0.0;
    QVERIFY2(plain.applyExposure(exposure, &error), qPrintable(error));
    exposure.dimensionalBiasNm = 50.0; // +1 voxel → 开口变宽
    QVERIFY2(biased.applyExposure(exposure, &error), qPrintable(error));

    const int plainResist = plain.currentSnapshot().grid.countMaterial(3);
    const int biasedResist = biased.currentSnapshot().grid.countMaterial(3);
    QVERIFY2(biasedResist < plainResist,
             "正尺寸偏差应扩大开口、减少残余光刻胶");
    QVERIFY(biasedResist > 0);
}

void ProcessModelTest::maskShiftTranslatesPattern()
{
    ProcessSimulator plain(16, 12, 18);
    ProcessSimulator shifted(16, 12, 18);
    QString error;
    QVERIFY2(plain.applyCoat({3, 4}, &error), qPrintable(error));
    QVERIFY2(shifted.applyCoat({3, 4}, &error), qPrintable(error));

    ExposureParameters exposure;
    exposure.pattern = MaskPattern::LineSpace;
    exposure.pitch = 8;
    exposure.opening = 4;
    exposure.edgeRoughnessNm = 0.0;
    QVERIFY2(plain.applyExposure(exposure, &error), qPrintable(error));
    exposure.maskShiftXNm = 50.0; // 图形右移 1 voxel
    QVERIFY2(shifted.applyExposure(exposure, &error), qPrintable(error));

    const VoxelGrid& plainGrid = plain.currentSnapshot().grid;
    const VoxelGrid& shiftedGrid = shifted.currentSnapshot().grid;
    // 胶底层 z=9 无锥形扩张，开口集合为纯平移关系（x=4 开口 ⇔ 位移后 x=0 开口）。
    QCOMPARE(plainGrid.materialAt(4, 6, 9), 0);
    QCOMPARE(plainGrid.materialAt(0, 6, 9), 3);
    QCOMPARE(shiftedGrid.materialAt(4, 6, 9), 3);
    QCOMPARE(shiftedGrid.materialAt(0, 6, 9), 0);
    // 平移不改变开口面积。
    QCOMPARE(plainGrid.countMaterial(3), shiftedGrid.countMaterial(3));
}

void ProcessModelTest::edgeNoiseSeedIsReproducible()
{
    QString error;
    ProcessSimulator first(16, 12, 18);
    ProcessSimulator repeat(16, 12, 18);
    ProcessSimulator other(16, 12, 18);
    for (ProcessSimulator* simulator : {&first, &repeat, &other})
        QVERIFY2(simulator->applyCoat({3, 4}, &error), qPrintable(error));

    ExposureParameters exposure;
    exposure.pattern = MaskPattern::LineSpace;
    exposure.pitch = 8;
    exposure.opening = 4;
    exposure.edgeRoughnessNm = 50.0;
    exposure.noiseSeed = 7;
    QVERIFY2(first.applyExposure(exposure, &error), qPrintable(error));
    QVERIFY2(repeat.applyExposure(exposure, &error), qPrintable(error));
    exposure.noiseSeed = 11;
    QVERIFY2(other.applyExposure(exposure, &error), qPrintable(error));

    const auto sameGrid = [](const VoxelGrid& a, const VoxelGrid& b) {
        if (a.width() != b.width() || a.depth() != b.depth() || a.height() != b.height())
            return false;
        for (int z = 0; z < a.height(); ++z)
            for (int y = 0; y < a.depth(); ++y)
                for (int x = 0; x < a.width(); ++x)
                    if (a.materialAt(x, y, z) != b.materialAt(x, y, z)) return false;
        return true;
    };
    QVERIFY2(sameGrid(first.currentSnapshot().grid, repeat.currentSnapshot().grid),
             "相同噪声种子必须给出逐位一致的显影结果");
    QVERIFY2(!sameGrid(first.currentSnapshot().grid, other.currentSnapshot().grid),
             "不同噪声种子应产生不同的边缘噪声实现");
}

void ProcessModelTest::etchStraightProfileHasVerticalSidewalls()
{
    ProcessSimulator simulator(24, 16, 24);
    QString error;
    QVERIFY2(simulator.reset({1, 2, 5, 4}, &error), qPrintable(error));

    LithographyParameters lithography;
    lithography.resistThickness = 4;
    lithography.pattern = MaskPattern::LineSpace;
    lithography.pitch = 8;
    lithography.opening = 4;
    lithography.sidewallAngleDegrees = 85.0;
    lithography.edgeRoughnessNm = 0.0;
    QVERIFY2(simulator.applyLithography(lithography, &error), qPrintable(error));

    EtchParameters etch;
    etch.targetMaterialId = 2;
    etch.resistMaterialId = 3;
    etch.depth = 4;
    etch.resistLoss = 0;
    etch.depthNonuniformityPercent = 0.0;
    etch.sidewallRoughnessNm = 0.0;
    etch.straightProfile = true;
    QVERIFY2(simulator.applyEtch(etch, &error), qPrintable(error));

    const VoxelGrid& grid = simulator.currentSnapshot().grid;
    int removedAtTop = 0;
    int removedAtBottom = 0;
    for (int y = 0; y < grid.depth(); ++y) {
        for (int x = 0; x < grid.width(); ++x) {
            if (grid.materialAt(x, y, 8) == 0) ++removedAtTop;
            if (grid.materialAt(x, y, 5) == 0) ++removedAtBottom;
        }
    }
    // 直壁：无横向收缩，通道内每一深度的去除截面一致。
    QVERIFY(removedAtTop > 0);
    QCOMPARE(removedAtTop, removedAtBottom);
}

void ProcessModelTest::planarizingDepositionFillsTrenches()
{
    Snapshot snapshot;
    snapshot.grid = VoxelGrid(12, 8, 16);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 12; ++x) {
            for (int z = 0; z <= 3; ++z) snapshot.grid.setMaterial(x, y, z, 1);
            const int filmTop = (x < 6) ? 8 : 5; // 右半留出沟槽
            for (int z = 4; z <= filmTop; ++z) snapshot.grid.setMaterial(x, y, z, 2);
        }
    }

    ProcessSimulator simulator(12, 8, 16);
    simulator.startFromSnapshot(snapshot);
    QString error;
    DepositionParameters deposition;
    deposition.filmMaterialId = 4;
    deposition.resistMaterialId = 3;
    deposition.thickness = 2;
    deposition.stripResistFirst = true;
    deposition.planarizingMode = true;
    QVERIFY2(simulator.applyDeposition(deposition, &error), qPrintable(error));

    const VoxelGrid& grid = simulator.currentSnapshot().grid;
    const int targetTop = 8 + 2; // 全局最高顶面 + 名义厚度
    for (int y = 0; y < grid.depth(); ++y)
        for (int x = 0; x < grid.width(); ++x)
            QCOMPARE(grid.topOccupiedZ(x, y), targetTop);
    QVERIFY(grid.countMaterial(4) > 0);
}

void ProcessModelTest::dishingDepressesTheCenter()
{
    Snapshot snapshot;
    snapshot.grid = VoxelGrid(16, 12, 12);
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 16; ++x)
            for (int z = 0; z <= 7; ++z) snapshot.grid.setMaterial(x, y, z, 1);

    ProcessSimulator simulator(16, 12, 12);
    simulator.startFromSnapshot(snapshot);
    QString error;
    PlanarizationParameters parameters;
    parameters.overPolishDepth = 0;
    parameters.dishingNm = 200.0; // 4 voxel 径向凹陷
    QVERIFY2(simulator.applyPlanarization(parameters, &error), qPrintable(error));

    const VoxelGrid& grid = simulator.currentSnapshot().grid;
    const int centerTop = grid.topOccupiedZ(8, 6);
    const int cornerTop = grid.topOccupiedZ(0, 0);
    QCOMPARE(cornerTop, 7); // 角落径向=1，无凹陷
    QVERIFY2(centerTop < cornerTop, "碟形凹陷应使中心低于边缘");
}

void ProcessModelTest::planarizationStopsOnMaterialLayer()
{
    Snapshot snapshot;
    snapshot.grid = VoxelGrid(12, 8, 16);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 12; ++x) {
            for (int z = 0; z <= 3; ++z) snapshot.grid.setMaterial(x, y, z, 1);
            for (int z = 4; z <= 5; ++z) snapshot.grid.setMaterial(x, y, z, 2); // 停止层
            const int filmTop = (x < 6) ? 9 : 7; // 覆盖层厚度不均
            for (int z = 6; z <= filmTop; ++z) snapshot.grid.setMaterial(x, y, z, 4);
        }
    }

    // 停止于材料层：磨到停止层（材料 2）最低顶面为止。
    ProcessSimulator stopOnMaterial(12, 8, 16);
    stopOnMaterial.startFromSnapshot(snapshot);
    QString error;
    PlanarizationParameters parameters;
    parameters.stopMaterialId = 2;
    QVERIFY2(stopOnMaterial.applyPlanarization(parameters, &error), qPrintable(error));
    const VoxelGrid& stopped = stopOnMaterial.currentSnapshot().grid;
    for (int y = 0; y < stopped.depth(); ++y)
        for (int x = 0; x < stopped.width(); ++x)
            QCOMPARE(stopped.topOccupiedZ(x, y), 5);
    QCOMPARE(stopped.countMaterial(4), 0);
    QCOMPARE(stopped.countMaterial(2), 12 * 8 * 2);

    // 对照：默认最低顶面停止只磨到覆盖层最薄列的顶面（z=7）。
    ProcessSimulator lowestPlane(12, 8, 16);
    lowestPlane.startFromSnapshot(snapshot);
    QVERIFY2(lowestPlane.applyPlanarization({0}, &error), qPrintable(error));
    const VoxelGrid& ground = lowestPlane.currentSnapshot().grid;
    for (int y = 0; y < ground.depth(); ++y)
        for (int x = 0; x < ground.width(); ++x)
            QCOMPARE(ground.topOccupiedZ(x, y), 7);
}

void ProcessModelTest::processDispatchMatchesLibraryAvailability()
{
    int executableCount = 0;
    for (const auto& type : ProcessLibrary::builtinTypes()) {
        if (type.isGroup) continue;
        ProcessSimulator simulator;
        QString error;
        if (type.typeId == QStringLiteral("exposure"))
            QVERIFY(simulator.applyCoat({}, &error));
        const auto before = simulator.snapshots().size();
        const bool succeeded = simulator.applyProcess(type.typeId, {}, 3, &error);
        QVERIFY2(succeeded == type.available, qPrintable(type.typeId + ": " + error));
        if (type.available) {
            ++executableCount;
            QVERIFY2(error.isEmpty(), qPrintable(error));
        } else {
            QVERIFY(!error.isEmpty());
            QCOMPARE(simulator.snapshots().size(), before);
        }
        ProcessLibrary library;
        QCOMPARE(!library.makeEntryFromType(type.typeId).entryId.isEmpty(), type.available);
    }
    QCOMPARE(executableCount, 10);
}

void ProcessModelTest::planarProcessDispatchUsesPlanarSolver()
{
    Snapshot trench;
    trench.grid = VoxelGrid(12, 8, 20);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 12; ++x)
            for (int z = 0; z < (x < 4 || x >= 8 ? 6 : 2); ++z)
                trench.grid.setMaterial(x, y, z, 1);
    ProcessSimulator planar, conformal, legacy;
    planar.startFromSnapshot(trench);
    conformal.startFromSnapshot(trench);
    legacy.startFromSnapshot(trench);
    QString error;
    const QVariantMap p{{"material", 2}, {"thickness", 50}, {"strip", false}};
    QVERIFY2(planar.applyProcess("deposition.planar", p, 3, &error), qPrintable(error));
    QVERIFY2(conformal.applyProcess("deposition.conformal", p, 3, &error), qPrintable(error));
    auto old = p;
    old.insert("mode", "planarizing");
    QVERIFY2(legacy.applyProcess("deposition", old, 3, &error), qPrintable(error));
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 12; ++x) {
            QCOMPARE(planar.currentSnapshot().grid.topOccupiedZ(x, y), 6);
            QCOMPARE(legacy.currentSnapshot().grid.topOccupiedZ(x, y), 6);
        }
    QVERIFY(conformal.currentSnapshot().grid.topOccupiedZ(6, 4) < 6);
    QVERIFY(planar.currentSnapshot().grid.countMaterial(2)
            > conformal.currentSnapshot().grid.countMaterial(2));
}

void ProcessModelTest::unavailableModelsLeaveSnapshotsUnchanged()
{
    ProcessSimulator simulator;
    const Snapshot before = simulator.currentSnapshot();
    const auto count = simulator.snapshots().size();
    QString error;
    QVERIFY(!simulator.applyProcess("exposure", {{"imaging", "rcwa"}}, 3, &error));
    QVERIFY(error.contains("RCWA"));
    QVERIFY(!simulator.applyProcess("exposure", {{"imaging", "unknown"}}, 3, &error));
    QVERIFY(!simulator.applyProcess("etch.basic", {{"profile", "unknown"}}, 3, &error));
    QVERIFY(!simulator.applyProcess("unknown", {}, 3, &error));
    QVERIFY(!simulator.applyProcess("doping", {}, 3, &error));
    for (const auto& type : ProcessLibrary::builtinTypes()) {
        if (type.isGroup || type.available) continue;
        QVERIFY(!simulator.applyProcess(type.typeId, {}, 3, &error));
        QVERIFY(error.contains(type.defaultName));
    }
    QCOMPARE(simulator.snapshots().size(), count);
    const auto& after = simulator.currentSnapshot();
    QCOMPARE(after.description, before.description);
    QCOMPARE(after.metrics, before.metrics);
    for (int z = 0; z < before.grid.height(); ++z)
        for (int y = 0; y < before.grid.depth(); ++y)
            for (int x = 0; x < before.grid.width(); ++x)
                QCOMPARE(after.grid.materialAt(x, y, z), before.grid.materialAt(x, y, z));
}

static QVariantMap thresholdParameters()
{
    auto p = ProcessLibrary::defaultParametersForType("exposure");
    p.insert("imaging", "rcwa");
    p.insert("opticalResult", QJsonObject{
        {"protocol", 1}, {"ok", true}, {"engine", "lithorcwa"},
        {"normalization", "openframe"}, {"dose_applied", false},
        {"model", "single_point_unpolarized_dry_zero_defocus"},
        {"parameters", QJsonObject{{"pattern", "line_space"}, {"pitch_nm", 400},
                                   {"opening_nm", 200}, {"wavelength_nm", 248}}},
        {"x_nm", QJsonArray{-175,-125,-75,-25,25,75,125,175}}, {"y_nm", QJsonArray{0}},
        {"intensity", QJsonArray{QJsonArray{.1,.2,.8,1.,1.,.8,.2,.1}}}
    }.toVariantMap());
    return p;
}

void ProcessModelTest::thresholdDevelopmentUsesDoseAndProtectsMaterial()
{
    ProcessSimulator initial(16,8,20); QString error;
    QVERIFY(initial.applyCoat({3,4}, &error));
    const auto before = initial.currentSnapshot();
    int lastRemoved = -1;
    for (double dose : {10.,25.,100.}) {
        ProcessSimulator sim(16,8,20); sim.startFromSnapshot(before);
        auto p = thresholdParameters(); p.insert("dose",dose);
        QVERIFY2(sim.applyProcess("exposure",p,3,&error),qPrintable(error));
        const int removed = before.grid.countMaterial(3)-sim.currentSnapshot().grid.countMaterial(3);
        QVERIFY(removed > lastRemoved); lastRemoved = removed;
        QCOMPARE(sim.currentSnapshot().grid.countMaterial(1),before.grid.countMaterial(1));
        QCOMPARE(sim.currentSnapshot().grid.countMaterial(2),before.grid.countMaterial(2));
        QCOMPARE(initial.currentSnapshot().grid.countMaterial(3),before.grid.countMaterial(3));
        if (dose == 10.) QCOMPARE(removed,0);
        if (dose == 25.) {
            QCOMPARE(removed,16*8*4/2);
            const auto& grid=sim.currentSnapshot().grid;
            for (int y=0; y<8; ++y)
                for (int x=0; x<8; ++x) QCOMPARE(grid.topOccupiedZ(x,y),grid.topOccupiedZ(x+8,y));
            const auto afterDevelop=sim.currentSnapshot();
            QVERIFY(sim.applyEtch({2,3,2,0,82,0,0,true},&error));
            QVERIFY(sim.currentSnapshot().grid.countMaterial(2)<before.grid.countMaterial(2));
            // A protected column retains the film; an open column is etched.
            QCOMPARE(sim.currentSnapshot().grid.materialAt(4,0,8),2);
            QCOMPARE(sim.currentSnapshot().grid.materialAt(0,0,8),0);
            Snapshot loaded;
            QVERIFY(snapshotFromJson(snapshotToJson(afterDevelop),{1,2,3,4},&loaded,&error));
            QCOMPARE(loaded.metrics,afterDevelop.metrics);
            QCOMPARE(loaded.grid.countMaterial(3),afterDevelop.grid.countMaterial(3));
        }
    }
    ProcessSimulator clear(16,8,20); clear.startFromSnapshot(before);
    auto p=thresholdParameters(); p.insert("developmentThreshold",1.);
    // Simulate saving and reloading node parameters, including optical arrays.
    p=QJsonDocument::fromJson(QJsonDocument(QJsonObject::fromVariantMap(p)).toJson()).object().toVariantMap();
    QVERIFY(clear.applyProcess("exposure",p,3,&error));
    QCOMPARE(clear.currentSnapshot().grid.countMaterial(3),0);
}

void ProcessModelTest::thresholdDevelopmentRejectsStaleInputs()
{
    ProcessSimulator sim; QString error;
    QVERIFY(sim.applyCoat({},&error));
    const int count=sim.snapshots().size(), resist=sim.currentSnapshot().grid.countMaterial(3);
    for (const auto& change : {QPair<QString,QVariant>{"pitch",450}, {"opening",250}, {"wavelength",193.},
                              {"dose",0.}, {"developmentThreshold",-1.}, {"pattern",1}, {"maskShiftX",50.}}) {
        auto p=thresholdParameters(); p.insert(change.first,change.second);
        QVERIFY2(!sim.applyProcess("exposure",p,3,&error),qPrintable(change.first));
        QVERIFY(!error.isEmpty()); QCOMPARE(sim.snapshots().size(),count);
        QCOMPARE(sim.currentSnapshot().grid.countMaterial(3),resist);
    }
    auto p=thresholdParameters();
    auto result=p.value("opticalResult").toMap(); result.insert("dose_applied",true); p.insert("opticalResult",result);
    QVERIFY(!sim.applyProcess("exposure",p,3,&error));
}

QTEST_APPLESS_MAIN(ProcessModelTest)
#include "test_processmodel.moc"
