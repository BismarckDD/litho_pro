#include "opticalpreviewdialog.h"
#include "opticalbridge.h"
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

class OpticalPlot final : public QWidget {
public:
    OpticalImage image;
    explicit OpticalPlot(QWidget* parent = nullptr) : QWidget(parent) { setMinimumSize(470, 410); }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#142235"));
        painter.setPen(QColor("#DEE8F2"));
        if (image.intensity.isEmpty()) {
            painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("运行后显示一个周期的晶圆面光强\n及中心 Y 截面的 X 向剖面"));
            return;
        }
        const int nx = image.xNm.size(), ny = image.yNm.size();
        QImage heat(nx, ny, QImage::Format_RGB32);
        const double scale = std::max(image.maximum, 1e-15);
        for (int y = 0; y < ny; ++y)
            for (int x = 0; x < nx; ++x) {
                const double v = std::clamp(image.intensity[y*nx+x]/scale, 0., 1.);
                heat.setPixelColor(x, ny-1-y, QColor::fromHsvF((1-v)*.66, .9, .2+.8*v));
            }
        const QRectF map(68, 34, width()-92, height()*.43);
        painter.drawImage(map, heat);
        painter.drawRect(map);
        painter.drawText(68, 22, QStringLiteral("光强 I/I₀（颜色范围 0 至 %1）").arg(image.maximum, 0, 'g', 5));
        painter.drawText(4, map.top()+14, QString::number(image.yNm.last(), 'g', 4));
        painter.drawText(4, map.bottom(), QString::number(image.yNm.first(), 'g', 4));
        painter.drawText(4, map.center().y(), QStringLiteral("Y/nm"));
        const QRectF graph(68, map.bottom()+60, map.width(), height()-map.bottom()-108);
        painter.drawRect(graph);
        QPainterPath path;
        const double xSpan = image.xNm.last()-image.xNm.first();
        for (int x = 0; x < nx; ++x) {
            QPointF point(graph.left()+(xSpan > 0 ? (image.xNm[x]-image.xNm.first())/xSpan : .5)*graph.width(),
                          graph.bottom()-image.intensity[(ny/2)*nx+x]/scale*graph.height());
            if (x == 0) path.moveTo(point); else path.lineTo(point);
        }
        painter.setPen(QPen(QColor("#50E3C2"), 2));
        painter.drawPath(path);
        painter.setPen(QColor("#DEE8F2"));
        painter.drawText(4, graph.top()+14, QString::number(image.maximum, 'g', 4));
        painter.drawText(40, graph.bottom(), QStringLiteral("0"));
        painter.drawText(graph.left(), graph.bottom()+22, QString::number(image.xNm.first(), 'g', 4));
        painter.drawText(graph.right()-60, graph.bottom()+22, QString::number(image.xNm.last(), 'g', 4));
        painter.drawText(graph.center().x()-25, graph.bottom()+38, QStringLiteral("X / nm"));
    }
};

OpticalPreviewDialog::OpticalPreviewDialog(const QVariantMap& exposure, QWidget* parent, bool allowApply)
    : QDialog(parent), m_process(new QProcess(this)), m_timer(new QTimer(this))
{
    setWindowTitle(QStringLiteral("RCWA 光学预览"));
    resize(1080, 760);
    auto* root = new QVBoxLayout(this);
    auto* note = new QLabel(QStringLiteral("单点正入射 · 非偏振 · 干式 · 零离焦。计算后可应用到所选曝光节点，再运行工作流执行简化阈值显影。\n掩膜 n/k 默认为示例值，需按波长替换实测数据；尚无胶内曝光化学、PEB 或显影动力学。"));
    note->setWordWrap(true);
    root->addWidget(note);
    auto* columns = new QHBoxLayout;
    root->addLayout(columns, 1);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setMinimumWidth(440);
    m_form = new QWidget;
    auto* form = new QFormLayout(m_form);
    QSettings settings;
    QFile local(QApplication::applicationDirPath()+"/optical/local-runtime.json");
    QJsonObject runtime;
    if (local.open(QIODevice::ReadOnly)) runtime = QJsonDocument::fromJson(local.readAll()).object();
    const auto pathRow = [&](const QString& key, const QString& label, bool directory) {
        auto* line = new QLineEdit(settings.value("optical/"+key, runtime.value(key).toString()).toString());
        auto* row = new QWidget;
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(line);
        auto* browse = new QPushButton(QStringLiteral("…"));
        browse->setFixedWidth(32);
        layout->addWidget(browse);
        connect(browse, &QPushButton::clicked, this, [this, line, directory] {
            const auto path = directory ? QFileDialog::getExistingDirectory(this, QStringLiteral("选择目录"), line->text())
                : QFileDialog::getOpenFileName(this, QStringLiteral("选择 Python 解释器"), line->text());
            if (!path.isEmpty()) line->setText(path);
        });
        form->addRow(label, row);
        return line;
    };
    m_python = pathRow("python", QStringLiteral("Python 解释器"), false);
    if (m_python->text().isEmpty()) m_python->setText("python");
    m_engine = pathRow("engine_root", QStringLiteral("光学项目目录"), true);
    m_deps = pathRow("deps_root", QStringLiteral("附加依赖目录（可空）"), true);
    m_pattern = new QComboBox;
    m_pattern->addItem(QStringLiteral("线空：居中透明开口"), "line_space");
    m_pattern->addItem(QStringLiteral("空白场：无吸收层"), "openframe");
    form->addRow(QStringLiteral("验证图形"), m_pattern);
    const auto previous = exposure.value("opticalResult").toMap().value("parameters").toMap();
    const auto number = [&](const QString& key, const QString& label, double value, double lo, double hi, int decimals = 3) {
        auto* spin = new QDoubleSpinBox;
        spin->setDecimals(decimals); spin->setRange(lo, hi);
        spin->setValue(QStringList{"pitch_nm", "opening_nm", "wavelength_nm"}.contains(key)
            ? value : previous.value(key, value).toDouble());
        m_values.insert(key, spin); form->addRow(label, spin);
    };
    number("pitch_nm", QStringLiteral("晶圆节距 / nm"), exposure.value("pitch", 400).toDouble(), 10, 10000);
    number("opening_nm", QStringLiteral("透明开口宽度 / nm"), exposure.value("opening", 200).toDouble(), 1, 9999);
    number("wavelength_nm", QStringLiteral("波长 / nm"), exposure.value("wavelength", 248).toDouble(), 1, 1000);
    number("na", "NA", .85, .01, 1);
    number("reduction", QStringLiteral("缩小倍率"), 4, 1, 20);
    number("mask_thickness_nm", QStringLiteral("光罩吸收层实际厚度 / nm"), 80, .1, 1000);
    number("substrate_n", QStringLiteral("光罩基底 n"), 1.5, .01, 10);
    number("absorber_n", QStringLiteral("吸收层 n（示例）"), 2.5, .01, 10);
    number("absorber_k", QStringLiteral("吸收层 k（示例）"), 3, 0, 20);
    number("order", "Mx（My = 0）", 5, 1, 15, 0);
    scroll->setWidget(m_form); columns->addWidget(scroll);
    m_plot = new OpticalPlot; columns->addWidget(m_plot, 1);
    m_plot->setObjectName("opticalPlot");
    m_status = new QLabel(QStringLiteral("就绪。光强归一化至空白场，不包含曝光剂量。"));
    m_status->setWordWrap(true); m_status->setTextFormat(Qt::PlainText); root->addWidget(m_status);
    m_status->setObjectName("opticalStatus");
    auto* buttons = new QHBoxLayout;
    m_run = new QPushButton(QStringLiteral("计算光强"));
    m_run->setObjectName("opticalRun");
    m_cancel = new QPushButton(QStringLiteral("取消计算")); m_cancel->setEnabled(false);
    m_cancel->setObjectName("opticalCancel");
    m_export = new QPushButton(QStringLiteral("导出结果 JSON")); m_export->setEnabled(false);
    buttons->addWidget(m_run); buttons->addWidget(m_cancel); buttons->addWidget(m_export);
    m_apply = new QPushButton(QStringLiteral("应用到曝光节点"));
    m_apply->setObjectName("opticalApply");
    m_apply->setVisible(allowApply); m_apply->setEnabled(false); buttons->addWidget(m_apply);
    connect(m_apply, &QPushButton::clicked, this, [this] {
        if (m_result.isEmpty() || m_completedRequest != QJsonDocument(request()).toJson(QJsonDocument::Compact)) {
            m_status->setText(QStringLiteral("参数已改变，请重新计算后应用。")); return;
        }
        const auto p = QJsonDocument::fromJson(m_result).object().value("parameters").toObject();
        if (p.value("pattern").toString() != "line_space") {
            m_status->setText(QStringLiteral("空白场仅用于验证，不能作为线空曝光节点的显影输入。")); return;
        }
        for (const QString& key : {QString("pitch_nm"), QString("opening_nm")}) {
            const double v = p.value(key).toDouble();
            if (v != std::round(v) || v < 50 || v > (key == "pitch_nm" ? 800 : 750)) {
                m_status->setText(QStringLiteral("应用到节点时节距需为 50–800 整数 nm、开口需为 50–750 整数 nm。")); return;
            }
        }
        accept();
    });
    const auto invalidate = [this] {
        m_apply->setEnabled(false); m_export->setEnabled(false);
        m_result.clear(); m_plot->image = {}; m_plot->update();
        m_status->setText(QStringLiteral("参数已改变，请重新计算。"));
    };
    for (auto* spin : m_values) connect(spin, &QDoubleSpinBox::valueChanged, this, invalidate);
    connect(m_pattern, &QComboBox::currentIndexChanged, this, invalidate);
    for (auto* line : {m_python, m_engine, m_deps}) connect(line, &QLineEdit::textChanged, this, invalidate);
    auto* close = new QPushButton(QStringLiteral("关闭")); buttons->addStretch(); buttons->addWidget(close);
    root->addLayout(buttons);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_run, &QPushButton::clicked, this, [this] { run(); });
    connect(m_cancel, &QPushButton::clicked, this, [this] { stop(QStringLiteral("计算已取消。")); });
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this] { stop(QStringLiteral("计算超过 120 秒，已终止。")); });
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this] {
        m_output += m_process->readAllStandardOutput();
        if (m_output.size() > 8*1024*1024) stop(QStringLiteral("光学输出超出 8 MB 限制。"));
    });
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        m_log += m_process->readAllStandardError(); m_log = m_log.right(16000);
    });
    const auto restore = [this] {
        m_timer->stop(); m_run->setEnabled(true); m_form->setEnabled(true); m_cancel->setEnabled(false);
    };
    connect(m_process, &QProcess::errorOccurred, this, [this, restore](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        restore(); m_status->setText(QStringLiteral("无法启动 Python：%1").arg(m_process->errorString()));
    });
    connect(m_process, &QProcess::finished, this, [this, restore](int code, QProcess::ExitStatus exitStatus) {
        restore();
        if (!m_stopReason.isEmpty()) { m_status->setText(m_stopReason); return; }
        m_output += m_process->readAllStandardOutput();
        OpticalImage image; QString error;
        const bool valid = OpticalImage::fromJson(m_output, &image, &error);
        if (exitStatus != QProcess::NormalExit || code != 0 || !valid) {
            m_status->setText(QStringLiteral("光学计算失败：%1\n%2")
                .arg(error.isEmpty() ? QStringLiteral("worker 异常退出") : error,
                     QString::fromUtf8(m_log.right(2000))));
            return;
        }
        m_result = m_output; m_export->setEnabled(true);
        m_completedRequest = QJsonDocument(request()).toJson(QJsonDocument::Compact);
        m_apply->setEnabled(m_pattern->currentData().toString() == "line_space");
        m_plot->image = image; m_plot->update();
        m_status->setText(QStringLiteral("RCWA 完成：%1 × %2；Imin=%3，Imax=%4，对比度=%5。X/Y 单位 nm，透明开口居中；未生成胶形貌。")
            .arg(image.xNm.size()).arg(image.yNm.size()).arg(image.minimum, 0, 'g', 5)
            .arg(image.maximum, 0, 'g', 5).arg(image.contrast, 0, 'g', 5));
    });
    connect(m_export, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("导出光学结果"), "optical-result.json", "JSON (*.json)");
        if (path.isEmpty()) return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(m_result) != m_result.size() || !file.commit())
            m_status->setText(QStringLiteral("导出失败：%1").arg(file.errorString()));
    });
}

OpticalPreviewDialog::~OpticalPreviewDialog()
{
    if (m_process->state() != QProcess::NotRunning) { m_process->kill(); m_process->waitForFinished(1000); }
}

QVariantMap OpticalPreviewDialog::result() const
{
    return QJsonDocument::fromJson(m_result).object().toVariantMap();
}

QJsonObject OpticalPreviewDialog::request() const
{
    QJsonObject object{{"protocol", 1}, {"pattern", m_pattern->currentData().toString()}, {"samples_x", 256}, {"samples_y", 32}};
    for (auto it = m_values.cbegin(); it != m_values.cend(); ++it) object.insert(it.key(), it.value()->value());
    return object;
}

void OpticalPreviewDialog::run()
{
    if (m_process->state() != QProcess::NotRunning) return;
    const auto data = request();
    if (data.value("opening_nm").toDouble() >= data.value("pitch_nm").toDouble()) {
        m_status->setText(QStringLiteral("透明开口必须小于节距。")); return;
    }
    if (!m_directory.isValid()) { m_status->setText(QStringLiteral("无法创建光学任务临时目录。")); return; }
    const auto worker = QApplication::applicationDirPath()+"/optical/worker.py";
    if (!QFile::exists(worker)) { m_status->setText(QStringLiteral("未找到光学 worker：%1").arg(worker)); return; }
    QFile input(m_directory.filePath("request.json"));
    if (!input.open(QIODevice::WriteOnly)) { m_status->setText(input.errorString()); return; }
    const auto bytes = QJsonDocument(data).toJson();
    if (input.write(bytes) != bytes.size()) { m_status->setText(input.errorString()); return; }
    input.close();
    QSettings settings;
    settings.setValue("optical/python", m_python->text().trimmed());
    settings.setValue("optical/engine_root", m_engine->text().trimmed());
    settings.setValue("optical/deps_root", m_deps->text().trimmed());
    m_output.clear(); m_log.clear(); m_result.clear(); m_stopReason.clear();
    m_plot->image = {}; m_plot->update(); m_export->setEnabled(false);
    m_apply->setEnabled(false);
    m_run->setEnabled(false); m_cancel->setEnabled(true); m_form->setEnabled(false);
    m_status->setText(QStringLiteral("正在计算 RCWA 光强…（最多 120 秒，可取消）"));
    m_process->start(m_python->text().trimmed(), {worker, "--request", input.fileName(),
        "--engine-root", m_engine->text().trimmed(), "--deps-root", m_deps->text().trimmed()});
    m_timer->start(120000);
}

void OpticalPreviewDialog::stop(const QString& reason)
{
    m_stopReason = reason; m_timer->stop(); m_process->kill();
}
