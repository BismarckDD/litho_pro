#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QIcon>
#include <QPushButton>
#include <QSurfaceFormat>
#include <QTabWidget>
#include <QTimer>

int main(int argc, char* argv[])
{
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);

    QApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("LithoPro"));
    application.setOrganizationName(QStringLiteral("LithoPro Lab"));
    application.setStyle(QStringLiteral("Fusion"));
    application.setWindowIcon(QIcon(QStringLiteral(":/branding/lithopro-icon.png")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Qt 6 光刻工艺最小闭环"));
    parser.addHelpOption();
    QCommandLineOption screenshotOption(
        QStringList{QStringLiteral("screenshot")},
        QStringLiteral("运行完整闭环并把窗口截图保存到指定文件后退出。"),
        QStringLiteral("file"));
    parser.addOption(screenshotOption);
    QCommandLineOption renderControlsScreenshotOption(
        QStringList{QStringLiteral("render-controls-screenshot")},
        QStringLiteral("运行完整闭环并截取结构显示控制页。"),
        QStringLiteral("file"));
    parser.addOption(renderControlsScreenshotOption);
    QCommandLineOption workflowScreenshotOption(
        QStringList{QStringLiteral("workflow-screenshot")},
        QStringLiteral("把工作流搭建页截图保存到指定文件后退出。"),
        QStringLiteral("file"));
    parser.addOption(workflowScreenshotOption);
    QCommandLineOption welcomeScreenshotOption(
        QStringList{QStringLiteral("welcome-screenshot")},
        QStringLiteral("把启动欢迎页截图保存到指定文件后退出。"),
        QStringLiteral("file"));
    parser.addOption(welcomeScreenshotOption);
    parser.process(application);

    MainWindow window;
    const bool screenshotMode = parser.isSet(screenshotOption)
        || parser.isSet(renderControlsScreenshotOption)
        || parser.isSet(workflowScreenshotOption)
        || parser.isSet(welcomeScreenshotOption);
    if (screenshotMode)
        window.show();
    else
        window.showMaximized();

    if (parser.isSet(screenshotOption) || parser.isSet(renderControlsScreenshotOption)) {
        const bool showRenderControls = parser.isSet(renderControlsScreenshotOption);
        const QString outputPath = parser.value(showRenderControls
            ? renderControlsScreenshotOption : screenshotOption);
        QTimer::singleShot(150, &window, [&window] {
            window.prepareDemoWorkflow();
            if (auto* button = window.findChild<QPushButton*>(QStringLiteral("simulate"))) {
                button->click();
            }
            window.prepareDemoRulers();
        });
        QTimer::singleShot(1200, &window, [&window, showRenderControls] {
            if (showRenderControls) {
                if (auto* tabs = window.findChild<QTabWidget*>(QStringLiteral("resultTabs")))
                    tabs->setCurrentIndex(1);
            }
        });
        QTimer::singleShot(1500, &application, [&application, &window, outputPath] {
            const bool saved = window.grab().save(outputPath);
            application.exit(saved ? 0 : 2);
        });
    } else if (parser.isSet(workflowScreenshotOption)) {
        const QString outputPath = parser.value(workflowScreenshotOption);
        QTimer::singleShot(150, &window, [&window] { window.prepareDemoWorkflow(); });
        QTimer::singleShot(1000, &application, [&application, &window, outputPath] {
            const bool saved = window.grab().save(outputPath);
            application.exit(saved ? 0 : 2);
        });
    } else if (parser.isSet(welcomeScreenshotOption)) {
        const QString outputPath = parser.value(welcomeScreenshotOption);
        QTimer::singleShot(800, &application, [&application, &window, outputPath] {
            const bool saved = window.grab().save(outputPath);
            application.exit(saved ? 0 : 2);
        });
    }
    return application.exec();
}
