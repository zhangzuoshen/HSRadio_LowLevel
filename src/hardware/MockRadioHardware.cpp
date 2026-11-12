#include "hsradio/hardware/MockRadioHardware.h"
#include "hsradio/HSRadioLogging.h"

namespace HSRadio {

namespace {

// 未预置频点的默认"弱信号"：明显低于常规阈值
// （rssi >= 25、usn <= 25、wam <= 25、offset <= 40），判为无台。
SignalInfo weakSignal()
{
    SignalInfo info;
    info.rssi = 0;
    info.usn = 60;
    info.wam = 60;
    info.offset = 80;
    info.stereo = false;
    info.hasRssi = true;
    info.hasUsn = true;
    info.hasWam = true;
    info.hasOffset = true;
    info.hasStereo = true;
    return info;
}

} // namespace

MockRadioHardware::MockRadioHardware() = default;

Result MockRadioHardware::initialize()
{
    m_initialized = true;
    HSRADIO_LOG_INFO(hsradioHardwareMock).noquote() << "mock backend initialized";
    return {};
}

Result MockRadioHardware::setBand(Band band)
{
    if (!m_initialized)
        return Result::failure(ErrorCode::HardwareNotReady,
                               QStringLiteral("mock not initialized"));
    HSRADIO_LOG_DEBUG(hsradioHardwareMock).noquote() << "setBand" << (band == Band::AM ? "AM" : "FM");
    m_band = band;
    return {};
}

Result MockRadioHardware::tune(int frequencyKHz, TuneMode mode)
{
    if (!m_initialized)
        return Result::failure(ErrorCode::HardwareNotReady,
                               QStringLiteral("mock not initialized"));
    if (m_tuneFailure != ErrorCode::None)
        return Result::failure(m_tuneFailure, QStringLiteral("mock tune failure"));
    m_frequencyKHz = frequencyKHz;
    m_lastTuneMode = mode;
    HSRADIO_LOG_DEBUG(hsradioHardwareMock).noquote() << "tune" << frequencyKHz << "kHz mode="
                                          << (mode == TuneMode::Search ? "search" : "preset");
    return {};
}

Result MockRadioHardware::setMute(bool muted)
{
    if (!m_initialized)
        return Result::failure(ErrorCode::HardwareNotReady,
                               QStringLiteral("mock not initialized"));
    ++m_muteCallCount;
    m_muted = muted;
    HSRADIO_LOG_DEBUG(hsradioHardwareMock).noquote() << "setMute" << muted << "callCount=" << m_muteCallCount;
    return {};
}

Result MockRadioHardware::readState(HardwareState &state)
{
    if (!m_initialized)
        return Result::failure(ErrorCode::HardwareNotReady,
                               QStringLiteral("mock not initialized"));
    state.band = m_band;
    state.frequencyKHz = m_frequencyKHz;
    state.muted = m_muted;
    return {};
}

Result MockRadioHardware::readSignalInfo(SignalInfo &info)
{
    if (!m_initialized)
        return Result::failure(ErrorCode::HardwareNotReady,
                               QStringLiteral("mock not initialized"));
    const auto it = m_stations.constFind(m_frequencyKHz);
    info = (it != m_stations.constEnd()) ? it.value() : weakSignal();
    return {};
}

void MockRadioHardware::shutdown()
{
    m_initialized = false;
}

void MockRadioHardware::setStationSignal(int frequencyKHz, const SignalInfo &info)
{
    m_stations.insert(frequencyKHz, info);
}

void MockRadioHardware::clearStations()
{
    m_stations.clear();
}

void MockRadioHardware::loadDemoScenario(int fmMinKHz, int fmStepKHz,
                                         int amMinKHz, int amStepKHz)
{
    clearStations();

    // 偏移以 step 为单位，保证频点正好落在 FullBand 逐点扫描的位置上。
    // FM 默认：87500 / 90000 / 94900 / 101100 / 105700 kHz
    const int fmSteps[] = {0, 25, 74, 136, 182};
    for (int i = 0; i < int(sizeof(fmSteps) / sizeof(fmSteps[0])); ++i) {
        SignalInfo info;
        info.rssi = 45 + i * 3;        // >= minRssi 25
        info.usn = 8 + i;              // <= maxUsn 25
        info.wam = 8 + i;              // <= maxWam 25
        info.offset = 10 + i * 3;      // <= maxOffset 40
        info.modulation = 12 + i * 2;
        info.stereo = (i % 2 == 0);    // 部分台立体声，界面指示灯有变化
        info.hasRssi = info.hasUsn = info.hasWam = info.hasOffset = true;
        info.hasModulation = info.hasStereo = true;
        m_stations.insert(fmMinKHz + fmSteps[i] * fmStepKHz, info);
    }

    // AM 默认：531 / 621 / 999 / 1404 kHz
    // AM 判定不判 usn/wam，但必须有 modulation 且 <= maxModulation 50。
    const int amSteps[] = {0, 10, 52, 97};
    for (int i = 0; i < int(sizeof(amSteps) / sizeof(amSteps[0])); ++i) {
        SignalInfo info;
        info.rssi = 42 + i * 4;        // >= minRssi 30
        info.usn = 0;
        info.wam = 0;
        info.offset = 8 + i * 3;       // <= maxOffset 20
        info.modulation = 15 + i * 5;  // <= maxModulation 50
        info.stereo = false;
        info.hasRssi = info.hasUsn = info.hasWam = info.hasOffset = true;
        info.hasModulation = info.hasStereo = true;
        m_stations.insert(amMinKHz + amSteps[i] * amStepKHz, info);
    }

    HSRADIO_LOG_INFO(hsradioHardwareMock).noquote()
        << "demo scenario loaded:" << m_stations.size() << "stations";
}

void MockRadioHardware::setTuneFailure(ErrorCode code)
{
    m_tuneFailure = code;
    HSRADIO_LOG_WARNING(hsradioHardwareMock).noquote() << "tune failure injected:" << int(code);
}

void MockRadioHardware::resetObservations()
{
    m_lastTuneMode = TuneMode::Preset;
    m_muteCallCount = 0;
}

} // namespace HSRadio
