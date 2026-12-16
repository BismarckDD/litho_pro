#pragma once

#include <QGraphicsRectItem>
#include <QGraphicsView>
#include <QListWidget>
#include <QVariantMap>
#include <QVector>

#include <functional>

enum class WorkflowStepType { Substrate, Deposition, Coat, Exposure, Etch, Planarization, Doping };
enum class CanvasInteractionMode { Pan, Select };

class WorkflowNodeItem final : public QGraphicsRectItem {
public:
    WorkflowNodeItem(WorkflowStepType type, QString title, QVariantMap parameters,
                     QGraphicsItem* parent = nullptr);

    WorkflowStepType stepType() const { return m_type; }
    QVariantMap parameters() const { return m_parameters; }
    void setParameters(const QVariantMap& parameters) { m_parameters = parameters; update(); }
    QString title() const { return m_title; }
    QString basicProperties() const;
    QString typeId() const { return m_typeId; }
    QString entryId() const { return m_entryId; }
    void setLibraryIds(QString typeId, QString entryId)
    {
        m_typeId = std::move(typeId);
        m_entryId = std::move(entryId);
    }
    QPointF inputPort() const { return mapToScene(rect().left(), rect().center().y()); }
    QPointF outputPort() const { return mapToScene(rect().right(), rect().center().y()); }

protected:
    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option,
               QWidget* widget = nullptr) override;

private:
    WorkflowStepType m_type;
    QString m_title;
    QVariantMap m_parameters;
    QString m_typeId;
    QString m_entryId;
};

class ProcessPaletteList final : public QListWidget {
public:
    explicit ProcessPaletteList(QWidget* parent = nullptr);
    void addProcess(const QString& entryId, WorkflowStepType type, const QString& title);
    void addFamilyHeader(const QString& family);
    std::function<void(const QString&, const QPoint&)> processReleased;
    std::function<QString(const QString&)> processTitle;

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void beginProcessDrag(const QString& entryId, WorkflowStepType type,
                          const QPoint& globalPosition);
    void moveProcessPreview(const QPoint& globalPosition);
    void finishProcessDrag(const QPoint& globalPosition);

    QWidget* m_dragPreview = nullptr;
    QString m_dragEntryId;
    WorkflowStepType m_dragType = WorkflowStepType::Deposition;
    bool m_draggingProcess = false;
    bool m_cursorOverridden = false;
};

class WorkflowCanvas final : public QGraphicsView {
public:
    struct Connection {
        WorkflowNodeItem* source = nullptr;
        WorkflowNodeItem* target = nullptr;
        QString name;
        bool enabled = true;
        QVector<QPointF> manualPoints;
    };

    explicit WorkflowCanvas(QWidget* parent = nullptr);

    WorkflowNodeItem* addNode(WorkflowStepType type, const QString& title,
                              const QVariantMap& parameters, QPointF position = {},
                              const QString& typeId = {}, const QString& entryId = {});
    QList<WorkflowNodeItem*> nodesInOrder() const;
    WorkflowNodeItem* selectedNode() const;
    const QList<Connection>& connections() const { return m_connections; }
    void clearWorkflow();
    void selectAllNodes();
    void deleteSelectedNode();
    void deleteSelectedConnection();
    void autoLayout();
    void zoomIn();
    void zoomOut();
    void resetZoom();
    int zoomPercent() const { return qRound(m_zoomFactor * 100.0); }
    void setInteractionMode(CanvasInteractionMode mode);
    CanvasInteractionMode interactionMode() const { return m_interactionMode; }
    bool connectNodes(WorkflowNodeItem* source, WorkflowNodeItem* target,
                      QString* error = nullptr, const QString& name = {},
                      const QVector<QPointF>& manualPoints = {});
    void disconnectIncoming(WorkflowNodeItem* target);
    WorkflowNodeItem* parentOf(WorkflowNodeItem* node) const;
    QList<WorkflowNodeItem*> topologicalOrder(QString* error = nullptr) const;

    std::function<QVariantMap(WorkflowStepType)> defaultParameters;
    std::function<QString(WorkflowStepType)> nodeTitle;
    std::function<void(WorkflowNodeItem*)> nodePropertiesRequested;
    std::function<void()> workflowChanged;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void drawBackground(QPainter* painter, const QRectF& rect) override;
    void drawForeground(QPainter* painter, const QRectF& rect) override;

private:
    WorkflowNodeItem* nodeAt(const QPoint& viewportPosition) const;
    WorkflowNodeItem* nodeAtPort(const QPointF& scenePoint, bool inputPort) const;
    void drawConnection(QPainter* painter, const QPointF& from, const QPointF& to,
                        bool preview = false, bool selected = false,
                        bool targetIsInputPort = true,
                        const QVector<QPointF>* routeOverride = nullptr) const;
    QVector<QPointF> connectionRoute(const QPointF& from, const QPointF& to,
                                     bool targetIsInputPort) const;
    QVector<QPointF> routeForConnection(const Connection& connection) const;
    bool connectionHandleAt(const QPointF& scenePoint, int* segmentIndex) const;
    void updatePortHover(const QPointF& scenePoint);
    bool wouldCreateCycle(WorkflowNodeItem* source, WorkflowNodeItem* target) const;
    int connectionAt(const QPointF& scenePoint) const;
    void applyZoom(double factor);
    void showNodeContextMenu(WorkflowNodeItem* node, const QPoint& globalPosition);
    void showConnectionContextMenu(int index, const QPoint& globalPosition);
    void editConnection(int index);

    QGraphicsScene* m_scene = nullptr;
    QList<Connection> m_connections;
    WorkflowNodeItem* m_connectionSource = nullptr;
    WorkflowNodeItem* m_hoverTarget = nullptr;
    WorkflowNodeItem* m_hoverOutputPort = nullptr;
    WorkflowNodeItem* m_hoverInputPort = nullptr;
    QPointF m_connectionCursor;
    int m_selectedConnection = -1;
    int m_hoverConnectionSegment = -1;
    int m_draggedConnection = -1;
    int m_draggedSegment = -1;
    QVector<QPointF> m_dragRoute;
    double m_zoomFactor = 1.0;
    CanvasInteractionMode m_interactionMode = CanvasInteractionMode::Select;
};
