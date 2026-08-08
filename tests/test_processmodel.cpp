#include "processmodel.h"

#include <QtTest>

class ProcessModelTest final : public QObject {
    Q_OBJECT

private slots:
    void createsInitialMaterialStack();
    void runsCompleteLoopAndKeepsSnapshotsImmutable();
    void supportsRepeatedWorkflowCycles();
    void rejectsInvalidLithographyParameters();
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

QTEST_APPLESS_MAIN(ProcessModelTest)
#include "test_processmodel.moc"
