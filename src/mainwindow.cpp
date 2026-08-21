#include "mainwindow.h"
#include "processview3d.h"
#include "snapshotserialization.h"
#include "workflowcanvas.h"

#include <QCheckBox>
#include <QApplication>
#include <QAction>
#include <QButtonGroup>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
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
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QVariantMap>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <array>
#include <functional>

namespace {
constexpr int WelcomePageIndex = 0;
constexpr int WorkflowPageIndex = 1;
constexpr int ResultsPageIndex = 2;

QVector<MaterialDefinition> defaultMaterialDefinitions()
{
    return {
        {1, QStringLiteral("硅 (Si)"), QColor(QStringLiteral("#6885A5"))},
        {2, QStringLiteral("二氧化硅 (SiO₂)"), QColor(QStringLiteral("#65C6D4"))},
        {3, QStringLiteral("正性光刻胶"), QColor(QStringLiteral("#E0A13B"))},
        {4, QStringLiteral("铝 (Al)"), QColor(QStringLiteral("#CCD3DD"))}
    };
}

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
    initializeProcessLibrary();
    buildUi();
    populateDefaultMaterials();
    refreshMaterialCombos();
    updateRecentProjects();
    m_pages->setCurrentIndex(WelcomePageIndex);
}

void MainWindow::prepareDemoWorkflow()
{
    if (!m_hasProject) initializeNewProject(QString());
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

void MainWindow::prepareDemoRulers()
{
    if (!m_view || m_simulator.snapshots().isEmpty()) return;
    const VoxelGrid& grid = m_simulator.snapshots().last().grid;
    const auto surfaceCenter = [&grid](int x, int y) {
        const int z = std::max(0, grid.topOccupiedZ(x, y));
        return QVector3D((x + 0.5f) * ProcessSimulator::VoxelSizeNm,
                         (y + 0.5f) * ProcessSimulator::VoxelSizeNm,
                         (z + 0.5f) * ProcessSimulator::VoxelSizeNm);
    };
    MeasurementRuler horizontal;
    horizontal.name = QStringLiteral("线宽 X");
    horizontal.color = QColor(QStringLiteral("#F5C242"));
    horizontal.enabled = true;
    horizontal.centerNm = surfaceCenter(grid.width() / 3, grid.depth() / 2);
    horizontal.direction = QVector3D(1, 0, 0);
    MeasurementRuler vertical;
    vertical.name = QStringLiteral("线宽 Y");
    vertical.color = QColor(QStringLiteral("#50E3C2"));
    vertical.enabled = true;
    vertical.centerNm = surfaceCenter(grid.width() * 2 / 3, grid.depth() / 2);
    vertical.direction = QVector3D(0, 1, 0);
    m_measurementRulers = {horizontal, vertical};
    m_view->setMeasurementRulers(m_measurementRulers);
    refreshRulerSelector(0);
}

void MainWindow::buildUi()
{
    m_pages = new QStackedWidget(this);
    m_pages->addWidget(buildWelcomePage());
    m_pages->addWidget(buildWorkflowPage());
    m_pages->addWidget(buildResultsPage());
    setCentralWidget(m_pages);
    buildMenus();
    setStyleSheet(QStringLiteral(R"(
      QMainWindow,QWidget{background:#0D1420;color:#DCE7F4;font-family:"Microsoft YaHei UI","Segoe UI";font-size:13px}
      #brand{color:#50E3C2;font-size:21px;font-weight:800;letter-spacing:2px}
      #welcomeTitle{font-size:34px;font-weight:800;color:#F5F8FC;letter-spacing:1px}
      #welcomeSubtitle{font-size:15px;color:#8EA4BB}
      #welcomeCard{background:#111B29;border:1px solid #2B4058;border-radius:14px}
      #recentPath{color:#8296AD}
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

QWidget* MainWindow::buildWelcomePage()
{
    auto* page = new QWidget;
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(60, 42, 60, 42);
    outer->addStretch();

    auto* card = new QFrame;
    card->setObjectName(QStringLiteral("welcomeCard"));
    card->setMaximumWidth(820);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(48, 34, 48, 38);
    layout->setSpacing(14);

    auto* icon = new QLabel;
    icon->setAlignment(Qt::AlignCenter);
    icon->setPixmap(QIcon(QStringLiteral(":/branding/lithopro-icon.png")).pixmap(112, 112));
    layout->addWidget(icon);
    auto* title = new QLabel(QStringLiteral("LithoPro"));
    title->setObjectName(QStringLiteral("welcomeTitle"));
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);
    auto* subtitle = new QLabel(QStringLiteral("光刻工艺工作流与三维材料状态仿真"));
    subtitle->setObjectName(QStringLiteral("welcomeSubtitle"));
    subtitle->setAlignment(Qt::AlignCenter);
    layout->addWidget(subtitle);

    auto* actions = new QHBoxLayout;
    auto* newButton = primaryButton(QStringLiteral("＋ 新建工程"));
    auto* openButton = new QPushButton(QStringLiteral("打开工程…"));
    openButton->setMinimumHeight(38);
    actions->addStretch();
    actions->addWidget(newButton);
    actions->addWidget(openButton);
    actions->addStretch();
    layout->addLayout(actions);

    auto* recentTitle = new QLabel(QStringLiteral("最近打开的工程"));
    recentTitle->setObjectName(QStringLiteral("editorTitle"));
    layout->addWidget(recentTitle);
    m_recentProjects = new QListWidget;
    m_recentProjects->setMinimumHeight(210);
    m_recentProjects->setAlternatingRowColors(false);
    layout->addWidget(m_recentProjects);
    m_openRecentButton = new QPushButton(QStringLiteral("打开所选工程"));
    m_openRecentButton->setEnabled(false);
    layout->addWidget(m_openRecentButton, 0, Qt::AlignRight);

    outer->addWidget(card, 0, Qt::AlignHCenter);
    outer->addStretch();

    const auto openSelected = [this] {
        QListWidgetItem* item = m_recentProjects->currentItem();
        if (!item) return;
        const QString filePath = item->data(Qt::UserRole).toString();
        if (!filePath.isEmpty()) openProjectPath(filePath);
    };
    connect(newButton, &QPushButton::clicked, this, [this] { newProject(); });
    connect(openButton, &QPushButton::clicked, this, [this] { openProject(); });
    connect(m_openRecentButton, &QPushButton::clicked, this, openSelected);
    connect(m_recentProjects, &QListWidget::itemActivated, this,
            [openSelected](QListWidgetItem*) { openSelected(); });
    connect(m_recentProjects, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* current) {
        m_openRecentButton->setEnabled(current
            && !current->data(Qt::UserRole).toString().isEmpty());
    });
    return page;
}

void MainWindow::buildMenus()
{
    QMenu* fileMenu = menuBar()->addMenu(QStringLiteral("文件(&F)"));
    QAction* newAction = fileMenu->addAction(QStringLiteral("新建工程"));
    newAction->setShortcut(QKeySequence::New);
    fileMenu->addSeparator();
    QAction* openAction = fileMenu->addAction(QStringLiteral("打开工程…"));
    openAction->setShortcut(QKeySequence::Open);
    m_saveProjectAction = fileMenu->addAction(QStringLiteral("保存工程"));
    m_saveProjectAction->setShortcut(QKeySequence::Save);
    m_saveProjectAction->setEnabled(false);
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

    QMenu* libraryMenu = menuBar()->addMenu(QStringLiteral("库(&L)"));
    QAction* materialLibraryAction = libraryMenu->addAction(QStringLiteral("材料库…"));
    QAction* resistLibraryAction = libraryMenu->addAction(QStringLiteral("光刻胶库…"));
    libraryMenu->addSeparator();
    QAction* processLibraryAction = libraryMenu->addAction(QStringLiteral("工艺库…"));

    QMenu* helpMenu = menuBar()->addMenu(QStringLiteral("帮助(&H)"));
    QAction* guideAction = helpMenu->addAction(QStringLiteral("操作说明"));
    QAction* aboutAction = helpMenu->addAction(QStringLiteral("关于 LithoPro"));

    connect(newAction, &QAction::triggered, this, [this] { newProject(); });
    connect(openAction, &QAction::triggered, this, [this] { openProject(); });
    connect(m_saveProjectAction, &QAction::triggered, this, [this] { saveProject(); });
    connect(exitAction, &QAction::triggered, qApp, &QApplication::quit);
    connect(selectAllAction, &QAction::triggered, this, [this] {
        m_pages->setCurrentIndex(WorkflowPageIndex);
        m_workflow->selectAllNodes();
    });
    connect(deleteAction, &QAction::triggered, this, [this] {
        m_workflow->deleteSelectedConnection();
        m_workflow->deleteSelectedNode();
    });
    connect(layoutAction, &QAction::triggered, m_workflow, &WorkflowCanvas::autoLayout);
    connect(materialLibraryAction, &QAction::triggered, this,
            [this] { configureMaterialLibrary(false); });
    connect(resistLibraryAction, &QAction::triggered, this,
            [this] { configureMaterialLibrary(true); });
    connect(processLibraryAction, &QAction::triggered, this,
            [this] { configureProcessLibrary(); });
    editMenu->setEnabled(false);
    connect(m_pages, &QStackedWidget::currentChanged, this, [editMenu](int index) {
        editMenu->setEnabled(index == WorkflowPageIndex);
    });
    connect(guideAction, &QAction::triggered, this, [this] {
        QMessageBox::information(this, QStringLiteral("操作说明"),
            QStringLiteral("从左侧拖入工艺节点到工作台；在箭头模式下框选或移动节点。\n"
                           "从输出端口拖到输入端口建立连接。\n"
                           "双击节点或连线设置属性，右击打开操作菜单。\n"
                           "通过“库”菜单分别配置材料、光刻胶和可选工艺。"));
    });
    connect(aboutAction, &QAction::triggered, this, [this] {
        QMessageBox::about(this, QStringLiteral("关于 LithoPro"),
            QStringLiteral("LithoPro\nQt 6 光刻工艺三维闭环原型"));
    });
}

void MainWindow::newProject()
{
    QSettings settings;
    QString initialDirectory = settings.value(QStringLiteral("lastProjectDirectory")).toString();
    if (!QDir(initialDirectory).exists())
        initialDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);

    const QString selectedDirectory = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择新工程文件夹"), initialDirectory,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (selectedDirectory.isEmpty()) return;

    const QDir projectDirectory(selectedDirectory);
    QString projectName = QFileInfo(projectDirectory.absolutePath()).fileName();
    if (projectName.isEmpty()) projectName = QStringLiteral("LithoProProject");
    const QString projectPath = projectDirectory.absoluteFilePath(
        projectName + QStringLiteral(".lithopro.json"));

    if (QFileInfo::exists(projectPath)
        && QMessageBox::question(
            this, QStringLiteral("工程文件已存在"),
            QStringLiteral("所选文件夹中已存在工程文件：\n%1\n\n是否覆盖并新建工程？")
                .arg(QDir::toNativeSeparators(projectPath)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    if (m_hasProject && QMessageBox::question(
            this, QStringLiteral("新建工程"),
            QStringLiteral("当前工程将被关闭。是否继续新建工程？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    settings.setValue(QStringLiteral("lastProjectDirectory"), projectDirectory.absolutePath());
    initializeNewProject(projectPath);

    QString error;
    if (!saveProjectFile(projectPath, &error)) {
        showError(QStringLiteral("无法在所选文件夹中创建工程文件。\n%1").arg(error));
        statusBar()->showMessage(QStringLiteral("新工程尚未写入磁盘"), 5000);
        return;
    }
    addRecentProject(projectPath);
    statusBar()->showMessage(
        QStringLiteral("已新建工程：%1").arg(QDir::toNativeSeparators(projectPath)), 5000);
}

void MainWindow::initializeNewProject(const QString& projectPath)
{
    m_projectPath = projectPath;
    m_hasProject = true;
    m_nextMaterialId = 5;
    m_measurementRulers.clear();
    m_axesVisible = true;
    m_materialOpacity.clear();
    m_regionFilter = {};
    if (m_axesVisibilityButton) {
        m_axesVisibilityButton->setChecked(true);
        m_axesVisibilityButton->setText(QStringLiteral("XYZ 辅助线：可见"));
    }
    if (m_view) m_view->setAxesVisible(true);
    if (m_view) m_view->setMeasurementRulers(m_measurementRulers);
    refreshRulerSelector();
    m_materialTable->setRowCount(0);
    m_resistTable->setRowCount(0);
    const QVector<MaterialDefinition> materials = defaultMaterialDefinitions();
    m_simulator.setMaterials(materials);
    for (const MaterialDefinition& material : materials)
        addMaterialRow(material, material.id == 3);
    refreshRenderControls();
    refreshMaterialCombos();
    m_workflow->clearWorkflow();
    addWorkflowStep(WorkflowStepType::Substrate);
    m_workflow->setInteractionMode(CanvasInteractionMode::Select);
    m_workflow->resetZoom();
    m_workflow->scene()->clearSelection();
    if (!m_workflow->nodesInOrder().isEmpty()) {
        WorkflowNodeItem* substrate = m_workflow->nodesInOrder().first();
        substrate->setSelected(true);
        m_workflow->centerOn(substrate);
    }
    invalidateSimulation();
    if (m_timeline) m_timeline->clear();
    m_pages->setCurrentIndex(WorkflowPageIndex);
    m_saveProjectAction->setEnabled(true);
    setWindowTitle(projectPath.isEmpty()
        ? QStringLiteral("未命名工程 · LithoPro")
        : QStringLiteral("%1 · LithoPro").arg(QFileInfo(projectPath).fileName()));
}

void MainWindow::updateRecentProjects()
{
    if (!m_recentProjects) return;
    QSettings settings;
    const QStringList stored = settings.value(QStringLiteral("recentProjects")).toStringList();
    QStringList valid;
    for (const QString& path : stored) {
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile()) continue;
        const QString absolutePath = info.absoluteFilePath();
        bool duplicate = false;
        for (const QString& existing : valid)
            if (existing.compare(absolutePath, Qt::CaseInsensitive) == 0) duplicate = true;
        if (!duplicate) valid.push_back(absolutePath);
        if (valid.size() == 8) break;
    }
    settings.setValue(QStringLiteral("recentProjects"), valid);

    m_recentProjects->clear();
    if (valid.isEmpty()) {
        auto* empty = new QListWidgetItem(
            QStringLiteral("暂无最近工程\n请点击上方“新建工程”开始搭建工作流"));
        empty->setFlags(Qt::NoItemFlags);
        empty->setForeground(QColor(QStringLiteral("#8296AD")));
        empty->setSizeHint(QSize(0, 58));
        m_recentProjects->addItem(empty);
        m_openRecentButton->setEnabled(false);
        return;
    }
    const QIcon projectIcon(QStringLiteral(":/branding/lithopro-icon.png"));
    for (const QString& path : valid) {
        const QFileInfo info(path);
        auto* item = new QListWidgetItem(
            projectIcon, QStringLiteral("%1\n%2").arg(info.fileName(), QDir::toNativeSeparators(path)));
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
        item->setSizeHint(QSize(0, 58));
        m_recentProjects->addItem(item);
    }
}

void MainWindow::addRecentProject(const QString& filePath)
{
    const QString absolutePath = QFileInfo(filePath).absoluteFilePath();
    QSettings settings;
    QStringList recent = settings.value(QStringLiteral("recentProjects")).toStringList();
    for (auto it = recent.begin(); it != recent.end();) {
        if (it->compare(absolutePath, Qt::CaseInsensitive) == 0) it = recent.erase(it);
        else ++it;
    }
    recent.prepend(absolutePath);
    while (recent.size() > 8) recent.removeLast();
    settings.setValue(QStringLiteral("recentProjects"), recent);
    updateRecentProjects();
}

void MainWindow::saveProject()
{
    if (!m_hasProject) {
        QMessageBox::information(this, QStringLiteral("保存工程"),
                                 QStringLiteral("请先新建或打开一个工程。"));
        return;
    }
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
    addRecentProject(filePath);
    setWindowTitle(QStringLiteral("%1 · LithoPro").arg(QFileInfo(filePath).fileName()));
    statusBar()->showMessage(QStringLiteral("工程已保存：%1").arg(filePath), 5000);
}

void MainWindow::openProject()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开 LithoPro 工程"), QString(),
        QStringLiteral("LithoPro 工程 (*.lithopro.json *.json);;所有文件 (*)"));
    if (filePath.isEmpty()) return;

    openProjectPath(filePath);
}

void MainWindow::openProjectPath(const QString& filePath)
{
    const QString absolutePath = QFileInfo(filePath).absoluteFilePath();
    if (m_hasProject && (m_projectPath.isEmpty()
        || QFileInfo(m_projectPath).absoluteFilePath().compare(absolutePath, Qt::CaseInsensitive) != 0)) {
        if (QMessageBox::question(this, QStringLiteral("打开工程"),
                QStringLiteral("当前工程将被关闭。是否继续打开所选工程？"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    }

    QString error;
    if (!loadProjectFile(absolutePath, &error)) {
        showError(error);
        updateRecentProjects();
        return;
    }
    m_projectPath = absolutePath;
    m_hasProject = true;
    m_saveProjectAction->setEnabled(true);
    addRecentProject(absolutePath);
    setWindowTitle(QStringLiteral("%1 · LithoPro").arg(QFileInfo(absolutePath).fileName()));
    statusBar()->showMessage(QStringLiteral("工程已打开：%1").arg(absolutePath), 5000);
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
    QSet<int> resistIds;
    for (int row = 0; row < m_resistTable->rowCount(); ++row)
        resistIds.insert(m_resistTable->item(row, 0)->text().toInt());
    for (const MaterialDefinition& material : materials) {
        materialArray.append(QJsonObject{
            {QStringLiteral("id"), material.id},
            {QStringLiteral("name"), material.name},
            {QStringLiteral("color"), material.color.name(QColor::HexRgb).toUpper()},
            {QStringLiteral("kind"), resistIds.contains(material.id)
                ? QStringLiteral("resist") : QStringLiteral("material")}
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
        QJsonArray routeArray;
        for (const QPointF& point : connection.manualPoints) {
            routeArray.append(QJsonObject{{QStringLiteral("x"), point.x()},
                                          {QStringLiteral("y"), point.y()}});
        }
        connectionArray.append(QJsonObject{
            {QStringLiteral("source"), nodeIds.value(connection.source)},
            {QStringLiteral("target"), nodeIds.value(connection.target)},
            {QStringLiteral("name"), connection.name},
            {QStringLiteral("route"), routeArray}
        });
    }
    root[QStringLiteral("connections")] = connectionArray;

    QJsonArray rulerArray;
    for (const MeasurementRuler& ruler : m_measurementRulers) {
        rulerArray.append(QJsonObject{
            {QStringLiteral("name"), ruler.name},
            {QStringLiteral("color"), ruler.color.name(QColor::HexRgb).toUpper()},
            {QStringLiteral("enabled"), ruler.enabled},
            {QStringLiteral("centerXNm"), ruler.centerNm.x()},
            {QStringLiteral("centerYNm"), ruler.centerNm.y()},
            {QStringLiteral("centerZNm"), ruler.centerNm.z()},
            {QStringLiteral("directionX"), ruler.direction.x()},
            {QStringLiteral("directionY"), ruler.direction.y()},
            {QStringLiteral("directionZ"), ruler.direction.z()}
        });
    }
    root[QStringLiteral("measurementRulers")] = rulerArray;
    root[QStringLiteral("viewSettings")] = QJsonObject{
        {QStringLiteral("axesVisible"), m_axesVisible}
    };
    QJsonArray materialRenderArray;
    for (auto it = m_materialOpacity.cbegin(); it != m_materialOpacity.cend(); ++it)
        materialRenderArray.append(QJsonObject{{QStringLiteral("materialId"), it.key()},
                                               {QStringLiteral("opacity"), it.value()}});
    root[QStringLiteral("renderSettings")] = QJsonObject{
        {QStringLiteral("materials"), materialRenderArray},
        {QStringLiteral("region"), QJsonObject{
            {QStringLiteral("enabled"), m_regionFilter.enabled},
            {QStringLiteral("minXNm"), m_regionFilter.minX * 50}, {QStringLiteral("maxXNm"), m_regionFilter.maxX * 50},
            {QStringLiteral("minYNm"), m_regionFilter.minY * 50}, {QStringLiteral("maxYNm"), m_regionFilter.maxY * 50},
            {QStringLiteral("minZNm"), m_regionFilter.minZ * 50}, {QStringLiteral("maxZNm"), m_regionFilter.maxZ * 50}
        }}
    };

    if (m_hasValidSimulation && !m_lastRunNodes.isEmpty()
        && m_lastRunNodes.size() == m_simulator.snapshots().size()) {
        QJsonArray simulationNodeIds;
        QJsonArray labels;
        QJsonArray snapshots;
        bool referencesValid = true;
        for (int i = 0; i < m_lastRunNodes.size(); ++i) {
            const QString id = nodeIds.value(m_lastRunNodes[i]);
            if (id.isEmpty()) {
                referencesValid = false;
                break;
            }
            simulationNodeIds.append(id);
            labels.append(i < m_lastRunLabels.size() ? m_lastRunLabels[i]
                                                     : m_lastRunNodes[i]->title());
            snapshots.append(snapshotToJson(m_simulator.snapshots()[i]));
        }
        if (referencesValid) {
            root[QStringLiteral("simulation")] = QJsonObject{
                {QStringLiteral("version"), 1},
                {QStringLiteral("voxelSizeNm"), ProcessSimulator::VoxelSizeNm},
                {QStringLiteral("nodeIds"), simulationNodeIds},
                {QStringLiteral("labels"), labels},
                {QStringLiteral("snapshots"), snapshots}
            };
        }
    }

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
    const bool loadedAxesVisible = root.value(QStringLiteral("viewSettings")).toObject()
        .value(QStringLiteral("axesVisible")).toBool(true);
    QMap<int, double> loadedMaterialOpacity;
    const QJsonObject loadedRenderSettings = root.value(QStringLiteral("renderSettings")).toObject();
    for (const QJsonValue& value : loadedRenderSettings.value(QStringLiteral("materials")).toArray()) {
        const QJsonObject state = value.toObject();
        loadedMaterialOpacity[state.value(QStringLiteral("materialId")).toInt()] =
            std::clamp(state.value(QStringLiteral("opacity")).toDouble(1.0), 0.0, 1.0);
    }
    const QJsonObject loadedRegionObject = loadedRenderSettings.value(QStringLiteral("region")).toObject();
    ProcessView3D::RegionFilter loadedRegion;
    loadedRegion.enabled = loadedRegionObject.value(QStringLiteral("enabled")).toBool(false);
    loadedRegion.minX = loadedRegionObject.value(QStringLiteral("minXNm")).toInt() / 50;
    loadedRegion.maxX = loadedRegionObject.value(QStringLiteral("maxXNm")).toInt() / 50;
    loadedRegion.minY = loadedRegionObject.value(QStringLiteral("minYNm")).toInt() / 50;
    loadedRegion.maxY = loadedRegionObject.value(QStringLiteral("maxYNm")).toInt() / 50;
    loadedRegion.minZ = loadedRegionObject.value(QStringLiteral("minZNm")).toInt() / 50;
    loadedRegion.maxZ = loadedRegionObject.value(QStringLiteral("maxZNm")).toInt() / 50;

    QVector<MeasurementRuler> loadedRulers;
    const auto appendLoadedRuler = [&](const QJsonObject& object, int index) {
        MeasurementRuler ruler;
        ruler.name = object.value(QStringLiteral("name")).toString(
            QStringLiteral("标尺 %1").arg(index + 1)).trimmed();
        ruler.color = QColor(object.value(QStringLiteral("color")).toString(
            QStringLiteral("#F5C242")));
        ruler.enabled = object.value(QStringLiteral("enabled")).toBool(false);
        ruler.centerNm = QVector3D(
            static_cast<float>(object.value(QStringLiteral("centerXNm")).toDouble(800.0)),
            static_cast<float>(object.value(QStringLiteral("centerYNm")).toDouble(600.0)),
            static_cast<float>(object.value(QStringLiteral("centerZNm")).toDouble(300.0)));
        ruler.direction = QVector3D(
            static_cast<float>(object.value(QStringLiteral("directionX")).toDouble(1.0)),
            static_cast<float>(object.value(QStringLiteral("directionY")).toDouble(0.0)),
            static_cast<float>(object.value(QStringLiteral("directionZ")).toDouble(0.0)));
        if (ruler.name.isEmpty() || !ruler.color.isValid()
            || ruler.direction.lengthSquared() < 1.0e-8f) return false;
        ruler.direction.normalize();
        loadedRulers.push_back(ruler);
        return true;
    };
    const QJsonValue rulersValue = root.value(QStringLiteral("measurementRulers"));
    if (rulersValue.isArray()) {
        for (const QJsonValue& value : rulersValue.toArray()) {
            if (!value.isObject() || !appendLoadedRuler(value.toObject(), loadedRulers.size())) {
                if (error) *error = QStringLiteral("工程中包含无效的测量标尺。");
                return false;
            }
        }
    } else if (root.value(QStringLiteral("measurementRuler")).isObject()) {
        // Backward compatibility with projects saved by the single-ruler version.
        if (!appendLoadedRuler(root.value(QStringLiteral("measurementRuler")).toObject(), 0)) {
            if (error) *error = QStringLiteral("工程中的测量标尺无效。");
            return false;
        }
    }

    QVector<MaterialDefinition> materials;
    QSet<int> materialIds;
    QSet<int> resistIds;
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
        const QString kind = object.value(QStringLiteral("kind")).toString();
        if (kind == QStringLiteral("resist") || (kind.isEmpty()
            && (material.id == 3 || material.name.contains(QStringLiteral("光刻胶"))
                || material.name.contains(QStringLiteral("resist"), Qt::CaseInsensitive)))) {
            resistIds.insert(material.id);
        }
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
            || typeValue > static_cast<int>(WorkflowStepType::Planarization)
            || !object.value(QStringLiteral("parameters")).isObject()) {
            if (error) *error = QStringLiteral("工程包含无效或重复的节点定义。");
            return false;
        }
        const auto type = static_cast<WorkflowStepType>(typeValue);
        const QVariantMap parameters = object.value(QStringLiteral("parameters")).toObject().toVariantMap();
        if (type == WorkflowStepType::Substrate) ++substrateCount;
        const int referencedResist = type == WorkflowStepType::Coat
            ? parameters.value("material").toInt()
            : parameters.value("resist").toInt();
        if ((type == WorkflowStepType::Coat || type == WorkflowStepType::Exposure
             || type == WorkflowStepType::Etch) && materialIds.contains(referencedResist)) {
            resistIds.insert(referencedResist);
        }
        nodeIds.insert(id);
        nodeTypes.insert(id, type);
        nodeRecords.push_back({id, type, object.value(QStringLiteral("title")).toString(),
                               parameters,
                               QPointF(object.value(QStringLiteral("x")).toDouble(),
                                       object.value(QStringLiteral("y")).toDouble())});
    }
    if (nodeRecords.isEmpty() || substrateCount != 1) {
        if (error) *error = QStringLiteral("工程必须包含且只能包含一个基底节点。");
        return false;
    }

    struct ConnectionRecord {
        QString source;
        QString target;
        QString name;
        QVector<QPointF> manualPoints;
    };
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
        QVector<QPointF> manualPoints;
        for (const QJsonValue& pointValue : object.value(QStringLiteral("route")).toArray()) {
            const QJsonObject point = pointValue.toObject();
            manualPoints.push_back(QPointF(point.value(QStringLiteral("x")).toDouble(),
                                           point.value(QStringLiteral("y")).toDouble()));
        }
        connectionRecords.push_back({source, target,
                                     object.value(QStringLiteral("name")).toString(),
                                     manualPoints});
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

    bool hasSavedSimulation = false;
    QStringList loadedSimulationNodeIds;
    QStringList loadedSimulationLabels;
    QVector<Snapshot> loadedSnapshots;
    const QJsonValue simulationValue = root.value(QStringLiteral("simulation"));
    if (!simulationValue.isUndefined() && !simulationValue.isNull()) {
        if (!simulationValue.isObject()) {
            if (error) *error = QStringLiteral("工程中的仿真结果格式无效。");
            return false;
        }
        const QJsonObject simulation = simulationValue.toObject();
        const QJsonArray savedNodeIds = simulation.value(QStringLiteral("nodeIds")).toArray();
        const QJsonArray savedLabels = simulation.value(QStringLiteral("labels")).toArray();
        const QJsonArray savedSnapshots = simulation.value(QStringLiteral("snapshots")).toArray();
        if (simulation.value(QStringLiteral("version")).toInt() != 1
            || !qFuzzyCompare(simulation.value(QStringLiteral("voxelSizeNm")).toDouble(),
                              ProcessSimulator::VoxelSizeNm)
            || savedNodeIds.size() != nodeRecords.size()
            || savedLabels.size() != savedNodeIds.size()
            || savedSnapshots.size() != savedNodeIds.size()) {
            if (error) *error = QStringLiteral("工程中的仿真结果版本或步骤数量无效。");
            return false;
        }
        QSet<QString> savedIdSet;
        QHash<QString, int> savedOrder;
        for (int i = 0; i < savedNodeIds.size(); ++i) {
            const QString id = savedNodeIds[i].toString();
            if (!nodeIds.contains(id) || savedIdSet.contains(id)) {
                if (error) *error = QStringLiteral("仿真结果引用了无效或重复的工作流步骤。");
                return false;
            }
            savedIdSet.insert(id);
            savedOrder.insert(id, i);
            loadedSimulationNodeIds.push_back(id);
            loadedSimulationLabels.push_back(savedLabels[i].toString());
            Snapshot snapshot;
            QString snapshotError;
            if (!savedSnapshots[i].isObject()
                || !snapshotFromJson(savedSnapshots[i].toObject(), materialIds,
                                     &snapshot, &snapshotError)) {
                if (error) *error = QStringLiteral("无法恢复仿真结果的第 %1 步：%2")
                    .arg(i + 1).arg(snapshotError);
                return false;
            }
            loadedSnapshots.push_back(std::move(snapshot));
        }
        for (const ConnectionRecord& connection : connectionRecords) {
            if (savedOrder.value(connection.source, -1) >= savedOrder.value(connection.target, -1)) {
                if (error) *error = QStringLiteral("保存的仿真步骤顺序与当前工作流拓扑不一致。");
                return false;
            }
        }
        hasSavedSimulation = true;
    }

    int bulkMaterialCount = 0;
    for (const MaterialDefinition& material : materials)
        if (!resistIds.contains(material.id)) ++bulkMaterialCount;
    if (bulkMaterialCount == 0 || resistIds.isEmpty()) {
        if (error) *error = QStringLiteral("工程必须至少包含一种材料和一种光刻胶。");
        return false;
    }

    m_materialTable->setRowCount(0);
    m_resistTable->setRowCount(0);
    m_nextMaterialId = 1;
    for (const MaterialDefinition& material : materials) {
        addMaterialRow(material, resistIds.contains(material.id));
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
                                      &connectionError, record.name, record.manualPoints)) {
            if (error) *error = QStringLiteral("恢复连接失败：%1").arg(connectionError);
            return false;
        }
    }
    m_workflow->setInteractionMode(CanvasInteractionMode::Select);
    if (substrate) substrate->setSelected(true);
    m_workflow->resetZoom();
    m_workflow->centerOn(m_workflow->scene()->itemsBoundingRect().center());
    m_measurementRulers = loadedRulers;
    m_axesVisible = loadedAxesVisible;
    m_materialOpacity = loadedMaterialOpacity;
    m_regionFilter = loadedRegion;
    if (m_axesVisibilityButton) {
        m_axesVisibilityButton->blockSignals(true);
        m_axesVisibilityButton->setChecked(m_axesVisible);
        m_axesVisibilityButton->setText(m_axesVisible ? QStringLiteral("XYZ 辅助线：可见")
                                                     : QStringLiteral("XYZ 辅助线：不可见"));
        m_axesVisibilityButton->blockSignals(false);
    }
    if (m_view) m_view->setAxesVisible(m_axesVisible);
    refreshRenderControls();
    if (m_view) m_view->setMeasurementRulers(m_measurementRulers);
    refreshRulerSelector();
    if (hasSavedSimulation) {
        m_simulator.setMaterials(materials);
        m_simulator.replaceSnapshots(std::move(loadedSnapshots));
        m_lastRunNodes.clear();
        for (const QString& id : loadedSimulationNodeIds)
            m_lastRunNodes.push_back(loadedNodes.value(id));
        m_lastRunLabels = loadedSimulationLabels;
        m_hasValidSimulation = true;
        refreshSnapshots();
        refreshWorkflowSequence();
    } else {
        invalidateSimulation();
        if (m_timeline) m_timeline->clear();
    }
    m_pages->setCurrentIndex(WorkflowPageIndex);
    return true;
}

QWidget* MainWindow::buildWorkflowPage()
{
    auto* page = new QWidget;
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(22, 12, 22, 18);

    auto* splitter = new QSplitter(Qt::Horizontal);
    root->addWidget(splitter, 1);

    const auto createLibraryTable = [page](const QString& nameHeader) {
        auto* table = new QTableWidget(0, 3, page);
        table->setHorizontalHeaderLabels(
            {QStringLiteral("ID"), nameHeader, QStringLiteral("颜色")});
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        table->verticalHeader()->hide();
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->hide();
        return table;
    };
    m_materialTable = createLibraryTable(QStringLiteral("材料"));
    m_resistTable = createLibraryTable(QStringLiteral("光刻胶"));

    auto* library = new QWidget;
    auto* libraryLayout = new QVBoxLayout(library);
    auto* palette = new QGroupBox(QStringLiteral("可选工艺（拖到右侧工作台）"));
    auto* paletteLayout = new QVBoxLayout(palette);
    m_processPalette = new ProcessPaletteList;
    m_processPalette->setMinimumHeight(310);
    m_processPalette->processTitle = [this](WorkflowStepType type) { return stepName(type); };
    refreshProcessPalette();
    paletteLayout->addWidget(m_processPalette);
    auto* dragHint = new QLabel(QStringLiteral("拖动工艺方块到工作台；从输出端口拖到下游输入端口建立连接。单击选择，双击设置属性，右击打开操作菜单。"));
    dragHint->setObjectName(QStringLiteral("hint"));
    dragHint->setWordWrap(true);
    paletteLayout->addWidget(dragHint);
    libraryLayout->addWidget(palette, 1);
    auto* libraryHint = new QLabel(QStringLiteral("材料、光刻胶和可选工艺请通过菜单栏“库”分别配置。"));
    libraryHint->setObjectName(QStringLiteral("hint"));
    libraryHint->setWordWrap(true);
    libraryLayout->addWidget(libraryHint);
    splitter->addWidget(library);

    auto* workArea = new QWidget;
    auto* workLayout = new QVBoxLayout(workArea);
    auto* canvasHeader = new QHBoxLayout;
    auto* flowLabel = new QLabel(QStringLiteral("工作台"));
    flowLabel->setObjectName(QStringLiteral("editorTitle"));
    canvasHeader->addWidget(flowLabel);
    canvasHeader->addStretch();
    auto* panButton = new QPushButton;
    panButton->setIcon(canvasToolIcon(CanvasToolIcon::Hand));
    panButton->setIconSize(QSize(24, 24));
    panButton->setFixedSize(40, 40);
    panButton->setAccessibleName(QStringLiteral("手形工具"));
    panButton->setCheckable(true);
    panButton->setToolTip(QStringLiteral("手形工具：拖动工作台"));
    auto* selectButton = new QPushButton;
    selectButton->setIcon(canvasToolIcon(CanvasToolIcon::Select));
    selectButton->setIconSize(QSize(24, 24));
    selectButton->setFixedSize(40, 40);
    selectButton->setAccessibleName(QStringLiteral("选择工具"));
    selectButton->setCheckable(true);
    selectButton->setChecked(true);
    selectButton->setToolTip(QStringLiteral("选择工具：在工作台选择、框选和移动节点"));
    auto* interactionGroup = new QButtonGroup(page);
    interactionGroup->setExclusive(true);
    interactionGroup->addButton(panButton);
    interactionGroup->addButton(selectButton);
    auto* zoomOutButton = new QPushButton(QStringLiteral("－"));
    zoomOutButton->setToolTip(QStringLiteral("缩小工作台（也可 Ctrl+滚轮）"));
    auto* resetZoomButton = new QPushButton(QStringLiteral("100%"));
    resetZoomButton->setToolTip(QStringLiteral("恢复 100% 缩放"));
    auto* zoomInButton = new QPushButton(QStringLiteral("＋"));
    zoomInButton->setToolTip(QStringLiteral("放大工作台（也可 Ctrl+滚轮）"));
    auto* layoutButton = new QPushButton(QStringLiteral("自动排列"));
    auto* simulate = primaryButton(QStringLiteral("▶ 开始仿真"));
    simulate->setObjectName(QStringLiteral("simulate"));
    simulate->setToolTip(QStringLiteral("按照当前拓扑连接顺序开始仿真"));
    canvasHeader->addWidget(panButton);
    canvasHeader->addWidget(selectButton);
    canvasHeader->addWidget(zoomOutButton);
    canvasHeader->addWidget(resetZoomButton);
    canvasHeader->addWidget(zoomInButton);
    canvasHeader->addWidget(layoutButton);
    canvasHeader->addSpacing(6);
    canvasHeader->addWidget(simulate);
    workLayout->addLayout(canvasHeader);

    auto* sequenceBox = new QGroupBox(QStringLiteral("当前工作流完整顺序（点击步骤查看晶圆结构）"));
    auto* sequenceBoxLayout = new QVBoxLayout(sequenceBox);
    auto* sequenceScroll = new QScrollArea;
    sequenceScroll->setWidgetResizable(true);
    sequenceScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    sequenceScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sequenceScroll->setFrameShape(QFrame::NoFrame);
    sequenceScroll->setFixedHeight(82);
    auto* sequenceContent = new QWidget;
    m_workflowSequenceLayout = new QHBoxLayout(sequenceContent);
    m_workflowSequenceLayout->setContentsMargins(4, 2, 4, 2);
    m_workflowSequenceLayout->setSpacing(8);
    sequenceScroll->setWidget(sequenceContent);
    sequenceBoxLayout->addWidget(sequenceScroll);
    workLayout->addWidget(sequenceBox);

    m_workflow = new WorkflowCanvas;
    m_workflow->defaultParameters = [this](WorkflowStepType type) { return defaultParameters(type); };
    m_workflow->nodeTitle = [this](WorkflowStepType type) { return stepName(type); };
    m_workflow->nodePropertiesRequested = [this](WorkflowNodeItem* node) {
        openNodeProperties(node);
    };
    m_workflow->workflowChanged = [this] {
        invalidateSimulation();
    };
    m_processPalette->processReleased = [this](WorkflowStepType type, const QPoint& globalPosition) {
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
    splitter->addWidget(workArea);
    splitter->setSizes({330, 1050});

    connect(m_processPalette,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem* item){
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
    refreshWorkflowSequence();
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
    m_resistSidewallAngle = new QDoubleSpinBox; m_resistSidewallAngle->setRange(60,89.5); m_resistSidewallAngle->setSingleStep(0.5); m_resistSidewallAngle->setSuffix(QStringLiteral("°")); m_resistSidewallAngle->setValue(85);
    m_resistEdgeRoughness = new QDoubleSpinBox; m_resistEdgeRoughness->setRange(0,100); m_resistEdgeRoughness->setSingleStep(5); m_resistEdgeRoughness->setSuffix(QStringLiteral(" nm")); m_resistEdgeRoughness->setValue(25);
    m_maskPattern = new QComboBox;
    m_maskPattern->addItem(QStringLiteral("线 / 空阵列"),static_cast<int>(MaskPattern::LineSpace));
    m_maskPattern->addItem(QStringLiteral("接触孔阵列"),static_cast<int>(MaskPattern::ContactArray));
    m_maskPattern->addItem(QStringLiteral("十字开口"),static_cast<int>(MaskPattern::Cross));
    m_pitch=nmSpin(400,800); m_opening=nmSpin(200,750);
    form->addRow(QStringLiteral("光刻胶"),m_exposureResist); form->addRow(QStringLiteral("光源"),m_source);
    form->addRow(QStringLiteral("波长"),m_wavelength); form->addRow(QStringLiteral("曝光剂量"),m_dose);
    form->addRow(QStringLiteral("胶侧壁角"),m_resistSidewallAngle); form->addRow(QStringLiteral("线边粗糙度"),m_resistEdgeRoughness);
    form->addRow(QStringLiteral("掩膜图形"),m_maskPattern); form->addRow(QStringLiteral("节距"),m_pitch); form->addRow(QStringLiteral("开口"),m_opening);
    m_nodeEditors->addWidget(exposure);

    QWidget* etch = editorPage(QStringLiteral("刻蚀"),&form);
    m_etchTarget=new QComboBox; m_etchResist=new QComboBox; m_etchDepth=nmSpin(150,500);
    m_etchSidewallAngle = new QDoubleSpinBox; m_etchSidewallAngle->setRange(60,89.5); m_etchSidewallAngle->setSingleStep(0.5); m_etchSidewallAngle->setSuffix(QStringLiteral("°")); m_etchSidewallAngle->setValue(82);
    m_etchDepthNonuniformity = new QDoubleSpinBox; m_etchDepthNonuniformity->setRange(0,30); m_etchDepthNonuniformity->setSingleStep(1); m_etchDepthNonuniformity->setSuffix(QStringLiteral(" %")); m_etchDepthNonuniformity->setValue(8);
    m_etchSidewallRoughness = new QDoubleSpinBox; m_etchSidewallRoughness->setRange(0,100); m_etchSidewallRoughness->setSingleStep(5); m_etchSidewallRoughness->setSuffix(QStringLiteral(" nm")); m_etchSidewallRoughness->setValue(25);
    form->addRow(QStringLiteral("目标材料"),m_etchTarget); form->addRow(QStringLiteral("掩膜光刻胶"),m_etchResist); form->addRow(QStringLiteral("刻蚀深度"),m_etchDepth);
    form->addRow(QStringLiteral("刻蚀侧壁角"),m_etchSidewallAngle); form->addRow(QStringLiteral("深度非均匀性"),m_etchDepthNonuniformity); form->addRow(QStringLiteral("侧壁粗糙度"),m_etchSidewallRoughness);
    m_nodeEditors->addWidget(etch);

    QWidget* planarization = editorPage(QStringLiteral("平坦化"),&form);
    m_planarizationOverPolish = new QSpinBox;
    m_planarizationOverPolish->setRange(0, 500);
    m_planarizationOverPolish->setSingleStep(50);
    m_planarizationOverPolish->setSuffix(QStringLiteral(" nm"));
    m_planarizationOverPolish->setSpecialValueText(QStringLiteral("0 nm（不过抛）"));
    auto* planarizationHint = new QLabel(
        QStringLiteral("自动以当前最低顶面为停止面，将高出的材料磨平；过抛深度用于找平后继续均匀去除。"));
    planarizationHint->setObjectName(QStringLiteral("hint"));
    planarizationHint->setWordWrap(true);
    form->addRow(QStringLiteral("过抛深度"), m_planarizationOverPolish);
    form->addRow(QString(), planarizationHint);
    m_nodeEditors->addWidget(planarization);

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
    header->addLayout(text);header->addStretch();m_axesVisibilityButton=new QPushButton(QStringLiteral("XYZ 辅助线：可见"));m_axesVisibilityButton->setCheckable(true);m_axesVisibilityButton->setChecked(m_axesVisible);auto* rerun=primaryButton(QStringLiteral("重新仿真"));auto* ruler=new QPushButton(QStringLiteral("设置测量标尺…"));auto* camera=new QPushButton(QStringLiteral("重置视角"));header->addWidget(m_axesVisibilityButton);header->addWidget(rerun);header->addWidget(ruler);header->addWidget(camera);root->addLayout(header);
    m_view=new ProcessView3D;m_view->setAxesVisible(m_axesVisible);m_view->setMeasurementRulers(m_measurementRulers);root->addWidget(m_view,1);
    auto* renderBox = new QWidget;
    auto* renderLayout = new QHBoxLayout(renderBox);
    renderLayout->setContentsMargins(8, 6, 8, 6);
    renderLayout->setSpacing(0);
    auto* renderSplitter = new QSplitter(Qt::Horizontal);
    renderSplitter->setChildrenCollapsible(false);
    renderSplitter->setHandleWidth(6);
    renderLayout->addWidget(renderSplitter);
    m_renderMaterialTable = new QTableWidget;
    m_renderMaterialTable->setColumnCount(3);
    m_renderMaterialTable->setHorizontalHeaderLabels({QStringLiteral("材料"), QStringLiteral("显示"), QStringLiteral("透明度")});
    m_renderMaterialTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_renderMaterialTable->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
    m_renderMaterialTable->setColumnWidth(0, 360);
    m_renderMaterialTable->setColumnWidth(1, 120);
    m_renderMaterialTable->setColumnWidth(2, 120);
    m_renderMaterialTable->horizontalHeader()->setFixedHeight(26);
    m_renderMaterialTable->verticalHeader()->setVisible(false);
    m_renderMaterialTable->verticalHeader()->setDefaultSectionSize(25);
    m_renderMaterialTable->setMaximumHeight(138);
    renderSplitter->addWidget(m_renderMaterialTable);
    auto* regionWidget = new QWidget;
    auto* regionForm = new QFormLayout(regionWidget);
    regionForm->setContentsMargins(4, 0, 4, 0);
    regionForm->setHorizontalSpacing(8);
    regionForm->setVerticalSpacing(3);
    m_regionEnabled = new QCheckBox(QStringLiteral("区域过滤已启用"));
    m_regionEnabled->setToolTip(QStringLiteral("点击“确认区域”会自动启用；取消勾选会立即恢复完整结构"));
    const auto makeRegionSpin = [] { auto* s = new QSpinBox; s->setRange(0, 50000); s->setSingleStep(50); s->setSuffix(QStringLiteral(" nm")); s->setMinimumWidth(112); s->setFixedHeight(27); return s; };
    m_regionMinX=makeRegionSpin();m_regionMaxX=makeRegionSpin();m_regionMinY=makeRegionSpin();m_regionMaxY=makeRegionSpin();m_regionMinZ=makeRegionSpin();m_regionMaxZ=makeRegionSpin();
    auto* xRow=new QWidget;auto* xLayout=new QHBoxLayout(xRow);xLayout->setContentsMargins(0,0,0,0);xLayout->addWidget(m_regionMinX);xLayout->addWidget(m_regionMaxX);
    auto* yRow=new QWidget;auto* yLayout=new QHBoxLayout(yRow);yLayout->setContentsMargins(0,0,0,0);yLayout->addWidget(m_regionMinY);yLayout->addWidget(m_regionMaxY);
    auto* zRow=new QWidget;auto* zLayout=new QHBoxLayout(zRow);zLayout->setContentsMargins(0,0,0,0);zLayout->addWidget(m_regionMinZ);zLayout->addWidget(m_regionMaxZ);
    auto* confirmRegion = new QPushButton(QStringLiteral("确认区域（仅显示范围内）"));
    confirmRegion->setFixedHeight(28);
    regionForm->addRow(m_regionEnabled);regionForm->addRow(QStringLiteral("X 最小 / 最大"),xRow);regionForm->addRow(QStringLiteral("Y 最小 / 最大"),yRow);regionForm->addRow(QStringLiteral("Z 最小 / 最大"),zRow);regionForm->addRow(QString(),confirmRegion);
    renderSplitter->addWidget(regionWidget);
    renderSplitter->setStretchFactor(0, 3);
    renderSplitter->setStretchFactor(1, 2);
    renderSplitter->setSizes({600, 400});
    const auto normalizeMaterialColumns = [this] {
        if (!m_renderMaterialTable || m_renderMaterialTable->property("normalizingColumns").toBool()) return;
        const int available = m_renderMaterialTable->viewport()->width();
        const int total = m_renderMaterialTable->columnWidth(0)
            + m_renderMaterialTable->columnWidth(1) + m_renderMaterialTable->columnWidth(2);
        if (available <= 3 || total <= 0) return;
        m_renderMaterialTable->setProperty("normalizingColumns", true);
        const int first = std::max(1, qRound(available * m_renderMaterialTable->columnWidth(0) / static_cast<double>(total)));
        const int second = std::max(1, qRound(available * m_renderMaterialTable->columnWidth(1) / static_cast<double>(total)));
        m_renderMaterialTable->setColumnWidth(0, first);
        m_renderMaterialTable->setColumnWidth(1, second);
        m_renderMaterialTable->setColumnWidth(2, std::max(1, available - first - second));
        m_renderMaterialTable->setProperty("normalizingColumns", false);
    };
    connect(renderSplitter, &QSplitter::splitterMoved, this, [normalizeMaterialColumns](int, int) {
        QTimer::singleShot(0, normalizeMaterialColumns);
    });
    connect(m_renderMaterialTable->horizontalHeader(), &QHeaderView::sectionResized,
            this, [normalizeMaterialColumns](int, int, int) {
        QTimer::singleShot(0, normalizeMaterialColumns);
    });
    auto* measurementBar = new QWidget;
    auto* measurementLayout = new QHBoxLayout(measurementBar);
    measurementLayout->setContentsMargins(0, 0, 0, 0);
    m_measurementLabel=new QLabel(QStringLiteral("测量标尺：尚未创建"));
    m_measurementLabel->setStyleSheet(QStringLiteral("color:#F5C767;background:#181B20;border:1px solid #6A5424;border-radius:5px;padding:7px 10px;font-weight:700"));
    m_rulerSelector = new QComboBox;
    m_rulerSelector->setMinimumWidth(150);
    m_rulerVisibilityButton = new QPushButton(QStringLiteral("当前标尺：可见"));
    m_rulerVisibilityButton->setCheckable(true);
    m_pickRulerCenterButton = new QPushButton(QStringLiteral("在 3D 中点选中心"));
    measurementLayout->addWidget(m_measurementLabel, 1);
    measurementLayout->addWidget(m_rulerSelector);
    measurementLayout->addWidget(m_rulerVisibilityButton);
    measurementLayout->addWidget(m_pickRulerCenterButton);
    root->addWidget(measurementBar);
    auto* legend=new QWidget;m_legendLayout=new QHBoxLayout(legend);m_legendLayout->setContentsMargins(4,0,4,0);root->addWidget(legend);
    auto* resultTabs = new QTabWidget;
    resultTabs->setObjectName(QStringLiteral("resultTabs"));
    auto* workflowResultTab = new QWidget;
    auto* workflowResultLayout = new QVBoxLayout(workflowResultTab);
    workflowResultLayout->setContentsMargins(0, 0, 0, 0);
    auto* workflowSplitter = new QSplitter(Qt::Horizontal);
    auto* timeBox=new QWidget;auto* timeLayout=new QVBoxLayout(timeBox);timeLayout->setContentsMargins(8,8,8,8);m_timeline=new QListWidget;timeLayout->addWidget(m_timeline);
    workflowSplitter->addWidget(timeBox);
    auto* detailsBox=new QGroupBox(QStringLiteral("当前步骤参数与 Mock 指标"));auto* detailsLayout=new QVBoxLayout(detailsBox);m_details=new QTextBrowser;detailsLayout->addWidget(m_details);workflowSplitter->addWidget(detailsBox);
    workflowSplitter->setSizes({430,1200});
    workflowResultLayout->addWidget(workflowSplitter);
    resultTabs->addTab(workflowResultTab, QStringLiteral("工作流快照与步骤参数"));
    resultTabs->addTab(renderBox, QStringLiteral("结构显示控制"));
    connect(resultTabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index != 1 || !m_renderMaterialTable
            || m_renderMaterialTable->property("ratioInitialized").toBool()) return;
        const int width = std::max(10, m_renderMaterialTable->viewport()->width());
        m_renderMaterialTable->setColumnWidth(0, width * 6 / 10);
        m_renderMaterialTable->setColumnWidth(1, width * 2 / 10);
        m_renderMaterialTable->setColumnWidth(2, width - width * 8 / 10);
        m_renderMaterialTable->setProperty("ratioInitialized", true);
    });
    resultTabs->setMinimumHeight(190);
    root->addWidget(resultTabs);
    connect(back,&QPushButton::clicked,this,[this]{m_pages->setCurrentIndex(WorkflowPageIndex);});connect(m_axesVisibilityButton,&QPushButton::toggled,this,[this](bool visible){toggleAxesVisibility(visible);});connect(rerun,&QPushButton::clicked,this,[this]{simulateWorkflow();});connect(ruler,&QPushButton::clicked,this,[this]{configureMeasurementRuler();});connect(camera,&QPushButton::clicked,m_view,&ProcessView3D::resetCamera);
    connect(m_rulerSelector, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]{ updateRulerVisibilityButton(); updateMeasurementReadout(); });
    connect(m_rulerVisibilityButton,&QPushButton::toggled,this,[this](bool visible){toggleSelectedRulerVisibility(visible);});
    connect(m_pickRulerCenterButton,&QPushButton::clicked,this,[this]{startMeasurementPlacement();});
    connect(m_renderMaterialTable,&QTableWidget::cellChanged,this,[this]{applyMaterialRendering();});
    connect(confirmRegion,&QPushButton::clicked,this,[this]{confirmRegionFilter();});
    connect(m_regionEnabled,&QCheckBox::toggled,this,[this](bool enabled){
        if (enabled || !m_regionFilter.enabled) return;
        m_regionFilter.enabled = false;
        if (m_view) m_view->setRegionFilter(m_regionFilter);
        statusBar()->showMessage(QStringLiteral("已关闭区域过滤，恢复完整结构"), 3000);
    });
    m_view->rulerCenterPicked = [this](int index, const QVector3D& centerNm) { setRulerCenterFrom3D(index, centerNm); };
    m_view->rulerPlacementEnded = [this] {
        if (m_pickRulerCenterButton)
            m_pickRulerCenterButton->setText(QStringLiteral("在 3D 中点选中心"));
        statusBar()->clearMessage();
    };
    refreshRulerSelector();
    refreshRenderControls();
    connect(m_timeline,&QListWidget::currentRowChanged,this,[this](int row){showSnapshot(row);});return page;
}

void MainWindow::initializeProcessLibrary()
{
    const std::array<std::pair<WorkflowStepType, QString>, 5> defaults{{
        {WorkflowStepType::Deposition, QStringLiteral("材料沉积")},
        {WorkflowStepType::Coat, QStringLiteral("涂光刻胶")},
        {WorkflowStepType::Exposure, QStringLiteral("曝光（光源与掩膜）")},
        {WorkflowStepType::Etch, QStringLiteral("刻蚀")},
        {WorkflowStepType::Planarization, QStringLiteral("平坦化")}
    }};
    QSettings settings;
    for (const auto& [type, defaultName] : defaults) {
        const int id = static_cast<int>(type);
        const QString prefix = QStringLiteral("processLibrary/%1/").arg(id);
        QString name = settings.value(prefix + QStringLiteral("name"), defaultName).toString().trimmed();
        if (name.isEmpty()) name = defaultName;
        m_processNames[id] = name;
        if (settings.value(prefix + QStringLiteral("enabled"), true).toBool())
            m_enabledProcessTypes.insert(id);
    }
    if (m_enabledProcessTypes.isEmpty()) {
        for (const auto& [type, name] : defaults) {
            Q_UNUSED(name)
            m_enabledProcessTypes.insert(static_cast<int>(type));
        }
    }
}

void MainWindow::refreshProcessPalette()
{
    if (!m_processPalette) return;
    m_processPalette->clear();
    const std::array<WorkflowStepType, 5> types{
        WorkflowStepType::Deposition, WorkflowStepType::Coat, WorkflowStepType::Exposure,
        WorkflowStepType::Etch, WorkflowStepType::Planarization};
    for (WorkflowStepType type : types) {
        const int id = static_cast<int>(type);
        if (!m_enabledProcessTypes.contains(id)) continue;
        m_processPalette->addProcess(type, stepName(type));
    }
}

void MainWindow::configureProcessLibrary()
{
    const std::array<WorkflowStepType, 5> types{
        WorkflowStepType::Deposition, WorkflowStepType::Coat, WorkflowStepType::Exposure,
        WorkflowStepType::Etch, WorkflowStepType::Planarization};
    const std::array<QString, 5> defaults{
        QStringLiteral("材料沉积"), QStringLiteral("涂光刻胶"),
        QStringLiteral("曝光（光源与掩膜）"), QStringLiteral("刻蚀"),
        QStringLiteral("平坦化")};

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("配置工艺库"));
    dialog.resize(560, 440);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(QStringLiteral("启用的工艺会显示在工作台左侧；修改名称只影响之后新建的节点。"));
    hint->setObjectName(QStringLiteral("hint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* table = new QTableWidget(static_cast<int>(types.size()), 2, &dialog);
    table->setHorizontalHeaderLabels({QStringLiteral("启用"), QStringLiteral("工艺名称")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    for (int row = 0; row < static_cast<int>(types.size()); ++row) {
        const int id = static_cast<int>(types[row]);
        auto* enabled = new QTableWidgetItem;
        enabled->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        enabled->setCheckState(m_enabledProcessTypes.contains(id) ? Qt::Checked : Qt::Unchecked);
        enabled->setTextAlignment(Qt::AlignCenter);
        table->setItem(row, 0, enabled);
        table->setItem(row, 1, new QTableWidgetItem(m_processNames.value(id, defaults[row])));
    }
    layout->addWidget(table, 1);
    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::RestoreDefaults | QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked,
            &dialog, [table, &defaults] {
        for (int row = 0; row < static_cast<int>(defaults.size()); ++row) {
            table->item(row, 0)->setCheckState(Qt::Checked);
            table->item(row, 1)->setText(defaults[row]);
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [this, table, &dialog, &types] {
        QSet<int> enabledTypes;
        QMap<int, QString> names;
        for (int row = 0; row < static_cast<int>(types.size()); ++row) {
            const QString name = table->item(row, 1)->text().trimmed();
            if (name.isEmpty()) {
                QMessageBox::warning(&dialog, QStringLiteral("工艺库"),
                                     QStringLiteral("工艺名称不能为空。"));
                return;
            }
            const int id = static_cast<int>(types[row]);
            names[id] = name;
            if (table->item(row, 0)->checkState() == Qt::Checked) enabledTypes.insert(id);
        }
        if (enabledTypes.isEmpty()) {
            QMessageBox::warning(&dialog, QStringLiteral("工艺库"),
                                 QStringLiteral("至少需要启用一种工艺。"));
            return;
        }
        m_processNames = names;
        m_enabledProcessTypes = enabledTypes;
        QSettings settings;
        for (WorkflowStepType type : types) {
            const int id = static_cast<int>(type);
            const QString prefix = QStringLiteral("processLibrary/%1/").arg(id);
            settings.setValue(prefix + QStringLiteral("name"), m_processNames.value(id));
            settings.setValue(prefix + QStringLiteral("enabled"),
                              m_enabledProcessTypes.contains(id));
        }
        refreshProcessPalette();
        dialog.accept();
        statusBar()->showMessage(QStringLiteral("工艺库配置已更新"), 3000);
    });
    dialog.exec();
}

void MainWindow::configureMaterialLibrary(bool resistLibrary)
{
    if (!m_hasProject) {
        QMessageBox::information(this, QStringLiteral("配置库"),
                                 QStringLiteral("请先新建或打开一个工程。"));
        return;
    }
    QTableWidget* source = resistLibrary ? m_resistTable : m_materialTable;
    const QString libraryName = resistLibrary ? QStringLiteral("光刻胶库") : QStringLiteral("材料库");

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("配置%1").arg(libraryName));
    dialog.resize(680, 500);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(resistLibrary
        ? QStringLiteral("光刻胶仅用于涂胶、曝光和刻蚀掩膜参数。")
        : QStringLiteral("材料用于基底、沉积和刻蚀目标，不与光刻胶混用。"));
    hint->setObjectName(QStringLiteral("hint"));
    layout->addWidget(hint);
    auto* table = new QTableWidget(0, 3, &dialog);
    table->setHorizontalHeaderLabels(
        {QStringLiteral("ID"), resistLibrary ? QStringLiteral("光刻胶") : QStringLiteral("材料"),
         QStringLiteral("颜色")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);

    const auto appendRow = [table](int id, const QString& name, const QColor& color) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto* idItem = new QTableWidgetItem(QString::number(id));
        idItem->setFlags(idItem->flags() & ~Qt::ItemIsEditable);
        table->setItem(row, 0, idItem);
        table->setItem(row, 1, new QTableWidgetItem(name));
        auto* colorItem = new QTableWidgetItem(color.name().toUpper());
        colorItem->setBackground(color);
        colorItem->setForeground(color.lightnessF() > .55 ? Qt::black : Qt::white);
        colorItem->setTextAlignment(Qt::AlignCenter);
        table->setItem(row, 2, colorItem);
    };
    for (int row = 0; row < source->rowCount(); ++row) {
        appendRow(source->item(row, 0)->text().toInt(), source->item(row, 1)->text(),
                  QColor(source->item(row, 2)->text()));
    }
    layout->addWidget(table, 1);
    auto* rowButtons = new QHBoxLayout;
    auto* addButton = new QPushButton(
        resistLibrary ? QStringLiteral("＋ 光刻胶") : QStringLiteral("＋ 材料"));
    auto* removeButton = new QPushButton(QStringLiteral("－ 删除"));
    rowButtons->addWidget(addButton);
    rowButtons->addWidget(removeButton);
    rowButtons->addStretch();
    layout->addLayout(rowButtons);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);

    connect(table, &QTableWidget::cellDoubleClicked, &dialog,
            [table, &dialog, libraryName](int row, int column) {
        if (column != 2) return;
        QTableWidgetItem* item = table->item(row, 2);
        const QColor color = QColorDialog::getColor(
            QColor(item->text()), &dialog, QStringLiteral("%1颜色").arg(libraryName));
        if (!color.isValid()) return;
        item->setText(color.name().toUpper());
        item->setBackground(color);
        item->setForeground(color.lightnessF() > .55 ? Qt::black : Qt::white);
    });
    connect(addButton, &QPushButton::clicked, &dialog,
            [this, &dialog, appendRow, resistLibrary] {
        bool accepted = false;
        const QString name = QInputDialog::getText(
            &dialog, resistLibrary ? QStringLiteral("添加光刻胶") : QStringLiteral("添加材料"),
            QStringLiteral("名称："), QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted || name.isEmpty()) return;
        const QColor color = QColorDialog::getColor(
            QColor(resistLibrary ? QStringLiteral("#E0A13B") : QStringLiteral("#8B7CF6")),
            &dialog, QStringLiteral("选择颜色"));
        if (!color.isValid()) return;
        appendRow(m_nextMaterialId++, name, color);
    });
    connect(removeButton, &QPushButton::clicked, &dialog, [table, &dialog, libraryName] {
        const int row = table->currentRow();
        if (row < 0) return;
        if (table->rowCount() <= 1) {
            QMessageBox::warning(&dialog, libraryName,
                                 QStringLiteral("至少需要保留一项。"));
            return;
        }
        table->removeRow(row);
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog,
            [this, table, source, resistLibrary, &dialog, libraryName] {
        QVector<MaterialDefinition> definitions;
        for (int row = 0; row < table->rowCount(); ++row) {
            const int id = table->item(row, 0)->text().toInt();
            const QString name = table->item(row, 1)->text().trimmed();
            const QColor color(table->item(row, 2)->text());
            if (id <= 0 || name.isEmpty() || !color.isValid()) {
                QMessageBox::warning(&dialog, libraryName,
                    QStringLiteral("第 %1 行的名称或颜色无效。").arg(row + 1));
                return;
            }
            definitions.push_back({id, name, color});
        }
        source->setRowCount(0);
        for (const MaterialDefinition& definition : definitions)
            addMaterialRow(definition, resistLibrary);
        refreshMaterialCombos();
        invalidateSimulation();
        dialog.accept();
        statusBar()->showMessage(QStringLiteral("%1配置已更新").arg(libraryName), 3000);
    });
    dialog.exec();
}

void MainWindow::populateDefaultMaterials()
{
    for (const MaterialDefinition& material : m_simulator.materials())
        addMaterialRow(material, material.id == 3);
}

void MainWindow::addMaterialRow(const MaterialDefinition& material, bool resistLibrary)
{
    QTableWidget* table = resistLibrary ? m_resistTable : m_materialTable;
    const int row = table->rowCount();
    table->insertRow(row);
    auto* id = new QTableWidgetItem(QString::number(material.id));
    id->setFlags(id->flags() & ~Qt::ItemIsEditable);
    table->setItem(row, 0, id);
    table->setItem(row, 1, new QTableWidgetItem(material.name));
    auto* color = new QTableWidgetItem(material.color.name().toUpper());
    color->setBackground(material.color);
    color->setForeground(material.color.lightnessF() > .55 ? Qt::black : Qt::white);
    color->setTextAlignment(Qt::AlignCenter);
    table->setItem(row, 2, color);
}

QVector<MaterialDefinition> MainWindow::readMaterials(QString* error) const
{
    QVector<MaterialDefinition> materials;
    QSet<int> ids;
    const auto readTable = [&materials, &ids, error](QTableWidget* table,
                                                     const QString& libraryName) {
        if (table->rowCount() == 0) {
            if (error) *error = QStringLiteral("%1至少需要一项。").arg(libraryName);
            return false;
        }
        for (int row = 0; row < table->rowCount(); ++row) {
            const int id = table->item(row, 0)->text().toInt();
            const QString name = table->item(row, 1)->text().trimmed();
            const QColor color(table->item(row, 2)->text());
            if (id <= 0 || ids.contains(id) || name.isEmpty() || !color.isValid()) {
                if (error) *error = QStringLiteral("%1第 %2 行无效或 ID 重复。")
                    .arg(libraryName).arg(row + 1);
                return false;
            }
            ids.insert(id);
            materials.push_back({id, name, color});
        }
        return true;
    };
    if (!readTable(m_materialTable, QStringLiteral("材料库"))) return {};
    if (!readTable(m_resistTable, QStringLiteral("光刻胶库"))) return {};
    return materials;
}

void MainWindow::refreshMaterialCombos()
{
    const auto refreshCombo = [](QComboBox* combo, QTableWidget* table, int preferredId) {
        const int oldId = combo->count() ? combo->currentData().toInt() : 0;
        combo->clear();
        for (int row = 0; row < table->rowCount(); ++row) {
            combo->addItem(table->item(row, 1)->text(),
                           table->item(row, 0)->text().toInt());
        }
        int index = combo->findData(oldId);
        if (index < 0) index = combo->findData(preferredId);
        combo->setCurrentIndex(index >= 0 ? index : 0);
    };
    refreshCombo(m_baseMaterial, m_materialTable, 1);
    refreshCombo(m_depositMaterial, m_materialTable, 2);
    refreshCombo(m_etchTarget, m_materialTable, 2);
    refreshCombo(m_coatMaterial, m_resistTable, 3);
    refreshCombo(m_exposureResist, m_resistTable, 3);
    refreshCombo(m_etchResist, m_resistTable, 3);
}

QString MainWindow::stepName(WorkflowStepType type) const
{
    switch (type) {
    case WorkflowStepType::Substrate: return QStringLiteral("设置基底材料");
    case WorkflowStepType::Deposition:
        return m_processNames.value(static_cast<int>(type), QStringLiteral("材料沉积"));
    case WorkflowStepType::Coat:
        return m_processNames.value(static_cast<int>(type), QStringLiteral("涂光刻胶"));
    case WorkflowStepType::Exposure:
        return m_processNames.value(static_cast<int>(type), QStringLiteral("曝光（光源与掩膜）"));
    case WorkflowStepType::Etch:
        return m_processNames.value(static_cast<int>(type), QStringLiteral("刻蚀"));
    case WorkflowStepType::Planarization:
        return m_processNames.value(static_cast<int>(type), QStringLiteral("平坦化"));
    }
    return {};
}

QVariantMap MainWindow::defaultParameters(WorkflowStepType type) const
{
    QVariantMap parameters;
    if (type == WorkflowStepType::Substrate) {
        parameters["material"] = 1;
        parameters["thickness"] = 300;
    } else if (type == WorkflowStepType::Deposition) {
        parameters["material"] = 2;
        parameters["thickness"] = 150;
        parameters["strip"] = true;
    } else if (type == WorkflowStepType::Coat) {
        parameters["material"] = 3;
        parameters["thickness"] = 200;
    } else if (type == WorkflowStepType::Exposure) {
        parameters["resist"] = 3;
        parameters["source"] = "KrF";
        parameters["wavelength"] = 248.0;
        parameters["dose"] = 25.0;
        parameters["sidewallAngle"] = 85.0;
        parameters["edgeRoughness"] = 25.0;
        parameters["pattern"] = 0;
        parameters["pitch"] = 400;
        parameters["opening"] = 200;
    } else if (type == WorkflowStepType::Etch) {
        parameters["target"] = 2;
        parameters["resist"] = 3;
        parameters["depth"] = 150;
        parameters["sidewallAngle"] = 82.0;
        parameters["depthNonuniformity"] = 8.0;
        parameters["sidewallRoughness"] = 25.0;
    } else if (type == WorkflowStepType::Planarization) {
        parameters["overPolish"] = 0;
    }
    return parameters;
}
void MainWindow::addWorkflowStep(WorkflowStepType type)
{
    m_workflow->addNode(type, stepName(type), defaultParameters(type));
}

void MainWindow::removeWorkflowStep()
{
    m_workflow->deleteSelectedNode();
}

int MainWindow::selectedMaterialId(const QComboBox* c)const{return c->currentData().toInt();}int MainWindow::voxelsFromNm(const QSpinBox* s)const{return std::max(1,qRound(s->value()/ProcessSimulator::VoxelSizeNm));}
void MainWindow::loadSelectedNode()
{
    auto* item = m_workflow->selectedNode();
    if (!item) return;
    m_loadingNode = true;
    const auto type = item->stepType();
    const QVariantMap parameters = item->parameters();
    m_nodeEditors->setCurrentIndex(static_cast<int>(type));
    auto setMaterial = [](QComboBox* combo, int id) {
        const int index = combo->findData(id);
        if (index >= 0) combo->setCurrentIndex(index);
    };
    if (type == WorkflowStepType::Substrate) {
        setMaterial(m_baseMaterial, parameters["material"].toInt());
        m_baseThickness->setValue(parameters["thickness"].toInt());
    } else if (type == WorkflowStepType::Deposition) {
        setMaterial(m_depositMaterial, parameters["material"].toInt());
        m_depositThickness->setValue(parameters["thickness"].toInt());
        m_depositStrip->setChecked(parameters["strip"].toBool());
    } else if (type == WorkflowStepType::Coat) {
        setMaterial(m_coatMaterial, parameters["material"].toInt());
        m_coatThickness->setValue(parameters["thickness"].toInt());
    } else if (type == WorkflowStepType::Exposure) {
        setMaterial(m_exposureResist, parameters["resist"].toInt());
        m_source->setCurrentText(parameters["source"].toString());
        m_wavelength->setValue(parameters["wavelength"].toDouble());
        m_dose->setValue(parameters["dose"].toDouble());
        m_resistSidewallAngle->setValue(parameters.value("sidewallAngle", 85.0).toDouble());
        m_resistEdgeRoughness->setValue(parameters.value("edgeRoughness", 25.0).toDouble());
        m_maskPattern->setCurrentIndex(m_maskPattern->findData(parameters["pattern"]));
        m_pitch->setValue(parameters["pitch"].toInt());
        m_opening->setValue(parameters["opening"].toInt());
    } else if (type == WorkflowStepType::Etch) {
        setMaterial(m_etchTarget, parameters["target"].toInt());
        setMaterial(m_etchResist, parameters["resist"].toInt());
        m_etchDepth->setValue(parameters["depth"].toInt());
        m_etchSidewallAngle->setValue(parameters.value("sidewallAngle", 82.0).toDouble());
        m_etchDepthNonuniformity->setValue(parameters.value("depthNonuniformity", 8.0).toDouble());
        m_etchSidewallRoughness->setValue(parameters.value("sidewallRoughness", 25.0).toDouble());
    } else if (type == WorkflowStepType::Planarization) {
        m_planarizationOverPolish->setValue(parameters["overPolish"].toInt());
    }
    m_loadingNode = false;
}

void MainWindow::saveSelectedNode()
{
    if (m_loadingNode) return;
    auto* item = m_workflow->selectedNode();
    if (!item) return;
    const auto type = item->stepType();
    QVariantMap parameters;
    if (type == WorkflowStepType::Substrate) {
        parameters["material"] = selectedMaterialId(m_baseMaterial);
        parameters["thickness"] = m_baseThickness->value();
    } else if (type == WorkflowStepType::Deposition) {
        parameters["material"] = selectedMaterialId(m_depositMaterial);
        parameters["thickness"] = m_depositThickness->value();
        parameters["strip"] = m_depositStrip->isChecked();
    } else if (type == WorkflowStepType::Coat) {
        parameters["material"] = selectedMaterialId(m_coatMaterial);
        parameters["thickness"] = m_coatThickness->value();
    } else if (type == WorkflowStepType::Exposure) {
        parameters["resist"] = selectedMaterialId(m_exposureResist);
        parameters["source"] = m_source->currentText();
        parameters["wavelength"] = m_wavelength->value();
        parameters["dose"] = m_dose->value();
        parameters["sidewallAngle"] = m_resistSidewallAngle->value();
        parameters["edgeRoughness"] = m_resistEdgeRoughness->value();
        parameters["pattern"] = m_maskPattern->currentData();
        parameters["pitch"] = m_pitch->value();
        parameters["opening"] = m_opening->value();
    } else if (type == WorkflowStepType::Etch) {
        parameters["target"] = selectedMaterialId(m_etchTarget);
        parameters["resist"] = selectedMaterialId(m_etchResist);
        parameters["depth"] = m_etchDepth->value();
        parameters["sidewallAngle"] = m_etchSidewallAngle->value();
        parameters["depthNonuniformity"] = m_etchDepthNonuniformity->value();
        parameters["sidewallRoughness"] = m_etchSidewallRoughness->value();
    } else if (type == WorkflowStepType::Planarization) {
        parameters["overPolish"] = m_planarizationOverPolish->value();
    }
    if (item->parameters() != parameters) {
        item->setParameters(parameters);
        invalidateSimulation();
    }
}

void MainWindow::openNodeProperties(WorkflowNodeItem* node)
{
    if (!node) return;
    m_workflow->scene()->clearSelection();
    node->setSelected(true);
    loadSelectedNode();

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("%1 · 节点属性").arg(node->title()));
    dialog.setModal(true);
    dialog.resize(580, 620);
    auto* layout = new QVBoxLayout(&dialog);
    m_nodeEditors->setParent(&dialog);
    m_nodeEditors->show();
    layout->addWidget(m_nodeEditors, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() == QDialog::Accepted) saveSelectedNode();

    layout->removeWidget(m_nodeEditors);
    m_nodeEditors->setParent(m_pages->widget(WorkflowPageIndex));
    m_nodeEditors->hide();
    m_workflow->viewport()->update();
}

void MainWindow::invalidateSimulation()
{
    m_hasValidSimulation = false;
    m_lastRunNodes.clear();
    m_lastRunLabels.clear();
    refreshWorkflowSequence();
}

void MainWindow::refreshWorkflowSequence()
{
    if (!m_workflowSequenceLayout || !m_workflow) return;
    clearLayout(m_workflowSequenceLayout);

    QString topologyError;
    QList<WorkflowNodeItem*> nodes = m_workflow->topologicalOrder(&topologyError);
    const bool topologyValid = !nodes.isEmpty();
    if (!topologyValid) nodes = m_workflow->nodesInOrder();
    if (nodes.isEmpty()) {
        auto* empty = new QLabel(QStringLiteral("添加工艺节点并连接后，将在这里显示完整顺序"));
        empty->setObjectName(QStringLiteral("hint"));
        m_workflowSequenceLayout->addWidget(empty);
        m_workflowSequenceLayout->addStretch();
        return;
    }

    for (int i = 0; i < nodes.size(); ++i) {
        WorkflowNodeItem* node = nodes[i];
        auto* step = new QPushButton(QStringLiteral("%1\n%2").arg(i + 1, 2, 10, QChar('0'))
                                         .arg(node->title()));
        step->setMinimumSize(132, 52);
        step->setMaximumWidth(190);
        step->setToolTip(m_hasValidSimulation
            ? QStringLiteral("查看该步骤完成后的晶圆结构")
            : QStringLiteral("需要先仿真，才能查看该步骤的晶圆结构"));
        step->setStyleSheet(m_hasValidSimulation
            ? QStringLiteral("text-align:left;border-color:#2A9D8F;background:#153932")
            : QStringLiteral("text-align:left;border-color:#40536A;background:#172334"));
        connect(step, &QPushButton::clicked, this, [this, node] { openWorkflowStep(node); });
        m_workflowSequenceLayout->addWidget(step);
        if (i + 1 < nodes.size()) {
            auto* arrow = new QLabel(QStringLiteral("→"));
            arrow->setStyleSheet(QStringLiteral("color:#6F87A1;font-size:18px;font-weight:700"));
            m_workflowSequenceLayout->addWidget(arrow);
        }
    }
    if (!topologyValid) {
        auto* warning = new QLabel(QStringLiteral("⚠ %1").arg(topologyError));
        warning->setStyleSheet(QStringLiteral("color:#E0A13B"));
        warning->setToolTip(topologyError);
        m_workflowSequenceLayout->addWidget(warning);
    }
    m_workflowSequenceLayout->addStretch();
}

void MainWindow::openWorkflowStep(WorkflowNodeItem* node)
{
    const int snapshotIndex = m_lastRunNodes.indexOf(node);
    if (!m_hasValidSimulation || snapshotIndex < 0
        || snapshotIndex >= m_simulator.snapshots().size()) {
        QMessageBox::information(this, QStringLiteral("需要先仿真"),
            QStringLiteral("当前工作流尚未仿真，或仿真后已经发生修改。请先点击“开始仿真”，再查看这一步的晶圆结构。"));
        return;
    }
    m_pages->setCurrentIndex(ResultsPageIndex);
    m_timeline->setCurrentRow(snapshotIndex);
    showSnapshot(snapshotIndex);
}

void MainWindow::configureMeasurementRuler()
{
    if (!m_view || m_simulator.snapshots().isEmpty()) return;
    const VoxelGrid& grid = m_simulator.snapshots().at(
        std::clamp(m_timeline ? m_timeline->currentRow() : 0,
                   0, static_cast<int>(m_simulator.snapshots().size()) - 1)).grid;

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("管理工程测量标尺"));
    dialog.resize(1080, 520);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(QStringLiteral(
        "可创建多个工程标尺。勾选“可见”后会显示在 3D 结构中；也可关闭本窗口后选择标尺，再点击“在 3D 中点选中心”。"));
    hint->setObjectName(QStringLiteral("hint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto* table = new QTableWidget(0, 9, &dialog);
    table->setHorizontalHeaderLabels({QStringLiteral("可见"), QStringLiteral("名称"),
        QStringLiteral("颜色"), QStringLiteral("中心 X (nm)"), QStringLiteral("中心 Y (nm)"),
        QStringLiteral("中心 Z (nm)"), QStringLiteral("方向 X"), QStringLiteral("方向 Y"),
        QStringLiteral("方向 Z")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    for (int column = 2; column < 9; ++column)
        table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(table, 1);

    const auto appendRuler = [table](const MeasurementRuler& ruler) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto* enabled = new QTableWidgetItem;
        enabled->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        enabled->setCheckState(ruler.enabled ? Qt::Checked : Qt::Unchecked);
        enabled->setTextAlignment(Qt::AlignCenter);
        table->setItem(row, 0, enabled);
        table->setItem(row, 1, new QTableWidgetItem(ruler.name));
        auto* color = new QTableWidgetItem(ruler.color.name(QColor::HexRgb).toUpper());
        color->setBackground(ruler.color);
        color->setForeground(ruler.color.lightnessF() > .55 ? Qt::black : Qt::white);
        color->setTextAlignment(Qt::AlignCenter);
        table->setItem(row, 2, color);
        const std::array<double, 6> values{{ruler.centerNm.x(), ruler.centerNm.y(),
            ruler.centerNm.z(), ruler.direction.x(), ruler.direction.y(), ruler.direction.z()}};
        for (int i = 0; i < static_cast<int>(values.size()); ++i)
            table->setItem(row, i + 3, new QTableWidgetItem(QString::number(values[i], 'f', i < 3 ? 1 : 3)));
    };
    for (const MeasurementRuler& ruler : m_measurementRulers) appendRuler(ruler);

    const std::array<QColor, 6> colors{{QColor("#F5C242"), QColor("#50E3C2"),
        QColor("#8B7CF6"), QColor("#FF6B7A"), QColor("#4DB6E8"), QColor("#F28C45")}};
    const auto defaultRuler = [&] {
        MeasurementRuler ruler;
        ruler.name = QStringLiteral("标尺 %1").arg(table->rowCount() + 1);
        ruler.color = colors[table->rowCount() % colors.size()];
        ruler.enabled = true;
        const int x = grid.width() / 2;
        const int y = grid.depth() / 2;
        int z = grid.topOccupiedZ(x, y);
        if (z < 0) z = 0;
        ruler.centerNm = QVector3D((x + 0.5f) * ProcessSimulator::VoxelSizeNm,
                                   (y + 0.5f) * ProcessSimulator::VoxelSizeNm,
                                   (z + 0.5f) * ProcessSimulator::VoxelSizeNm);
        return ruler;
    };
    auto* rowButtons = new QHBoxLayout;
    auto* addButton = new QPushButton(QStringLiteral("＋ 添加标尺"));
    auto* removeButton = new QPushButton(QStringLiteral("－ 删除所选标尺"));
    rowButtons->addWidget(addButton);rowButtons->addWidget(removeButton);rowButtons->addStretch();
    layout->addLayout(rowButtons);
    connect(addButton, &QPushButton::clicked, &dialog, [appendRuler, defaultRuler, table] {
        appendRuler(defaultRuler());
        table->selectRow(table->rowCount() - 1);
    });
    connect(removeButton, &QPushButton::clicked, &dialog, [table] {
        if (table->currentRow() >= 0) table->removeRow(table->currentRow());
    });
    connect(table, &QTableWidget::cellDoubleClicked, &dialog, [table, &dialog](int row, int column) {
        if (column != 2) return;
        const QColor chosen = QColorDialog::getColor(QColor(table->item(row, 2)->text()),
                                                      &dialog, QStringLiteral("选择标尺颜色"));
        if (!chosen.isValid()) return;
        table->item(row, 2)->setText(chosen.name(QColor::HexRgb).toUpper());
        table->item(row, 2)->setBackground(chosen);
        table->item(row, 2)->setForeground(chosen.lightnessF() > .55 ? Qt::black : Qt::white);
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QVector<MeasurementRuler> rulers;
        for (int row = 0; row < table->rowCount(); ++row) {
            MeasurementRuler ruler;
            ruler.enabled = table->item(row, 0)->checkState() == Qt::Checked;
            ruler.name = table->item(row, 1)->text().trimmed();
            ruler.color = QColor(table->item(row, 2)->text().trimmed());
            bool valuesValid = !ruler.name.isEmpty() && ruler.color.isValid();
            std::array<double, 6> values{};
            for (int i = 0; i < static_cast<int>(values.size()); ++i) {
                bool ok = false;
                values[i] = table->item(row, i + 3)->text().toDouble(&ok);
                valuesValid = valuesValid && ok;
            }
            ruler.centerNm = QVector3D(values[0], values[1], values[2]);
            ruler.direction = QVector3D(values[3], values[4], values[5]);
            const bool centerInside = values[0] >= 0 && values[1] >= 0 && values[2] >= 0
                && values[0] < grid.width() * ProcessSimulator::VoxelSizeNm
                && values[1] < grid.depth() * ProcessSimulator::VoxelSizeNm
                && values[2] < grid.height() * ProcessSimulator::VoxelSizeNm;
            if (!valuesValid || !centerInside || ruler.direction.lengthSquared() < 1.0e-8f) {
                QMessageBox::warning(&dialog, QStringLiteral("标尺参数无效"),
                    QStringLiteral("第 %1 行的名称、颜色、中心坐标或方向向量无效。方向不能为零，中心必须位于仿真区域内。")
                        .arg(row + 1));
                return;
            }
            ruler.direction.normalize();
            rulers.push_back(ruler);
        }
        m_measurementRulers = rulers;
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted) return;
    m_view->setMeasurementRulers(m_measurementRulers);
    refreshRulerSelector(m_measurementRulers.isEmpty() ? -1 : m_measurementRulers.size() - 1);
    statusBar()->showMessage(QStringLiteral("工程测量标尺已更新；保存工程后可永久保留"), 4000);
}

void MainWindow::refreshRulerSelector(int preferredIndex)
{
    if (!m_rulerSelector) return;
    const int previous = preferredIndex >= 0 ? preferredIndex : m_rulerSelector->currentIndex();
    m_rulerSelector->blockSignals(true);
    m_rulerSelector->clear();
    for (int i = 0; i < m_measurementRulers.size(); ++i) {
        const MeasurementRuler& ruler = m_measurementRulers[i];
        m_rulerSelector->addItem(QStringLiteral("%1%2").arg(ruler.name,
            ruler.enabled ? QString() : QStringLiteral("（停用）")), i);
    }
    if (!m_measurementRulers.isEmpty())
        m_rulerSelector->setCurrentIndex(std::clamp(
            previous, 0, static_cast<int>(m_measurementRulers.size()) - 1));
    m_rulerSelector->setEnabled(!m_measurementRulers.isEmpty());
    if (m_pickRulerCenterButton) m_pickRulerCenterButton->setEnabled(!m_measurementRulers.isEmpty());
    m_rulerSelector->blockSignals(false);
    updateRulerVisibilityButton();
    updateMeasurementReadout();
}

void MainWindow::updateRulerVisibilityButton()
{
    if (!m_rulerVisibilityButton) return;
    const int index = m_rulerSelector ? m_rulerSelector->currentIndex() : -1;
    const bool hasRuler = index >= 0 && index < m_measurementRulers.size();
    const bool visible = hasRuler && m_measurementRulers[index].enabled;
    m_rulerVisibilityButton->blockSignals(true);
    m_rulerVisibilityButton->setEnabled(hasRuler);
    m_rulerVisibilityButton->setChecked(visible);
    m_rulerVisibilityButton->setText(visible ? QStringLiteral("当前标尺：可见")
                                             : QStringLiteral("当前标尺：不可见"));
    m_rulerVisibilityButton->setToolTip(hasRuler
        ? QStringLiteral("只切换当前选中的标尺，不影响其他标尺")
        : QStringLiteral("请先创建并选择一个标尺"));
    m_rulerVisibilityButton->blockSignals(false);
}

void MainWindow::toggleSelectedRulerVisibility(bool visible)
{
    const int index = m_rulerSelector ? m_rulerSelector->currentIndex() : -1;
    if (index < 0 || index >= m_measurementRulers.size()) return;
    m_measurementRulers[index].enabled = visible;
    m_view->setMeasurementRulers(m_measurementRulers);
    refreshRulerSelector(index);
    statusBar()->showMessage(QStringLiteral("“%1”已设为%2；其他标尺未改变")
        .arg(m_measurementRulers[index].name,
             visible ? QStringLiteral("可见") : QStringLiteral("不可见")), 3000);
}

void MainWindow::toggleAxesVisibility(bool visible)
{
    m_axesVisible = visible;
    if (m_view) m_view->setAxesVisible(visible);
    if (m_axesVisibilityButton)
        m_axesVisibilityButton->setText(visible ? QStringLiteral("XYZ 辅助线：可见")
                                                : QStringLiteral("XYZ 辅助线：不可见"));
}

void MainWindow::refreshRenderControls()
{
    if (!m_renderMaterialTable) return;
    m_renderMaterialTable->blockSignals(true);
    m_renderMaterialTable->setRowCount(0);
    for (const MaterialDefinition& material : m_simulator.materials()) {
        const int row = m_renderMaterialTable->rowCount();
        m_renderMaterialTable->insertRow(row);
        auto* name = new QTableWidgetItem(material.name);
        name->setData(Qt::UserRole, material.id);
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        name->setTextAlignment(Qt::AlignCenter);
        auto* visible = new QTableWidgetItem;
        visible->setFlags((visible->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        visible->setTextAlignment(Qt::AlignCenter);
        const double opacity = m_materialOpacity.value(material.id, 1.0);
        visible->setCheckState(opacity > 0.001 ? Qt::Checked : Qt::Unchecked);
        auto* opacityItem = new QTableWidgetItem(QString::number(qRound(opacity * 100)) + QStringLiteral("%"));
        opacityItem->setData(Qt::EditRole, qRound(opacity * 100));
        opacityItem->setTextAlignment(Qt::AlignCenter);
        m_renderMaterialTable->setItem(row, 0, name);
        m_renderMaterialTable->setItem(row, 1, visible);
        m_renderMaterialTable->setItem(row, 2, opacityItem);
    }
    m_renderMaterialTable->blockSignals(false);
    const auto setNm = [](QSpinBox* spin, int voxel) { if (spin) spin->setValue(voxel * 50); };
    if (m_regionEnabled) m_regionEnabled->setChecked(m_regionFilter.enabled);
    setNm(m_regionMinX,m_regionFilter.minX);setNm(m_regionMaxX,m_regionFilter.maxX);
    setNm(m_regionMinY,m_regionFilter.minY);setNm(m_regionMaxY,m_regionFilter.maxY);
    setNm(m_regionMinZ,m_regionFilter.minZ);setNm(m_regionMaxZ,m_regionFilter.maxZ);
    applyMaterialRendering();
    if (m_view) m_view->setRegionFilter(m_regionFilter);
}

void MainWindow::applyMaterialRendering()
{
    if (!m_renderMaterialTable || !m_view) return;
    m_renderMaterialTable->blockSignals(true);
    for (int row = 0; row < m_renderMaterialTable->rowCount(); ++row) {
        const int id = m_renderMaterialTable->item(row, 0)->data(Qt::UserRole).toInt();
        const bool visible = m_renderMaterialTable->item(row, 1)->checkState() == Qt::Checked;
        bool ok = false;
        QString opacityText = m_renderMaterialTable->item(row, 2)->text();
        opacityText.remove(QLatin1Char('%'));
        const int percent = opacityText.toInt(&ok);
        m_materialOpacity[id] = visible ? std::clamp(ok ? percent / 100.0 : 1.0, 0.01, 1.0) : 0.0;
        if (visible)
            m_renderMaterialTable->item(row, 2)->setText(QString::number(qRound(m_materialOpacity[id] * 100)) + QStringLiteral("%"));
    }
    m_renderMaterialTable->blockSignals(false);
    m_view->setMaterialRendering(m_materialOpacity);
}

void MainWindow::confirmRegionFilter()
{
    if (!m_view) return;
    const auto voxel = [](QSpinBox* spin) { return spin ? spin->value() / 50 : 0; };
    ProcessView3D::RegionFilter region;
    region.enabled = true;
    region.minX=voxel(m_regionMinX);region.maxX=voxel(m_regionMaxX);
    region.minY=voxel(m_regionMinY);region.maxY=voxel(m_regionMaxY);
    region.minZ=voxel(m_regionMinZ);region.maxZ=voxel(m_regionMaxZ);
    if (region.enabled && (region.minX > region.maxX || region.minY > region.maxY || region.minZ > region.maxZ)) {
        showError(QStringLiteral("区域最小坐标不能大于最大坐标。"));
        return;
    }
    m_regionFilter = region;
    if (m_regionEnabled) {
        m_regionEnabled->blockSignals(true);
        m_regionEnabled->setChecked(true);
        m_regionEnabled->blockSignals(false);
    }
    m_view->setRegionFilter(m_regionFilter);
    statusBar()->showMessage(QStringLiteral("已确认区域：仅渲染 XYZ 范围内结构"), 3000);
}

void MainWindow::startMeasurementPlacement()
{
    if (m_measurementRulers.isEmpty()) {
        configureMeasurementRuler();
        if (m_measurementRulers.isEmpty()) return;
    }
    const int index = m_rulerSelector ? m_rulerSelector->currentIndex() : 0;
    if (index < 0 || index >= m_measurementRulers.size()) return;
    m_view->beginRulerPlacement(index);
    m_pickRulerCenterButton->setText(QStringLiteral("请点击 3D 材料表面…"));
    statusBar()->showMessage(QStringLiteral("正在设置“%1”的中心：左键点击材料表面，右键或 Esc 取消")
                             .arg(m_measurementRulers[index].name));
}

void MainWindow::setRulerCenterFrom3D(int rulerIndex, const QVector3D& centerNm)
{
    if (rulerIndex < 0 || rulerIndex >= m_measurementRulers.size()) return;
    m_measurementRulers[rulerIndex].centerNm = centerNm;
    m_measurementRulers[rulerIndex].enabled = true;
    m_view->setMeasurementRulers(m_measurementRulers);
    refreshRulerSelector(rulerIndex);
    statusBar()->showMessage(QStringLiteral("已从 3D 结构设置“%1”的中心并启用标尺")
                             .arg(m_measurementRulers[rulerIndex].name), 4000);
}

void MainWindow::updateMeasurementReadout()
{
    if (!m_measurementLabel || !m_view) return;
    if (m_measurementRulers.isEmpty()) {
        m_measurementLabel->setText(QStringLiteral("测量标尺：尚未创建，请点击“设置测量标尺…”"));
        return;
    }
    const int index = m_rulerSelector ? m_rulerSelector->currentIndex() : 0;
    if (index < 0 || index >= m_measurementRulers.size()) return;
    const MeasurementRuler& ruler = m_measurementRulers[index];
    if (!ruler.enabled) {
        m_measurementLabel->setText(QStringLiteral("%1：当前不可见，可点击右侧按钮重新显示")
                                    .arg(ruler.name));
        return;
    }
    if (index >= m_view->measurementResults().size()) return;
    const MeasurementResult& result = m_view->measurementResults()[index];
    if (!result.valid) {
        m_measurementLabel->setText(QStringLiteral("%1：%2；可使用“在 3D 中点选中心”重新定位")
                                    .arg(ruler.name, result.message));
        return;
    }
    QString materialName = QStringLiteral("材料 #%1").arg(result.materialId);
    for (const MaterialDefinition& material : m_simulator.materials()) {
        if (material.id == result.materialId) {
            materialName = material.name;
            break;
        }
    }
    const QVector3D& center = ruler.centerNm;
    const QVector3D& direction = ruler.direction;
    m_measurementLabel->setText(QStringLiteral(
        "%1：%2 · 连续长度 %3 nm · 中心 (%4, %5, %6) nm · 方向 (%7, %8, %9)")
        .arg(ruler.name, materialName)
        .arg(result.lengthNm, 0, 'f', 1)
        .arg(center.x(), 0, 'f', 1).arg(center.y(), 0, 'f', 1).arg(center.z(), 0, 'f', 1)
        .arg(direction.x(), 0, 'f', 3).arg(direction.y(), 0, 'f', 3)
        .arg(direction.z(), 0, 'f', 3));
}

void MainWindow::simulateWorkflow()
{
    invalidateSimulation();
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
                 parameters["dose"].toDouble(),
                 parameters.value("sidewallAngle", 85.0).toDouble(),
                 parameters.value("edgeRoughness", 25.0).toDouble()}, &error);
        } else if (type == WorkflowStepType::Etch) {
            succeeded = worker.applyEtch(
                {parameters["target"].toInt(), parameters["resist"].toInt(),
                 voxelsFromNmValue(parameters["depth"].toInt()), 1,
                 parameters.value("sidewallAngle", 82.0).toDouble(),
                 parameters.value("depthNonuniformity", 8.0).toDouble(),
                 parameters.value("sidewallRoughness", 25.0).toDouble()}, &error);
        } else if (type == WorkflowStepType::Planarization) {
            const int overPolishVoxels = qRound(
                parameters["overPolish"].toInt() / ProcessSimulator::VoxelSizeNm);
            succeeded = worker.applyPlanarization({overPolishVoxels}, &error);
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
    m_lastRunNodes = workflowNodes;
    m_hasValidSimulation = true;
    refreshWorkflowSequence();
    refreshSnapshots();
    m_pages->setCurrentIndex(ResultsPageIndex);
    statusBar()->showMessage(QStringLiteral("仿真完成；保存工程即可同时保存全部步骤的仿真结果"), 5000);
}

void MainWindow::refreshSnapshots(){m_timeline->blockSignals(true);m_timeline->clear();for(int i=0;i<m_simulator.snapshots().size();++i)m_timeline->addItem(QStringLiteral("%1  %2").arg(i+1,2,10,QChar('0')).arg(i<m_lastRunLabels.size()?m_lastRunLabels[i]:m_simulator.snapshots()[i].title));m_timeline->setCurrentRow(m_timeline->count()-1);m_timeline->blockSignals(false);showSnapshot(m_timeline->count()-1);}
void MainWindow::showSnapshot(int i)
{
    if(i<0||i>=m_simulator.snapshots().size())return;
    const Snapshot& s=m_simulator.snapshots()[i];
    QString label=i<m_lastRunLabels.size()?m_lastRunLabels[i]:s.title;
    m_snapshotTitle->setText(QStringLiteral("步骤 %1 · %2").arg(i+1).arg(label));
    m_snapshotCounter->setText(QStringLiteral("快照 %1 / %2 · 左键旋转 · 滚轮缩放 · 双击复位").arg(i+1).arg(m_simulator.snapshots().size()));
    if (!m_regionFilter.enabled && m_regionFilter.maxX == 0 && m_regionFilter.maxY == 0 && m_regionFilter.maxZ == 0) {
        m_regionFilter.maxX = std::max(0, s.grid.width() - 1);
        m_regionFilter.maxY = std::max(0, s.grid.depth() - 1);
        m_regionFilter.maxZ = std::max(0, s.grid.height() - 1);
        refreshRenderControls();
    }
    m_view->setScene(s,m_simulator.materials());
    m_view->setMaterialRendering(m_materialOpacity);
    m_view->setRegionFilter(m_regionFilter);
    updateMeasurementReadout();updateLegend(s);
    QString html=QStringLiteral("<p style='color:#B9C9DB'>%1</p><table width='100%' cellpadding='5'>").arg(s.description.toHtmlEscaped());
    for(auto it=s.metrics.cbegin();it!=s.metrics.cend();++it)html+=QStringLiteral("<tr><td style='color:#7F94AA'>%1</td><td><b>%2</b></td></tr>").arg(it.key().toHtmlEscaped(),it.value().toHtmlEscaped());
    m_details->setHtml(html+"</table>");
}
void MainWindow::updateLegend(const Snapshot& s){clearLayout(m_legendLayout);auto* head=new QLabel(QStringLiteral("材料图例"));head->setStyleSheet("color:#7F94AA;font-weight:700");m_legendLayout->addWidget(head);for(const auto& m:m_simulator.materials()){int count=s.grid.countMaterial(m.id);if(!count)continue;auto* l=new QLabel(QStringLiteral("  %1 · %2").arg(m.name).arg(count));l->setStyleSheet(QStringLiteral("border-left:12px solid %1;padding-left:6px").arg(m.color.name()));m_legendLayout->addWidget(l);}m_legendLayout->addStretch();}
void MainWindow::showError(const QString& m){QMessageBox::warning(this,QStringLiteral("仿真无法继续"),m);}
