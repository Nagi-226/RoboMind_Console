#include "speech_bridge.h"
#include "display_bridge.h"
#include <QBitArray>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QUrl>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <utility>

namespace {
qint64 now(){return QDateTime::currentMSecsSinceEpoch();}
constexpr int queuePrefix=24576; // Same prebuffer as the S3.
QString escaped(const QString& text){return QString::fromLatin1(QUrl::toPercentEncoding(text));}
QProcessEnvironment speechEnvironment(){
    auto env=QProcessEnvironment::systemEnvironment();
    for(const auto& key:env.keys())if(key.startsWith("ROBOMIND_AI_")||key.startsWith("ROBOMIND_LANCHAT_")||key.startsWith("ROBOMIND_GPT_")||key.startsWith("ROBOMIND_CLAUDE_")||key.contains("API_KEY")||key.contains("TOKEN")||key.contains("PASSWORD")||key.contains("SECRET"))env.remove(key);
    return env;
}
}
QList<SpeechBridge::Page> SpeechBridge::subtitles(QString text,bool muteNotes,int* mutedNotes){
    text.replace("```","");text.replace("**","");
    // Match the board's shipped font ranges; PC keeps the original complete answer.
    text.replace(QChar(0x201c),'"');text.replace(QChar(0x201d),'"');text.replace(QChar(0x2018),'\'');text.replace(QChar(0x2019),'\'');
    text.replace(QChar(0x2014),'-');text.replace(QChar(0x2013),'-');text.replace(QChar(0x2026),"...");
    QString supported;
    for(const char32_t cp:text.toUcs4()){
        if((cp>=0x20&&cp<=0x7e)||(cp>=0x3000&&cp<=0x301f)||(cp>=0x4e00&&cp<=0x9fff)||(cp>=0xff01&&cp<=0xff5e)||cp=='\n'||cp=='\t')supported+=QChar(static_cast<char16_t>(cp));
        else if(cp=='\r')continue;
        else supported+=' ';
    }
    text=supported;
    // Match complete notes before wrapping; a note can cross lines or pages.
    QBitArray muted(text.size());
    if(muteNotes){
        QString closers;
        qsizetype start=0;
        for(qsizetype i=0;i<text.size();++i){
            const QChar c=text.at(i);
            if(c=='('||c==QChar(0xff08)){
                if(closers.isEmpty())start=i;
                closers.append(c=='('?QChar(')'):QChar(0xff09));
            }else if(!closers.isEmpty()&&c==closers.back()){
                closers.chop(1);
                if(closers.isEmpty()){
                    muted.fill(true,start,i+1);
                    if(mutedNotes)++*mutedNotes;
                }
            }
        }
    }
    // Ceil of adv_w/16 from robomind_cjk_16.c, ASCII U+0020..U+007E.
    static constexpr int ascii[]={4,6,8,9,9,15,11,5,6,6,8,9,5,6,5,7,9,9,9,9,9,9,9,9,9,9,5,5,9,9,9,8,16,10,11,11,11,10,9,11,12,5,9,11,9,13,12,12,11,12,11,10,10,12,10,15,10,9,10,6,7,6,9,9,10,9,10,9,10,9,6,9,10,5,5,9,5,15,10,10,10,10,7,8,7,10,9,13,8,9,8,6,5,6,9};
    static_assert(sizeof(ascii)/sizeof(*ascii)==95,"Board ASCII font advances");
    QList<Page> result;Page part;int width=0,line=0,characters=0;
    bool breakAfter=false;
    const auto flush=[&]{
        part.caption=part.caption.trimmed();part.voice=part.voice.trimmed();
        if(!std::any_of(part.voice.cbegin(),part.voice.cend(),[](QChar c){return c.isLetterOrNumber();}))part.voice.clear();
        if(!part.caption.isEmpty())result.append(std::move(part));
        part={};width=line=characters=0;breakAfter=false;
    };
    for(qsizetype i=0;i<text.size();++i){
        QChar c=text.at(i);
        const bool note=muted.testBit(i);
        if(c=='\n'){
            if(!note&&characters>=16){breakAfter=true;continue;}
            c=' ';
        }
        if(c=='\t')c=' ';
        // Keep a short trailing action with the spoken sentence when it fits.
        if(breakAfter&&!note&&!c.isSpace()&&!c.isPunct())flush();
        if(part.caption.isEmpty()&&c.isSpace())continue;
        const int advance=c.unicode()>=0x20&&c.unicode()<=0x7e?ascii[c.unicode()-0x20]:16;
        if(width+advance>280){if(line==0){part.caption+='\n';line=1;width=0;}else flush();}
        part.caption+=c;
        if(!note)part.voice+=c;
        width+=advance;++characters;
        if(!note&&characters>=16&&QString("。！？!?").contains(c))breakAfter=true;
    }
    flush();return result;
}
namespace {
QByteArray wavPcm(const QByteArray& wav){
    if(wav.size()<44||wav.left(4)!="RIFF"||wav.mid(8,4)!="WAVE")return {};
    bool format=false;QByteArray pcm;
    for(qsizetype offset=12;offset+8<=wav.size();){const quint32 length=qFromLittleEndian<quint32>(wav.constData()+offset+4);if(length>static_cast<quint32>(wav.size()-offset-8))return {};
        if(wav.mid(offset,4)=="fmt "){if(length<16)return {};const auto* p=wav.constData()+offset+8;format=qFromLittleEndian<quint16>(p)==1&&qFromLittleEndian<quint16>(p+2)==1&&qFromLittleEndian<quint32>(p+4)==16000&&qFromLittleEndian<quint16>(p+14)==16;}
        if(wav.mid(offset,4)=="data")pcm=wav.mid(offset+8,length);offset+=8+length+(length&1);}
    return format&&!pcm.isEmpty()&&pcm.size()%2==0&&pcm.size()<=1280000?pcm:QByteArray{};
}
}
SpeechBridge::SpeechBridge(DisplayBridge* display,QObject* parent):QObject(parent),display_(display){
    QFile config(qEnvironmentVariable("ROBOMIND_TTS_CONFIG",QCoreApplication::applicationDirPath()+"/voice-backend.json"));
    if(config.open(QIODevice::ReadOnly)&&config.size()<16384){const auto data=QJsonDocument::fromJson(config.readAll()).object();python_=data.value("python").toString();worker_=data.value("worker").toString();runtime_=data.value("runtime").toString();
        localConfigured_=QFileInfo(python_).isAbsolute()&&QFile::exists(python_)&&QFileInfo(worker_).isAbsolute()&&QFile::exists(worker_)&&QFileInfo(runtime_).isAbsolute()&&QFile::exists(runtime_+"/voice.json");
        dragonConfigured_=localConfigured_&&data.value("dragon_voice").toBool();
        claudeConfigured_=localConfigured_&&data.value("claude_voice").toBool();
        ottoConfigured_=localConfigured_&&data.value("otto_voice").toBool();}
    provider_=qEnvironmentVariable("ROBOMIND_TTS_PROVIDER","auto");
    timer_.setInterval(20);connect(&timer_,&QTimer::timeout,this,&SpeechBridge::pump);timer_.start();connect(display_,&DisplayBridge::audioStatus,this,&SpeechBridge::receive);
}
SpeechBridge::~SpeechBridge(){timer_.stop();for(auto process:{process_,local_})if(process){process->disconnect(this);process->kill();process->waitForFinished(1500);}}
void SpeechBridge::state(const QString& mode,const QString& text){if(!id_.isEmpty()){const bool sent=display_->sendMedia("ui/assistant_state",QString("id=%1;state=%2;text=%3").arg(id_,mode,escaped(text)),30000);if(mode=="thinking")announced_=sent;}}
void SpeechBridge::cancel(){
    if(!id_.isEmpty())display_->sendMedia("ui/audio_cancel","id="+id_,5000);
    resetSynthesis();
    id_.clear();pages_.clear();pcm_.clear();stage_="idle";announced_=false;
}
void SpeechBridge::begin(const QString& id){
    cancel();const auto status=display_->status();
    const auto view=status.value("view").toObject();
    if(!status.value("immersion_supported").toBool()||!view.value("immersion").toBool())return;
    persona_=view.value("persona").toString("whale");
    canQueue_=status.value("audio_queue_supported").toBool();
    id_=id;segment_=completed_=rendered_=handoffs_=mutedNotes_=0;totalBytes_=0;lastError_.clear();touched_=now();stage_="thinking";state("thinking");
    if(!status.value("pcm_supported").toBool())fail("板端扬声器尚未就绪");
}
void SpeechBridge::answer(const QString& id,const QString& answer,bool success){
    if(id!=id_||id_.isEmpty()||stage_!="thinking")return;
    if(!success){state("error",subtitles(answer,false).value(0).caption);stage_="error";lastError_="model_error";return;}
    pages_=subtitles(answer,persona_!="nagi",&mutedNotes_);
    if(pages_.isEmpty()||pages_.size()>256){fail("字幕分句超过初版上限");return;}preparePage();
}
void SpeechBridge::resetSynthesis(){
    if(auto* p=process_.data()){process_=nullptr;p->kill();}
    if(synthesisSegment_>=0){if(auto* p=local_.data()){local_=nullptr;p->kill();}}
    localRequest_.clear();synthesisSegment_=-1;prefetchedPcm_.clear();prefetchError_.clear();
    nextSent_=nextChunk_=0;nextAnnounced_=false;
}
void SpeechBridge::fail(const QString& reason){lastError_=reason;if(!id_.isEmpty())display_->sendMedia("ui/audio_cancel","id="+id_,5000);state("error",reason);pcm_.clear();pages_.clear();stage_="error";resetSynthesis();}
void SpeechBridge::synthesisFailed(const QString& reason){
    const bool lookahead=synthesisSegment_>segment_;
    resetSynthesis();
    if(lookahead)prefetchError_=reason; // Finish the current page before reporting the next page error.
    else fail(reason);
}
void SpeechBridge::acceptPcm(QByteArray pcm){
    if(pcm.isEmpty()||pcm.size()%2||pcm.size()>1280000){synthesisFailed("TTS 没有返回有效的 16kHz 单声道 PCM");return;}
    const int synthesized=std::exchange(synthesisSegment_,-1);
    if(synthesized==segment_+1){prefetchedPcm_=std::move(pcm);return;}
    if(synthesized!=segment_)return;
    startPage(std::move(pcm));
    preparePage();
}
void SpeechBridge::startPage(QByteArray pcm){
    pcm_=std::move(pcm);received_=free_=0;
    sent_=std::exchange(nextSent_,0);chunk_=std::exchange(nextChunk_,0);nextAnnounced_=false;
    startAcknowledged_=false;stage_="starting";touched_=now();
}
void SpeechBridge::synthesizeLocal(QString text){
    if(!localConfigured_){synthesisFailed("未安装本地少女声线，请切换 Windows 中文语音");return;}
    localRequest_=QUuid::createUuid().toString(QUuid::Id128);
    const QString requestId=localRequest_;
    QJsonObject payload{{"id",requestId},{"text",text}};
    if(persona_!="whale")payload.insert("voice",persona_);
    const QByteArray request=QJsonDocument(payload).toJson(QJsonDocument::Compact)+'\n';
    if(local_&&local_->state()==QProcess::Running){local_->write(request);return;}
    auto* process=new QProcess(this);local_=process;localBuffer_.clear();auto env=speechEnvironment();env.insert("PYTHONUTF8","1");
    if(QDir(runtime_+"/tmp").exists()){env.insert("TEMP",runtime_+"/tmp");env.insert("TMP",runtime_+"/tmp");}process->setProcessEnvironment(env);process->setWorkingDirectory(runtime_);
    connect(process,&QProcess::started,this,[this,process,requestId,request]{if(local_==process&&localRequest_==requestId)process->write(request);});
    connect(process,&QProcess::readyReadStandardError,this,[process]{process->readAllStandardError();});
    connect(process,&QProcess::readyReadStandardOutput,this,[this,process]{
        if(local_!=process){process->readAllStandardOutput();return;}localBuffer_+=process->readAllStandardOutput();
        if(localBuffer_.size()>1800000){if(synthesisSegment_>=0)synthesisFailed("本地语音输出超出范围");else localBuffer_.clear();return;}
        for(qsizetype end;(end=localBuffer_.indexOf('\n'))>=0;){
            const QByteArray line=localBuffer_.left(end);localBuffer_.remove(0,end+1);const auto reply=QJsonDocument::fromJson(line).object();
            if(reply.value("event").toString()=="ready")continue;
            if(localRequest_.isEmpty()||reply.value("id").toString()!=localRequest_)continue;
            localRequest_.clear();if(!reply.value("error").toString().isEmpty()||reply.value("sample_rate").toInt()!=16000){synthesisFailed("本地角色声线合成失败");return;}
            const auto decoded=QByteArray::fromBase64Encoding(reply.value("pcm").toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
            if(!decoded){synthesisFailed("本地语音数据无效");return;}synthesisMs_=reply.value("synthesis_ms").toInt();acceptPcm(decoded.decoded);
        }
    });
    connect(process,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),this,[this,process](int,QProcess::ExitStatus){process->deleteLater();if(local_==process){local_=nullptr;if(synthesisSegment_>=0)synthesisFailed("本地语音进程退出");}});
    connect(process,&QProcess::errorOccurred,this,[this,process](QProcess::ProcessError){if(local_==process){local_=nullptr;process->deleteLater();if(synthesisSegment_>=0)synthesisFailed("无法启动本地语音进程");}});
    process->start(python_,{"-u",worker_,"--runtime",runtime_});
}
bool SpeechBridge::useLocal(const QString& persona)const{
    if(persona=="nagi")return ottoConfigured_&&(provider_=="auto"||provider_=="local_vits");
    if(persona=="claude"||persona=="dragon")return (persona=="claude"?claudeConfigured_:dragonConfigured_)&&(provider_=="auto"||provider_=="local_vits");
    return provider_=="local_vits"||(provider_=="auto"&&localConfigured_);
}
void SpeechBridge::preparePage(){
    if(synthesisSegment_>=0||!prefetchedPcm_.isEmpty()||!prefetchError_.isEmpty())return;
    const int offset=pcm_.isEmpty()?0:1;
    if(offset>=pages_.size())return;
    synthesisSegment_=segment_+offset;
    if(!offset){stage_="synthesizing";touched_=now();}
    QString voiceText=pages_.at(offset).voice;
    // A page containing only an action still gets a caption, without involving TTS.
    if(voiceText.isEmpty()){acceptPcm(QByteArray(9600,'\0'));return;}
    if(useLocal(persona_)){synthesizeLocal(std::move(voiceText));return;}
    if(persona_=="nagi"){synthesisFailed("奥托声线未就绪");return;}
    if(provider_!="windows"&&provider_!="auto"&&provider_!="local_vits"){synthesisFailed("未知语音后端");return;}
#ifndef Q_OS_WIN
    synthesisFailed("当前主机没有 Windows TTS");return;
#else
    if(!scratch_.isValid()){synthesisFailed("无法创建语音临时目录");return;}
    const QString stem=QUuid::createUuid().toString(QUuid::Id128);
    const QString input=scratch_.filePath(stem+".txt"),output=scratch_.filePath(stem+".wav");QFile file(input);
    if(!file.open(QIODevice::WriteOnly)||file.write(voiceText.toUtf8())<0){synthesisFailed("无法准备语音文本");return;}file.close();QFile::remove(output);
    // Questions stay in an owned temporary file, outside process arguments and logs.
    const QString script=QString::fromLatin1(R"PS($ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Speech
$voice=New-Object System.Speech.Synthesis.SpeechSynthesizer
try {
 if(-not ($voice.GetInstalledVoices() | Where-Object { $_.Enabled -and $_.VoiceInfo.Culture.Name -eq 'zh-CN' })) { throw 'Chinese voice unavailable' }
 $voice.SelectVoiceByHints([System.Speech.Synthesis.VoiceGender]::NotSet,[System.Speech.Synthesis.VoiceAge]::NotSet,0,[System.Globalization.CultureInfo]::GetCultureInfo('zh-CN'))
 $format=New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(16000,[System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,[System.Speech.AudioFormat.AudioChannel]::Mono)
 $voice.SetOutputToWaveFile($env:ROBOMIND_TTS_OUTPUT,$format)
 $voice.Speak([IO.File]::ReadAllText($env:ROBOMIND_TTS_INPUT,[Text.Encoding]::UTF8))
 $voice.SetOutputToNull()
} finally { $voice.Dispose() }
)PS");
    QByteArray encoded;encoded.resize(script.size()*2);for(int i=0;i<script.size();++i)qToLittleEndian<quint16>(script[i].unicode(),reinterpret_cast<uchar*>(encoded.data()+i*2));
    auto* process=new QProcess(this);process_=process;auto env=speechEnvironment();
    env.insert("ROBOMIND_TTS_INPUT",input);env.insert("ROBOMIND_TTS_OUTPUT",output);process->setProcessEnvironment(env);
    const QString owner=id_;
    connect(process,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),this,[this,process,owner,output,input](int code,QProcess::ExitStatus exit){
        process->deleteLater();QFile::remove(input);if(process_!=process||id_!=owner){QFile::remove(output);return;}process_=nullptr;
        if(code!=0||exit!=QProcess::NormalExit){synthesisFailed("本机中文 TTS 合成失败");return;}
        QFile wave(output);if(!wave.open(QIODevice::ReadOnly)||wave.size()>1400000){synthesisFailed("语音输出超出范围");return;}
        auto pcm=wavPcm(wave.readAll());wave.close();QFile::remove(output);acceptPcm(std::move(pcm));
    });
    connect(process,&QProcess::errorOccurred,this,[this,process,owner,input,output](QProcess::ProcessError error){
        if(error!=QProcess::FailedToStart)return; // A crashed process is handled on exit.
        QFile::remove(input);QFile::remove(output);
        if(id_==owner&&process_==process){process_=nullptr;process->deleteLater();synthesisFailed("无法启动本机 TTS");}
    });
    process->start(QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot","C:/Windows"))+"/System32/WindowsPowerShell/v1.0/powershell.exe",{"-NoProfile","-NonInteractive","-EncodedCommand",QString::fromLatin1(encoded.toBase64())});
#endif
}
void SpeechBridge::pump(){
    if(!busy())return;
    const auto info=display_->status();const auto view=info.value("view").toObject();
    if(!info.value("terminal_ready").toBool()||!view.value("immersion").toBool()||persona_!=view.value("persona").toString("whale")){cancel();return;}
    if(now()-touched_>(stage_=="thinking"?150000:45000)){fail("语音播放或合成超时");return;}
    if(!announced_){state("thinking");return;} // Preserve thinking -> start order under TCP backpressure.
    if(stage_=="starting"){
        if(display_->sendMedia("ui/audio_start",QString("id=%1;seq=%2;bytes=%3;text=%4").arg(id_).arg(segment_).arg(pcm_.size()).arg(escaped(pages_.first().caption)),30000)){stage_="waiting_start";touched_=now();}
        return;
    }
    if(stage_!="streaming"||!startAcknowledged_)return;
    for(int batch=0;batch<8&&sent_<pcm_.size();++batch){
        const int limit=static_cast<int>(pcm_.size());
        if(free_-(sent_-received_)<qMin(768,limit-sent_)||!sendChunk(segment_,pcm_,sent_,chunk_,limit))return;
    }
    queueNextPage();
}
bool SpeechBridge::sendChunk(int segment,const QByteArray& pcm,int& offset,int& chunk,int limit){
    const int count=qMin(768,limit-offset);
    if(!display_->sendMedia("ui/audio_chunk",QString("id=%1;segment=%2;seq=%3;data=%4").arg(id_).arg(segment).arg(chunk).arg(QString::fromLatin1(pcm.mid(offset,count).toBase64())),30000))return false;
    offset+=count;++chunk;return true;
}
void SpeechBridge::queueNextPage(){
    if(!canQueue_||sent_!=pcm_.size()||prefetchedPcm_.isEmpty())return;
    const int limit=qMin(queuePrefix,static_cast<int>(prefetchedPcm_.size()));
    if(!nextAnnounced_){
        // All current PCM is ahead of this metadata on TCP. Reserve the entire prefix
        // against the last reported free space before sending any of it.
        if(free_-(sent_-received_)<limit)return;
        if(!display_->sendMedia("ui/audio_queue",QString("id=%1;seq=%2;bytes=%3;text=%4").arg(id_).arg(segment_+1).arg(prefetchedPcm_.size()).arg(escaped(pages_.at(1).caption)),30000))return;
        nextAnnounced_=true;
    }
    for(int batch=0;batch<8&&nextSent_<limit;++batch)
        if(!sendChunk(segment_+1,prefetchedPcm_,nextSent_,nextChunk_,limit))return;
}
void SpeechBridge::receive(const QJsonObject& packet){
    if(id_.isEmpty()||packet.value("id").toString()!=id_||packet.value("segment").toInt(-1)!=segment_)return;
    if(packet.value("cancelled").toBool()){cancel();return;}
    const auto error=packet.value("error").toString();if(!error.isEmpty()){fail("板端语音反馈："+error);return;}
    const int received=packet.value("received").toInt(-1),available=packet.value("free").toInt(-1);
    if(received<0||received>sent_||available<0||available>65536)return;
    touched_=now();received_=received;free_=available;
    if(stage_=="waiting_start"){startAcknowledged_=true;stage_="streaming";}
    if(stage_=="streaming"&&packet.value("done").toBool()&&sent_==pcm_.size()&&packet.value("played").toInteger()==pcm_.size()){
        if(canQueue_&&!packet.value("rendered").toBool())return; // LCD acknowledgement can follow short audio.
        if(packet.value("rendered").toBool())++rendered_;
        if(packet.value("handoff").toInt()==1)++handoffs_;
        totalBytes_+=pcm_.size();++completed_;++segment_;pages_.removeFirst();pcm_.clear();
        if(pages_.isEmpty()){state("idle");stage_="complete";return;}
        if(!prefetchError_.isEmpty()){const auto error=prefetchError_;fail(error);return;}
        if(!prefetchedPcm_.isEmpty()){
            startPage(std::exchange(prefetchedPcm_,QByteArray{}));
            preparePage();
        }else{
            stage_="synthesizing";
            preparePage();
        }
    }
}
bool SpeechBridge::busy()const{return !id_.isEmpty()&&stage_!="idle"&&stage_!="complete"&&stage_!="error";}
QJsonObject SpeechBridge::status()const{
    const auto persona=display_->status().value("view").toObject().value("persona").toString("whale");
    const bool local=useLocal(persona);
    const auto voice=persona=="nagi"?(local?"奥托主教风格（本地 ZipVoice）":"未配置"):
        !local?"Windows zh-CN":persona=="claude"?"琴团长风格（本地 VITS）":
        persona=="dragon"?"优菈风格（本地 VITS）":"派蒙风格少女（本地 VITS）";
    return {{"stage",stage_},{"active_id",id_},{"segment",segment_},{"completed_segments",completed_},{"rendered_segments",rendered_},{"pcm_bytes",totalBytes_},{"next_page_ready",!prefetchedPcm_.isEmpty()},{"continuous_handoffs",handoffs_},{"muted_notes",mutedNotes_},{"last_error",lastError_},{"voice",voice},{"provider",local?(persona=="nagi"?"local_zipvoice":"local_vits"):persona=="nagi"?"none":"windows"},{"local_available",localConfigured_},{"dragon_voice_available",dragonConfigured_},{"claude_voice_available",claudeConfigured_},{"otto_voice_available",useLocal("nagi")},{"synthesis_ms",synthesisMs_}};
}
