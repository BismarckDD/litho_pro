#pragma once

#include <QJsonObject>
#include <QVector>
#include <QString>

struct OpticalImage {
    QVector<double> xNm, yNm, intensity; // y-major, x fastest
    double minimum = 0, maximum = 0, contrast = 0;
    QJsonObject parameters;
    double periodNm = 0;
    double samplePeriodic(double xNm, double yNm) const;
    static bool fromJson(const QByteArray& data, OpticalImage* image, QString* error);
};
