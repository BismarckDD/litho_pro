#pragma once

#include "measurementruler.h"
#include "processmodel.h"

#include <QOpenGLBuffer>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QMatrix4x4>
#include <QMap>
#include <QPoint>
#include <QVector>

#include <array>
#include <functional>

class QKeyEvent;
class QPainter;
class QWidget;

class ProcessView3D final : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
public:
    struct RegionFilter {
        bool enabled = false;
        int minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;
    };
    explicit ProcessView3D(QWidget* parent = nullptr);
    ~ProcessView3D() override;

    void setScene(const Snapshot& snapshot, const QVector<MaterialDefinition>& materials);
    void setMeasurementRulers(const QVector<MeasurementRuler>& rulers);
    void setAxesVisible(bool visible);
    void setMaterialRendering(const QMap<int, double>& opacity);
    void setRegionFilter(const RegionFilter& region);
    [[nodiscard]] bool axesVisible() const { return m_axesVisible; }
    [[nodiscard]] const QVector<MeasurementResult>& measurementResults() const { return m_measurementResults; }
    void beginRulerPlacement(int rulerIndex);
    void cancelRulerPlacement();
    [[nodiscard]] bool isPlacingRuler() const { return m_placementRulerIndex >= 0; }
    std::function<void(int, const QVector3D&)> rulerCenterPicked;
    std::function<void()> rulerPlacementEnded;
    void resetCamera();

protected:
    void initializeGL() override;
    void resizeGL(int width, int height) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    struct Vertex {
        QVector3D position;
        QVector3D normal;
        QVector4D color;
    };

    [[nodiscard]] QColor materialColor(int materialId) const;
    void rebuildMesh();
    void appendFace(QVector<Vertex>& vertices, const std::array<QVector3D, 4>& corners,
                    const QVector3D& normal, const QColor& color) const;
    void drawAxesOverlay(QPainter& painter, const QMatrix4x4& mvp) const;
    [[nodiscard]] bool pickVoxel(const QPoint& widgetPosition, QVector3D* centerNm) const;

    Snapshot m_snapshot;
    QVector<MaterialDefinition> m_materials;
    QVector<MeasurementRuler> m_measurementRulers;
    QVector<MeasurementResult> m_measurementResults;
    QOpenGLShaderProgram m_program;
    QOpenGLBuffer m_vertexBuffer{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject m_vertexArray;
    int m_vertexCount = 0;
    int m_meshVertexCount = 0;
    int m_rulerVertexCount = 0;
    bool m_glReady = false;
    QPoint m_lastMousePosition;
    float m_yaw = -38.0f;
    float m_pitch = -58.0f;
    float m_distance = 4.8f;
    int m_placementRulerIndex = -1;
    QWidget* m_axesOverlay = nullptr;
    QMatrix4x4 m_axesMvp;
    bool m_axesVisible = true;
    QMap<int, double> m_materialOpacity;
    RegionFilter m_regionFilter;
};
