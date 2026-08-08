#pragma once

#include "processmodel.h"

#include <QMainWindow>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QTextBrowser;
class ProcessView3D;
class WorkflowCanvas;
class WorkflowNodeItem;
enum class WorkflowStepType;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);
    void prepareDemoWorkflow();

private:
    void buildUi();
    void buildMenus();
    QWidget* buildWorkflowPage();
    QWidget* buildResultsPage();
    QWidget* buildNodeEditor();
    void populateDefaultMaterials();
    void addMaterialRow(const MaterialDefinition& material);
    QVector<MaterialDefinition> readMaterials(QString* error) const;
    void refreshMaterialCombos();
    void chooseMaterialColor(int row);
    void addMaterial();
    void removeMaterial();
    void openProject();
    void saveProject();
    bool loadProjectFile(const QString& filePath, QString* error);
    bool saveProjectFile(const QString& filePath, QString* error) const;

    void addWorkflowStep(WorkflowStepType type);
    void removeWorkflowStep();
    void loadSelectedNode();
    void saveSelectedNode();
    void openNodeProperties(WorkflowNodeItem* node);
    void simulateWorkflow();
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
    QStringList m_lastRunLabels;
    QString m_projectPath;

    QStackedWidget* m_pages = nullptr;
    QTableWidget* m_materialTable = nullptr;
    WorkflowCanvas* m_workflow = nullptr;
    QStackedWidget* m_nodeEditors = nullptr;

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
    QComboBox* m_maskPattern = nullptr;
    QSpinBox* m_pitch = nullptr;
    QSpinBox* m_opening = nullptr;
    QComboBox* m_etchTarget = nullptr;
    QComboBox* m_etchResist = nullptr;
    QSpinBox* m_etchDepth = nullptr;

    ProcessView3D* m_view = nullptr;
    QLabel* m_snapshotTitle = nullptr;
    QLabel* m_snapshotCounter = nullptr;
    QListWidget* m_timeline = nullptr;
    QTextBrowser* m_details = nullptr;
    QHBoxLayout* m_legendLayout = nullptr;
};
