#include "RadioProxy.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QTimer>

#include "HSGroupDefs.h"
#include "hsradio/HSRadioLogging.h"
#include "hsradio/core/HSRadioMsgDefs.h"

// 日志类别定义在 main.cpp，这里只声明，两边共用 hsradio.coreui。
Q_DECLARE_LOGGING_CATEGORY(hsradioCoreUi)

namespace {

QHash<int, QString> makeMessageNames()
{
    QHash<int, QString> names;
#define ADD_MSG(x) names.insert(HSRadioMsg::x, QStringLiteral(#x))
    ADD_MSG(requireReady);
    ADD_MSG(requirePlay);
    ADD_MSG(requireStop);
    ADD_MSG(requireSetBand);
    ADD_MSG(requireSetFreq);
    ADD_MSG(requireTuneUp);
    ADD_MSG(requireTuneDown);
    ADD_MSG(requireSetMute);
    ADD_MSG(requireStepRepeatStart);
    ADD_MSG(requireStepRepeatStop);
    ADD_MSG(requireSeek);
    ADD_MSG(requireStopSeek);
    ADD_MSG(requireState);
    ADD_MSG(requireConfig);
    ADD_MSG(requireStationList);
    ADD_MSG(requireAddStation);
    ADD_MSG(requireRemoveStation);
    ADD_MSG(requireRenameStation);
    ADD_MSG(requireClearStations);
    ADD_MSG(requireFavoriteList);
    ADD_MSG(requireAddFavorite);
    ADD_MSG(requireRemoveFavorite);
    ADD_MSG(requireIsFavorite);

    ADD_MSG(updateReady);
    ADD_MSG(updateAccepted);
    ADD_MSG(updateResult);
    ADD_MSG(updateError);
    ADD_MSG(updateState);
    ADD_MSG(updateBand);
    ADD_MSG(updateFreq);
    ADD_MSG(updateSignal);
    ADD_MSG(updateStationList);
    ADD_MSG(updateFavorites);
    ADD_MSG(updateConfig);
    ADD_MSG(updateIsFavorite);
    ADD_MSG(updatePlayState);
    ADD_MSG(updateSeekStarted);
    ADD_MSG(updateSeekProgress);
    ADD_MSG(updateSeekFinished);
    ADD_MSG(updateRestoreFinished);
    ADD_MSG(updateOperationFinished);
#undef ADD_MSG
    return names;
}

QString jsonText(const QJsonValue &value)
{
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    if (value.isArray())
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    if (value.isNull() || value.isUndefined())
        return QStringLiteral("null");
    return value.toVariant().toString();
}

} // namespace

RadioProxy::RadioProxy(QObject *parent)
    : HSMWatcher(parent)
{
}

int RadioProxy::groupID(void)
{
    return Group::Radio;
}

QVector<int> RadioProxy::listenedGroups(void)
{
    return {groupID()};
}

void RadioProxy::onLoaded(void)
{
    HSRADIO_LOG_INFO(hsradioCoreUi).noquote() << "RadioProxy loaded; group=" << groupID();
    // DBus 连接由框架线程异步建立，onLoaded 里立即发会丢首包；
    // 延迟后发 requireReady，触发 Core 回 updateReady + 全量状态/列表同步。
    QTimer::singleShot(500, this, [this]() {
        sendRequest(HSRadioMsg::requireReady);
    });
}

void RadioProxy::onMessage(int msg, const QJsonValue &value)
{
    handleMessage(msg, value);
}

void RadioProxy::onMessage(int id, int msg, const QJsonValue &value)
{
    if (id != groupID())
        return;
    handleMessage(msg, value);
}

void RadioProxy::sendRequest(int msg, const QJsonObject &args)
{
    QJsonObject payload = args;
    const quint64 reqId = ++m_nextReqId;
    payload.insert(QStringLiteral("reqId"), QJsonValue(static_cast<double>(reqId)));
    static const QHash<int, QString> names = makeMessageNames();
    HSRADIO_LOG_INFO(hsradioCoreUi).noquote()
        << QStringLiteral("[SEND] reqId=%1 msg=0x%2(%3) %4")
               .arg(reqId).arg(msg, 0, 16)
               .arg(names.value(msg, QStringLiteral("unknown")))
               .arg(jsonText(QJsonValue(payload)));
    send(msg, QJsonValue(payload));
}

void RadioProxy::setStatus(const QString &text)
{
    if (m_status == text)
        return;
    m_status = text;
    emit statusChanged();
}

void RadioProxy::setCurrentBand(const QString &band)
{
    if (m_band == band)
        return;
    m_band = band;
    emit bandChanged();
    // QML 的 stations/favorites getter 按 m_band 取值，切波段后需强制刷新绑定。
    emit stationsChanged();
    emit favoritesChanged();
    refreshCurrentFavorite();
}

void RadioProxy::refreshCurrentFavorite(void)
{
    // 收藏列表已由 Core 按 FM/AM 全量推送，直接用本地 id 集合判断，
    // 不再为每个频点发 requireIsFavorite，省一次 DBus 往返。
    const bool favorite = m_freqKHz > 0
        && (m_band == QStringLiteral("AM")
                ? m_favoriteIdsAM
                : m_favoriteIdsFM).contains(
               m_band + QStringLiteral("-") + QString::number(m_freqKHz));
    if (m_currentFavorite != favorite) {
        m_currentFavorite = favorite;
        emit currentFavoriteChanged();
    }
}

QStringList RadioProxy::stationLines(const QJsonValue &arrayValue)
{
    QStringList lines;
    if (!arrayValue.isArray())
        return lines;
    for (const QJsonValue &v : arrayValue.toArray()) {
        const QJsonObject o = v.toObject();
        lines << QStringLiteral("%1  %2 kHz  %3  [%4]")
                     .arg(o.value(QStringLiteral("id")).toString())
                     .arg(o.value(QStringLiteral("freqKHz")).toInt())
                     .arg(o.value(QStringLiteral("name")).toString())
                     .arg(o.value(QStringLiteral("source")).toString());
    }
    return lines;
}

void RadioProxy::handleMessage(int msg, const QJsonValue &value)
{
    // 发送者也会收到自己广播的 require* 消息；UI 只消费 update*。
    if (msg < HSRadioMsg::updateReady)
        return;

    static const QHash<int, QString> names = makeMessageNames();
    HSRADIO_LOG_INFO(hsradioCoreUi).noquote()
        << QStringLiteral("[RECV] msg=0x%1(%2) %3")
               .arg(msg, 0, 16)
               .arg(names.value(msg, QStringLiteral("unknown")))
               .arg(jsonText(value));

    const QJsonObject obj = value.toObject();
    switch (msg) {
    case HSRadioMsg::updateReady: {
        const bool ok = obj.value(QStringLiteral("ok")).toBool(false);
        if (m_ready != ok) { m_ready = ok; emit readyChanged(); }
        setStatus(ok ? QStringLiteral("Core ready") : QStringLiteral("Core not ready"));
        break;
    }
    case HSRadioMsg::updateState: {
        const QString band = obj.value(QStringLiteral("band")).toString(QStringLiteral("FM"));
        setCurrentBand(band);
        const int freq = obj.value(QStringLiteral("freqKHz")).toInt();
        if (m_freqKHz != freq) {
            m_freqKHz = freq;
            emit freqKHzChanged();
            refreshCurrentFavorite();
        }
        const bool searching = obj.value(QStringLiteral("searching")).toBool(false);
        const bool repeating = obj.value(QStringLiteral("stepRepeating")).toBool(false);
        if (m_searching != searching || m_stepRepeating != repeating) {
            m_searching = searching;
            m_stepRepeating = repeating;
            emit searchingChanged();
        }
        const bool playing = obj.value(QStringLiteral("playing")).toBool(false);
        const bool userMuted = obj.value(QStringLiteral("userMuted")).toBool(false);
        const bool hwMuted = obj.value(QStringLiteral("hardwareMuted")).toBool(true);
        const bool refresh = obj.value(QStringLiteral("signalRefreshEnabled")).toBool(false);
        if (m_playing != playing || m_userMuted != userMuted
            || m_hardwareMuted != hwMuted || m_signalRefreshEnabled != refresh) {
            m_playing = playing;
            m_userMuted = userMuted;
            m_hardwareMuted = hwMuted;
            m_signalRefreshEnabled = refresh;
            emit playStateChanged();
        }
        break;
    }
    case HSRadioMsg::updateBand: {
        setCurrentBand(obj.value(QStringLiteral("band")).toString(QStringLiteral("FM")));
        break;
    }
    case HSRadioMsg::updateFreq: {
        const int freq = obj.value(QStringLiteral("freqKHz")).toInt();
        if (m_freqKHz != freq) {
            m_freqKHz = freq;
            emit freqKHzChanged();
            refreshCurrentFavorite();
        }
        break;
    }
    case HSRadioMsg::updatePlayState: {
        const bool playing = obj.value(QStringLiteral("playing")).toBool(false);
        const bool userMuted = obj.value(QStringLiteral("userMuted")).toBool(false);
        const bool hwMuted = obj.value(QStringLiteral("hardwareMuted")).toBool(true);
        if (m_playing != playing || m_userMuted != userMuted || m_hardwareMuted != hwMuted) {
            m_playing = playing;
            m_userMuted = userMuted;
            m_hardwareMuted = hwMuted;
            emit playStateChanged();
        }
        break;
    }
    case HSRadioMsg::updateSignal: {
        m_rssi = obj.value(QStringLiteral("rssi")).toInt(0);
        m_usn = obj.value(QStringLiteral("usn")).toInt(0);
        m_wam = obj.value(QStringLiteral("wam")).toInt(0);
        m_offset = obj.value(QStringLiteral("offset")).toInt(0);
        m_modulation = obj.value(QStringLiteral("modulation")).toInt(0);
        m_stereo = obj.value(QStringLiteral("stereo")).toBool(false);
        emit signalChanged();
        break;
    }
    case HSRadioMsg::updateStationList: {
        // Core 会推 FM/AM 两份；按消息里的 band 落到对应缓存，避免互相覆盖。
        const QString listBand = obj.value(QStringLiteral("band")).toString(m_band);
        const QStringList lines = stationLines(obj.value(QStringLiteral("stations")));
        if (listBand == QStringLiteral("AM")) {
            m_stationsAM = lines;
            if (m_band == QStringLiteral("AM")) emit stationsChanged();
        } else {
            m_stationsFM = lines;
            if (m_band != QStringLiteral("AM")) emit stationsChanged();
        }
        break;
    }
    case HSRadioMsg::updateFavorites: {
        const QString listBand = obj.value(QStringLiteral("band")).toString(m_band);
        const QJsonArray favArray = obj.value(QStringLiteral("favorites")).toArray();
        const QStringList lines = stationLines(QJsonValue(favArray));
        QSet<QString> ids;
        for (const QJsonValue &v : favArray)
            ids.insert(v.toObject().value(QStringLiteral("id")).toString());
        if (listBand == QStringLiteral("AM")) {
            m_favoritesAM = lines;
            m_favoriteIdsAM = ids;
            if (m_band == QStringLiteral("AM")) emit favoritesChanged();
        } else {
            m_favoritesFM = lines;
            m_favoriteIdsFM = ids;
            if (m_band != QStringLiteral("AM")) emit favoritesChanged();
        }
        refreshCurrentFavorite();   // 收藏增删后同步当前频点的状态
        break;
    }
    case HSRadioMsg::updateIsFavorite: {
        // 只认当前频段的 id，避免旧回执把状态改错。
        const QString id = obj.value(QStringLiteral("id")).toString();
        const QString currentId = m_band + QStringLiteral("-") + QString::number(m_freqKHz);
        if (id == currentId) {
            const bool favorite = obj.value(QStringLiteral("favorite")).toBool(false);
            if (m_currentFavorite != favorite) {
                m_currentFavorite = favorite;
                emit currentFavoriteChanged();
            }
        }
        break;
    }
    case HSRadioMsg::updateConfig: {
        const QString region = obj.value(QStringLiteral("region")).toString();
        if (m_region != region) { m_region = region; emit configChanged(); }
        break;
    }
    case HSRadioMsg::updateSeekStarted: {
        const int start = obj.value(QStringLiteral("freqKHz")).toInt(0);
        if (m_seekProgressKHz != start) {
            m_seekProgressKHz = start;
            emit seekProgressChanged();
        }
        setStatus(QStringLiteral("Seek started at %1 kHz").arg(start));
        break;
    }
    case HSRadioMsg::updateSeekProgress: {
        const int freq = obj.value(QStringLiteral("freqKHz")).toInt(0);
        if (m_seekProgressKHz != freq) {
            m_seekProgressKHz = freq;
            emit seekProgressChanged();
        }
        break;
    }
    case HSRadioMsg::updateSeekFinished: {
        const int freq = obj.value(QStringLiteral("freqKHz")).toInt(0);
        if (m_seekProgressKHz != freq) {
            m_seekProgressKHz = freq;
            emit seekProgressChanged();
        }
        setStatus(QStringLiteral("Seek finished: %1 kHz, found=%2")
                      .arg(freq)
                      .arg(obj.value(QStringLiteral("found")).toBool(false)
                           ? QStringLiteral("true") : QStringLiteral("false")));
        break;
    }
    case HSRadioMsg::updateRestoreFinished:
        setStatus(QStringLiteral("Restore finished: %1 kHz")
                      .arg(obj.value(QStringLiteral("frequencyKHz")).toInt()));
        break;
    case HSRadioMsg::updateResult:
        setStatus(QStringLiteral("Result: %1 (%2)")
                      .arg(obj.value(QStringLiteral("ok")).toBool(false)
                           ? QStringLiteral("ok") : QStringLiteral("fail"))
                      .arg(obj.value(QStringLiteral("message")).toString()));
        break;
    case HSRadioMsg::updateError:
        setStatus(QStringLiteral("Error: %1")
                      .arg(obj.value(QStringLiteral("message")).toString()));
        break;
    default:
        break;
    }
}

bool RadioProxy::ready(void) const { return m_ready; }
QString RadioProxy::band(void) const { return m_band; }
int RadioProxy::freqKHz(void) const { return m_freqKHz; }
bool RadioProxy::playing(void) const { return m_playing; }
bool RadioProxy::userMuted(void) const { return m_userMuted; }
bool RadioProxy::hardwareMuted(void) const { return m_hardwareMuted; }
bool RadioProxy::searching(void) const { return m_searching; }
int RadioProxy::seekProgressKHz(void) const { return m_seekProgressKHz; }
bool RadioProxy::stepRepeating(void) const { return m_stepRepeating; }
bool RadioProxy::signalRefreshEnabled(void) const { return m_signalRefreshEnabled; }
int RadioProxy::rssi(void) const { return m_rssi; }
int RadioProxy::usn(void) const { return m_usn; }
int RadioProxy::wam(void) const { return m_wam; }
int RadioProxy::offset(void) const { return m_offset; }
int RadioProxy::modulation(void) const { return m_modulation; }
bool RadioProxy::stereo(void) const { return m_stereo; }
QStringList RadioProxy::stations(void) const
{
    return m_band == QStringLiteral("AM") ? m_stationsAM : m_stationsFM;
}
QStringList RadioProxy::favorites(void) const
{
    return m_band == QStringLiteral("AM") ? m_favoritesAM : m_favoritesFM;
}
QString RadioProxy::region(void) const { return m_region; }
QString RadioProxy::status(void) const { return m_status; }
bool RadioProxy::currentFavorite(void) const { return m_currentFavorite; }

void RadioProxy::play(void) { sendRequest(HSRadioMsg::requirePlay); }
void RadioProxy::stop(void) { sendRequest(HSRadioMsg::requireStop); }
void RadioProxy::restore(void) { sendRequest(HSRadioMsg::requireRestore); }
void RadioProxy::factoryReset(void) { sendRequest(HSRadioMsg::requireFactoryReset); }
void RadioProxy::setBand(const QString &b)
{
    sendRequest(HSRadioMsg::requireSetBand,
                QJsonObject{{QStringLiteral("band"), b.trimmed().toUpper()}});
}
void RadioProxy::setFrequency(int f) { sendRequest(HSRadioMsg::requireSetFreq, QJsonObject{{QStringLiteral("freqKHz"), f}}); }
void RadioProxy::tuneUp(void) { sendRequest(HSRadioMsg::requireTuneUp); }
void RadioProxy::tuneDown(void) { sendRequest(HSRadioMsg::requireTuneDown); }
void RadioProxy::setMute(bool muted) { sendRequest(HSRadioMsg::requireSetMute, QJsonObject{{QStringLiteral("mute"), muted}}); }
void RadioProxy::refreshSignal(void) { sendRequest(HSRadioMsg::requireRefreshSignal); }
void RadioProxy::seek(bool upward, const QString &m)
{
    sendRequest(HSRadioMsg::requireSeek,
                QJsonObject{{QStringLiteral("up"), upward},
                            {QStringLiteral("mode"), m.trimmed().toLower()}});
}
void RadioProxy::seekCancelAfter(bool upward, const QString &m, int afterMs)
{
    seek(upward, m);
    // UI 侧定时补发取消，调试 SEEK-04 取消路径；Core 侧 cancelSeek 在队列中立即生效。
    const int delay = afterMs > 0 ? afterMs : 300;
    QTimer::singleShot(delay, this, [this, delay]() {
        setStatus(QStringLiteral("Cancel requested after %1 ms").arg(delay));
        sendRequest(HSRadioMsg::requireStopSeek);
    });
}
void RadioProxy::stopSeek(void) { sendRequest(HSRadioMsg::requireStopSeek); }
void RadioProxy::startStepRepeat(bool upward)
{
    sendRequest(HSRadioMsg::requireStepRepeatStart,
                QJsonObject{{QStringLiteral("up"), upward},
                            {QStringLiteral("intervalMs"), 150}});
}
void RadioProxy::stopStepRepeat(void) { sendRequest(HSRadioMsg::requireStepRepeatStop); }
void RadioProxy::addStation(int f, const QString &name)
{
    sendRequest(HSRadioMsg::requireAddStation,
                QJsonObject{{QStringLiteral("freqKHz"), f}, {QStringLiteral("name"), name}});
}
void RadioProxy::removeStation(const QString &id)
{
    sendRequest(HSRadioMsg::requireRemoveStation, QJsonObject{{QStringLiteral("id"), id}});
}
void RadioProxy::renameStation(const QString &id, const QString &name)
{
    sendRequest(HSRadioMsg::requireRenameStation,
                QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("name"), name}});
}
void RadioProxy::clearStations(const QString &b)
{
    sendRequest(HSRadioMsg::requireClearStations,
                QJsonObject{{QStringLiteral("band"), b.trimmed().toUpper()}});
}
void RadioProxy::addFavorite(int f, const QString &name)
{
    sendRequest(HSRadioMsg::requireAddFavorite,
                QJsonObject{{QStringLiteral("freqKHz"), f}, {QStringLiteral("name"), name}});
}
void RadioProxy::removeFavorite(const QString &id)
{
    sendRequest(HSRadioMsg::requireRemoveFavorite, QJsonObject{{QStringLiteral("id"), id}});
}
void RadioProxy::queryCurrentFavorite(void) { refreshCurrentFavorite(); }
void RadioProxy::quit(void)
{
    QCoreApplication::quit();
}
