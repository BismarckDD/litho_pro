#include "workflowcanvas.h"

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFormLayout>
#include <QGraphicsScene>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QQueue>
#include <QSet>
#include <QStyleOptionGraphicsItem>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>

namespace {
constexpr char MimeType[] = "application/x-lithopro-process-node";

QColor nodeColor(WorkflowStepType type)
{
    switch (type) {
    case WorkflowStepType::Substrate: return QColor("#4F6F91");
    case WorkflowStepType::Deposition: return QColor("#2A9D8F");
    case WorkflowStepType::Coat: return QColor("#D4932D");
    case WorkflowStepType::Exposure: return QColor("#8B7CF6");
    case WorkflowStepType::Etch: return QColor("#D05D67");
    }
    return QColor("#607D8B");
}

QString paletteNodeTitle(WorkflowStepType type)
{
    switch (type) {
    case WorkflowStepType::Substrate: return QStringLiteral("设置基底材料");
    case WorkflowStepType::Deposition: return QStringLiteral("材料沉积");
    case WorkflowStepType::Coat: return QStringLiteral("涂光刻胶");
    case WorkflowStepType::Exposure: return QStringLiteral("曝光（光源与掩膜）");
    case WorkflowStepType::Etch: return QStringLiteral("刻蚀");
    }
    return QStringLiteral("工艺节点");
}

QPixmap processDragPreview(WorkflowStepType type)
{
    QPixmap preview(196, 112);
    preview.fill(Qt::transparent);
    QPainter painter(&preview);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor accent = nodeColor(type);
    const QRectF card(6, 6, 184, 100);
    painter.setPen(QPen(accent.lighter(135), 2.0));
    painter.setBrush(QColor("#142235"));
    painter.drawRoundedRect(card, 9, 9);
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent);
    painter.drawRoundedRect(QRectF(6, 6, 10, 100), 5, 5);
    painter.setPen(QColor("#F0F5FA"));
    QFont titleFont = painter.font();
    titleFont.setBold(true);
    titleFont.setPointSize(10);
    painter.setFont(titleFont);
    painter.drawText(QRectF(28, 21, 151, 45),
                     Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap,
                     paletteNodeTitle(type));
    painter.setPen(QColor("#8EA4BB"));
    QFont hintFont = painter.font();
    hintFont.setBold(false);
    hintFont.setPointSize(8);
    painter.setFont(hintFont);
    painter.drawText(QRectF(28, 70, 151, 22), Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("松开以放置到画布"));
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent.lighter(135));
    painter.drawEllipse(QPointF(card.left(), card.center().y()), 6, 6);
    painter.drawEllipse(QPointF(card.right(), card.center().y()), 6, 6);
    return preview;
}

qreal distanceToSegment(const QPointF& point, const QPointF& a, const QPointF& b)
{
    if (qFuzzyCompare(a.x(), b.x())) {
        const qreal y = std::clamp(point.y(), std::min(a.y(), b.y()), std::max(a.y(), b.y()));
        return QLineF(point, QPointF(a.x(), y)).length();
    }
    const qreal x = std::clamp(point.x(), std::min(a.x(), b.x()), std::max(a.x(), b.x()));
    return QLineF(point, QPointF(x, a.y())).length();
}
}

WorkflowNodeItem::WorkflowNodeItem(WorkflowStepType type, QString title,
                                   QVariantMap parameters, QGraphicsItem* parent)
    : QGraphicsRectItem(QRectF(0, 0, 184, 100), parent), m_type(type),
      m_title(std::move(title)), m_parameters(std::move(parameters))
{
    setFlags(QGraphicsItem::ItemIsSelectable | QGraphicsItem::ItemSendsGeometryChanges);
    setFlag(QGraphicsItem::ItemIsMovable);
    setCursor(Qt::OpenHandCursor);
    setZValue(2.0);
}

QRectF WorkflowNodeItem::boundingRect() const
{
    return rect().adjusted(-10, -10, 10, 10);
}

QString WorkflowNodeItem::basicProperties() const
{
    switch (m_type) {
    case WorkflowStepType::Substrate:
        return QStringLiteral("材料 #%1  ·  %2 nm")
            .arg(m_parameters.value("material").toInt())
            .arg(m_parameters.value("thickness").toInt());
    case WorkflowStepType::Deposition:
        return QStringLiteral("材料 #%1  ·  膜厚 %2 nm%3")
            .arg(m_parameters.value("material").toInt())
            .arg(m_parameters.value("thickness").toInt())
            .arg(m_parameters.value("strip").toBool() ? QStringLiteral("\n沉积前去胶") : QString());
    case WorkflowStepType::Coat:
        return QStringLiteral("光刻胶 #%1\n胶厚 %2 nm")
            .arg(m_parameters.value("material").toInt())
            .arg(m_parameters.value("thickness").toInt());
    case WorkflowStepType::Exposure:
        return QStringLiteral("%1  ·  %2 nm\n掩膜：开口 %3 / 节距 %4 nm")
            .arg(m_parameters.value("source").toString())
            .arg(m_parameters.value("wavelength").toDouble(), 0, 'g', 6)
            .arg(m_parameters.value("opening").toInt())
            .arg(m_parameters.value("pitch").toInt());
    case WorkflowStepType::Etch:
        return QStringLiteral("目标 #%1\n刻蚀深度 %2 nm")
            .arg(m_parameters.value("target").toInt())
            .arg(m_parameters.value("depth").toInt());
    }
    return {};
}

void WorkflowNodeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option,
                             QWidget* widget)
{
    Q_UNUSED(option)
    Q_UNUSED(widget)
    painter->setRenderHint(QPainter::Antialiasing);
    const QColor accent = nodeColor(m_type);
    if (isSelected()) {
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(QColor(80, 227, 194, 70), 9.0));
        painter->drawRoundedRect(rect().adjusted(-3, -3, 3, 3), 12, 12);
        painter->setPen(QPen(QColor("#8FFFF0"), 3.2));
        painter->drawRoundedRect(rect().adjusted(-1.5, -1.5, 1.5, 1.5), 10, 10);
    }
    painter->setPen(QPen(isSelected() ? QColor("#50E3C2") : accent.lighter(125),
                         isSelected() ? 3.0 : 1.2));
    painter->setBrush(QColor("#142235"));
    painter->drawRoundedRect(rect(), 9, 9);
    painter->setPen(Qt::NoPen);
    painter->setBrush(accent);
    painter->drawRoundedRect(QRectF(0, 0, 10, rect().height()), 5, 5);
    painter->setPen(QColor("#F0F5FA"));
    QFont titleFont = painter->font();
    titleFont.setBold(true);
    titleFont.setPointSize(10);
    painter->setFont(titleFont);
    painter->drawText(QRectF(22, 7, 151, 35), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, m_title);
    painter->setPen(QColor("#8196AD"));
    QFont captionFont = painter->font();
    captionFont.setBold(false);
    captionFont.setPointSize(8);
    painter->setFont(captionFont);
    painter->drawText(QRectF(22, 45, 151, 45), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                      basicProperties());
    painter->setBrush(accent.lighter(135));
    painter->drawEllipse(QPointF(rect().right(), rect().center().y()), 5, 5);
    if (m_type != WorkflowStepType::Substrate) {
        painter->drawEllipse(QPointF(rect().left(), rect().center().y()), 5, 5);
    }
}

ProcessPaletteList::ProcessPaletteList(QWidget* parent) : QListWidget(parent)
{
    setDragEnabled(false);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setSpacing(5);
}

void ProcessPaletteList::mousePressEvent(QMouseEvent* event)
{
    QListWidget::mousePressEvent(event);
    if (event->button() != Qt::LeftButton) return;
    QListWidgetItem* item = itemAt(event->position().toPoint());
    if (!item) return;
    const auto type = static_cast<WorkflowStepType>(item->data(Qt::UserRole).toInt());
    beginProcessDrag(type, event->globalPosition().toPoint());
    event->accept();
}

void ProcessPaletteList::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_draggingProcess) {
        QListWidget::mouseMoveEvent(event);
        return;
    }
    moveProcessPreview(event->globalPosition().toPoint());
    event->accept();
}

void ProcessPaletteList::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_draggingProcess || event->button() != Qt::LeftButton) {
        QListWidget::mouseReleaseEvent(event);
        return;
    }
    const QPoint globalPosition = event->globalPosition().toPoint();
    QListWidget::mouseReleaseEvent(event);
    finishProcessDrag(globalPosition);
    event->accept();
}

void ProcessPaletteList::beginProcessDrag(WorkflowStepType type, const QPoint& globalPosition)
{
    if (m_draggingProcess) finishProcessDrag(globalPosition);
    m_dragType = type;
    m_draggingProcess = true;

    const QPixmap preview = processDragPreview(type);
    auto* previewLabel = new QLabel;
    previewLabel->setAttribute(Qt::WA_TranslucentBackground);
    previewLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    previewLabel->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint
                                 | Qt::WindowTransparentForInput
                                 | Qt::WindowDoesNotAcceptFocus
                                 | Qt::NoDropShadowWindowHint);
    previewLabel->setPixmap(preview);
    previewLabel->setFixedSize(preview.size());
    m_dragPreview = previewLabel;
    QApplication::setOverrideCursor(Qt::BlankCursor);
    m_cursorOverridden = true;
    moveProcessPreview(globalPosition);
    previewLabel->show();
    previewLabel->raise();
}

void ProcessPaletteList::moveProcessPreview(const QPoint& globalPosition)
{
    if (!m_dragPreview) return;
    m_dragPreview->move(globalPosition
                        - QPoint(m_dragPreview->width() / 2, m_dragPreview->height() / 2));
}

void ProcessPaletteList::finishProcessDrag(const QPoint& globalPosition)
{
    if (!m_draggingProcess) return;
    const WorkflowStepType type = m_dragType;
    m_draggingProcess = false;
    if (m_dragPreview) {
        m_dragPreview->hide();
        m_dragPreview->deleteLater();
        m_dragPreview = nullptr;
    }
    if (m_cursorOverridden) {
        QApplication::restoreOverrideCursor();
        m_cursorOverridden = false;
    }
    if (processReleased) processReleased(type, globalPosition);
}

WorkflowCanvas::WorkflowCanvas(QWidget* parent) : QGraphicsView(parent)
{
    m_scene = new QGraphicsScene(this);
    m_scene->setSceneRect(0, 0, 2400, 760);
    setScene(m_scene);
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);
    setRenderHint(QPainter::Antialiasing);
    setDragMode(QGraphicsView::RubberBandDrag);
    setRubberBandSelectionMode(Qt::IntersectsItemShape);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setViewportUpdateMode(QGraphicsView::BoundingRectViewportUpdate);
    setMinimumHeight(360);
    setStyleSheet("QGraphicsView{background:#09111B;border:1px solid #293B51;border-radius:8px}"
                  "QRubberBand{border:2px solid #50E3C2;background:rgba(80,227,194,45)}");
    connect(m_scene, &QGraphicsScene::changed, viewport(), qOverload<>(&QWidget::update));
    setInteractionMode(CanvasInteractionMode::Select);
}

WorkflowNodeItem* WorkflowCanvas::addNode(WorkflowStepType type, const QString& title,
                                          const QVariantMap& parameters, QPointF position)
{
    auto* node = new WorkflowNodeItem(type, title, parameters);
    m_scene->addItem(node);
    if (m_interactionMode == CanvasInteractionMode::Pan) {
        node->setFlag(QGraphicsItem::ItemIsSelectable, false);
        node->setFlag(QGraphicsItem::ItemIsMovable, false);
    }
    if (position.isNull()) {
        position = QPointF(15 + (nodesInOrder().size() - 1) * 195, 150);
    }
    node->setPos(position);
    m_scene->clearSelection();
    node->setSelected(true);
    ensureVisible(node, 50, 50);
    viewport()->update();
    return node;
}

QList<WorkflowNodeItem*> WorkflowCanvas::nodesInOrder() const
{
    QList<WorkflowNodeItem*> nodes;
    for (QGraphicsItem* item : m_scene->items()) {
        if (auto* node = dynamic_cast<WorkflowNodeItem*>(item)) nodes.push_back(node);
    }
    std::sort(nodes.begin(), nodes.end(), [](const auto* a, const auto* b) {
        if (a->stepType() == WorkflowStepType::Substrate) return true;
        if (b->stepType() == WorkflowStepType::Substrate) return false;
        if (!qFuzzyCompare(a->scenePos().x(), b->scenePos().x()))
            return a->scenePos().x() < b->scenePos().x();
        return a->scenePos().y() < b->scenePos().y();
    });
    return nodes;
}

WorkflowNodeItem* WorkflowCanvas::selectedNode() const
{
    WorkflowNodeItem* selected = nullptr;
    for (QGraphicsItem* item : m_scene->selectedItems())
        if (auto* node = dynamic_cast<WorkflowNodeItem*>(item)) {
            if (selected) return nullptr;
            selected = node;
        }
    return selected;
}

void WorkflowCanvas::clearWorkflow()
{
    m_connectionSource = nullptr;
    m_selectedConnection = -1;
    m_connections.clear();
    m_scene->clear();
    viewport()->update();
}

void WorkflowCanvas::selectAllNodes()
{
    if (m_interactionMode != CanvasInteractionMode::Select)
        setInteractionMode(CanvasInteractionMode::Select);
    for (WorkflowNodeItem* node : nodesInOrder()) node->setSelected(true);
    m_selectedConnection = -1;
    viewport()->update();
}

void WorkflowCanvas::deleteSelectedNode()
{
    QSet<WorkflowNodeItem*> nodes;
    for (QGraphicsItem* item : m_scene->selectedItems()) {
        if (auto* node = dynamic_cast<WorkflowNodeItem*>(item);
            node && node->stepType() != WorkflowStepType::Substrate) {
            nodes.insert(node);
        }
    }
    if (nodes.isEmpty()) return;
    m_connections.erase(std::remove_if(m_connections.begin(), m_connections.end(),
        [&nodes](const auto& connection) {
            return nodes.contains(connection.source) || nodes.contains(connection.target);
        }), m_connections.end());
    qDeleteAll(nodes);
    m_selectedConnection = -1;
    viewport()->update();
}

void WorkflowCanvas::deleteSelectedConnection()
{
    if (m_selectedConnection < 0 || m_selectedConnection >= m_connections.size()) return;
    m_connections.removeAt(m_selectedConnection);
    m_selectedConnection = -1;
    viewport()->update();
}

void WorkflowCanvas::applyZoom(double factor)
{
    const double target = std::clamp(m_zoomFactor * factor, 0.40, 2.50);
    const double ratio = target / m_zoomFactor;
    scale(ratio, ratio);
    m_zoomFactor = target;
    viewport()->update();
}

void WorkflowCanvas::zoomIn() { applyZoom(1.18); }
void WorkflowCanvas::zoomOut() { applyZoom(1.0 / 1.18); }
void WorkflowCanvas::resetZoom()
{
    resetTransform();
    m_zoomFactor = 1.0;
    viewport()->update();
}

void WorkflowCanvas::setInteractionMode(CanvasInteractionMode mode)
{
    m_interactionMode = mode;
    m_connectionSource = nullptr;
    m_selectedConnection = -1;
    m_scene->clearSelection();
    if (mode == CanvasInteractionMode::Pan) {
        setDragMode(QGraphicsView::ScrollHandDrag);
        setCursor(Qt::OpenHandCursor);
    } else {
        setDragMode(QGraphicsView::RubberBandDrag);
        setCursor(Qt::ArrowCursor);
    }
    for (WorkflowNodeItem* node : nodesInOrder()) {
        node->setFlag(QGraphicsItem::ItemIsSelectable, mode == CanvasInteractionMode::Select);
        node->setFlag(QGraphicsItem::ItemIsMovable, mode == CanvasInteractionMode::Select);
        node->setCursor(Qt::OpenHandCursor);
    }
    viewport()->update();
}

void WorkflowCanvas::autoLayout()
{
    QString error;
    auto nodes = topologicalOrder(&error);
    if (nodes.isEmpty()) nodes = nodesInOrder();
    QHash<WorkflowNodeItem*, int> depth;
    QHash<int, int> levelCount;
    for (WorkflowNodeItem* node : nodes) {
        WorkflowNodeItem* parent = parentOf(node);
        const int level = parent ? depth.value(parent) + 1 : 0;
        depth[node] = level;
        const int row = levelCount.value(level, 0);
        levelCount[level] = row + 1;
        node->setPos(15 + level * 205, 70 + row * 130);
    }
    viewport()->update();
}

bool WorkflowCanvas::connectNodes(WorkflowNodeItem* source, WorkflowNodeItem* target,
                                  QString* error, const QString& name)
{
    if (!source || !target || source == target) {
        if (error) *error = QStringLiteral("不能把节点连接到自身。");
        return false;
    }
    if (target->stepType() == WorkflowStepType::Substrate) {
        if (error) *error = QStringLiteral("基底是固定起点，不能有输入连接。");
        return false;
    }
    if (parentOf(target)) {
        if (error) *error = QStringLiteral("该工序已有输入；每个工序只能有一个输入。");
        return false;
    }
    if (wouldCreateCycle(source, target)) {
        if (error) *error = QStringLiteral("该连接会形成环路，工作流必须保持无环。");
        return false;
    }
    m_connections.push_back({source, target, name, true});
    m_selectedConnection = m_connections.size() - 1;
    viewport()->update();
    return true;
}

void WorkflowCanvas::disconnectIncoming(WorkflowNodeItem* target)
{
    m_connections.erase(std::remove_if(m_connections.begin(), m_connections.end(),
        [target](const auto& connection) { return connection.target == target; }),
        m_connections.end());
    m_selectedConnection = -1;
    viewport()->update();
}

WorkflowNodeItem* WorkflowCanvas::parentOf(WorkflowNodeItem* node) const
{
    for (const auto& connection : m_connections)
        if (connection.target == node) return connection.source;
    return nullptr;
}

bool WorkflowCanvas::wouldCreateCycle(WorkflowNodeItem* source, WorkflowNodeItem* target) const
{
    QQueue<WorkflowNodeItem*> queue;
    QSet<WorkflowNodeItem*> visited;
    queue.enqueue(target);
    while (!queue.isEmpty()) {
        WorkflowNodeItem* current = queue.dequeue();
        if (current == source) return true;
        if (visited.contains(current)) continue;
        visited.insert(current);
        for (const auto& connection : m_connections)
            if (connection.source == current) queue.enqueue(connection.target);
    }
    return false;
}

QList<WorkflowNodeItem*> WorkflowCanvas::topologicalOrder(QString* error) const
{
    const auto nodes = nodesInOrder();
    WorkflowNodeItem* substrate = nullptr;
    for (WorkflowNodeItem* node : nodes) {
        if (node->stepType() == WorkflowStepType::Substrate) substrate = node;
        else if (!parentOf(node)) {
            if (error) *error = QStringLiteral("节点“%1”尚未连接输入端口。").arg(node->title());
            return {};
        }
    }
    if (!substrate) {
        if (error) *error = QStringLiteral("工作流缺少基底起点。");
        return {};
    }

    QList<WorkflowNodeItem*> ordered;
    QQueue<WorkflowNodeItem*> queue;
    QSet<WorkflowNodeItem*> visited;
    queue.enqueue(substrate);
    while (!queue.isEmpty()) {
        WorkflowNodeItem* node = queue.dequeue();
        if (visited.contains(node)) continue;
        visited.insert(node);
        ordered.push_back(node);
        QList<WorkflowNodeItem*> children;
        for (const auto& connection : m_connections)
            if (connection.source == node) children.push_back(connection.target);
        std::sort(children.begin(), children.end(), [](const auto* a, const auto* b) {
            return a->scenePos().y() < b->scenePos().y();
        });
        for (WorkflowNodeItem* child : children) queue.enqueue(child);
    }
    if (ordered.size() != nodes.size()) {
        if (error) *error = QStringLiteral("存在未连接到基底的节点或无效环路。");
        return {};
    }
    return ordered;
}

void WorkflowCanvas::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasFormat(MimeType)) event->acceptProposedAction();
    else QGraphicsView::dragEnterEvent(event);
}

void WorkflowCanvas::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasFormat(MimeType)) event->acceptProposedAction();
    else QGraphicsView::dragMoveEvent(event);
}

void WorkflowCanvas::dropEvent(QDropEvent* event)
{
    if (!event->mimeData()->hasFormat(MimeType)) {
        QGraphicsView::dropEvent(event);
        return;
    }
    const auto type = static_cast<WorkflowStepType>(
        event->mimeData()->data(MimeType).toInt());
    const QVariantMap parameters = defaultParameters ? defaultParameters(type) : QVariantMap{};
    const QString title = nodeTitle ? nodeTitle(type) : QStringLiteral("工艺节点");
    QPointF position = mapToScene(event->position().toPoint()) - QPointF(92, 50);
    position.setX(std::max(260.0, position.x()));
    position.setY(std::max(40.0, position.y()));
    addNode(type, title, parameters, position);
    event->acceptProposedAction();
}

WorkflowNodeItem* WorkflowCanvas::nodeAt(const QPoint& viewportPosition) const
{
    QGraphicsItem* item = itemAt(viewportPosition);
    while (item && !dynamic_cast<WorkflowNodeItem*>(item)) item = item->parentItem();
    return dynamic_cast<WorkflowNodeItem*>(item);
}

WorkflowNodeItem* WorkflowCanvas::nodeAtPort(const QPointF& scenePoint, bool inputPort) const
{
    const qreal tolerance = 20.0 / std::max(0.4, m_zoomFactor);
    WorkflowNodeItem* nearest = nullptr;
    qreal nearestDistance = tolerance;
    for (WorkflowNodeItem* node : nodesInOrder()) {
        if (inputPort && node->stepType() == WorkflowStepType::Substrate) continue;
        const QPointF port = inputPort ? node->inputPort() : node->outputPort();
        const qreal distance = QLineF(scenePoint, port).length();
        if (distance <= nearestDistance) {
            nearest = node;
            nearestDistance = distance;
        }
    }
    return nearest;
}

void WorkflowCanvas::mousePressEvent(QMouseEvent* event)
{
    if (m_interactionMode == CanvasInteractionMode::Pan) {
        m_selectedConnection = -1;
        QGraphicsView::mousePressEvent(event);
        return;
    }
    WorkflowNodeItem* node = nodeAt(event->pos());
    const QPointF scenePoint = mapToScene(event->pos());
    WorkflowNodeItem* outputNode = nodeAtPort(scenePoint, false);
    if (event->button() == Qt::LeftButton && outputNode) {
        m_connectionSource = outputNode;
        m_connectionCursor = scenePoint;
        setCursor(Qt::CrossCursor);
        event->accept();
        return;
    }
    if (event->button() == Qt::RightButton && node) {
        if (!node->isSelected()) {
            m_scene->clearSelection();
            node->setSelected(true);
        }
        m_selectedConnection = -1;
        showNodeContextMenu(node, event->globalPosition().toPoint());
        event->accept();
        return;
    }
    const int connectionIndex = connectionAt(scenePoint);
    if (connectionIndex >= 0) {
        m_selectedConnection = connectionIndex;
        m_scene->clearSelection();
        if (event->button() == Qt::RightButton) {
            showConnectionContextMenu(connectionIndex, event->globalPosition().toPoint());
        } else {
            viewport()->update();
        }
        event->accept();
        return;
    }
    m_selectedConnection = -1;
    QGraphicsView::mousePressEvent(event);
}

void WorkflowCanvas::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (m_interactionMode == CanvasInteractionMode::Pan) {
        QGraphicsView::mouseDoubleClickEvent(event);
        return;
    }

    if (WorkflowNodeItem* node = nodeAt(event->pos())) {
        m_scene->clearSelection();
        node->setSelected(true);
        m_selectedConnection = -1;
        if (nodePropertiesRequested) nodePropertiesRequested(node);
        event->accept();
        return;
    }

    const int index = connectionAt(mapToScene(event->pos()));
    if (index >= 0) {
        m_scene->clearSelection();
        m_selectedConnection = index;
        editConnection(index);
        event->accept();
        return;
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

void WorkflowCanvas::showNodeContextMenu(WorkflowNodeItem* node, const QPoint& globalPosition)
{
    QMenu menu(this);
    QAction* editAction = menu.addAction(QStringLiteral("设置节点属性…"));
    QAction* disconnectAction = nullptr;
    if (node->stepType() != WorkflowStepType::Substrate && parentOf(node))
        disconnectAction = menu.addAction(QStringLiteral("断开输入连接"));
    menu.addSeparator();
    QAction* deleteAction = menu.addAction(QStringLiteral("删除节点"));
    deleteAction->setEnabled(node->stepType() != WorkflowStepType::Substrate);

    QAction* chosen = menu.exec(globalPosition);
    if (chosen == editAction) {
        m_scene->clearSelection();
        node->setSelected(true);
        if (nodePropertiesRequested) nodePropertiesRequested(node);
    } else if (chosen == disconnectAction) {
        disconnectIncoming(node);
    } else if (chosen == deleteAction) {
        deleteSelectedNode();
    }
}

void WorkflowCanvas::showConnectionContextMenu(int index, const QPoint& globalPosition)
{
    if (index < 0 || index >= m_connections.size()) return;
    QMenu menu(this);
    QAction* editAction = menu.addAction(QStringLiteral("设置连接属性…"));
    menu.addSeparator();
    QAction* upstreamAction = menu.addAction(QStringLiteral("选择上游节点"));
    QAction* downstreamAction = menu.addAction(QStringLiteral("选择下游节点"));
    menu.addSeparator();
    QAction* deleteAction = menu.addAction(QStringLiteral("删除连线"));

    QAction* chosen = menu.exec(globalPosition);
    if (chosen == editAction) {
        editConnection(index);
    } else if (chosen == upstreamAction || chosen == downstreamAction) {
        WorkflowNodeItem* node = chosen == upstreamAction
            ? m_connections[index].source : m_connections[index].target;
        m_selectedConnection = -1;
        m_scene->clearSelection();
        node->setSelected(true);
        ensureVisible(node, 50, 50);
    } else if (chosen == deleteAction) {
        m_selectedConnection = index;
        deleteSelectedConnection();
    }
}

void WorkflowCanvas::editConnection(int index)
{
    if (index < 0 || index >= m_connections.size()) return;
    Connection& connection = m_connections[index];
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("连接属性"));
    auto* layout = new QFormLayout(&dialog);
    auto* endpoints = new QLabel(QStringLiteral("%1  →  %2")
        .arg(connection.source->title(), connection.target->title()));
    endpoints->setWordWrap(true);
    auto* nameEdit = new QLineEdit(connection.name);
    nameEdit->setPlaceholderText(QStringLiteral("可选，例如：主工艺路径"));
    layout->addRow(QStringLiteral("连接节点"), endpoints);
    layout->addRow(QStringLiteral("连接名称"), nameEdit);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted) {
        connection.name = nameEdit->text().trimmed();
        viewport()->update();
    }
}

void WorkflowCanvas::mouseMoveEvent(QMouseEvent* event)
{
    if (m_connectionSource) {
        m_connectionCursor = mapToScene(event->pos());
        viewport()->update();
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void WorkflowCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_connectionSource) {
        QGraphicsView::mouseReleaseEvent(event);
        return;
    }
    WorkflowNodeItem* target = nodeAtPort(mapToScene(event->pos()), true);
    QString error;
    if (!target) {
        error = QStringLiteral("请把连线释放到目标节点左侧的输入端口。");
    } else {
        connectNodes(m_connectionSource, target, &error);
    }
    if (!error.isEmpty()) QToolTip::showText(event->globalPosition().toPoint(), error, this);
    m_connectionSource = nullptr;
    unsetCursor();
    viewport()->update();
    event->accept();
}

void WorkflowCanvas::wheelEvent(QWheelEvent* event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        applyZoom(event->angleDelta().y() > 0 ? 1.12 : 1.0 / 1.12);
        event->accept();
        return;
    }
    QGraphicsView::wheelEvent(event);
}

void WorkflowCanvas::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        if (m_selectedConnection >= 0) deleteSelectedConnection();
        else deleteSelectedNode();
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void WorkflowCanvas::drawConnection(QPainter* painter, const QPointF& from,
                                    const QPointF& to, bool preview, bool selected) const
{
    const QColor color = (preview || selected) ? QColor("#50E3C2") : QColor("#5D819E");
    painter->setPen(QPen(color, selected ? 3.6 : (preview ? 2.0 : 2.4),
                         preview ? Qt::DashLine : Qt::SolidLine));
    painter->setBrush(Qt::NoBrush);
    const qreal forward = 28.0;
    qreal middleX = (from.x() + to.x()) * 0.5;
    if (to.x() <= from.x() + 2 * forward) middleX = from.x() + forward;
    QPainterPath path(from);
    path.lineTo(middleX, from.y());
    path.lineTo(middleX, to.y());
    path.lineTo(to);
    painter->drawPath(path);
    if (!preview) {
        painter->setBrush(color);
        QPolygonF arrow;
        arrow << to << to + QPointF(-9, -5) << to + QPointF(-9, 5);
        painter->drawPolygon(arrow);
    }
}

int WorkflowCanvas::connectionAt(const QPointF& scenePoint) const
{
    const qreal tolerance = 12.0 / std::max(0.4, m_zoomFactor);
    for (int i = m_connections.size() - 1; i >= 0; --i) {
        const QPointF from = m_connections[i].source->outputPort();
        const QPointF to = m_connections[i].target->inputPort();
        const qreal forward = 28.0;
        qreal middleX = (from.x() + to.x()) * 0.5;
        if (to.x() <= from.x() + 2 * forward) middleX = from.x() + forward;
        const QPointF firstCorner(middleX, from.y());
        const QPointF secondCorner(middleX, to.y());
        if (distanceToSegment(scenePoint, from, firstCorner) <= tolerance
            || distanceToSegment(scenePoint, firstCorner, secondCorner) <= tolerance
            || distanceToSegment(scenePoint, secondCorner, to) <= tolerance) {
            return i;
        }
    }
    return -1;
}

void WorkflowCanvas::drawBackground(QPainter* painter, const QRectF& rect)
{
    painter->fillRect(rect, QColor("#09111B"));
    painter->setPen(QPen(QColor("#152438"), 1));
    constexpr int grid = 24;
    for (int x = static_cast<int>(rect.left()) / grid * grid; x < rect.right(); x += grid)
        painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
    for (int y = static_cast<int>(rect.top()) / grid * grid; y < rect.bottom(); y += grid)
        painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));

    painter->setRenderHint(QPainter::Antialiasing);
    for (int i = 0; i < m_connections.size(); ++i) {
        const auto& connection = m_connections[i];
        const QPointF from = connection.source->outputPort();
        const QPointF to = connection.target->inputPort();
        drawConnection(painter, from, to,
                       false, i == m_selectedConnection);
        if (!connection.name.isEmpty()) {
            qreal middleX = (from.x() + to.x()) * 0.5;
            if (to.x() <= from.x() + 56.0) middleX = from.x() + 28.0;
            painter->save();
            QFont labelFont = painter->font();
            labelFont.setPointSize(8);
            painter->setFont(labelFont);
            painter->setPen(QColor("#AFC2D8"));
            painter->setBrush(QColor("#101C2B"));
            const QRectF textBounds = painter->fontMetrics().boundingRect(connection.name)
                .adjusted(-5, -3, 5, 3);
            QRectF labelRect = textBounds;
            labelRect.moveCenter(QPointF(middleX, (from.y() + to.y()) * 0.5));
            painter->drawRoundedRect(labelRect, 4, 4);
            painter->drawText(labelRect, Qt::AlignCenter, connection.name);
            painter->restore();
        }
    }
}

void WorkflowCanvas::drawForeground(QPainter* painter, const QRectF& rect)
{
    Q_UNUSED(rect)
    if (m_connectionSource)
        drawConnection(painter, m_connectionSource->outputPort(), m_connectionCursor, true);
}
