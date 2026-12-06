#include <QApplication>
#include <QFile>
#include <QIcon>
#include "core/FlowNodeRegistry.h"
#include "ui/MainWindow.h"
#include "utils/Logger.h"

int main(int argc, char* argv[])
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif

    QApplication app(argc, argv);
    app.setApplicationName("VisionStudio OpenCV");
    app.setApplicationVersion("1.0.0");
    app.setOrganizationName("VisionStudio");

    // 设置全局应用图标
    app.setWindowIcon(QIcon(":/icons/app_icon.png"));

    // 1. 初始化并注册全部 OpenCV 核心算子与 VisionMaster 流程节点
    FlowNodeRegistry::Instance().RegisterAllBuiltinNodes();
    Logger::Info("System", "已成功注册全部核心机器视觉算子与 DAG 流程节点");

    // 2. 加载工业级深色样式表
    QFile styleFile(":/styles/dark_style.qss");
    if (styleFile.open(QFile::ReadOnly | QFile::Text))
    {
        QString styleSheet = QLatin1String(styleFile.readAll());
        app.setStyleSheet(styleSheet);
        styleFile.close();
    }
    else
    {
        QFile localStyle("src/resources/styles/dark_style.qss");
        if (localStyle.open(QFile::ReadOnly | QFile::Text))
        {
            QString styleSheet = QLatin1String(localStyle.readAll());
            app.setStyleSheet(styleSheet);
            localStyle.close();
        }
    }

    // 3. 启动主窗口 (默认最大化显示)
    MainWindow mainWindow;
    mainWindow.showMaximized();

    return app.exec();
}
