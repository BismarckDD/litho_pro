#include "processmodel.h"
#include "measurementruler.h"
#include "snapshotserialization.h"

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

QTEST_APPLESS_MAIN(ProcessModelTest)
#include "test_processmodel.moc"
