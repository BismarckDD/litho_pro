#include "processview3d.h"

#include <QMouseEvent>
#include <QKeyEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>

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
uniform bool unlit;
out vec4 fragmentColor;

void main()
{
    if (unlit) {
        fragmentColor = color;
        return;
    }
    vec3 lightDirection = normalize(vec3(-0.45, -0.65, 1.0));
    float diffuse = max(dot(normalize(normal), lightDirection), 0.0);
    float illumination = 0.48 + 0.52 * diffuse;
    vec3 shaded = color.rgb * illumination;
    fragmentColor = vec4(shaded, color.a);
}
)";

class AxesOverlay final : public QWidget {
public:
    explicit AxesOverlay(QWidget* parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setAutoFillBackground(false);
    }
    std::function<void(QPainter&)> draw;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (draw) draw(painter);
    }
};
}

ProcessView3D::ProcessView3D(QWidget* parent)
    : QOpenGLWidget(parent)
{
    setMinimumSize(560, 420);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::OpenHandCursor);
    auto* overlay = new AxesOverlay(this);
    overlay->setGeometry(rect());
    overlay->draw = [this](QPainter& painter) { drawAxesOverlay(painter, m_axesMvp); };
    overlay->setVisible(m_axesVisible);
    overlay->raise();
    m_axesOverlay = overlay;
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
    m_measurementResults.clear();
    for (const MeasurementRuler& ruler : m_measurementRulers)
        m_measurementResults.push_back(measureMaterialSpan(m_snapshot, ruler));
    if (m_glReady) rebuildMesh();
    update();
}

void ProcessView3D::setMeasurementRulers(const QVector<MeasurementRuler>& rulers)
{
    m_measurementRulers = rulers;
    m_measurementResults.clear();
    for (const MeasurementRuler& ruler : m_measurementRulers)
        m_measurementResults.push_back(measureMaterialSpan(m_snapshot, ruler));
    if (m_glReady) rebuildMesh();
    update();
}

void ProcessView3D::setAxesVisible(bool visible)
{
    m_axesVisible = visible;
    if (m_axesOverlay) m_axesOverlay->setVisible(visible);
    update();
}

void ProcessView3D::setMaterialRendering(const QMap<int, double>& opacity)
{
    m_materialOpacity = opacity;
    if (m_glReady) rebuildMesh();
    update();
}

void ProcessView3D::setRegionFilter(const RegionFilter& region)
{
    m_regionFilter = region;
    if (m_glReady) rebuildMesh();
    update();
}

void ProcessView3D::beginRulerPlacement(int rulerIndex)
{
    if (rulerIndex < 0 || rulerIndex >= m_measurementRulers.size()) return;
    m_placementRulerIndex = rulerIndex;
    setCursor(Qt::CrossCursor);
    setFocus(Qt::OtherFocusReason);
}

void ProcessView3D::cancelRulerPlacement()
{
    const bool wasPlacing = m_placementRulerIndex >= 0;
    m_placementRulerIndex = -1;
    setCursor(Qt::OpenHandCursor);
    if (wasPlacing && rulerPlacementEnded) rulerPlacementEnded();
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
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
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
    if (m_axesOverlay) m_axesOverlay->setGeometry(rect());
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
    const QMatrix4x4 mvp = projection * view * model;
    m_axesMvp = mvp;
    m_program.setUniformValue("mvp", mvp);
    m_program.setUniformValue("normalMatrix", model.normalMatrix());
    m_program.setUniformValue("unlit", false);
    m_vertexArray.bind();
    glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
    if (m_rulerVertexCount > 0) {
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        m_program.setUniformValue("unlit", true);
        glDrawArrays(GL_TRIANGLES, m_meshVertexCount, m_rulerVertexCount);
        m_program.setUniformValue("unlit", false);
        glEnable(GL_CULL_FACE);
        glEnable(GL_DEPTH_TEST);
    }
    m_vertexArray.release();
    m_program.release();
    if (m_axesOverlay) {
        m_axesOverlay->raise();
        if (m_axesVisible) m_axesOverlay->update();
    }
}

void ProcessView3D::drawAxesOverlay(QPainter& painter, const QMatrix4x4& mvp) const
{
    const VoxelGrid& grid = m_snapshot.grid;
    if (grid.width() <= 0 || width() <= 0 || height() <= 0) return;
    painter.setRenderHint(QPainter::Antialiasing);
    const float scale = 2.85f / static_cast<float>(std::max(grid.width(), grid.depth()));
    const float xOffset = -0.5f * grid.width() * scale;
    const float yOffset = -0.5f * grid.depth() * scale;
    const float zOffset = -0.72f;
    const auto localPoint = [=](float x, float y, float z) {
        return QVector3D(xOffset + x * scale, yOffset + y * scale, zOffset + z * scale);
    };
    const auto project = [&](const QVector3D& point, QPointF* screen) {
        const QVector4D clip = mvp * QVector4D(point, 1.0f);
        if (clip.w() <= 1.0e-5f) return false;
        const QVector3D ndc = clip.toVector3DAffine();
        *screen = QPointF((ndc.x() * 0.5f + 0.5f) * width(),
                          (0.5f - ndc.y() * 0.5f) * height());
        return true;
    };

    struct Axis {
        QString name;
        QColor color;
        int extent;
        QVector3D endVoxel;
    };
    const std::array<Axis, 3> axes{{
        {QStringLiteral("X"), QColor(QStringLiteral("#FF6372")), grid.width(),
         QVector3D(grid.width(), 0, 0)},
        {QStringLiteral("Y"), QColor(QStringLiteral("#50E3C2")), grid.depth(),
         QVector3D(0, grid.depth(), 0)},
        {QStringLiteral("Z"), QColor(QStringLiteral("#56A8FF")), grid.height(),
         QVector3D(0, 0, grid.height())}
    }};
    QPointF origin;
    if (!project(localPoint(0, 0, 0), &origin)) return;
    QFont tickFont = painter.font();
    tickFont.setPointSize(8);
    painter.setFont(tickFont);

    constexpr int tickStepVoxels = 4; // 200 nm at the current 50 nm/voxel resolution.
    for (int axisIndex = 0; axisIndex < static_cast<int>(axes.size()); ++axisIndex) {
        const Axis& axis = axes[axisIndex];
        QPointF end;
        if (!project(localPoint(axis.endVoxel.x(), axis.endVoxel.y(), axis.endVoxel.z()), &end))
            continue;
        painter.setPen(QPen(QColor(4, 8, 13, 210), 5.5, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(origin, end);
        painter.setPen(QPen(axis.color, 2.6, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(origin, end);

        QPointF direction = end - origin;
        const qreal directionLength = std::hypot(direction.x(), direction.y());
        if (directionLength < 1.0) continue;
        const QPointF axisDirection(direction.x() / directionLength,
                                    direction.y() / directionLength);
        QPointF normal(-axisDirection.y(), axisDirection.x());
        const QPointF viewCenter(width() * 0.5, height() * 0.5);
        const QPointF axisMiddle = 0.5 * (origin + end);
        if (QPointF::dotProduct(normal, viewCenter - axisMiddle) < 0.0) normal = -normal;
        for (int voxel = 0; voxel <= axis.extent; voxel += tickStepVoxels) {
            QVector3D tickVoxel;
            if (axisIndex == 0) tickVoxel.setX(voxel);
            else if (axisIndex == 1) tickVoxel.setY(voxel);
            else tickVoxel.setZ(voxel);
            QPointF tick;
            if (!project(localPoint(tickVoxel.x(), tickVoxel.y(), tickVoxel.z()), &tick)) continue;
            painter.setPen(QPen(QColor(4, 8, 13, 230), 4.5));
            painter.drawLine(tick - normal * 5.0, tick + normal * 5.0);
            painter.setPen(QPen(axis.color, 2.0));
            painter.drawLine(tick - normal * 4.0, tick + normal * 4.0);
            if (voxel == 0 && axisIndex > 0) continue;
            const QString label = QString::number(qRound(voxel * ProcessSimulator::VoxelSizeNm));
            const QPointF labelPosition = tick + normal * 10.0 + QPointF(-9.0, 3.0);
            painter.setPen(QColor(4, 8, 13));
            painter.drawText(labelPosition + QPointF(1, 1), label);
            painter.setPen(axis.color.lighter(120));
            painter.drawText(labelPosition, label);
        }
        QFont axisFont = tickFont;
        axisFont.setBold(true);
        axisFont.setPointSize(10);
        painter.setFont(axisFont);
        painter.setPen(QColor(4, 8, 13));
        const QPointF axisLabelPosition = end + normal * 24.0 - axisDirection * 18.0;
        painter.drawText(axisLabelPosition + QPointF(1, 1), axis.name + QStringLiteral(" / nm"));
        painter.setPen(axis.color);
        painter.drawText(axisLabelPosition, axis.name + QStringLiteral(" / nm"));
        painter.setFont(tickFont);
    }
}

void ProcessView3D::mousePressEvent(QMouseEvent* event)
{
    if (m_placementRulerIndex >= 0) {
        if (event->button() == Qt::RightButton) {
            cancelRulerPlacement();
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton) {
            QVector3D centerNm;
            if (pickVoxel(event->position().toPoint(), &centerNm)) {
                const int rulerIndex = m_placementRulerIndex;
                cancelRulerPlacement();
                if (rulerCenterPicked) rulerCenterPicked(rulerIndex, centerNm);
            } else {
                QToolTip::showText(event->globalPosition().toPoint(),
                    QStringLiteral("这里没有可测量的材料，请点击晶圆结构表面。"), this);
            }
            event->accept();
            return;
        }
    }
    m_lastMousePosition = event->position().toPoint();
    setCursor(Qt::ClosedHandCursor);
}

void ProcessView3D::mouseMoveEvent(QMouseEvent* event)
{
    if (m_placementRulerIndex >= 0) return;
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

void ProcessView3D::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && m_placementRulerIndex >= 0) {
        cancelRulerPlacement();
        event->accept();
        return;
    }
    QOpenGLWidget::keyPressEvent(event);
}

bool ProcessView3D::pickVoxel(const QPoint& widgetPosition, QVector3D* centerNm) const
{
    if (!centerNm || width() <= 0 || height() <= 0 || m_snapshot.grid.width() <= 0)
        return false;

    QMatrix4x4 projection;
    const float aspect = static_cast<float>(width()) / static_cast<float>(height());
    projection.perspective(36.0f, aspect, 0.05f, 50.0f);
    QMatrix4x4 view;
    view.translate(0.0f, 0.0f, -m_distance);
    QMatrix4x4 model;
    model.rotate(m_pitch, 1.0f, 0.0f, 0.0f);
    model.rotate(m_yaw, 0.0f, 0.0f, 1.0f);
    bool invertible = false;
    const QMatrix4x4 inverse = (projection * view * model).inverted(&invertible);
    if (!invertible) return false;

    const float ndcX = 2.0f * widgetPosition.x() / static_cast<float>(width()) - 1.0f;
    const float ndcY = 1.0f - 2.0f * widgetPosition.y() / static_cast<float>(height());
    QVector4D nearPoint = inverse * QVector4D(ndcX, ndcY, -1.0f, 1.0f);
    QVector4D farPoint = inverse * QVector4D(ndcX, ndcY, 1.0f, 1.0f);
    if (qFuzzyIsNull(nearPoint.w()) || qFuzzyIsNull(farPoint.w())) return false;
    nearPoint /= nearPoint.w();
    farPoint /= farPoint.w();

    const VoxelGrid& grid = m_snapshot.grid;
    const float scale = 2.85f / static_cast<float>(std::max(grid.width(), grid.depth()));
    const float xOffset = -0.5f * grid.width() * scale;
    const float yOffset = -0.5f * grid.depth() * scale;
    const float zOffset = -0.72f;
    const auto toVoxel = [=](const QVector4D& point) {
        return QVector3D((point.x() - xOffset) / scale,
                         (point.y() - yOffset) / scale,
                         (point.z() - zOffset) / scale);
    };
    const QVector3D rayStart = toVoxel(nearPoint);
    const QVector3D rayEnd = toVoxel(farPoint);
    QVector3D direction = rayEnd - rayStart;
    const float rayLength = direction.length();
    if (rayLength < 1.0e-6f) return false;
    direction /= rayLength;

    constexpr float step = 0.025f;
    for (float distance = 0.0f; distance <= rayLength; distance += step) {
        const QVector3D point = rayStart + direction * distance;
        const int x = static_cast<int>(std::floor(point.x()));
        const int y = static_cast<int>(std::floor(point.y()));
        const int z = static_cast<int>(std::floor(point.z()));
        if (!grid.isInside(x, y, z)) continue;
        if (grid.materialAt(x, y, z) == ProcessSimulator::EmptyMaterial) continue;
        *centerNm = QVector3D((x + 0.5f) * ProcessSimulator::VoxelSizeNm,
                             (y + 0.5f) * ProcessSimulator::VoxelSizeNm,
                             (z + 0.5f) * ProcessSimulator::VoxelSizeNm);
        return true;
    }
    return false;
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
    const QVector4D rgba(color.redF(), color.greenF(), color.blueF(), color.alphaF());
    static constexpr std::array<int, 6> indices{{0, 1, 2, 0, 2, 3}};
    for (const int index : indices) {
        vertices.push_back({corners[index], normal, rgba});
    }
}

void ProcessView3D::rebuildMesh()
{
    if (!m_glReady || m_snapshot.grid.width() <= 0) {
        m_vertexCount = 0;
        m_meshVertexCount = 0;
        m_rulerVertexCount = 0;
        return;
    }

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

    const auto voxelVisible = [this, &grid](int x, int y, int z) {
        if (!grid.isInside(x, y, z)) return false;
        if (m_regionFilter.enabled && (x < m_regionFilter.minX || x > m_regionFilter.maxX
            || y < m_regionFilter.minY || y > m_regionFilter.maxY
            || z < m_regionFilter.minZ || z > m_regionFilter.maxZ)) return false;
        const int material = grid.materialAt(x, y, z);
        return material != ProcessSimulator::EmptyMaterial
            && m_materialOpacity.value(material, 1.0) > 0.001;
    };

    for (int z = 0; z < grid.height(); ++z) {
        for (int y = 0; y < grid.depth(); ++y) {
            for (int x = 0; x < grid.width(); ++x) {
                const int materialId = grid.materialAt(x, y, z);
                if (!voxelVisible(x, y, z)) continue;
                QColor color = materialColor(materialId);
                color.setAlphaF(std::clamp(m_materialOpacity.value(materialId, 1.0), 0.0, 1.0));
                for (const FaceDefinition& face : faces) {
                    if (voxelVisible(x + face.dx, y + face.dy, z + face.dz)) {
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

    m_meshVertexCount = vertices.size();
    m_measurementResults.clear();
    for (const MeasurementRuler& ruler : m_measurementRulers)
        m_measurementResults.push_back(measureMaterialSpan(m_snapshot, ruler));
    const auto appendRulerSegment = [&vertices](const QVector3D& from, const QVector3D& to,
                                                float radius, const QVector4D& color) {
        QVector3D axis = to - from;
        if (axis.lengthSquared() < 1.0e-10f) return;
        axis.normalize();
        const QVector3D reference = std::abs(QVector3D::dotProduct(axis, QVector3D(0, 0, 1))) < 0.86f
            ? QVector3D(0, 0, 1) : QVector3D(0, 1, 0);
        QVector3D u = QVector3D::crossProduct(axis, reference).normalized() * radius;
        QVector3D v = QVector3D::crossProduct(axis, u.normalized()).normalized() * radius;
        const std::array<QVector3D, 8> corners{{
            from + u + v, from - u + v, from - u - v, from + u - v,
            to + u + v, to - u + v, to - u - v, to + u - v
        }};
        const auto quad = [&vertices, &corners, &color](int a, int b, int c, int d) {
            const QVector3D normal = QVector3D::normal(corners[a], corners[b], corners[c]);
            const std::array<int, 6> indices{{a, b, c, a, c, d}};
            for (const int index : indices) vertices.push_back({corners[index], normal, color});
        };
        quad(0, 1, 2, 3);
        quad(7, 6, 5, 4);
        quad(0, 4, 5, 1);
        quad(1, 5, 6, 2);
        quad(2, 6, 7, 3);
        quad(3, 7, 4, 0);
    };

    for (int rulerIndex = 0; rulerIndex < m_measurementRulers.size(); ++rulerIndex) {
        const MeasurementResult& result = m_measurementResults[rulerIndex];
        if (!result.valid) continue;
        const QColor color = m_measurementRulers[rulerIndex].color;
        const QVector4D rulerColor(color.redF(), color.greenF(), color.blueF(), 1.0f);
        const QVector4D outlineColor(0.015f, 0.025f, 0.04f, 1.0f);
        const QVector3D start = point(result.startVoxel.x(), result.startVoxel.y(),
                                     result.startVoxel.z());
        const QVector3D end = point(result.endVoxel.x(), result.endVoxel.y(),
                                   result.endVoxel.z());
        QVector3D axis = (end - start).normalized();
        const QVector3D reference = std::abs(QVector3D::dotProduct(axis, QVector3D(0, 0, 1))) < 0.86f
            ? QVector3D(0, 0, 1) : QVector3D(0, 1, 0);
        const QVector3D tickDirection = QVector3D::crossProduct(axis, reference).normalized();
        const QVector3D secondTickDirection = QVector3D::crossProduct(axis, tickDirection).normalized();
        const QVector3D center = 0.5f * (start + end);
        const float tickHalfLength = scale * 0.38f;
        const float outlineRadius = scale * 0.130f;
        const float coreRadius = scale * 0.075f;

        const auto appendCompleteRuler = [&](float radius, const QVector4D& segmentColor) {
            appendRulerSegment(start, end, radius, segmentColor);
            appendRulerSegment(start - tickDirection * tickHalfLength,
                               start + tickDirection * tickHalfLength, radius, segmentColor);
            appendRulerSegment(end - tickDirection * tickHalfLength,
                               end + tickDirection * tickHalfLength, radius, segmentColor);
            appendRulerSegment(center - tickDirection * tickHalfLength * 0.72f,
                               center + tickDirection * tickHalfLength * 0.72f,
                               radius, segmentColor);
            appendRulerSegment(center - secondTickDirection * tickHalfLength * 0.72f,
                               center + secondTickDirection * tickHalfLength * 0.72f,
                               radius, segmentColor);
        };
        appendCompleteRuler(outlineRadius, outlineColor);
        appendCompleteRuler(coreRadius, rulerColor);
    }
    m_rulerVertexCount = vertices.size() - m_meshVertexCount;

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
