#pragma once
#include <QObject>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
class DisplayBridge;

// One board speaker, latest question owns it. The original PC reply is independent.
class SpeechBridge:public QObject {
    Q_OBJECT
public:
    explicit SpeechBridge(DisplayBridge* display,QObject* parent=nullptr);
    ~SpeechBridge() override;
    void begin(const QString& id);
    void answer(const QString& id,const QString& answer,bool success);
    void cancel();
    bool busy() const;
    QJsonObject status() const;
private:
    struct Page { QString caption, voice; };
    static QList<Page> subtitles(QString text,bool muteNotes,int* mutedNotes=nullptr);
    void preparePage();
    void synthesizeLocal(QString text);
    void synthesisFailed(const QString& reason);
    void acceptPcm(QByteArray pcm);
    void startPage(QByteArray pcm);
    void resetSynthesis();
    void pump();
    void queueNextPage();
    bool sendChunk(int segment,const QByteArray& pcm,int& offset,int& chunk,int limit);
    void receive(const QJsonObject& packet);
    void state(const QString& mode,const QString& text={});
    void fail(const QString& reason);
    bool useLocal(const QString& persona) const;
    DisplayBridge* display_;
    QString id_,lastError_,stage_="idle";
    QList<Page> pages_;
    QPointer<QProcess> process_;
    QPointer<QProcess> local_;
    QString provider_,python_,worker_,runtime_,localRequest_,persona_;
    QByteArray localBuffer_;
    bool localConfigured_=false,dragonConfigured_=false,claudeConfigured_=false,ottoConfigured_=false;
    int synthesisMs_=0;
    QTemporaryDir scratch_;
    QTimer timer_;
    // Prepare one extra page and stage at most its first 24 KiB on the board.
    QByteArray pcm_,prefetchedPcm_;
    QString prefetchError_;
    int synthesisSegment_=-1;
    int segment_=0,sent_=0,received_=0,free_=0,chunk_=0,completed_=0,rendered_=0;
    int nextSent_=0,nextChunk_=0,handoffs_=0,mutedNotes_=0;
    qint64 touched_=0,totalBytes_=0;
    bool startAcknowledged_=false,announced_=false,canQueue_=false,nextAnnounced_=false;
};
