// HSRadioManagerTest —— HSRadioManager 业务层接口调试工具。
//
// 所有操作由命令行参数点名触发，统一经 HSRadioManager 门面执行，
// 不直接调用调度器原子命令；每一步打印 [PASS]/[FAIL] 与回读值，
// 不做写死的断言、不自动跑用例。
// 后端由构建决定：带 ALSA 时默认真实 SAF775X（状态/配置在 /data/hsradio），
// 否则回退 MockRadioHardware（状态/配置在可执行文件所在目录）。
// 工具自身输出统一走 hsradio.managertest 日志类别。
//
//   ./hsradio_manager_test --help
//   ./hsradio_manager_test --set-frequency 94900 --print-state
//   ./hsradio_manager_test --seek --seek-mode full --no-progress

#include "hsradio/HSRadioTypes.h"
#include "hsradio/HSRadioLogging.h"
#include "hsradio/hardware/MockRadioHardware.h"
#if defined(HSRADIO_ENABLE_ALSA)
#include "hsradio/hardware/HSRadioSAF775XBackend.h"
#endif
#include "hsradio/scheduler/HSRadioOperationScheduler.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QEventLoop>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QVector>
#include <QtGlobal>

#include <functional>
#include <memory>

#include "hsradio/manager/HSRadioManager.h"
#include "hsradio/storage/HSRadioStationStore.h"
#include "hsradio/storage/HSRadioRepository.h"

// 测试工具专用日志类别：声明与定义都留在本文件，不暴露到公共头文件与库，
// 避免仅用于调试工具的类别影响其他模块。QtInfoMsg 维持项目默认的 Info 级别
// （Debug 默认关闭），需要时仍可用 QT_LOGGING_RULES 覆盖。
Q_DECLARE_LOGGING_CATEGORY(hsradioManagerTest)
Q_LOGGING_CATEGORY(hsradioManagerTest, "hsradio.managertest", QtInfoMsg)

using namespace HSRadio;

namespace {

QString errorCodeName(ErrorCode code)
{
    switch (code) {
    case ErrorCode::None: return QStringLiteral("None");
    case ErrorCode::InvalidParameter: return QStringLiteral("InvalidParameter");
    case ErrorCode::HardwareNotReady: return QStringLiteral("HardwareNotReady");
    case ErrorCode::AlsaOpenFailed: return QStringLiteral("AlsaOpenFailed");
    case ErrorCode::AlsaControlNotFound: return QStringLiteral("AlsaControlNotFound");
    case ErrorCode::AlsaControlTypeUnsupported: return QStringLiteral("AlsaControlTypeUnsupported");
    case ErrorCode::AlsaReadFailed: return QStringLiteral("AlsaReadFailed");
    case ErrorCode::AlsaWriteFailed: return QStringLiteral("AlsaWriteFailed");
    case ErrorCode::HardwareOperationFailed: return QStringLiteral("HardwareOperationFailed");
    }
    return QStringLiteral("UnknownError");
}

// --mock-failure 用的错误码反解析。
ErrorCode errorCodeFromName(const QString &name, bool *ok)
{
    *ok = true;
    if (name == QStringLiteral("None")) return ErrorCode::None;
    if (name == QStringLiteral("InvalidParameter")) return ErrorCode::InvalidParameter;
    if (name == QStringLiteral("HardwareNotReady")) return ErrorCode::HardwareNotReady;
    if (name == QStringLiteral("AlsaOpenFailed")) return ErrorCode::AlsaOpenFailed;
    if (name == QStringLiteral("AlsaControlNotFound")) return ErrorCode::AlsaControlNotFound;
    if (name == QStringLiteral("AlsaControlTypeUnsupported")) return ErrorCode::AlsaControlTypeUnsupported;
    if (name == QStringLiteral("AlsaReadFailed")) return ErrorCode::AlsaReadFailed;
    if (name == QStringLiteral("AlsaWriteFailed")) return ErrorCode::AlsaWriteFailed;
    if (name == QStringLiteral("HardwareOperationFailed")) return ErrorCode::HardwareOperationFailed;
    *ok = false;
    return ErrorCode::None;
}

// --mock-station "<freqKHz>[:rssi:usn:wam:offset:modulation:stereo]"，
// 省略项给满足内置阈值的默认值；所有 hasXxx 置 true 才能被判为有效台。
bool parseMockStation(const QString &spec, int *freq, SignalInfo *info)
{
    const QStringList parts = spec.split(QLatin1Char(':'));
    bool ok = false;
    *freq = parts.value(0).trimmed().toInt(&ok);
    if (!ok || *freq <= 0)
        return false;
    *info = SignalInfo();
    info->rssi = parts.value(1, QStringLiteral("50")).toInt();
    info->usn = parts.value(2, QStringLiteral("10")).toInt();
    info->wam = parts.value(3, QStringLiteral("10")).toInt();
    info->offset = parts.value(4, QStringLiteral("15")).toInt();
    info->modulation = parts.value(5, QStringLiteral("20")).toInt();
    info->stereo = parts.value(6, QStringLiteral("1")).toInt() != 0;
    info->hasRssi = info->hasUsn = info->hasWam = info->hasOffset = true;
    info->hasModulation = info->hasStereo = true;
    return true;
}


bool parseIntegerOption(const QCommandLineParser &parser,
                        const QCommandLineOption &option,
                        int *value)
{
    bool ok = false;
    const int parsed = parser.value(option).toInt(&ok);
    if (!ok)
        return false;
    *value = parsed;
    return true;
}

bool reportResult(const QString &operation, ErrorCode code, const QString &detail)
{
    if (code == ErrorCode::None) {
        HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << "[PASS]" << operation;
        return true;
    }
    HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote()
        << "[FAIL]" << operation
        << "| code =" << errorCodeName(code)
        << (detail.isEmpty() ? QString() : QStringLiteral("| %1").arg(detail));
    return false;
}


QString bandName(Band band)
{
    return band == Band::FM ? QStringLiteral("FM") : QStringLiteral("AM");
}

QString signalText(const SignalInfo &info)
{
    QStringList fields;
    if (info.hasRssi)
        fields << QStringLiteral("RSSI=%1").arg(info.rssi);
    if (info.hasUsn)
        fields << QStringLiteral("USN=%1").arg(info.usn);
    if (info.hasWam)
        fields << QStringLiteral("WAM=%1").arg(info.wam);
    if (info.hasOffset)
        fields << QStringLiteral("OFFSET=%1").arg(info.offset);
    if (info.hasModulation)
        fields << QStringLiteral("MOD=%1").arg(info.modulation);
    if (info.hasStereo)
        fields << QStringLiteral("Stereo=%1")
                      .arg(info.stereo ? QStringLiteral("yes") : QStringLiteral("no"));
    return fields.isEmpty() ? QStringLiteral("no signal data")
                            : fields.join(QStringLiteral(", "));
}

// 调度器是异步的：主线程泵事件直到条件成立。
bool waitUntil(const std::function<bool()> &predicate, int timeoutMs = 15000)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate()) {
        if (timer.elapsed() > timeoutMs)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    return true;
}

// 收集调度器回传结果，供各条命令同步等待与打印。
struct Probe {
    QHash<quint64, ErrorCode> codes;
    QString lastError;
};

bool runAtom(Probe *probe, quint64 id, const QString &label, bool *anyFailed)
{
    if (id == 0) {
        HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote() << "[FAIL]" << label << "| scheduler not ready";
        *anyFailed = true;
        return false;
    }
    probe->lastError.clear();
    if (!waitUntil([&] { return probe->codes.contains(id); })) {
        HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote() << "[FAIL]" << label << "| timed out waiting for operationFinished";
        *anyFailed = true;
        return false;
    }
    const bool ok = reportResult(label, probe->codes.value(id), probe->lastError);
    if (!ok)
        *anyFailed = true;
    return ok;
}

} // namespace

int main(int argc, char *argv[])
{
    qSetMessagePattern("[%{time yyyy-MM-dd h:mm:ss.zzz}] [%{if-debug}D%{endif}%{if-info}I%{endif}%{if-warning}W%{endif}%{if-critical}C%{endif}%{if-fatal}F%{endif}] [%{pid}:%{threadid}] [%{category}] - %{message}");

    QCoreApplication app(argc, argv);
    ::registerHSRadioMetaTypes();  // 跨线程信号元类型注册（库内亦自注册，此处显式保险）
    QCoreApplication::setApplicationName(QStringLiteral("HSRadioManagerTest"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("HSRadioManager 业务层接口调试工具；带 ALSA 构建时默认使用真实 SAF775X 后端，否则使用 MockRadioHardware。"));
    parser.addHelpOption();
    parser.addVersionOption();

    // 默认路径按实际后端分支：真实 SAF775X 持久化到 /data/hsradio；
    // Mock 只用于本机调试，放到可执行文件所在目录（build/<子目录>），
    // 不写设备目录，也避免从源码根目录启动时污染源码树。
    auto defaultPath = [](const QString &fileName) -> QString {
#if defined(HSRADIO_ENABLE_ALSA)
        return QStringLiteral("/data/hsradio/") + fileName;
#else
        return QCoreApplication::applicationDirPath() + QLatin1Char('/') + fileName;
#endif
    };
    const QString defaultStatePath = defaultPath(QStringLiteral("radio_state.json"));
    const QString defaultConfigPath = defaultPath(QStringLiteral("radio_config.json"));

    // —— 输出控制 ——
    const QCommandLineOption noProgressOption(
        QStringLiteral("no-progress"),
        QStringLiteral("搜台时不打印逐频点进度。"));

    parser.addOption(noProgressOption);
    const QCommandLineOption managerStateFileOption(
        QStringLiteral("state-file"),
        QStringLiteral("状态文件路径（真实后端默认 /data/hsradio/radio_state.json，Mock 默认程序所在目录）。"),
        QStringLiteral("path"),
        defaultStatePath);
    const QCommandLineOption managerConfigFileOption(
        QStringLiteral("config-file"),
        QStringLiteral("配置文件路径（真实后端默认 /data/hsradio/radio_config.json，Mock 默认程序所在目录）。"),
        QStringLiteral("path"),
        defaultConfigPath);
    const QCommandLineOption managerSetBandOption(
        QStringLiteral("set-band"),
        QStringLiteral("manager.setBand：FM 或 AM。"),
        QStringLiteral("FM|AM"));
    const QCommandLineOption managerSetFrequencyOption(
        QStringLiteral("set-frequency"),
        QStringLiteral("manager.setFrequency：kHz。"),
        QStringLiteral("kHz"));
    const QCommandLineOption managerStepUpOption(
        QStringLiteral("step-up"),
        QStringLiteral("manager.stepUp()。"));
    const QCommandLineOption managerStepDownOption(
        QStringLiteral("step-down"),
        QStringLiteral("manager.stepDown()。"));
    const QCommandLineOption managerStepRepeatUpOption(
        QStringLiteral("step-repeat-up"),
        QStringLiteral("长按模拟：manager.startStepRepeat(true)，到 --step-repeat-stop-after 后停止。"));
    const QCommandLineOption managerStepRepeatDownOption(
        QStringLiteral("step-repeat-down"),
        QStringLiteral("长按模拟：manager.startStepRepeat(false)，到 --step-repeat-stop-after 后停止。"));
    const QCommandLineOption managerStepRepeatIntervalOption(
        QStringLiteral("step-repeat-interval"),
        QStringLiteral("连续步进间隔，毫秒（默认 150）。"),
        QStringLiteral("ms"),
        QStringLiteral("150"));
    const QCommandLineOption managerStepRepeatStopAfterOption(
        QStringLiteral("step-repeat-stop-after"),
        QStringLiteral("N ms 后调用 stopStepRepeat() 模拟松手（默认 1000）。"),
        QStringLiteral("ms"),
        QStringLiteral("1000"));
    const QCommandLineOption managerSetMuteOption(
        QStringLiteral("set-mute"),
        QStringLiteral("manager.setMute：on 或 off。"),
        QStringLiteral("on|off"));
    const QCommandLineOption managerRefreshOption(
        QStringLiteral("refresh"),
        QStringLiteral("manager.refreshSignal()。"));
    const QCommandLineOption managerSignalRefreshOption(
        QStringLiteral("signal-refresh"),
        QStringLiteral("manager.setSignalRefreshEnabled：on/off 控制 800ms 信号轮询。"),
        QStringLiteral("on|off"));
    const QCommandLineOption managerSeekOption(
        QStringLiteral("seek"),
        QStringLiteral("manager.startSeek()：用配置里的频段范围与阈值扫描。"));
    const QCommandLineOption managerSeekDownOption(
        QStringLiteral("seek-down"),
        QStringLiteral("向下搜台（默认向上）。"));
    const QCommandLineOption managerSeekModeOption(
        QStringLiteral("seek-mode"),
        QStringLiteral("full=全频段重建，next=找下一个有效台（默认 full）。"),
        QStringLiteral("full|next"),
        QStringLiteral("full"));
    const QCommandLineOption managerSeekCancelAfterOption(
        QStringLiteral("seek-cancel-after"),
        QStringLiteral("N ms 后调用 stopSeek() 调试取消路径。"),
        QStringLiteral("ms"));
    const QCommandLineOption managerAddStationOption(
        QStringLiteral("add-station"),
        QStringLiteral("添加电台 kHz[:name]（可重复）。"),
        QStringLiteral("spec"));
    const QCommandLineOption managerAddFavOption(
        QStringLiteral("add-fav"),
        QStringLiteral("添加收藏 kHz[:name]（可重复）。"),
        QStringLiteral("spec"));
    const QCommandLineOption managerRemoveStationOption(
        QStringLiteral("remove-station"),
        QStringLiteral("删除电台（按 id）。"),
        QStringLiteral("id"));
    const QCommandLineOption managerRemoveFavOption(
        QStringLiteral("remove-fav"),
        QStringLiteral("删除收藏（按 id）。"),
        QStringLiteral("id"));
    const QCommandLineOption managerRenameStationOption(
        QStringLiteral("rename-station"),
        QStringLiteral("重命名电台 id:name（可重复；省略名称表示清空名称）。"),
        QStringLiteral("id:name"));
    const QCommandLineOption managerClearStationsOption(
        QStringLiteral("clear-stations"),
        QStringLiteral("清空电台列表：FM、AM 或 current（当前频段）；必须带取值。"),
        QStringLiteral("FM|AM|current"));
    const QCommandLineOption managerIsFavOption(
        QStringLiteral("is-fav"),
        QStringLiteral("查询该 id 是否已收藏（可重复），打印 true/false。"),
        QStringLiteral("id"));
    const QCommandLineOption managerListStationsOption(
        QStringLiteral("list-stations"),
        QStringLiteral("列出当前频段电台。"));
    const QCommandLineOption managerListFavsOption(
        QStringLiteral("list-favs"),
        QStringLiteral("列出当前频段收藏。"));
    const QCommandLineOption managerRestoreOption(
        QStringLiteral("restore"),
        QStringLiteral("manager.restoreLastState()：等待 restoreFinished 后返回。"));
    const QCommandLineOption managerFactoryResetOption(
        QStringLiteral("factory-reset"),
        QStringLiteral("manager.factoryReset()：状态与配置回默认。"));
    const QCommandLineOption managerPrintStateOption(
        QStringLiteral("print-state"),
        QStringLiteral("打印存储与配置状态摘要。"));

    // —— Mock 假数据（仅 no_alsa 构建有效）——
    const QCommandLineOption mockDemoOption(
        QStringLiteral("mock-demo"),
        QStringLiteral("Mock 后端：预置一批落在搜台扫描点上的 FM/AM 假台。"));
    const QCommandLineOption mockEmptyOption(
        QStringLiteral("mock-empty"),
        QStringLiteral("Mock 后端：清空所有预置台，用于测无台场景。"));
    const QCommandLineOption mockStationOption(
        QStringLiteral("mock-station"),
        QStringLiteral("Mock 后端：预置单个假台 kHz[:rssi:usn:wam:offset:modulation:stereo]（可重复）。"),
        QStringLiteral("spec"));
    const QCommandLineOption mockFailureOption(
        QStringLiteral("mock-failure"),
        QStringLiteral("Mock 后端：注入 tune 故障错误码，None 解除。"),
        QStringLiteral("code"));

    parser.addOption(managerStateFileOption);
    parser.addOption(managerConfigFileOption);
    parser.addOption(managerSetBandOption);
    parser.addOption(managerSetFrequencyOption);
    parser.addOption(managerStepUpOption);
    parser.addOption(managerStepDownOption);
    parser.addOption(managerStepRepeatUpOption);
    parser.addOption(managerStepRepeatDownOption);
    parser.addOption(managerStepRepeatIntervalOption);
    parser.addOption(managerStepRepeatStopAfterOption);
    parser.addOption(managerSetMuteOption);
    parser.addOption(managerRefreshOption);
    parser.addOption(managerSignalRefreshOption);
    parser.addOption(managerSeekOption);
    parser.addOption(managerSeekDownOption);
    parser.addOption(managerSeekModeOption);
    parser.addOption(managerSeekCancelAfterOption);
    parser.addOption(managerAddStationOption);
    parser.addOption(managerAddFavOption);
    parser.addOption(managerRemoveStationOption);
    parser.addOption(managerRemoveFavOption);
    parser.addOption(managerRenameStationOption);
    parser.addOption(managerClearStationsOption);
    parser.addOption(managerIsFavOption);
    parser.addOption(managerListStationsOption);
    parser.addOption(managerListFavsOption);
    parser.addOption(managerRestoreOption);
    parser.addOption(managerFactoryResetOption);
    parser.addOption(managerPrintStateOption);
    parser.addOption(mockDemoOption);
    parser.addOption(mockEmptyOption);
    parser.addOption(mockStationOption);
    parser.addOption(mockFailureOption);

    parser.process(app);


    // —— 后端由构建决定：带 ALSA 时用真实 SAF775X，否则回退 Mock ——
    std::unique_ptr<IRadioHardware> hardware;
    MockRadioHardware *mock = nullptr;   // 仅 no_alsa 构建非空，用于注入假数据
    QString backendLabel;
#if defined(HSRADIO_ENABLE_ALSA)
    HSRadioSAF775XConfig safConfig;   // 全部走默认值
    hardware.reset(new HSRadioSAF775XBackend(safConfig));
    backendLabel = QStringLiteral("initialize(HSRadioSAF775XBackend)");
    HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
        << QStringLiteral("Backend: HSRadioSAF775XBackend (ALSA, defaults)");
#else
    auto *mockBackend = new MockRadioHardware;
    mock = mockBackend;
    hardware.reset(mockBackend);
    backendLabel = QStringLiteral("initialize(MockRadioHardware)");
    HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
        << QStringLiteral("Backend: MockRadioHardware (ALSA build unavailable)");
#endif

    // Mock 假数据必须在 scheduler.initialize() 之前注入，否则首批读数拿不到假台。
    bool mockArgsInvalid = false;
    if (mock) {
        if (parser.isSet(mockDemoOption)) {
            mock->loadDemoScenario();   // 频点按出厂步长对齐，落在搜台扫描点上
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                << QStringLiteral("[MOCK] demo scenario: %1 stations").arg(mock->stationCount());
        }
        if (parser.isSet(mockEmptyOption)) {
            mock->clearStations();
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << "[MOCK] stations cleared";
        }
        for (const QString &spec : parser.values(mockStationOption)) {
            int freq = 0;
            SignalInfo info;
            if (!parseMockStation(spec, &freq, &info)) {
                HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --mock-station:" << spec;
                mockArgsInvalid = true;
                continue;
            }
            mock->setStationSignal(freq, info);
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                << QStringLiteral("[MOCK] station %1 kHz rssi=%2 stereo=%3")
                       .arg(freq).arg(info.rssi)
                       .arg(info.stereo ? QStringLiteral("true") : QStringLiteral("false"));
        }
        if (parser.isSet(mockFailureOption)) {
            bool ok = false;
            const ErrorCode code = errorCodeFromName(parser.value(mockFailureOption).trimmed(), &ok);
            if (!ok) {
                HSRADIO_LOG_CRITICAL(hsradioManagerTest)
                    << "Invalid --mock-failure:" << parser.value(mockFailureOption);
                mockArgsInvalid = true;
            } else {
                mock->setTuneFailure(code);
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                    << QStringLiteral("[MOCK] tune failure=%1").arg(errorCodeName(code));
            }
        }
    } else if (parser.isSet(mockDemoOption) || parser.isSet(mockEmptyOption)
               || parser.isSet(mockStationOption) || parser.isSet(mockFailureOption)) {
        HSRADIO_LOG_WARNING(hsradioManagerTest).noquote()
            << "--mock-* ignored: backend is HSRadioSAF775XBackend (ALSA build)";
    }


    HSRadioOperationScheduler scheduler;
    Probe probe;

    bool initialized = false;
    ErrorCode initCode = ErrorCode::HardwareOperationFailed;

    QObject::connect(&scheduler, &HSRadioOperationScheduler::initialized, &app,
                     [&](ErrorCode code) { initialized = true; initCode = code; });
    QObject::connect(&scheduler, &HSRadioOperationScheduler::operationFinished, &app,
                     [&](quint64 id, ErrorCode code) { probe.codes.insert(id, code); });
    QObject::connect(&scheduler, &HSRadioOperationScheduler::errorOccurred, &app,
                     [&](ErrorCode code, const QString &message) {
                         probe.lastError = QStringLiteral("code=%1, message=%2")
                                               .arg(errorCodeName(code), message);
                         HSRADIO_LOG_WARNING(hsradioManagerTest).noquote() << "[ERROR]" << probe.lastError;
                     });
    QObject::connect(&scheduler, &HSRadioOperationScheduler::seekHit, &app,
                     [&](quint64, int frequencyKHz, const SignalInfo &info) {
                                          HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                             << QStringLiteral("[FOUND] %1 kHz | %2")
                                    .arg(frequencyKHz)
                                    .arg(signalText(info));
                     });
    QObject::connect(&scheduler, &HSRadioOperationScheduler::seekProgress, &app,
                     [&](quint64, int frequencyKHz) {
                                          if (!parser.isSet(noProgressOption))
                             HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[SEEK] scanning %1 kHz").arg(frequencyKHz);
                     });

    const Result initResult = scheduler.initialize(std::move(hardware));
    if (!initResult.ok()) {
        HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote() << "[FAIL] initialize |" << initResult.message;
        return 2;
    }
    if (!waitUntil([&] { return initialized; })) {
        HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote() << "[FAIL] initialize | timed out waiting for initialized signal";
        return 1;
    }
    if (!reportResult(backendLabel, initCode, QString())) {
        scheduler.shutdown();
        return 1;
    }

    bool anyFailed = mockArgsInvalid;

    // —— 统一经 HSRadioManager 门面执行业务接口 ——
    {
        const QString stateFile = parser.isSet(managerStateFileOption)
            ? parser.value(managerStateFileOption) : defaultStatePath;
        const QString configFile = parser.isSet(managerConfigFileOption)
            ? parser.value(managerConfigFileOption) : defaultConfigPath;
        HSRadioStationStore store(stateFile);
        HSRadioRepository repository(configFile);
        HSRadioManager manager(&scheduler, &store, &repository);

        QObject::connect(&manager, &HSRadioManager::initialized, &app, [&](ErrorCode code){
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] initialized: %1").arg(errorCodeName(code));
        });
        QObject::connect(&manager, &HSRadioManager::bandChanged, &app, [&](Band b){
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] bandChanged: %1").arg(bandName(b));
        });
        QObject::connect(&manager, &HSRadioManager::frequencyChanged, &app, [&](int f){
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] frequencyChanged: %1 kHz").arg(f);
        });
        QObject::connect(&manager, &HSRadioManager::signalInfoChanged, &app, [&](const SignalInfo &info){
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] signalInfoChanged: %1").arg(signalText(info));
        });
        QObject::connect(&manager, &HSRadioManager::stateChanged, &app, [&](const HardwareState &s){
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] stateChanged: band=%1 freq=%2 mute=%3")
                .arg(bandName(s.band)).arg(s.frequencyKHz)
                .arg(s.muted ? QStringLiteral("on") : QStringLiteral("off"));
        });
        bool mgrSeekDone = false; bool mgrSeekFound = false; int mgrSeekFinal = 0;
        QObject::connect(&manager, &HSRadioManager::seekStarted, &app, [&](quint64 id, bool up){
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR][SEEK] started id=%1 dir=%2")
                .arg(id).arg(up ? QStringLiteral("up") : QStringLiteral("down"));
        });
        QObject::connect(&manager, &HSRadioManager::seekProgress, &app, [&](quint64, int f){
            if (!parser.isSet(noProgressOption))
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR][SEEK] scanning %1 kHz").arg(f);
        });
        QObject::connect(&manager, &HSRadioManager::seekFinished, &app, [&](quint64 id, int f, bool found){
            mgrSeekDone = true; mgrSeekFound = found; mgrSeekFinal = f;
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR][SEEK] finished id=%1 stop=%2 found=%3")
                .arg(id).arg(f).arg(found ? QStringLiteral("true") : QStringLiteral("false"));
        });
        QObject::connect(&manager, &HSRadioManager::stationsChanged, &app, [&](Band b){
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] stationsChanged: %1 (%2)")
                .arg(bandName(b)).arg(manager.stations(b).size());
        });
        QObject::connect(&manager, &HSRadioManager::favoritesChanged, &app, [&](){
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] favoritesChanged");
        });
        QObject::connect(&manager, &HSRadioManager::errorOccurred, &app, [&](ErrorCode code, const QString &msg){
            HSRADIO_LOG_WARNING(hsradioManagerTest).noquote() << QStringLiteral("[MGR][ERROR] %1: %2").arg(errorCodeName(code), msg);
        });

        const Result initRes = manager.initialize();
        if (!reportResult(QStringLiteral("manager.initialize()"), initRes.code, initRes.message)) {
            anyFailed = true;
        } else {
            auto parseFreqName = [](const QString &text, int *freq, QString *name) -> bool {
                const QStringList parts = text.split(QLatin1Char(':'));
                bool ok = false;
                *freq = parts.value(0).toInt(&ok);
                if (!ok) return false;
                *name = parts.size() > 1 ? parts.value(1) : QString();
                return true;
            };
            if (parser.isSet(managerRestoreOption)) {
                bool restoreDone = false;
                ErrorCode restoreCode = ErrorCode::HardwareOperationFailed;
                QObject::connect(&manager, &HSRadioManager::restoreFinished, &app,
                                 [&](quint64, ErrorCode code, Band, int) {
                                     restoreDone = true;
                                     restoreCode = code;
                                 });
                const RequestId id = manager.restoreLastState();
                if (id == 0 || !waitUntil([&]{ return restoreDone; }, 15000)) {
                    HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote()
                        << QStringLiteral("[FAIL] manager.restoreLastState() | %1")
                               .arg(id == 0 ? QStringLiteral("not ready")
                                           : QStringLiteral("timed out waiting for restoreFinished"));
                    anyFailed = true;
                } else {
                    reportResult(QStringLiteral("manager.restoreLastState()"),
                                 restoreCode, QString());
                }
            }
            if (parser.isSet(managerFactoryResetOption))
                reportResult(QStringLiteral("manager.factoryReset()"), manager.factoryReset().code, QString());
            if (parser.isSet(managerSetBandOption)) {
                const QString t = parser.value(managerSetBandOption).trimmed().toUpper();
                if (t == QStringLiteral("FM") || t == QStringLiteral("AM")) {
                    const Band b = t == QStringLiteral("FM") ? Band::FM : Band::AM;
                    runAtom(&probe, manager.setBand(b),
                            QStringLiteral("manager.setBand(%1)").arg(bandName(b)), &anyFailed);
                } else { HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --set-band"; anyFailed = true; }
            }
            // 可重复传入：按命令行顺序依次设置，每个频点打印状态与信号。
            for (const QString &text : parser.values(managerSetFrequencyOption)) {
                bool ok = false;
                const int f = text.trimmed().toInt(&ok);
                if (!ok) {
                    HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --set-frequency:" << text;
                    anyFailed = true;
                    continue;
                }
                if (!runAtom(&probe, manager.setFrequency(f),
                             QStringLiteral("manager.setFrequency(%1 kHz)").arg(f), &anyFailed))
                    continue;
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                    << QStringLiteral("[MGR] state: band=%1 freq=%2 kHz")
                           .arg(bandName(manager.currentBand()))
                           .arg(manager.currentFrequencyKHz());
                runAtom(&probe, manager.refreshSignal(),
                        QStringLiteral("manager.refreshSignal(%1 kHz)").arg(f), &anyFailed);
            }
            if (parser.isSet(managerStepUpOption))
                runAtom(&probe, manager.stepUp(), QStringLiteral("manager.stepUp()"), &anyFailed);
            if (parser.isSet(managerStepDownOption))
                runAtom(&probe, manager.stepDown(), QStringLiteral("manager.stepDown()"), &anyFailed);
            if (parser.isSet(managerSignalRefreshOption)) {
                const QString t = parser.value(managerSignalRefreshOption).trimmed().toLower();
                if (t == QStringLiteral("on") || t == QStringLiteral("off")) {
                    const bool enabled = t == QStringLiteral("on");
                    manager.setSignalRefreshEnabled(enabled);
                    HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                        << QStringLiteral("[PASS] manager.setSignalRefreshEnabled(%1) enabled=%2")
                               .arg(enabled ? QStringLiteral("true") : QStringLiteral("false"))
                               .arg(manager.isSignalRefreshEnabled() ? QStringLiteral("true")
                                                                    : QStringLiteral("false"));
                } else {
                    HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --signal-refresh:" << t;
                    anyFailed = true;
                }
            }
            if (parser.isSet(managerStepRepeatUpOption) || parser.isSet(managerStepRepeatDownOption)) {
                const bool up = parser.isSet(managerStepRepeatUpOption);
                int intervalMs = 150;
                int stopAfterMs = 1000;
                parseIntegerOption(parser, managerStepRepeatIntervalOption, &intervalMs);
                parseIntegerOption(parser, managerStepRepeatStopAfterOption, &stopAfterMs);
                const RequestId id = manager.startStepRepeat(up, intervalMs);
                if (id == 0) {
                    HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote()
                        << "[FAIL] manager.startStepRepeat() | scheduler not ready";
                    anyFailed = true;
                } else {
                    HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                        << QStringLiteral("[PASS] manager.startStepRepeat(%1, %2 ms) id=%3")
                               .arg(up ? QStringLiteral("up") : QStringLiteral("down"))
                               .arg(intervalMs).arg(id);
                    bool stopped = false;
                    QTimer::singleShot(qMax(0, stopAfterMs), &app, [&](){
                        HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                            << "[MGR][STEP] stopStepRepeat() requested";
                        manager.stopStepRepeat();
                        stopped = true;
                    });
                    if (!waitUntil([&]{ return stopped; }, qMax(0, stopAfterMs) + 5000)) {
                        HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote()
                            << "[FAIL] manager.stopStepRepeat() | timed out";
                        anyFailed = true;
                    }
                    HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                        << QStringLiteral("[MGR][STEP] summary: repeating=%1 freq=%2 kHz")
                               .arg(manager.isStepRepeating() ? QStringLiteral("true")
                                                             : QStringLiteral("false"))
                               .arg(manager.currentFrequencyKHz());
                }
            }
            if (parser.isSet(managerSetMuteOption)) {
                const QString t = parser.value(managerSetMuteOption).trimmed().toLower();
                if (t == QStringLiteral("on") || t == QStringLiteral("off")) {
                    const bool muted = t == QStringLiteral("on");
                    runAtom(&probe, manager.setMute(muted),
                            QStringLiteral("manager.setMute(%1)").arg(muted ? QStringLiteral("on")
                                                                            : QStringLiteral("off")),
                            &anyFailed);
                } else { HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --set-mute"; anyFailed = true; }
            }
            if (parser.isSet(managerRefreshOption))
                runAtom(&probe, manager.refreshSignal(), QStringLiteral("manager.refreshSignal()"),
                        &anyFailed);
            for (const QString &t : parser.values(managerAddStationOption)) {
                int f = 0; QString n;
                if (parseFreqName(t, &f, &n)) {
                    Station s; s.band = manager.currentBand(); s.frequencyKHz = f;
                    s.name = n; s.source = QStringLiteral("manual");
                    const Result r = manager.addStation(s);
                    reportResult(QStringLiteral("manager.addStation(%1)").arg(f), r.code, r.message);
                } else { HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --add-station:" << t; anyFailed = true; }
            }
            for (const QString &t : parser.values(managerAddFavOption)) {
                int f = 0; QString n;
                if (parseFreqName(t, &f, &n)) {
                    Station s; s.band = manager.currentBand(); s.frequencyKHz = f;
                    s.name = n; s.source = QStringLiteral("manual");
                    const Result r = manager.addFavorite(s);
                    reportResult(QStringLiteral("manager.addFavorite(%1)").arg(f), r.code, r.message);
                } else { HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --add-fav:" << t; anyFailed = true; }
            }
            if (parser.isSet(managerRemoveStationOption)) {
                const QString id = parser.value(managerRemoveStationOption);
                const Result r = manager.removeStation(id);
                reportResult(QStringLiteral("manager.removeStation(%1)").arg(id), r.code, r.message);
            }
            if (parser.isSet(managerRemoveFavOption)) {
                const QString id = parser.value(managerRemoveFavOption);
                const Result r = manager.removeFavorite(id);
                reportResult(QStringLiteral("manager.removeFavorite(%1)").arg(id), r.code, r.message);
            }
            // 重命名：id 与名称按第一个冒号分隔，名称可含冒号；省略名称表示清空名称。
            for (const QString &t : parser.values(managerRenameStationOption)) {
                const int sep = t.indexOf(QLatin1Char(':'));
                const QString id = (sep < 0 ? t : t.left(sep)).trimmed();
                const QString name = sep < 0 ? QString() : t.mid(sep + 1);
                if (id.isEmpty()) {
                    HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --rename-station:" << t;
                    anyFailed = true;
                    continue;
                }
                const Result r = manager.renameStation(id, name);
                if (!reportResult(QStringLiteral("manager.renameStation(%1, %2)").arg(id).arg(name),
                                  r.code, r.message))
                    anyFailed = true;
            }
            // 清空列表：默认当前频段，也可显式指定 FM/AM，用来验证不串台。
            if (parser.isSet(managerClearStationsOption)) {
                const QString t = parser.value(managerClearStationsOption).trimmed().toUpper();
                bool valid = true;
                Band band = manager.currentBand();
                if (t == QStringLiteral("FM"))
                    band = Band::FM;
                else if (t == QStringLiteral("AM"))
                    band = Band::AM;
                else if (t != QStringLiteral("CURRENT") && !t.isEmpty()) {
                    HSRADIO_LOG_CRITICAL(hsradioManagerTest) << "Invalid --clear-stations:" << t;
                    anyFailed = true;
                    valid = false;
                }
                if (valid) {
                    const Result r = manager.clearStations(band);
                    if (!reportResult(QStringLiteral("manager.clearStations(%1)").arg(bandName(band)),
                                      r.code, r.message))
                        anyFailed = true;
                }
            }
            for (const QString &t : parser.values(managerIsFavOption)) {
                const QString id = t.trimmed();
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                    << QStringLiteral("[MGR] isFavorite(%1)=%2")
                           .arg(id)
                           .arg(manager.isFavorite(id) ? QStringLiteral("true")
                                                       : QStringLiteral("false"));
            }
            if (parser.isSet(managerListStationsOption)) {
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] stations(%1):")
                    .arg(bandName(manager.currentBand()));
                for (const Station &s : manager.stations(manager.currentBand()))
                    HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("   - %1 %2 kHz name=%3 source=%4")
                        .arg(s.id).arg(s.frequencyKHz).arg(s.name).arg(s.source);
            }
            if (parser.isSet(managerListFavsOption)) {
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] favorites(%1):")
                    .arg(bandName(manager.currentBand()));
                for (const Station &s : manager.favorites(manager.currentBand()))
                    HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("   - %1 %2 kHz name=%3 source=%4")
                        .arg(s.id).arg(s.frequencyKHz).arg(s.name).arg(s.source);
            }
            if (parser.isSet(managerPrintStateOption)) {
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] region=%1 band=%2 freq=%3")
                    .arg(repository.region())
                    .arg(bandName(manager.currentBand()))
                    .arg(manager.currentFrequencyKHz());
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] stations FM/AM=%1/%2 favorites FM/AM=%3/%4")
                    .arg(manager.stations(Band::FM).size())
                    .arg(manager.stations(Band::AM).size())
                    .arg(manager.favorites(Band::FM).size())
                    .arg(manager.favorites(Band::AM).size());
                HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                    << QStringLiteral("[MGR] hardwareTuned=%1")
                           .arg(manager.isHardwareTuned() ? QStringLiteral("true")
                                                          : QStringLiteral("false"));
            }
            if (parser.isSet(managerSeekOption)) {
                const bool up = !parser.isSet(managerSeekDownOption);
                const SeekMode mode = (parser.value(managerSeekModeOption).trimmed().toLower()
                    == QStringLiteral("next")) ? SeekMode::NextStation : SeekMode::FullBand;
                QElapsedTimer mgrSeekTimer;
                mgrSeekTimer.start();
                manager.startSeek(up, mode);
                int cancelAfter = 0;
                if (parser.isSet(managerSeekCancelAfterOption))
                    parseIntegerOption(parser, managerSeekCancelAfterOption, &cancelAfter);
                if (cancelAfter > 0)
                    QTimer::singleShot(cancelAfter, &app, [&](){
                        HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR][SEEK] stopSeek() requested");
                        manager.stopSeek();
                    });
                if (waitUntil([&](){ return mgrSeekDone; }, 120000)) {
                    const qint64 elapsedMs = mgrSeekTimer.elapsed();
                    HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
                        << QStringLiteral("[MGR][SEEK] summary: stations=%1 found=%2 stop=%3 elapsed=%4 s (%5 ms)")
                            .arg(manager.stations(manager.currentBand()).size())
                            .arg(mgrSeekFound ? QStringLiteral("true") : QStringLiteral("false"))
                            .arg(mgrSeekFinal)
                            .arg(elapsedMs / 1000.0, 0, 'f', 2)
                            .arg(elapsedMs);
                } else {
                    HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote() << "[FAIL] manager.startSeek | timed out";
                    anyFailed = true;
                }
            }
        }
        manager.shutdown();
        // 只有文件确实落盘才算保存成功，避免路径不可写时误报。
        const bool stateSaved = QFile::exists(stateFile);
        const bool configSaved = QFile::exists(configFile);
        if (stateSaved && configSaved) {
            HSRADIO_LOG_INFO(hsradioManagerTest).noquote() << QStringLiteral("[MGR] state saved -> %1, config saved -> %2")
                .arg(stateFile).arg(configFile);
        } else {
            HSRADIO_LOG_CRITICAL(hsradioManagerTest).noquote()
                << QStringLiteral("[FAIL] state/config save: state=%1 config=%2")
                    .arg(stateSaved ? QStringLiteral("ok") : QStringLiteral("missing"))
                    .arg(configSaved ? QStringLiteral("ok") : QStringLiteral("missing"));
            anyFailed = true;
        }
    }


    if (mock) {
        HSRADIO_LOG_INFO(hsradioManagerTest).noquote()
            << QStringLiteral("[MOCK] lastTuneMode=%1 muteCallCount=%2 stationCount=%3")
                   .arg(mock->lastTuneMode() == IRadioHardware::TuneMode::Search
                            ? QStringLiteral("search") : QStringLiteral("preset"))
                   .arg(mock->muteCallCount())
                   .arg(mock->stationCount());
    }

    scheduler.shutdown();
    return anyFailed ? 1 : 0;
}
