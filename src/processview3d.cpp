#include "processview3d.h"

#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cstddef>

namespace {
constexpr char VertexShader[] = R"(
#version 330 core
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec3 vertexNormal;
layout(location = 2) in vec4 vertexColor;

uniform mat4 mvp;
uniform mat3 normalMatrix;

out vec3 normal;
out vec4 color;

void main()
{
    gl_Position = mvp * vec4(vertexPosition, 1.0);
    normal = normalize(normalMatrix * vertexNormal);
    color = vertexColor;
}
)";

constexpr char FragmentShader[] = R"(
#version 330 core
in vec3 normal;
in vec4 color;
out vec4 fragmentColor;

void main()
{
    vec3 lightDirection = normalize(vec3(-0.45, -0.65, 1.0));
    float diffuse = max(dot(normalize(normal), lightDirection), 0.0);
    float illumination = 0.48 + 0.52 * diffuse;
    vec3 shaded = color.rgb * illumination;
    fragmentColor = vec4(shaded, color.a);
}
)";
}

ProcessView3D::ProcessView3D(QWidget* parent)
    : QOpenGLWidget(parent)
{
    setMinimumSize(560, 420);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::OpenHandCursor);
}

ProcessView3D::~ProcessView3D()
{
    if (!m_glReady) return;
    makeCurrent();
    m_vertexArray.destroy();
    m_vertexBuffer.destroy();
    doneCurrent();
}

void ProcessView3D::setScene(const Snapshot& snapshot,
                             const QVector<MaterialDefinition>& materials)
{
    m_snapshot = snapshot;
    m_materials = materials;
    if (m_glReady) rebuildMesh();
    update();
}

void ProcessView3D::resetCamera()
{
    m_yaw = -38.0f;
    m_pitch = -58.0f;
    m_distance = 4.8f;
    update();
}

void ProcessView3D::initializeGL()
{
    initializeOpenGLFunctions();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glClearColor(0.045f, 0.061f, 0.083f, 1.0f);

    if (!m_program.addShaderFromSourceCode(QOpenGLShader::Vertex, VertexShader)
        || !m_program.addShaderFromSourceCode(QOpenGLShader::Fragment, FragmentShader)
        || !m_program.link()) {
        qFatal("Unable to compile the OpenGL shader program: %s",
               qPrintable(m_program.log()));
    }

    m_vertexArray.create();
    m_vertexArray.bind();
    m_vertexBuffer.create();
    m_vertexBuffer.bind();
    m_vertexBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);

    m_program.bind();
    m_program.enableAttributeArray(0);
    m_program.setAttributeBuffer(0, GL_FLOAT, offsetof(Vertex, position), 3, sizeof(Vertex));
    m_program.enableAttributeArray(1);
    m_program.setAttributeBuffer(1, GL_FLOAT, offsetof(Vertex, normal), 3, sizeof(Vertex));
    m_program.enableAttributeArray(2);
    m_program.setAttributeBuffer(2, GL_FLOAT, offsetof(Vertex, color), 4, sizeof(Vertex));
    m_program.release();
    m_vertexBuffer.release();
    m_vertexArray.release();

    m_glReady = true;
    rebuildMesh();
}

void ProcessView3D::resizeGL(int width, int height)
{
    glViewport(0, 0, width, height);
}

void ProcessView3D::paintGL()
{
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!m_glReady || m_vertexCount == 0) return;

    QMatrix4x4 projection;
    const float aspect = height() > 0 ? static_cast<float>(width()) / height() : 1.0f;
    projection.perspective(36.0f, aspect, 0.05f, 50.0f);

    QMatrix4x4 view;
    view.translate(0.0f, 0.0f, -m_distance);

    QMatrix4x4 model;
    model.rotate(m_pitch, 1.0f, 0.0f, 0.0f);
    model.rotate(m_yaw, 0.0f, 0.0f, 1.0f);

    m_program.bind();
    m_program.setUniformValue("mvp", projection * view * model);
    m_program.setUniformValue("normalMatrix", model.normalMatrix());
    m_vertexArray.bind();
    glDrawArrays(GL_TRIANGLES, 0, m_vertexCount);
    m_vertexArray.release();
    m_program.release();
}

void ProcessView3D::mousePressEvent(QMouseEvent* event)
{
    m_lastMousePosition = event->position().toPoint();
    setCursor(Qt::ClosedHandCursor);
}

void ProcessView3D::mouseMoveEvent(QMouseEvent* event)
{
    if (!(event->buttons() & Qt::LeftButton)) return;
    const QPoint current = event->position().toPoint();
    const QPoint delta = current - m_lastMousePosition;
    m_lastMousePosition = current;
    m_yaw += delta.x() * 0.55f;
    m_pitch = std::clamp(m_pitch + delta.y() * 0.45f, -85.0f, -8.0f);
    update();
}

void ProcessView3D::wheelEvent(QWheelEvent* event)
{
    m_distance = std::clamp(m_distance - event->angleDelta().y() / 600.0f, 2.7f, 9.0f);
    update();
    event->accept();
}

void ProcessView3D::mouseDoubleClickEvent(QMouseEvent* event)
{
    Q_UNUSED(event)
    resetCamera();
}

QColor ProcessView3D::materialColor(int materialId) const
{
    const auto found = std::find_if(m_materials.cbegin(), m_materials.cend(),
        [materialId](const MaterialDefinition& material) { return material.id == materialId; });
    return found == m_materials.cend() ? QColor(QStringLiteral("#FF4D8D")) : found->color;
}

void ProcessView3D::appendFace(QVector<Vertex>& vertices,
                               const std::array<QVector3D, 4>& corners,
                               const QVector3D& normal, const QColor& color) const
{
    const QVector4D rgba(color.redF(), color.greenF(), color.blueF(), 1.0f);
    static constexpr std::array<int, 6> indices{{0, 1, 2, 0, 2, 3}};
    for (const int index : indices) {
        vertices.push_back({corners[index], normal, rgba});
    }
}

void ProcessView3D::rebuildMesh()
{
    if (!m_glReady || m_snapshot.grid.width() <= 0) return;

    const VoxelGrid& grid = m_snapshot.grid;
    QVector<Vertex> vertices;
    vertices.reserve(grid.occupiedCount() * 18);

    const float scale = 2.85f / static_cast<float>(std::max(grid.width(), grid.depth()));
    const float xOffset = -0.5f * grid.width() * scale;
    const float yOffset = -0.5f * grid.depth() * scale;
    const float zOffset = -0.72f;

    auto point = [=](float x, float y, float z) {
        return QVector3D(xOffset + x * scale, yOffset + y * scale, zOffset + z * scale);
    };

    struct FaceDefinition {
        int dx;
        int dy;
        int dz;
        QVector3D normal;
        std::array<QVector3D, 4> unitCorners;
    };

    const std::array<FaceDefinition, 6> faces{{
        { 1, 0, 0, { 1, 0, 0}, {{{1,0,0},{1,1,0},{1,1,1},{1,0,1}}}},
        {-1, 0, 0, {-1, 0, 0}, {{{0,1,0},{0,0,0},{0,0,1},{0,1,1}}}},
        { 0, 1, 0, { 0, 1, 0}, {{{1,1,0},{0,1,0},{0,1,1},{1,1,1}}}},
        { 0,-1, 0, { 0,-1, 0}, {{{0,0,0},{1,0,0},{1,0,1},{0,0,1}}}},
        { 0, 0, 1, { 0, 0, 1}, {{{0,0,1},{1,0,1},{1,1,1},{0,1,1}}}},
        { 0, 0,-1, { 0, 0,-1}, {{{0,1,0},{1,1,0},{1,0,0},{0,0,0}}}}
    }};

    for (int z = 0; z < grid.height(); ++z) {
        for (int y = 0; y < grid.depth(); ++y) {
            for (int x = 0; x < grid.width(); ++x) {
                const int materialId = grid.materialAt(x, y, z);
                if (materialId == ProcessSimulator::EmptyMaterial) continue;
                const QColor color = materialColor(materialId);
                for (const FaceDefinition& face : faces) {
                    const int neighbor = grid.materialAt(x + face.dx, y + face.dy, z + face.dz);
                    if (grid.isInside(x + face.dx, y + face.dy, z + face.dz)
                        && neighbor != ProcessSimulator::EmptyMaterial) {
                        continue;
                    }
                    std::array<QVector3D, 4> corners;
                    for (int i = 0; i < 4; ++i) {
                        const QVector3D& corner = face.unitCorners[i];
                        corners[i] = point(x + corner.x(), y + corner.y(), z + corner.z());
                    }
                    appendFace(vertices, corners, face.normal, color);
                }
            }
        }
    }

    makeCurrent();
    m_vertexArray.bind();
    m_vertexBuffer.bind();
    m_vertexBuffer.allocate(vertices.constData(), static_cast<int>(vertices.size() * sizeof(Vertex)));
    m_vertexBuffer.release();
    m_vertexArray.release();
    doneCurrent();
    m_vertexCount = vertices.size();
    update();
}

