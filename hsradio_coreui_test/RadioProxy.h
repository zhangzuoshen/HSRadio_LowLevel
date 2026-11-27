#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QString>
#include <QStringList>

#include "HSMWatcher.h"

// UI 端消息代理：只通过平台消息框架收发 Group::Radio 上的 HSRadioMsg 消息，
// 不持有任何服务端实现。按参考 RadioProxy 的形态暴露 Q_PROPERTY / Q_INVOKABLE，
// 用 setContextProperty("Radio", &proxy) 即可被 QML 直接访问。
class RadioProxy : public HSMWatcher
{
    Q_OBJECT

    Q_PROPERTY(bool        ready                READ ready                NOTIFY readyChanged)
    Q_PROPERTY(QString     band                 READ band                 NOTIFY bandChanged)
    Q_PROPERTY(int         freqKHz              READ freqKHz              NOTIFY freqKHzChanged)
    Q_PROPERTY(bool        playing              READ playing              NOTIFY playStateChanged)
    Q_PROPERTY(bool        userMuted            READ userMuted            NOTIFY playStateChanged)
    Q_PROPERTY(bool        hardwareMuted        READ hardwareMuted        NOTIFY playStateChanged)
    Q_PROPERTY(bool        searching            READ searching            NOTIFY searchingChanged)
    Q_PROPERTY(int         seekProgressKHz      READ seekProgressKHz      NOTIFY seekProgressChanged)
    Q_PROPERTY(bool        stepRepeating        READ stepRepeating        NOTIFY searchingChanged)
    Q_PROPERTY(bool        signalRefreshEnabled READ signalRefreshEnabled NOTIFY playStateChanged)
    Q_PROPERTY(int         rssi                 READ rssi                 NOTIFY signalChanged)
    Q_PROPERTY(int         usn                  READ usn                  NOTIFY signalChanged)
    Q_PROPERTY(int         wam                  READ wam                  NOTIFY signalChanged)
    Q_PROPERTY(int         offset               READ offset               NOTIFY signalChanged)
    Q_PROPERTY(int         modulation           READ modulation           NOTIFY signalChanged)
    Q_PROPERTY(bool        stereo               READ stereo               NOTIFY signalChanged)
    Q_PROPERTY(QStringList stations             READ stations             NOTIFY stationsChanged)
    Q_PROPERTY(QStringList favorites            READ favorites            NOTIFY favoritesChanged)
    Q_PROPERTY(QString     region               READ region               NOTIFY configChanged)
    Q_PROPERTY(QString     status               READ status               NOTIFY statusChanged)
    Q_PROPERTY(bool        currentFavorite      READ currentFavorite      NOTIFY currentFavoriteChanged)

public:
    explicit RadioProxy(QObject *parent = Q_NULLPTR);

    // 不要 override name()：框架按 (group, name) 建 channel，
    // 而 send() 用 chan(group, "") 查找，非空 name 会导致发送失败。
    int groupID(void) override;
    QVector<int> listenedGroups(void) override;

    void onLoaded(void) override;
    void onMessage(int msg, const QJsonValue &value) override;
    void onMessage(int id, int msg, const QJsonValue &value) override;

    // —— 属性读接口 ——
    bool        ready(void) const;
    QString     band(void) const;
    int         freqKHz(void) const;
    bool        playing(void) const;
    bool        userMuted(void) const;
    bool        hardwareMuted(void) const;
    bool        searching(void) const;
    int         seekProgressKHz(void) const;
    bool        stepRepeating(void) const;
    bool        signalRefreshEnabled(void) const;
    int         rssi(void) const;
    int         usn(void) const;
    int         wam(void) const;
    int         offset(void) const;
    int         modulation(void) const;
    bool        stereo(void) const;
    QStringList stations(void) const;
    QStringList favorites(void) const;
    QString     region(void) const;
    QString     status(void) const;
    bool        currentFavorite(void) const;

    // —— QML 可调用的操作 ——
    Q_INVOKABLE void play(void);
    Q_INVOKABLE void stop(void);
    Q_INVOKABLE void restore(void);
    Q_INVOKABLE void factoryReset(void);
    Q_INVOKABLE void setBand(const QString &band);
    Q_INVOKABLE void setFrequency(int freqKHz);
    Q_INVOKABLE void tuneUp(void);
    Q_INVOKABLE void tuneDown(void);
    Q_INVOKABLE void setMute(bool muted);
    Q_INVOKABLE void refreshSignal(void);
    Q_INVOKABLE void seek(bool upward, const QString &mode);
    Q_INVOKABLE void seekCancelAfter(bool upward, const QString &mode, int afterMs);
    Q_INVOKABLE void stopSeek(void);
    Q_INVOKABLE void startStepRepeat(bool upward);
    Q_INVOKABLE void stopStepRepeat(void);
    Q_INVOKABLE void addStation(int freqKHz, const QString &name);
    Q_INVOKABLE void removeStation(const QString &id);
    Q_INVOKABLE void renameStation(const QString &id, const QString &name);
    Q_INVOKABLE void clearStations(const QString &band);
    Q_INVOKABLE void addFavorite(int freqKHz, const QString &name);
    Q_INVOKABLE void removeFavorite(const QString &id);
    Q_INVOKABLE void queryCurrentFavorite(void);
    Q_INVOKABLE void quit(void);

signals:
    void readyChanged(void);
    void bandChanged(void);
    void freqKHzChanged(void);
    void playStateChanged(void);
    void searchingChanged(void);
    void seekProgressChanged(void);
    void signalChanged(void);
    void stationsChanged(void);
    void favoritesChanged(void);
    void configChanged(void);
    void statusChanged(void);
    void currentFavoriteChanged(void);

private:
    void sendRequest(int msg, const QJsonObject &args = QJsonObject());
    void handleMessage(int msg, const QJsonValue &value);
    void setStatus(const QString &text);
    void setCurrentBand(const QString &band);
    void refreshCurrentFavorite(void);
    static QStringList stationLines(const QJsonValue &arrayValue);

    quint64 m_nextReqId = 0;
    bool m_ready = false;
    QString m_band = QStringLiteral("FM");
    int  m_freqKHz = 0;
    bool m_playing = false;
    bool m_userMuted = false;
    bool m_hardwareMuted = true;   // 开机强制静音
    bool m_searching = false;
    int  m_seekProgressKHz = 0;
    bool m_stepRepeating = false;
    bool m_signalRefreshEnabled = false;
    int  m_rssi = 0;
    int  m_usn = 0;
    int  m_wam = 0;
    int  m_offset = 0;
    int  m_modulation = 0;
    bool m_stereo = false;
    // Core 会同时推送 FM/AM 两个频段的列表；分别保存，按当前波段对外呈现。
    QStringList m_stationsFM;
    QStringList m_stationsAM;
    QStringList m_favoritesFM;
    QStringList m_favoritesAM;
    // 收藏 id 集合（与展示文本分开保存），供本地判断当前频率是否已收藏。
    QSet<QString> m_favoriteIdsFM;
    QSet<QString> m_favoriteIdsAM;
    QString m_region;
    QString m_status;
    bool m_currentFavorite = false;
};
