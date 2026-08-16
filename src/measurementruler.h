#pragma once

#include "processmodel.h"

#include <QVector3D>

struct MeasurementRuler {
    QString name = QStringLiteral("标尺 1");
    QColor color = QColor(QStringLiteral("#F5C242"));
    bool enabled = false;
    QVector3D centerNm{800.0f, 600.0f, 300.0f};
    QVector3D direction{1.0f, 0.0f, 0.0f};
};

struct MeasurementResult {
    bool valid = false;
    int materialId = ProcessSimulator::EmptyMaterial;
    double lengthNm = 0.0;
    QVector3D startVoxel;
    QVector3D endVoxel;
    QString message;
};

[[nodiscard]] MeasurementResult measureMaterialSpan(const Snapshot& snapshot,
                                                    const MeasurementRuler& ruler);
