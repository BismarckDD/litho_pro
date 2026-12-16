#include "opticalbridge.h"
#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>

class OpticalBridgeTest final : public QObject {
    Q_OBJECT
private slots:
    void readsImageAndComputesMetrics();
    void rejectsInvalidResponses();
    void interpolatesPeriodically();
};

static QJsonObject response()
{
    return {{"protocol", 1}, {"ok", true}, {"engine", "lithorcwa"}, {"normalization", "openframe"},
            {"parameters", QJsonObject{{"pitch_nm", 4}}},
            {"dose_applied", false}, {"x_nm", QJsonArray{-1., 1.}}, {"y_nm", QJsonArray{0.}},
            {"intensity", QJsonArray{QJsonArray{.25, 1.}}}};
}

void OpticalBridgeTest::readsImageAndComputesMetrics()
{
    OpticalImage image; QString error;
    QVERIFY(OpticalImage::fromJson(QJsonDocument(response()).toJson(), &image, &error));
    QCOMPARE(image.xNm, QVector<double>({-1, 1}));
    QCOMPARE(image.intensity, QVector<double>({.25, 1}));
    QCOMPARE(image.minimum, .25); QCOMPARE(image.maximum, 1.); QCOMPARE(image.contrast, .6);
}

void OpticalBridgeTest::rejectsInvalidResponses()
{
    OpticalImage image; QString error;
    QVERIFY(!OpticalImage::fromJson("not-json", &image, &error));
    const auto reject = [&](const QString& key, QJsonValue value) {
        auto object = response(); object.insert(key, value);
        QVERIFY(!OpticalImage::fromJson(QJsonDocument(object).toJson(), &image, &error));
        QVERIFY(!error.isEmpty()); QVERIFY(image.intensity.isEmpty());
    };
    reject("protocol", 2); reject("ok", false); reject("engine", "mock");
    reject("normalization", "raw"); reject("dose_applied", true);
    reject("parameters", QJsonObject{{"pitch_nm",400}});
    reject("x_nm", QJsonArray{1., -1.}); reject("y_nm", QJsonArray{});
    reject("intensity", QJsonArray{QJsonArray{1.}});
    reject("intensity", QJsonArray{QJsonArray{1., -1.}});
    reject("intensity", QJsonArray{QJsonArray{1., QJsonValue::Null}});
}

void OpticalBridgeTest::interpolatesPeriodically()
{
    OpticalImage image; QString error;
    QVERIFY(OpticalImage::fromJson(QJsonDocument(response()).toJson(),&image,&error));
    QCOMPARE(image.samplePeriodic(-1,0),.25);
    QCOMPARE(image.samplePeriodic(1,0),1.);
    QCOMPARE(image.samplePeriodic(0,0),.625);
    QCOMPARE(image.samplePeriodic(2,0),.625);
    QCOMPARE(image.samplePeriodic(-2,0),.625);
    QCOMPARE(image.samplePeriodic(4,100),.625);
}

QTEST_APPLESS_MAIN(OpticalBridgeTest)
#include "test_opticalbridge.moc"
