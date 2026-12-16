#include "opticalpreviewdialog.h"
#include "processmodel.h"
#include "processlibrary.h"
#include <QtTest>
#include <QLabel>
#include <QPushButton>
#include <QProcess>
#include <QFontDatabase>

class OpticalPreviewTest final : public QObject {
    Q_OBJECT
private slots:
    void realWorkerCompletesWithoutBlockingDialog();
};

void OpticalPreviewTest::realWorkerCompletesWithoutBlockingDialog()
{
    if (!qEnvironmentVariableIsSet("LITHOPRO_TEST_ENGINE"))
        QSKIP("Set LITHOPRO_TEST_ENGINE and configure optical/local-runtime.json for integration testing");
#ifdef Q_OS_WIN
    // The offscreen platform has no system font discovery on Windows.
    const int fontId = QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR")+"/Fonts/msyh.ttc");
    if (fontId >= 0) QApplication::setFont(QFont(QFontDatabase::applicationFontFamilies(fontId).first(), 9));
#endif
    OpticalPreviewDialog dialog({},nullptr,true);
    dialog.show();
    auto* run = dialog.findChild<QPushButton*>("opticalRun");
    auto* cancel = dialog.findChild<QPushButton*>("opticalCancel");
    auto* status = dialog.findChild<QLabel*>("opticalStatus");
    QVERIFY(run); QVERIFY(cancel); QVERIFY(status);
    run->click();
    QVERIFY(!run->isEnabled()); QVERIFY(cancel->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 30000);
    QVERIFY2(status->text().contains(QStringLiteral("RCWA 完成")), qPrintable(status->text()));
    QVERIFY(!cancel->isEnabled());
    QVERIFY(dialog.grab().save(QCoreApplication::applicationDirPath()+"/optical-preview.png"));
    // A completed preview can be re-run, and cancel must not accept a partial result.
    run->click();
    cancel->click();
    QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(), 5000);
    QVERIFY2(status->text().contains(QStringLiteral("取消")), qPrintable(status->text()));
    auto* apply = dialog.findChild<QPushButton*>("opticalApply");
    QVERIFY(apply); QVERIFY(!apply->isEnabled()); QVERIFY(dialog.result().isEmpty());
    run->click();
    QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled(),30000);
    QVERIFY2(apply->isEnabled(),qPrintable(status->text()));
    apply->click();
    QCOMPARE(dialog.QDialog::result(),QDialog::Accepted);
    ProcessSimulator sim; QString error;
    QVERIFY(sim.applyCoat({},&error));
    const int coated=sim.currentSnapshot().grid.countMaterial(3);
    auto p=ProcessLibrary::defaultParametersForType("exposure");
    p.insert("imaging","rcwa"); p.insert("opticalResult",dialog.result());
    QVERIFY2(sim.applyProcess("exposure",p,3,&error),qPrintable(error));
    QVERIFY(sim.currentSnapshot().grid.countMaterial(3)>0);
    QVERIFY(sim.currentSnapshot().grid.countMaterial(3)<coated);
    const auto film=sim.currentSnapshot().grid.countMaterial(2);
    QVERIFY(sim.applyEtch({2,3,2,0,82,0,0,true},&error));
    QVERIFY(sim.currentSnapshot().grid.countMaterial(2)<film);
}

QTEST_MAIN(OpticalPreviewTest)
#include "test_opticalpreview.moc"
