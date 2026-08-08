#pragma once

#include "processmodel.h"

#include <QOpenGLBuffer>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPoint>
#include <QVector>

#include <array>

class ProcessView3D final : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
public:
    explicit ProcessView3D(QWidget* parent = nullptr);
    ~ProcessView3D() override;

    void setScene(const Snapshot& snapshot, const QVector<MaterialDefinition>& materials);
    void resetCamera();

protected:
    void initializeGL() override;
    void resizeGL(int width, int height) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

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

    Snapshot m_snapshot;
    QVector<MaterialDefinition> m_materials;
    QOpenGLShaderProgram m_program;
    QOpenGLBuffer m_vertexBuffer{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject m_vertexArray;
    int m_vertexCount = 0;
    bool m_glReady = false;
    QPoint m_lastMousePosition;
    float m_yaw = -38.0f;
    float m_pitch = -58.0f;
    float m_distance = 4.8f;
};
