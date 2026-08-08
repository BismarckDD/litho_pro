#include "mainwindow.h"
#include "processview3d.h"
#include "workflowcanvas.h"

#include <QCheckBox>
#include <QApplication>
#include <QAction>
#include <QButtonGroup>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsScene>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHash>
#include <QInputDialog>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVariantMap>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <array>
#include <functional>

namespace {
QSpinBox* nmSpin(int value, int maximum = 1000)
{
    auto* spin = new QSpinBox;
    spin->setRange(50, maximum);
    spin->setSingleStep(50);
    spin->setSuffix(QStringLiteral(" nm"));
    spin->setValue(value);
    return spin;
}

int voxelsFromNmValue(int value)
{
    return std::max(1, qRound(value / ProcessSimulator::VoxelSizeNm));
}

QPushButton* primaryButton(const QString& text)
{
    auto* button = new QPushButton(text);
    button->setProperty("primary", true);
    button->setMinimumHeight(38);
    return button;
}

void clearLayout(QLayout* layout)
{
    while (QLayoutItem* item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
}

QWidget* editorPage(const QString& title, QFormLayout** form)
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    auto* heading = new QLabel(title);
    heading->setObjectName(QStringLiteral("editorTitle"));
    layout->addWidget(heading);
    auto* hint = new QLabel(QStringLiteral("参数保存在当前工作流节点中。Mock 仿真会据此生成材料状态。"));
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("hint"));
    layout->addWidget(hint);
    auto* group = new QGroupBox(QStringLiteral("节点参数"));
    *form = new QFormLayout(group);
    layout->addWidget(group);
    layout->addStretch();
    return page;
}

enum class CanvasToolIcon { Hand, Select };

QIcon canvasToolIcon(CanvasToolIcon icon)
{
    QPixmap pixmap(28, 28);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#DCE7F4"), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(QColor("#263B50"));
    if (icon == CanvasToolIcon::Select) {
        QPolygonF arrow;
        arrow << QPointF(5, 3) << QPointF(6, 23) << QPointF(11, 17)
              << QPointF(15, 25) << QPointF(19, 23) << QPointF(15, 16)
              << QPointF(23, 14);
        painter.drawPolygon(arrow);
    } else {
        QPainterPath hand;
        hand.moveTo(9, 13);
        hand.lineTo(9, 7);
        hand.cubicTo(9, 4.5, 12, 4.5, 12, 7);
        hand.lineTo(12, 5);
        hand.cubicTo(12, 2.5, 15, 2.5, 15, 5);
        hand.lineTo(15, 6);
        hand.cubicTo(15, 3.5, 18, 3.5, 18, 6);
        hand.lineTo(18, 8);
        hand.cubicTo(18, 5.8, 21, 5.8, 21, 8);
        hand.lineTo(21, 17);
        hand.cubicTo(21, 23, 17, 25, 13, 25);
        hand.cubicTo(9, 25, 7, 22, 6, 19);
        hand.lineTo(4, 15);
        hand.cubicTo(3, 12.5, 6, 11, 7.5, 13.5);
        hand.lineTo(9, 16);
        hand.closeSubpath();
        painter.drawPath(hand);
    }
    return QIcon(pixmap);
}
}

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("LithoPro · 工作流仿真"));
    resize(1500, 920);
    setMinimumSize(1160, 740);
    buildUi();
    populateDefaultMaterials();
    refreshMaterialCombos();
    addWorkflowStep(WorkflowStepType::Substrate);
    m_workflow->scene()->clearSelection();
    if (!m_workflow->nodesInOrder().isEmpty()) {
        m_workflow->nodesInOrder().first()->setSelected(true);
        m_workflow->centerOn(QPointF(430, 190));
    }
}

void MainWindow::prepareDemoWorkflow()
{
    const auto existing = m_workflow->nodesInOrder();
    if (existing.size() != 1) return;
    WorkflowNodeItem* substrate = existing.first();
    WorkflowNodeItem* deposition = m_workflow->addNode(
        WorkflowStepType::Deposition, stepName(WorkflowStepType::Deposition),
        defaultParameters(WorkflowStepType::Deposition));
    WorkflowNodeItem* coat = m_workflow->addNode(
        WorkflowStepType::Coat, stepName(WorkflowStepType::Coat),
        defaultParameters(WorkflowStepType::Coat));
    WorkflowNodeItem* exposure = m_workflow->addNode(
        WorkflowStepType::Exposure, stepName(WorkflowStepType::Exposure),
        defaultParameters(WorkflowStepType::Exposure));
    WorkflowNodeItem* etch = m_workflow->addNode(
        WorkflowStepType::Etch, QStringLiteral("刻蚀 A"),
        defaultParameters(WorkflowStepType::Etch));
    QVariantMap branchEtchParameters = defaultParameters(WorkflowStepType::Etch);
    branchEtchParameters["depth"] = 50;
    WorkflowNodeItem* branchEtch = m_workflow->addNode(
        WorkflowStepType::Etch, QStringLiteral("刻蚀 B"), branchEtchParameters);
    m_workflow->connectNodes(substrate, deposition);
    m_workflow->connectNodes(deposition, coat);
    m_workflow->connectNodes(coat, exposure);
    m_workflow->connectNodes(exposure, etch);
    m_workflow->connectNodes(exposure, branchEtch);
    m_workflow->autoLayout();
    m_workflow->scene()->clearSelection();
    substrate->setSelected(true);
    m_workflow->centerOn(QPointF(440, 170));
}

void MainWindow::buildUi()
{
    m_pages = new QStackedWidget(this);
    m_pages->addWidget(buildWorkflowPage());
    m_pages->addWidget(buildResultsPage());
    setCentralWidget(m_pages);
    buildMenus();
    setStyleSheet(QStringLiteral(R"(
      QMainWindow,QWidget{background:#0D1420;color:#DCE7F4;font-family:"Microsoft YaHei UI","Segoe UI";font-size:13px}
      #brand{color:#50E3C2;font-size:21px;font-weight:800;letter-spacing:2px}
      #pageTitle,#snapshotTitle{font-size:24px;font-weight:750;color:#F5F8FC}
      #editorTitle{font-size:19px;font-weight:700;color:#F1F6FB;margin:4px}
      #hint,#subtitle,#snapshotCounter{color:#8296AD}
      QGroupBox{border:1px solid #26364B;border-radius:8px;margin-top:12px;padding-top:10px;background:#111B29;font-weight:700}
      QGroupBox::title{subcontrol-origin:margin;left:12px;padding:0 5px;color:#AFC2D8}
      QTableWidget,QListWidget,QTextBrowser{background:#0A111B;border:1px solid #293B51;border-radius:6px;selection-background-color:#17645F}
      QHeaderView::section{background:#172536;color:#9DB1C8;border:none;padding:7px}
      QLineEdit,QComboBox,QSpinBox,QDoubleSpinBox{background:#09111B;border:1px solid #30445B;border-radius:5px;padding:6px;min-height:24px}
      QPushButton{background:#1B2B3E;border:1px solid #354B64;border-radius:6px;padding:8px 12px}
      QPushButton:hover{background:#273C54;border-color:#55718F}
      QPushButton:checked{background:#17645F;border-color:#50E3C2;color:#FFFFFF;font-weight:700}
      QPushButton[primary="true"]{background:#17766F;border-color:#2A9D8F;font-weight:750}
      QPushButton[primary="true"]:hover{background:#1B8C83}
      QMenuBar{background:#111B29;color:#DCE7F4;border-bottom:1px solid #26364B;padding:3px}
      QMenuBar::item{background:transparent;padding:7px 14px;border-radius:4px}
      QMenuBar::item:selected{background:#263B50}
      QMenu{background:#111B29;color:#DCE7F4;border:1px solid #354B64;padding:5px}
      QMenu::item{padding:7px 30px 7px 18px;border-radius:4px}
      QMenu::item:selected{background:#17645F}
      QMenu::separator{height:1px;background:#354B64;margin:5px 9px}
      #simulate{background:#E0A13B;color:#111820;border:none;font-weight:800;font-size:15px}
      #paletteButton{text-align:left;min-height:32px}
      QSplitter::handle{background:#192638;width:4px;height:4px}
      QScrollBar:vertical{background:#0D1521;width:10px} QScrollBar::handle:vertical{background:#30445C;border-radius:5px;min-height:30px}
    )"));
}

void MainWindow::buildMenus()
{
    QMenu* fileMenu = menuBar()->addMenu(QStringLiteral("文件(&F)"));
    QAction* openAction = fileMenu->addAction(QStringLiteral("打开工程…"));
    openAction->setShortcut(QKeySequence::Open);
    QAction* saveAction = fileMenu->addAction(QStringLiteral("保存工程"));
    saveAction->setShortcut(QKeySequence::Save);
    fileMenu->addSeparator();
    QAction* exitAction = fileMenu->addAction(QStringLiteral("退出"));
    exitAction->setShortcut(QKeySequence::Quit);

    QMenu* editMenu = menuBar()->addMenu(QStringLiteral("编辑(&E)"));
    QAction* selectAllAction = editMenu->addAction(QStringLiteral("全选节点"));
    selectAllAction->setShortcut(QKeySequence::SelectAll);
    QAction* deleteAction = editMenu->addAction(QStringLiteral("删除所选"));
    deleteAction->setShortcut(QKeySequence::Delete);
    editMenu->addSeparator();
    QAction* layoutAction = editMenu->addAction(QStringLiteral("自动排列"));

    QMenu* helpMenu = menuBar()->addMenu(QStringLiteral("帮助(&H)"));
    QAction* guideAction = helpMenu->addAction(QStringLiteral("操作说明"));
    QAction* aboutAction = helpMenu->addAction(QStringLiteral("关于 LithoPro"));

    connect(openAction, &QAction::triggered, this, [this] { openProject(); });
    connect(saveAction, &QAction::triggered, this, [this] { saveProject(); });
    connect(exitAction, &QAction::triggered, qApp, &QApplication::quit);
    connect(selectAllAction, &QAction::triggered, this, [this] {
        m_pages->setCurrentIndex(0);
        m_workflow->selectAllNodes();
    });
    connect(deleteAction, &QAction::triggered, this, [this] {
        m_workflow->deleteSelectedConnection();
        m_workflow->deleteSelectedNode();
    });
    connect(layoutAction, &QAction::triggered, m_workflow, &WorkflowCanvas::autoLayout);
    connect(guideAction, &QAction::triggered, this, [this] {
        QMessageBox::information(this, QStringLiteral("操作说明"),
            QStringLiteral("从左侧拖入工艺节点；在箭头模式下框选或移动节点。\n"
                           "从输出端口拖到输入端口建立连接。\n"
                           "双击节点或连线设置属性，右击打开操作菜单。"));
    });
    connect(aboutAction, &QAction::triggered, this, [this] {
        QMessageBox::about(this, QStringLiteral("关于 LithoPro"),
            QStringLiteral("LithoPro\nQt 6 光刻工艺三维闭环原型"));
    });
}

void MainWindow::saveProject()
{
    QString filePath = m_projectPath;
    if (filePath.isEmpty()) {
        filePath = QFileDialog::getSaveFileName(
            this, QStringLiteral("保存 LithoPro 工程"), QStringLiteral("LithoProProject.lithopro.json"),
            QStringLiteral("LithoPro 工程 (*.lithopro.json *.json)"));
        if (filePath.isEmpty()) return;
        if (!filePath.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
            filePath += QStringLiteral(".lithopro.json");
    }

    QString error;
    if (!saveProjectFile(filePath, &error)) {
        showError(error);
        return;
    }
    m_projectPath = filePath;
    setWindowTitle(QStringLiteral("%1 · LithoPro").arg(QFileInfo(filePath).fileName()));
    statusBar()->showMessage(QStringLiteral("工程已保存：%1").arg(filePath), 5000);
}

void MainWindow::openProject()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开 LithoPro 工程"), QString(),
        QStringLiteral("LithoPro 工程 (*.lithopro.json *.json);;所有文件 (*)"));
    if (filePath.isEmpty()) return;

    QString error;
    if (!loadProjectFile(filePath, &error)) {
        showError(error);
        return;
    }
    m_projectPath = filePath;
    setWindowTitle(QStringLiteral("%1 · LithoPro").arg(QFileInfo(filePath).fileName()));
    statusBar()->showMessage(QStringLiteral("工程已打开：%1").arg(filePath), 5000);
}

bool MainWindow::saveProjectFile(const QString& filePath, QString* error) const
{
    QString materialError;
    const QVector<MaterialDefinition> materials = readMaterials(&materialError);
    if (materials.isEmpty()) {
        if (error) *error = materialError;
        return false;
    }

    QJsonObject root;
    root[QStringLiteral("format")] = QStringLiteral("LithoProProject");
    root[QStringLiteral("version")] = 1;
    QJsonArray materialArray;
    for (const MaterialDefinition& material : materials) {
        materialArray.append(QJsonObject{
            {QStringLiteral("id"), material.id},
            {QStringLiteral("name"), material.name},
            {QStringLiteral("color"), material.color.name(QColor::HexRgb).toUpper()}
        });
    }
    root[QStringLiteral("materials")] = materialArray;

    const QList<WorkflowNodeItem*> nodes = m_workflow->nodesInOrder();
    QHash<WorkflowNodeItem*, QString> nodeIds;
    QJsonArray nodeArray;
    for (int i = 0; i < nodes.size(); ++i) {
        WorkflowNodeItem* node = nodes[i];
        const QString id = QStringLiteral("node-%1").arg(i + 1);
        nodeIds.insert(node, id);
        nodeArray.append(QJsonObject{
            {QStringLiteral("id"), id},
            {QStringLiteral("type"), static_cast<int>(node->stepType())},
            {QStringLiteral("title"), node->title()},
            {QStringLiteral("x"), node->scenePos().x()},
            {QStringLiteral("y"), node->scenePos().y()},
            {QStringLiteral("parameters"), QJsonObject::fromVariantMap(node->parameters())}
        });
    }
    root[QStringLiteral("nodes")] = nodeArray;

    QJsonArray connectionArray;
    for (const WorkflowCanvas::Connection& connection : m_workflow->connections()) {
        connectionArray.append(QJsonObject{
            {QStringLiteral("source"), nodeIds.value(connection.source)},
            {QStringLiteral("target"), nodeIds.value(connection.target)},
            {QStringLiteral("name"), connection.name}
        });
    }
    root[QStringLiteral("connections")] = connectionArray;

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("无法写入工程文件：%1").arg(file.errorString());
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error) *error = QStringLiteral("保存工程失败：%1").arg(file.errorString());
        return false;
    }
    return true;
}

bool MainWindow::loadProjectFile(const QString& filePath, QString* error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法读取工程文件：%1").arg(file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("工程文件不是有效 JSON：%1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QStringLiteral("LithoProProject")
        || root.value(QStringLiteral("version")).toInt() != 1) {
        if (error) *error = QStringLiteral("不支持的 LithoPro 工程格式或版本。");
        return false;
    }

    QVector<MaterialDefinition> materials;
    QSet<int> materialIds;
    for (const QJsonValue& value : root.value(QStringLiteral("materials")).toArray()) {
        const QJsonObject object = value.toObject();
        MaterialDefinition material{object.value(QStringLiteral("id")).toInt(),
                                    object.value(QStringLiteral("name")).toString().trimmed(),
                                    QColor(object.value(QStringLiteral("color")).toString())};
        if (material.id <= 0 || material.name.isEmpty() || !material.color.isValid()
            || materialIds.contains(material.id)) {
            if (error) *error = QStringLiteral("工程包含无效或重复的材料定义。");
            return false;
        }
        materialIds.insert(material.id);
        materials.push_back(material);
    }
    if (materials.size() < 2) {
        if (error) *error = QStringLiteral("工程至少需要两种材料。");
        return false;
    }

    struct NodeRecord {
        QString id;
        WorkflowStepType type;
        QString title;
        QVariantMap parameters;
        QPointF position;
    };
    QVector<NodeRecord> nodeRecords;
    QSet<QString> nodeIds;
    QHash<QString, WorkflowStepType> nodeTypes;
    int substrateCount = 0;
    for (const QJsonValue& value : root.value(QStringLiteral("nodes")).toArray()) {
        const QJsonObject object = value.toObject();
        const QString id = object.value(QStringLiteral("id")).toString().trimmed();
        const int typeValue = object.value(QStringLiteral("type")).toInt(-1);
        if (id.isEmpty() || nodeIds.contains(id) || typeValue < 0
            || typeValue > static_cast<int>(WorkflowStepType::Etch)
            || !object.value(QStringLiteral("parameters")).isObject()) {
            if (error) *error = QStringLiteral("工程包含无效或重复的节点定义。");
            return false;
        }
        const auto type = static_cast<WorkflowStepType>(typeValue);
        if (type == WorkflowStepType::Substrate) ++substrateCount;
        nodeIds.insert(id);
        nodeTypes.insert(id, type);
        nodeRecords.push_back({id, type, object.value(QStringLiteral("title")).toString(),
                               object.value(QStringLiteral("parameters")).toObject().toVariantMap(),
                               QPointF(object.value(QStringLiteral("x")).toDouble(),
                                       object.value(QStringLiteral("y")).toDouble())});
    }
    if (nodeRecords.isEmpty() || substrateCount != 1) {
        if (error) *error = QStringLiteral("工程必须包含且只能包含一个基底节点。");
        return false;
    }

    struct ConnectionRecord { QString source; QString target; QString name; };
    QVector<ConnectionRecord> connectionRecords;
    QSet<QString> targets;
    QHash<QString, QStringList> children;
    for (const QJsonValue& value : root.value(QStringLiteral("connections")).toArray()) {
        const QJsonObject object = value.toObject();
        const QString source = object.value(QStringLiteral("source")).toString();
        const QString target = object.value(QStringLiteral("target")).toString();
        if (!nodeIds.contains(source) || !nodeIds.contains(target) || source == target
            || nodeTypes.value(target) == WorkflowStepType::Substrate || targets.contains(target)) {
            if (error) *error = QStringLiteral("工程包含无效连接或节点具有多个输入。");
            return false;
        }
        targets.insert(target);
        children[source].push_back(target);
        connectionRecords.push_back({source, target,
                                     object.value(QStringLiteral("name")).toString()});
    }

    QHash<QString, int> visitState;
    std::function<bool(const QString&)> hasCycle = [&](const QString& id) {
        if (visitState.value(id) == 1) return true;
        if (visitState.value(id) == 2) return false;
        visitState[id] = 1;
        for (const QString& child : children.value(id))
            if (hasCycle(child)) return true;
        visitState[id] = 2;
        return false;
    };
    for (const QString& id : nodeIds) {
        if (hasCycle(id)) {
            if (error) *error = QStringLiteral("工程连接中存在环路。");
            return false;
        }
    }

    m_materialTable->setRowCount(0);
    m_nextMaterialId = 1;
    for (const MaterialDefinition& material : materials) {
        addMaterialRow(material);
        m_nextMaterialId = std::max(m_nextMaterialId, material.id + 1);
    }
    refreshMaterialCombos();
    m_workflow->clearWorkflow();
    QHash<QString, WorkflowNodeItem*> loadedNodes;
    WorkflowNodeItem* substrate = nullptr;
    for (const NodeRecord& record : nodeRecords) {
        WorkflowNodeItem* node = m_workflow->addNode(
            record.type, record.title.isEmpty() ? stepName(record.type) : record.title,
            record.parameters, record.position);
        loadedNodes.insert(record.id, node);
        if (record.type == WorkflowStepType::Substrate) substrate = node;
    }
    for (const ConnectionRecord& record : connectionRecords) {
        QString connectionError;
        if (!m_workflow->connectNodes(loadedNodes.value(record.source), loadedNodes.value(record.target),
                                      &connectionError, record.name)) {
            if (error) *error = QStringLiteral("恢复连接失败：%1").arg(connectionError);
            return false;
        }
    }
    m_workflow->setInteractionMode(CanvasInteractionMode::Select);
    if (substrate) substrate->setSelected(true);
    m_workflow->resetZoom();
    m_workflow->centerOn(m_workflow->scene()->itemsBoundingRect().center());
    m_pages->setCurrentIndex(0);
    return true;
}

QWidget* MainWindow::buildWorkflowPage()
{
    auto* page = new QWidget;
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(22, 12, 22, 18);

    auto* splitter = new QSplitter(Qt::Horizontal);
    root->addWidget(splitter, 1);

    auto* library = new QWidget;
    auto* libraryLayout = new QVBoxLayout(library);
    auto* materials = new QGroupBox(QStringLiteral("材料库"));
    auto* materialsLayout = new QVBoxLayout(materials);
    m_materialTable = new QTableWidget(0, 3);
    m_materialTable->setHorizontalHeaderLabels({QStringLiteral("ID"),QStringLiteral("材料"),QStringLiteral("颜色")});
    m_materialTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
    m_materialTable->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
    m_materialTable->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
    m_materialTable->verticalHeader()->hide();
    m_materialTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    materialsLayout->addWidget(m_materialTable);
    auto* materialButtons = new QHBoxLayout;
    auto* addMaterialButton = new QPushButton(QStringLiteral("＋ 材料"));
    auto* removeMaterialButton = new QPushButton(QStringLiteral("－ 删除"));
    materialButtons->addWidget(addMaterialButton); materialButtons->addWidget(removeMaterialButton);
    materialsLayout->addLayout(materialButtons);
    libraryLayout->addWidget(materials,1);

    auto* palette = new QGroupBox(QStringLiteral("可选工艺（拖到右侧画布）"));
    auto* paletteLayout = new QVBoxLayout(palette);
    auto* paletteList = new ProcessPaletteList;
    const std::array<std::pair<WorkflowStepType,QString>,4> types{{
      {WorkflowStepType::Deposition,QStringLiteral("材料沉积")},
      {WorkflowStepType::Coat,QStringLiteral("涂光刻胶")},
      {WorkflowStepType::Exposure,QStringLiteral("曝光（光源与掩膜）")},
      {WorkflowStepType::Etch,QStringLiteral("刻蚀")}}};
    for (const auto& [type,text] : types) {
        auto* item = new QListWidgetItem(QStringLiteral("  ▣  %1").arg(text));
        item->setData(Qt::UserRole, static_cast<int>(type));
        item->setSizeHint(QSize(0, 48));
        paletteList->addItem(item);
    }
    paletteLayout->addWidget(paletteList);
    auto* dragHint = new QLabel(QStringLiteral("拖动工艺方块到画布；从输出端口拖到下游输入端口建立连接。单击选择，双击设置属性，右击打开操作菜单。"));
    dragHint->setObjectName(QStringLiteral("hint"));
    dragHint->setWordWrap(true);
    paletteLayout->addWidget(dragHint);
    libraryLayout->addWidget(palette);
    splitter->addWidget(library);

    auto* workArea = new QWidget;
    auto* workLayout = new QVBoxLayout(workArea);
    auto* canvasHeader = new QHBoxLayout;
    auto* flowLabel = new QLabel(QStringLiteral("工作流画布"));
    flowLabel->setObjectName(QStringLiteral("editorTitle"));
    canvasHeader->addWidget(flowLabel);
    canvasHeader->addStretch();
    auto* panButton = new QPushButton;
    panButton->setIcon(canvasToolIcon(CanvasToolIcon::Hand));
    panButton->setIconSize(QSize(24, 24));
    panButton->setFixedSize(40, 40);
    panButton->setAccessibleName(QStringLiteral("手形工具"));
    panButton->setCheckable(true);
    panButton->setToolTip(QStringLiteral("手形工具：拖动画布"));
    auto* selectButton = new QPushButton;
    selectButton->setIcon(canvasToolIcon(CanvasToolIcon::Select));
    selectButton->setIconSize(QSize(24, 24));
    selectButton->setFixedSize(40, 40);
    selectButton->setAccessibleName(QStringLiteral("选择工具"));
    selectButton->setCheckable(true);
    selectButton->setChecked(true);
    selectButton->setToolTip(QStringLiteral("选择工具：选择、框选和移动节点"));
    auto* interactionGroup = new QButtonGroup(page);
    interactionGroup->setExclusive(true);
    interactionGroup->addButton(panButton);
    interactionGroup->addButton(selectButton);
    auto* zoomOutButton = new QPushButton(QStringLiteral("－"));
    zoomOutButton->setToolTip(QStringLiteral("缩小画布（也可 Ctrl+滚轮）"));
    auto* resetZoomButton = new QPushButton(QStringLiteral("100%"));
    resetZoomButton->setToolTip(QStringLiteral("恢复 100% 缩放"));
    auto* zoomInButton = new QPushButton(QStringLiteral("＋"));
    zoomInButton->setToolTip(QStringLiteral("放大画布（也可 Ctrl+滚轮）"));
    auto* layoutButton = new QPushButton(QStringLiteral("自动排列"));
    canvasHeader->addWidget(panButton);
    canvasHeader->addWidget(selectButton);
    canvasHeader->addWidget(zoomOutButton);
    canvasHeader->addWidget(resetZoomButton);
    canvasHeader->addWidget(zoomInButton);
    canvasHeader->addWidget(layoutButton);
    workLayout->addLayout(canvasHeader);
    m_workflow = new WorkflowCanvas;
    m_workflow->defaultParameters = [this](WorkflowStepType type) { return defaultParameters(type); };
    m_workflow->nodeTitle = [this](WorkflowStepType type) { return stepName(type); };
    m_workflow->nodePropertiesRequested = [this](WorkflowNodeItem* node) {
        openNodeProperties(node);
    };
    paletteList->processReleased = [this](WorkflowStepType type, const QPoint& globalPosition) {
        const QPoint viewportPosition = m_workflow->viewport()->mapFromGlobal(globalPosition);
        if (!m_workflow->viewport()->rect().contains(viewportPosition)) return;
        QPointF position = m_workflow->mapToScene(viewportPosition) - QPointF(92, 50);
        const QRectF bounds = m_workflow->sceneRect();
        position.setX(std::clamp(position.x(), bounds.left() + 12.0, bounds.right() - 196.0));
        position.setY(std::clamp(position.y(), bounds.top() + 12.0, bounds.bottom() - 112.0));
        m_workflow->addNode(type, stepName(type), defaultParameters(type), position);
    };
    workLayout->addWidget(m_workflow, 1);
    buildNodeEditor();
    m_nodeEditors->setParent(page);
    m_nodeEditors->hide();
    auto* simulate = primaryButton(QStringLiteral("▶ 按拓扑连接开始仿真"));
    simulate->setObjectName(QStringLiteral("simulate"));
    workLayout->addWidget(simulate);
    splitter->addWidget(workArea);
    splitter->setSizes({330, 1050});

    connect(addMaterialButton,&QPushButton::clicked,this,[this]{addMaterial();});
    connect(removeMaterialButton,&QPushButton::clicked,this,[this]{removeMaterial();});
    connect(m_materialTable,&QTableWidget::cellDoubleClicked,this,[this](int r,int c){if(c==2)chooseMaterialColor(r);});
    connect(paletteList,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem* item){
        addWorkflowStep(static_cast<WorkflowStepType>(item->data(Qt::UserRole).toInt()));
    });
    connect(panButton,&QPushButton::clicked,this,[this]{
        m_workflow->setInteractionMode(CanvasInteractionMode::Pan);
    });
    connect(selectButton,&QPushButton::clicked,this,[this]{
        m_workflow->setInteractionMode(CanvasInteractionMode::Select);
    });
    connect(zoomOutButton,&QPushButton::clicked,m_workflow,&WorkflowCanvas::zoomOut);
    connect(resetZoomButton,&QPushButton::clicked,m_workflow,&WorkflowCanvas::resetZoom);
    connect(zoomInButton,&QPushButton::clicked,m_workflow,&WorkflowCanvas::zoomIn);
    connect(layoutButton,&QPushButton::clicked,m_workflow,&WorkflowCanvas::autoLayout);
    connect(simulate,&QPushButton::clicked,this,[this]{simulateWorkflow();});
    return page;
}

QWidget* MainWindow::buildNodeEditor()
{
    m_nodeEditors = new QStackedWidget;
    QFormLayout* form = nullptr;

    QWidget* base = editorPage(QStringLiteral("设置基底材料"),&form);
    m_baseMaterial = new QComboBox; m_baseThickness = nmSpin(300,800);
    form->addRow(QStringLiteral("基底材料"),m_baseMaterial); form->addRow(QStringLiteral("基底厚度"),m_baseThickness);
    m_nodeEditors->addWidget(base);

    QWidget* deposition = editorPage(QStringLiteral("材料沉积"),&form);
    m_depositMaterial = new QComboBox; m_depositThickness = nmSpin(150,400);
    m_depositStrip = new QCheckBox(QStringLiteral("沉积前自动去除残余光刻胶")); m_depositStrip->setChecked(true);
    form->addRow(QStringLiteral("沉积材料"),m_depositMaterial); form->addRow(QStringLiteral("膜厚"),m_depositThickness); form->addRow(QString(),m_depositStrip);
    m_nodeEditors->addWidget(deposition);

    QWidget* coat = editorPage(QStringLiteral("涂光刻胶"),&form);
    m_coatMaterial = new QComboBox; m_coatThickness = nmSpin(200,400);
    form->addRow(QStringLiteral("光刻胶材料"),m_coatMaterial); form->addRow(QStringLiteral("胶厚"),m_coatThickness);
    m_nodeEditors->addWidget(coat);

    QWidget* exposure = editorPage(QStringLiteral("曝光（光源与掩膜）"),&form);
    m_exposureResist = new QComboBox; m_source = new QComboBox;
    m_source->addItems({QStringLiteral("g-line"),QStringLiteral("i-line"),QStringLiteral("KrF"),QStringLiteral("ArF"),QStringLiteral("EUV")});
    m_source->setCurrentText(QStringLiteral("KrF"));
    m_wavelength = new QDoubleSpinBox; m_wavelength->setRange(1,1000); m_wavelength->setSuffix(QStringLiteral(" nm")); m_wavelength->setValue(248);
    m_dose = new QDoubleSpinBox; m_dose->setRange(0.1,1000); m_dose->setSuffix(QStringLiteral(" mJ/cm²")); m_dose->setValue(25);
    m_maskPattern = new QComboBox;
    m_maskPattern->addItem(QStringLiteral("线 / 空阵列"),static_cast<int>(MaskPattern::LineSpace));
    m_maskPattern->addItem(QStringLiteral("接触孔阵列"),static_cast<int>(MaskPattern::ContactArray));
    m_maskPattern->addItem(QStringLiteral("十字开口"),static_cast<int>(MaskPattern::Cross));
    m_pitch=nmSpin(400,800); m_opening=nmSpin(200,750);
    form->addRow(QStringLiteral("光刻胶"),m_exposureResist); form->addRow(QStringLiteral("光源"),m_source);
    form->addRow(QStringLiteral("波长"),m_wavelength); form->addRow(QStringLiteral("曝光剂量"),m_dose);
    form->addRow(QStringLiteral("掩膜图形"),m_maskPattern); form->addRow(QStringLiteral("节距"),m_pitch); form->addRow(QStringLiteral("开口"),m_opening);
    m_nodeEditors->addWidget(exposure);

    QWidget* etch = editorPage(QStringLiteral("刻蚀"),&form);
    m_etchTarget=new QComboBox; m_etchResist=new QComboBox; m_etchDepth=nmSpin(150,500);
    form->addRow(QStringLiteral("目标材料"),m_etchTarget); form->addRow(QStringLiteral("掩膜光刻胶"),m_etchResist); form->addRow(QStringLiteral("刻蚀深度"),m_etchDepth);
    m_nodeEditors->addWidget(etch);

    connect(m_source,&QComboBox::currentTextChanged,this,[this](const QString& source){
        if(m_loadingNode)return;
        const QMap<QString,double> wavelengths{{"g-line",436},{"i-line",365},{"KrF",248},{"ArF",193},{"EUV",13.5}};
        m_wavelength->setValue(wavelengths.value(source,248));
    });
    return m_nodeEditors;
}

QWidget* MainWindow::buildResultsPage()
{
    auto* page=new QWidget; auto* root=new QVBoxLayout(page); root->setContentsMargins(20,16,20,16);
    auto* header=new QHBoxLayout; auto* back=new QPushButton(QStringLiteral("← 返回工作流")); header->addWidget(back);
    auto* text=new QVBoxLayout; m_snapshotTitle=new QLabel; m_snapshotTitle->setObjectName(QStringLiteral("snapshotTitle"));
    m_snapshotCounter=new QLabel; m_snapshotCounter->setObjectName(QStringLiteral("snapshotCounter")); text->addWidget(m_snapshotTitle);text->addWidget(m_snapshotCounter);
    header->addLayout(text);header->addStretch();auto* rerun=primaryButton(QStringLiteral("重新仿真"));auto* camera=new QPushButton(QStringLiteral("重置视角"));header->addWidget(rerun);header->addWidget(camera);root->addLayout(header);
    m_view=new ProcessView3D;root->addWidget(m_view,1);
    auto* legend=new QWidget;m_legendLayout=new QHBoxLayout(legend);m_legendLayout->setContentsMargins(4,0,4,0);root->addWidget(legend);
    auto* lower=new QSplitter(Qt::Horizontal);auto* timeBox=new QGroupBox(QStringLiteral("工作流快照"));auto* timeLayout=new QVBoxLayout(timeBox);m_timeline=new QListWidget;timeLayout->addWidget(m_timeline);lower->addWidget(timeBox);
    auto* detailsBox=new QGroupBox(QStringLiteral("当前步骤参数与 Mock 指标"));auto* detailsLayout=new QVBoxLayout(detailsBox);m_details=new QTextBrowser;detailsLayout->addWidget(m_details);lower->addWidget(detailsBox);lower->setSizes({430,800});lower->setMinimumHeight(190);root->addWidget(lower);
    connect(back,&QPushButton::clicked,this,[this]{m_pages->setCurrentIndex(0);});connect(rerun,&QPushButton::clicked,this,[this]{simulateWorkflow();});connect(camera,&QPushButton::clicked,m_view,&ProcessView3D::resetCamera);
    connect(m_timeline,&QListWidget::currentRowChanged,this,[this](int row){showSnapshot(row);});return page;
}

void MainWindow::populateDefaultMaterials(){for(const auto& m:m_simulator.materials())addMaterialRow(m);}
void MainWindow::addMaterialRow(const MaterialDefinition& m){int r=m_materialTable->rowCount();m_materialTable->insertRow(r);auto* id=new QTableWidgetItem(QString::number(m.id));id->setFlags(id->flags()&~Qt::ItemIsEditable);m_materialTable->setItem(r,0,id);m_materialTable->setItem(r,1,new QTableWidgetItem(m.name));auto* c=new QTableWidgetItem(m.color.name().toUpper());c->setBackground(m.color);c->setForeground(m.color.lightnessF()>.55?Qt::black:Qt::white);c->setTextAlignment(Qt::AlignCenter);m_materialTable->setItem(r,2,c);}

QVector<MaterialDefinition> MainWindow::readMaterials(QString* error)const{QVector<MaterialDefinition> out;for(int r=0;r<m_materialTable->rowCount();++r){int id=m_materialTable->item(r,0)->text().toInt();QString name=m_materialTable->item(r,1)->text().trimmed();QColor color(m_materialTable->item(r,2)->text());if(id<=0||name.isEmpty()||!color.isValid()){*error=QStringLiteral("材料表第 %1 行无效。").arg(r+1);return{};}out.push_back({id,name,color});}if(out.size()<2){*error=QStringLiteral("至少需要两种材料。");return{};}return out;}

void MainWindow::refreshMaterialCombos(){for(QComboBox* combo:{m_baseMaterial,m_depositMaterial,m_coatMaterial,m_exposureResist,m_etchTarget,m_etchResist}){int old=combo->count()?combo->currentData().toInt():0;combo->clear();for(int r=0;r<m_materialTable->rowCount();++r)combo->addItem(m_materialTable->item(r,1)->text(),m_materialTable->item(r,0)->text().toInt());int index=combo->findData(old);combo->setCurrentIndex(index>=0?index:0);}m_depositMaterial->setCurrentIndex(std::min(1,m_depositMaterial->count()-1));m_coatMaterial->setCurrentIndex(std::min(2,m_coatMaterial->count()-1));m_exposureResist->setCurrentIndex(std::min(2,m_exposureResist->count()-1));m_etchTarget->setCurrentIndex(std::min(1,m_etchTarget->count()-1));m_etchResist->setCurrentIndex(std::min(2,m_etchResist->count()-1));}

void MainWindow::chooseMaterialColor(int row){auto* item=m_materialTable->item(row,2);QColor c=QColorDialog::getColor(QColor(item->text()),this,QStringLiteral("材料颜色"));if(c.isValid()){item->setText(c.name().toUpper());item->setBackground(c);item->setForeground(c.lightnessF()>.55?Qt::black:Qt::white);}}
void MainWindow::addMaterial(){bool ok=false;QString name=QInputDialog::getText(this,QStringLiteral("添加材料"),QStringLiteral("名称："),QLineEdit::Normal,{},&ok).trimmed();if(!ok||name.isEmpty())return;QColor c=QColorDialog::getColor(QColor("#8B7CF6"),this);if(!c.isValid())return;addMaterialRow({m_nextMaterialId++,name,c});refreshMaterialCombos();}
void MainWindow::removeMaterial(){int r=m_materialTable->currentRow();if(r<0)return;if(m_materialTable->rowCount()<=2){showError(QStringLiteral("至少保留两种材料。"));return;}m_materialTable->removeRow(r);refreshMaterialCombos();}

QString MainWindow::stepName(WorkflowStepType t)const{switch(t){case WorkflowStepType::Substrate:return QStringLiteral("设置基底材料");case WorkflowStepType::Deposition:return QStringLiteral("材料沉积");case WorkflowStepType::Coat:return QStringLiteral("涂光刻胶");case WorkflowStepType::Exposure:return QStringLiteral("曝光（光源与掩膜）");case WorkflowStepType::Etch:return QStringLiteral("刻蚀");}return{};}
QVariantMap MainWindow::defaultParameters(WorkflowStepType t)const{QVariantMap p;if(t==WorkflowStepType::Substrate){p["material"]=1;p["thickness"]=300;}else if(t==WorkflowStepType::Deposition){p["material"]=2;p["thickness"]=150;p["strip"]=true;}else if(t==WorkflowStepType::Coat){p["material"]=3;p["thickness"]=200;}else if(t==WorkflowStepType::Exposure){p["resist"]=3;p["source"]="KrF";p["wavelength"]=248.0;p["dose"]=25.0;p["pattern"]=0;p["pitch"]=400;p["opening"]=200;}else{p["target"]=2;p["resist"]=3;p["depth"]=150;}return p;}
void MainWindow::addWorkflowStep(WorkflowStepType type)
{
    m_workflow->addNode(type, stepName(type), defaultParameters(type));
}

void MainWindow::removeWorkflowStep()
{
    m_workflow->deleteSelectedNode();
}

int MainWindow::selectedMaterialId(const QComboBox* c)const{return c->currentData().toInt();}int MainWindow::voxelsFromNm(const QSpinBox* s)const{return std::max(1,qRound(s->value()/ProcessSimulator::VoxelSizeNm));}
void MainWindow::loadSelectedNode(){auto* item=m_workflow->selectedNode();if(!item)return;m_loadingNode=true;auto t=item->stepType();QVariantMap p=item->parameters();m_nodeEditors->setCurrentIndex(static_cast<int>(t));auto setMat=[](QComboBox* c,int id){int i=c->findData(id);if(i>=0)c->setCurrentIndex(i);};if(t==WorkflowStepType::Substrate){setMat(m_baseMaterial,p["material"].toInt());m_baseThickness->setValue(p["thickness"].toInt());}else if(t==WorkflowStepType::Deposition){setMat(m_depositMaterial,p["material"].toInt());m_depositThickness->setValue(p["thickness"].toInt());m_depositStrip->setChecked(p["strip"].toBool());}else if(t==WorkflowStepType::Coat){setMat(m_coatMaterial,p["material"].toInt());m_coatThickness->setValue(p["thickness"].toInt());}else if(t==WorkflowStepType::Exposure){setMat(m_exposureResist,p["resist"].toInt());m_source->setCurrentText(p["source"].toString());m_wavelength->setValue(p["wavelength"].toDouble());m_dose->setValue(p["dose"].toDouble());m_maskPattern->setCurrentIndex(m_maskPattern->findData(p["pattern"]));m_pitch->setValue(p["pitch"].toInt());m_opening->setValue(p["opening"].toInt());}else{setMat(m_etchTarget,p["target"].toInt());setMat(m_etchResist,p["resist"].toInt());m_etchDepth->setValue(p["depth"].toInt());}m_loadingNode=false;}

void MainWindow::saveSelectedNode(){if(m_loadingNode)return;auto* item=m_workflow->selectedNode();if(!item)return;auto t=item->stepType();QVariantMap p;if(t==WorkflowStepType::Substrate){p["material"]=selectedMaterialId(m_baseMaterial);p["thickness"]=m_baseThickness->value();}else if(t==WorkflowStepType::Deposition){p["material"]=selectedMaterialId(m_depositMaterial);p["thickness"]=m_depositThickness->value();p["strip"]=m_depositStrip->isChecked();}else if(t==WorkflowStepType::Coat){p["material"]=selectedMaterialId(m_coatMaterial);p["thickness"]=m_coatThickness->value();}else if(t==WorkflowStepType::Exposure){p["resist"]=selectedMaterialId(m_exposureResist);p["source"]=m_source->currentText();p["wavelength"]=m_wavelength->value();p["dose"]=m_dose->value();p["pattern"]=m_maskPattern->currentData();p["pitch"]=m_pitch->value();p["opening"]=m_opening->value();}else{p["target"]=selectedMaterialId(m_etchTarget);p["resist"]=selectedMaterialId(m_etchResist);p["depth"]=m_etchDepth->value();}item->setParameters(p);}

void MainWindow::openNodeProperties(WorkflowNodeItem* node)
{
    if (!node) return;
    m_workflow->scene()->clearSelection();
    node->setSelected(true);
    loadSelectedNode();

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("%1 · 节点属性").arg(node->title()));
    dialog.setModal(true);
    dialog.resize(560, 470);
    auto* layout = new QVBoxLayout(&dialog);
    m_nodeEditors->setParent(&dialog);
    m_nodeEditors->show();
    layout->addWidget(m_nodeEditors, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() == QDialog::Accepted) saveSelectedNode();

    layout->removeWidget(m_nodeEditors);
    m_nodeEditors->setParent(m_pages->widget(0));
    m_nodeEditors->hide();
    m_workflow->viewport()->update();
}

void MainWindow::simulateWorkflow()
{
    QString error;
    const auto materials = readMaterials(&error);
    if (materials.isEmpty()) { showError(error); return; }
    m_simulator.setMaterials(materials);
    const auto workflowNodes = m_workflow->topologicalOrder(&error);
    if (workflowNodes.isEmpty()) { showError(error); return; }
    m_lastRunLabels.clear();
    for (WorkflowNodeItem* node : workflowNodes) {
        m_lastRunLabels << node->title();
    }

    const QVariantMap base = workflowNodes.first()->parameters();
    const int substrate = base["material"].toInt();
    const int fallback = materials.first().id == substrate ? materials.last().id : materials.first().id;
    if (!m_simulator.reset({substrate, fallback,
                            voxelsFromNmValue(base["thickness"].toInt()), 0}, &error)) {
        showError(error);
        return;
    }

    QHash<WorkflowNodeItem*, Snapshot> outputs;
    QVector<Snapshot> resultSnapshots;
    outputs.insert(workflowNodes.first(), m_simulator.currentSnapshot());
    resultSnapshots.push_back(m_simulator.currentSnapshot());

    auto resistForBranch = [this](WorkflowNodeItem* node) {
        for (WorkflowNodeItem* ancestor = m_workflow->parentOf(node); ancestor;
             ancestor = m_workflow->parentOf(ancestor)) {
            const QVariantMap values = ancestor->parameters();
            if (ancestor->stepType() == WorkflowStepType::Coat)
                return values["material"].toInt();
            if (ancestor->stepType() == WorkflowStepType::Exposure)
                return values["resist"].toInt();
        }
        return 3;
    };

    for (int i = 1; i < workflowNodes.size(); ++i) {
        WorkflowNodeItem* item = workflowNodes[i];
        const auto type = item->stepType();
        const QVariantMap parameters = item->parameters();
        WorkflowNodeItem* parent = m_workflow->parentOf(item);
        ProcessSimulator worker;
        worker.setMaterials(materials);
        worker.startFromSnapshot(outputs.value(parent));
        bool succeeded = false;
        if (type == WorkflowStepType::Deposition) {
            succeeded = worker.applyDeposition(
                {parameters["material"].toInt(), resistForBranch(item),
                 voxelsFromNmValue(parameters["thickness"].toInt()),
                 parameters["strip"].toBool()}, &error);
        } else if (type == WorkflowStepType::Coat) {
            succeeded = worker.applyCoat(
                {parameters["material"].toInt(),
                 voxelsFromNmValue(parameters["thickness"].toInt())}, &error);
        } else if (type == WorkflowStepType::Exposure) {
            succeeded = worker.applyExposure(
                {parameters["resist"].toInt(),
                 static_cast<MaskPattern>(parameters["pattern"].toInt()),
                 voxelsFromNmValue(parameters["pitch"].toInt()),
                 voxelsFromNmValue(parameters["opening"].toInt()),
                 parameters["source"].toString(), parameters["wavelength"].toDouble(),
                 parameters["dose"].toDouble()}, &error);
        } else if (type == WorkflowStepType::Etch) {
            succeeded = worker.applyEtch(
                {parameters["target"].toInt(), parameters["resist"].toInt(),
                 voxelsFromNmValue(parameters["depth"].toInt()), 1}, &error);
        }
        if (!succeeded) {
            showError(QStringLiteral("步骤 %1“%2”失败：\n%3")
                          .arg(i + 1).arg(item->title(), error));
            return;
        }
        outputs.insert(item, worker.currentSnapshot());
        resultSnapshots.push_back(worker.currentSnapshot());
    }
    m_simulator.replaceSnapshots(std::move(resultSnapshots));
    refreshSnapshots();
    m_pages->setCurrentIndex(1);
}

void MainWindow::refreshSnapshots(){m_timeline->blockSignals(true);m_timeline->clear();for(int i=0;i<m_simulator.snapshots().size();++i)m_timeline->addItem(QStringLiteral("%1  %2").arg(i+1,2,10,QChar('0')).arg(i<m_lastRunLabels.size()?m_lastRunLabels[i]:m_simulator.snapshots()[i].title));m_timeline->setCurrentRow(m_timeline->count()-1);m_timeline->blockSignals(false);showSnapshot(m_timeline->count()-1);}
void MainWindow::showSnapshot(int i){if(i<0||i>=m_simulator.snapshots().size())return;const Snapshot& s=m_simulator.snapshots()[i];QString label=i<m_lastRunLabels.size()?m_lastRunLabels[i]:s.title;m_snapshotTitle->setText(QStringLiteral("步骤 %1 · %2").arg(i+1).arg(label));m_snapshotCounter->setText(QStringLiteral("快照 %1 / %2 · 左键旋转 · 滚轮缩放 · 双击复位").arg(i+1).arg(m_simulator.snapshots().size()));m_view->setScene(s,m_simulator.materials());updateLegend(s);QString html=QStringLiteral("<p style='color:#B9C9DB'>%1</p><table width='100%' cellpadding='5'>").arg(s.description.toHtmlEscaped());for(auto it=s.metrics.cbegin();it!=s.metrics.cend();++it)html+=QStringLiteral("<tr><td style='color:#7F94AA'>%1</td><td><b>%2</b></td></tr>").arg(it.key().toHtmlEscaped(),it.value().toHtmlEscaped());m_details->setHtml(html+"</table>");}
void MainWindow::updateLegend(const Snapshot& s){clearLayout(m_legendLayout);auto* head=new QLabel(QStringLiteral("材料图例"));head->setStyleSheet("color:#7F94AA;font-weight:700");m_legendLayout->addWidget(head);for(const auto& m:m_simulator.materials()){int count=s.grid.countMaterial(m.id);if(!count)continue;auto* l=new QLabel(QStringLiteral("  %1 · %2").arg(m.name).arg(count));l->setStyleSheet(QStringLiteral("border-left:12px solid %1;padding-left:6px").arg(m.color.name()));m_legendLayout->addWidget(l);}m_legendLayout->addStretch();}
void MainWindow::showError(const QString& m){QMessageBox::warning(this,QStringLiteral("仿真无法继续"),m);}
