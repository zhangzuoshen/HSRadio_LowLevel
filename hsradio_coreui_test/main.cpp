// HSRadioCore UI 调试程序：QML 通过 contextProperty "radio" 访问 RadioProxy。
// 纯客户端：经 HSMConnecter::regist 接入平台 DBus，不编任何服务端实现。

#include "HSMConnecter.h"

#include <QGuiApplication>
#include <QCoreApplication>
#include <QLoggingCategory>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QUrl>

#include "hsradio/HSRadioLogging.h"
#include "RadioProxy.h"

// 测试工具专用日志类别，供 main.cpp 与 RadioProxy.cpp 共用。
Q_LOGGING_CATEGORY(hsradioCoreUi, "hsradio.coreui", QtInfoMsg)

int main(int argc, char *argv[])
{
    qSetMessagePattern("[%{time yyyy-MM-dd h:mm:ss.zzz}] [%{category}] - %{message}");

    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("HSRadioCoreUiTest"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));

    RadioProxy proxy;
    if (!HSMConnecter::regist(&proxy)) {
        HSRADIO_LOG_CRITICAL(hsradioCoreUi).noquote() << "[FAIL] HSMConnecter::regist failed";
        return 1;
    }

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("radio"), &proxy);
    engine.load(QUrl(QStringLiteral("qrc:/main.qml")));
    if (engine.rootObjects().isEmpty()) {
        HSRADIO_LOG_CRITICAL(hsradioCoreUi).noquote() << "[FAIL] QML load failed";
        return 1;
    }

    HSRADIO_LOG_INFO(hsradioCoreUi).noquote() << "UI loaded";
    return app.exec();
}
