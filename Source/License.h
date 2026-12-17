#pragma once
#include <juce_cryptography/juce_cryptography.h>
#include <juce_events/juce_events.h>
#include "LicensePublicKey.h"
#include "LicenseConfig.h"
#include "TrialLicense.h"
#include "NativeSecurity.h"

namespace r7license {

inline juce::String deviceCodeFromSystemId(const juce::String& systemId,const juce::String& platform) {
    const auto id=systemId.trim().toLowerCase();
    if(id.isEmpty()||id.removeCharacters("-").containsOnly("0")||id.removeCharacters("-").containsOnly("f"))return {};
    const auto payload="R7Verb|device|2|"+platform+"|"+id;
    const auto digest=juce::SHA256(payload.toRawUTF8(),size_t(payload.getNumBytesAsUTF8())).toHexString();
    juce::BigInteger number;number.parseString(digest.substring(0,32),16);
    const auto body="2"+number.toString(10,39);
    const auto checksum=juce::SHA256(body.toRawUTF8(),size_t(body.getNumBytesAsUTF8())).toHexString().substring(0,4).getHexValue32()%97;
    return body+juce::String(checksum).paddedLeft('0',2);
}
inline juce::String canonicalDeviceCode(const juce::String& input) {
    if(input.length()>64)return {};
    const auto code=input.removeCharacters(" -\r\n\t");
    if(code.length()!=42||code[0]!='2'||!code.containsOnly("0123456789"))return {};
    const auto body=code.substring(0,40);
    juce::BigInteger value,maximum;value.parseString(body.substring(1),10);maximum.parseString("ffffffffffffffffffffffffffffffff",16);
    if(value>maximum)return {};
    const auto checksum=juce::SHA256(body.toRawUTF8(),size_t(body.getNumBytesAsUTF8())).toHexString().substring(0,4).getHexValue32()%97;
    return code.substring(40)==juce::String(checksum).paddedLeft('0',2)?code:juce::String();
}
inline juce::String localDeviceCode() {
#if JUCE_MAC
    return deviceCodeFromSystemId(juce::SystemStats::getUniqueDeviceID(),"mac");
#elif JUCE_WINDOWS
    return deviceCodeFromSystemId(juce::SystemStats::getUniqueDeviceID(),"win");
#else
    return deviceCodeFromSystemId(juce::SystemStats::getUniqueDeviceID(),"other");
#endif
}
inline juce::String displayDeviceCode(const juce::String& code) {
    juce::String result;for(int i=0;i<code.length();i+=6){if(i)result+="-";result+=code.substring(i,i+6);}return result;
}
inline juce::String canonicalOnlineKey(const juce::String& input) {
    if(input.length()>64)return {};
    const auto key=input.removeCharacters(" -\r\n\t").toUpperCase();
    return key.length()==20&&key.startsWith("VERB")&&key.substring(4).containsOnly("0123456789ABCDEFGHJKMNPQRSTVWXYZ")?key:juce::String();
}
inline bool verifyLicense(const juce::String& input,const juce::String& deviceCode,const char* publicModulus=licenseModulus) {
    if(input.length()>1024)return false;
    const auto key=input.trim();
    const auto device=canonicalDeviceCode(deviceCode);
    if(key.length()!=596||!key.startsWith("RV2.")||device.isEmpty())return false;
    const auto id=key.substring(4,40),boundDevice=key.substring(41,83),signature=key.substring(84);
    if(key[40]!='.'||key[83]!='.'||boundDevice!=device||!id.containsOnly("0123456789abcdef-")||juce::Uuid(id).toDashedString()!=id
       ||signature.length()!=512||!signature.containsOnly("0123456789abcdef"))return false;
    const auto payload="R7Verb|2|"+id+"|"+boundDevice;
    const auto hash=juce::SHA256(payload.toRawUTF8(),size_t(payload.getNumBytesAsUTF8())).toHexString();
    juce::String em="0001";for(int i=0;i<202;++i)em+="ff";
    em+="003031300d060960864801650304020105000420"+hash;
    juce::BigInteger value,modulus,exponent,expected;
    value.parseString(signature,16);modulus.parseString(publicModulus,16);
    if(value.isZero()||value>=modulus)return false;
    exponent=65537;expected.parseString(em,16);value.exponentModulo(exponent,modulus);
    return value==expected;
}

class LicenseRequest final : private juce::Thread {
public:
    LicenseRequest(juce::String endpoint,juce::String key,juce::String code):Thread("R7 activation"),api(std::move(endpoint)),shortKey(std::move(key)),device(std::move(code)){startThread();}
    ~LicenseRequest() override {signalThreadShouldExit();std::shared_ptr<juce::WebInputStream> s;{const juce::ScopedLock l(lock);s=stream;}if(s)s->cancel();stopThread(-1);}
    std::atomic<bool> done{false};
    juce::String license,error;
private:
    juce::String api,shortKey,device;
    juce::CriticalSection lock;
    std::shared_ptr<juce::WebInputStream> stream;
    void run() override {
        auto object=std::make_unique<juce::DynamicObject>();object->setProperty("product","R7Verb");object->setProperty("protocol",2);object->setProperty("key",shortKey);object->setProperty("device",device);object->setProperty("platform",rainlinetrial::platformName());
        auto s=std::make_shared<juce::WebInputStream>(juce::URL(api).withPOSTData(juce::JSON::toString(juce::var(object.release()),true)),true);
        s->withCustomRequestCommand("POST").withExtraHeaders("Content-Type: application/json\r\nAccept: application/json\r\n").withConnectionTimeout(8000).withNumRedirectsToFollow(0);
        {const juce::ScopedLock l(lock);stream=s;}
        if(threadShouldExit()){s->cancel();done.store(true,std::memory_order_release);return;}
        if(!s->connect(nullptr))error="Cannot connect to activation server. Try again or use Offline.";
        else if(s->getStatusCode()!=200) {
            switch(s->getStatusCode()) {
                case 403:error="Invalid or disabled key. Check your purchase email.";break;
                case 409:error="Device limit reached. Manage devices at rainlinemusic.com/account.";break;
                case 429:error="Too many attempts. Try again in a minute.";break;
                case 503:error="Activation server is temporarily unavailable. Try again later.";break;
                default:error="Online activation failed. Try again or use Offline.";break;
            }
        }
        else {
            juce::MemoryOutputStream body;std::array<char,512> buffer{};
            while(!threadShouldExit()&&!s->isExhausted()&&body.getDataSize()<=8192){const auto n=s->read(buffer.data(),int(buffer.size()));if(n<=0)break;body.write(buffer.data(),size_t(n));}
            if(threadShouldExit())error="Activation cancelled.";
            else if(s->isError()||body.getDataSize()>8192)error="Invalid activation response.";
            else {const auto json=juce::JSON::parse(body.toString());if(auto* result=json.getDynamicObject()){
                const auto token=result->getProperty("license").toString();
                if(result->getProperty("valid").isBool() && bool(result->getProperty("valid"))
                   && result->getProperty("product").toString()=="R7Verb"
                   && result->getProperty("license_file").toString()==token
                   && result->getProperty("license_id").toString()==token.substring(4,40))license=token;
            }if(license.isEmpty())error="Invalid activation response.";}
        }
        done.store(true,std::memory_order_release);
    }
};

enum class VerificationResult { offline, valid, revoked };
inline VerificationResult verificationResult(const juce::var& json,const juce::String& token,
                                             const juce::String& device,int status) {
    if(status!=200)return VerificationResult::offline;
    auto* o=json.getDynamicObject();
    if(o==nullptr||!o->getProperty("valid").isBool())return VerificationResult::offline;
    const auto digest=juce::SHA256(token.toRawUTF8(),size_t(token.getNumBytesAsUTF8())).toHexString();
    if(o->getProperty("license_id").toString()!=token.substring(4,40)
       ||o->getProperty("device").toString()!=device
       ||o->getProperty("token_hash").toString()!=digest)return VerificationResult::offline;
    if(bool(o->getProperty("valid")))return status==200?VerificationResult::valid:VerificationResult::offline;
    return o->getProperty("error").toString()=="revoked"?VerificationResult::revoked:VerificationResult::offline;
}
inline bool verificationRevoked(const juce::var& json,const juce::String& token,
                                const juce::String& device,int status) {
    return verificationResult(json,token,device,status)==VerificationResult::revoked;
}
inline bool licenseMarkedRevoked(const juce::String& token,const juce::String& marker) {
    return marker.isNotEmpty()&&marker==juce::SHA256(token.toRawUTF8(),size_t(token.getNumBytesAsUTF8())).toHexString();
}
class LicenseVerification final : private juce::Thread {
public:
    LicenseVerification(juce::String endpoint,juce::String value,juce::String code)
        : Thread("R7 verification"),token(std::move(value)),api(std::move(endpoint)),device(std::move(code)) { startThread(); }
    ~LicenseVerification() override {
        signalThreadShouldExit(); std::shared_ptr<juce::WebInputStream> s;
        { const juce::ScopedLock l(lock); s=stream; } if(s)s->cancel();stopThread(-1);
    }
    const juce::String token;
    std::atomic<bool> done{false}; VerificationResult result=VerificationResult::offline;
private:
    juce::String api,device; juce::CriticalSection lock;
    std::shared_ptr<juce::WebInputStream> stream;
    void run() override {
        auto o=std::make_unique<juce::DynamicObject>();o->setProperty("token",token);o->setProperty("device",device);o->setProperty("platform",rainlinetrial::platformName());
        auto s=std::make_shared<juce::WebInputStream>(juce::URL(api).withPOSTData(juce::JSON::toString(juce::var(o.release()),true)),true);
        s->withCustomRequestCommand("POST").withExtraHeaders("Content-Type: application/json\r\nAccept: application/json\r\n").withConnectionTimeout(3000).withNumRedirectsToFollow(0);
        {const juce::ScopedLock l(lock);stream=s;}
        if(!threadShouldExit()&&s->connect(nullptr)) {
            const auto status=s->getStatusCode();juce::MemoryOutputStream body;std::array<char,512> buffer{};
            while(!threadShouldExit()&&!s->isExhausted()&&body.getDataSize()<=8192){const auto n=s->read(buffer.data(),int(buffer.size()));if(n<=0)break;body.write(buffer.data(),size_t(n));}
            if(!threadShouldExit()&&!s->isError()&&s->isExhausted()&&body.getDataSize()<=8192)
                result=verificationResult(juce::JSON::parse(body.toString()),token,device,status);
        }
        done.store(true,std::memory_order_release);
    }
};
class LicenseState : private juce::Timer {
    friend struct rainlinetrial::StateTestAccess;
    friend struct ::R7LicenseTestAccess;
public:
    std::atomic<bool> active{false};
    const juce::String deviceCode=localDeviceCode();
    static juce::File file() {return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("RainlineMusic/R7 Verb/license.key");}
    LicenseState(){refresh();verificationWanted.store(true);startTimer(100);}

    struct AudioPermit {
        uint64_t paid=0,trial=0,module=0;
        bool accepts() const noexcept {return module==0x4738da10f6a2c159ull&&(paid==0xf286b143d7390ea5ull||trial==0xa7bc824e6d3109f3ull);}
    };
    void readAudioPermit(AudioPermit& result) const noexcept {
        result={};result.module=integrity.trusted()?0x4738da10f6a2c159ull:0;
        if(active.load(std::memory_order_acquire)&&paidEvidence.valid())result.paid=0xf286b143d7390ea5ull;
        else if(trial.usable())result.trial=0xa7bc824e6d3109f3ull;
    }
    bool usable() const noexcept {return integrity.trusted()&&((active.load(std::memory_order_acquire)&&paidEvidence.valid())||trial.usable());}
    bool startTrial(bool accepted,juce::String& error){return trial.start(accepted,error);}
    bool trialUsable() const noexcept{return !active.load(std::memory_order_acquire)&&trial.usable();}
    bool trialStarted() const noexcept{return trial.hasStarted();}
    bool trialExpired() const noexcept{return trial.expired();}
    bool trialBusy() const{return trial.busy();}
    bool paid() const noexcept{return active.load(std::memory_order_acquire);}
    void checkOnOpen() noexcept {verificationWanted.store(true,std::memory_order_release);trial.onOpen();}
    ~LicenseState() override {stopTimer();request.reset();verification.reset();}
    bool onlineBusy() const {return request!=nullptr;}
    juce::String trialMessage() const{return integrity.trusted()?trial.status():"Please reinstall the original plug-in. Its signature could not be verified.";}
    juce::String onlineMessage() const {if(!integrity.trusted())return "Please reinstall the original plug-in. Its signature could not be verified.";return message.isNotEmpty()?message:trial.status();}
    bool activate(const juce::String& key,juce::String& error,bool serverConfirmed=false){
        if(deviceCode.isEmpty()){error="System device ID is unavailable. Contact support.";return false;}
        if(!verifyLicense(key,deviceCode)||!r7auth::paidSignature(key,deviceCode,licenseModulus)){error="Invalid license or license belongs to another device.";return false;}
        const auto target=file();
        if(!target.getParentDirectory().createDirectory()){error="Cannot create license folder.";return false;}
        juce::TemporaryFile temporary(target);
        if(!temporary.getFile().replaceWithText(key.trim())||!temporary.overwriteTargetFileWithTemporary()){error="Cannot save license. Check folder permissions.";return false;}
        ++licenseRevision;
        if(serverConfirmed){revocationFile().deleteFile();sessionRevoked.clear();}
        checked=false;refresh();checkOnOpen();
        if(!active.load(std::memory_order_acquire)){error="This activation was revoked. Reactivate in your account; reconnect to verify.";return false;}
        return true;
    }
    bool importFile(const juce::File& source,juce::String& error) {
        if(!source.existsAsFile()||source.getSize()<=0||source.getSize()>1024){error="Select a valid R7 Verb license file (up to 1 KB).";return false;}
        return activate(source.loadFileAsString(),error);
    }
    bool startOnline(const juce::String& input,juce::String& error) {
        if(request){error="Activation is already in progress.";return false;}
        const auto key=canonicalOnlineKey(input);
        if(key.isEmpty()){error="Enter a key like VERB-7K3M-9X2P-6R8N-4W5T.";return false;}
        if(deviceCode.isEmpty()){error="System device ID is unavailable. Contact support.";return false;}
        const juce::String api=R7_LICENSE_API_URL;
        if(!api.startsWithIgnoreCase("https://")||juce::URL(api).getDomain().isEmpty()){error="Online activation is not configured yet. Use Offline.";return false;}
        juce::String grouped="VERB";
        for(int i=4;i<20;i+=4)grouped+="-"+key.substring(i,i+4);
        message="Activating...";request=std::make_unique<LicenseRequest>(api,grouped,deviceCode);startTimer(100);return true;
    }
private:
    r7auth::Integrity integrity;r7auth::Evidence paidEvidence;
    rainlinetrial::State trial{file().getParentDirectory(),"R7Verb",deviceCode,R7_LICENSE_API_URL,licenseModulus};
    juce::String cached,cachedRevocation,sessionRevoked,message;
    bool checked=false;
    std::unique_ptr<LicenseRequest> request;
    std::unique_ptr<LicenseVerification> verification;
    std::atomic<bool> verificationWanted{false};
    double verificationStarted=0;
    uint64_t licenseRevision=0,verificationRevision=0;
    static juce::File revocationFile(){return file().getSiblingFile("license.revoked");}
    void refresh(){
        const auto target=file();
        const auto key=target.getSize()<=1024?target.loadFileAsString().trim():juce::String();
        const auto marker=revocationFile().getSize()<=128?revocationFile().loadFileAsString().trim():juce::String();
        if(!checked||key!=cached||marker!=cachedRevocation){
            if(key!=cached)++licenseRevision;
            cached=key;cachedRevocation=marker;checked=true;
            const bool revoked=licenseMarkedRevoked(key,marker)||licenseMarkedRevoked(key,sessionRevoked);
            const bool genuine=r7auth::paidSignature(key,deviceCode,licenseModulus);
            paidEvidence.publish(!revoked&&genuine);active.store(!revoked&&genuine&&verifyLicense(key,deviceCode),std::memory_order_release);
        }
        trial.setSuspended(active.load(std::memory_order_acquire));
    }
    void timerCallback() override {
        refresh();
        trial.poll();
        if(verification){
            if(!verification->done.load(std::memory_order_acquire)&&juce::Time::getMillisecondCounterHiRes()-verificationStarted>5000)verification.reset();
            else if(verification->done.load(std::memory_order_acquire)){
                if(cached==verification->token&&licenseRevision==verificationRevision){
                    if(verification->result==VerificationResult::revoked){
                        sessionRevoked=juce::SHA256(cached.toRawUTF8(),size_t(cached.getNumBytesAsUTF8())).toHexString();
                        revocationFile().replaceWithText(sessionRevoked);
                        paidEvidence.publish(false);active.store(false,std::memory_order_release);
                        message="Activation revoked. Open your account to activate this device again.";
                    }else if(verification->result==VerificationResult::valid){
                        revocationFile().deleteFile();sessionRevoked.clear();checked=false;refresh();
                        message.clear();
                    }
                }
                verification.reset();
            }
        }
        if(request){
            if(!request->done.load(std::memory_order_acquire))return;
            message=request->error;
            if(message.isEmpty()&&!paid())activate(request->license,message,true);
            request.reset();
        }

        if(verificationWanted.exchange(false,std::memory_order_acq_rel)&&!verification&&verifyLicense(cached,deviceCode)){
            const juce::String activationApi=R7_LICENSE_API_URL;
            juce::String verifyApi;
            if(activationApi.endsWith("/activate")||activationApi.endsWith("route=activate"))verifyApi=activationApi.dropLastCharacters(8)+"verify";
            if(verifyApi.startsWithIgnoreCase("https://")&&!juce::URL(verifyApi).getDomain().isEmpty()){
                verificationStarted=juce::Time::getMillisecondCounterHiRes();verificationRevision=licenseRevision;
                verification=std::make_unique<LicenseVerification>(verifyApi,cached,deviceCode);
            }
        }
        refresh();startTimer(request||verification?100:2000);
    }
};
}

