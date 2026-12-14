#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <vector>
#include <string>
#include <stdexcept>
#include <cstring>
#pragma comment(lib,"bcrypt.lib")
namespace KapoyProtectedBackup {
constexpr size_t maxBytes=64ull*1024*1024;
constexpr ULONG rounds=600000;
// Format: 8-byte versioned magic, 16-byte salt, 12-byte nonce, ciphertext, 16-byte GCM tag.
inline constexpr unsigned char magic[8]={'K','P','S','B',1,0,0,0};
constexpr size_t headerBytes=36,tagBytes=16;
inline void check(NTSTATUS s){if(s<0)throw std::runtime_error("Backup cryptographic operation failed");}
struct Algorithm{BCRYPT_ALG_HANDLE h=nullptr;Algorithm(LPCWSTR id,ULONG flags=0){check(BCryptOpenAlgorithmProvider(&h,id,nullptr,flags));}~Algorithm(){if(h)BCryptCloseAlgorithmProvider(h,0);}Algorithm(const Algorithm&)=delete;Algorithm& operator=(const Algorithm&)=delete;};
struct Secret{std::vector<unsigned char> bytes;explicit Secret(size_t n):bytes(n){}~Secret(){if(!bytes.empty())SecureZeroMemory(bytes.data(),bytes.size());}Secret(const Secret&)=delete;Secret& operator=(const Secret&)=delete;};
struct Key{BCRYPT_KEY_HANDLE h=nullptr;~Key(){if(h)BCryptDestroyKey(h);}Key()=default;Key(const Key&)=delete;Key& operator=(const Key&)=delete;};
inline void derive(const std::wstring& password,const unsigned char* salt,Secret& key){
 if(password.empty()||password.size()>1024)throw std::runtime_error("Password length");
 Algorithm sha(BCRYPT_SHA256_ALGORITHM,BCRYPT_ALG_HANDLE_HMAC_FLAG);
 // UTF-16LE code units are the specified password representation for format 1.
 check(BCryptDeriveKeyPBKDF2(sha.h,(PUCHAR)password.data(),(ULONG)(password.size()*sizeof(wchar_t)),const_cast<PUCHAR>(salt),16,rounds,key.bytes.data(),(ULONG)key.bytes.size(),0));
}
inline void crypt(bool encrypt,const std::wstring& password,unsigned char* header,unsigned char* data,ULONG length,unsigned char* output,unsigned char* tag){
 Secret material(32);derive(password,header+8,material);Algorithm aes(BCRYPT_AES_ALGORITHM);
 check(BCryptSetProperty(aes.h,BCRYPT_CHAINING_MODE,(PUCHAR)BCRYPT_CHAIN_MODE_GCM,sizeof(BCRYPT_CHAIN_MODE_GCM),0));
 ULONG size=0,got=0;check(BCryptGetProperty(aes.h,BCRYPT_OBJECT_LENGTH,(PUCHAR)&size,sizeof(size),&got,0));if(!size||size>1024*1024)throw std::runtime_error("Key object size");
 Secret object(size);Key key;check(BCryptGenerateSymmetricKey(aes.h,&key.h,object.bytes.data(),size,material.bytes.data(),32,0));
 BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;BCRYPT_INIT_AUTH_MODE_INFO(info);info.pbNonce=header+24;info.cbNonce=12;info.pbAuthData=header;info.cbAuthData=(ULONG)headerBytes;info.pbTag=tag;info.cbTag=(ULONG)tagBytes;
 ULONG written=0;auto status=encrypt?BCryptEncrypt(key.h,data,length,&info,nullptr,0,output,length,&written,0):BCryptDecrypt(key.h,data,length,&info,nullptr,0,output,length,&written,0);
 check(status);if(written!=length)throw std::runtime_error("Unexpected backup length");
}
inline std::string seal(const std::string& plain,const std::wstring& password){
 if(plain.empty()||plain.size()>maxBytes||password.size()<12)throw std::runtime_error("Backup size or password length");
 std::string out(headerBytes+plain.size()+tagBytes,'\0');auto p=(unsigned char*)out.data();memcpy(p,magic,8);check(BCryptGenRandom(nullptr,p+8,28,BCRYPT_USE_SYSTEM_PREFERRED_RNG));crypt(true,password,p,(unsigned char*)plain.data(),(ULONG)plain.size(),p+headerBytes,p+headerBytes+plain.size());return out;
}
inline std::string open(const std::string& sealed,const std::wstring& password){
 if(sealed.size()<=headerBytes+tagBytes||sealed.size()>maxBytes+headerBytes+tagBytes||memcmp(sealed.data(),magic,8)!=0)throw std::runtime_error("Invalid protected backup");
 size_t length=sealed.size()-headerBytes-tagBytes;std::array<unsigned char,headerBytes> header{};std::array<unsigned char,tagBytes> tag{};memcpy(header.data(),sealed.data(),headerBytes);memcpy(tag.data(),sealed.data()+headerBytes+length,tagBytes);std::string plain(length,'\0');
 try{crypt(false,password,header.data(),(unsigned char*)sealed.data()+headerBytes,(ULONG)length,(unsigned char*)plain.data(),tag.data());return plain;}catch(...){SecureZeroMemory(plain.data(),plain.size());throw;}
}
inline void test(){
 const std::wstring password=L"Test only password 123";const std::string data="[\"synthetic note\"]";auto a=seal(data,password),b=seal(data,password);if(a==b||open(a,password)!=data||open(b,password)!=data)throw std::runtime_error("Protected backup roundtrip");auto reject=[&](const std::string& bytes,const std::wstring& pw){try{open(bytes,pw);}catch(...){return true;}return false;};if(!reject(a,L"incorrect password")||!reject(a.substr(0,a.size()-1),password))throw std::runtime_error("Protected backup rejection");a[headerBytes]^=1;if(!reject(a,password))throw std::runtime_error("Protected backup tamper detection");
}
}
