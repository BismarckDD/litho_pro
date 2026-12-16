#pragma once
#include <QDialog>
#include <QVariantMap>
#include <QTemporaryDir>
#include <QJsonObject>

class QLineEdit;
class QPushButton;
class QLabel;
class QComboBox;
class QProcess;
class QTimer;
class QFormLayout;
class OpticalPlot;

class OpticalPreviewDialog final : public QDialog {
public:
    explicit OpticalPreviewDialog(const QVariantMap& exposure, QWidget* parent = nullptr, bool allowApply = false);
    ~OpticalPreviewDialog() override;
    QVariantMap result() const;
private:
    void run();
    void stop(const QString& reason);
    QJsonObject request() const;
    QLineEdit *m_python, *m_engine, *m_deps;
    QComboBox* m_pattern;
    QMap<QString, class QDoubleSpinBox*> m_values;
    QWidget* m_form;
    QPushButton *m_run, *m_cancel, *m_export;
    QPushButton* m_apply;
    QByteArray m_completedRequest;
    QLabel* m_status;
    OpticalPlot* m_plot;
    QProcess* m_process;
    QTimer* m_timer;
    QTemporaryDir m_directory;
    QByteArray m_output, m_log, m_result;
    QString m_stopReason;
};
