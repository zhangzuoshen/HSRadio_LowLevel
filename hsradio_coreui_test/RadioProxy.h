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

    // —— 属性（QML 用 Radio.xxx 读取）——
    // Core 是否就绪（requireReady 握手结果）
    Q_PROPERTY(bool        ready                READ ready                NOTIFY readyChanged)
    // 当前波段，"FM" 或 "AM"
    Q_PROPERTY(QString     band                 READ band                 NOTIFY bandChanged)
    // 当前频率，单位 kHz（项目统一口径）
    Q_PROPERTY(int         freqKHz              READ freqKHz              NOTIFY freqKHzChanged)
    // 是否处于播放（音源工作）状态
    Q_PROPERTY(bool        playing              READ playing              NOTIFY playStateChanged)
    // 用户静音意愿（手动静音开关，与 play/stop 无关）
    Q_PROPERTY(bool        userMuted            READ userMuted            NOTIFY playStateChanged)
    // 硬件实际静音状态 = !playing || userMuted
    Q_PROPERTY(bool        hardwareMuted        READ hardwareMuted        NOTIFY playStateChanged)
    // 是否正在搜台
    Q_PROPERTY(bool        searching            READ searching            NOTIFY searchingChanged)
    // 搜台当前扫描频点，kHz（仅 searching 为 true 时有意义）
    Q_PROPERTY(int         seekProgressKHz      READ seekProgressKHz      NOTIFY seekProgressChanged)
    // 是否正在长按连续步进
    Q_PROPERTY(bool        stepRepeating        READ stepRepeating        NOTIFY searchingChanged)
    // Core 是否开启 800ms 信号轮询（退出音源时关闭）
    Q_PROPERTY(bool        signalRefreshEnabled READ signalRefreshEnabled NOTIFY playStateChanged)
    // 接收信号强度 RSSI
    Q_PROPERTY(int         rssi                 READ rssi                 NOTIFY signalChanged)
    // 信噪比相关指标 USN
    Q_PROPERTY(int         usn                  READ usn                  NOTIFY signalChanged)
    // 信噪比相关指标 WAM
    Q_PROPERTY(int         wam                  READ wam                  NOTIFY signalChanged)
    // 频偏 OFFSET
    Q_PROPERTY(int         offset               READ offset               NOTIFY signalChanged)
    // 解调质量 MODULATION（AM 判台用）
    Q_PROPERTY(int         modulation           READ modulation           NOTIFY signalChanged)
    // 立体声指示
    Q_PROPERTY(bool        stereo               READ stereo               NOTIFY signalChanged)
    // 当前波段的电台列表（展示文本行）
    Q_PROPERTY(QStringList stations             READ stations             NOTIFY stationsChanged)
    // 当前波段的收藏列表（展示文本行）
    Q_PROPERTY(QStringList favorites            READ favorites            NOTIFY favoritesChanged)
    // 地区配置，如 "CN"
    Q_PROPERTY(QString     region               READ region               NOTIFY configChanged)
    // 最近一条操作/错误状态文本
    Q_PROPERTY(QString     status               READ status               NOTIFY statusChanged)
    // 当前频率是否已收藏（由本地 FM/AM 收藏 id 集合判断）
    Q_PROPERTY(bool        currentFavorite      READ currentFavorite      NOTIFY currentFavoriteChanged)

public:
    // 构造；调用方需随后用 HSMConnecter::regist(&proxy) 接入平台消息框架。
    explicit RadioProxy(QObject *parent = Q_NULLPTR);

    // 不要 override name()：框架按 (group, name) 建 channel，
    // 而 send() 用 chan(group, "") 查找，非空 name 会导致发送失败。
    int groupID(void) override;                  // 本代理的发送组：Group::Radio
    QVector<int> listenedGroups(void) override;  // 监听组：仅 Group::Radio

    void onLoaded(void) override;                // 框架注册完成回调：延迟 500ms 发 requireReady
    void onMessage(int msg, const QJsonValue &value) override;         // 本组通知入口
    void onMessage(int id, int msg, const QJsonValue &value) override; // 带组 id 的通知入口，非 Radio 组忽略

    // —— 属性读接口（与上面 Q_PROPERTY 一一对应）——
    bool        ready(void) const;                // Core 是否就绪
    QString     band(void) const;                 // 当前波段
    int         freqKHz(void) const;              // 当前频率 kHz
    bool        playing(void) const;              // 是否播放
    bool        userMuted(void) const;            // 用户静音意愿
    bool        hardwareMuted(void) const;        // 硬件实际静音
    bool        searching(void) const;            // 是否搜台中
    int         seekProgressKHz(void) const;      // 搜台当前频点 kHz
    bool        stepRepeating(void) const;        // 是否连调中
    bool        signalRefreshEnabled(void) const; // 信号轮询是否开启
    int         rssi(void) const;                 // RSSI
    int         usn(void) const;                  // USN
    int         wam(void) const;                  // WAM
    int         offset(void) const;               // OFFSET
    int         modulation(void) const;           // MODULATION
    bool        stereo(void) const;               // 立体声
    QStringList stations(void) const;             // 当前波段电台列表
    QStringList favorites(void) const;            // 当前波段收藏列表
    QString     region(void) const;               // 地区
    QString     status(void) const;               // 状态文本
    bool        currentFavorite(void) const;      // 当前频率是否已收藏

    // —— QML 可调用的操作 ——
    Q_INVOKABLE void play(void);                  // 进入收音音源（requirePlay）
    Q_INVOKABLE void stop(void);                  // 退出收音音源（requireStop）
    Q_INVOKABLE void restore(void);               // 恢复上次状态（requireRestore，异步）
    Q_INVOKABLE void factoryReset(void);          // 恢复出厂（requireFactoryReset）
    Q_INVOKABLE void setBand(const QString &band);// 切换波段，参数 "FM"/"AM"
    Q_INVOKABLE void setFrequency(int freqKHz);   // 设置频点，单位 kHz
    Q_INVOKABLE void tuneUp(void);                // 步进 +1（requireTuneUp）
    Q_INVOKABLE void tuneDown(void);              // 步进 -1（requireTuneDown）
    Q_INVOKABLE void setMute(bool muted);         // 设置用户静音意愿
    Q_INVOKABLE void refreshSignal(void);         // 手动刷新一次信号质量
    Q_INVOKABLE void seek(bool upward, const QString &mode); // 搜台，mode 为 "full"/"next"
    Q_INVOKABLE void seekCancelAfter(bool upward, const QString &mode, int afterMs); // 搜台并在 afterMs 后自动取消（调试取消路径）
    Q_INVOKABLE void stopSeek(void);              // 立即取消搜台
    Q_INVOKABLE void startStepRepeat(bool upward);// 开始长按连续步进（UI 按下时调用）
    Q_INVOKABLE void stopStepRepeat(void);        // 停止连续步进（UI 松开时调用）
    Q_INVOKABLE void addStation(int freqKHz, const QString &name); // 添加电台到当前波段列表
    Q_INVOKABLE void removeStation(const QString &id);            // 按 id 删除电台
    Q_INVOKABLE void renameStation(const QString &id, const QString &name); // 按 id 重命名电台
    Q_INVOKABLE void clearStations(const QString &band);          // 清空指定波段电台列表
    Q_INVOKABLE void addFavorite(int freqKHz, const QString &name); // 添加收藏（可挂不在列表的频点）
    Q_INVOKABLE void removeFavorite(const QString &id);            // 按 id 删除收藏
    Q_INVOKABLE void queryCurrentFavorite(void);  // 用本地收藏 id 集合重算 currentFavorite
    Q_INVOKABLE void quit(void);                  // 退出 UI 程序

signals:
    void readyChanged(void);              // 就绪状态变化
    void bandChanged(void);               // 波段变化
    void freqKHzChanged(void);            // 频率变化
    void playStateChanged(void);          // 播放/静音/刷新开关变化
    void searchingChanged(void);          // 搜台/连调状态变化
    void seekProgressChanged(void);       // 搜台扫描频点变化
    void signalChanged(void);             // 信号质量字段变化
    void stationsChanged(void);           // 当前波段电台列表变化
    void favoritesChanged(void);          // 当前波段收藏列表变化
    void configChanged(void);             // 配置（region 等）变化
    void statusChanged(void);             // 状态文本变化
    void currentFavoriteChanged(void);    // 当前频率收藏状态变化

private:
    void sendRequest(int msg, const QJsonObject &args = QJsonObject()); // 发请求并自动补 reqId
    void handleMessage(int msg, const QJsonValue &value);               // 解析 update* 并更新属性
    void setStatus(const QString &text);                                 // 更新状态栏文本
    void setCurrentBand(const QString &band);                            // 切波段并刷新列表绑定
    void refreshCurrentFavorite(void);                                   // 本地重算 currentFavorite
    static QStringList stationLines(const QJsonValue &arrayValue);      // 台站 JSON 数组 → 展示文本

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
