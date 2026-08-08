#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QPushButton>
#include <QSurfaceFormat>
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

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Qt 6 光刻工艺最小闭环"));
    parser.addHelpOption();
    QCommandLineOption screenshotOption(
        QStringList{QStringLiteral("screenshot")},
        QStringLiteral("运行完整闭环并把窗口截图保存到指定文件后退出。"),
        QStringLiteral("file"));
    parser.addOption(screenshotOption);
    QCommandLineOption workflowScreenshotOption(
        QStringList{QStringLiteral("workflow-screenshot")},
        QStringLiteral("把工作流搭建页截图保存到指定文件后退出。"),
        QStringLiteral("file"));
    parser.addOption(workflowScreenshotOption);
    parser.process(application);

    MainWindow window;
    window.show();

    if (parser.isSet(screenshotOption)) {
        const QString outputPath = parser.value(screenshotOption);
        QTimer::singleShot(150, &window, [&window] {
            window.prepareDemoWorkflow();
            if (auto* button = window.findChild<QPushButton*>(QStringLiteral("simulate"))) {
                button->click();
            }
        });
        QTimer::singleShot(1400, &application, [&application, &window, outputPath] {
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
    }
    return application.exec();
}
