#pragma once

#include "measurementruler.h"
#include "processmodel.h"
#include "processview3d.h"

#include <QMainWindow>
#include <QMap>
#include <QSet>

class QCheckBox;
class QAction;
class QComboBox;
class QDoubleSpinBox;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QTextBrowser;
class ProcessPaletteList;
class WorkflowCanvas;
class WorkflowNodeItem;
enum class WorkflowStepType;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);
    void prepareDemoWorkflow();
    void prepareDemoRulers();

private:
    void buildUi();
    void buildMenus();
    QWidget* buildWelcomePage();
    QWidget* buildWorkflowPage();
    QWidget* buildResultsPage();
    QWidget* buildNodeEditor();
    void initializeProcessLibrary();
    void refreshProcessPalette();
    void configureMaterialLibrary(bool resistLibrary);
    void configureProcessLibrary();
    void populateDefaultMaterials();
    void addMaterialRow(const MaterialDefinition& material, bool resistLibrary = false);
    QVector<MaterialDefinition> readMaterials(QString* error) const;
    void refreshMaterialCombos();
    void newProject();
    void initializeNewProject(const QString& projectPath);
    void openProject();
    void saveProject();
    void openProjectPath(const QString& filePath);
    void addRecentProject(const QString& filePath);
    void updateRecentProjects();
    bool loadProjectFile(const QString& filePath, QString* error);
    bool saveProjectFile(const QString& filePath, QString* error) const;

    void addWorkflowStep(WorkflowStepType type);
    void removeWorkflowStep();
    void loadSelectedNode();
    void saveSelectedNode();
    void openNodeProperties(WorkflowNodeItem* node);
    void simulateWorkflow();
    void invalidateSimulation();
    void refreshWorkflowSequence();
    void openWorkflowStep(WorkflowNodeItem* node);
    void configureMeasurementRuler();
    void refreshRulerSelector(int preferredIndex = -1);
    void startMeasurementPlacement();
    void setRulerCenterFrom3D(int rulerIndex, const QVector3D& centerNm);
    void toggleSelectedRulerVisibility(bool visible);
    void updateRulerVisibilityButton();
    void toggleAxesVisibility(bool visible);
    void refreshRenderControls();
    void applyMaterialRendering();
    void confirmRegionFilter();
    void updateMeasurementReadout();
    QVariantMap defaultParameters(WorkflowStepType type) const;
    QString stepName(WorkflowStepType type) const;
    int selectedMaterialId(const QComboBox* combo) const;
    int voxelsFromNm(const QSpinBox* spin) const;

    void refreshSnapshots();
    void showSnapshot(int index);
    void updateLegend(const Snapshot& snapshot);
    void showError(const QString& message);

    ProcessSimulator m_simulator;
    int m_nextMaterialId = 5;
    bool m_loadingNode = false;
    bool m_hasProject = false;
    bool m_hasValidSimulation = false;
    QStringList m_lastRunLabels;
    QList<WorkflowNodeItem*> m_lastRunNodes;
    QString m_projectPath;
    QVector<MeasurementRuler> m_measurementRulers;
    bool m_axesVisible = true;
    QMap<int, double> m_materialOpacity;
    ProcessView3D::RegionFilter m_regionFilter;

    QStackedWidget* m_pages = nullptr;
    QListWidget* m_recentProjects = nullptr;
    QPushButton* m_openRecentButton = nullptr;
    QAction* m_saveProjectAction = nullptr;
    QTableWidget* m_materialTable = nullptr;
    QTableWidget* m_resistTable = nullptr;
    ProcessPaletteList* m_processPalette = nullptr;
    WorkflowCanvas* m_workflow = nullptr;
    QHBoxLayout* m_workflowSequenceLayout = nullptr;
    QStackedWidget* m_nodeEditors = nullptr;
    QMap<int, QString> m_processNames;
    QSet<int> m_enabledProcessTypes;

    QComboBox* m_baseMaterial = nullptr;
    QSpinBox* m_baseThickness = nullptr;
    QComboBox* m_depositMaterial = nullptr;
    QSpinBox* m_depositThickness = nullptr;
    QCheckBox* m_depositStrip = nullptr;
    QComboBox* m_coatMaterial = nullptr;
    QSpinBox* m_coatThickness = nullptr;
    QComboBox* m_exposureResist = nullptr;
    QComboBox* m_source = nullptr;
    QDoubleSpinBox* m_wavelength = nullptr;
    QDoubleSpinBox* m_dose = nullptr;
    QDoubleSpinBox* m_resistSidewallAngle = nullptr;
    QDoubleSpinBox* m_resistEdgeRoughness = nullptr;
    QComboBox* m_maskPattern = nullptr;
    QSpinBox* m_pitch = nullptr;
    QSpinBox* m_opening = nullptr;
    QComboBox* m_etchTarget = nullptr;
    QComboBox* m_etchResist = nullptr;
    QSpinBox* m_etchDepth = nullptr;
    QDoubleSpinBox* m_etchSidewallAngle = nullptr;
    QDoubleSpinBox* m_etchDepthNonuniformity = nullptr;
    QDoubleSpinBox* m_etchSidewallRoughness = nullptr;
    QSpinBox* m_planarizationOverPolish = nullptr;

    ProcessView3D* m_view = nullptr;
    QLabel* m_measurementLabel = nullptr;
    QComboBox* m_rulerSelector = nullptr;
    QPushButton* m_rulerVisibilityButton = nullptr;
    QPushButton* m_pickRulerCenterButton = nullptr;
    QPushButton* m_axesVisibilityButton = nullptr;
    QTableWidget* m_renderMaterialTable = nullptr;
    QCheckBox* m_regionEnabled = nullptr;
    QSpinBox* m_regionMinX = nullptr;
    QSpinBox* m_regionMaxX = nullptr;
    QSpinBox* m_regionMinY = nullptr;
    QSpinBox* m_regionMaxY = nullptr;
    QSpinBox* m_regionMinZ = nullptr;
    QSpinBox* m_regionMaxZ = nullptr;
    QLabel* m_snapshotTitle = nullptr;
    QLabel* m_snapshotCounter = nullptr;
    QListWidget* m_timeline = nullptr;
    QTextBrowser* m_details = nullptr;
    QHBoxLayout* m_legendLayout = nullptr;
};
