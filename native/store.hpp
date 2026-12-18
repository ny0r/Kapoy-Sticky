#pragma once
#include <windows.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <cwchar>
#include <nlohmann/json.hpp>
using json=nlohmann::json;
namespace fs=std::filesystem;
inline std::wstring wide(const std::string& s){if(s.empty())return {};int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),nullptr,0);if(!n)throw std::runtime_error("Invalid UTF-8");std::wstring w(n,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),w.data(),n);return w;}
inline std::string utf8(const std::wstring& w){if(w.empty())return {};int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w.data(),(int)w.size(),nullptr,0,nullptr,nullptr);if(!n)throw std::runtime_error("Invalid UTF-16");std::string s(n,'\0');WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,w.data(),(int)w.size(),s.data(),n,nullptr,nullptr);return s;}
inline std::string str(const json& j,const char* key,const std::string& fallback=""){auto i=j.find(key);return i!=j.end()&&i->is_string()?i->get<std::string>():fallback;}
inline bool flag(const json& j,const char* key,bool fallback=false){auto i=j.find(key);return i!=j.end()&&i->is_boolean()?i->get<bool>():fallback;}
inline int num(const json& j,const char* key,int fallback){auto i=j.find(key);if(i==j.end()||!i->is_number())return fallback;double d=i->get<double>();return d>=-100000&&d<=100000?(int)d:fallback;}
inline std::string b64(const std::string& data){if(data.empty())return {};DWORD n=0;if(!CryptBinaryToStringA((const BYTE*)data.data(),(DWORD)data.size(),CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&n))throw std::runtime_error("Base64 encode");std::string out(n,'\0');if(!CryptBinaryToStringA((const BYTE*)data.data(),(DWORD)data.size(),CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,out.data(),&n))throw std::runtime_error("Base64 encode");out.resize(n);return out;}
inline std::string unb64(const std::string& s){if(s.empty())return {};DWORD n=0;if(!CryptStringToBinaryA(s.data(),(DWORD)s.size(),CRYPT_STRING_BASE64,nullptr,&n,nullptr,nullptr))throw std::runtime_error("Base64 decode");std::string out(n,'\0');if(!CryptStringToBinaryA(s.data(),(DWORD)s.size(),CRYPT_STRING_BASE64,(BYTE*)out.data(),&n,nullptr,nullptr))throw std::runtime_error("Base64 decode");out.resize(n);return out;}
inline std::string newId(){GUID g{};if(FAILED(CoCreateGuid(&g)))throw std::runtime_error("GUID");wchar_t b[40];StringFromGUID2(g,b,40);auto s=utf8(b);return s.substr(1,36);}
inline json newNote(){return {{"Id",newId()},{"Title","New note"},{"Text",""},{"Color","#F9E4AC"},{"X",100},{"Y",100},{"Width",330},{"Height",310},{"Hidden",false},{"Pinned",false},{"Trashed",false},{"Archived",false},{"Tasks",json::array()}};}
inline fs::path dataPath(){PWSTR p=nullptr;if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&p)))throw std::runtime_error("LocalAppData");fs::path dir(p);CoTaskMemFree(p);return dir/L"KapoySticky"/L"notes.json";}
// Import rather than replace: preserve all existing notes and legacy fields.
inline json mergeBackup(const json& current,json restored){if(!current.is_array()||!restored.is_array())throw std::runtime_error("Invalid backup array");json combined=current;for(auto& n:restored){if(!n.is_object()||str(n,"Id").empty())throw std::runtime_error("Invalid backup note");n["Id"]=newId();n["Hidden"]=true;n["Title"]=str(n,"Title","Untitled")+" (restored)";combined.push_back(std::move(n));}return combined;}
#ifdef KAPOY_RUST_CORE
extern "C" bool kapoy_valid_note(bool,bool,size_t);
extern "C" bool kapoy_serialize(size_t,void*,unsigned long long (*)(void*,unsigned char,size_t));
extern "C" bool kapoy_try_pending(bool,bool,bool);
extern "C" bool kapoy_use_alternate(bool,bool);
extern "C" bool kapoy_daily_date(unsigned,unsigned,unsigned);
extern "C" size_t kapoy_expired(size_t,int);
struct NoteSink {const json& notes;std::string bytes;};
extern "C" inline unsigned long long appendNote(void* context,unsigned char delimiter,size_t index) noexcept {
 auto& sink=*static_cast<NoteSink*>(context);
 try{
  sink.bytes.push_back(static_cast<char>(delimiter));
  if(delimiter!=']'&&!sink.notes.empty())
   sink.bytes+=sink.notes.at(index).dump(-1,' ',false,json::error_handler_t::strict);
  return sink.bytes.size();
 }catch(...){return ~0ULL;} // Never unwind through Rust.
}
#endif
inline void validateLibrary(const json& notes){
 if(!notes.is_array())throw std::runtime_error("Invalid note array");
 for(const auto& n:notes){
  const auto id=n.find("Id");
  const bool hasId=id!=n.end()&&id->is_string();
  const size_t length=hasId?id->get_ref<const std::string&>().size():0;
#ifdef KAPOY_RUST_CORE
  const bool valid=kapoy_valid_note(n.is_object(),hasId,length);
#else
  const bool valid=n.is_object()&&hasId&&length!=0;
#endif
  if(!valid)throw std::runtime_error("Invalid note");
 }
}
inline std::string serializeLibrary(const json& notes){
 validateLibrary(notes);
#ifdef KAPOY_RUST_CORE
 NoteSink sink{notes,{}};
 if(!kapoy_serialize(notes.size(),&sink,appendNote))throw std::runtime_error("Cannot serialize notes");
 return std::move(sink.bytes);
#else
 return notes.dump(-1,' ',false,json::error_handler_t::strict);
#endif
}
inline bool dailyName(const std::wstring& name){
 if(name.size()!=15||name.compare(10,5,L".json")||name[4]!=L'-'||name[7]!=L'-')return false;
 unsigned fields[3]{};
 for(size_t i=0;i<10;++i){
  if(i==4||i==7)continue;
  if(name[i]<L'0'||name[i]>L'9')return false;
  auto& part=fields[i<4?0:i<7?1:2];
  part=part*10+unsigned(name[i]-L'0');
 }
#ifdef KAPOY_RUST_CORE
 return kapoy_daily_date(fields[0],fields[1],fields[2]);
#else
 const unsigned y=fields[0],m=fields[1],d=fields[2];
 constexpr unsigned days[]={0,31,28,31,30,31,30,31,31,30,31,30,31};
 return y&&m&&m<=12&&d&&d<=days[m]+(m==2&&y%4==0&&(y%100!=0||y%400==0));
#endif
}
inline bool tryPending(bool valid,bool known,bool newer){
#ifdef KAPOY_RUST_CORE
 return kapoy_try_pending(valid,known,newer);
#else
 return !valid||(known&&newer);
#endif
}
inline bool useAlternate(bool recovered,bool sourceIsTemp){
#ifdef KAPOY_RUST_CORE
 return kapoy_use_alternate(recovered,sourceIsTemp);
#else
 return recovered&&sourceIsTemp;
#endif
}
struct StoreNative{
 fs::path path,recoverySource;json notes=json::array();bool recovered=false;int backupRetention=14;
 explicit StoreNative(fs::path p):path(std::move(p)){}
 json read(const fs::path& p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("Read");auto j=json::parse(f);validateLibrary(j);return j;}
 fs::path suffix(const wchar_t* s){auto p=path;p+=s;return p;}
 std::vector<fs::path> dailySnapshots(){std::vector<fs::path> files;auto dir=path.parent_path()/L"backups";if(!fs::exists(dir))return files;for(const auto& entry:fs::directory_iterator(dir))if(entry.is_regular_file()&&!entry.is_symlink()){auto name=entry.path().filename().wstring();if(dailyName(name))files.push_back(entry.path());}std::sort(files.begin(),files.end());return files;}
 void load(){recovered=false;recoverySource.clear();auto bak=suffix(L".bak"),tmp=suffix(L".native.tmp"),alternate=suffix(L".native.recovery.tmp");bool primary=fs::exists(path),validPrimary=false; if(primary){try{notes=read(path);validPrimary=true;}catch(...){}}
  std::vector<fs::path> candidates;for(const auto& candidate:{tmp,alternate})if(fs::exists(candidate)){std::error_code ec1,ec2;auto written=fs::last_write_time(candidate,ec1);auto committed=fs::last_write_time(path,ec2);if(tryPending(validPrimary,!ec1&&!ec2,written>committed))candidates.push_back(candidate);}
  if(candidates.size()==2){std::error_code a,b;auto first=fs::last_write_time(candidates[0],a),second=fs::last_write_time(candidates[1],b);if(!a&&!b&&second>first)std::swap(candidates[0],candidates[1]);}
  for(const auto& candidate:candidates){try{notes=read(candidate);recovered=true;recoverySource=candidate;return;}catch(...){}}
  if(validPrimary)return;if(fs::exists(bak)){try{notes=read(bak);recovered=true;recoverySource=bak;return;}catch(...){}}// Daily snapshots belong to the canonical note library, not arbitrary import/test files.
  if(path.filename()==L"notes.json"){auto files=dailySnapshots();for(auto it=files.rbegin();it!=files.rend();++it){try{notes=read(*it);recovered=true;recoverySource=*it;return;}catch(...){}}if(!files.empty())throw std::runtime_error("No valid daily recovery copy");}
  if(!primary&&!fs::exists(tmp)&&!fs::exists(alternate)&&!fs::exists(bak))return;throw std::runtime_error("No valid primary or recovery copy");}
 void dailyBackup(bool verifyExisting=true){if(!fs::exists(path))return;auto dir=path.parent_path()/L"backups";fs::create_directories(dir);SYSTEMTIME now{};GetLocalTime(&now);wchar_t day[32]{};swprintf_s(day,L"%04u-%02u-%02u.json",now.wYear,now.wMonth,now.wDay);auto daily=dir/day;
  // Autosave need not reparse the entire library and an unchanged daily snapshot.
  // Explicit and hourly verification still validate the snapshot and repair corruption.
  if(!verifyExisting&&fs::exists(daily))return;
  bool valid=false;if(fs::exists(daily)){try{read(daily);valid=true;}catch(...){}}
  if(!valid){auto source=read(path);auto tmp=dir/(std::wstring(day)+L".tmp-"+wide(newId()));try{fs::copy_file(path,tmp,fs::copy_options::none);if(read(tmp)!=source)throw std::runtime_error("Backup mismatch");if(!MoveFileExW(tmp.c_str(),daily.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Backup replace");}catch(...){std::error_code ec;fs::remove(tmp,ec);throw;}}
  auto files=dailySnapshots();
  const size_t count=std::upper_bound(files.begin(),files.end(),daily)-files.begin();
#ifdef KAPOY_RUST_CORE
  const size_t expired=kapoy_expired(count,backupRetention);
#else
  const size_t keep=std::clamp(backupRetention,7,90);
  const size_t expired=count>keep?count-keep:0;
#endif
  for(size_t i=0;i<expired;++i)fs::remove(files[i]);}

 void save(){fs::create_directories(path.parent_path());auto tmp=suffix(L".native.tmp");if(useAlternate(recovered,recoverySource==tmp))tmp=suffix(L".native.recovery.tmp");auto data=serializeLibrary(notes);if(data.size()>0xffffffffu)throw std::runtime_error("Notes too large");HANDLE f=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(f==INVALID_HANDLE_VALUE)throw std::runtime_error("Open temporary file");DWORD written=0;BOOL ok=WriteFile(f,data.data(),(DWORD)data.size(),&written,nullptr)&&written==data.size()&&FlushFileBuffers(f);CloseHandle(f);if(!ok)throw std::runtime_error("Write failed");if(fs::exists(path)){auto backup=recovered?suffix((L".corrupt-"+wide(newId())).c_str()):suffix(L".bak");if(!ReplaceFileW(path.c_str(),tmp.c_str(),backup.c_str(),0,nullptr,nullptr))throw std::runtime_error("Replace failed");}else if(!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Move failed");recovered=false;recoverySource.clear();{std::error_code ec;fs::remove(suffix(L".native.tmp"),ec);ec.clear();fs::remove(suffix(L".native.recovery.tmp"),ec);}try{dailyBackup(false);}catch(...){/* Optional daily backup must not invalidate a successful primary save. */}}
};
