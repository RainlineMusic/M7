#if defined(__APPLE__)
#include <Security/Security.h>
#include <dlfcn.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#endif
#include "NativeSecurity.h"
#include "LicenseConfig.h"
#include <vector>
#include <cstring>
namespace r7auth {
juce::String nonce(){
 std::array<unsigned char,16> bytes{};
#if JUCE_MAC
 if(SecRandomCopyBytes(kSecRandomDefault,bytes.size(),bytes.data())!=errSecSuccess)return {};
#elif JUCE_WINDOWS
 if(BCryptGenRandom(nullptr,bytes.data(),ULONG(bytes.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return {};
#else
 return {};
#endif
 return juce::String::toHexString(bytes.data(),int(bytes.size()),0).toLowerCase();
}
namespace {
bool hexBytes(const juce::String& hex,std::vector<uint8_t>& bytes,size_t expected){
 if(hex.length()!=int(expected*2)||!hex.containsOnly("0123456789abcdef"))return false;bytes.resize(expected);
 for(size_t i=0;i<expected;++i)bytes[i]=uint8_t(hex.substring(int(i*2),int(i*2+2)).getHexValue32());return true;
}
bool inspectModule(){
#if JUCE_MAC
 const juce::String team(R7_SIGNING_TEAM_ID);if(team.isEmpty())return true;
 Dl_info info{};if(dladdr(reinterpret_cast<const void*>(&inspectModule),&info)==0||info.dli_fname==nullptr)return false;
 auto path=juce::File(juce::String::fromUTF8(info.dli_fname));
 for(auto parent=path;parent!=parent.getParentDirectory();parent=parent.getParentDirectory())if(parent.hasFileExtension("component;vst3;clap;aaxplugin")){path=parent;break;}
 const auto name=path.getFullPathName().toRawUTF8();auto url=CFURLCreateFromFileSystemRepresentation(nullptr,reinterpret_cast<const UInt8*>(name),CFIndex(std::strlen(name)),path.isDirectory());if(url==nullptr)return false;
 SecStaticCodeRef code=nullptr;const auto created=SecStaticCodeCreateWithPath(url,kSecCSDefaultFlags,&code);CFRelease(url);if(created!=errSecSuccess||code==nullptr)return false;
 const auto text="anchor apple generic and certificate leaf[subject.OU] = \""+team+"\"";auto requirementString=CFStringCreateWithCString(nullptr,text.toRawUTF8(),kCFStringEncodingUTF8);
 SecRequirementRef requirement=nullptr;const auto parsed=SecRequirementCreateWithString(requirementString,kSecCSDefaultFlags,&requirement);CFRelease(requirementString);
 const bool valid=parsed==errSecSuccess&&requirement!=nullptr&&SecStaticCodeCheckValidity(code,kSecCSStrictValidate|kSecCSCheckAllArchitectures,requirement)==errSecSuccess;
 if(requirement)CFRelease(requirement);CFRelease(code);return valid;
#else
 return true;
#endif
}
}
bool verify(const juce::String& payload,const juce::String& signature,const char* modulus){
 std::vector<uint8_t> sig,n;if(!hexBytes(signature,sig,256)||!hexBytes(juce::String(modulus),n,256))return false;
#if JUCE_MAC
 std::vector<uint8_t> der{0x30,0x82,0x01,0x0a,0x02,0x82,0x01,0x01,0x00};der.insert(der.end(),n.begin(),n.end());der.insert(der.end(),{0x02,0x03,0x01,0x00,0x01});
 auto data=CFDataCreate(nullptr,der.data(),CFIndex(der.size()));const void* keys[]{kSecAttrKeyType,kSecAttrKeyClass};const void* values[]{kSecAttrKeyTypeRSA,kSecAttrKeyClassPublic};
 auto attributes=CFDictionaryCreate(nullptr,keys,values,2,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);auto key=SecKeyCreateWithData(data,attributes,nullptr);CFRelease(data);CFRelease(attributes);if(key==nullptr)return false;
 auto message=CFDataCreate(nullptr,reinterpret_cast<const UInt8*>(payload.toRawUTF8()),CFIndex(payload.getNumBytesAsUTF8()));auto signedBytes=CFDataCreate(nullptr,sig.data(),CFIndex(sig.size()));
 const bool valid=SecKeyVerifySignature(key,kSecKeyAlgorithmRSASignatureMessagePKCS1v15SHA256,message,signedBytes,nullptr);CFRelease(message);CFRelease(signedBytes);CFRelease(key);return valid;
#elif JUCE_WINDOWS
 BCRYPT_ALG_HANDLE hashing=nullptr;BCRYPT_HASH_HANDLE hashingState=nullptr;std::array<UCHAR,32> hash{};ULONG objectSize=0,written=0;
 if(BCryptOpenAlgorithmProvider(&hashing,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
 bool hashed=false;
 if(BCryptGetProperty(hashing,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&objectSize),sizeof(objectSize),&written,0)>=0){
  std::vector<UCHAR> object(objectSize);
  if(BCryptCreateHash(hashing,&hashingState,object.data(),objectSize,nullptr,0,0)>=0){
   hashed=BCryptHashData(hashingState,reinterpret_cast<PUCHAR>(const_cast<char*>(payload.toRawUTF8())),ULONG(payload.getNumBytesAsUTF8()),0)>=0&&BCryptFinishHash(hashingState,hash.data(),ULONG(hash.size()),0)>=0;BCryptDestroyHash(hashingState);
  }
 }
 BCryptCloseAlgorithmProvider(hashing,0);if(!hashed)return false;
 BCRYPT_ALG_HANDLE algorithm=nullptr;BCRYPT_KEY_HANDLE key=nullptr;if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_RSA_ALGORITHM,nullptr,0)<0)return false;
 BCRYPT_RSAKEY_BLOB header{BCRYPT_RSAPUBLIC_MAGIC,2048,3,256,0,0};std::vector<uint8_t> blob(sizeof(header));std::memcpy(blob.data(),&header,sizeof(header));blob.insert(blob.end(),{1,0,1});blob.insert(blob.end(),n.begin(),n.end());
 bool valid=false;if(BCryptImportKeyPair(algorithm,nullptr,BCRYPT_RSAPUBLIC_BLOB,&key,blob.data(),ULONG(blob.size()),0)>=0){
  BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};valid=BCryptVerifySignature(key,&padding,hash.data(),ULONG(hash.size()),sig.data(),ULONG(sig.size()),BCRYPT_PAD_PKCS1)>=0;BCryptDestroyKey(key);}
 BCryptCloseAlgorithmProvider(algorithm,0);return valid;
#else
 juce::BigInteger number,maximum;number.parseString(signature,16);maximum.parseString(modulus,16);if(number.isZero()||number>=maximum)return false;juce::RSAKey key("10001,"+juce::String(modulus));if(!key.applyToValue(number))return false;
 auto decoded=number.toString(16).paddedLeft('0',512);const auto hash=juce::SHA256(payload.toRawUTF8(),size_t(payload.getNumBytesAsUTF8())).toHexString();return decoded=="0001"+juce::String::repeatedString("ff",202)+"003031300d060960864801650304020105000420"+hash;
#endif
}
bool paidSignature(const juce::String& input,const juce::String& device,const char* modulus){
 if(input.length()>1024)return false;const auto token=input.trim();if(token.length()!=596||token.substring(0,4)!="RV2."||token[40]!='.'||token[83]!='.'||token.substring(41,83)!=device)return false;
 const auto id=token.substring(4,40);if(juce::Uuid(id).toDashedString()!=id)return false;
 return verify("R7Verb|2|"+id+"|"+device,token.substring(84),modulus);
}
bool trialSignature(const juce::String& token,const char* modulus){
 if(token.length()>1200||(!token.startsWith("TR1|R7Verb|")&&!token.startsWith("TR2|R7Verb|")))return false;
 const auto position=token.lastIndexOfChar('|');return position>0&&verify(token.substring(0,position),token.substring(position+1),modulus);
}
Integrity::Integrity():Thread("R7 integrity"){accepted.store(inspectModule(),std::memory_order_release);
#if JUCE_MAC
 if(juce::String(R7_SIGNING_TEAM_ID).isNotEmpty())startThread();
#endif
}
Integrity::~Integrity(){signalThreadShouldExit();notify();stopThread(-1);}
void Integrity::run(){while(!threadShouldExit()){wait(60000);if(!threadShouldExit())accepted.store(inspectModule(),std::memory_order_release);}}
}


