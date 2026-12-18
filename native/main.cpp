#define NOMINMAX
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <richedit.h>
#include <shellapi.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objbase.h>
#include <spellcheck.h>
#include <wrl/client.h>
#include <psapi.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <climits>
#include <cstring>
#include <propkey.h>
#include <propvarutil.h>
#include <shobjidl.h>
#include <cwctype>
#include <memory>
#include <map>
#include <unordered_map>
#include <set>
#include <ctime>
#include <vector>
#include <thread>
#include <atomic>
#include <future>
#include <functional>
#include "store.hpp"
#include "moods.hpp"
#include "cozy_ui.hpp"
#include "updates.hpp"
#include "protected_backup.hpp"
using namespace Gdiplus;
static HINSTANCE instance;
static HICON icon;
static HFONT font;
static HWND hub;
static std::unique_ptr<StoreNative> store;
static bool exiting=false,dirty=false;
// Search cache is bounded, session-local and never persists note contents.
static std::map<size_t,std::wstring> dashboardSearchCache;static size_t dashboardSearchBytes=0;
static void clearDashboardSearch(){dashboardSearchCache.clear();dashboardSearchBytes=0;}
static bool loadingStore=false,loadError=false;
static UINT pendingAction=0;
static std::future<std::unique_ptr<StoreNative>> loadJob;
static std::future<void> saveJob;
static bool saveFailed=false;
static ULONGLONG dirtySince=0;static bool primarySavePending=false;
static void finishSave(){if(!saveJob.valid())return;try{saveJob.get();if(primarySavePending){store->recovered=false;store->recoverySource.clear();saveFailed=false;}}catch(...){dirty=true;if(!dirtySince)dirtySince=GetTickCount64();saveFailed=true;}primarySavePending=false;}
static DWORD startupTick;
static bool smoke=false,extendedSmoke=false;
static std::atomic<const char*> stage{"initializing"};
static std::atomic<ULONGLONG> heartbeat{0};
static std::atomic<bool> watchdogStop{false};
static HANDLE watchdogWake=nullptr;
// Keep frequent marker checks while the replacement process settles, then back off without losing late results.
static constexpr UINT updateMarkerPollInterval(ULONGLONG elapsed){return elapsed<120000?5000:30000;}
static_assert(updateMarkerPollInterval(0)==5000&&updateMarkerPollInterval(119999)==5000&&updateMarkerPollInterval(120000)==30000,"Update marker polling must preserve the startup window");
static ULONGLONG updateMarkerStarted=0;
static UINT updateMarkerInterval=5000;
static bool consumeUpdateMarker(const fs::path& path){std::error_code ec;return fs::remove(path,ec)&&!ec;}
static void testUpdateMarkerConsumption(){
 auto dir=fs::temp_directory_path()/(L"kapoy-marker-"+wide(newId()));fs::create_directory(dir);
 try{
  auto marker=dir/L"success.flag";
  if(consumeUpdateMarker(marker))throw std::runtime_error("Absent update marker consumed");
  {std::ofstream out(marker);out<<"test";if(!out)throw std::runtime_error("Could not create update marker fixture");}
  HANDLE held=CreateFileW(marker.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(held==INVALID_HANDLE_VALUE)throw std::runtime_error("Could not lock update marker fixture");
  bool removed=consumeUpdateMarker(marker);CloseHandle(held);
  if(removed||!fs::exists(marker))throw std::runtime_error("Locked update marker was lost");
  if(!consumeUpdateMarker(marker)||consumeUpdateMarker(marker))throw std::runtime_error("Update marker retry or one-time consumption failed");
  {std::ofstream out(marker);out<<"late";if(!out)throw std::runtime_error("Could not recreate late marker fixture");}
  if(!consumeUpdateMarker(marker))throw std::runtime_error("Late update marker was missed");
 }catch(...){std::error_code ec;fs::remove_all(dir,ec);throw;}
 fs::remove_all(dir);
}
static void trace(const char* s){stage.store(s);}
// Wake at the next diagnostic sample or the first possible stale heartbeat.
// Read the heartbeat before reading the clock so a concurrent UI tick cannot
// underflow the unsigned age. Recheck once a second during a stall.
static constexpr DWORD diagnosticWait(ULONGLONG age, ULONGLONG elapsed, ULONGLONG sinceSample){
 DWORD wait=age>5000 ? 1000 : DWORD(5001-age);
 if(elapsed<120000){
  const DWORD period=elapsed<15000 ? 2000 : 10000;
  if(sinceSample>=period)return 1;
  if(period-sinceSample<wait)wait=DWORD(period-sinceSample);
 }
 return wait;
}
static_assert(diagnosticWait(0,0,0)==2000 && diagnosticWait(500,20000,9000)==1000);
static_assert(diagnosticWait(0,120000,15000)==5001 && diagnosticWait(5000,25000,0)==1);
static_assert(diagnosticWait(5001,120000,0)==1000 && diagnosticWait(4999,80000,9999)==1);
static void watchdog(){try{auto path=dataPath().parent_path()/L"diagnostics.log";fs::create_directories(path.parent_path());std::ofstream log(path,std::ios::trunc);log<<"Kapoy Sticky 2.8.0 diagnostic; no note content\n"<<std::flush;SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);const char* last=nullptr;bool reported=false;auto began=GetTickCount64(),sampleAt=began;while(!watchdogStop){auto tick=GetTickCount64();if(tick-began<120000&&tick-sampleAt>=(tick-began<15000?2000:10000)){sampleAt=tick;FILETIME created{},exited{},kernel{},user{};IO_COUNTERS io{};PROCESS_MEMORY_COUNTERS pm{sizeof(pm)};if(GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)&&GetProcessIoCounters(GetCurrentProcess(),&io)&&GetProcessMemoryInfo(GetCurrentProcess(),&pm,sizeof(pm))){ULARGE_INTEGER k{},u{};k.LowPart=kernel.dwLowDateTime;k.HighPart=kernel.dwHighDateTime;u.LowPart=user.dwLowDateTime;u.HighPart=user.dwHighDateTime;log<<"startup sample elapsed_ms="<<tick-began<<" cpu_ms="<<(k.QuadPart+u.QuadPart)/10000<<" read_bytes="<<io.ReadTransferCount<<" write_bytes="<<io.WriteTransferCount<<" working_set="<<pm.WorkingSetSize<<"\n";}}auto now=stage.load();if(now!=last){log<<GetTickCount64()<<" "<<now<<std::endl;last=now;}auto beat=heartbeat.load();
 auto clockNow=GetTickCount64();
 auto age=beat ? clockNow-beat : 0;
 if(age>5000){
  if(!reported){log<<"UI heartbeat stalled; last stage: "<<now<<std::endl;reported=true;}
 }else reported=false;
 const DWORD delay=diagnosticWait(age,clockNow-began,clockNow-sampleAt);
 if(watchdogWake){if(WaitForSingleObject(watchdogWake,delay)!=WAIT_TIMEOUT)break;}
 else Sleep(1000);}}catch(...){}}
static bool plainRestore=true;
static HBRUSH creamBrush=CreateSolidBrush(CozyUI::rgb(CozyUI::cream));
static HWND listWindow=nullptr,searchBox=nullptr;
static std::vector<size_t> listIds;
static int defaultColor=0;
static int backupRetention=14;static bool followSystemTheme=false;static bool systemDark(){DWORD value=1,bytes=sizeof(value);RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&value,&bytes);return value==0;}
static void refreshList();
static bool hasUpdateIndicator();
static bool copyPlain(const std::wstring&,HWND);
static const wchar_t* cls=L"KapoySticky.Native.Note";
static const wchar_t* hubClass=L"KapoySticky.Native.Hub";
static const wchar_t* palette[]={L"#F9E4AC",L"#CEE8D6",L"#F5D0DC",L"#DED0F1",L"#C7E3F2",L"#F5D6BE",L"#E8E5E0",L"#333333"};
static const wchar_t* colorNames[]={L"Yellow",L"Mint",L"Pink",L"Lavender",L"Blue",L"Peach",L"Cream",L"Dark"};
struct Editor{UINT dpi=96,richBase=96;bool dpiBusy=false;int px(int v)const{return MulDiv(v,dpi,96);}int logical(int v)const{return MulDiv(v,96,dpi);}HWND w{},edit{},title{},tasks{},add{},taskInput{},scroll{};HWND toolbar[11]{};HWND toolbarTips{};bool paintingPreview=false,moving=false,fitAfterRestore=false,displayFitQueued=false;int hoverIcon=-1;int hoverLevel[11]{},hoverTarget[11]{};bool scrollDrag=false,scrollUpdateQueued=false;int scrollMin=0,scrollMax=-1,scrollPos=0;UINT scrollPage=0;int taskEdit=-1,taskDrag=-1;POINT taskStart{};size_t index{};bool tucked=false;int expandedHeight=310;int regionWidth=0,regionHeight=0,regionRadius=-1;ULONGLONG lastTitleEdit=0;std::wstring liveStats;bool loading=true,checklist=false,modified=false,fallbackRtf=false;};
static std::map<HWND,std::unique_ptr<Editor>> editors;
// Rich Edit is only needed when the first actual note window opens.
static HMODULE richEditModule=nullptr;
static bool ensureRichEdit(){if(!richEditModule)richEditModule=LoadLibraryExW(L"Msftedit.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);return richEditModule!=nullptr;}
static int headerHeight(const json& n){return std::clamp(num(n,"HeaderHeight",79),68,96);}
static int toolbarHeight(const json& n){return std::clamp(num(n,"ToolbarHeight",30),26,40);}
static int headerDelta(const Editor& e){return headerHeight(store->notes[e.index])-79;}
static int footerDelta(const Editor& e){return toolbarHeight(store->notes[e.index])-30;}
static bool toolbarEnabled(const json& n,int i){if(i==6||i==8||i==10)return true;return !(num(n,"HiddenToolbarMask",0)&(1<<i));}
static HWINEVENTHOOK foregroundHook=nullptr;
static void enforceDesktopStack(HWND foreground){
 if(exiting||loadingStore||!store||!foreground||!IsWindow(foreground))return;
 DWORD pid=0;GetWindowThreadProcessId(foreground,&pid);
 if(!pid||pid==GetCurrentProcessId()||editors.empty())return;
 std::set<HWND> aboveForeground;for(HWND z=GetWindow(foreground,GW_HWNDPREV);z;z=GetWindow(z,GW_HWNDPREV))if(editors.count(z))aboveForeground.insert(z);
 for(auto& [w,e]:editors){
  if(!IsWindowVisible(w)||IsIconic(w)||e->index>=store->notes.size())continue;
  // HWND_BOTTOM also clears accidental topmost state. Never hide or activate.
  bool above=aboveForeground.count(w)!=0;if(above||(GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOPMOST))SetWindowPos(w,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
 }
}
static void CALLBACK foregroundChanged(HWINEVENTHOOK,DWORD event,HWND w,LONG object,LONG child,DWORD,DWORD){
 if(event==EVENT_SYSTEM_FOREGROUND&&w&&object==OBJID_WINDOW&&child==CHILDID_SELF&&hub&&!exiting)PostMessageW(hub,WM_APP+40,0,0);
}

static COLORREF color(std::string s){if(s.size()!=7||s[0]!='#')return RGB(249,228,172);try{auto c=std::stoul(s.substr(1),nullptr,16);return RGB((c>>16)&255,(c>>8)&255,c&255);}catch(...){return RGB(249,228,172);}}
static bool dark(COLORREF c){return GetRValue(c)*299+GetGValue(c)*587+GetBValue(c)*114<120000;}
static COLORREF noteAccent(COLORREF c){if(!CozyUI::darkTheme||dark(c))return c;const COLORREF originals[]={RGB(249,228,172),RGB(206,232,214),RGB(245,208,220),RGB(222,208,241),RGB(199,227,242),RGB(245,214,190),RGB(232,229,224)};const COLORREF midnight[]={RGB(91,77,40),RGB(47,80,65),RGB(89,52,76),RGB(72,55,101),RGB(45,70,99),RGB(96,61,47),RGB(74,72,78)};for(int i=0;i<7;i++)if(c==originals[i])return midnight[i];return RGB(30+GetRValue(c)/5,30+GetGValue(c)/5,30+GetBValue(c)/5);}
static COLORREF paper(COLORREF c){if(CozyUI::darkTheme){if(dark(c))return c;auto a=noteAccent(c);return RGB(GetRValue(a)*3/4,GetGValue(a)*3/4,GetBValue(a)*3/4);}if(dark(c))return c;return RGB((GetRValue(c)*135+255*120)/255,(GetGValue(c)*135+255*120)/255,(GetBValue(c)*135+255*120)/255);}
static COLORREF ink(COLORREF c){return CozyUI::darkTheme||dark(c)?RGB(245,239,232):RGB(84,64,57);}
static Color gc(COLORREF c){return Color(255,GetRValue(c),GetGValue(c),GetBValue(c));}
static int closest(COLORREF c){int best=0,d=INT_MAX;for(int i=0;i<8;i++){auto p=color(utf8(palette[i]));int r=GetRValue(c)-GetRValue(p),g=GetGValue(c)-GetGValue(p),b=GetBValue(c)-GetBValue(p),v=r*r+g*g+b*b;if(v<d){best=i;d=v;}}return best;}
static void mark(){if(loadingStore||loadError)return;clearDashboardSearch();dirty=true;if(!dirtySince){dirtySince=GetTickCount64();SetTimer(hub,1,650,nullptr);}}
static void save(){if(saveJob.valid()){if(saveJob.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready){SetTimer(hub,1,650,nullptr);return;}finishSave();}if(!dirty)return;auto snapshot=*store;snapshot.backupRetention=backupRetention;saveJob=std::async(std::launch::async,[snapshot=std::move(snapshot)]() mutable {snapshot.save();});primarySavePending=true;dirty=false;dirtySince=0;SetTimer(hub,1,650,nullptr);}
static DWORD CALLBACK streamOut(DWORD_PTR p,LPBYTE b,LONG n,LONG* written){try{((std::string*)p)->append((char*)b,n);*written=n;return 0;}catch(...){*written=0;return 1;}}
struct Input{const std::string* data;size_t offset=0;};
static DWORD CALLBACK streamIn(DWORD_PTR p,LPBYTE b,LONG n,LONG* got){auto& s=*(Input*)p;auto k=std::min((size_t)n,s.data->size()-s.offset);memcpy(b,s.data->data()+s.offset,k);s.offset+=k;*got=(LONG)k;return 0;}
static bool loadRtf(HWND w,const std::string& rtf){Input input{&rtf};EDITSTREAM e{(DWORD_PTR)&input,0,streamIn};SendMessageW(w,EM_STREAMIN,SF_RTF,(LPARAM)&e);return !e.dwError;}
static std::string getRtf(HWND w){std::string s;EDITSTREAM e{(DWORD_PTR)&s,0,streamOut};SendMessageW(w,EM_STREAMOUT,SF_RTF,(LPARAM)&e);if(e.dwError)throw std::runtime_error("RTF save");return s;}
static std::wstring getText(HWND w){int n=GetWindowTextLengthW(w);std::wstring s(n+1,L'\0');int k=GetWindowTextW(w,s.data(),n+1);s.resize(k);return s;}
// Keep bounded content-only snapshots in the same atomic note store.
static json noteRevision(const json& n){json revision=json::object();for(const char* key:{"Title","Text","RichText","NativeRichText","Tasks","ChecklistMode","OriginalRichText","LastFallbackRichText"})if(n.contains(key))revision[key]=n[key];return revision;}
static void recordRevision(json& n,const json& previous){
 if(previous==noteRevision(n)||previous.dump().size()>262144)return;
 auto& history=n["VersionHistory"];if(!history.is_array())history=json::array();
 if(!history.empty()&&history.back().is_object()&&history.back().contains("Content")&&history.back()["Content"]==previous)return;
 FILETIME ft{};GetSystemTimeAsFileTime(&ft);ULARGE_INTEGER stamp{};stamp.LowPart=ft.dwLowDateTime;stamp.HighPart=ft.dwHighDateTime;
 history.push_back({{"At",static_cast<long long>(stamp.QuadPart)},{"Content",previous}});
 while(history.size()>12)history.erase(history.begin());
 // An array occupies two brackets, one comma between entries, and the serialized entries.
 // Measure each entry once rather than serializing the entire history after every removal.
 std::vector<size_t> sizes;size_t bytes=2;for(const auto& item:history){auto size=item.dump().size();sizes.push_back(size);bytes+=size;}if(!sizes.empty())bytes+=sizes.size()-1;size_t remove=0;while(bytes>524288&&remove<sizes.size()){bytes-=sizes[remove]+(remove+1<sizes.size()?1:0);++remove;}if(remove)history.erase(history.begin(),history.begin()+remove);
}
static void updateLiveStats(Editor& e);
static void capture(Editor& e){if(e.loading||!e.modified)return;auto& n=store->notes[e.index];auto previous=noteRevision(n);auto text=getText(e.edit);if(e.checklist){json tasks=json::array();size_t p=0;while(p<text.size()){auto end=text.find_first_of(L"\r\n",p);if(end==std::wstring::npos)end=text.size();auto line=text.substr(p,end-p);if(!line.empty()){bool done=line[0]==0x2611;if(line[0]==0x2611||line[0]==0x2610)line=line.substr(line.size()>1&&line[1]==L' '?2:1);tasks.push_back({{"Text",utf8(line)},{"Done",done}});}p=end;while(p<text.size()&&(text[p]==L'\r'||text[p]==L'\n'))p++;}n["Tasks"]=tasks;}else{n["Text"]=utf8(text);if(!str(n,"RichText").empty()&&(e.fallbackRtf||!flag(n,"NativeRichText"))){if(!n.contains("OriginalRichText"))n["OriginalRichText"]=n["RichText"];else if(e.fallbackRtf)n["LastFallbackRichText"]=n["RichText"];}e.fallbackRtf=false;n["RichText"]=b64(getRtf(e.edit));n["NativeRichText"]=true;}recordRevision(n,previous);e.modified=false;updateLiveStats(e);FILETIME ft{};GetSystemTimeAsFileTime(&ft);ULARGE_INTEGER stamp{};stamp.LowPart=ft.dwLowDateTime;stamp.HighPart=ft.dwHighDateTime;n["LastEdited"]=static_cast<long long>(stamp.QuadPart);mark();}
static std::vector<int> toolbarOrder(const json& n);
static void resize(Editor& e);
static void applyOpacity(Editor& e){int opacity=std::clamp(num(store->notes[e.index],"Opacity",100),70,100);auto style=GetWindowLongPtrW(e.w,GWL_EXSTYLE);if(opacity<100){if(!(style&WS_EX_LAYERED))SetWindowLongPtrW(e.w,GWL_EXSTYLE,style|WS_EX_LAYERED);SetLayeredWindowAttributes(e.w,0,(BYTE)(opacity*255/100),LWA_ALPHA);}else if(style&WS_EX_LAYERED){SetWindowLongPtrW(e.w,GWL_EXSTYLE,style&~WS_EX_LAYERED);RedrawWindow(e.w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);}}
static void applyNoteFont(Editor& e){if(e.checklist)return;int points=std::clamp(num(store->notes[e.index],"NoteFontSize",11),8,24);CHARFORMAT2W fmt{};fmt.cbSize=sizeof(fmt);fmt.dwMask=CFM_SIZE;fmt.yHeight=points*20;auto face=str(store->notes[e.index],"NoteFontFamily");if(!face.empty()){auto family=wide(face);if(family.size()<LF_FACESIZE){fmt.dwMask|=CFM_FACE;wcsncpy_s(fmt.szFaceName,family.c_str(),_TRUNCATE);}}SendMessageW(e.edit,EM_SETCHARFORMAT,SCF_DEFAULT,(LPARAM)&fmt);}
static bool minimalIcon(int i){return i==0||i==5||i==6||i==7||i==8||i==10;}
static void updateScroll(Editor& e);
static void taskRows(Editor& e){if(!e.tasks)return;auto top=SendMessageW(e.tasks,LB_GETTOPINDEX,0,0);SendMessageW(e.tasks,LB_RESETCONTENT,0,0);auto& n=store->notes[e.index];if(n.contains("Tasks")&&n["Tasks"].is_array())for(auto& t:n["Tasks"]){if(!t.is_object())continue;auto text=(flag(t,"Done")?std::wstring(L"☑  "):std::wstring(L"☐  "))+wide(str(t,"Text"));SendMessageW(e.tasks,LB_ADDSTRING,0,(LPARAM)text.c_str());}if(top>=0)SendMessageW(e.tasks,LB_SETTOPINDEX,top,0);if(e.checklist)updateLiveStats(e);}
static bool noteLocked(const Editor& e){return flag(store->notes[e.index],"Locked");}
static void applyLock(Editor& e){bool locked=noteLocked(e);SendMessageW(e.edit,EM_SETREADONLY,locked,0);SendMessageW(e.title,EM_SETREADONLY,locked,0);for(auto h:{e.tasks,e.taskInput,e.add})if(h)EnableWindow(h,!locked);SetWindowTextW(e.toolbar[6],locked?L"Unlock note":L"Lock note");InvalidateRect(e.toolbar[6],nullptr,FALSE);}
static void mode(Editor& e){trace("editor restore");e.loading=true;auto& n=store->notes[e.index];if(e.checklist){std::wstring text;if(n.contains("Tasks")&&n["Tasks"].is_array())for(auto& t:n["Tasks"]){if(!t.is_object())continue;text+=flag(t,"Done")?L"\u2611 ":L"\u2610 ";text+=wide(str(t,"Text"))+L"\r\n";}SetWindowTextW(e.edit,text.c_str());}else{bool loaded=false;try{auto raw=str(n,"RichText");std::string r;if((!plainRestore||flag(n,"NativeRichText"))&&raw.size()<1400000)r=unb64(raw);if((!plainRestore||flag(n,"NativeRichText"))&&r.size()<1024*1024&&r.find("\\\\object")==std::string::npos&&r.find("\\\\pict")==std::string::npos&&!r.empty())loaded=loadRtf(e.edit,r);}catch(...){}e.fallbackRtf=!loaded&&!str(n,"RichText").empty();if(!loaded)SetWindowTextW(e.edit,wide(str(n,"Text")).c_str());}SendMessageW(e.edit,EM_EMPTYUNDOBUFFER,0,0);e.modified=false;e.loading=false;taskRows(e);ShowWindow(e.edit,e.checklist?SW_HIDE:SW_SHOW);ShowWindow(e.tasks,e.checklist?SW_SHOW:SW_HIDE);ShowWindow(e.add,e.checklist?SW_SHOW:SW_HIDE);ShowWindow(e.taskInput,e.checklist?SW_SHOW:SW_HIDE);resize(e);applyLock(e);updateScroll(e);updateLiveStats(e);trace("editor restored");}
static void applyColor(Editor& e){using ThemeFn=HRESULT(WINAPI*)(HWND,LPCWSTR,LPCWSTR);static auto themeLibrary=LoadLibraryW(L"uxtheme.dll");static auto setTheme=themeLibrary?reinterpret_cast<ThemeFn>(GetProcAddress(themeLibrary,"SetWindowTheme")):nullptr;if(setTheme&&e.edit){setTheme(e.edit,CozyUI::darkTheme?L"DarkMode_Explorer":nullptr,nullptr);}if(e.scroll)InvalidateRect(e.scroll,nullptr,FALSE);auto c=color(str(store->notes[e.index],"Color","#F9E4AC"));SendMessageW(e.edit,EM_SETBKGNDCOLOR,0,paper(c));for(auto b:e.toolbar)if(b)InvalidateRect(b,nullptr,TRUE);if(e.title)InvalidateRect(e.title,nullptr,TRUE);if(e.tasks)InvalidateRect(e.tasks,nullptr,TRUE);CHARFORMAT2W f{};f.cbSize=sizeof(f);f.dwMask=CFM_COLOR;f.crTextColor=ink(c);SendMessageW(e.edit,EM_SETCHARFORMAT,SCF_DEFAULT,(LPARAM)&f);InvalidateRect(e.w,nullptr,TRUE);}
static void line(Graphics& g,Pen& p,float x,float y,float a,float b){g.DrawLine(&p,x,y,a,b);}
static void drawIcon(Graphics& g,int i,float x,float y,Color c){
 Pen p(c,1.4f);p.SetStartCap(LineCapRound);p.SetEndCap(LineCapRound);auto l=[&](float a,float b,float d,float e){line(g,p,x+a,y+b,x+d,y+e);};
 switch(i){case 0:{GraphicsPath path;path.AddBezier(x+1,y-7,x-10,y-8,x-10,y+8,x,y+7);path.AddBezier(x,y+7,x+5,y+7,x-1,y+2,x+4,y+2);path.AddBezier(x+4,y+2,x+11,y+2,x+7,y-7,x+1,y-7);path.CloseFigure();g.DrawPath(&p,&path);SolidBrush b(c);for(auto pos:{PointF(-4,-2),PointF(0,-4),PointF(4,-2),PointF(-4,2)})g.FillEllipse(&b,x+pos.X-1,y+pos.Y-1,2.f,2.f);break;}
 case 1:g.DrawEllipse(&p,x-7,y-7,14.f,14.f);g.DrawArc(&p,x-4,y-2,8.f,7.f,0,180);{SolidBrush b(c);g.FillEllipse(&b,x-4,y-3,2.f,2.f);g.FillEllipse(&b,x+2,y-3,2.f,2.f);}break;
 case 2:g.DrawEllipse(&p,x-6,y-2,12.f,9.f);g.DrawEllipse(&p,x-6,y-9,5.f,9.f);g.DrawEllipse(&p,x+1,y-9,5.f,9.f);break;
 case 3:case 4:case 5:{g.DrawRectangle(&p,x-3,y-5,10.f,13.f);l(-7,4,-7,-8);l(-7,-8,3,-8);if(i==3){l(-1,-1,5,-1);l(-1,2,4,2);l(-1,5,5,5);}if(i==4){l(-1,0,5,0);l(-1,3,3,3);}if(i==5){l(-1,2,5,2);l(2,-1,2,5);}break;}
 case 11:{PointF a[10];for(int k=0;k<10;k++){float ang=-1.5707963f+k*0.6283185f,rad=k%2?3.1f:7.f;a[k]=PointF(x+rad*cosf(ang),y+rad*sinf(ang));}g.DrawPolygon(&p,a,10);break;}
 case 6:g.DrawRectangle(&p,x-6,y-1,12.f,8.f);g.DrawArc(&p,x-4,y-8,8.f,12.f,180.f,180.f);l(0,2,0,4);break;
 case 12:g.DrawRectangle(&p,x-6,y-1,12.f,8.f);g.DrawArc(&p,x-1,y-8,8.f,12.f,180.f,180.f);l(0,2,0,4);break;
 case 7:l(-7,-7,-2,-7);l(-7,-7,-7,-2);l(7,7,2,7);l(7,7,7,2);l(-7,7,-1,1);l(7,-7,1,-1);l(-1,1,-1,5);l(1,-1,1,-5);break;
 case 8:g.DrawRectangle(&p,x-7,y-6,14.f,12.f);for(int k=0;k<3;k++)l(-3,-3+k*3,4,-3+k*3);break;
 case 9:g.DrawRectangle(&p,x-6,y-2,12.f,8.f);g.DrawRectangle(&p,x-7,y-6,14.f,4.f);l(-2,1,2,1);break;
 case 10:l(-7,-5,7,-5);l(-3,-8,3,-8);l(-5,-5,-4,7);l(5,-5,4,7);l(-4,7,4,7);l(-2,-2,-2,4);l(2,-2,2,4);break;
 }
}
static void format(Editor& e,DWORD effect,DWORD mask){if(e.checklist||noteLocked(e))return;CHARFORMAT2W f{};f.cbSize=sizeof(f);f.dwMask=mask;SendMessageW(e.edit,EM_GETCHARFORMAT,SCF_SELECTION,(LPARAM)&f);bool on=(f.dwMask&mask)&&(f.dwEffects&effect);f={};f.cbSize=sizeof(f);f.dwMask=mask;f.dwEffects=on?0:effect;SendMessageW(e.edit,EM_SETCHARFORMAT,SCF_SELECTION,(LPARAM)&f);e.modified=true;capture(e);SetFocus(e.edit);}
static void workspaceFormat(Editor& e,int action){if(e.checklist||noteLocked(e))return;if(action==1||action==2||action==3){CHARFORMAT2W f{};f.cbSize=sizeof(f);SendMessageW(e.edit,EM_GETCHARFORMAT,SCF_SELECTION,(LPARAM)&f);if(action==1){bool highlighted=(f.dwMask&CFM_BACKCOLOR)&&!(f.dwEffects&CFE_AUTOBACKCOLOR);f={};f.cbSize=sizeof(f);f.dwMask=CFM_BACKCOLOR;f.dwEffects=highlighted?CFE_AUTOBACKCOLOR:0;f.crBackColor=RGB(248,216,122);}else{LONG size=f.yHeight>0?f.yHeight:220;f={};f.cbSize=sizeof(f);f.dwMask=CFM_SIZE;f.yHeight=std::clamp(size+(action==2?20L:-20L),160L,720L);}SendMessageW(e.edit,EM_SETCHARFORMAT,SCF_SELECTION,(LPARAM)&f);}else{PARAFORMAT2 f{};f.cbSize=sizeof(f);f.dwMask=PFM_ALIGNMENT;f.wAlignment=action==4?PFA_LEFT:action==5?PFA_CENTER:PFA_RIGHT;SendMessageW(e.edit,EM_SETPARAFORMAT,0,(LPARAM)&f);}e.modified=true;capture(e);}
static void bullets(Editor& e){if(e.checklist||noteLocked(e))return;PARAFORMAT2 p{};p.cbSize=sizeof(p);SendMessageW(e.edit,EM_GETPARAFORMAT,0,(LPARAM)&p);bool on=p.wNumbering==PFN_BULLET;p={};p.cbSize=sizeof(p);p.dwMask=PFM_NUMBERING;p.wNumbering=on?0:PFN_BULLET;SendMessageW(e.edit,EM_SETPARAFORMAT,0,(LPARAM)&p);e.modified=true;capture(e);}
static void image(Editor& e){if(e.checklist||noteLocked(e))return;wchar_t path[MAX_PATH]{};OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=e.w;o.lpstrFile=path;o.nMaxFile=MAX_PATH;o.lpstrFilter=L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif\0\0";o.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;if(!GetOpenFileNameW(&o))return;Bitmap src(path);if(src.GetLastStatus()!=Ok||!src.GetWidth()||!src.GetHeight())return;UINT w=std::min(640u,src.GetWidth()),h=std::max(1u,(UINT)((double)src.GetHeight()*w/src.GetWidth()));if(h>1600){w=std::max(1u,w*1600/h);h=1600;}Bitmap scaled(w,h,PixelFormat24bppRGB);Graphics g(&scaled);g.Clear(Color::White);g.DrawImage(&src,0,0,(INT)w,(INT)h);CLSID png{};CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}",&png);IStream* s=nullptr;if(FAILED(CreateStreamOnHGlobal(nullptr,TRUE,&s)))return;if(scaled.Save(s,&png,nullptr)!=Ok){s->Release();return;}STATSTG st{};s->Stat(&st,STATFLAG_NONAME);HGLOBAL hg{};GetHGlobalFromStream(s,&hg);auto data=(unsigned char*)GlobalLock(hg);if(!data){s->Release();return;}std::string r="{\\rtf1\\ansi{\\pict\\pngblip\\picw"+std::to_string(w)+"\\pich"+std::to_string(h)+"\\picwgoal"+std::to_string(std::min(220u,w)*15)+"\\pichgoal"+std::to_string((unsigned)(h*std::min(220u,w)*15.0/w))+" ";const char* hex="0123456789abcdef";for(ULONGLONG i=0;i<st.cbSize.QuadPart;i++){r+=hex[data[i]>>4];r+=hex[data[i]&15];}r+="}}";GlobalUnlock(hg);s->Release();Input in{&r};EDITSTREAM stream{(DWORD_PTR)&in,0,streamIn};SendMessageW(e.edit,EM_STREAMIN,SF_RTF|SFF_SELECTION,(LPARAM)&stream);e.modified=true;capture(e);}
static void showNote(size_t index,bool activate=true);
static int activeWorkspace=0; // 0 = All, 1 = Work, 2 = Personal
static const char* workspaceNames[]={"All","Work","Personal"};
static bool inWorkspace(const json& n,int scope){return scope==0||str(n,"Workspace")==workspaceNames[scope];}
static void switchWorkspace(int scope);
static void workspaceControls(HWND owner);
static void persistSettings();
static bool available(const json& n){return !flag(n,"Trashed")&&!flag(n,"Archived");}
static std::vector<size_t> startupNotesCpp(const json& notes,int scope){
 std::vector<size_t> result;size_t recent=notes.size();long long newest=-1;
 for(size_t i=0;i<notes.size();i++){const auto& n=notes[i];if(!available(n)||!inWorkspace(n,scope))continue;if(!flag(n,"Hidden"))result.push_back(i);long long stamp=0;auto t=n.find("LastOpened");if(t!=n.end()&&t->is_number_integer())stamp=t->get<long long>();if(stamp>=newest){newest=stamp;recent=i;}}
 if(result.empty()&&recent<notes.size())result.push_back(recent);return result;
}
static bool inViewCpp(const json& n,int scope,int view){
 if(!inWorkspace(n,scope))return false;
 if(view==0)return available(n);
 if(view==1)return available(n)&&flag(n,"Favorite");
 if(view==2)return flag(n,"Archived")&&!flag(n,"Trashed");
 if(view==3)return flag(n,"Trashed");
 return true;
}

#ifdef KAPOY_RUST_CORE
extern "C" bool kapoy_in_view(unsigned flags,int view);
extern "C" unsigned kapoy_startup(unsigned flags,long long opened,long long newest);
static unsigned noteFlags(const json& n,int scope,bool startup,bool favorites){
 if(!inWorkspace(n,scope))return 16u;
 return (flag(n,"Trashed")?1u:0u)|(flag(n,"Archived")?2u:0u)
       |(favorites&&flag(n,"Favorite")?4u:0u)|(startup&&flag(n,"Hidden")?8u:0u);
}
static bool inView(const json& n,int scope,int view){
 return kapoy_in_view(noteFlags(n,scope,false,view==1),view);
}
static std::vector<size_t> startupNotesRust(const json& notes,int scope){
 std::vector<size_t> result;
 size_t fallback=notes.size();
 long long newest=-1;
 for(size_t i=0;i<notes.size();++i){
  const auto& n=notes[i];
  const auto t=n.find("LastOpened");
  const long long stamp=t!=n.end()&&t->is_number_integer()?t->get<long long>():0;
  switch(kapoy_startup(noteFlags(n,scope,true,false),stamp,newest)){
   case 1: result.push_back(i);break;
   case 2: newest=stamp;fallback=i;break;
  }
 }
 if(result.empty()&&fallback<notes.size())result.push_back(fallback);
 return result;
}
static std::vector<size_t> startupNotes(const json& notes){return startupNotesRust(notes,activeWorkspace);}
static void testNoteParity(){
 json fixtures=json::array();
 for(int bits=0;bits<16;++bits)for(int ws=0;ws<4;++ws){
  json n={{"Trashed",bool(bits&1)},{"Archived",bool(bits&2)},
          {"Favorite",bool(bits&4)},{"Hidden",bool(bits&8)}};
  if(ws==1||ws==2)n["Workspace"]=workspaceNames[ws];
  if(ws==3)n["Workspace"]="Legacy";
  fixtures.push_back(n);
 }
 for(int scope=0;scope<3;++scope){
  auto check=[&](const json& notes){
   if(startupNotesRust(notes,scope)!=startupNotesCpp(notes,scope))
    throw std::runtime_error("Startup selection mismatch: "+notes.dump());
  };
  check(json::array());
  for(const auto& a:fixtures){
   for(int view=-1;view<=3;++view)
    if(inView(a,scope,view)!=inViewCpp(a,scope,view))
     throw std::runtime_error("Dashboard selection mismatch: "+a.dump());
   for(const auto& b:fixtures){
    auto pair=json::array({a,b});
    check(pair);
    pair[0]["LastOpened"]=12;
    pair[1]["LastOpened"]="invalid";
    check(pair);
    pair[1]["LastOpened"]=13;
    check(pair);
    pair[0]["LastOpened"]=-2;
    pair[1]["LastOpened"]=-3;
    check(pair);
   }
  }
  check(fixtures);
 }
}
#else
static bool inView(const json& n,int scope,int view){return inViewCpp(n,scope,view);}
static std::vector<size_t> startupNotes(const json& notes){return startupNotesCpp(notes,activeWorkspace);}
#endif
static void restoreStartup();
// Snapshot occupied rectangles once; include exact work-area and note edges before the coarse grid.
static POINT choosePlacement(const RECT& work,int width,int height,int preferredX,int preferredY,const std::vector<RECT>& occupied){
 const LONG left=work.left+12,top=work.top+12,right=std::max(left,work.right-width-12),bottom=std::max(top,work.bottom-height-12);
 POINT bestPoint{std::clamp((LONG)preferredX,left,right),std::clamp((LONG)preferredY,top,bottom)};long long best=LLONG_MAX;
 auto consider=[&](LONG x,LONG y){RECT candidate{x,y,x+width,y+height};long long overlap=0;for(const auto& bounds:occupied){RECT hit{};if(IntersectRect(&hit,&candidate,&bounds))overlap+=(long long)(hit.right-hit.left)*(hit.bottom-hit.top);if(overlap>=best)return;}if(overlap<best){best=overlap;bestPoint={x,y};}};
 consider(bestPoint.x,bestPoint.y);if(!best)return bestPoint;
 for(const auto& r:occupied){for(LONG x:{r.left-width-8,r.right+8,r.left-width,r.right})for(LONG y:{r.top-height-8,r.bottom+8,r.top,r.top-height,r.bottom}){consider(std::clamp(x,left,right),std::clamp(y,top,bottom));if(!best)return bestPoint;}for(LONG x:{left,right})for(LONG y:{r.top-height,r.bottom,r.top}){consider(x,std::clamp(y,top,bottom));if(!best)return bestPoint;}}
 for(LONG y=top;;y=std::min(bottom,y+28)){for(LONG x=left;;x=std::min(right,x+28)){consider(x,y);if(!best)return bestPoint;if(x==right)break;}if(y==bottom)break;}
 return bestPoint;
}
// Keep note placement in the current desktop coordinate space, including secondary monitors.
static RECT fitNoteToWorkArea(RECT bounds,const RECT& work){
 // Invalid work areas can occur while display topology is changing. Do not rewrite saved geometry.
 if(work.right<=work.left||work.bottom<=work.top||bounds.right<=bounds.left||bounds.bottom<=bounds.top)return bounds;
 LONG width=std::min(bounds.right-bounds.left,std::max(260L,work.right-work.left));
 LONG height=std::min(bounds.bottom-bounds.top,std::max(82L,work.bottom-work.top));
 LONG x=std::clamp(bounds.left,work.left,std::max(work.left,work.right-width));
 LONG y=std::clamp(bounds.top,work.top,std::max(work.top,work.bottom-height));
 return {x,y,x+width,y+height};
}
static bool noteWorkArea(const RECT& bounds,RECT& work){
 MONITORINFO mi{sizeof(mi)};
 if(GetMonitorInfoW(MonitorFromRect(&bounds,MONITOR_DEFAULTTONEAREST),&mi)&&mi.rcWork.right>mi.rcWork.left&&mi.rcWork.bottom>mi.rcWork.top){work=mi.rcWork;return true;}
 RECT fallback{};if(SystemParametersInfoW(SPI_GETWORKAREA,0,&fallback,0)&&fallback.right>fallback.left&&fallback.bottom>fallback.top){work=fallback;return true;}
 return false;
}
struct WindowDpiScope {
 using SwitchFn=DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT);
 static SwitchFn api(){static auto fn=reinterpret_cast<SwitchFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetThreadDpiAwarenessContext"));return fn;}
 DPI_AWARENESS_CONTEXT prior=nullptr;
 explicit WindowDpiScope(DPI_AWARENESS_CONTEXT context=DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2){if(auto fn=api())prior=fn(context);}
 ~WindowDpiScope(){if(prior)api()(prior);}
 WindowDpiScope(const WindowDpiScope&)=delete;
 WindowDpiScope& operator=(const WindowDpiScope&)=delete;
};

static void fitNoteToCurrentDisplay(HWND w){WindowDpiScope noteContext;
 auto it=editors.find(w);if(it==editors.end())return;auto& e=*it->second;
 if(e.moving||!IsWindowVisible(w)||IsIconic(w)){e.fitAfterRestore=true;return;}
 RECT bounds{},work{};if(!GetWindowRect(w,&bounds)||!noteWorkArea(bounds,work)){e.fitAfterRestore=true;return;}
 e.fitAfterRestore=false;auto fitted=fitNoteToWorkArea(bounds,work);
 if(!EqualRect(&bounds,&fitted)&&!SetWindowPos(w,nullptr,fitted.left,fitted.top,fitted.right-fitted.left,fitted.bottom-fitted.top,SWP_NOZORDER|SWP_NOACTIVATE))e.fitAfterRestore=true;
}
static void queueDisplayFit(Editor& e){
 if(e.fitAfterRestore&&!e.displayFitQueued&&!e.moving&&!IsIconic(e.w)&&IsWindowVisible(e.w))
  e.displayFitQueued=PostMessageW(e.w,WM_APP+14,0,0)!=FALSE;
}
static int dpiPixels(int logical,UINT dpi){return MulDiv(logical,(int)(dpi>=48&&dpi<=768?dpi:96),96);}
static UINT windowDpi(HWND w){
 using GetDpiFn=UINT(WINAPI*)(HWND);static auto getDpi=reinterpret_cast<GetDpiFn>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
 UINT dpi=getDpi?getDpi(w):96;return dpi>=48&&dpi<=768?dpi:96;
}
static int snapDistance(HWND w){return dpiPixels(12,windowDpi(w));}
// Scope physical coordinates to the tooltip or Settings window. Never change the DPI
// context used to read or save the parent note's geometry.
static RECT hoverBoundsCpp(RECT anchor,RECT work,SIZE text,UINT dpi){
 auto px=[dpi](int v){return dpiPixels(v,dpi);};
 int width=std::min(std::max(px(100),int(text.cx)+px(26)),std::max(1,int(work.right-work.left)));
 int height=std::min(std::max(px(30),int(text.cy)+px(8)),std::max(1,int(work.bottom-work.top)));
 LONG x=std::clamp(anchor.left+(anchor.right-anchor.left-width)/2,work.left,std::max(work.left,work.right-width));
 LONG y=anchor.top-height-px(6);
 if(y<work.top)y=anchor.bottom+px(6);
 y=std::clamp(y,work.top,std::max(work.top,work.bottom-height));
 return {x,y,x+width,y+height};
}
#ifdef KAPOY_RUST_CORE
extern "C" RECT kapoy_hover_bounds(RECT,RECT,LONG,LONG,UINT);
#endif
static RECT hoverBounds(RECT anchor,RECT work,SIZE extent,UINT dpi){
#ifdef KAPOY_RUST_CORE
 return kapoy_hover_bounds(anchor,work,extent.cx,extent.cy,dpi);
#else
 return hoverBoundsCpp(anchor,work,extent,dpi);
#endif
}
static void testHoverBounds(){
#ifdef KAPOY_RUST_CORE
 for(UINT dpi:{0u,48u,96u,120u,144u,168u,192u,240u,288u,384u,768u,769u})
 for(RECT work:{RECT{-1920,-240,0,840},RECT{0,0,40,20},RECT{600,10,2200,1010}})
 for(LONG x:{work.left,work.left+15,(work.left+work.right)/2,work.right-30})
 for(LONG y:{work.top,work.top+30,(work.top+work.bottom)/2,work.bottom-30})
 for(SIZE extent:{SIZE{0,0},SIZE{115,14},SIZE{5000,4000}}){
  RECT button{x,y,x+30,y+30};
  auto a=hoverBoundsCpp(button,work,extent,dpi),b=hoverBounds(button,work,extent,dpi);
  if(!EqualRect(&a,&b))throw std::runtime_error("Rust label bounds mismatch");
 }
 {
  using namespace CozyUI;
  const auto oldTheme=themeId;
  for(int id=-1;id<=6;++id){
   selectThemeCpp(id);
   const auto palette=kapoy_palette(id);
   Color expected[]={CozyUI::cream,CozyUI::white,CozyUI::ink,CozyUI::muted,CozyUI::border,CozyUI::orange,CozyUI::coral,activeFillCpp(),pressedFillCpp()};
   for(int k=0;k<9;++k)if(expected[k].GetValue()!=palette.colors[k])
    throw std::runtime_error("Rust theme mismatch");
  }
  selectTheme(oldTheme);
 }
#endif
 for(UINT dpi:{96u,120u,144u,168u,192u,240u,288u,384u}){
  RECT work{-1920,-240,0,840};
  auto upper=hoverBounds({-1920,-240,-1890,-210},work,{0,0},dpi);
  auto lower=hoverBounds({-30,810,0,840},work,{dpiPixels(150,dpi),dpiPixels(16,dpi)},dpi);
  if(upper.left!=work.left||upper.top!=-210+dpiPixels(6,dpi)||upper.right-upper.left!=dpiPixels(100,dpi)
    ||lower.right!=work.right||lower.bottom!=810-dpiPixels(6,dpi)||lower.bottom-lower.top!=dpiPixels(30,dpi)
    ||lower.right-lower.left!=dpiPixels(150,dpi)+dpiPixels(26,dpi))throw std::runtime_error("Hover DPI placement");
  auto tiny=hoverBounds({5,5,20,25},{0,0,40,20},{600,100},dpi);
  if(tiny.left||tiny.top||tiny.right!=40||tiny.bottom!=20)throw std::runtime_error("Small hover work area");
 }
}
static void createWindow(json n){WindowDpiScope noteContext;RECT base{100,100,430,410};HWND active=GetForegroundWindow();if(!editors.count(active)&&!editors.empty())active=editors.rbegin()->first;if(editors.count(active))GetWindowRect(active,&base);RECT work{};if(!noteWorkArea(base,work))work=base;int width=std::clamp(num(n,"Width",330),260,1000),height=std::clamp(num(n,"Height",310),200,1000);if(editors.count(active)){width=editors.at(active)->px(width);height=editors.at(active)->px(height);}int left=work.left+12,top=work.top+12,right=std::max(left,(int)work.right-width-12),bottom=std::max(top,(int)work.bottom-height-12);int x=std::clamp((int)base.left+(editors.empty()?0:28),left,right),y=std::clamp((int)base.top+(editors.empty()?0:28),top,bottom);std::vector<RECT> occupied;occupied.reserve(editors.size());for(auto& [w,e]:editors){if(!IsWindowVisible(w)||IsIconic(w))continue;RECT bounds{},hit{};if(GetWindowRect(w,&bounds)&&IntersectRect(&hit,&bounds,&work))occupied.push_back(hit);}auto placement=choosePlacement(work,width,height,x,y,occupied);x=placement.x;y=placement.y;n["X"]=x;n["Y"]=y;if(activeWorkspace&&!n.contains("Workspace"))n["Workspace"]=workspaceNames[activeWorkspace];store->notes.push_back(n);mark();showNote(store->notes.size()-1);refreshList();}

static HWND cards=nullptr;
static void newWindow();
static void showAll();static void hideAll();static void settings();
static int listFilter=0;static std::set<std::string> selectedNotes;static std::string filterColor,filterCategory;static bool duplicatesOnly=false;
static int cardWidth=235,cardSort=0;static bool startInTray=false;static bool companionVisible=true;static int companionSize=48;static DWORD customAccent=0xffffffff,customSurface=0xffffffff;
static int cardScroll=0,cardFocus=0;static bool cardDrag=false;static bool cozySmokeOk=true;static json smokeChecks=json::object();static void smokeCheck(const std::string& name,bool ok){smokeChecks[name]=ok;cozySmokeOk=cozySmokeOk&&ok;}
static void openCard(size_t row){WindowDpiScope systemContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);if(row>=listIds.size())return;auto i=listIds[row];auto& n=store->notes[i];n["Trashed"]=false;n["Archived"]=false;showNote(i);mark();refreshList();}
static std::wstring dashboardSearchText(const json& n){auto s=wide(str(n,"Text")+" "+str(n,"Title")+" "+str(n,"Tags")+" "+str(n,"Category")+" "+str(n,"Color")+" "+str(n,"Workspace"));if(n.contains("Tasks")&&n["Tasks"].is_array())for(const auto& t:n["Tasks"])s+=L" "+wide(str(t,"Text"));for(auto& ch:s)ch=towlower(ch);return s;}
#include "dashboard.hpp"
#include "dashboard_test.hpp"
static void refreshList(){if(!store||!cards||!IsWindow(cards))return;trace("refreshing note cards");auto q=getText(searchBox);for(auto& ch:q)ch=towlower(ch);std::vector<std::wstring> terms;for(size_t from=0;from<q.size();){auto start=q.find_first_not_of(L" \t\r\n",from);if(start==std::wstring::npos)break;auto end=q.find_first_of(L" \t\r\n",start);terms.push_back(q.substr(start,end==std::wstring::npos?end:end-start));if(end==std::wstring::npos)break;from=end;}
 Dashboard::Query query{activeWorkspace,listFilter,cardSort,duplicatesOnly,filterColor,filterCategory,std::move(terms)};
#ifdef KAPOY_RUST_CORE
 listIds=Dashboard::hybrid(store->notes,query);
#else
 listIds=Dashboard::reference(store->notes,query);
#endif
 cardScroll=cardFocus=0;ShowWindow(cards,listIds.empty()?SW_HIDE:SW_SHOW);InvalidateRect(cards,nullptr,FALSE);if(listWindow)InvalidateRect(listWindow,nullptr,FALSE);trace("note cards ready");}
static UINT dashboardDpi=96,dashboardRequested=96;
static int dashPx(int value){return dpiPixels(value,dashboardDpi);}
static float dashF(int value){return float(dashPx(value));}
static int cardColumns(int width){return std::max(1,width/dashPx(cardWidth));}
static int cardIndexAt(int x,int y,int width,int scroll){
 int usable=width-dashPx(12),cols=cardColumns(usable),cell=std::max(1,usable/cols);
 if(x<0||y<0||x>=cell*cols)return -1;
 return ((y+scroll)/dashPx(158))*cols+x/cell;
}
static void dashboardButton(const DRAWITEMSTRUCT* d,bool primary,bool active,Color background){
 CozyUI::button(d->hDC,d->rcItem,L"",primary,active,(d->itemState&ODS_SELECTED)!=0,(d->itemState&ODS_FOCUS)!=0,background);
 wchar_t label[256]{};GetWindowTextW(d->hwndItem,label,256);Graphics g(d->hDC);
 float pad=dashF(3);
 CozyUI::text(g,label,RectF(pad,0,float(d->rcItem.right)-2*pad,float(d->rcItem.bottom)),dashF(14),false,primary?Color::White:CozyUI::ink,true);
}
static long long reminderNumber(const json& n,const char* key){auto it=n.find(key);return it!=n.end()&&it->is_number_integer()?it->get<long long>():0;}
static void scheduleReminder(json& n,long long now,int minutes,int repeat){n["ReminderDue"]=now+60LL*minutes;n["ReminderRepeat"]=repeat;n["ReminderPending"]=false;n["ReminderSnooze"]=0;}
static bool advanceReminderCpp(json& n,long long now){if(!available(n))return false;auto snooze=reminderNumber(n,"ReminderSnooze");if(snooze>0&&snooze<=now){n["ReminderSnooze"]=0;n["ReminderPending"]=true;return true;}auto due=reminderNumber(n,"ReminderDue");if(due<=0||due>now)return false;n["ReminderPending"]=true;auto repeat=reminderNumber(n,"ReminderRepeat");if(repeat>0&&repeat<=10080){auto period=repeat*60;n["ReminderDue"]=now+period-(now-due)%period;}else n["ReminderDue"]=0;return true;}
#ifdef KAPOY_RUST_CORE
extern "C" long long kapoy_advance(long long now,long long due,long long snooze,long long minutes);
static bool advanceReminder(json& n,long long now){
 if(!available(n))return false;
 const auto result=kapoy_advance(now,reminderNumber(n,"ReminderDue"),
     reminderNumber(n,"ReminderSnooze"),reminderNumber(n,"ReminderRepeat"));
 if(result==-2)n["ReminderSnooze"]=0;
 else if(result>=0)n["ReminderDue"]=result;
 else return false;
 n["ReminderPending"]=true;
 return true;
}
static void testReminderParity(){
 auto compare=[](json note,long long now){
  auto original=note;
  const bool expected=advanceReminderCpp(original,now);
  const bool actual=advanceReminder(note,now);
  if(actual!=expected||note!=original)throw std::runtime_error("Rust reminder mismatch: "+original.dump()+" / "+note.dump());
 };
 for(int state=0;state<4;++state)
 for(int due : {-1,0,1,999,1000,1001})
 for(int snooze : {-1,0,999,1000,1001})
 for(int repeat : {-1,0,1,15,1440,10080,10081})
 for(int now : {0,999,1000,1001,605800,2000000000})
 for(bool pending : {false,true}){
  compare(json{{"Trashed",bool(state&1)},{"Archived",bool(state&2)},
    {"ReminderDue",due},{"ReminderSnooze",snooze},{"ReminderRepeat",repeat},
    {"ReminderPending",pending},{"Text","untouched"}},now);
 }
 compare(json::object(),1000);
 compare(json{{"ReminderDue","invalid"},{"ReminderSnooze",nullptr}},1000);
 compare(json{{"ReminderDue",900},{"ReminderRepeat",1.5}},1000);
}
#else
static bool advanceReminder(json& n,long long now){return advanceReminderCpp(n,now);}
#endif
static void reminderTick(){if(smoke||loadingStore||loadError||!store)return;auto now=(long long)std::time(nullptr);int count=0;for(auto& n:store->notes)if(advanceReminder(n,now))++count;if(!count)return;mark();NOTIFYICONDATAW ni{sizeof(ni)};ni.hWnd=hub;ni.uID=1;ni.uFlags=NIF_INFO;wcscpy_s(ni.szInfoTitle,L"Kapoy Sticky reminder");auto message=std::to_wstring(count)+(count==1?L" note is due.":L" notes are due.")+L" Open the dashboard to review or snooze.";wcsncpy_s(ni.szInfo,message.c_str(),_TRUNCATE);ni.dwInfoFlags=NIIF_INFO;Shell_NotifyIconW(NIM_MODIFY,&ni);refreshList();}
static void exportNote(HWND owner,size_t i,int format){
 if(i>=store->notes.size())return;try{for(auto& [hw,e]:editors)if(e->index==i)capture(*e);auto n=store->notes[i];std::string data;if(format==2)data=json::array({n}).dump(2);else if(format==1){auto raw=str(n,"RichText");if(flag(n,"ChecklistMode")||raw.empty()){MessageBoxW(owner,L"No rich-text content is available. Export as TXT or JSON instead.",L"Kapoy Sticky",MB_OK|MB_ICONINFORMATION);return;}data=unb64(raw);if(data.rfind("{\\rtf",0)!=0)throw std::runtime_error("Invalid RTF");}else{data="\xEF\xBB\xBF"+str(n,"Title","Untitled")+"\r\n\r\n"+str(n,"Text");if(flag(n,"ChecklistMode")&&n.contains("Tasks")&&n["Tasks"].is_array()){data="\xEF\xBB\xBF"+str(n,"Title","Untitled")+"\r\n\r\n";for(auto& task:n["Tasks"])data+=(flag(task,"Done")?"[x] ":"[ ] ")+str(task,"Text")+"\r\n";}}wchar_t filename[32768]=L"Kapoy-note";OPENFILENAMEW of{sizeof(of)};of.hwndOwner=owner;of.lpstrFile=filename;of.nMaxFile=32768;of.lpstrFilter=format==2?L"JSON notes (*.json)\0*.json\0\0":format==1?L"Rich text (*.rtf)\0*.rtf\0\0":L"Text (*.txt)\0*.txt\0\0";of.lpstrDefExt=format==2?L"json":format==1?L"rtf":L"txt";of.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;if(!GetSaveFileNameW(&of))return;auto destination=fs::path(filename);auto canonical=fs::weakly_canonical(destination);auto root=fs::weakly_canonical(store->path.parent_path());auto rel=canonical.lexically_relative(root);if(!rel.empty()&&*rel.begin()!=L".."||canonical==root)throw std::runtime_error("Protected data directory");auto tmp=destination;tmp+=L".tmp-"+wide(newId());try{std::ofstream output(tmp,std::ios::binary);output.write(data.data(),data.size());output.close();if(!output)throw std::runtime_error("Export write");if(!MoveFileExW(tmp.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Export replace");}catch(...){std::error_code ec;fs::remove(tmp,ec);throw;}}catch(...){MessageBoxW(owner,L"Export failed. Existing notes and destination files were preserved.",L"Kapoy Sticky",MB_OK|MB_ICONERROR);}}
static void workspaceMenu(HWND w,size_t row){WindowDpiScope systemContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);if(row>=listIds.size())return;auto index=listIds[row];auto id=str(store->notes[index],"Id");if(!selectedNotes.count(id)){selectedNotes.clear();selectedNotes.insert(id);}std::vector<size_t> targets;for(auto i:listIds)if(selectedNotes.count(str(store->notes[i],"Id")))targets.push_back(i);HMENU menu=CreatePopupMenu(),colors=CreatePopupMenu(),categories=CreatePopupMenu(),assign=CreatePopupMenu();AppendMenuW(menu,MF_STRING,1,L"Favorite selected");AppendMenuW(menu,MF_STRING,2,L"Remove favorite from selected");AppendMenuW(menu,MF_STRING,3,L"Open selected");HMENU workspaces=CreatePopupMenu();AppendMenuW(workspaces,MF_STRING,800,L"Unassigned");AppendMenuW(workspaces,MF_STRING,801,L"Work");AppendMenuW(workspaces,MF_STRING,802,L"Personal");AppendMenuW(menu,MF_POPUP,(UINT_PTR)workspaces,L"Move selected to workspace");AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(colors,MF_STRING,10,L"All colors");for(int i=0;i<8;i++)AppendMenuW(colors,MF_STRING,11+i,colorNames[i]);AppendMenuW(menu,MF_POPUP,(UINT_PTR)colors,L"Filter by color");std::set<std::string> cats;for(auto& n:store->notes){auto cat=str(n,"Category");if(!cat.empty())cats.insert(cat);}std::vector<std::string> names(cats.begin(),cats.end());if(names.size()>100)names.resize(100);AppendMenuW(categories,MF_STRING,30,L"All categories");AppendMenuW(assign,MF_STRING,31,L"No category");for(size_t i=0;i<names.size();i++){AppendMenuW(categories,MF_STRING,100+i,wide(names[i]).c_str());AppendMenuW(assign,MF_STRING,300+i,wide(names[i]).c_str());}AppendMenuW(assign,MF_STRING,32,L"Use current search text as new category");AppendMenuW(menu,MF_POPUP,(UINT_PTR)categories,L"Filter by category");AppendMenuW(menu,MF_POPUP,(UINT_PTR)assign,L"Assign category to selected");AppendMenuW(menu,MF_STRING|(duplicatesOnly?MF_CHECKED:0),4,L"Show exact duplicate notes");AppendMenuW(menu,MF_STRING,5,L"Clear filters and selection");HMENU reminder=CreatePopupMenu();AppendMenuW(reminder,MF_STRING,500,L"In 15 minutes");AppendMenuW(reminder,MF_STRING,501,L"In 1 hour");AppendMenuW(reminder,MF_STRING,502,L"In 24 hours");AppendMenuW(reminder,MF_STRING,503,L"Every 24 hours");AppendMenuW(reminder,MF_STRING,504,L"Every 7 days");AppendMenuW(reminder,MF_STRING,505,L"Snooze 10 minutes");AppendMenuW(reminder,MF_STRING,506,L"Dismiss notification");AppendMenuW(reminder,MF_STRING,507,L"Cancel reminder");AppendMenuW(menu,MF_POPUP,(UINT_PTR)reminder,L"Reminders for selected");HMENU appearance=CreatePopupMenu(),opacity=CreatePopupMenu(),fonts=CreatePopupMenu();AppendMenuW(appearance,MF_STRING,600,L"Custom sticker color...");for(int i=0;i<4;i++)AppendMenuW(opacity,MF_STRING,601+i,(std::to_wstring(100-i*10)+L"% opacity").c_str());AppendMenuW(appearance,MF_POPUP,(UINT_PTR)opacity,L"Opacity");for(int i=0;i<5;i++){const int pts[]={9,11,13,16,20};AppendMenuW(fonts,MF_STRING,610+i,(std::to_wstring(pts[i])+L" pt").c_str());}AppendMenuW(appearance,MF_POPUP,(UINT_PTR)fonts,L"Default typing font size");AppendMenuW(appearance,MF_STRING,620,L"Toggle minimal toolbar");AppendMenuW(menu,MF_POPUP,(UINT_PTR)appearance,L"Appearance for selected");HMENU exports=CreatePopupMenu();AppendMenuW(exports,MF_STRING,700,L"Export this note as TXT");AppendMenuW(exports,MF_STRING,701,L"Export this note as RTF");AppendMenuW(exports,MF_STRING,702,L"Export this note as JSON");AppendMenuW(menu,MF_POPUP,(UINT_PTR)exports,L"Export note");if(!available(store->notes[index]))AppendMenuW(menu,MF_STRING,703,L"Restore selected notes");POINT pt{};GetCursorPos(&pt);int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,w,nullptr);DestroyMenu(menu);if(cmd==1||cmd==2){for(auto i:targets)if(available(store->notes[i]))store->notes[i]["Favorite"]=cmd==1;for(auto& [hw,ed]:editors)InvalidateRect(ed->toolbar[6],nullptr,FALSE);mark();}else if(cmd==3){for(auto i:targets)if(available(store->notes[i]))showNote(i);}else if(cmd==4)duplicatesOnly=!duplicatesOnly;else if(cmd==5){filterColor.clear();filterCategory.clear();duplicatesOnly=false;selectedNotes.clear();SetWindowTextW(searchBox,L"");}else if(cmd==10)filterColor.clear();else if(cmd>=11&&cmd<=18)filterColor=utf8(palette[cmd-11]);else if(cmd==30)filterCategory.clear();else if(cmd>=100&&cmd<100+(int)names.size())filterCategory=names[cmd-100];else if(cmd==31||cmd==32||(cmd>=300&&cmd<300+(int)names.size())){std::string cat;if(cmd==32){auto s=getText(searchBox);if(s.empty())return;if(s.size()>64){s.resize(64);if(s.back()>=0xD800&&s.back()<=0xDBFF)s.pop_back();}cat=utf8(s);}else if(cmd>=300)cat=names[cmd-300];for(auto i:targets)store->notes[i]["Category"]=cat;mark();if(cmd==32)SetWindowTextW(searchBox,L"");}if(cmd>=500&&cmd<=507){auto now=(long long)std::time(nullptr);for(auto i:targets){auto& n=store->notes[i];if(!available(n))continue;if(cmd<=504){const int mins[]={15,60,1440,1440,10080};scheduleReminder(n,now,mins[cmd-500],cmd>=503?mins[cmd-500]:0);}else if(cmd==505){if(!flag(n,"ReminderPending"))continue;n["ReminderSnooze"]=now+600;n["ReminderPending"]=false;}else if(cmd==506){n["ReminderPending"]=false;n["ReminderSnooze"]=0;}else{n["ReminderPending"]=false;n["ReminderDue"]=0;n["ReminderRepeat"]=0;n["ReminderSnooze"]=0;}}mark();}if(cmd==600||(cmd>=601&&cmd<=604)||(cmd>=610&&cmd<=614)||cmd==620){COLORREF chosen=0;bool apply=true;if(cmd==600){static COLORREF customs[16]{};CHOOSECOLORW cc{sizeof(cc)};cc.hwndOwner=w;cc.rgbResult=color(str(store->notes[index],"Color","#F9E4AC"));cc.lpCustColors=customs;cc.Flags=CC_RGBINIT|CC_FULLOPEN;apply=ChooseColorW(&cc)!=FALSE;chosen=cc.rgbResult;}if(apply){for(auto i:targets){auto& n=store->notes[i];if(cmd==600){char hex[8]{};sprintf_s(hex,"#%02X%02X%02X",GetRValue(chosen),GetGValue(chosen),GetBValue(chosen));n["Color"]=hex;}else if(cmd>=601&&cmd<=604)n["Opacity"]=100-(cmd-601)*10;else if(cmd>=610&&cmd<=614){const int pts[]={9,11,13,16,20};n["NoteFontSize"]=pts[cmd-610];}else n["MinimalToolbar"]=!flag(n,"MinimalToolbar");for(auto& [hw,ed]:editors)if(ed->index==i){if(cmd==600)applyColor(*ed);else if(cmd<=604)applyOpacity(*ed);else if(cmd<=614)applyNoteFont(*ed);else resize(*ed);}}mark();}}if(cmd>=800&&cmd<=802){std::vector<HWND> close;for(auto i:targets){store->notes[i]["Workspace"]=cmd==800?"":workspaceNames[cmd-800];if(!inWorkspace(store->notes[i],activeWorkspace))for(auto& [hw,ed]:editors)if(ed->index==i)close.push_back(hw);}for(auto hw:close)DestroyWindow(hw);mark();}if(cmd>=700&&cmd<=702)exportNote(w,index,cmd-700);if(cmd==703){for(auto i:targets){store->notes[i]["Trashed"]=false;store->notes[i]["Archived"]=false;}mark();}if(cmd)refreshList();}
static LRESULT CALLBACK cardProc(HWND w,UINT m,WPARAM p,LPARAM l){RECT r;GetClientRect(w,&r);int cols=cardColumns(r.right-dashPx(12)),cw=std::max(1,((int)r.right-dashPx(12))/cols),rows=(int)(listIds.size()+cols-1)/cols;int maxScroll=std::max(0,rows*dashPx(158)-(int)r.bottom),thumb=rows?std::min((int)r.bottom,std::max(dashPx(24),(int)((double)r.bottom*r.bottom/(rows*dashPx(158))))):0;auto clampScroll=[&]{cardScroll=std::clamp(cardScroll,0,std::max(0,rows*dashPx(158)-(int)r.bottom));};switch(m){
case WM_SIZE:clampScroll();InvalidateRect(w,nullptr,FALSE);return 0;
case WM_MOUSEWHEEL:cardScroll-=GET_WHEEL_DELTA_WPARAM(p)/WHEEL_DELTA*dashPx(100);clampScroll();InvalidateRect(w,nullptr,FALSE);return 0;
case WM_LBUTTONUP:case WM_CAPTURECHANGED:cardDrag=false;if(GetCapture()==w)ReleaseCapture();return 0;
case WM_MOUSEMOVE:if(cardDrag){int next=std::clamp((int)((GET_Y_LPARAM(l)-thumb/2)*(double)maxScroll/std::max(1,(int)r.bottom-thumb)),0,maxScroll);if(next!=cardScroll){cardScroll=next;InvalidateRect(w,nullptr,FALSE);}}return 0;
case WM_LBUTTONDOWN:{SetFocus(w);if(maxScroll&&GET_X_LPARAM(l)>=r.right-dashPx(12)){cardDrag=true;SetCapture(w);SendMessageW(w,WM_MOUSEMOVE,p,l);return 0;}int index=cardIndexAt(GET_X_LPARAM(l),GET_Y_LPARAM(l),r.right,cardScroll);if(index>=0){size_t i=(size_t)index;if(i<listIds.size()){cardFocus=(int)i;if(p&MK_CONTROL){auto id=str(store->notes[listIds[i]],"Id");if(!selectedNotes.erase(id))selectedNotes.insert(id);InvalidateRect(w,nullptr,FALSE);}else{selectedNotes.clear();openCard(i);}}}return 0;}
case WM_CONTEXTMENU:{POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};if(pt.x==-1&&pt.y==-1){workspaceMenu(w,cardFocus);return 0;}ScreenToClient(w,&pt);int index=cardIndexAt(pt.x,pt.y,r.right,cardScroll);if(index>=0)workspaceMenu(w,(size_t)index);return 0;}
case WM_KEYDOWN:if(p==L'A'&&(GetKeyState(VK_CONTROL)&0x8000)){selectedNotes.clear();for(auto i:listIds)selectedNotes.insert(str(store->notes[i],"Id"));InvalidateRect(w,nullptr,FALSE);return 0;}if(p==VK_ESCAPE){selectedNotes.clear();InvalidateRect(w,nullptr,FALSE);return 0;}if(p==L'C'&&(GetKeyState(VK_CONTROL)&0x8000)&&cardFocus>=0&&(size_t)cardFocus<listIds.size()){auto i=listIds[cardFocus];for(auto& [hw,ed]:editors)if(ed->index==i)capture(*ed);auto& n=store->notes[i];auto s=wide(str(n,"Text"));if(flag(n,"ChecklistMode")&&n.contains("Tasks")&&n["Tasks"].is_array()){s.clear();for(auto& t:n["Tasks"])s+=(flag(t,"Done")?L"☑ ":L"☐ ")+wide(str(t,"Text"))+L"\r\n";}copyPlain(s,w);return 0;}if(p==VK_RETURN){openCard(cardFocus);return 0;}if(p==VK_DOWN||p==VK_UP||p==VK_LEFT||p==VK_RIGHT){cardFocus=std::clamp(cardFocus+(p==VK_DOWN?cols:p==VK_UP?-cols:p==VK_RIGHT?1:-1),0,std::max(0,(int)listIds.size()-1));cardScroll=std::min(cardScroll,cardFocus/cols*dashPx(158));cardScroll=std::max(cardScroll,(cardFocus/cols+1)*dashPx(158)-(int)r.bottom);clampScroll();InvalidateRect(w,nullptr,FALSE);return 0;}break;
case WM_SETFOCUS:case WM_KILLFOCUS:InvalidateRect(w,nullptr,FALSE);return 0;
case WM_ERASEBKGND:return 1;
case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);if(r.right>0&&r.bottom>0){HDC mem=CreateCompatibleDC(dc);HBITMAP buffer=mem?CreateCompatibleBitmap(dc,r.right,r.bottom):nullptr;HGDIOBJ old=buffer?SelectObject(mem,buffer):nullptr;HDC surface=old&&old!=HGDI_ERROR?mem:dc;{Graphics g(surface);g.Clear(CozyUI::cream);g.SetSmoothingMode(SmoothingModeAntiAlias);for(size_t j=(size_t)(std::max(0,cardScroll)/dashPx(158))*cols,end=std::min(listIds.size(),(size_t)((cardScroll+r.bottom)/dashPx(158)+2)*cols);j<end;j++){float x=(float)(j%cols*cw),y=(float)((long long)(j/cols)*dashPx(158)-cardScroll);if(y+dashF(150)<0||y>r.bottom)continue;auto& n=store->notes[listIds[j]];auto c=color(str(n,"Color"));SolidBrush b(gc(paper(c)));Pen edge(gc(noteAccent(c)),dashF(1));CozyUI::rounded(g,RectF(x+dashF(2),y+dashF(3),(float)cw-dashF(13),dashF(144)),dashF(15),b,&edge);CozyMood::draw(g,x+cw-dashF(62),y+dashF(12),dashF(47),CozyMood::index(n),gc(ink(c)),CozyMood::animal(n));auto title=wide(str(n,"Title","Untitled"));CozyUI::text(g,title.c_str(),RectF(x+dashF(15),y+dashF(12),(float)cw-dashF(85),dashF(32)),dashF(17),true,gc(ink(c)));auto body=wide(str(n,"Text"));if(body.empty()&&n.contains("Tasks")&&n["Tasks"].is_array()){int done=0;for(auto& t:n["Tasks"])if(flag(t,"Done"))++done;body=std::to_wstring(done)+L"/"+std::to_wstring(n["Tasks"].size())+L" checklist items complete";}if(body.empty())body=L"Empty note";if(body.size()>110)body.resize(110);std::replace(body.begin(),body.end(),L'\n',L' ');CozyUI::text(g,body.c_str(),RectF(x+dashF(15),y+dashF(57),(float)cw-dashF(40),dashF(30)),dashF(14),false,gc(ink(c)));auto tags=wide(str(n,"Category")+" "+str(n,"Tags"));if(flag(n,"ReminderPending"))tags=L"Due • "+tags;else if(reminderNumber(n,"ReminderDue")>0||reminderNumber(n,"ReminderSnooze")>0)tags=L"Reminder • "+tags;if(!available(n))tags=L"Click to restore";else{if(flag(n,"Favorite"))tags=L"★  "+tags;}CozyUI::text(g,tags.c_str(),RectF(x+dashF(15),y+dashF(104),(float)cw-dashF(40),dashF(24)),dashF(12),false,gc(ink(c)));if(selectedNotes.count(str(n,"Id"))||(GetFocus()==w&&cardFocus==(int)j)){Pen focus(CozyUI::orange,dashF(2));g.DrawRectangle(&focus,x+dashF(5),y+dashF(6),(float)cw-dashF(19),dashF(138));}}}if(maxScroll&&thumb>0){Graphics bar(surface);bar.SetSmoothingMode(SmoothingModeAntiAlias);SolidBrush tint(CozyUI::darkTheme?Color(255,105,108,137):Color(255,190,171,151));CozyUI::rounded(bar,RectF((float)r.right-dashF(7),(float)cardScroll*std::max(0,(int)r.bottom-thumb)/maxScroll,dashF(5),(float)thumb),dashF(5)/2,tint);}if(surface==mem){const auto& d=ps.rcPaint;BitBlt(dc,d.left,d.top,d.right-d.left,d.bottom-d.top,mem,d.left,d.top,SRCCOPY);}if(old&&old!=HGDI_ERROR)SelectObject(mem,old);if(buffer)DeleteObject(buffer);if(mem)DeleteDC(mem);}EndPaint(w,&ps);return 0;}
}return DefWindowProcW(w,m,p,l);}
static LRESULT CALLBACK searchProc(HWND w,UINT m,WPARAM p,LPARAM l,UINT_PTR,DWORD_PTR){if(m==WM_PAINT){auto result=DefSubclassProc(w,m,p,l);if(GetWindowTextLengthW(w)==0){HDC dc=GetDC(w);if(dc){RECT r;GetClientRect(w,&r);auto old=SelectObject(dc,CozyUI::fontFor(dashPx(15)));SetBkMode(dc,TRANSPARENT);SetTextColor(dc,CozyUI::rgb(CozyUI::muted));r.left+=dashPx(3);DrawTextW(dc,L"Search notes, categories and tasks...",-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(dc,old);ReleaseDC(w,dc);}}return result;}if(m==WM_SETFOCUS||m==WM_KILLFOCUS){auto result=DefSubclassProc(w,m,p,l);InvalidateRect(w,nullptr,TRUE);return result;}if(m==WM_NCDESTROY)RemoveWindowSubclass(w,searchProc,1);return DefSubclassProc(w,m,p,l);}
static LRESULT CALLBACK listProc(HWND w,UINT m,WPARAM p,LPARAM l){if(m==WM_ERASEBKGND)return 1;if(m==WM_GETMINMAXINFO){auto info=(MINMAXINFO*)l;info->ptMinTrackSize={720,480};return 0;}if(m==WM_TIMER&&p==71){KillTimer(w,71);refreshList();return 0;}switch(m){
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:SetBkMode((HDC)p,m==WM_CTLCOLOREDIT?OPAQUE:TRANSPARENT);SetBkColor((HDC)p,CozyUI::rgb(CozyUI::white));SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,m==WM_CTLCOLOREDIT?CozyUI::rgb(CozyUI::white):CozyUI::rgb(CozyUI::cream));return (LRESULT)GetStockObject(DC_BRUSH);
 case WM_DPICHANGED:{
  if(!l||!LOWORD(p))return 0;
  dashboardRequested=LOWORD(p);
  RECT target=*(RECT*)l,work{};
  if(!IsIconic(w)&&!IsZoomed(w)&&noteWorkArea(target,work)){
   int width=std::min(std::max(720L,target.right-target.left),work.right-work.left);
   int height=std::min(std::max(480L,target.bottom-target.top),work.bottom-work.top);
   LONG x=std::clamp(target.left,work.left,work.right-width),y=std::clamp(target.top,work.top,work.bottom-height);
   SetWindowPos(w,nullptr,x,y,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
  }
  SendMessageW(w,WM_SIZE,IsIconic(w)?SIZE_MINIMIZED:SIZE_RESTORED,0);return 0;}
 case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);{Graphics g(dc);g.SetSmoothingMode(SmoothingModeAntiAlias);SolidBrush bg(CozyUI::cream),sidebar(CozyUI::white);g.FillRectangle(&bg,0,0,(INT)r.right,(INT)r.bottom);g.FillRectangle(&sidebar,0,0,(INT)r.right,dashPx(100));Pen divider(CozyUI::border);g.DrawLine(&divider,0,dashPx(100),(INT)r.right,dashPx(100));trace("dashboard mascot paint");CozyMood::draw(g,dashF(22),dashF(8),dashF(50),0);trace("dashboard text paint");CozyUI::text(g,L"Kapoy Sticky",RectF(dashF(76),dashF(12),dashF(220),dashF(38)),dashF(23),true);CozyUI::text(g,L"Little notes, happy days",RectF(dashF(30),dashF(62),dashF(240),dashF(24)),dashF(14),false,CozyUI::muted);CozyUI::text(g,L"My Sticky Notes",RectF(dashF(24),dashF(114),dashF(300),dashF(37)),dashF(26),true);auto count=std::to_wstring(listIds.size())+(listIds.size()==1?L" companion":L" companions");CozyUI::text(g,count.c_str(),RectF(dashF(24),dashF(151),dashF(240),dashF(22)),dashF(13),false,CozyUI::muted);SolidBrush white(CozyUI::white);Pen outline(CozyUI::border);CozyUI::rounded(g,RectF(dashF(24),dashF(182),(float)std::max(100L,r.right-dashPx(48)),dashF(44)),dashF(12),white,&outline);Pen magnifier(CozyUI::muted,1.6f);g.DrawEllipse(&magnifier,dashF(38),dashF(196),dashF(11),dashF(11));g.DrawLine(&magnifier,dashF(47),dashF(205),dashF(52),dashF(210));if(listIds.empty()){CozyMood::draw(g,(float)r.right/2-dashF(36),dashF(306),dashF(72),1);CozyUI::text(g,loadingStore?L"Loading your notes…":loadError?L"Unable to read saved notes":L"No notes yet",RectF(dashF(24),dashF(386),(float)r.right-dashF(48),dashF(32)),dashF(22),true,CozyUI::ink,true);CozyUI::text(g,loadingStore?L"Preparing your workspace":loadError?L"Your original files have not been changed.":L"Create a little companion to get started.",RectF(dashF(24),dashF(423),(float)r.right-dashF(48),dashF(28)),dashF(14),false,CozyUI::muted,true);}}EndPaint(w,&ps);trace("dashboard paint complete");return 0;}
 case WM_CREATE:{dashboardDpi=dashboardRequested=windowDpi(w);CreateWindowW(L"BUTTON",L"Settings",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,12,148,155,42,w,(HMENU)23,instance,nullptr);CreateWindowW(L"BUTTON",L"+ New Sticky",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,12,200,155,46,w,(HMENU)12,instance,nullptr);CreateWindowW(L"BUTTON",L"Show all",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,500,22,80,36,w,(HMENU)24,instance,nullptr);CreateWindowW(L"BUTTON",L"Hide all",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,588,22,80,36,w,(HMENU)25,instance,nullptr);auto filter=CreateWindowW(L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST,500,55,150,200,w,(HMENU)26,instance,nullptr);for(auto name:{L"All",L"Favorites",L"Archived",L"Trash"})SendMessageW(filter,CB_ADDSTRING,0,(LPARAM)name);SendMessageW(filter,CB_SETCURSEL,listFilter,0);ShowWindow(filter,SW_HIDE);for(int i=0;i<4;i++){const wchar_t* labels[]={L"All",L"Favorites",L"Archived",L"Trash"};CreateWindowW(L"BUTTON",labels[i],WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,202+i*90,138,84,32,w,(HMENU)(INT_PTR)(60+i),instance,nullptr);}CreateWindowW(L"BUTTON",L"Card size",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,570,138,76,32,w,(HMENU)64,instance,nullptr);CreateWindowW(L"BUTTON",L"Workspace: All",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,24,76,160,30,w,(HMENU)66,instance,nullptr);SetWindowTextW(GetDlgItem(w,66),(L"Workspace: "+wide(workspaceNames[activeWorkspace])).c_str());CreateWindowW(L"BUTTON",cardSort==3?L"Sort: Folder":cardSort==2?L"Sort: Edited":cardSort==1?L"Sort: Title":L"Sort: Newest",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,650,138,108,32,w,(HMENU)65,instance,nullptr);searchBox=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL|WS_TABSTOP,240,98,300,24,w,(HMENU)10,instance,nullptr);SetWindowSubclass(searchBox,searchProc,1,0);cards=CreateWindowExW(0,L"KapoySticky.Cards",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,202,184,450,400,w,(HMENU)11,instance,nullptr);SendMessageW(searchBox,WM_SETFONT,(WPARAM)font,TRUE);SendMessageW(searchBox,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(3,3));refreshList();return 0;}
 case WM_SIZE:if(cards&&p!=SIZE_MINIMIZED){RECT r;GetClientRect(w,&r);if(r.right<1||r.bottom<1)return 0;
 static int lastCols=1,lastPitch=158;
 int first=(cardScroll/lastPitch)*lastCols,within=cardScroll%lastPitch;
 // Constrain the effective scale on small desktops to preserve the entire action bar.
 dashboardDpi=std::min(dashboardRequested,UINT(std::max(48L,std::min(r.right*96/680,r.bottom*96/458))));
 int width=MulDiv(r.right,96,dashboardDpi),height=MulDiv(r.bottom,96,dashboardDpi);
 int pitch=dashPx(158),cols=cardColumns(dashPx(width-48)-dashPx(12));
 cardScroll=(first/cols)*pitch+MulDiv(within,pitch,lastPitch);lastCols=cols;lastPitch=pitch;
 auto face=CozyUI::fontFor(dashPx(15));
 if((HFONT)SendMessageW(searchBox,WM_GETFONT,0,0)!=face)SendMessageW(searchBox,WM_SETFONT,(WPARAM)face,TRUE);
 SendMessageW(searchBox,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(dashPx(3),dashPx(3)));
 auto hd=BeginDeferWindowPos(13);auto place=[&](HWND child,int x,int y,int w0,int h0){w0=dashPx(w0);h0=dashPx(h0);x=dashPx(x);y=dashPx(y);if(hd)hd=DeferWindowPos(hd,child,nullptr,x,y,w0,h0,SWP_NOZORDER|SWP_NOACTIVATE);else SetWindowPos(child,nullptr,x,y,w0,h0,SWP_NOZORDER|SWP_NOACTIVATE);};place(searchBox,64,191,std::max(80,width-104),26);place(GetDlgItem(w,12),width-174,30,150,42);place(GetDlgItem(w,23),width-294,30,110,42);place(GetDlgItem(w,66),width-204,76,180,30);place(GetDlgItem(w,24),width-204,120,85,36);place(GetDlgItem(w,25),width-109,120,85,36);for(int i=0;i<4;i++)place(GetDlgItem(w,60+i),24+i*90,236,84,32);place(GetDlgItem(w,64),width-214,236,90,32);place(GetDlgItem(w,65),width-114,236,90,32);place(cards,24,282,std::max(80,width-48),std::max(80,height-302));if(hd)EndDeferWindowPos(hd);RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);}return 0;
 case WM_COMMAND:{WindowDpiScope systemContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);if(LOWORD(p)==66){workspaceControls(w);return 0;}if(LOWORD(p)==64){cardWidth=cardWidth==235?300:cardWidth==300?190:235;cardScroll=0;InvalidateRect(cards,nullptr,FALSE);return 0;}if(LOWORD(p)==65){cardSort=(cardSort+1)%4;SetWindowTextW(GetDlgItem(w,65),cardSort==3?L"Sort: Folder":cardSort==2?L"Sort: Edited":cardSort==1?L"Sort: Title":L"Sort: Newest");persistSettings();refreshList();return 0;}if(LOWORD(p)>=60&&LOWORD(p)<=63){filterColor.clear();filterCategory.clear();duplicatesOnly=false;selectedNotes.clear();listFilter=LOWORD(p)-60;for(int i=60;i<=63;i++)InvalidateRect(GetDlgItem(w,i),nullptr,FALSE);refreshList();return 0;}if(LOWORD(p)==22){filterColor.clear();filterCategory.clear();duplicatesOnly=false;selectedNotes.clear();listFilter=0;SendMessageW(GetDlgItem(w,26),CB_SETCURSEL,0,0);SetWindowTextW(searchBox,L"");refreshList();return 0;}if(LOWORD(p)==10&&HIWORD(p)==EN_CHANGE){if(smoke)refreshList();else SetTimer(w,71,150,nullptr);}else if(LOWORD(p)==12)newWindow();else if(LOWORD(p)==23)settings();else if(LOWORD(p)==24)showAll();else if(LOWORD(p)==25)hideAll();else if(LOWORD(p)==26&&HIWORD(p)==CBN_SELCHANGE){listFilter=(int)SendMessageW(GetDlgItem(w,26),CB_GETCURSEL,0,0);refreshList();}return 0;}
 case WM_DRAWITEM:{auto d=(DRAWITEMSTRUCT*)l;if(d->CtlType==ODT_BUTTON){dashboardButton(d,d->CtlID==12,d->CtlID==22||(d->CtlID>=60&&d->CtlID<=63&&d->CtlID-60==listFilter),(d->CtlID==12||d->CtlID==22||d->CtlID==23)?CozyUI::white:CozyUI::cream);if(d->CtlID==23&&hasUpdateIndicator()){Graphics g(d->hDC);g.SetSmoothingMode(SmoothingModeAntiAlias);SolidBrush dot(Color(255,220,54,65));g.FillEllipse(&dot,(float)d->rcItem.right-dashF(17),dashF(8),dashF(9),dashF(9));}return TRUE;}break;}
 case WM_CLOSE:DestroyWindow(w);return 0;case WM_DESTROY:clearDashboardSearch();listWindow=cards=searchBox=nullptr;return 0;
 }return DefWindowProcW(w,m,p,l);}
static bool dashboardLayoutValid(HWND w){RECT client{};GetClientRect(w,&client);std::vector<RECT> bounds;for(int id:{22,23,12,24,25,60,61,62,63,64,65,66,10,11}){HWND child=GetDlgItem(w,id);if(!child||!IsWindowVisible(child))continue;RECT rc{};GetWindowRect(child,&rc);MapWindowPoints(nullptr,w,reinterpret_cast<POINT*>(&rc),2);if(rc.left<0||rc.top<0||rc.right>client.right||rc.bottom>client.bottom)return false;for(auto& prior:bounds){RECT overlap{};if(IntersectRect(&overlap,&rc,&prior))return false;}bounds.push_back(rc);}return true;}
static void notesMenu(HWND){trace("notes list opening");if(listWindow){if(IsIconic(listWindow))ShowWindow(listWindow,SW_RESTORE);else ShowWindow(listWindow,SW_SHOW);SetForegroundWindow(listWindow);return;}WindowDpiScope scope;listWindow=CreateWindowExW(WS_EX_APPWINDOW,L"KapoySticky.List",L"Kapoy Sticky - Notes list",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN, CW_USEDEFAULT,CW_USEDEFAULT,850,620,nullptr,nullptr,instance,nullptr);if(listWindow){
 RECT target{};GetWindowRect(listWindow,&target);UINT dpi=windowDpi(listWindow);
 target.right=target.left+dpiPixels(850,dpi);target.bottom=target.top+dpiPixels(620,dpi);
 SendMessageW(listWindow,WM_DPICHANGED,MAKELONG(dpi,dpi),(LPARAM)&target);ShowWindow(listWindow,SW_SHOW);
 BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(listWindow,20,&on,sizeof(on));SendMessageW(listWindow,WM_SETICON,ICON_BIG,(LPARAM)icon);trace("notes list ready");}}

static HWND creation=nullptr;


static HWND field(HWND w,const wchar_t* cls,const wchar_t* label,DWORD style,int x,int y,int width,int height,int id){if(wcscmp(cls,L"BUTTON")==0)style=(style&~BS_TYPEMASK)|BS_OWNERDRAW;auto h=CreateWindowW(cls,label,WS_CHILD|WS_VISIBLE|style,x,y,width,height,w,(HMENU)(INT_PTR)id,instance,nullptr);SendMessageW(h,WM_SETFONT,(WPARAM)font,TRUE);return h;}
static int selected(HWND w,int id){return std::max(0,(int)SendMessageW(GetDlgItem(w,id),CB_GETCURSEL,0,0));}
static void preview(HWND w){const RECT area{20,42,450,113};InvalidateRect(w,&area,FALSE);}
static LRESULT CALLBACK createProc(HWND w,UINT m,WPARAM p,LPARAM l){switch(m){
 case WM_ERASEBKGND:return 1;
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:SetBkColor((HDC)p,m==WM_CTLCOLOREDIT?CozyUI::rgb(CozyUI::white):CozyUI::rgb(CozyUI::cream));SetBkMode((HDC)p,OPAQUE);SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,m==WM_CTLCOLOREDIT?CozyUI::rgb(CozyUI::white):CozyUI::rgb(CozyUI::cream));return (LRESULT)GetStockObject(DC_BRUSH);
 case WM_CREATE:{
  field(w,L"STATIC",L"Title",0,20,125,100,22,101);
  field(w,L"EDIT",L"",ES_AUTOHSCROLL|WS_TABSTOP,32,158,406,24,102);
  field(w,L"STATIC",L"Sticker color",0,20,200,160,22,105);
  auto c=field(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP,20,226,430,230,106);for(auto s:colorNames)SendMessageW(c,CB_ADDSTRING,0,(LPARAM)s);SendMessageW(c,CB_SETCURSEL,defaultColor,0);ShowWindow(c,SW_HIDE);for(int i=0;i<8;i++)field(w,L"BUTTON",colorNames[i],WS_TABSTOP,20+i*54,226,48,40,210+i);
  field(w,L"STATIC",L"Initial mood",0,20,274,160,22,107);
  auto mood=field(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP,20,300,430,250,108);for(auto s:CozyMood::names)SendMessageW(mood,CB_ADDSTRING,0,(LPARAM)s);SendMessageW(mood,CB_SETITEMHEIGHT,-1,36);SendMessageW(mood,CB_SETITEMHEIGHT,0,36);SendMessageW(mood,CB_SETCURSEL,0,0);ShowWindow(mood,SW_HIDE);for(int i=0;i<8;i++)field(w,L"BUTTON",CozyMood::names[i],WS_TABSTOP,20+(i%4)*108,300+(i/4)*49,103,46,220+i);
  field(w,L"STATIC",L"Animal companion",0,20,408,200,22,113);auto animal=field(w,L"COMBOBOX",L"",CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP,20,434,430,250,114);for(auto s:CozyMood::animals)SendMessageW(animal,CB_ADDSTRING,0,(LPARAM)s);SendMessageW(animal,CB_SETITEMHEIGHT,-1,42);SendMessageW(animal,CB_SETITEMHEIGHT,0,42);SendMessageW(animal,CB_SETCURSEL,0,0);ShowWindow(animal,SW_HIDE);for(int i=0;i<8;i++)field(w,L"BUTTON",CozyMood::animals[i],WS_TABSTOP,20+(i%4)*108,434+(i/4)*49,103,46,230+i);
  field(w,L"BUTTON",L"Cancel",WS_TABSTOP,20,542,205,40,111);field(w,L"BUTTON",L"Create",BS_DEFPUSHBUTTON|WS_TABSTOP,240,542,210,40,112);SetFocus(GetDlgItem(w,102));return 0;}
 case WM_MEASUREITEM:((MEASUREITEMSTRUCT*)l)->itemHeight=36;return TRUE;
 case WM_DRAWITEM:{auto d=(DRAWITEMSTRUCT*)l;if(d->CtlType==ODT_BUTTON){int id=d->CtlID;bool active=(id>=200&&id<202&&selected(w,104)==id-200)||(id>=210&&id<218&&selected(w,106)==id-210)||(id>=220&&id<228&&selected(w,108)==id-220)||(id>=230&&id<238&&selected(w,114)==id-230);if(id>=210&&id<218){Graphics g(d->hDC);g.Clear(CozyUI::cream);g.SetSmoothingMode(SmoothingModeAntiAlias);float x=(d->rcItem.left+d->rcItem.right)/2.f,y=(d->rcItem.top+d->rcItem.bottom)/2.f;auto raw=color(utf8(palette[id-210]));SolidBrush b(gc(noteAccent(raw)));g.FillEllipse(&b,x-15,y-15,30.f,30.f);Pen ring(active?CozyUI::ink:CozyUI::border,active?2.f:1.f);g.DrawEllipse(&ring,x-18,y-18,36.f,36.f);if(active){Pen check(gc(ink(raw)),2.f);g.DrawLine(&check,x-5,y,x-1,y+4);g.DrawLine(&check,x-1,y+4,x+6,y-5);}return TRUE;}if(id>=220&&id<238){CozyUI::button(d->hDC,d->rcItem,L"",false,active,(d->itemState&ODS_SELECTED)!=0,(d->itemState&ODS_FOCUS)!=0);Graphics g(d->hDC);SolidBrush b(active?CozyUI::activeFill():CozyUI::white);CozyMood::draw(g,7,6,30,id<228?id-220:selected(w,108),CozyUI::ink,id>=230?id-230:selected(w,114));CozyUI::text(g,id<228?CozyMood::names[id-220]:CozyMood::animals[id-230],RectF(38,3,63,39),11,false);return TRUE;}CozyUI::paintButton(d,id==112,active);return TRUE;}if(d->itemID>=8)return TRUE;FillRect(d->hDC,&d->rcItem,GetSysColorBrush((d->itemState&ODS_SELECTED)?COLOR_HIGHLIGHT:COLOR_WINDOW));RECT r=d->rcItem;int i=(int)d->itemID;{Graphics g(d->hDC);if(d->CtlID==108||d->CtlID==114)CozyMood::draw(g,r.left+5.f,r.top+1.f,34.f,d->CtlID==108?i:selected(w,108),Gdiplus::Color(255,55,41,35),d->CtlID==114?i:selected(w,114));else{SolidBrush b(gc(color(utf8(palette[i]))));g.FillEllipse(&b,(INT)r.left+8,(INT)r.top+7,22,22);}}r.left+=57;SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,GetSysColor(d->itemState&ODS_SELECTED?COLOR_HIGHLIGHTTEXT:COLOR_WINDOWTEXT));auto old=SelectObject(d->hDC,font);DrawTextW(d->hDC,d->CtlID==108?CozyMood::names[i]:d->CtlID==114?CozyMood::animals[i]:colorNames[i],-1,&r,DT_SINGLELINE|DT_VCENTER);SelectObject(d->hDC,old);return TRUE;}
 case WM_PAINT:{PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);RECT client{};GetClientRect(w,&client);HDC mem=CreateCompatibleDC(dc);HBITMAP bmp=mem&&client.right>0&&client.bottom>0?CreateCompatibleBitmap(dc,client.right,client.bottom):nullptr;HGDIOBJ old=bmp?SelectObject(mem,bmp):nullptr;bool buffered=old&&old!=HGDI_ERROR;HDC target=buffered?mem:dc;{Graphics g(target);g.SetSmoothingMode(SmoothingModeAntiAlias);SolidBrush bg(CozyUI::cream);g.FillRectangle(&bg,ps.rcPaint.left,ps.rcPaint.top,ps.rcPaint.right-ps.rcPaint.left,ps.rcPaint.bottom-ps.rcPaint.top);RECT previewRect{20,42,450,113},titleRect{20,5,450,40},inputRect{20,151,450,189},hit{};if(IntersectRect(&hit,&ps.rcPaint,&titleRect))CozyUI::text(g,L"Create New Companion",RectF(20,5,430,35),24,true);if(IntersectRect(&hit,&ps.rcPaint,&inputRect)){SolidBrush input(CozyUI::white);Pen outline(CozyUI::border);CozyUI::rounded(g,RectF(20,151,430,38),10,input,&outline);}if(IntersectRect(&hit,&ps.rcPaint,&previewRect)){int ci=std::clamp(selected(w,106),0,7),mood=std::clamp(selected(w,108),0,7),animal=std::clamp(selected(w,114),0,7);auto raw=color(utf8(palette[ci]));SolidBrush accent(gc(noteAccent(raw)));CozyUI::rounded(g,RectF(20,42,430,70),16,accent);CozyMood::draw(g,35.f,43.f,70.f,mood,gc(ink(raw)),animal);auto title=getText(GetDlgItem(w,102));if(title.empty())title=L"Untitled";CozyUI::text(g,title.c_str(),RectF(125,42,315,70),15,false,gc(ink(raw)));}}if(buffered){BitBlt(dc,ps.rcPaint.left,ps.rcPaint.top,ps.rcPaint.right-ps.rcPaint.left,ps.rcPaint.bottom-ps.rcPaint.top,mem,ps.rcPaint.left,ps.rcPaint.top,SRCCOPY);SelectObject(mem,old);}if(bmp)DeleteObject(bmp);if(mem)DeleteDC(mem);EndPaint(w,&ps);return 0;}
 case WM_COMMAND:{int id=LOWORD(p);if(id==102){if(HIWORD(p)==EN_CHANGE)preview(w);return 0;}if(HIWORD(p)!=BN_CLICKED)return 0;if(id>=210&&id<218)SendMessageW(GetDlgItem(w,106),CB_SETCURSEL,id-210,0);else if(id>=220&&id<228)SendMessageW(GetDlgItem(w,108),CB_SETCURSEL,id-220,0);else if(id>=230&&id<238)SendMessageW(GetDlgItem(w,114),CB_SETCURSEL,id-230,0);if(id>=210&&id<238){int first=id<218?210:220,last=id<218?218:238;for(int i=first;i<last;i++)if(auto h=GetDlgItem(w,i))InvalidateRect(h,nullptr,FALSE);preview(w);return 0;}if(LOWORD(p)==111){DestroyWindow(w);return 0;}if(LOWORD(p)==112){auto n=newNote();auto title=getText(GetDlgItem(w,102));n["Title"]=utf8(title.empty()?L"Untitled":title);n["Color"]=utf8(palette[std::clamp(selected(w,106),0,7)]);n["Mood"]=utf8(CozyMood::names[std::clamp(selected(w,108),0,7)]);n["Animal"]=utf8(CozyMood::animals[std::clamp(selected(w,114),0,7)]);n["ChecklistMode"]=false;n["Pinned"]=false;DestroyWindow(w);createWindow(std::move(n));return 0;}return 0;}
 case WM_CLOSE:DestroyWindow(w);return 0;case WM_DESTROY:creation=nullptr;return 0;
 }return DefWindowProcW(w,m,p,l);}
static POINT popupPosition(const RECT& owner,const RECT& work,int width,int height){return {std::clamp((owner.left+owner.right-width)/2,work.left,std::max(work.left,work.right-width)),std::clamp((owner.top+owner.bottom-height)/2,work.top,std::max(work.top,work.bottom-height))};}
static POINT centeredPopup(int width,int height,HWND owner=nullptr){if(!owner||!IsWindow(owner)||IsIconic(owner))owner=listWindow&&IsWindowVisible(listWindow)&&!IsIconic(listWindow)?listWindow:GetForegroundWindow();MONITORINFO mi{sizeof(mi)};if(!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mi)){if(!SystemParametersInfoW(SPI_GETWORKAREA,0,&mi.rcWork,0))mi.rcWork={0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};}RECT r=mi.rcWork;if(owner&&IsWindowVisible(owner)&&!IsIconic(owner)){RECT actual{};if(GetWindowRect(owner,&actual))r=actual;}return popupPosition(r,mi.rcWork,width,height);}
static void newWindow(){if(loadingStore||loadError)return;if(creation){SetForegroundWindow(creation);return;}auto pos=centeredPopup(490,640);creation=CreateWindowExW(WS_EX_APPWINDOW,L"KapoySticky.Create",L"Create New Companion",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN|WS_VISIBLE,pos.x,pos.y,490,640,nullptr,nullptr,instance,nullptr);if(creation){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(creation,20,&on,sizeof(on));}}
static void showAll(){if(loadingStore||loadError)return;bool any=false;for(size_t i=0;i<store->notes.size();i++)if(available(store->notes[i])&&inWorkspace(store->notes[i],activeWorkspace)){showNote(i,false);any=true;}refreshList();if(any&&listWindow)ShowWindow(listWindow,SW_MINIMIZE);}
static void hideAll(){while(!editors.empty())DestroyWindow(editors.begin()->first);refreshList();}
static void switchWorkspace(int scope){if(scope<0||scope>2||scope==activeWorkspace||loadingStore||loadError||!store)return;std::vector<HWND> hide;for(auto& [hw,ed]:editors)if(!inWorkspace(store->notes[ed->index],scope))hide.push_back(hw);for(auto hw:hide){auto it=editors.find(hw);if(it==editors.end())continue;auto i=it->second->index;bool hidden=flag(store->notes[i],"Hidden");DestroyWindow(hw);store->notes[i]["Hidden"]=hidden;}activeWorkspace=scope;persistSettings();for(size_t i=0;i<store->notes.size();i++)if(available(store->notes[i])&&inWorkspace(store->notes[i],scope)&&!flag(store->notes[i],"Hidden"))showNote(i,false);mark();selectedNotes.clear();filterCategory.clear();filterColor.clear();duplicatesOnly=false;listFilter=0;if(listWindow){SetWindowTextW(GetDlgItem(listWindow,66),(L"Workspace: "+wide(workspaceNames[scope])).c_str());SendMessageW(GetDlgItem(listWindow,26),CB_SETCURSEL,0,0);SetWindowTextW(searchBox,L"");}refreshList();}
static json workspaceLayoutEntry(const json& n,bool visible){return {{"X",num(n,"X",100)},{"Y",num(n,"Y",100)},{"Width",std::clamp(num(n,"Width",330),260,1000)},{"Height",std::clamp(num(n,"Height",310),200,1000)},{"Visible",visible}};}
static void saveWorkspaceLayout(){WindowDpiScope noteContext;
 if(!store||loadingStore||loadError)return;const auto key=workspaceNames[activeWorkspace];for(size_t i=0;i<store->notes.size();i++){auto& n=store->notes[i];if(!available(n)||!inWorkspace(n,activeWorkspace))continue;bool visible=false;for(auto& [hw,ed]:editors)if(ed->index==i){RECT r{};if(GetWindowRect(hw,&r)){n["X"]=r.left;n["Y"]=r.top;n["Width"]=ed->logical(r.right-r.left);if(!ed->tucked)n["Height"]=ed->logical(r.bottom-r.top);}visible=true;break;}if(!n.contains("WorkspaceLayouts")||!n["WorkspaceLayouts"].is_object())n["WorkspaceLayouts"]=json::object();n["WorkspaceLayouts"][key]=workspaceLayoutEntry(n,visible);}mark();
}
static void restoreWorkspaceLayout(){WindowDpiScope noteContext;
 if(!store||loadingStore||loadError)return;const auto key=workspaceNames[activeWorkspace];for(size_t i=0;i<store->notes.size();i++){auto& n=store->notes[i];if(!available(n)||!inWorkspace(n,activeWorkspace)||!n.contains("WorkspaceLayouts")||!n["WorkspaceLayouts"].is_object()||!n["WorkspaceLayouts"].contains(key))continue;auto saved=n["WorkspaceLayouts"][key];if(!saved.is_object())continue;HWND existing=nullptr;for(auto& [hw,ed]:editors)if(ed->index==i){existing=hw;break;}int x=num(saved,"X",100),y=num(saved,"Y",100),width=std::clamp(num(saved,"Width",330),260,1000),height=std::clamp(num(saved,"Height",310),200,1000);RECT bounds{x,y,x+width,y+height};MONITORINFO mi{sizeof(mi)};if(GetMonitorInfoW(MonitorFromRect(&bounds,MONITOR_DEFAULTTONEAREST),&mi))bounds=fitNoteToWorkArea(bounds,mi.rcWork);n["X"]=bounds.left;n["Y"]=bounds.top;n["Width"]=bounds.right-bounds.left;n["Height"]=bounds.bottom-bounds.top;if(flag(saved,"Visible")){if(existing){auto& ed=*editors.at(existing);if(ed.tucked){ed.expandedHeight=height;ed.tucked=false;ShowWindow(ed.edit,ed.checklist?SW_HIDE:SW_SHOW);ShowWindow(ed.tasks,ed.checklist?SW_SHOW:SW_HIDE);ShowWindow(ed.add,ed.checklist?SW_SHOW:SW_HIDE);ShowWindow(ed.taskInput,ed.checklist?SW_SHOW:SW_HIDE);}if(IsIconic(existing))ShowWindow(existing,SW_SHOWNOACTIVATE);
 SetWindowPos(existing,nullptr,bounds.left,bounds.top,ed.px(width),ed.px(height),SWP_NOACTIVATE|SWP_NOZORDER);
 ShowWindow(existing,SW_SHOWNOACTIVATE);fitNoteToCurrentDisplay(existing);}else showNote(i,false);}else{if(existing)DestroyWindow(existing);n["Hidden"]=true;}}mark();refreshList();
}
static void arrangeWorkspace(){WindowDpiScope noteContext;
 if(!store||loadingStore||loadError)return;std::map<HMONITOR,std::vector<HWND>> groups;for(auto& [hw,ed]:editors)if(inWorkspace(store->notes[ed->index],activeWorkspace)&&IsWindowVisible(hw)&&!IsIconic(hw))groups[MonitorFromWindow(hw,MONITOR_DEFAULTTONEAREST)].push_back(hw);
 for(auto& [monitor,windows]:groups){MONITORINFO mi{sizeof(mi)};if(!GetMonitorInfoW(monitor,&mi))continue;std::vector<RECT> placed;for(auto hw:windows){RECT r{};GetWindowRect(hw,&r);int width=r.right-r.left,height=r.bottom-r.top;auto point=choosePlacement(mi.rcWork,width,height,mi.rcWork.left+12,mi.rcWork.top+12,placed);RECT next{point.x,point.y,point.x+width,point.y+height};placed.push_back(next);SetWindowPos(hw,nullptr,point.x,point.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);}}mark();
}
static void workspaceControls(HWND owner){HMENU menu=CreatePopupMenu();if(!menu)return;for(int i=0;i<3;i++)AppendMenuW(menu,MF_STRING|(activeWorkspace==i?MF_CHECKED:0),1+i,wide(workspaceNames[i]).c_str());AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,4,L"Save current workspace layout");AppendMenuW(menu,MF_STRING,5,L"Restore saved workspace layout");AppendMenuW(menu,MF_STRING,6,L"Arrange visible notes");POINT pt{};GetCursorPos(&pt);int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,owner,nullptr);DestroyMenu(menu);if(cmd>=1&&cmd<=3)switchWorkspace(cmd-1);else if(cmd==4)saveWorkspaceLayout();else if(cmd==5)restoreWorkspaceLayout();else if(cmd==6)arrangeWorkspace();}



static HWND settingsWindow=nullptr;
static std::future<KapoyUpdates::Result> updateJob;
static std::future<std::wstring> downloadJob;
static KapoyUpdates::Result releaseInfo;
static std::wstring verifiedDownload;
static std::string stagedDigest;
static bool installPending=false;
static void closeApplication();static void flush();static void finishSave();
static void quit();static bool finalSave();
static DWORD smokeGdiBaseline=0,smokeUserBaseline=0;static unsigned smokeCycles=0;
static std::wstring updateStatus=L"Check for updates";static bool updateAvailable=false,manualUpdate=false,installAfterDownload=false;static std::string notifiedTag;static ULONGLONG updateReminderAt=0;static bool updateConsentDialog=false;static void deferUpdate(){updateReminderAt=GetTickCount64()+3600000;SetTimer(hub,24,3600000,nullptr);}
static bool hasUpdateIndicator(){return updateAvailable||!verifiedDownload.empty();}
static void showUpdateDialog(const std::wstring&,const std::wstring&);
static void checkUpdates(bool manual){if(smoke||downloadJob.valid()||!verifiedDownload.empty()||installPending)return;if(manual)showUpdateDialog(L"Checking for updates…",L"Contacting the official release server.");if(updateJob.valid()){manualUpdate=manualUpdate||manual;return;}manualUpdate=manual;updateStatus=L"Checking for updates…";if(settingsWindow)SetWindowTextW(GetDlgItem(settingsWindow,313),updateStatus.c_str());updateJob=std::async(std::launch::async,[]{SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);return KapoyUpdates::check();});SetTimer(hub,15,250,nullptr);}
static HWND updateDialog=nullptr;static int updateDialogHeight=258;
static std::wstring updateDialogTitle,updateDialogBody,updateDialogPrimary,updateDialogSecondary;
static std::function<void()> updateDialogAccept;
static void completeUpdateDialog(bool accept){bool deferred=updateConsentDialog&&!accept;updateConsentDialog=false;if(deferred)deferUpdate();auto action=accept?std::move(updateDialogAccept):std::function<void()>{};updateDialogAccept={};if(updateDialog)DestroyWindow(updateDialog);if(action)action();}
static LRESULT CALLBACK updateDialogProc(HWND w,UINT m,WPARAM p,LPARAM l){switch(m){
case WM_ERASEBKGND:return 1;
case WM_CREATE:CreateWindowW(L"BUTTON",L"Later",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,24,192,144,42,w,(HMENU)902,instance,nullptr);CreateWindowW(L"BUTTON",L"OK",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,180,192,236,42,w,(HMENU)901,instance,nullptr);return 0;
case WM_CTLCOLORSTATIC:if(GetDlgCtrlID((HWND)l)==903){SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetBkColor((HDC)p,CozyUI::rgb(CozyUI::cream));SetDCBrushColor((HDC)p,CozyUI::rgb(CozyUI::cream));return (LRESULT)GetStockObject(DC_BRUSH);}break;
case WM_DRAWITEM:{auto d=(DRAWITEMSTRUCT*)l;CozyUI::paintButton(d,d->CtlID==901);return TRUE;}
case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);{Graphics g(dc);g.Clear(CozyUI::cream);g.SetSmoothingMode(SmoothingModeAntiAlias);CozyMood::draw(g,22,18,48,0);CozyUI::text(g,updateDialogTitle.c_str(),RectF(82,19,334,46),22,true);HDC textdc=g.GetHDC();int saved=SaveDC(textdc);SelectObject(textdc,CozyUI::fontFor(15));SetBkMode(textdc,TRANSPARENT);SetTextColor(textdc,CozyUI::rgb(CozyUI::ink));RECT body{24,86,416,updateDialogHeight-80};DrawTextW(textdc,updateDialogBody.c_str(),-1,&body,DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL);if(saved)RestoreDC(textdc,saved);g.ReleaseHDC(textdc);if(updateDialogTitle==L"Installing update"&&(updateDialogBody.rfind(L"Downloading update",0)==0||updateDialogBody.rfind(L"Verifying downloaded update",0)==0)){int progress=std::clamp(KapoyUpdates::progress.load(),0,100);SolidBrush track(CozyUI::border),fill(CozyUI::coral);CozyUI::rounded(g,RectF(24.f,(float)updateDialogHeight-93,392.f,8.f),4.f,track);if(progress>0)CozyUI::rounded(g,RectF(24.f,(float)updateDialogHeight-93,392.f*progress/100.f,8.f),4.f,fill);}}EndPaint(w,&ps);return 0;}
case WM_COMMAND:if(LOWORD(p)==901||LOWORD(p)==902){completeUpdateDialog(LOWORD(p)==901);return 0;}break;
case WM_CLOSE:completeUpdateDialog(false);return 0;
case WM_DESTROY:updateDialog=nullptr;updateDialogAccept={};return 0;
}return DefWindowProcW(w,m,p,l);}
static void showCozyUpdate(const std::wstring& title,const std::wstring& body,const std::wstring& primary,const std::wstring& secondary,std::function<void()> accept={}){
 updateConsentDialog=false;updateDialogTitle=title;updateDialogBody=body;updateDialogPrimary=primary;updateDialogSecondary=secondary;updateDialogAccept=std::move(accept);HDC measure=GetDC(nullptr);RECT bounds{0,0,392,0};auto oldFont=SelectObject(measure,CozyUI::fontFor(15));DrawTextW(measure,body.c_str(),-1,&bounds,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL);SelectObject(measure,oldFont);ReleaseDC(nullptr,measure);updateDialogHeight=std::max(258,86+(int)bounds.bottom+86);
 if(!updateDialog){WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=updateDialogProc;wc.lpszClassName=L"KapoySticky.UpdateDialog";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);auto pos=centeredPopup(440,updateDialogHeight);HWND owner=settingsWindow?settingsWindow:listWindow?listWindow:hub;updateDialog=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.UpdateDialog",L"Kapoy Sticky — Updates",WS_POPUP,pos.x,pos.y,440,updateDialogHeight,owner,nullptr,instance,nullptr);if(!updateDialog){updateDialogAccept={};return;}}auto pos=centeredPopup(440,updateDialogHeight);SetWindowPos(updateDialog,nullptr,pos.x,pos.y,440,updateDialogHeight,SWP_NOZORDER|SWP_NOACTIVATE);auto region=CreateRoundRectRgn(0,0,441,updateDialogHeight+1,22,22);if(region&&!SetWindowRgn(updateDialog,region,TRUE))DeleteObject(region);
 if(auto oldNotes=GetDlgItem(updateDialog,903))DestroyWindow(oldNotes);auto main=GetDlgItem(updateDialog,901),later=GetDlgItem(updateDialog,902);SetWindowTextW(main,primary.c_str());SetWindowTextW(later,secondary.c_str());ShowWindow(later,secondary.empty()?SW_HIDE:SW_SHOW);MoveWindow(later,24,updateDialogHeight-66,144,42,TRUE);MoveWindow(main,secondary.empty()?24:180,updateDialogHeight-66,secondary.empty()?392:236,42,TRUE);InvalidateRect(updateDialog,nullptr,TRUE);ShowWindow(updateDialog,SW_SHOW);SetForegroundWindow(updateDialog);SetFocus(secondary.empty()?main:later);
}
static void showUpdateDialog(const std::wstring& title,const std::wstring& body){showCozyUpdate(title,body,L"OK",L"");}
static std::wstring releaseNotesText(std::string body){
 auto verification=body.find("## Download verification");if(verification!=std::string::npos)body.resize(verification);
 if(body.rfind("Verified native Windows executable.",0)==0||body.empty())return L"Detailed changes are not available in this release metadata. Open the official release page for more information.";
 auto notes=wide(body);std::wstring out;bool lineStart=true;for(size_t i=0;i<notes.size();++i){if(lineStart){while(i<notes.size()&&notes[i]==L'#')++i;if(i>=notes.size())break;if(notes[i]==L' '&&i>0&&notes[i-1]==L'#')++i;if(i>=notes.size())break;if(notes[i]==L'-'&&i+1<notes.size()&&notes[i+1]==L' '){out+=L"•";++i;out+=L" ";lineStart=false;continue;}}auto ch=notes[i];if(ch==L'\n'&&(out.empty()||out.back()!=L'\r'))out+=L'\r';out+=ch;lineStart=ch==L'\n';}return out;
}
static void attachScrollableUpdateBody(const std::wstring& notes){
 updateDialogBody.clear();
 if(!updateDialog)return;MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(updateDialog,MONITOR_DEFAULTTONEAREST),&mi);updateDialogHeight=std::max(258,std::min(520,(int)(mi.rcWork.bottom-mi.rcWork.top)-40));auto pos=centeredPopup(440,updateDialogHeight);SetWindowPos(updateDialog,nullptr,pos.x,pos.y,440,updateDialogHeight,SWP_NOZORDER|SWP_NOACTIVATE);auto region=CreateRoundRectRgn(0,0,441,updateDialogHeight+1,22,22);if(region&&!SetWindowRgn(updateDialog,region,TRUE))DeleteObject(region);
 auto text=CreateWindowExW(0,L"EDIT",notes.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,24,86,392,updateDialogHeight-166,updateDialog,(HMENU)903,instance,nullptr);if(text){SendMessageW(text,WM_SETFONT,(WPARAM)CozyUI::fontFor(15),TRUE);SendMessageW(text,EM_SETSEL,0,0);SetFocus(text);}MoveWindow(GetDlgItem(updateDialog,902),24,updateDialogHeight-66,144,42,TRUE);MoveWindow(GetDlgItem(updateDialog,901),180,updateDialogHeight-66,236,42,TRUE);InvalidateRect(updateDialog,nullptr,FALSE);
}
static void showReleaseNotes(){
 auto notes=releaseNotesText(releaseInfo.notes);
 auto tag=releaseInfo.tag;std::array<int,3> parsed{};bool valid=KapoyUpdates::version(tag,parsed);std::wstring title=valid?L"Release notes — "+wide(tag):L"Release notes";
 showCozyUpdate(title,L"",L"View on GitHub",L"Close",[tag,valid]{auto url=std::wstring(L"https://github.com/ny0r/Kapoy-Sticky/releases")+(valid?L"/tag/"+wide(tag):L"");ShellExecuteW(nullptr,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);});
 attachScrollableUpdateBody(notes);
}
static void startDownload();static void beginVerifiedInstall();
static void pollUpdates(){if(!updateJob.valid()||updateJob.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready)return;KillTimer(hub,15);KapoyUpdates::Result result;try{result=updateJob.get();}catch(...){}bool manual=manualUpdate;manualUpdate=false;if(result.ok){releaseInfo=result;updateAvailable=result.available;if(!updateAvailable)notifiedTag.clear();}updateStatus=!result.ok?L"Check failed — retry":updateAvailable?L"Update "+wide(releaseInfo.tag)+L" available — install":L"Up to date — check again";if(settingsWindow)SetWindowTextW(GetDlgItem(settingsWindow,313),updateStatus.c_str());if(listWindow)InvalidateRect(GetDlgItem(listWindow,23),nullptr,FALSE);if(settingsWindow){InvalidateRect(GetDlgItem(settingsWindow,313),nullptr,FALSE);InvalidateRect(GetDlgItem(settingsWindow,322),nullptr,FALSE);}if(!result.ok){if(manual)showUpdateDialog(L"Update check failed",L"Official release unavailable. Please try again later.");return;}if(updateAvailable){if(manual){startDownload();return;}if(notifiedTag!=releaseInfo.tag&&(!updateReminderAt||GetTickCount64()>=updateReminderAt)){notifiedTag=releaseInfo.tag;NOTIFYICONDATAW ni{sizeof(ni)};ni.hWnd=hub;ni.uID=1;ni.uFlags=NIF_INFO;wcscpy_s(ni.szInfoTitle,L"Kapoy Sticky update available");wcscpy_s(ni.szInfo,L"Open Settings > Updates to install when convenient.");ni.dwInfoFlags=NIIF_INFO;Shell_NotifyIconW(NIM_MODIFY,&ni);}return;}if(manual)showUpdateDialog(result.ok?L"You’re up to date!":L"Update check failed",result.ok?L"Installed version: 2.8.0":L"Official release unavailable. Please try again later.");}
static void persistSettings(){if(smoke)return;HKEY key;if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\KapoySticky",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)==ERROR_SUCCESS){DWORD v[]={DWORD(defaultColor),DWORD(0),DWORD(plainRestore),DWORD(startInTray),DWORD(companionVisible),DWORD(companionSize),DWORD(CozyUI::darkTheme),DWORD(followSystemTheme),DWORD(backupRetention),DWORD(CozyUI::themeId),DWORD(activeWorkspace),DWORD(cardSort),customAccent,customSurface};const wchar_t* k[]={L"DefaultColor",L"DefaultPinned",L"SafeRestore",L"StartInTray",L"CompanionVisible",L"CompanionSize",L"DarkTheme",L"FollowSystemTheme",L"BackupRetention",L"ThemeId",L"WorkspaceScope",L"CardSort",L"CustomAccent",L"CustomSurface"};for(int i=0;i<14;i++)RegSetValueExW(key,k[i],0,REG_DWORD,(BYTE*)&v[i],sizeof(DWORD));RegCloseKey(key);}}
static bool progressDialogVisible(){return updateDialog&&updateDialogTitle==L"Installing update";}
static void updateLabel(const std::wstring& s){if(updateStatus==s)return;updateStatus=s;if(settingsWindow)SetWindowTextW(GetDlgItem(settingsWindow,313),s.c_str());if(progressDialogVisible()){updateDialogBody=s+L"\r\n\r\nYou can hide this window. Your notes remain protected.";InvalidateRect(updateDialog,nullptr,FALSE);}}
static void showInstallProgress(){showCozyUpdate(L"Installing update",updateStatus+L"\r\n\r\nYou can hide this window. Your notes remain protected.",L"Hide",L"");}
static void startDownload(){if(downloadJob.valid()||!releaseInfo.available||installPending||!verifiedDownload.empty())return;auto selected=releaseInfo;auto body=L"Current version: 2.8.0\nLatest version: "+wide(selected.tag)+L"\n\nYour notes will be saved before the verified update is installed and Kapoy Sticky restarts. ("+std::to_wstring((selected.bytes+1023)/1024)+L" KiB)";try{body+=L"\r\n\r\n"+releaseNotesText(selected.notes);}catch(...){}showCozyUpdate(L"Update available",L"",L"Install now",L"Remind in 1 hour",[selected]{if(downloadJob.valid()||installPending||!verifiedDownload.empty())return;installAfterDownload=true;stagedDigest=selected.digest;KapoyUpdates::progress=0;downloadJob=std::async(std::launch::async,[selected]{SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);return KapoyUpdates::download(selected);});updateLabel(L"Downloading update…");showInstallProgress();SetTimer(hub,18,250,nullptr);});attachScrollableUpdateBody(body);updateConsentDialog=updateDialog!=nullptr;}
static void pollDownload(){if(!downloadJob.valid())return;if(downloadJob.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready){int percent=std::clamp(KapoyUpdates::progress.load(),0,100);updateLabel(percent==100?L"Verifying downloaded update…":L"Downloading update: "+std::to_wstring(percent)+L"%");return;}KillTimer(hub,18);try{verifiedDownload=downloadJob.get();}catch(...){verifiedDownload.clear();}updateLabel(verifiedDownload.empty()?L"Download failed — retry":L"Verified update ready — install");bool autoInstall=installAfterDownload;installAfterDownload=false;if(verifiedDownload.empty())showUpdateDialog(L"Download failed",L"The update could not be downloaded or verified. Your current application is unchanged. Please try again.");else if(autoInstall)beginVerifiedInstall();}
static void beginVerifiedInstall(){if(installPending||verifiedDownload.empty()||loadingStore||loadError)return;installPending=true;updateLabel(L"Saving notes before installation…");flush();SetTimer(hub,19,200,nullptr);}
static void requestInstall(){if(installPending||verifiedDownload.empty()||loadingStore||loadError)return;showCozyUpdate(L"Ready to install",L"The download has been verified.\n\nKapoy Sticky will save your notes, update itself and restart automatically.",L"Install now",L"Later",[]{beginVerifiedInstall();});}
static void requestRecovery(){if(smoke||loadingStore||loadError||installPending||downloadJob.valid()||!verifiedDownload.empty()){showUpdateDialog(L"Recovery unavailable",L"Finish the current operation before restoring a previous version.");return;}auto dir=dataPath().parent_path()/L"updates";auto candidate=KapoyUpdates::recoveryCandidate(dir,KapoyUpdates::executable());if(candidate.first.empty()){showUpdateDialog(L"No verified recovery version",L"A previous executable with a recorded SHA-256 digest is required. Older unverified backups cannot be restored automatically.");return;}showCozyUpdate(L"Restore previous version?",L"Your notes will be saved and backed up before restarting the retained executable. Some newer features may be unavailable in the previous version.",L"Restore",L"Cancel",[candidate,dir]{try{if(!KapoyUpdates::verified(candidate.first,candidate.second))throw std::runtime_error("Recovery changed");auto staged=dir/(L"KapoySticky-"+wide(newId())+L".exe");fs::copy_file(candidate.first,staged,fs::copy_options::none);if(!KapoyUpdates::verified(staged,candidate.second)){fs::remove(staged);throw std::runtime_error("Recovery mismatch");}verifiedDownload=staged.wstring();stagedDigest=candidate.second;beginVerifiedInstall();}catch(...){showUpdateDialog(L"Recovery failed",L"The previous executable could not be verified or staged. Your current application remains unchanged.");}});}
static void pollInstall(){if(!installPending)return;if(saveJob.valid()&&saveJob.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready)return;finishSave();if(!saveFailed){flush();if(saveJob.valid())return;}KillTimer(hub,19);installPending=false;if(saveFailed||dirty){updateLabel(L"Save failed — update canceled");showUpdateDialog(L"Update canceled",L"Your notes could not be saved. Installation has not started. Please resolve the save problem before retrying.");return;}try{auto dir=store->path.parent_path()/L"backups";fs::create_directories(dir);auto snapshot=dir/(L"pre-update-"+wide(newId())+L".json");if(fs::exists(store->path)){fs::copy_file(store->path,snapshot,fs::copy_options::none);if(store->read(snapshot)!=store->notes)throw std::runtime_error("Backup mismatch");}else if(!store->notes.empty())throw std::runtime_error("Missing note storage");}catch(...){updateLabel(L"Pre-update backup failed — canceled");showUpdateDialog(L"Backup failed",L"Your notes could not be backed up. The current application has not been replaced.");return;}if(!KapoyUpdates::beginInstall(verifiedDownload,stagedDigest)){updateLabel(L"Unable to start installation — retry");showUpdateDialog(L"Installation could not start",L"Your existing application is still available. Please try again.");return;}closeApplication();}
// Inspect snapshots on demand; never overwrite the active library.
static void restoreBackup();
struct BackupView{std::vector<fs::path> files;json preview=json::array();int selected=-1;};
static std::map<HWND,BackupView> backupViews;
static std::wstring backupPreview(const json& notes){
 std::wstring out=std::to_wstring(notes.size())+L" notes. JSON structure validated.\r\n\r\n";size_t shown=0;for(const auto& n:notes){if(shown++>=12){out+=L"\r\nAdditional notes not shown.";break;}auto title=wide(str(n,"Title","Untitled"));if(title.size()>100){title.resize(100);if(title.back()>=0xd800&&title.back()<=0xdbff)title.pop_back();}out+=title+L"\r\n";auto body=wide(str(n,"Text"));if(body.size()>180){body.resize(180);if(!body.empty()&&body.back()>=0xd800&&body.back()<=0xdbff)body.pop_back();body+=L"…";}out+=body+L"\r\n\r\n";}return out;
}
static void selectBackup(HWND w){auto it=backupViews.find(w);if(it==backupViews.end())return;auto& v=it->second;v.selected=-1;v.preview=json::array();EnableWindow(GetDlgItem(w,1404),FALSE);auto row=SendMessageW(GetDlgItem(w,1401),LB_GETCURSEL,0,0);if(row<0||size_t(row)>=v.files.size())return;try{auto file=v.files[row];auto bytes=fs::file_size(file);if(bytes>64ull*1024*1024)throw std::runtime_error("Preview size limit");v.preview=store->read(file);auto message=L"Valid snapshot · "+std::to_wstring(bytes/1024)+L" KiB\r\n"+backupPreview(v.preview);SetWindowTextW(GetDlgItem(w,1402),message.c_str());v.selected=(int)row;EnableWindow(GetDlgItem(w,1404),TRUE);}catch(...){SetWindowTextW(GetDlgItem(w,1402),L"Snapshot could not be validated, or exceeds the 64 MiB preview limit. No notes were changed.");}}
static void listBackups(HWND w){auto it=backupViews.find(w);if(it==backupViews.end())return;auto& v=it->second;v.files=store->dailySnapshots();std::reverse(v.files.begin(),v.files.end());auto list=GetDlgItem(w,1401);SendMessageW(list,LB_RESETCONTENT,0,0);for(const auto& f:v.files)SendMessageW(list,LB_ADDSTRING,0,(LPARAM)f.filename().c_str());v.selected=-1;v.preview=json::array();EnableWindow(GetDlgItem(w,1404),FALSE);SetWindowTextW(GetDlgItem(w,1402),v.files.empty()?L"No daily snapshots yet.":L"Select a daily snapshot to inspect it.");}
// Passwords are never stored in the registry, note file, or diagnostic log.
struct ProtectedDialog{bool exporting;};
static std::map<HWND,ProtectedDialog> protectedDialogs;
struct PasswordText{std::wstring value;explicit PasswordText(HWND h):value(getText(h)){}~PasswordText(){if(!value.empty())SecureZeroMemory(value.data(),value.size()*sizeof(wchar_t));}};
static void protectedBackupFile(HWND owner,bool exporting,const std::wstring& password){
 try{
 wchar_t filename[32768]=L"Kapoy-protected.kpsb";OPENFILENAMEW of{sizeof(of)};of.hwndOwner=owner;of.lpstrFile=filename;of.nMaxFile=32768;of.lpstrFilter=L"Protected Kapoy backup (*.kpsb)\0*.kpsb\0\0";of.lpstrDefExt=L"kpsb";of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(exporting?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);if(!(exporting?GetSaveFileNameW(&of):GetOpenFileNameW(&of)))return;fs::path file(filename);
 if(exporting){auto canonical=fs::weakly_canonical(file),root=fs::weakly_canonical(store->path.parent_path());auto rel=canonical.lexically_relative(root);if(canonical==root||(!rel.empty()&&*rel.begin()!=L".."))throw std::runtime_error("Protected data directory");if(!finalSave())throw std::runtime_error("Save failed");auto plain=store->notes.dump();std::string sealed;try{sealed=KapoyProtectedBackup::seal(plain,password);}catch(...){SecureZeroMemory(plain.data(),plain.size());throw;}SecureZeroMemory(plain.data(),plain.size());auto tmp=file;tmp+=L".tmp-"+wide(newId());try{std::ofstream out(tmp,std::ios::binary);out.write(sealed.data(),sealed.size());out.close();if(!out||!MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Write failed");}catch(...){std::error_code ec;fs::remove(tmp,ec);throw;}MessageBoxW(owner,L"Encrypted backup exported. Keep the password safe; it cannot be recovered by Kapoy Sticky.",L"Kapoy Sticky",MB_OK|MB_ICONINFORMATION);}
 else{auto bytes=fs::file_size(file);if(bytes>KapoyProtectedBackup::maxBytes+KapoyProtectedBackup::headerBytes+KapoyProtectedBackup::tagBytes)throw std::runtime_error("Backup too large");std::ifstream input(file,std::ios::binary);std::string sealed((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());auto plain=KapoyProtectedBackup::open(sealed,password);json restored;try{restored=json::parse(plain);if(!restored.is_array())throw std::runtime_error("Invalid notes");for(auto& n:restored)if(!n.is_object()||str(n,"Id").empty())throw std::runtime_error("Invalid note");}catch(...){SecureZeroMemory(plain.data(),plain.size());throw;}SecureZeroMemory(plain.data(),plain.size());auto prompt=L"Password and integrity verified. Import "+std::to_wstring(restored.size())+L" notes as additional copies? Current notes will remain unchanged.";if(MessageBoxW(owner,prompt.c_str(),L"Protected backup",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;if(!finalSave())throw std::runtime_error("Save failed");auto combined=mergeBackup(store->notes,std::move(restored));store->notes.swap(combined);mark();refreshList();MessageBoxW(owner,L"Backup imported as copies. Existing notes were preserved.",L"Kapoy Sticky",MB_OK|MB_ICONINFORMATION);}
 }catch(...){MessageBoxW(owner,L"Protected backup operation failed. Check the password, file integrity, size and permissions. No existing notes were replaced.",L"Kapoy Sticky",MB_OK|MB_ICONERROR);}
}
static LRESULT CALLBACK protectedDialogProc(HWND w,UINT m,WPARAM p,LPARAM l){switch(m){
 case WM_CREATE:{auto cs=(CREATESTRUCTW*)l;bool exporting=cs->lpCreateParams!=nullptr;protectedDialogs.emplace(w,ProtectedDialog{exporting});field(w,L"STATIC",exporting?L"Choose a password (at least 12 characters).":L"Enter the backup password.",0,12,12,388,24,1601);field(w,L"EDIT",L"",WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL|ES_PASSWORD,12,42,388,30,1602);SendMessageW(GetDlgItem(w,1602),EM_SETLIMITTEXT,1024,0);field(w,L"STATIC",L"Confirm password",0,12,80,388,24,1603);field(w,L"EDIT",L"",WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL|ES_PASSWORD,12,108,388,30,1604);SendMessageW(GetDlgItem(w,1604),EM_SETLIMITTEXT,1024,0);if(!exporting){ShowWindow(GetDlgItem(w,1603),SW_HIDE);ShowWindow(GetDlgItem(w,1604),SW_HIDE);}field(w,L"BUTTON",exporting?L"Export encrypted backup":L"Open encrypted backup",WS_TABSTOP,12,150,232,36,1605);field(w,L"BUTTON",L"Cancel",WS_TABSTOP,256,150,144,36,1606);field(w,L"STATIC",L"",0,12,196,388,24,1607);return 0;}
 case WM_ERASEBKGND:{RECT r{};GetClientRect(w,&r);SetDCBrushColor((HDC)p,CozyUI::rgb(CozyUI::cream));FillRect((HDC)p,&r,(HBRUSH)GetStockObject(DC_BRUSH));return 1;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:{auto bg=CozyUI::rgb(m==WM_CTLCOLOREDIT?CozyUI::white:CozyUI::cream);SetBkColor((HDC)p,bg);SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,bg);return (LRESULT)GetStockObject(DC_BRUSH);}
 case WM_DRAWITEM:CozyUI::paintButton((DRAWITEMSTRUCT*)l,LOWORD(p)==1605);return TRUE;
 case WM_COMMAND:if(LOWORD(p)==1606){DestroyWindow(w);return 0;}if(LOWORD(p)==1605){auto it=protectedDialogs.find(w);if(it==protectedDialogs.end())return 0;bool exporting=it->second.exporting;PasswordText pw(GetDlgItem(w,1602)),confirm(GetDlgItem(w,1604));if(pw.value.empty()||(exporting&&(pw.value.size()<12||pw.value!=confirm.value))){SetWindowTextW(GetDlgItem(w,1607),L"Enter matching passwords of at least 12 characters.");return 0;}auto owner=GetWindow(w,GW_OWNER);SetWindowTextW(GetDlgItem(w,1602),L"");SetWindowTextW(GetDlgItem(w,1604),L"");DestroyWindow(w);protectedBackupFile(owner,exporting,pw.value);return 0;}break;
 case WM_CLOSE:DestroyWindow(w);return 0;case WM_NCDESTROY:protectedDialogs.erase(w);break;
 }return DefWindowProcW(w,m,p,l);}
static void openProtectedDialog(HWND owner,bool exporting){for(auto& entry:protectedDialogs){SetForegroundWindow(entry.first);return;}WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=protectedDialogProc;wc.lpszClassName=L"KapoySticky.ProtectedBackup";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);auto pos=centeredPopup(452,272,owner);auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.ProtectedBackup",exporting?L"Export password-protected backup":L"Import password-protected backup",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,pos.x,pos.y,452,272,owner,nullptr,instance,exporting?(void*)1:nullptr);if(w){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(w,20,&on,sizeof(on));ShowWindow(w,SW_SHOW);SetFocus(GetDlgItem(w,1602));}}
static LRESULT CALLBACK backupManagerProc(HWND w,UINT m,WPARAM p,LPARAM l){switch(m){
 case WM_CREATE:backupViews.emplace(w,BackupView{});field(w,L"LISTBOX",L"",WS_TABSTOP|WS_BORDER|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,12,12,170,280,1401);field(w,L"EDIT",L"",WS_TABSTOP|WS_BORDER|WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY,192,12,368,280,1402);field(w,L"BUTTON",L"Refresh",WS_TABSTOP,12,304,126,36,1403);field(w,L"BUTTON",L"Restore as copies",WS_TABSTOP,148,304,184,36,1404);field(w,L"BUTTON",L"Close",WS_TABSTOP,432,304,128,36,1405);field(w,L"BUTTON",L"Browse...",WS_TABSTOP,342,304,80,36,1406);field(w,L"BUTTON",L"Export encrypted backup",WS_TABSTOP,12,350,268,36,1407);field(w,L"BUTTON",L"Import encrypted backup",WS_TABSTOP,292,350,268,36,1408);try{listBackups(w);}catch(...){SetWindowTextW(GetDlgItem(w,1402),L"Unable to enumerate snapshots.");}return 0;
 case WM_ERASEBKGND:{RECT r{};GetClientRect(w,&r);SetDCBrushColor((HDC)p,CozyUI::rgb(CozyUI::cream));FillRect((HDC)p,&r,(HBRUSH)GetStockObject(DC_BRUSH));return 1;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{auto bg=CozyUI::rgb(CozyUI::white);SetBkColor((HDC)p,bg);SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,bg);return (LRESULT)GetStockObject(DC_BRUSH);}
 case WM_DRAWITEM:CozyUI::paintButton((DRAWITEMSTRUCT*)l,LOWORD(p)==1404);return TRUE;
 case WM_COMMAND:{int id=LOWORD(p);if(id==1405){DestroyWindow(w);return 0;}if(id==1406){DestroyWindow(w);restoreBackup();return 0;}if(id==1407||id==1408){openProtectedDialog(w,id==1407);return 0;}if(id==1401&&HIWORD(p)==LBN_SELCHANGE){selectBackup(w);return 0;}if(id==1403){try{listBackups(w);}catch(...){SetWindowTextW(GetDlgItem(w,1402),L"Unable to enumerate snapshots.");}return 0;}if(id==1404){auto it=backupViews.find(w);if(it==backupViews.end()||it->second.selected<0)return 0;auto restored=it->second.preview;auto prompt=L"Restore "+std::to_wstring(restored.size())+L" snapshot notes as additional copies? Existing notes will be kept.";if(MessageBoxW(w,prompt.c_str(),L"Restore backup",MB_YESNO|MB_ICONQUESTION)!=IDYES)return 0;try{if(!finalSave())throw std::runtime_error("Save failed");auto combined=mergeBackup(store->notes,std::move(restored));store->notes.swap(combined);mark();refreshList();MessageBoxW(w,L"Backup imported. Existing notes were retained.",L"Kapoy Sticky",MB_OK|MB_ICONINFORMATION);}catch(...){MessageBoxW(w,L"Restore failed. Existing notes were not replaced.",L"Kapoy Sticky",MB_OK|MB_ICONERROR);}return 0;}break;}
 case WM_CLOSE:DestroyWindow(w);return 0;case WM_NCDESTROY:backupViews.erase(w);break;
 }return DefWindowProcW(w,m,p,l);}
static void restoreBackup();
static void openBackupManager(HWND owner){if(loadingStore||loadError||!store)return;for(auto& entry:backupViews){SetForegroundWindow(entry.first);return;}WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=backupManagerProc;wc.lpszClassName=L"KapoySticky.BackupManager";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);auto pos=centeredPopup(600,440,owner);auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.BackupManager",L"Backup manager",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,pos.x,pos.y,600,440,owner,nullptr,instance,nullptr);if(w){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(w,20,&on,sizeof(on));ShowWindow(w,SW_SHOW);}}
static void restoreBackup(){if(smoke||loadingStore||loadError)return;try{auto dir=store->path.parent_path()/L"backups";wchar_t selectedFile[32768]{};OPENFILENAMEW of{sizeof(of)};of.hwndOwner=settingsWindow;of.lpstrFilter=L"Kapoy note backups (*.json)\0*.json\0\0";of.lpstrFile=selectedFile;of.nMaxFile=32768;of.lpstrInitialDir=dir.c_str();of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;if(!GetOpenFileNameW(&of))return;auto chosen=fs::path(selectedFile);if(fs::weakly_canonical(chosen.parent_path())!=fs::weakly_canonical(dir)){showUpdateDialog(L"Choose a backup",L"Choose a snapshot from the local backups folder.");return;}auto restored=store->read(chosen);showCozyUpdate(L"Restore backup",L"Import these as additional notes? Your existing notes will be kept.",L"Restore",L"Cancel",[restored=std::move(restored)]() mutable {try{if(!finalSave()){showUpdateDialog(L"Save failed",L"Existing notes could not be saved. Restore canceled.");return;}auto combined=mergeBackup(store->notes,std::move(restored));store->notes.swap(combined);mark();refreshList();showUpdateDialog(L"Backup imported",L"Existing notes were preserved.");}catch(...){showUpdateDialog(L"Restore failed",L"Backup could not be imported.");}});}catch(...){showUpdateDialog(L"Restore failed",L"Backup could not be read or imported.");}}
static COLORREF mixColor(COLORREF a,COLORREF b,int percent){return RGB((GetRValue(a)*(100-percent)+GetRValue(b)*percent)/100,(GetGValue(a)*(100-percent)+GetGValue(b)*percent)/100,(GetBValue(a)*(100-percent)+GetBValue(b)*percent)/100);}
static double surfaceLuminance(COLORREF v){auto linear=[](int x){double s=x/255.0;return s<=0.04045?s/12.92:std::pow((s+0.055)/1.055,2.4);};return 0.2126*linear(GetRValue(v))+0.7152*linear(GetGValue(v))+0.0722*linear(GetBValue(v));}
// Gradient is opt-in and applies only to the native checklist viewport and its note frame.
static bool checklistGradientEnabled(const Editor& e){return e.checklist&&flag(store->notes[e.index],"GradientBody");}
static std::pair<COLORREF,COLORREF> checklistGradientColors(COLORREF c){
 auto end=paper(c),fg=ink(c);bool lightText=surfaceLuminance(fg)>0.5;auto contrastBase=lightText?RGB(0,0,0):RGB(255,255,255);
 auto contrast=[&](COLORREF bg){auto a=surfaceLuminance(bg),b=surfaceLuminance(fg);return (std::max(a,b)+.05)/(std::min(a,b)+.05);};
 for(int k=0;k<30&&contrast(end)<4.5;k++)end=mixColor(end,contrastBase,15);
 if(contrast(end)<4.5)end=contrastBase;
 return {mixColor(end,contrastBase,24),end};
}
static RECT checklistBodyBounds(const Editor& e){
 RECT r{};GetClientRect(e.w,&r);r.top=e.px(79+headerDelta(e));r.bottom=std::max(r.top+1,r.bottom-e.px(40+footerDelta(e)));return r;
}
static void fillChecklistGradient(Graphics& g,COLORREF c,const RECT& bounds,const RECT& clip){
 if(clip.right<=clip.left||clip.bottom<=clip.top)return;
 auto colors=checklistGradientColors(c);LinearGradientBrush fill(RectF((float)bounds.left,(float)bounds.top,(float)std::max(1L,bounds.right-bounds.left),(float)std::max(1L,bounds.bottom-bounds.top)),gc(colors.first),gc(colors.second),LinearGradientModeVertical);
 g.FillRectangle(&fill,(INT)clip.left,(INT)clip.top,(INT)(clip.right-clip.left),(INT)(clip.bottom-clip.top));
}
static void paintChecklistViewport(Editor& e,HDC dc){
 RECT client{};if(!dc||!GetClientRect(e.tasks,&client)||client.right<=0||client.bottom<=0)return;
 auto c=color(str(store->notes[e.index],"Color"));auto body=checklistBodyBounds(e);
 MapWindowPoints(e.w,e.tasks,reinterpret_cast<POINT*>(&body),2);
 {Graphics g(dc);fillChecklistGradient(g,c,body,client);}
 int saved=SaveDC(dc);auto f=(HFONT)SendMessageW(e.tasks,WM_GETFONT,0,0);if(f)SelectObject(dc,f);SetBkMode(dc,TRANSPARENT);
 auto count=SendMessageW(e.tasks,LB_GETCOUNT,0,0),top=SendMessageW(e.tasks,LB_GETTOPINDEX,0,0),selected=SendMessageW(e.tasks,LB_GETCURSEL,0,0);
 for(auto i=std::max<LRESULT>(0,top);i<count;i++){
  RECT row{};if(SendMessageW(e.tasks,LB_GETITEMRECT,i,(LPARAM)&row)==LB_ERR||row.top>=client.bottom)break;if(row.bottom<=0)continue;
  bool active=i==selected&&IsWindowEnabled(e.tasks);if(active)FillRect(dc,&row,GetSysColorBrush(COLOR_HIGHLIGHT));SetTextColor(dc,active?GetSysColor(COLOR_HIGHLIGHTTEXT):ink(c));
  auto length=SendMessageW(e.tasks,LB_GETTEXTLEN,i,0);if(length>=0&&length<=8*1024*1024){std::wstring text((size_t)length+1,L'\0');auto got=SendMessageW(e.tasks,LB_GETTEXT,i,(LPARAM)text.data());if(got>=0){RECT content=row;content.left+=3;content.right-=3;DrawTextW(dc,text.data(),(int)got,&content,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);}}
  if(active&&GetFocus()==e.tasks)DrawFocusRect(dc,&row);
 }
 if(saved)RestoreDC(dc,saved);
}
static bool testChecklistGradientPixels(Editor& e){
 RECT r{};GetClientRect(e.tasks,&r);RECT first{};if(r.right<20||SendMessageW(e.tasks,LB_GETITEMRECT,0,(LPARAM)&first)==LB_ERR||r.bottom-first.bottom<16)return false;
 HDC dc=GetDC(e.tasks);if(!dc)return false;HDC mem=CreateCompatibleDC(dc);auto bitmap=mem?CreateCompatibleBitmap(dc,r.right,r.bottom):nullptr;auto old=bitmap?SelectObject(mem,bitmap):nullptr;bool ok=false;
 if(old&&old!=HGDI_ERROR){SendMessageW(e.tasks,WM_PRINTCLIENT,(WPARAM)mem,PRF_CLIENT);auto a=GetPixel(mem,r.right-4,first.bottom+2),b=GetPixel(mem,r.right-4,r.bottom-3);ok=a!=CLR_INVALID&&b!=CLR_INVALID&&a!=b;SelectObject(mem,old);}
 if(bitmap)DeleteObject(bitmap);if(mem)DeleteDC(mem);ReleaseDC(e.tasks,dc);return ok;
}
static void applyCustomSurface(){if(customSurface>0xffffff)return;auto bg=(COLORREF)customSurface;CozyUI::darkTheme=surfaceLuminance(bg)<0.179;auto fg=CozyUI::darkTheme?RGB(255,255,255):RGB(0,0,0);auto panel=mixColor(bg,fg,CozyUI::darkTheme?6:3);if((std::max(surfaceLuminance(panel),surfaceLuminance(fg))+.05)/(std::min(surfaceLuminance(panel),surfaceLuminance(fg))+.05)<4.5)panel=bg;CozyUI::cream=gc(bg);CozyUI::white=gc(panel);CozyUI::ink=gc(fg);CozyUI::muted=gc(fg);CozyUI::border=gc(mixColor(bg,fg,30));}
static void applyCustomAccent(){if(customAccent>0xffffff)return;auto a=(COLORREF)customAccent;auto readable=[](COLORREF v){auto linear=[](int x){double s=x/255.0;return s<=0.04045?s/12.92:std::pow((s+0.055)/1.055,2.4);};return 0.2126*linear(GetRValue(v))+0.7152*linear(GetGValue(v))+0.0722*linear(GetBValue(v))<=0.1833;};while(!readable(a))a=RGB(GetRValue(a)*9/10,GetGValue(a)*9/10,GetBValue(a)*9/10);CozyUI::orange=gc(a);CozyUI::coral=gc(RGB(GetRValue(a)*85/100,GetGValue(a)*85/100,GetBValue(a)*85/100));}
static void applyThemeId(int id){CozyUI::selectTheme(id);applyCustomSurface();applyCustomAccent();bool darkMode=CozyUI::darkTheme;for(auto& [hw,ed]:editors){if(ed->toolbarTips){ShowWindow(ed->toolbarTips,SW_HIDE);InvalidateRect(ed->toolbarTips,nullptr,FALSE);}applyColor(*ed);RedrawWindow(hw,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);BOOL on=darkMode;DwmSetWindowAttribute(hw,20,&on,sizeof(on));}for(auto hw:{listWindow,creation,settingsWindow,updateDialog})if(hw&&IsWindow(hw)){BOOL on=darkMode;DwmSetWindowAttribute(hw,20,&on,sizeof(on));RedrawWindow(hw,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);}}
// Portable appearance presets contain settings only, never note contents or paths.
struct AppearancePreset{int theme=0,colorIndex=0,mascotSize=48;bool mascot=true,system=false;DWORD accent=0xffffffff,surface=0xffffffff;};
static AppearancePreset parseAppearancePreset(const json& j){
 if(!j.is_object()||str(j,"Format")!="KapoySticky.Appearance"||num(j,"Version",0)!=1)throw std::runtime_error("Invalid preset");
 auto integer=[&](const char* key,int lo,int hi){auto it=j.find(key);if(it==j.end()||!it->is_number_integer())throw std::runtime_error("Invalid setting");auto n=it->get<long long>();if(n<lo||n>hi)throw std::runtime_error("Out of range");return (int)n;};
 AppearancePreset p;p.theme=integer("Theme",0,5);p.colorIndex=integer("DefaultColor",0,7);p.mascotSize=integer("CompanionSize",24,48);
 for(const char* key:{"CompanionVisible","FollowSystemTheme"})if(!j.contains(key)||!j[key].is_boolean())throw std::runtime_error("Invalid toggle");
 p.mascot=flag(j,"CompanionVisible");p.system=flag(j,"FollowSystemTheme");if(!j.contains("Accent"))throw std::runtime_error("Missing accent");if(!j["Accent"].is_null())p.accent=(DWORD)integer("Accent",0,0xffffff);if(j.contains("Surface")&&!j["Surface"].is_null())p.surface=(DWORD)integer("Surface",0,0xffffff);return p;
}
static json currentAppearancePreset(){json accent=nullptr,surface=nullptr;if(customAccent<=0xffffff)accent=customAccent;if(customSurface<=0xffffff)surface=customSurface;return {{"Format","KapoySticky.Appearance"},{"Version",1},{"Theme",CozyUI::themeId},{"DefaultColor",defaultColor},{"CompanionSize",companionSize},{"CompanionVisible",companionVisible},{"FollowSystemTheme",followSystemTheme},{"Accent",accent},{"Surface",surface}};}
static void appearancePresetFile(HWND owner,bool exporting){
 try{wchar_t filename[32768]=L"Kapoy-appearance.json";OPENFILENAMEW of{sizeof(of)};of.hwndOwner=owner;of.lpstrFile=filename;of.nMaxFile=32768;of.lpstrFilter=L"Kapoy appearance preset (*.json)\0*.json\0\0";of.lpstrDefExt=L"json";of.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|(exporting?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);if(!(exporting?GetSaveFileNameW(&of):GetOpenFileNameW(&of)))return;fs::path file(filename);
 if(exporting){auto root=fs::weakly_canonical(dataPath().parent_path()),canonical=fs::weakly_canonical(file);auto rel=canonical.lexically_relative(root);if(canonical==root||(!rel.empty()&&*rel.begin()!=L".."))throw std::runtime_error("Protected data directory");auto data=currentAppearancePreset().dump(2);auto tmp=file;tmp+=L".tmp-"+wide(newId());try{std::ofstream out(tmp,std::ios::binary);out.write(data.data(),data.size());out.close();if(!out||!MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Write");}catch(...){std::error_code ec;fs::remove(tmp,ec);throw;}MessageBoxW(owner,L"Appearance preset exported.",L"Kapoy Sticky",MB_OK|MB_ICONINFORMATION);}
 else{if(fs::file_size(file)>65536)throw std::runtime_error("Preset too large");std::ifstream in(file,std::ios::binary);auto p=parseAppearancePreset(json::parse(in));if(MessageBoxW(owner,L"Apply this appearance preset? Your notes and per-note appearance overrides will not be changed.",L"Import appearance",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;customAccent=p.accent;customSurface=p.surface;defaultColor=p.colorIndex;companionSize=p.mascotSize;companionVisible=p.mascot;followSystemTheme=p.system;applyThemeId(p.system?(systemDark()?1:0):p.theme);persistSettings();SetWindowTextW(GetDlgItem(owner,317),companionVisible?L"Companion: Visible":L"Companion: Hidden");SetWindowTextW(GetDlgItem(owner,337),(L"Companion size: "+std::to_wstring(companionSize)).c_str());}
 }catch(...){MessageBoxW(owner,L"Unable to read or write the appearance preset. Check format and permissions.",L"Kapoy Sticky",MB_OK|MB_ICONERROR);}
}
// Preview values stay local to this window until Apply.
struct ThemeDraft{COLORREF surface,accent;};
static std::map<HWND,ThemeDraft> themeDrafts;
static bool chooseStudioColor(HWND owner,COLORREF& colorValue){static COLORREF swatches[16]{};CHOOSECOLORW cc{sizeof(cc)};cc.hwndOwner=owner;cc.rgbResult=colorValue;cc.lpCustColors=swatches;cc.Flags=CC_RGBINIT|CC_FULLOPEN;if(!ChooseColorW(&cc))return false;colorValue=cc.rgbResult;return true;}
static LRESULT CALLBACK themeStudioProc(HWND w,UINT m,WPARAM p,LPARAM l){switch(m){
 case WM_CREATE:themeDrafts.emplace(w,ThemeDraft{customSurface<=0xffffff?(COLORREF)customSurface:CozyUI::rgb(CozyUI::cream),customAccent<=0xffffff?(COLORREF)customAccent:CozyUI::rgb(CozyUI::orange)});field(w,L"BUTTON",L"Workspace color...",WS_TABSTOP,12,170,196,36,1701);field(w,L"BUTTON",L"Accent color...",WS_TABSTOP,220,170,196,36,1702);field(w,L"BUTTON",L"Apply theme",WS_TABSTOP,12,218,196,38,1703);field(w,L"BUTTON",L"Cancel",WS_TABSTOP,220,218,196,38,1704);return 0;
 case WM_ERASEBKGND:return 1;
 case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);{Graphics g(dc);g.Clear(CozyUI::cream);auto it=themeDrafts.find(w);if(it!=themeDrafts.end()){auto& d=it->second;auto fg=surfaceLuminance(d.surface)<0.179?RGB(255,255,255):RGB(0,0,0);SolidBrush bg(gc(d.surface)),panel(gc(mixColor(d.surface,fg,5))),accent(gc(d.accent));CozyUI::rounded(g,RectF(12,12,404,146),12,bg);CozyUI::text(g,L"Workspace preview",RectF(24,20,380,30),18,true,gc(fg));CozyUI::rounded(g,RectF(24,58,380,84),8,panel);CozyUI::text(g,L"Your notes stay unchanged.",RectF(36,64,356,28),14,false,gc(fg));CozyUI::rounded(g,RectF(36,103,100,26),6,accent);CozyUI::text(g,L"Accent",RectF(36,103,100,26),13,true,gc(surfaceLuminance(d.accent)<0.179?RGB(255,255,255):RGB(0,0,0)),true);}}EndPaint(w,&ps);return 0;}
 case WM_DRAWITEM:CozyUI::paintButton((DRAWITEMSTRUCT*)l,LOWORD(p)==1703);return TRUE;
 case WM_COMMAND:{auto it=themeDrafts.find(w);if(it==themeDrafts.end())return 0;int id=LOWORD(p);if(id==1701||id==1702){if(chooseStudioColor(w,id==1701?it->second.surface:it->second.accent))InvalidateRect(w,nullptr,FALSE);return 0;}if(id==1703){customSurface=it->second.surface;customAccent=it->second.accent;followSystemTheme=false;DestroyWindow(w);applyThemeId(CozyUI::themeId);persistSettings();return 0;}if(id==1704){DestroyWindow(w);return 0;}break;}
 case WM_CLOSE:DestroyWindow(w);return 0;case WM_NCDESTROY:themeDrafts.erase(w);break;
 }return DefWindowProcW(w,m,p,l);}
static void openThemeStudio(HWND owner){for(auto& entry:themeDrafts){SetForegroundWindow(entry.first);return;}WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=themeStudioProc;wc.lpszClassName=L"KapoySticky.ThemeStudio";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);auto pos=centeredPopup(466,306,owner);auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.ThemeStudio",L"Custom theme studio",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,pos.x,pos.y,466,306,owner,nullptr,instance,nullptr);if(w){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(w,20,&on,sizeof(on));ShowWindow(w,SW_SHOW);SetFocus(GetDlgItem(w,1701));}}
static void appearanceOptions(HWND owner){HMENU menu=CreatePopupMenu();if(!menu)return;AppendMenuW(menu,MF_STRING,1,L"Choose custom accent...");AppendMenuW(menu,MF_STRING,2,L"Reset accent to theme default");AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,3,L"Import appearance preset...");AppendMenuW(menu,MF_STRING,4,L"Export appearance preset...");AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,5,L"Custom theme studio...");AppendMenuW(menu,MF_STRING,6,L"Reset custom workspace color");RECT r{};GetWindowRect(GetDlgItem(owner,336),&r);int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,r.left,r.bottom,0,owner,nullptr);DestroyMenu(menu);if(cmd==3||cmd==4){appearancePresetFile(owner,cmd==4);return;}if(cmd==5){openThemeStudio(owner);return;}if(cmd==6)customSurface=0xffffffff;else if(cmd==2)customAccent=0xffffffff;else if(cmd==1){static COLORREF swatches[16]{};CHOOSECOLORW cc{sizeof(cc)};cc.hwndOwner=owner;cc.rgbResult=customAccent<=0xffffff?(COLORREF)customAccent:CozyUI::rgb(CozyUI::orange);cc.lpCustColors=swatches;cc.Flags=CC_RGBINIT|CC_FULLOPEN;if(!ChooseColorW(&cc))return;customAccent=cc.rgbResult;}else return;applyThemeId(CozyUI::themeId);persistSettings();}
static void importNotes(HWND owner){if(smoke||loadingStore||loadError)return;try{wchar_t filename[32768]{};OPENFILENAMEW of{sizeof(of)};of.hwndOwner=owner;of.lpstrFile=filename;of.nMaxFile=32768;of.lpstrFilter=L"Kapoy JSON notes (*.json)\0*.json\0UTF-8 text (*.txt)\0*.txt\0\0";of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;if(!GetOpenFileNameW(&of))return;fs::path source(filename);if(fs::file_size(source)>32*1024*1024)throw std::runtime_error("Import too large");json incoming=json::array();if(of.nFilterIndex==2){std::ifstream in(source,std::ios::binary);std::string body((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());if(body.rfind("\xEF\xBB\xBF",0)==0)body.erase(0,3);wide(body);auto n=newNote();n["Title"]=utf8(source.stem().wstring());n["Text"]=body;incoming.push_back(n);}else incoming=store->read(source);if(incoming.size()>10000)throw std::runtime_error("Too many notes");for(auto& n:incoming){n["Pinned"]=false;n["Trashed"]=false;n["Archived"]=false;n["ReminderDue"]=0;n["ReminderSnooze"]=0;n["ReminderPending"]=false;n["ReminderRepeat"]=0;}showCozyUpdate(L"Import notes",L"Import "+std::to_wstring(incoming.size())+L" new notes? Existing notes will remain unchanged.",L"Import",L"Cancel",[incoming=std::move(incoming)]() mutable {try{if(!finalSave())throw std::runtime_error("Save");auto combined=mergeBackup(store->notes,std::move(incoming));store->notes.swap(combined);mark();refreshList();}catch(...){showUpdateDialog(L"Import failed",L"Existing notes were preserved.");}});}catch(...){showUpdateDialog(L"Import failed",L"Choose a valid Kapoy JSON export or UTF-8 text file under 32 MiB.");}}
static int settingsPage=0;
struct SettingsLayout {
 RECT logical[38]{};
 UINT dpi=96;
 int offset=0,limit=0,wheel=0,inset=0;
 bool busy=false,ready=false;
 int px(int v)const{return dpiPixels(v,dpi);}
 RECT bounds(int id)const{
  auto box=logical[id-300];
  return {inset+px(box.left),px(box.top)-offset,inset+px(box.right),px(box.bottom)-offset};
 }
};
static SettingsLayout prefsLayout;
static void placeSettingsControls(HWND w){
 auto& a=prefsLayout;
 for(int id=300;id<338;id++)if(auto h=GetDlgItem(w,id)){
  auto r=a.bounds(id);
  SetWindowPos(h,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
 }
 RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
}
static void scrollSettings(HWND w,int pos){
 auto& a=prefsLayout;pos=std::clamp(pos,0,a.limit);
 if(a.offset==pos)return;
 a.offset=pos;SetScrollPos(w,SB_VERT,pos,TRUE);placeSettingsControls(w);
}
static void layoutSettings(HWND w,UINT dpi,RECT target,bool center){
 auto& a=prefsLayout;if(!a.ready||a.busy||IsIconic(w))return;
 RECT work{};if(!noteWorkArea(target,work))return;
 a.busy=true;
 int previous=MulDiv(a.offset,96,a.dpi);
 // Keep space for the frame and vertical scrollbar even on portrait monitors.
 a.dpi=std::min(dpi,(UINT)std::max(48,MulDiv(work.right-work.left,96,486)));
 int width=std::min(a.px(486),int(work.right-work.left));
 int height=std::min(a.px(665),int(work.bottom-work.top));
 POINT pt=center?popupPosition(target,work,width,height):POINT{target.left,target.top};
 pt.x=std::clamp(pt.x,work.left,work.right-width);pt.y=std::clamp(pt.y,work.top,work.bottom-height);
 SetWindowPos(w,nullptr,pt.x,pt.y,width,height,SWP_NOACTIVATE|SWP_NOZORDER);
 RECT client{};GetClientRect(w,&client);
 int content=a.px(625);
 a.limit=std::max(0,content-int(client.bottom));
 a.offset=std::clamp(a.px(previous),0,a.limit);
 SCROLLINFO si{sizeof(si),SIF_RANGE|SIF_PAGE|SIF_POS,0,content-1,(UINT)client.bottom,a.offset};
 SetScrollInfo(w,SB_VERT,&si,TRUE);
 GetClientRect(w,&client);
 a.inset=(client.right-a.px(440))/2;
 for(int id=300;id<338;id++)if(auto h=GetDlgItem(w,id))
  SendMessageW(h,WM_SETFONT,(WPARAM)CozyUI::fontFor(a.px(14)),FALSE);
 placeSettingsControls(w);a.busy=false;
}
static void settingsButton(const DRAWITEMSTRUCT* d,bool primary,bool active){
 CozyUI::button(d->hDC,d->rcItem,L"",primary,active,(d->itemState&ODS_SELECTED)!=0,(d->itemState&ODS_FOCUS)!=0);
 wchar_t label[256]{};GetWindowTextW(d->hwndItem,label,256);Graphics g(d->hDC);
 float pad=float(prefsLayout.px(4));
 CozyUI::text(g,label,RectF(pad,0,float(d->rcItem.right)-2*pad,float(d->rcItem.bottom)),float(prefsLayout.px(14)),false,primary?Color::White:CozyUI::ink,true);
}
static bool startupPreference(bool enabled){HKEY key{};if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)return false;LONG status;if(enabled){wchar_t exe[32768]{};DWORD len=GetModuleFileNameW(nullptr,exe,32768);if(!len||len>=32768){RegCloseKey(key);return false;}std::wstring command=L"\""+std::wstring(exe)+L"\"";status=RegSetValueExW(key,L"KapoySticky",0,REG_SZ,(const BYTE*)command.c_str(),DWORD((command.size()+1)*sizeof(wchar_t)));}else{status=RegDeleteValueW(key,L"KapoySticky");if(status==ERROR_FILE_NOT_FOUND)status=ERROR_SUCCESS;}RegCloseKey(key);return status==ERROR_SUCCESS;}
static bool startupEnabled(){HKEY key{};if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,KEY_QUERY_VALUE,&key)!=ERROR_SUCCESS)return false;DWORD bytes=0;bool enabled=RegGetValueW(key,nullptr,L"KapoySticky",RRF_RT_REG_SZ,nullptr,nullptr,&bytes)==ERROR_SUCCESS&&bytes>sizeof(wchar_t);RegCloseKey(key);return enabled;}
static void applyTheme(bool darkMode){applyThemeId(darkMode?1:0);}
static void settingsTab(HWND w,int page){settingsPage=page;scrollSettings(w,0);for(int i=300;i<338;i++)if(auto h=GetDlgItem(w,i)){bool visible=(i>=320&&i<=322)||i==312||(page==0&&((i>=300&&i<308)||i==318||i==319||i==317||i==323||i==326||(i>=332&&i<=337)))||(page==1&&(i==310||i==316||i==315||i==324||i==327||i==328||i==329))||(page==2&&(i==313||i==325||i==330||i==331));ShowWindow(h,visible?SW_SHOWNA:SW_HIDE);}RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);}
static LRESULT CALLBACK settingsProc(HWND w,UINT m,WPARAM p,LPARAM l){switch(m){
case WM_ERASEBKGND:return 1;
case WM_CREATE:for(int i=0;i<3;i++)field(w,L"BUTTON",i==0?L"Appearance":i==1?L"Behavior":L"Updates",WS_TABSTOP,20+i*135,64,130,36,320+i);field(w,L"BUTTON",L"Minimal Light",WS_TABSTOP,20,145,125,38,318);field(w,L"BUTTON",L"Midnight Pastel",WS_TABSTOP,155,145,135,38,319);field(w,L"BUTTON",L"System theme",WS_TABSTOP,300,145,120,38,326);for(int i=0;i<8;i++)field(w,L"BUTTON",colorNames[i],WS_TABSTOP,20+(i%4)*102,225+(i/4)*44,96,38,300+i);field(w,L"BUTTON",L"Desktop stacking: Always enabled",WS_TABSTOP,20,158,400,44,310);field(w,L"BUTTON",updateStatus.c_str(),WS_TABSTOP,20,215,400,44,313);field(w,L"BUTTON",L"Backup manager / restore",WS_TABSTOP,20,272,400,44,315);field(w,L"BUTTON",startInTray?L"Start in tray: On":L"Start in tray: Off",WS_TABSTOP,20,215,400,44,316);field(w,L"BUTTON",companionVisible?L"Companion: Visible":L"Companion: Hidden",WS_TABSTOP,20,320,400,38,317);field(w,L"BUTTON",L"Reset appearance",WS_TABSTOP,20,480,196,38,323);field(w,L"BUTTON",L"Appearance presets...",WS_TABSTOP,224,480,196,38,336);field(w,L"BUTTON",(L"Companion size: "+std::to_wstring(companionSize)).c_str(),WS_TABSTOP,224,320,196,38,337);MoveWindow(GetDlgItem(w,317),20,320,196,38,TRUE);for(int i=0;i<4;i++)field(w,L"BUTTON",CozyUI::themeNames[i+2],WS_TABSTOP,20+(i%2)*204,366+(i/2)*46,196,38,332+i);field(w,L"BUTTON",startupEnabled()?L"Launch with Windows: On":L"Launch with Windows: Off",WS_TABSTOP,20,330,400,38,324);field(w,L"BUTTON",L"Release notes",WS_TABSTOP,20,342,400,38,325);field(w,L"BUTTON",L"Remind me in 1 hour",WS_TABSTOP,20,392,400,38,330);field(w,L"BUTTON",L"Restore previous version",WS_TABSTOP,20,442,400,38,331);field(w,L"BUTTON",L"Import notes (JSON / TXT)",WS_TABSTOP,20,380,400,38,327);field(w,L"BUTTON",(L"Backup retention: "+std::to_wstring(backupRetention)+L" snapshots").c_str(),WS_TABSTOP,20,430,400,38,328);field(w,L"BUTTON",L"Verify and create daily backup",WS_TABSTOP,20,480,400,38,329);field(w,L"BUTTON",L"Done",WS_TABSTOP,20,540,400,42,312);prefsLayout=SettingsLayout{};
 for(int id=300;id<338;id++)if(auto h=GetDlgItem(w,id)){
  RECT& box=prefsLayout.logical[id-300];GetWindowRect(h,&box);MapWindowPoints(nullptr,w,(POINT*)&box,2);
 }
 prefsLayout.ready=true;settingsTab(w,0);return 0;
case WM_DPICHANGED:if(l)layoutSettings(w,LOWORD(p),*(RECT*)l,false);return 0;
case WM_DISPLAYCHANGE:case WM_SETTINGCHANGE:{
 RECT r{};if(GetWindowRect(w,&r))layoutSettings(w,windowDpi(w),r,false);break;}
case WM_MOUSEWHEEL:{
 auto& a=prefsLayout;a.wheel+=GET_WHEEL_DELTA_WPARAM(p);
 int steps=a.wheel/WHEEL_DELTA;a.wheel%=WHEEL_DELTA;
 scrollSettings(w,a.offset-steps*a.px(60));return 0;}
case WM_VSCROLL:{
 SCROLLINFO si{sizeof(si),SIF_ALL};GetScrollInfo(w,SB_VERT,&si);auto& a=prefsLayout;
 int y=a.offset;switch(LOWORD(p)){
 case SB_TOP:y=0;break;case SB_BOTTOM:y=a.limit;break;
 case SB_LINEUP:y-=a.px(24);break;case SB_LINEDOWN:y+=a.px(24);break;
 case SB_PAGEUP:y-=int(si.nPage);break;case SB_PAGEDOWN:y+=int(si.nPage);break;
 case SB_THUMBPOSITION:case SB_THUMBTRACK:y=si.nTrackPos;break;
 default:return 0;}
 scrollSettings(w,y);return 0;}
case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);{Graphics g(dc);SolidBrush bg(CozyUI::cream);g.FillRectangle(&bg,ps.rcPaint.left,ps.rcPaint.top,ps.rcPaint.right-ps.rcPaint.left,ps.rcPaint.bottom-ps.rcPaint.top);CozyUI::text(g,L"Settings",RectF(float(prefsLayout.inset+prefsLayout.px(20)),float(prefsLayout.px(15)-prefsLayout.offset),float(prefsLayout.px(400)),float(prefsLayout.px(40))),float(prefsLayout.px(26)),true);if(settingsPage==0){CozyUI::text(g,L"Application theme",RectF(float(prefsLayout.inset+prefsLayout.px(20)),float(prefsLayout.px(114)-prefsLayout.offset),float(prefsLayout.px(400)),float(prefsLayout.px(25))),float(prefsLayout.px(15)),true);CozyUI::text(g,L"Default sticker color",RectF(float(prefsLayout.inset+prefsLayout.px(20)),float(prefsLayout.px(193)-prefsLayout.offset),float(prefsLayout.px(400)),float(prefsLayout.px(25))),float(prefsLayout.px(15)),true);}else if(settingsPage==1){CozyUI::text(g,L"Notes stay open behind other apps.",RectF(float(prefsLayout.inset+prefsLayout.px(20)),float(prefsLayout.px(112)-prefsLayout.offset),float(prefsLayout.px(400)),float(prefsLayout.px(40))),float(prefsLayout.px(14)),false);CozyUI::text(g,L"Automatic local saving and backups",RectF(float(prefsLayout.inset+prefsLayout.px(20)),float(prefsLayout.px(590)-prefsLayout.offset),float(prefsLayout.px(400)),float(prefsLayout.px(25))),float(prefsLayout.px(14)),false);}else{CozyUI::text(g,L"Installed version: 2.8.0",RectF(float(prefsLayout.inset+prefsLayout.px(20)),float(prefsLayout.px(124)-prefsLayout.offset),float(prefsLayout.px(400)),float(prefsLayout.px(40))),float(prefsLayout.px(20)),true);CozyUI::text(g,L"Updates are checked automatically.",RectF(float(prefsLayout.inset+prefsLayout.px(20)),float(prefsLayout.px(170)-prefsLayout.offset),float(prefsLayout.px(400)),float(prefsLayout.px(35))),float(prefsLayout.px(14)),false);CozyUI::text(g,L"Verified downloads, backup and rollback protection.",RectF(float(prefsLayout.inset+prefsLayout.px(20)),float(prefsLayout.px(275)-prefsLayout.offset),float(prefsLayout.px(400)),float(prefsLayout.px(58))),float(prefsLayout.px(14)),false);}}EndPaint(w,&ps);return 0;}
case WM_DRAWITEM:{auto d=(DRAWITEMSTRUCT*)l;int id=d->CtlID;settingsButton(d,id==312,(id>=300&&id<308&&id-300==defaultColor)||(id==318&&!followSystemTheme&&CozyUI::themeId==0)||(id==319&&!followSystemTheme&&CozyUI::themeId==1)||(id>=332&&id<=335&&!followSystemTheme&&CozyUI::themeId==id-330)||(id==326&&followSystemTheme)||(id>=320&&id<=322&&id-320==settingsPage));if((id==313||id==322)&&hasUpdateIndicator()){Graphics g(d->hDC);g.SetSmoothingMode(SmoothingModeAntiAlias);SolidBrush dot(Color(255,220,54,65));g.FillEllipse(&dot,(float)d->rcItem.right-prefsLayout.px(17),float(prefsLayout.px(8)),float(prefsLayout.px(9)),float(prefsLayout.px(9)));}return TRUE;}
case WM_COMMAND:{int id=LOWORD(p);if(id>=320&&id<=322){settingsTab(w,id-320);return 0;}WindowDpiScope parentContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);if(id>=300&&id<308)defaultColor=id-300;else if(id==318||id==319||id==326){customSurface=0xffffffff;followSystemTheme=id==326;applyTheme(followSystemTheme?systemDark():id==319);persistSettings();return 0;}else if(id>=332&&id<=335){customSurface=0xffffffff;followSystemTheme=false;applyThemeId(id-330);persistSettings();return 0;}else if(id==336){appearanceOptions(w);return 0;}else if(id==337){companionSize=companionSize==48?24:companionSize==24?36:48;SetWindowTextW(GetDlgItem(w,337),(L"Companion size: "+std::to_wstring(companionSize)).c_str());for(auto& [hw,ed]:editors)InvalidateRect(hw,nullptr,FALSE);}else if(id==323){followSystemTheme=false;defaultColor=0;customAccent=0xffffffff;customSurface=0xffffffff;companionSize=48;SetWindowTextW(GetDlgItem(w,337),L"Companion size: 48");companionVisible=true;SetWindowTextW(GetDlgItem(w,317),L"Companion: Visible");applyTheme(false);}else if(id==324){if(!startupPreference(!startupEnabled()))showUpdateDialog(L"Startup preference",L"Windows could not save this preference.");SetWindowTextW(GetDlgItem(w,324),startupEnabled()?L"Launch with Windows: On":L"Launch with Windows: Off");return 0;}else if(id==331){requestRecovery();return 0;}else if(id==330){if(updateAvailable){deferUpdate();showUpdateDialog(L"Reminder scheduled",L"Kapoy Sticky will check for the update again in one hour while running.");}else showUpdateDialog(L"No update available",L"Check for updates first.");return 0;}else if(id==325){showReleaseNotes();return 0;}else if(id==310){for(auto& n:store->notes)n["Pinned"]=false;for(auto& [hw,ed]:editors){SetWindowPos(hw,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);InvalidateRect(hw,nullptr,FALSE);}mark();refreshList();enforceDesktopStack(GetForegroundWindow());}else if(id==313){if(downloadJob.valid()||installPending)showInstallProgress();else if(!verifiedDownload.empty())requestInstall();else if(updateAvailable&&updateStatus!=L"Check failed — retry")startDownload();else checkUpdates(true);return 0;}else if(id==316){startInTray=!startInTray;SetWindowTextW(GetDlgItem(w,316),startInTray?L"Start in tray: On":L"Start in tray: Off");}else if(id==317){companionVisible=!companionVisible;SetWindowTextW(GetDlgItem(w,317),companionVisible?L"Companion: Visible":L"Companion: Hidden");for(auto& [hw,ed]:editors)InvalidateRect(hw,nullptr,FALSE);}else if(id==327){importNotes(w);return 0;}else if(id==328){backupRetention=backupRetention==7?14:backupRetention==14?30:backupRetention==30?60:backupRetention==60?90:7;SetWindowTextW(GetDlgItem(w,328),(L"Backup retention: "+std::to_wstring(backupRetention)+L" snapshots").c_str());}else if(id==329){try{if(!finalSave())throw std::runtime_error("Save");store->backupRetention=backupRetention;store->dailyBackup();showUpdateDialog(L"Backup verified",L"Daily backup checked successfully.");}catch(...){showUpdateDialog(L"Backup failed",L"Existing notes remain unchanged.");}return 0;}else if(id==315){openBackupManager(w);return 0;}else if(id==312){DestroyWindow(w);return 0;}else return 0;persistSettings();RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);return 0;}
case WM_CLOSE:DestroyWindow(w);return 0;case WM_DESTROY:settingsWindow=nullptr;return 0;
}return DefWindowProcW(w,m,p,l);}
static void settings(){if(settingsWindow){SetForegroundWindow(settingsWindow);return;}WindowDpiScope scope;auto pos=centeredPopup(460,665);settingsWindow=CreateWindowExW(WS_EX_APPWINDOW,L"KapoySticky.Settings",L"Kapoy Sticky - Settings",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN|WS_VSCROLL,pos.x,pos.y,460,665,nullptr,nullptr,instance,nullptr);if(settingsWindow){
 RECT initial{};GetWindowRect(settingsWindow,&initial);layoutSettings(settingsWindow,windowDpi(settingsWindow),initial,true);
 ShowWindow(settingsWindow,SW_SHOW);BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(settingsWindow,20,&on,sizeof(on));}}
static bool migratePinnedDefault=false;
static void readSettings(){HKEY key;if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\KapoySticky",0,KEY_QUERY_VALUE,&key)==ERROR_SUCCESS){DWORD v[]={0,0,1,0,1,48,0,0,14,0xffffffff,0,0,0xffffffff,0xffffffff};const wchar_t* k[]={L"DefaultColor",L"DefaultPinned",L"SafeRestore",L"StartInTray",L"CompanionVisible",L"CompanionSize",L"DarkTheme",L"FollowSystemTheme",L"BackupRetention",L"ThemeId",L"WorkspaceScope",L"CardSort",L"CustomAccent",L"CustomSurface"};for(int i=0;i<14;i++){DWORD size=sizeof(DWORD);RegGetValueW(key,nullptr,k[i],RRF_RT_REG_DWORD,nullptr,&v[i],&size);}migratePinnedDefault=v[1]!=0;customAccent=v[12]<=0xffffff?v[12]:0xffffffff;customSurface=v[13]<=0xffffff?v[13]:0xffffffff;companionSize=std::clamp((int)v[5],24,48);activeWorkspace=v[10]<=2?(int)v[10]:0;cardSort=v[11]<=3?(int)v[11]:0;defaultColor=std::clamp((int)v[0],0,7);plainRestore=v[2]!=0;startInTray=v[3]!=0;companionVisible=v[4]!=0;backupRetention=std::clamp((int)v[8],7,90);followSystemTheme=v[7]!=0;CozyUI::selectTheme(followSystemTheme?(systemDark()?1:0):(v[9]<6?(int)v[9]:(v[6]?1:0)));applyCustomSurface();applyCustomAccent();RegCloseKey(key);}}
static UINT actionFor(const wchar_t* cmd){if(wcsstr(cmd,L"--new"))return 1;if(wcsstr(cmd,L"--notes"))return 2;if(wcsstr(cmd,L"--settings"))return 3;if(wcsstr(cmd,L"--show-all"))return 4;if(wcsstr(cmd,L"--hide-all"))return 5;return 0;}
static void runAction(UINT a){if(loadingStore&&a!=2&&a!=3){pendingAction=a;return;}switch(a){case 1:newWindow();break;case 2:notesMenu(hub);break;case 3:settings();break;case 4:showAll();break;case 5:hideAll();break;}}
static HRESULT jumpList(const wchar_t* exe){ICustomDestinationList* dest=nullptr;HRESULT hr=CoCreateInstance(CLSID_DestinationList,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dest));if(FAILED(hr))return hr;hr=dest->SetAppID(L"Kapoy.Sticky.Desktop");if(FAILED(hr)){dest->Release();return hr;}UINT slots=0;IObjectArray* removed=nullptr;hr=dest->BeginList(&slots,IID_PPV_ARGS(&removed));if(removed)removed->Release();if(SUCCEEDED(hr)){IObjectCollection* collection=nullptr;hr=CoCreateInstance(CLSID_EnumerableObjectCollection,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&collection));if(SUCCEEDED(hr)){const wchar_t* titles[]={L"New note",L"Notes list",L"Settings",L"Show all notes",L"Hide all notes"};const wchar_t* args[]={L"--new",L"--notes",L"--settings",L"--show-all",L"--hide-all"};for(int i=0;i<5&&SUCCEEDED(hr);i++){IShellLinkW* link=nullptr;hr=CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link));if(FAILED(hr))break;hr=link->SetPath(exe);if(SUCCEEDED(hr))hr=link->SetArguments(args[i]);if(SUCCEEDED(hr))hr=link->SetIconLocation(exe,0);IPropertyStore* props=nullptr;if(SUCCEEDED(hr))hr=link->QueryInterface(IID_PPV_ARGS(&props));if(SUCCEEDED(hr)){PROPVARIANT pv;hr=InitPropVariantFromString(titles[i],&pv);if(SUCCEEDED(hr)){hr=props->SetValue(PKEY_Title,pv);PropVariantClear(&pv);if(SUCCEEDED(hr))hr=props->Commit();}props->Release();}if(SUCCEEDED(hr))hr=collection->AddObject(link);link->Release();}IObjectArray* arr=nullptr;if(SUCCEEDED(hr))hr=collection->QueryInterface(IID_PPV_ARGS(&arr));if(SUCCEEDED(hr)){hr=dest->AddUserTasks(arr);arr->Release();}collection->Release();}if(SUCCEEDED(hr))hr=dest->CommitList();else dest->AbortList();}dest->Release();return hr;}
// Taskbar actions are static. Skip shell COM work on repeat launches only after
// CommitList succeeds. Volatile HKCU state expires when the user hive unloads.
template<class Publish>
static HRESULT refreshJumpTasks(HKEY key,const std::wstring& identity,Publish publish){
 constexpr auto name=L"CommittedTasks";
 if(key){
  wchar_t saved[1024]{};DWORD bytes=sizeof(saved);
  if(!identity.empty()&&RegGetValueW(key,nullptr,name,RRF_RT_REG_SZ,nullptr,saved,&bytes)==ERROR_SUCCESS
     &&bytes==(identity.size()+1)*sizeof(wchar_t)&&identity==saved)return S_FALSE;
  // A partial replacement must not leave a previous installation marked current.
  RegDeleteValueW(key,name);
 }
 HRESULT hr=publish();
 if(hr==S_OK&&key&&!identity.empty())
  RegSetValueExW(key,name,0,REG_SZ,reinterpret_cast<const BYTE*>(identity.c_str()),DWORD((identity.size()+1)*sizeof(wchar_t)));
 return hr;
}
static void maintainJumpTasks(){
 wchar_t exe[32768];
 DWORD length=GetModuleFileNameW(nullptr,exe,32768);
 if(!length||length>=32768)return;
 WIN32_FILE_ATTRIBUTE_DATA info{};
 std::wstring identity;
 if(length<900&&GetFileAttributesExW(exe,GetFileExInfoStandard,&info)){
  identity=std::wstring(L"tasks-v1|")+exe+L"|"+std::to_wstring(info.ftLastWriteTime.dwHighDateTime)
   +L"|"+std::to_wstring(info.ftLastWriteTime.dwLowDateTime)+L"|"+std::to_wstring(info.nFileSizeLow);
 }
 HKEY key=nullptr;
 if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\KapoySticky\\ShellSession",0,nullptr,REG_OPTION_VOLATILE,
    KEY_QUERY_VALUE|KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)key=nullptr;
 refreshJumpTasks(key,identity,[&]()->HRESULT{
  auto result=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
  if(FAILED(result))return result;
  result=jumpList(exe);CoUninitialize();return result;
 });
 if(key)RegCloseKey(key);
}
static void testJumpTasks(){
 auto path=std::wstring(L"Software\\KapoyStickyJumpTest-")+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
 HKEY key=nullptr;
 if(RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,REG_OPTION_VOLATILE,KEY_QUERY_VALUE|KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)
  throw std::runtime_error("Taskbar test registry");
 int calls=0;
 auto publish=[&]()->HRESULT{++calls;return S_OK;};
 bool ok=refreshJumpTasks(key,L"A",publish)==S_OK&&refreshJumpTasks(key,L"A",publish)==S_FALSE&&calls==1
  &&refreshJumpTasks(key,L"B",[]()->HRESULT{return E_FAIL;})==E_FAIL
  &&refreshJumpTasks(key,L"A",publish)==S_OK&&refreshJumpTasks(key,L"B",publish)==S_OK
  &&refreshJumpTasks(key,L"B",publish)==S_FALSE&&calls==3
  &&refreshJumpTasks(nullptr,L"B",publish)==S_OK&&calls==4
  &&refreshJumpTasks(key,L"",publish)==S_OK&&refreshJumpTasks(key,L"",publish)==S_OK&&calls==6;
 RegCloseKey(key);RegDeleteKeyW(HKEY_CURRENT_USER,path.c_str());
 if(!ok)throw std::runtime_error("Taskbar refresh retry and reuse");
}
static void restoreStartup(){auto indices=startupNotes(store->notes);if(store->notes.empty()){newWindow();return;}for(auto i:indices)showNote(i,false);}
static HWND optionWindow=nullptr,optionOwner=nullptr;
static int optionPage=0,optionHover=-1;
static bool copyPlain(const std::wstring& text,HWND owner){auto bytes=(text.size()+1)*sizeof(wchar_t);HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,bytes);if(!data)return false;auto ptr=GlobalLock(data);if(!ptr){GlobalFree(data);return false;}memcpy(ptr,text.c_str(),bytes);GlobalUnlock(data);if(!OpenClipboard(owner)){GlobalFree(data);return false;}EmptyClipboard();bool ok=SetClipboardData(CF_UNICODETEXT,data)!=nullptr;CloseClipboard();if(!ok)GlobalFree(data);return ok;}
static std::wstring noteText(Editor& e){if(!e.checklist)return getText(e.edit);std::wstring text;auto& n=store->notes[e.index];if(n.contains("Tasks")&&n["Tasks"].is_array())for(auto& t:n["Tasks"])text+=(flag(t,"Done")?L"☑ ":L"☐ ")+wide(str(t,"Text"))+L"\r\n";return text;}
static std::wstring firstNoteTitle(const std::wstring& value){
 auto start=value.find_first_not_of(L" \t\r\n");if(start==std::wstring::npos)return {};
 auto end=value.find_first_of(L"\r\n",start);auto title=value.substr(start,end==std::wstring::npos?end:end-start);
 while(!title.empty()&&iswspace(title.back()))title.pop_back();
 if(title.size()>80){title.resize(80);if(!title.empty()&&title.back()>=0xd800&&title.back()<=0xdbff)title.pop_back();}
 return title;
}
static size_t noteWordCount(const std::wstring& value){size_t words=0;bool inWord=false;for(auto ch:value){if(iswspace(ch))inWord=false;else if(!inWord){++words;inWord=true;}}return words;}
static void updateLiveStats(Editor& e){std::wstring next;if(flag(store->notes[e.index],"LiveStats")){auto content=noteText(e);next=std::to_wstring(noteWordCount(content))+L" words · "+std::to_wstring(content.size())+L" chars";}if(next!=e.liveStats){e.liveStats=std::move(next);RECT r{};GetClientRect(e.w,&r);RECT dirty{0,std::max(0L,r.bottom-e.px((e.checklist?96:58)+footerDelta(e))),r.right,std::max(0L,r.bottom-e.px((e.checklist?78:40)+footerDelta(e)))};InvalidateRect(e.w,&dirty,FALSE);}}
// Opt-in Markdown-style list prefixes at the start of a paragraph.
static int listPrefix(const std::wstring& prefix){return prefix==L"-"||prefix==L"*"||prefix==L"+"?PFN_BULLET:prefix==L"1."?PFN_ARABIC:0;}
static bool autoListSpace(Editor& e){
 if(e.checklist||e.tucked||noteLocked(e)||!flag(store->notes[e.index],"AutoLists"))return false;
 CHARRANGE sel{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&sel);if(sel.cpMin!=sel.cpMax||sel.cpMin<1)return false;auto line=SendMessageW(e.edit,EM_EXLINEFROMCHAR,0,sel.cpMin);auto start=SendMessageW(e.edit,EM_LINEINDEX,line,0);if(start<0||sel.cpMin-start<1||sel.cpMin-start>2)return false;
 wchar_t prefix[4]{};TEXTRANGEW range{{(LONG)start,sel.cpMin},prefix};SendMessageW(e.edit,EM_GETTEXTRANGE,0,(LPARAM)&range);int kind=listPrefix(prefix);if(!kind)return false;
 if(start>0){wchar_t prior[3]{};TEXTRANGEW previous{{(LONG)start-1,(LONG)start},prior};SendMessageW(e.edit,EM_GETTEXTRANGE,0,(LPARAM)&previous);if(prior[0]!=L'\r'&&prior[0]!=L'\n')return false;}
 PARAFORMAT2 format{};format.cbSize=sizeof(format);SendMessageW(e.edit,EM_GETPARAFORMAT,0,(LPARAM)&format);if(format.wNumbering)return false;
 CHARRANGE prefixRange{(LONG)start,sel.cpMin};SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&prefixRange);SendMessageW(e.edit,EM_REPLACESEL,TRUE,(LPARAM)L"");format={};format.cbSize=sizeof(format);format.dwMask=PFM_NUMBERING|PFM_NUMBERINGSTART|PFM_NUMBERINGSTYLE|PFM_NUMBERINGTAB;format.wNumbering=(WORD)kind;format.wNumberingStart=1;format.wNumberingStyle=PFNS_PERIOD;format.wNumberingTab=360;SendMessageW(e.edit,EM_SETPARAFORMAT,0,(LPARAM)&format);e.modified=true;mark();return true;
}
static bool findInNote(Editor& e,const std::wstring& query){
 if(query.empty()||e.tucked)return false;
 if(e.checklist){auto& n=store->notes[e.index];if(!n.contains("Tasks")||!n["Tasks"].is_array())return false;auto q=query;for(auto& ch:q)ch=towlower(ch);int count=(int)n["Tasks"].size(),start=(int)SendMessageW(e.tasks,LB_GETCURSEL,0,0);for(int k=1;k<=count;k++){int i=(start+k)%count;auto s=wide(str(n["Tasks"][i],"Text"));for(auto& ch:s)ch=towlower(ch);if(s.find(q)!=std::wstring::npos){SendMessageW(e.tasks,LB_SETCURSEL,i,0);updateScroll(e);return true;}}return false;}
 CHARRANGE sel{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&sel);FINDTEXTEXW find{};find.chrg={sel.cpMax,-1};find.lpstrText=query.c_str();if(SendMessageW(e.edit,EM_FINDTEXTEXW,FR_DOWN,(LPARAM)&find)<0){find.chrg={0,sel.cpMax};if(SendMessageW(e.edit,EM_FINDTEXTEXW,FR_DOWN,(LPARAM)&find)<0)return false;}SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&find.chrgText);SendMessageW(e.edit,EM_SCROLLCARET,0,0);return true;
}
static int replaceInNote(Editor& e,const std::wstring& query,const std::wstring& replacement,bool all){
 if(query.empty()||noteLocked(e)||e.checklist||e.tucked)return 0;
 CHARRANGE original{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&original);LONG start=all?0:original.cpMin;int count=0;
 // Rich Edit searches and replaces the actual range, preserving unrelated formatting.
 for(;;){FINDTEXTEXW find{};find.chrg={start,-1};find.lpstrText=query.c_str();if(SendMessageW(e.edit,EM_FINDTEXTEXW,FR_DOWN,(LPARAM)&find)<0){if(!all&&!count&&start>0){start=0;find.chrg={0,original.cpMin};if(SendMessageW(e.edit,EM_FINDTEXTEXW,FR_DOWN,(LPARAM)&find)<0)break;}else break;}
 SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&find.chrgText);SendMessageW(e.edit,EM_REPLACESEL,TRUE,(LPARAM)replacement.c_str());++count;CHARRANGE after{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&after);start=after.cpMax;if(!all||count>=10000)break;}
 if(count){e.modified=true;capture(e);SendMessageW(e.edit,EM_SCROLLCARET,0,0);}else SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&original);return count;
}
static LRESULT CALLBACK noteFindProc(HWND w,UINT m,WPARAM p,LPARAM l){
 auto owner=GetWindow(w,GW_OWNER);auto it=editors.find(owner);
 switch(m){
 case WM_CREATE:{field(w,L"STATIC",L"Find",0,12,10,340,20,1007);field(w,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL|WS_BORDER,12,32,340,30,1001);SendMessageW(GetDlgItem(w,1001),EM_SETLIMITTEXT,512,0);field(w,L"STATIC",L"Replace with (empty removes text)",0,12,68,340,22,1008);field(w,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL|WS_BORDER,12,94,340,30,1005);SendMessageW(GetDlgItem(w,1005),EM_SETLIMITTEXT,4096,0);field(w,L"BUTTON",L"Find next",WS_TABSTOP,12,136,166,34,1002);field(w,L"BUTTON",L"Replace next",WS_TABSTOP,186,136,166,34,1006);field(w,L"BUTTON",L"Replace all",WS_TABSTOP,12,178,166,34,1009);field(w,L"BUTTON",L"Close",WS_TABSTOP,186,178,166,34,1003);field(w,L"STATIC",L"Type a word or phrase.",0,12,222,340,24,1004);if(it!=editors.end()&&(noteLocked(*it->second)||it->second->checklist)){for(int id:{1005,1006,1009})EnableWindow(GetDlgItem(w,id),FALSE);}return 0;}
 case WM_ERASEBKGND:{RECT r{};GetClientRect(w,&r);SetDCBrushColor((HDC)p,CozyUI::rgb(CozyUI::cream));FillRect((HDC)p,&r,(HBRUSH)GetStockObject(DC_BRUSH));return 1;}
 case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{auto bg=CozyUI::rgb(m==WM_CTLCOLOREDIT?CozyUI::white:CozyUI::cream);SetBkColor((HDC)p,bg);SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,bg);return (LRESULT)GetStockObject(DC_BRUSH);}
 case WM_DRAWITEM:CozyUI::paintButton((DRAWITEMSTRUCT*)l,LOWORD(p)==1002);return TRUE;
 case WM_COMMAND:if(LOWORD(p)==1003){DestroyWindow(w);return 0;}if((LOWORD(p)==1006||LOWORD(p)==1009)&&it!=editors.end()){auto& e=*it->second;if(noteLocked(e)||e.checklist){SetWindowTextW(GetDlgItem(w,1004),L"Replace is unavailable for this note.");return 0;}int count=replaceInNote(e,getText(GetDlgItem(w,1001)),getText(GetDlgItem(w,1005)),LOWORD(p)==1009);SetWindowTextW(GetDlgItem(w,1004),(std::to_wstring(count)+L" replacements made.").c_str());return 0;}if(LOWORD(p)==1002&&it!=editors.end()){auto query=getText(GetDlgItem(w,1001));SetWindowTextW(GetDlgItem(w,1004),query.empty()?L"Enter a search phrase.":findInNote(*it->second,query)?L"Match selected in note.":L"No match found.");return 0;}break;
 case WM_CLOSE:DestroyWindow(w);return 0;
 }return DefWindowProcW(w,m,p,l);
}
static void openNoteFind(Editor& e){
 if(e.tucked)return;WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=noteFindProc;wc.lpszClassName=L"KapoySticky.NoteFind";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);
 for(HWND child=GetWindow(e.w,GW_ENABLEDPOPUP);child&&child!=e.w;){wchar_t cls[64]{};GetClassNameW(child,cls,64);if(wcscmp(cls,L"KapoySticky.NoteFind")==0){SetForegroundWindow(child);SetFocus(GetDlgItem(child,1001));return;}break;}
 RECT r{};GetWindowRect(e.w,&r);MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(e.w,MONITOR_DEFAULTTONEAREST),&mi);int x=std::clamp((int)r.left+12,(int)mi.rcWork.left,std::max((int)mi.rcWork.left,(int)mi.rcWork.right-392));int y=std::clamp((int)r.top+38,(int)mi.rcWork.top,std::max((int)mi.rcWork.top,(int)mi.rcWork.bottom-294));
 auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.NoteFind",L"Find and replace",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,x,y,392,294,e.w,nullptr,instance,nullptr);if(w){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(w,20,&on,sizeof(on));ShowWindow(w,SW_SHOW);SetFocus(GetDlgItem(w,1001));}
}
// Reuse the existing note store so templates survive restarts and backups.
static std::vector<std::string> recentCopies;
static void rememberCopied(const json& n){auto id=str(n,"Id");if(id.empty())return;recentCopies.erase(std::remove(recentCopies.begin(),recentCopies.end(),id),recentCopies.end());recentCopies.insert(recentCopies.begin(),id);if(recentCopies.size()>12)recentCopies.resize(12);}
static std::wstring reusableText(const json& n){if(!flag(n,"ChecklistMode")&&!(str(n,"Text").empty()&&n.contains("Tasks")&&n["Tasks"].is_array()&&!n["Tasks"].empty()))return wide(str(n,"Text"));std::wstring out;if(n.contains("Tasks")&&n["Tasks"].is_array())for(const auto& t:n["Tasks"])out+=wide(str(t,"Text"))+L"\r\n";return out;}
static std::wstring menuTitle(const json& n){auto title=wide(str(n,"Title","Untitled"));for(auto& ch:title)if(ch==L'\r'||ch==L'\n'||ch==L'\t')ch=L' ';if(title.size()>48){title.resize(48);if(title.back()>=0xd800&&title.back()<=0xdbff)title.pop_back();title+=L"…";}std::wstring safe;for(auto ch:title){safe+=ch;if(ch==L'&')safe+=ch;}return safe.empty()?L"Untitled":safe;}
static std::vector<size_t> reusableNotes(bool recent){std::vector<size_t> out;if(recent){for(const auto& id:recentCopies)for(size_t i=0;i<store->notes.size();++i)if(available(store->notes[i])&&str(store->notes[i],"Id")==id){out.push_back(i);break;}}else{for(size_t i=0;i<store->notes.size();++i)if(available(store->notes[i])&&flag(store->notes[i],"Template"))out.push_back(i);}return out;}
static bool insertReusable(Editor& e,const std::wstring& value){if(noteLocked(e)||e.checklist||e.tucked||value.empty())return false;SendMessageW(e.edit,EM_REPLACESEL,TRUE,(LPARAM)value.c_str());SetFocus(e.edit);return true;}
// Recognize explicit {{field}} tokens only. Replacements are never recursively expanded.
// Optional inline defaults: {{Field|initial value}}. A field name stays stable across occurrences.
static bool templateToken(const std::wstring& token,std::wstring& name,std::wstring& initial){
 auto split=token.find(L'|');name=token.substr(0,split);initial=split==std::wstring::npos?L"":token.substr(split+1);return !name.empty()&&name.size()<=48&&initial.size()<=4096&&std::all_of(name.begin(),name.end(),[](wchar_t ch){return iswalnum(ch)||ch==L'_'||ch==L' '||ch==L'-';});
}
static std::vector<std::wstring> templateFields(const std::wstring& source){
 std::vector<std::wstring> names;size_t from=0;while(from<source.size()){auto begin=source.find(L"{{",from);if(begin==std::wstring::npos)break;auto end=source.find(L"}}",begin+2);if(end==std::wstring::npos)break;std::wstring name,initial;from=end+2;if(!templateToken(source.substr(begin+2,end-begin-2),name,initial))continue;if(std::find(names.begin(),names.end(),name)==names.end()&&names.size()<16)names.push_back(name);}return names;
}
static std::map<std::wstring,std::wstring> templateDefaults(const std::wstring& source){
 std::map<std::wstring,std::wstring> result;size_t from=0;while(from<source.size()){auto begin=source.find(L"{{",from);if(begin==std::wstring::npos)break;auto end=source.find(L"}}",begin+2);if(end==std::wstring::npos)break;std::wstring name,initial;from=end+2;if(templateToken(source.substr(begin+2,end-begin-2),name,initial)&&!initial.empty()&&result.size()<16)result.emplace(name,initial);}return result;
}
static std::wstring fillTemplate(const std::wstring& source,const std::map<std::wstring,std::wstring>& values){
 std::wstring out;size_t from=0;while(from<source.size()){auto begin=source.find(L"{{",from);if(begin==std::wstring::npos){out+=source.substr(from);break;}auto end=source.find(L"}}",begin+2);if(end==std::wstring::npos){out+=source.substr(from);break;}out+=source.substr(from,begin-from);std::wstring name,initial;auto it=values.end();if(templateToken(source.substr(begin+2,end-begin-2),name,initial))it=values.find(name);out+=it==values.end()?source.substr(begin,end+2-begin):it->second;from=end+2;}return out;
}
// Explicit reserved field names preserve the existing user-entered {{Date}} behavior.
static std::map<std::wstring,std::wstring> automaticTemplateValues(const SYSTEMTIME& now){
 wchar_t date[24]{},time[24]{};swprintf_s(date,L"%04u-%02u-%02u",now.wYear,now.wMonth,now.wDay);swprintf_s(time,L"%02u:%02u",now.wHour,now.wMinute);return {{L"Current Date",date},{L"Current Time",time}};
}
struct TemplateFill{std::wstring source;std::string ownerId,sourceId;std::vector<std::wstring> fields;size_t index=0;std::map<std::wstring,std::wstring> values;bool copy=false;};
static std::map<HWND,std::unique_ptr<TemplateFill>> templateWindows;
static void templateStep(HWND w,TemplateFill& t){auto caption=L"Enter "+t.fields[t.index]+L" ("+std::to_wstring(t.index+1)+L"/"+std::to_wstring(t.fields.size())+L")";SetWindowTextW(GetDlgItem(w,1101),caption.c_str());auto defaults=templateDefaults(t.source);auto initial=defaults.find(t.fields[t.index]);SetWindowTextW(GetDlgItem(w,1102),initial==defaults.end()?L"":initial->second.c_str());SendMessageW(GetDlgItem(w,1102),EM_SETSEL,0,-1);SetWindowTextW(GetDlgItem(w,1103),t.index+1==t.fields.size()?(t.copy?L"Copy text":L"Insert text"):L"Next");SetFocus(GetDlgItem(w,1102));}
static LRESULT CALLBACK templateFillProc(HWND w,UINT m,WPARAM p,LPARAM l){
 switch(m){
 case WM_NCCREATE:{auto cs=(CREATESTRUCTW*)l;templateWindows.emplace(w,std::unique_ptr<TemplateFill>((TemplateFill*)cs->lpCreateParams));return TRUE;}
 case WM_CREATE:{field(w,L"STATIC",L"",0,12,14,344,28,1101);field(w,L"EDIT",L"",WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,12,48,344,30,1102);SendMessageW(GetDlgItem(w,1102),EM_SETLIMITTEXT,4096,0);field(w,L"BUTTON",L"Next",WS_TABSTOP,12,92,166,34,1103);field(w,L"BUTTON",L"Cancel",WS_TABSTOP,190,92,166,34,1104);templateStep(w,*templateWindows.at(w));return 0;}
 case WM_ERASEBKGND:{RECT r{};GetClientRect(w,&r);SetDCBrushColor((HDC)p,CozyUI::rgb(CozyUI::cream));FillRect((HDC)p,&r,(HBRUSH)GetStockObject(DC_BRUSH));return 1;}
 case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{auto bg=CozyUI::rgb(m==WM_CTLCOLOREDIT?CozyUI::white:CozyUI::cream);SetBkColor((HDC)p,bg);SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,bg);return (LRESULT)GetStockObject(DC_BRUSH);}
 case WM_DRAWITEM:CozyUI::paintButton((DRAWITEMSTRUCT*)l,LOWORD(p)==1103);return TRUE;
 case WM_COMMAND:if(LOWORD(p)==1104){DestroyWindow(w);return 0;}if(LOWORD(p)==1103){auto it=templateWindows.find(w);if(it==templateWindows.end())return 0;auto& t=*it->second;t.values[t.fields[t.index]]=getText(GetDlgItem(w,1102));if(++t.index<t.fields.size()){templateStep(w,t);return 0;}auto result=fillTemplate(t.source,t.values);auto owner=GetWindow(w,GW_OWNER);auto ownerId=t.ownerId,sourceId=t.sourceId;bool copy=t.copy;DestroyWindow(w);auto ed=editors.find(owner);if(ed==editors.end()||str(store->notes[ed->second->index],"Id")!=ownerId)return 0;if(copy){if(copyPlain(result,owner))for(const auto& n:store->notes)if(str(n,"Id")==sourceId){rememberCopied(n);break;}}else if(!insertReusable(*ed->second,result))showUpdateDialog(L"Template not inserted",L"Unlock and expand the text note before inserting a template.");return 0;}break;
 case WM_CLOSE:DestroyWindow(w);return 0;
 case WM_NCDESTROY:templateWindows.erase(w);break;
 }return DefWindowProcW(w,m,p,l);
}
static void openTemplateFill(Editor& e,const std::wstring& source,const std::string& sourceId,bool copy){
 SYSTEMTIME now{};GetLocalTime(&now);auto values=automaticTemplateValues(now);auto fields=templateFields(source);fields.erase(std::remove_if(fields.begin(),fields.end(),[&](const std::wstring& field){return values.count(field)!=0;}),fields.end());if(fields.empty()){auto result=fillTemplate(source,values);if(copy){if(copyPlain(result,e.w))for(const auto& n:store->notes)if(str(n,"Id")==sourceId){rememberCopied(n);break;}}else insertReusable(e,result);return;}for(auto& entry:templateWindows)if(GetWindow(entry.first,GW_OWNER)==e.w){SetForegroundWindow(entry.first);return;}
 WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=templateFillProc;wc.lpszClassName=L"KapoySticky.TemplateFill";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);
 auto t=new TemplateFill{source,str(store->notes[e.index],"Id"),sourceId,std::move(fields),0,std::move(values),copy};auto pos=centeredPopup(392,178,e.w);auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.TemplateFill",L"Fill template fields",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,pos.x,pos.y,392,178,e.w,nullptr,instance,t);if(w){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(w,20,&on,sizeof(on));ShowWindow(w,SW_SHOW);SetFocus(GetDlgItem(w,1102));}
}
// Template catalog uses existing note IDs and metadata, not a second copy of note content.
static void touchTemplate(json& n){FILETIME ft{};GetSystemTimeAsFileTime(&ft);ULARGE_INTEGER stamp{};stamp.LowPart=ft.dwLowDateTime;stamp.HighPart=ft.dwHighDateTime;n["TemplateUsedAt"]=static_cast<long long>(stamp.QuadPart);mark();}
static std::wstring lowerText(std::wstring value){for(auto& ch:value)ch=towlower(ch);return value;}
static bool templateMatches(const json& n,const std::wstring& query){return available(n)&&flag(n,"Template")&&(query.empty()||lowerText(wide(str(n,"Title")+" "+str(n,"Category")+" "+str(n,"Text"))).find(query)!=std::wstring::npos);}
// Template collections intentionally export reusable text and metadata only, never unrelated notes or layout history.
static json templateCollectionItem(const json& n){return {{"Title",str(n,"Title","Untitled")},{"Text",utf8(reusableText(n))},{"Category",str(n,"Category")},{"TemplateFavorite",flag(n,"TemplateFavorite")}};}
static json importTemplateCollection(const json& document){
 if(!document.is_object()||str(document,"Format")!="KapoySticky.TemplateCollection"||num(document,"Version",0)!=1||!document.contains("Templates")||!document["Templates"].is_array()||document["Templates"].size()>2000)throw std::runtime_error("Invalid collection");
 json result=json::array();for(const auto& item:document["Templates"]){if(!item.is_object()||!item.contains("Text")||!item["Text"].is_string())throw std::runtime_error("Invalid template");auto text=str(item,"Text"),title=str(item,"Title","Untitled"),category=str(item,"Category");if(text.size()>1048576||title.size()>1024||category.size()>256)throw std::runtime_error("Template too large");wide(text);wide(title);wide(category);auto n=newNote();n["Text"]=text;n["Title"]=title;n["Category"]=category;n["Template"]=true;n["TemplateFavorite"]=flag(item,"TemplateFavorite");n["Hidden"]=true;result.push_back(std::move(n));}return result;
}
static void templateCollectionFile(HWND owner,bool exporting){
 if(!store||loadingStore||loadError)return;try{
 wchar_t filename[32768]=L"Kapoy-templates.json";OPENFILENAMEW of{sizeof(of)};of.hwndOwner=owner;of.lpstrFile=filename;of.nMaxFile=32768;of.lpstrFilter=L"Kapoy template collection (*.json)\0*.json\0\0";of.lpstrDefExt=L"json";of.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|(exporting?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
 if(!(exporting?GetSaveFileNameW(&of):GetOpenFileNameW(&of)))return;fs::path destination(filename);
 if(exporting){for(auto& [hw,e]:editors)if(flag(store->notes[e->index],"Template"))capture(*e);json items=json::array();for(const auto& n:store->notes)if(available(n)&&flag(n,"Template"))items.push_back(templateCollectionItem(n));auto data=json{{"Format","KapoySticky.TemplateCollection"},{"Version",1},{"Templates",items}}.dump(2);if(items.size()>2000||data.size()>32*1024*1024)throw std::runtime_error("Collection too large");auto canonical=fs::weakly_canonical(destination),root=fs::weakly_canonical(store->path.parent_path());auto rel=canonical.lexically_relative(root);if(canonical==root||(!rel.empty()&&*rel.begin()!=L".."))throw std::runtime_error("Protected data directory");auto tmp=destination;tmp+=L".tmp-"+wide(newId());try{std::ofstream out(tmp,std::ios::binary);out.write(data.data(),data.size());out.close();if(!out||!MoveFileExW(tmp.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Export failed");}catch(...){std::error_code ec;fs::remove(tmp,ec);throw;}MessageBoxW(owner,L"Template collection exported.",L"Kapoy Sticky",MB_OK|MB_ICONINFORMATION);}
 else{if(fs::file_size(destination)>32*1024*1024)throw std::runtime_error("Collection too large");std::ifstream input(destination,std::ios::binary);auto imported=importTemplateCollection(json::parse(input));auto prompt=L"Import "+std::to_wstring(imported.size())+L" templates as new hidden notes? Existing notes and templates will remain unchanged.";if(MessageBoxW(owner,prompt.c_str(),L"Import templates",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;if(!finalSave())throw std::runtime_error("Save failed");auto combined=store->notes;for(auto& n:imported)combined.push_back(std::move(n));store->notes.swap(combined);mark();refreshList();}
 }catch(...){MessageBoxW(owner,L"Template collection operation failed. Check the file format, size and permissions. Existing notes were not replaced.",L"Kapoy Sticky",MB_OK|MB_ICONERROR);}
}
struct TemplateCatalog{std::string ownerId;std::vector<std::string> ids;};
static std::map<HWND,TemplateCatalog> catalogs;
static size_t catalogIndex(const std::string& id){for(size_t i=0;i<store->notes.size();i++)if(str(store->notes[i],"Id")==id)return i;return store->notes.size();}
static void refreshCatalog(HWND w){
 auto it=catalogs.find(w);if(it==catalogs.end())return;auto& cat=it->second;auto list=GetDlgItem(w,1202);SendMessageW(list,LB_RESETCONTENT,0,0);cat.ids.clear();auto query=lowerText(getText(GetDlgItem(w,1201)));std::vector<size_t> ids;for(size_t i=0;i<store->notes.size();i++)if(templateMatches(store->notes[i],query))ids.push_back(i);
 bool favorites=SendMessageW(GetDlgItem(w,1206),BM_GETCHECK,0,0)==BST_CHECKED;bool recent=SendMessageW(GetDlgItem(w,1207),BM_GETCHECK,0,0)==BST_CHECKED;
 if(favorites)ids.erase(std::remove_if(ids.begin(),ids.end(),[](size_t i){return !flag(store->notes[i],"TemplateFavorite");}),ids.end());
 if(recent)ids.erase(std::remove_if(ids.begin(),ids.end(),[](size_t i){return reminderNumber(store->notes[i],"TemplateUsedAt")<=0;}),ids.end());
 std::stable_sort(ids.begin(),ids.end(),[&](size_t a,size_t b){auto& x=store->notes[a];auto& y=store->notes[b];if(recent)return reminderNumber(x,"TemplateUsedAt")>reminderNumber(y,"TemplateUsedAt");if(flag(x,"TemplateFavorite")!=flag(y,"TemplateFavorite"))return flag(x,"TemplateFavorite");return lowerText(wide(str(x,"Title")))<lowerText(wide(str(y,"Title")));});
 for(auto i:ids){auto& n=store->notes[i];auto label=(flag(n,"TemplateFavorite")?L"★ ":L"")+wide(str(n,"Title","Untitled"));auto category=wide(str(n,"Category"));if(!category.empty())label+=L" — "+category;auto row=SendMessageW(list,LB_ADDSTRING,0,(LPARAM)label.c_str());if(row!=LB_ERR&&row!=LB_ERRSPACE)cat.ids.push_back(str(n,"Id"));}
 if(!cat.ids.empty())SendMessageW(list,LB_SETCURSEL,0,0);SetWindowTextW(GetDlgItem(w,1208),(std::to_wstring(cat.ids.size())+L" templates").c_str());
}
static LRESULT CALLBACK templateCatalogProc(HWND w,UINT m,WPARAM p,LPARAM l){
 switch(m){
 case WM_CREATE:{auto owner=GetWindow(w,GW_OWNER);auto ed=editors.find(owner);if(ed==editors.end())return -1;catalogs.emplace(w,TemplateCatalog{str(store->notes[ed->second->index],"Id"),{}});field(w,L"EDIT",L"",WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,12,12,396,30,1201);SendMessageW(GetDlgItem(w,1201),EM_SETCUEBANNER,TRUE,(LPARAM)L"Search title, folder or text");auto list=field(w,L"LISTBOX",L"",WS_TABSTOP|WS_BORDER|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,12,86,396,192,1202);(void)list;
 for(int i=0;i<2;i++){auto button=CreateWindowW(L"BUTTON",i?L"Recently used":L"Favorites only",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,12+i*196,48,190,30,w,(HMENU)(INT_PTR)(1206+i),instance,nullptr);SendMessageW(button,WM_SETFONT,(WPARAM)font,TRUE);}field(w,L"BUTTON",L"Insert",WS_TABSTOP,12,288,124,34,1203);field(w,L"BUTTON",L"Copy",WS_TABSTOP,148,288,124,34,1204);field(w,L"BUTTON",L"Favorite / unfavorite",WS_TABSTOP,284,288,124,34,1205);field(w,L"BUTTON",L"Import collection",WS_TABSTOP,12,330,192,34,1209);field(w,L"BUTTON",L"Export collection",WS_TABSTOP,216,330,192,34,1210);field(w,L"STATIC",L"",0,12,374,396,24,1208);refreshCatalog(w);return 0;}
 case WM_ERASEBKGND:{RECT r{};GetClientRect(w,&r);SetDCBrushColor((HDC)p,CozyUI::rgb(CozyUI::cream));FillRect((HDC)p,&r,(HBRUSH)GetStockObject(DC_BRUSH));return 1;}
 case WM_CTLCOLORBTN:case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{auto bg=CozyUI::rgb(m==WM_CTLCOLOREDIT||m==WM_CTLCOLORLISTBOX?CozyUI::white:CozyUI::cream);SetBkColor((HDC)p,bg);SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,bg);return (LRESULT)GetStockObject(DC_BRUSH);}
 case WM_DRAWITEM:CozyUI::paintButton((DRAWITEMSTRUCT*)l,LOWORD(p)==1203);return TRUE;
 case WM_COMMAND:{int id=LOWORD(p);if(id==1201&&HIWORD(p)==EN_CHANGE||id==1206||id==1207){refreshCatalog(w);return 0;}if(id==1209||id==1210){templateCollectionFile(w,id==1210);refreshCatalog(w);return 0;}if(id==1202&&HIWORD(p)==LBN_DBLCLK)id=1203;if(id<1203||id>1205)return 0;auto cat=catalogs.find(w);if(cat==catalogs.end())return 0;auto row=SendMessageW(GetDlgItem(w,1202),LB_GETCURSEL,0,0);if(row<0||size_t(row)>=cat->second.ids.size())return 0;auto i=catalogIndex(cat->second.ids[row]);if(i>=store->notes.size()||!templateMatches(store->notes[i],L"")){refreshCatalog(w);return 0;}if(id==1205){auto& n=store->notes[i];n["TemplateFavorite"]=!flag(n,"TemplateFavorite");mark();refreshCatalog(w);return 0;}auto owner=GetWindow(w,GW_OWNER);auto ed=editors.find(owner);if(ed==editors.end()||str(store->notes[ed->second->index],"Id")!=cat->second.ownerId)return 0;for(auto& entry:editors)if(entry.second->index==i)capture(*entry.second);auto& n=store->notes[i];auto value=reusableText(n);auto sourceId=str(n,"Id");bool copy=id==1204||noteLocked(*ed->second)||ed->second->checklist;touchTemplate(n);DestroyWindow(w);if(!templateFields(value).empty())openTemplateFill(*ed->second,value,sourceId,copy);else if(copy){if(copyPlain(value,owner))rememberCopied(n);}else insertReusable(*ed->second,value);return 0;}
 case WM_CLOSE:DestroyWindow(w);return 0;case WM_NCDESTROY:catalogs.erase(w);break;
 }return DefWindowProcW(w,m,p,l);
}
static void openTemplateCatalog(Editor& e){
 if(e.tucked)return;for(auto& entry:catalogs)if(GetWindow(entry.first,GW_OWNER)==e.w){SetForegroundWindow(entry.first);return;}WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=templateCatalogProc;wc.lpszClassName=L"KapoySticky.TemplateCatalog";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);auto pos=centeredPopup(450,452,e.w);auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.TemplateCatalog",L"Template manager",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,pos.x,pos.y,450,452,e.w,nullptr,instance,nullptr);if(w){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(w,20,&on,sizeof(on));ShowWindow(w,SW_SHOW);SetFocus(GetDlgItem(w,1201));}
}
static void reusableMenu(Editor& e,bool recent){
 auto ids=reusableNotes(recent);if(ids.empty()){showUpdateDialog(recent?L"Recently copied notes":L"Template library",recent?L"Copy a note first to add it to this session's recent list.":L"Right-click a note and choose Save as template. Use {{Customer Name}} or {{Date}} for editable fields, {{Name|Guest}} for a default, and {{Current Date}} / {{Current Time}} for automatic values.");return;}
 HMENU menu=CreatePopupMenu();if(!menu)return;size_t count=std::min<size_t>(ids.size(),100);for(size_t j=0;j<count;j++)AppendMenuW(menu,MF_STRING,100+(UINT_PTR)j,menuTitle(store->notes[ids[j]]).c_str());
 POINT pt{};GetCursorPos(&pt);int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,e.w,nullptr);DestroyMenu(menu);if(cmd<100||size_t(cmd-100)>=count)return;
 auto index=ids[cmd-100];if(index>=store->notes.size())return;for(auto& entry:editors)if(entry.second->index==index)capture(*entry.second);
 auto value=reusableText(store->notes[index]);if(!recent)touchTemplate(store->notes[index]);if(!recent&&!templateFields(value).empty()){openTemplateFill(e,value,str(store->notes[index],"Id"),noteLocked(e)||e.checklist);return;}if(recent||noteLocked(e)||e.checklist){if(copyPlain(value,e.w))rememberCopied(store->notes[index]);}else insertReusable(e,value);
}
// Explicit ;shortcut + Tab expansion. No global hooks or changes to other applications.
static bool validExpansion(const std::wstring& value){return value.size()>=2&&value.size()<=33&&value[0]==L';'&&std::all_of(value.begin()+1,value.end(),[](wchar_t ch){return (ch>=L'a'&&ch<=L'z')||(ch>=L'A'&&ch<=L'Z')||(ch>=L'0'&&ch<=L'9')||ch==L'_'||ch==L'-';});}
static size_t expansionSource(const json& notes,const std::wstring& key){size_t found=notes.size();for(size_t i=0;i<notes.size();i++)if(available(notes[i])&&flag(notes[i],"Template")&&lowerText(wide(str(notes[i],"ExpansionShortcut")))==lowerText(key)){if(found!=notes.size())return notes.size();found=i;}return found;}
static bool expandShortcut(Editor& e){
 if(e.tucked||e.checklist||noteLocked(e))return false;CHARRANGE sel{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&sel);if(sel.cpMin!=sel.cpMax||sel.cpMin<2)return false;
 LONG from=std::max(0L,sel.cpMin-34);wchar_t text[36]{};TEXTRANGEW range{{from,sel.cpMin},text};SendMessageW(e.edit,EM_GETTEXTRANGE,0,(LPARAM)&range);std::wstring tail(text);auto split=tail.find_last_of(L" \t\r\n");auto key=split==std::wstring::npos?tail:tail.substr(split+1);if(!validExpansion(key)||(split==std::wstring::npos&&from>0))return false;auto index=expansionSource(store->notes,key);if(index>=store->notes.size()||index==e.index)return false;
 for(auto& entry:editors)if(entry.second->index==index)capture(*entry.second);auto& source=store->notes[index];auto value=reusableText(source);if(value.empty())return false;CHARRANGE token{sel.cpMin-(LONG)key.size(),sel.cpMin};SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&token);touchTemplate(source);if(!templateFields(value).empty())openTemplateFill(e,value,str(source,"Id"),false);else insertReusable(e,value);return true;
}
static LRESULT CALLBACK expansionProc(HWND w,UINT m,WPARAM p,LPARAM l){
 auto ed=editors.find(GetWindow(w,GW_OWNER));switch(m){
 case WM_CREATE:if(ed==editors.end())return -1;field(w,L"STATIC",L"Type ;shortcut then Tab in another note.",0,12,12,340,24,1301);field(w,L"EDIT",wide(str(store->notes[ed->second->index],"ExpansionShortcut")).c_str(),WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,12,42,340,30,1302);SendMessageW(GetDlgItem(w,1302),EM_SETLIMITTEXT,33,0);field(w,L"BUTTON",L"Save",WS_TABSTOP,12,84,166,34,1303);field(w,L"BUTTON",L"Cancel",WS_TABSTOP,186,84,166,34,1304);field(w,L"STATIC",L"Leave blank to remove the shortcut.",0,12,128,340,24,1305);return 0;
 case WM_ERASEBKGND:{RECT r{};GetClientRect(w,&r);SetDCBrushColor((HDC)p,CozyUI::rgb(CozyUI::cream));FillRect((HDC)p,&r,(HBRUSH)GetStockObject(DC_BRUSH));return 1;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:{auto bg=CozyUI::rgb(m==WM_CTLCOLOREDIT?CozyUI::white:CozyUI::cream);SetBkColor((HDC)p,bg);SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,bg);return (LRESULT)GetStockObject(DC_BRUSH);}
 case WM_DRAWITEM:CozyUI::paintButton((DRAWITEMSTRUCT*)l,LOWORD(p)==1303);return TRUE;
 case WM_COMMAND:if(LOWORD(p)==1304){DestroyWindow(w);return 0;}if(LOWORD(p)==1303&&ed!=editors.end()){auto key=lowerText(getText(GetDlgItem(w,1302)));if(!key.empty()&&!validExpansion(key)){SetWindowTextW(GetDlgItem(w,1305),L"Use ; followed by letters, digits, _ or -.");return 0;}for(size_t i=0;i<store->notes.size();i++)if(!key.empty()&&i!=ed->second->index&&available(store->notes[i])&&flag(store->notes[i],"Template")&&lowerText(wide(str(store->notes[i],"ExpansionShortcut")))==key){SetWindowTextW(GetDlgItem(w,1305),L"That shortcut is already assigned.");return 0;}auto& n=store->notes[ed->second->index];if(key.empty())n.erase("ExpansionShortcut");else{n["Template"]=true;n["ExpansionShortcut"]=utf8(key);}mark();DestroyWindow(w);return 0;}break;
 case WM_CLOSE:DestroyWindow(w);return 0;}return DefWindowProcW(w,m,p,l);
}
static void openExpansion(Editor& e){WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=expansionProc;wc.lpszClassName=L"KapoySticky.Expansion";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);auto pos=centeredPopup(392,202,e.w);auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.Expansion",L"Text expansion shortcut",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,pos.x,pos.y,392,202,e.w,nullptr,instance,nullptr);if(w){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(w,20,&on,sizeof(on));ShowWindow(w,SW_SHOW);SetFocus(GetDlgItem(w,1302));SendMessageW(GetDlgItem(w,1302),EM_SETSEL,0,-1);}}
// History browser owns a bounded immutable snapshot, and restores by note ID, not stale indices.
struct HistoryView{std::string ownerId;json revisions=json::array();std::vector<size_t> rows;};
static std::map<HWND,HistoryView> historyViews;
static std::wstring revisionLabel(const json& entry,size_t ordinal){
 auto label=L"Revision "+std::to_wstring(ordinal+1);if(entry.contains("At")&&entry["At"].is_number_unsigned()){ULARGE_INTEGER stamp{};stamp.QuadPart=entry["At"].get<unsigned long long>();FILETIME utc{stamp.LowPart,stamp.HighPart},local{};SYSTEMTIME when{};if(FileTimeToLocalFileTime(&utc,&local)&&FileTimeToSystemTime(&local,&when)){wchar_t time[40]{};swprintf_s(time,L"%04u-%02u-%02u %02u:%02u",when.wYear,when.wMonth,when.wDay,when.wHour,when.wMinute);label=time;}}else if(entry.contains("At")&&entry["At"].is_number_integer()){auto stampValue=entry["At"].get<long long>();if(stampValue>0){auto copy=entry;copy["At"]=(unsigned long long)stampValue;return revisionLabel(copy,ordinal);}}return label;
}
static std::wstring revisionText(const json& n){return wide(str(n,"Title","Untitled"))+L"\r\n\r\n"+reusableText(n);}
static bool revisionMatches(const json& entry,const std::wstring& query){return entry.is_object()&&entry.contains("Content")&&entry["Content"].is_object()&&(query.empty()||lowerText(revisionText(entry["Content"])).find(lowerText(query))!=std::wstring::npos);}
static json revisionCopy(const json& n,const json& content){
 auto restored=n;for(const char* key:{"Title","Text","RichText","NativeRichText","Tasks","ChecklistMode","OriginalRichText","LastFallbackRichText"}){restored.erase(key);if(content.contains(key))restored[key]=content[key];}restored["Id"]=newId();restored["Title"]=str(restored,"Title","Untitled")+" (restored revision)";for(const char* key:{"Hidden","Locked","Template","Archived","Trashed","ReminderPending","Pinned","TemplateFavorite"})restored[key]=false;for(const char* key:{"ReminderDue","ReminderRepeat","ReminderSnooze"})restored[key]=0;for(const char* key:{"VersionHistory","ExpansionShortcut","TemplateUsedAt"})restored.erase(key);return restored;
}
static void showRevision(HWND w){auto it=historyViews.find(w);if(it==historyViews.end())return;auto& view=it->second;auto row=SendMessageW(GetDlgItem(w,1502),LB_GETCURSEL,0,0);bool valid=row>=0&&size_t(row)<view.rows.size();EnableWindow(GetDlgItem(w,1505),valid);if(!valid){SetWindowTextW(GetDlgItem(w,1503),L"No matching revision.");return;}auto text=revisionText(view.revisions[view.rows[row]]["Content"]);SetWindowTextW(GetDlgItem(w,1503),text.c_str());auto index=catalogIndex(view.ownerId);if(index<store->notes.size()){for(auto& [hw,ed]:editors)if(ed->index==index)capture(*ed);SetWindowTextW(GetDlgItem(w,1504),revisionText(store->notes[index]).c_str());}}
static void filterHistory(HWND w){auto it=historyViews.find(w);if(it==historyViews.end())return;auto& v=it->second;auto list=GetDlgItem(w,1502);if(!list)return;SendMessageW(list,LB_RESETCONTENT,0,0);v.rows.clear();auto q=getText(GetDlgItem(w,1501));for(size_t k=0;k<v.revisions.size();k++){auto i=v.revisions.size()-1-k;if(!revisionMatches(v.revisions[i],q))continue;auto name=revisionLabel(v.revisions[i],k)+L" — "+wide(str(v.revisions[i]["Content"],"Title","Untitled"));auto row=SendMessageW(list,LB_ADDSTRING,0,(LPARAM)name.c_str());if(row!=LB_ERR&&row!=LB_ERRSPACE)v.rows.push_back(i);}if(!v.rows.empty())SendMessageW(list,LB_SETCURSEL,0,0);showRevision(w);}
static LRESULT CALLBACK historyProc(HWND w,UINT m,WPARAM p,LPARAM l){switch(m){
 case WM_CREATE:{auto owner=editors.find(GetWindow(w,GW_OWNER));if(owner==editors.end())return -1;auto& n=store->notes[owner->second->index];historyViews.emplace(w,HistoryView{str(n,"Id"),n["VersionHistory"],{}});field(w,L"EDIT",L"",WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,12,12,622,30,1501);SendMessageW(GetDlgItem(w,1501),EM_SETCUEBANNER,TRUE,(LPARAM)L"Search revision title or content");field(w,L"LISTBOX",L"",WS_TABSTOP|WS_BORDER|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,12,52,622,96,1502);field(w,L"STATIC",L"Previous revision",0,12,158,304,24,1507);field(w,L"STATIC",L"Current note",0,330,158,304,24,1508);field(w,L"EDIT",L"",WS_TABSTOP|WS_BORDER|WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY,12,188,304,218,1503);field(w,L"EDIT",L"",WS_TABSTOP|WS_BORDER|WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_READONLY,330,188,304,218,1504);field(w,L"BUTTON",L"Restore revision as copy",WS_TABSTOP,12,418,304,36,1505);field(w,L"BUTTON",L"Close",WS_TABSTOP,330,418,304,36,1506);filterHistory(w);return 0;}
 case WM_ERASEBKGND:{RECT r{};GetClientRect(w,&r);SetDCBrushColor((HDC)p,CozyUI::rgb(CozyUI::cream));FillRect((HDC)p,&r,(HBRUSH)GetStockObject(DC_BRUSH));return 1;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{auto bg=CozyUI::rgb(CozyUI::white);SetBkColor((HDC)p,bg);SetTextColor((HDC)p,CozyUI::rgb(CozyUI::ink));SetDCBrushColor((HDC)p,bg);return (LRESULT)GetStockObject(DC_BRUSH);}
 case WM_DRAWITEM:CozyUI::paintButton((DRAWITEMSTRUCT*)l,LOWORD(p)==1505);return TRUE;
 case WM_COMMAND:{int id=LOWORD(p);if(id==1501&&HIWORD(p)==EN_CHANGE){filterHistory(w);return 0;}if(id==1502&&HIWORD(p)==LBN_SELCHANGE){showRevision(w);return 0;}if(id==1506){DestroyWindow(w);return 0;}if(id==1505){auto it=historyViews.find(w);if(it==historyViews.end())return 0;auto row=SendMessageW(GetDlgItem(w,1502),LB_GETCURSEL,0,0);if(row<0||size_t(row)>=it->second.rows.size())return 0;auto index=catalogIndex(it->second.ownerId);if(index>=store->notes.size())return 0;auto restored=revisionCopy(store->notes[index],it->second.revisions[it->second.rows[row]]["Content"]);DestroyWindow(w);createWindow(std::move(restored));return 0;}break;}
 case WM_CLOSE:DestroyWindow(w);return 0;case WM_NCDESTROY:historyViews.erase(w);break;
 }return DefWindowProcW(w,m,p,l);}
static void noteHistory(Editor& e){capture(e);auto& n=store->notes[e.index];if(!n.contains("VersionHistory")||!n["VersionHistory"].is_array()||n["VersionHistory"].empty()){showUpdateDialog(L"Note history",L"No saved revisions yet.");return;}for(auto& entry:historyViews)if(GetWindow(entry.first,GW_OWNER)==e.w){SetForegroundWindow(entry.first);return;}WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=historyProc;wc.lpszClassName=L"KapoySticky.History";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassW(&wc);auto pos=centeredPopup(684,506,e.w);auto w=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.History",L"Note revision history",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,pos.x,pos.y,684,506,e.w,nullptr,instance,nullptr);if(w){BOOL on=CozyUI::darkTheme;DwmSetWindowAttribute(w,20,&on,sizeof(on));ShowWindow(w,SW_SHOW);SetFocus(GetDlgItem(w,1501));}}
static void updateNoteRegion(Editor& e){RECT z{};GetClientRect(e.w,&z);int radius=e.px(std::clamp(num(store->notes[e.index],"CornerRadius",12),0,20));if(z.right<=0||z.bottom<=0||(e.regionWidth==z.right&&e.regionHeight==z.bottom&&e.regionRadius==radius))return;e.regionWidth=z.right;e.regionHeight=z.bottom;e.regionRadius=radius;if(radius==0){SetWindowRgn(e.w,nullptr,TRUE);return;}auto region=CreateRoundRectRgn(0,0,z.right+1,z.bottom+1,radius*2,radius*2);if(region&&!SetWindowRgn(e.w,region,TRUE))DeleteObject(region);}
// Manual spelling review uses the installed Windows spelling provider. No automatic edits.
static void spellingReview(Editor& e){
 auto value=noteText(e);if(value.empty()){MessageBoxW(e.w,L"This note has no text to check.",L"Spelling review",MB_OK|MB_ICONINFORMATION);return;}
 if(value.size()>4000){value.resize(4000);if(value.back()>=0xd800&&value.back()<=0xdbff)value.pop_back();}
 using Microsoft::WRL::ComPtr;ComPtr<ISpellCheckerFactory> factory;ComPtr<ISpellChecker> checker;ComPtr<IEnumSpellingError> errors;
 wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};if(!GetUserDefaultLocaleName(locale,LOCALE_NAME_MAX_LENGTH))wcscpy_s(locale,L"en-US");
 HRESULT hr=CoCreateInstance(__uuidof(SpellCheckerFactory),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.GetAddressOf()));if(SUCCEEDED(hr)){hr=factory->CreateSpellChecker(locale,checker.GetAddressOf());if(FAILED(hr))hr=factory->CreateSpellChecker(L"en-US",checker.ReleaseAndGetAddressOf());}
 if(FAILED(hr)||!checker||FAILED(checker->Check(value.c_str(),errors.GetAddressOf()))||!errors){MessageBoxW(e.w,L"A compatible Windows spelling dictionary is unavailable. Install a language pack in Windows Settings to enable spelling review.",L"Spelling review",MB_OK|MB_ICONINFORMATION);return;}
 std::wstring report;int count=0;bool failed=false;for(int k=0;k<8;k++){ComPtr<ISpellingError> issue;auto next=errors->Next(issue.GetAddressOf());if(next==S_FALSE)break;if(FAILED(next)||!issue){failed=true;break;}ULONG start=0,length=0;if(FAILED(issue->get_StartIndex(&start))||FAILED(issue->get_Length(&length))||start>=value.size()||length>value.size()-start||!length)continue;auto word=value.substr(start,std::min<ULONG>(length,80));report+=L"• "+word;ComPtr<IEnumString> suggestions;if(SUCCEEDED(checker->Suggest(word.c_str(),suggestions.GetAddressOf()))&&suggestions){std::wstring choices;for(int i=0;i<3;i++){LPOLESTR item=nullptr;ULONG got=0;auto result=suggestions->Next(1,&item,&got);if(result==S_OK&&got&&item){if(!choices.empty())choices+=L", ";choices+=item;CoTaskMemFree(item);}else{if(item)CoTaskMemFree(item);break;}}if(!choices.empty())report+=L" → "+choices;}report+=L"\r\n";++count;}
 if(report.empty())report=failed?L"Spelling review could not be completed.":L"No potential spelling errors found in the checked text.";else if(count==8)report+=L"\r\nShowing up to eight potential issues.";if(value.size()>=4000)report+=L"\r\nReview limited to the first 4,000 characters.";report+=L"\r\n\r\nNo changes have been made to your note.";MessageBoxW(e.w,report.c_str(),L"Spelling review",MB_OK|MB_ICONINFORMATION);
}
static void noteTools(Editor& e){
 HMENU menu=CreatePopupMenu();if(!menu)return;AppendMenuW(menu,MF_STRING,1,L"Find in note (Ctrl+F)");AppendMenuW(menu,MF_STRING|(noteLocked(e)?MF_GRAYED:0),2,L"Use first line as title");AppendMenuW(menu,MF_STRING,3,L"Word and character count");AppendMenuW(menu,MF_STRING,17,L"Review spelling (Windows dictionary)");AppendMenuW(menu,MF_STRING|(flag(store->notes[e.index],"LiveStats")?MF_CHECKED:0),14,L"Show live word / character count");AppendMenuW(menu,MF_STRING,6,L"Fit note height to content");AppendMenuW(menu,MF_STRING|(flag(store->notes[e.index],"AutoLists")?MF_CHECKED:0),15,L"Automatic Markdown list prefixes");AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,7,flag(store->notes[e.index],"Template")?L"Remove from templates":L"Save as template");AppendMenuW(menu,MF_STRING,8,L"Template library — insert or copy");AppendMenuW(menu,MF_STRING,13,L"Template manager (Ctrl+Shift+T)");AppendMenuW(menu,MF_STRING,16,L"Set text expansion shortcut...");HMENU personal=CreatePopupMenu();if(personal){auto& n=store->notes[e.index];AppendMenuW(personal,MF_STRING|(flag(n,"GradientHeader")?MF_CHECKED:0),70,L"Gradient header");AppendMenuW(personal,MF_STRING|(flag(n,"GradientBody")?MF_CHECKED:0),81,e.checklist?L"Gradient body (checklists)":L"Gradient body while reading");AppendMenuW(personal,MF_STRING|(flag(n,"ShowCompanion",companionVisible)?MF_CHECKED:0),71,L"Show companion");for(int i=0;i<3;i++){const int sizes[]={24,36,48};AppendMenuW(personal,MF_STRING|(num(n,"CompanionSize",companionSize)==sizes[i]?MF_CHECKED:0),72+i,(L"Companion size: "+std::to_wstring(sizes[i])).c_str());}for(int i=0;i<4;i++){const int radii[]={0,8,12,20};AppendMenuW(personal,MF_STRING|(num(n,"CornerRadius",12)==radii[i]?MF_CHECKED:0),75+i,(L"Corner radius: "+std::to_wstring(radii[i])).c_str());}AppendMenuW(personal,MF_STRING|(flag(n,"ThemedTextScroll")?MF_CHECKED:0),80,L"Note-colored text scrollbar (optional)");AppendMenuW(personal,MF_STRING,79,L"Reset note appearance overrides");HMENU dimensions=CreatePopupMenu();if(dimensions){const int headers[]={68,79,96},footers[]={26,30,40};for(int i=0;i<3;i++)AppendMenuW(dimensions,MF_STRING|(headerHeight(n)==headers[i]?MF_CHECKED:0),110+i,(L"Header height: "+std::to_wstring(headers[i])).c_str());AppendMenuW(dimensions,MF_SEPARATOR,0,nullptr);for(int i=0;i<3;i++)AppendMenuW(dimensions,MF_STRING|(toolbarHeight(n)==footers[i]?MF_CHECKED:0),113+i,(L"Toolbar height: "+std::to_wstring(footers[i])).c_str());AppendMenuW(personal,MF_POPUP,(UINT_PTR)dimensions,L"Header and toolbar size");}AppendMenuW(menu,MF_POPUP,(UINT_PTR)personal,L"Personalize this note");}AppendMenuW(menu,MF_STRING,9,L"Recently copied notes");AppendMenuW(menu,MF_STRING,10,L"Note history — restore as copy");AppendMenuW(menu,MF_STRING|(flag(store->notes[e.index],"DoubleClickCopy")?MF_CHECKED:0),11,L"Double-click title to copy note");HMENU fonts=CreatePopupMenu(),spacing=CreatePopupMenu();const wchar_t* faces[]={L"Segoe UI",L"Arial",L"Calibri",L"Consolas",L"Georgia",L"Tahoma"};if(fonts){for(int i=0;i<6;i++)AppendMenuW(fonts,MF_STRING|(str(store->notes[e.index],"NoteFontFamily","Segoe UI")==utf8(faces[i])?MF_CHECKED:0),20+i,faces[i]);AppendMenuW(menu,MF_POPUP|(noteLocked(e)||e.checklist?MF_GRAYED:0),(UINT_PTR)fonts,L"Default typing font");}if(spacing){const wchar_t* labels[]={L"Single",L"1.15 lines",L"1.5 lines",L"Double"};for(int i=0;i<4;i++)AppendMenuW(spacing,MF_STRING,30+i,labels[i]);AppendMenuW(menu,MF_POPUP|(noteLocked(e)||e.checklist?MF_GRAYED:0),(UINT_PTR)spacing,L"Line spacing (whole note)");}AppendMenuW(menu,MF_STRING,12,flag(store->notes[e.index],"MinimalToolbar")?L"Show full toolbar":L"Use compact toolbar");HMENU ordering=CreatePopupMenu();if(ordering){const wchar_t* actions[]={L"Color",L"Mood",L"Companion",L"Copy formatted",L"Copy plain",L"Duplicate",L"Lock",L"Compact",L"Dashboard",L"Archive",L"Trash"};for(int id:toolbarOrder(store->notes[e.index]))AppendMenuW(ordering,MF_STRING,50+id,(std::wstring(L"Move to front: ")+actions[id]).c_str());AppendMenuW(ordering,MF_STRING,61,L"Reset order");HMENU visibility=CreatePopupMenu();if(visibility){for(int id:toolbarOrder(store->notes[e.index]))AppendMenuW(visibility,MF_STRING|(toolbarEnabled(store->notes[e.index],id)?MF_CHECKED:0)|((id==6||id==8||id==10)?MF_GRAYED:0),90+id,actions[id]);AppendMenuW(visibility,MF_STRING,101,L"Show all icons");AppendMenuW(ordering,MF_POPUP,(UINT_PTR)visibility,L"Visible icons");}AppendMenuW(menu,MF_POPUP,(UINT_PTR)ordering,L"Customize toolbar order");}AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING|(noteLocked(e)||e.checklist?MF_GRAYED:0),4,L"Undo");AppendMenuW(menu,MF_STRING|(noteLocked(e)||e.checklist?MF_GRAYED:0),5,L"Redo");POINT point{};GetCursorPos(&point);int action=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,0,e.w,nullptr);DestroyMenu(menu);
 if(action>=90&&action<=101){auto& n=store->notes[e.index];if(action==101)n.erase("HiddenToolbarMask");else{int id=action-90;if(id!=6&&id!=8&&id!=10)n["HiddenToolbarMask"]=num(n,"HiddenToolbarMask",0)^(1<<id);}resize(e);mark();}else if(action>=110&&action<=115){auto& n=store->notes[e.index];const int headers[]={68,79,96},footers[]={26,30,40};if(action<=112)n["HeaderHeight"]=headers[action-110];else n["ToolbarHeight"]=footers[action-113];RECT r{};GetWindowRect(e.w,&r);int height=e.tucked?e.px(82+headerDelta(e)):std::max((int)(r.bottom-r.top),e.px(200+std::max(0,headerDelta(e)+footerDelta(e))));SetWindowPos(e.w,nullptr,0,0,r.right-r.left,height,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);resize(e);mark();}else if(action==81){auto& n=store->notes[e.index];n["GradientBody"]=!flag(n,"GradientBody");RedrawWindow(e.w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_ERASE);mark();}else if(action==80){auto& n=store->notes[e.index];n["ThemedTextScroll"]=!flag(n,"ThemedTextScroll");resize(e);mark();}else if(action>=70&&action<=79){auto& n=store->notes[e.index];if(action==70)n["GradientHeader"]=!flag(n,"GradientHeader");else if(action==71)n["ShowCompanion"]=!flag(n,"ShowCompanion",companionVisible);else if(action<=74){const int sizes[]={24,36,48};n["CompanionSize"]=sizes[action-72];}else if(action<=78){const int radii[]={0,8,12,20};n["CornerRadius"]=radii[action-75];}else for(const char* key:{"GradientHeader","GradientBody","ShowCompanion","CompanionSize","CornerRadius","ThemedTextScroll","HeaderHeight","ToolbarHeight"})n.erase(key);updateNoteRegion(e);updateScroll(e);RedrawWindow(e.w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_ERASE);mark();}else if(action>=50&&action<=61){auto& n=store->notes[e.index];if(action==61)n.erase("ToolbarOrder");else{auto order=toolbarOrder(n);int id=action-50;order.erase(std::remove(order.begin(),order.end(),id),order.end());order.insert(order.begin(),id);n["ToolbarOrder"]=order;}resize(e);mark();}else if(action>=20&&action<=25&&!noteLocked(e)&&!e.checklist){store->notes[e.index]["NoteFontFamily"]=utf8(faces[action-20]);applyNoteFont(e);mark();}else if(action>=30&&action<=33&&!noteLocked(e)&&!e.checklist){CHARRANGE saved{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&saved);SendMessageW(e.edit,EM_SETSEL,0,-1);PARAFORMAT2 fmt{};fmt.cbSize=sizeof(fmt);fmt.dwMask=PFM_LINESPACING;fmt.bLineSpacingRule=5;const LONG values[]={20,23,30,40};fmt.dyLineSpacing=values[action-30];SendMessageW(e.edit,EM_SETPARAFORMAT,0,(LPARAM)&fmt);SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&saved);e.modified=true;capture(e);}else if(action==12){auto& n=store->notes[e.index];n["MinimalToolbar"]=!flag(n,"MinimalToolbar");resize(e);mark();}else if(action==11){auto& n=store->notes[e.index];n["DoubleClickCopy"]=!flag(n,"DoubleClickCopy");mark();}else if(action==10)noteHistory(e);else if(action==7){auto& n=store->notes[e.index];capture(e);n["Template"]=!flag(n,"Template");mark();}else if(action==15){auto& n=store->notes[e.index];n["AutoLists"]=!flag(n,"AutoLists");mark();}else if(action==14){auto& n=store->notes[e.index];n["LiveStats"]=!flag(n,"LiveStats");updateLiveStats(e);resize(e);mark();}else if(action==17)spellingReview(e);else if(action==16)openExpansion(e);else if(action==13)openTemplateCatalog(e);else if(action==8)reusableMenu(e,false);else if(action==9)reusableMenu(e,true);else if(action==1)openNoteFind(e);else if(action==2&&!noteLocked(e)){auto title=firstNoteTitle(noteText(e));if(!title.empty())SetWindowTextW(e.title,title.c_str());}else if(action==3){auto content=noteText(e);showUpdateDialog(L"Note statistics",std::to_wstring(noteWordCount(content))+L" words\n"+std::to_wstring(content.size())+L" UTF-16 characters");}else if(action==4&&!noteLocked(e)&&!e.checklist)SendMessageW(e.edit,EM_UNDO,0,0);else if(action==5&&!noteLocked(e)&&!e.checklist)SendMessageW(e.edit,EM_REDO,0,0);else if(action==6&&!e.tucked){RECT bounds{};GetWindowRect(e.w,&bounds);MONITORINFO mi{sizeof(mi)};if(GetMonitorInfoW(MonitorFromWindow(e.w,MONITOR_DEFAULTTONEAREST),&mi)){int desired=310;if(e.checklist){auto count=SendMessageW(e.tasks,LB_GETCOUNT,0,0),line=SendMessageW(e.tasks,LB_GETITEMHEIGHT,0,0);desired=164+(int)std::clamp<LRESULT>(count,0,100)*std::max(18,e.logical((int)line))+18;}else{auto dc=GetDC(e.edit);TEXTMETRICW metric{};if(dc){auto font=(HFONT)SendMessageW(e.edit,WM_GETFONT,0,0);auto oldFont=font?SelectObject(dc,font):nullptr;GetTextMetricsW(dc,&metric);if(oldFont)SelectObject(dc,oldFont);ReleaseDC(e.edit,dc);}int lineHeight=std::max(18,(int)(metric.tmHeight+metric.tmExternalLeading));desired=138+(int)std::clamp<LRESULT>(SendMessageW(e.edit,EM_GETLINECOUNT,0,0),1,100)*lineHeight+16;}int height=std::clamp(e.px(desired+headerDelta(e)+footerDelta(e)),e.px(200),std::max(e.px(200),std::min(e.px(1000),(int)(mi.rcWork.bottom-mi.rcWork.top))));bounds.bottom=bounds.top+height;auto fitted=fitNoteToWorkArea(bounds,mi.rcWork);SetWindowPos(e.w,nullptr,fitted.left,fitted.top,fitted.right-fitted.left,fitted.bottom-fitted.top,SWP_NOACTIVATE|SWP_NOZORDER);}}
}
static void optionAction(HWND owner,int r){WindowDpiScope noteContext;auto it=editors.find(owner);if(it==editors.end())return;auto& e=*it->second;auto& n=store->notes[e.index];if(r==4){if(copyPlain(noteText(e),owner))rememberCopied(n);return;}if(r==5){if(e.checklist){if(copyPlain(noteText(e),owner))rememberCopied(n);}else{CHARRANGE prev{},all{0,-1};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&prev);SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&all);SendMessageW(e.edit,WM_COPY,0,0);SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&prev);rememberCopied(n);}return;}if(r==6){capture(e);json copy=n;copy["Id"]=newId();copy["Title"]=str(n,"Title","Untitled")+" (copy)";copy["Archived"]=false;copy["Trashed"]=false;copy["Hidden"]=false;copy["Template"]=false;copy.erase("VersionHistory");copy["ReminderDue"]=0;copy["ReminderRepeat"]=0;copy["ReminderSnooze"]=0;copy["ReminderPending"]=false;createWindow(std::move(copy));return;}if(r==7){n["Favorite"]=!flag(n,"Favorite");InvalidateRect(e.toolbar[6],nullptr,FALSE);InvalidateRect(e.w,nullptr,FALSE);mark();refreshList();return;}if(r==8){RECT z;GetWindowRect(owner,&z);bool compact=!flag(n,"Compact");if(compact){n["ExpandedWidth"]=e.logical(z.right-z.left);n["ExpandedHeight"]=e.logical(z.bottom-z.top);}n["Compact"]=compact;int width=compact?280:std::clamp(num(n,"ExpandedWidth",330),260,1000),height=compact?240:std::clamp(num(n,"ExpandedHeight",310),200,1000);SetWindowPos(owner,nullptr,0,0,e.px(width),e.px(height),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);n["Width"]=width;n["Height"]=height;mark();return;}if(r>=100&&r<108){n["Color"]=utf8(palette[r-100]);applyColor(e);mark();refreshList();}else if(r>=200&&r<208){n["Mood"]=utf8(CozyMood::names[r-200]);InvalidateRect(owner,nullptr,FALSE);mark();refreshList();}else if(r>=300&&r<308){n["Animal"]=utf8(CozyMood::animals[r-300]);InvalidateRect(owner,nullptr,FALSE);mark();refreshList();}else if(r==1)notesMenu(owner);else if(r==3){n["Archived"]=true;DestroyWindow(owner);mark();refreshList();}else if(r==2){auto id=str(n,"Id");showCozyUpdate(L"Move to Trash?",L"This note will be moved to Trash. You can restore it from the dashboard.",L"Move to Trash",L"Cancel",[id,owner]{auto it=editors.find(owner);if(it==editors.end()||str(store->notes[it->second->index],"Id")!=id)return;store->notes[it->second->index]["Trashed"]=true;DestroyWindow(owner);mark();refreshList();});}}
static const wchar_t* optionLabels[]={L"Note color",L"Mood",L"Animal companion",L"Copy formatted note",L"Copy as plain text",L"Duplicate note",L"Lock note",L"Compact mode",L"Notes list",L"Archive note",L"Move to Trash"};
static void optionSelect(HWND w,int row){if(row<0||row>=9||optionPage<1||optionPage>3)return;if(row==0){DestroyWindow(w);return;}int action=optionPage*100+row-1;HWND owner=optionOwner;DestroyWindow(w);optionAction(owner,action);}
static LRESULT CALLBACK optionProc(HWND w,UINT m,WPARAM p,LPARAM l){switch(m){
case WM_CREATE:return 0;
case WM_SIZE:{RECT r;GetClientRect(w,&r);auto region=CreateRoundRectRgn(0,0,r.right+1,r.bottom+1,24,24);if(region&&!SetWindowRgn(w,region,FALSE))DeleteObject(region);return 0;}
case WM_ERASEBKGND:return 1;
case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);{Graphics g(dc);g.Clear(CozyUI::white);g.SetSmoothingMode(SmoothingModeAntiAlias);auto it=editors.find(optionOwner);if(it!=editors.end()){auto& n=store->notes[it->second->index];for(int i=0;i<(optionPage?9:11);i++){float y=8.f+36.f*i;RectF row(8,y,226,34);bool selected=optionPage&&i>0&&(optionPage==1?closest(color(str(n,"Color")))==i-1:optionPage==2?CozyMood::index(n)==i-1:CozyMood::animal(n)==i-1);if(i==optionHover||selected){SolidBrush h(CozyUI::activeFill());CozyUI::rounded(g,row,9,h);}const wchar_t* label=!optionPage?optionLabels[i]:i==0?L"‹  Close":optionPage==1?colorNames[i-1]:optionPage==2?CozyMood::names[i-1]:CozyMood::animals[i-1];float left=19.f;if(optionPage==1&&i){SolidBrush sw(gc(noteAccent(color(utf8(palette[i-1])))));g.FillEllipse(&sw,20.f,y+6,22.f,22.f);left=52.f;}else if(optionPage>=2&&i){CozyMood::draw(g,18.f,y+2,30.f,optionPage==2?i-1:CozyMood::index(n),CozyUI::ink,optionPage==3?i-1:CozyMood::animal(n));left=52.f;}CozyUI::text(g,label,RectF(left,y,180.f-left,34),14,false);if(!optionPage&&i<3)CozyUI::text(g,L"›",RectF(205,y,24,34),18,false,CozyUI::muted,true);if(selected)CozyUI::text(g,L"✓",RectF(205,y,24,34),14,false,CozyUI::muted,true);}}}EndPaint(w,&ps);return 0;}
case WM_MOUSEMOVE:{int y=GET_Y_LPARAM(l)-8;int i=y>=0?y/36:-1;if(i!=optionHover){optionHover=i;InvalidateRect(w,nullptr,FALSE);}return 0;}
case WM_LBUTTONUP:if(GET_Y_LPARAM(l)>=8)optionSelect(w,(GET_Y_LPARAM(l)-8)/36);return 0;
case WM_KEYDOWN:if(p==VK_ESCAPE){DestroyWindow(w);return 0;}if(p==VK_UP||p==VK_DOWN){optionHover=std::clamp(optionHover+(p==VK_UP?-1:1),0,optionPage?8:10);InvalidateRect(w,nullptr,FALSE);return 0;}if(p==VK_RETURN){optionSelect(w,optionHover);return 0;}break;
case WM_ACTIVATE:if(LOWORD(p)==WA_INACTIVE){DestroyWindow(w);return 0;}break;
case WM_CLOSE:DestroyWindow(w);return 0;
case WM_DESTROY:optionWindow=nullptr;optionOwner=nullptr;return 0;
}return DefWindowProcW(w,m,p,l);}
static void options(Editor& e,int page){if(optionWindow){DestroyWindow(optionWindow);return;}optionOwner=e.w;optionPage=page;optionHover=-1;RECT r;GetWindowRect(e.w,&r);MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(e.w,MONITOR_DEFAULTTONEAREST),&mi);int x=std::clamp((int)(r.left+(page-1)*std::max(1L,r.right-r.left)/11),(int)mi.rcWork.left,std::max((int)mi.rcWork.left,(int)mi.rcWork.right-242));int y=std::clamp((int)r.bottom-40-344,(int)mi.rcWork.top,std::max((int)mi.rcWork.top,(int)mi.rcWork.bottom-344));optionWindow=CreateWindowExW(WS_EX_TOOLWINDOW,L"KapoySticky.Options",L"",WS_POPUP|WS_VISIBLE,x,y,242,344,e.w,nullptr,instance,nullptr);if(optionWindow)SetFocus(optionWindow);}
// Store only validated action IDs; legacy notes keep the original order.
static std::vector<int> toolbarOrder(const json& n){std::vector<int> order;auto it=n.find("ToolbarOrder");if(it!=n.end()&&it->is_array())for(const auto& item:*it){if(!item.is_number_integer())continue;auto id=item.get<long long>();if(id>=0&&id<11&&std::find(order.begin(),order.end(),(int)id)==order.end())order.push_back((int)id);}for(int i=0;i<11;i++)if(std::find(order.begin(),order.end(),i)==order.end())order.push_back(i);return order;}
static void resize(Editor& e){RECT r{};GetClientRect(e.w,&r);if(r.right<=0||r.bottom<=0)return;r.right=e.logical(r.right);r.bottom=e.logical(r.bottom);auto batch=BeginDeferWindowPos(17);auto place=[&](HWND h,int x,int y,int width,int height){if(!h)return;int right=e.px(x+width),bottom=e.px(y+height);x=e.px(x);y=e.px(y);width=right-x;height=bottom-y;width=std::max(1,width);height=std::max(1,height);RECT current{};if(GetWindowRect(h,&current)){MapWindowPoints(nullptr,e.w,reinterpret_cast<POINT*>(&current),2);if(current.left==x&&current.top==y&&current.right-current.left==width&&current.bottom-current.top==height)return;}UINT flags=SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW;if(batch){auto next=DeferWindowPos(batch,h,nullptr,x,y,std::max(1,width),std::max(1,height),flags);if(next){batch=next;return;}batch=nullptr;}SetWindowPos(h,nullptr,x,y,std::max(1,width),std::max(1,height),flags);};auto& n=store->notes[e.index];bool minimal=flag(n,"MinimalToolbar");int hd=headerDelta(e),fd=footerDelta(e),slots=0,slot=0;for(int i:toolbarOrder(n))if((!minimal||minimalIcon(i))&&toolbarEnabled(n,i))++slots;for(int i:toolbarOrder(n)){if((minimal&&!minimalIcon(i))||!toolbarEnabled(n,i))continue;int left=5+slot*std::max(1L,r.right-10)/slots,right=5+(slot+1)*std::max(1L,r.right-10)/slots;place(e.toolbar[i],left,std::max(0L,r.bottom-37-fd),right-left,30+fd);++slot;}place(e.title,12,51+hd,r.right-24,26);place(e.edit,12,84+hd,r.right-24,r.bottom-(flag(n,"LiveStats")?142:138)-hd-fd);place(e.tasks,12,84+hd,r.right-34,r.bottom-(flag(n,"LiveStats")?182:164)-hd-fd);place(e.taskInput,12,r.bottom-76-fd,r.right-122,30);place(e.add,r.right-98,r.bottom-76-fd,86,30);place(e.scroll,r.right-12,84+hd,8,r.bottom-(e.checklist?(flag(n,"LiveStats")?182:164):134)-hd-fd);if(batch)EndDeferWindowPos(batch);for(int i=0;i<11;i++)if(auto h=e.toolbar[i]){bool visible=(GetWindowLongPtrW(h,GWL_STYLE)&WS_VISIBLE)!=0,wanted=!e.tucked&&(!minimal||minimalIcon(i))&&toolbarEnabled(n,i);if(visible!=wanted)ShowWindow(h,wanted?SW_SHOWNA:SW_HIDE);}updateScroll(e);RedrawWindow(e.w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);}
static bool noteLayoutValid(Editor& e){RECT r{};GetClientRect(e.w,&r);int last=0;for(int id:toolbarOrder(store->notes[e.index])){auto h=e.toolbar[id];if(!IsWindow(h))return false;if((flag(store->notes[e.index],"MinimalToolbar")&&!minimalIcon(id))||!toolbarEnabled(store->notes[e.index],id))continue;RECT b{};GetWindowRect(h,&b);MapWindowPoints(nullptr,e.w,reinterpret_cast<POINT*>(&b),2);if(b.left<last||b.right>r.right||abs(b.top-(r.bottom-e.px(37+footerDelta(e))))>2||b.bottom>r.bottom||b.right-b.left<e.px(18))return false;last=b.right;}return true;}
static bool themedTextScroll(const Editor& e){return !e.checklist&&flag(store->notes[e.index],"ThemedTextScroll");}
static void updateScroll(Editor& e){
 if(!e.scroll)return;bool visible=(GetWindowLongPtrW(e.scroll,GWL_STYLE)&WS_VISIBLE)!=0;SCROLLINFO si{sizeof(si),SIF_ALL};bool wanted=false;
 if(e.checklist){if(!GetScrollInfo(e.tasks,SB_VERT,&si))return;if(GetWindowLongPtrW(e.tasks,GWL_STYLE)&WS_VSCROLL)ShowScrollBar(e.tasks,SB_VERT,FALSE);wanted=!e.tucked&&si.nMax>si.nMin&&si.nMax-si.nMin+1>(int)si.nPage;}
 else if(themedTextScroll(e)&&!e.tucked&&GetScrollInfo(e.edit,SB_VERT,&si)&&si.nMin>=0&&si.nMax<=65535&&si.nMax-si.nMin+1>(int)si.nPage&&(GetWindowLongPtrW(e.edit,GWL_STYLE)&WS_VSCROLL)){
  // Overlay the actual native scrollbar bounds without altering Rich Edit's scroll range or selection.
  SCROLLBARINFO bar{sizeof(bar)};if(GetScrollBarInfo(e.edit,OBJID_VSCROLL,&bar)){RECT r=bar.rcScrollBar;MapWindowPoints(nullptr,e.w,reinterpret_cast<POINT*>(&r),2);if(r.right>r.left&&r.bottom>r.top){RECT current{};GetWindowRect(e.scroll,&current);MapWindowPoints(nullptr,e.w,reinterpret_cast<POINT*>(&current),2);if(!EqualRect(&r,&current)||!visible)SetWindowPos(e.scroll,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE);wanted=true;}}
 }
 if(visible!=wanted)ShowWindow(e.scroll,wanted?SW_SHOWNA:SW_HIDE);bool changed=e.scrollMin!=si.nMin||e.scrollMax!=si.nMax||e.scrollPage!=si.nPage||e.scrollPos!=si.nPos;e.scrollMin=si.nMin;e.scrollMax=si.nMax;e.scrollPage=si.nPage;e.scrollPos=si.nPos;if(wanted&&(changed||visible!=wanted))InvalidateRect(e.scroll,nullptr,FALSE);
}
static LRESULT CALLBACK cozyScrollProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){auto it=editors.find(GetParent(w));if(it==editors.end())return DefWindowProcW(w,msg,wp,lp);auto& e=*it->second;auto target=e.checklist?e.tasks:e.edit;SCROLLINFO si{sizeof(si),SIF_ALL};GetScrollInfo(target,SB_VERT,&si);RECT r;GetClientRect(w,&r);int height=std::max(1,(int)r.bottom),total=std::max(1,si.nMax-si.nMin+1),maxPos=std::max(0,total-(int)si.nPage),thumb=std::min(height,std::max(e.px(18),(int)(height*(double)si.nPage/total))),travel=std::max(1,height-thumb),top=maxPos?std::clamp((int)((si.nPos-si.nMin)*(double)travel/maxPos),0,travel):0;switch(msg){
case WM_ERASEBKGND:return 1;
case WM_PAINT:{PAINTSTRUCT ps;auto dc=BeginPaint(w,&ps);{Graphics g(dc);auto c=color(str(store->notes[e.index],"Color"));g.Clear(gc(paper(c)));g.SetSmoothingMode(SmoothingModeAntiAlias);SolidBrush b(gc(RGB((GetRValue(c)+GetRValue(ink(c)))/2,(GetGValue(c)+GetGValue(ink(c)))/2,(GetBValue(c)+GetBValue(ink(c)))/2)));float thumbWidth=std::min(7.f,std::max(1.f,(float)r.right-2));CozyUI::rounded(g,RectF(((float)r.right-thumbWidth)/2,(float)top,thumbWidth,(float)thumb),thumbWidth/2,b);}EndPaint(w,&ps);return 0;}
case WM_LBUTTONDOWN:e.scrollDrag=true;SetCapture(w);[[fallthrough]];
case WM_MOUSEMOVE:if(e.scrollDrag){int pos=std::clamp((int)((GET_Y_LPARAM(lp)-thumb/2)*(double)maxPos/travel),0,maxPos)+si.nMin;if(e.checklist)SendMessageW(target,LB_SETTOPINDEX,pos,0);else SendMessageW(target,WM_VSCROLL,MAKEWPARAM(SB_THUMBPOSITION,pos),0);updateScroll(e);InvalidateRect(w,nullptr,FALSE);}return 0;
case WM_MOUSEWHEEL:SendMessageW(target,WM_MOUSEWHEEL,wp,lp);updateScroll(e);return 0;
case WM_LBUTTONUP:case WM_CAPTURECHANGED:e.scrollDrag=false;if(GetCapture()==w)ReleaseCapture();return 0;
}return DefWindowProcW(w,msg,wp,lp);}
static LRESULT CALLBACK titleCopyProc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){if(msg==WM_NCDESTROY)RemoveWindowSubclass(w,titleCopyProc,5);if(msg==WM_LBUTTONDBLCLK){auto it=editors.find(GetParent(w));if(it!=editors.end()&&flag(store->notes[it->second->index],"DoubleClickCopy")){if(copyPlain(noteText(*it->second),it->first))rememberCopied(store->notes[it->second->index]);return 0;}}return DefSubclassProc(w,msg,wp,lp);}
// Render only an inactive, unselected Rich Edit. Leave editing, accessibility,
 // printing and document formatting entirely with the native control.
static bool readingGradient(const Editor& e){
 if(e.checklist||!e.edit||GetFocus()==e.edit||!flag(store->notes[e.index],"GradientBody"))return false;
 HIGHCONTRASTW hc{sizeof(hc)};
 if(!SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0)||(hc.dwFlags&HCF_HIGHCONTRASTON))return false;
 CHARRANGE sel{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&sel);
 return sel.cpMin==sel.cpMax;
}
static DWORD gradientPixel(COLORREF c){return RGB(GetBValue(c),GetGValue(c),GetRValue(c));}
static bool paintReadingGradient(Editor& e,HDC target,bool* pixelCheck=nullptr){
 RECT r{};if(!target||!GetClientRect(e.edit,&r)||r.right<2||r.bottom<2||1LL*r.right*r.bottom>4194304)return false;
 auto c=color(str(store->notes[e.index],"Color","#F9E4AC"));
 auto colors=checklistGradientColors(c);
 auto body=checklistBodyBounds(e);MapWindowPoints(e.w,e.edit,reinterpret_cast<POINT*>(&body),2);
 BITMAPINFO bi{};auto& h=bi.bmiHeader;h.biSize=sizeof(h);h.biWidth=r.right;h.biHeight=-r.bottom;
 h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
 HDC mem=CreateCompatibleDC(target);if(!mem)return false;
 void* bits=nullptr;auto bmp=CreateDIBSection(mem,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
 auto old=bmp&&bits?SelectObject(mem,bmp):nullptr;bool ok=false;
 if(old&&old!=HGDI_ERROR){
  auto pixels=static_cast<DWORD*>(bits);auto bg=gradientPixel(paper(c));
  std::fill_n(pixels,r.right*r.bottom,bg);
  SendMessageW(e.edit,WM_PRINTCLIENT,(WPARAM)mem,PRF_CLIENT);
  GdiFlush();
  bool hasInk=false;DWORD first=0;bool painted=false,varied=false;
  for(int y=0;y<r.bottom;++y){
   int percent=std::clamp(MulDiv(y-body.top,100,std::max(1L,body.bottom-body.top)),0,100);
   DWORD shade=gradientPixel(mixColor(colors.first,colors.second,percent));
   auto row=pixels+y*r.right;
   for(int x=0;x<r.right;++x){
    if((row[x]&0xffffff)!=bg){hasInk=true;continue;}
    row[x]=shade;
    if(!painted){first=shade;painted=true;}else if(first!=shade)varied=true;
   }
  }
  // A control that cannot print its text must never be replaced by a blank preview.
  if(painted&&(hasInk||!GetWindowTextLengthW(e.edit))){
   if(pixelCheck){*pixelCheck=varied&&hasInk;ok=true;}
   else ok=BitBlt(target,0,0,r.right,r.bottom,mem,0,0,SRCCOPY)!=FALSE;
  }
  SelectObject(mem,old);
 }
 if(bmp)DeleteObject(bmp);DeleteDC(mem);return ok;
}
static LRESULT CALLBACK scrollTargetProc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){auto itTask=editors.find(GetParent(w));
 if(itTask!=editors.end()&&w==itTask->second->edit){
  auto& view=*itTask->second;
  if(msg==WM_PAINT&&!view.paintingPreview&&!wp&&GetUpdateRect(w,nullptr,FALSE)&&readingGradient(view)){
   PAINTSTRUCT ps{};view.paintingPreview=true;auto dc=BeginPaint(w,&ps);bool ok=paintReadingGradient(view,dc);EndPaint(w,&ps);view.paintingPreview=false;
   if(ok)return 0;
   InvalidateRect(w,nullptr,TRUE);return DefSubclassProc(w,msg,wp,lp);
  }
  if((msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_MOUSEWHEEL||msg==WM_VSCROLL||msg==EM_SETSCROLLPOS||
      msg==EM_SCROLL||msg==EM_LINESCROLL||msg==EM_SETSEL||msg==EM_EXSETSEL||msg==WM_SIZE)&&!view.checklist&&flag(store->notes[view.index],"GradientBody")){
   InvalidateRect(w,nullptr,TRUE);
   if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==EM_SETSEL||msg==EM_EXSETSEL)InvalidateRect(view.w,nullptr,FALSE);

  }
 }
 if(itTask!=editors.end()&&w==itTask->second->tasks){auto& e=*itTask->second;if(checklistGradientEnabled(e)){
 if(msg==WM_ERASEBKGND)return 1;
 if(msg==WM_PRINTCLIENT){paintChecklistViewport(e,(HDC)wp);return 0;}
 if(msg==WM_PAINT){PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);RECT r{};GetClientRect(w,&r);HDC mem=r.right>0&&r.bottom>0?CreateCompatibleDC(dc):nullptr;auto bitmap=mem?CreateCompatibleBitmap(dc,r.right,r.bottom):nullptr;auto old=bitmap?SelectObject(mem,bitmap):nullptr;bool buffered=old&&old!=HGDI_ERROR;paintChecklistViewport(e,buffered?mem:dc);if(buffered){BitBlt(dc,ps.rcPaint.left,ps.rcPaint.top,ps.rcPaint.right-ps.rcPaint.left,ps.rcPaint.bottom-ps.rcPaint.top,mem,ps.rcPaint.left,ps.rcPaint.top,SRCCOPY);SelectObject(mem,old);}if(bitmap)DeleteObject(bitmap);if(mem)DeleteDC(mem);EndPaint(w,&ps);return 0;}
 }if(noteLocked(e)&&(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP||msg==WM_RBUTTONUP||msg==WM_KEYDOWN))return 0;if(msg==WM_LBUTTONDOWN){auto hit=SendMessageW(w,LB_ITEMFROMPOINT,0,lp);e.taskDrag=HIWORD(hit)?-1:LOWORD(hit);e.taskStart={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};}if(msg==WM_LBUTTONUP&&e.taskDrag>=0){int from=e.taskDrag;e.taskDrag=-1;int dy=abs(GET_Y_LPARAM(lp)-e.taskStart.y);auto hit=SendMessageW(w,LB_ITEMFROMPOINT,0,lp);int to=LOWORD(hit);auto& n=store->notes[e.index];if(dy>=12&&!HIWORD(hit)&&from!=to&&n.contains("Tasks")&&n["Tasks"].is_array()&&size_t(from)<n["Tasks"].size()&&size_t(to)<n["Tasks"].size()){auto before=noteRevision(n);auto item=n["Tasks"][from];n["Tasks"].erase(n["Tasks"].begin()+from);n["Tasks"].insert(n["Tasks"].begin()+to,item);recordRevision(n,before);e.taskEdit=-1;SetWindowTextW(e.taskInput,L"");SetWindowTextW(e.add,L"+ Add item");taskRows(e);updateScroll(e);mark();return 0;}if(dy<12&&!HIWORD(hit)){SendMessageW(w,LB_SETCURSEL,to,0);SendMessageW(e.w,WM_COMMAND,MAKEWPARAM(42,LBN_SELCHANGE),0);return 0;}}if(msg==WM_RBUTTONUP){auto hit=SendMessageW(w,LB_ITEMFROMPOINT,0,lp);if(!HIWORD(hit)){auto& n=store->notes[e.index];int i=LOWORD(hit);if(n.contains("Tasks")&&n["Tasks"].is_array()&&size_t(i)<n["Tasks"].size()){e.taskEdit=i;SetWindowTextW(e.taskInput,wide(str(n["Tasks"][i],"Text")).c_str());SetWindowTextW(e.add,L"Save");SetFocus(e.taskInput);}}return 0;}if(msg==WM_KEYDOWN&&wp==VK_ESCAPE){e.taskEdit=-1;SetWindowTextW(e.taskInput,L"");SetWindowTextW(e.add,L"+ Add item");return 0;}}if(msg==WM_NCDESTROY)RemoveWindowSubclass(w,scrollTargetProc,2);auto result=DefSubclassProc(w,msg,wp,lp);if(msg==WM_MOUSEWHEEL||msg==WM_VSCROLL||msg==WM_LBUTTONDOWN||msg==WM_MOUSEMOVE||msg==WM_LBUTTONUP||msg==WM_KEYDOWN||msg==WM_KEYUP||msg==WM_SIZE||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_ENABLE||msg==LB_ADDSTRING||msg==LB_DELETESTRING||msg==LB_RESETCONTENT||msg==LB_SETCURSEL||msg==LB_SETTOPINDEX){auto current=editors.find(GetParent(w));if(current!=editors.end()&&w==current->second->tasks&&checklistGradientEnabled(*current->second)&&(msg!=WM_MOUSEMOVE||current->second->taskDrag>=0))InvalidateRect(w,nullptr,FALSE);}if(msg==WM_MOUSEWHEEL||msg==WM_VSCROLL||msg==WM_KEYUP||msg==WM_SIZE||msg==WM_SETTEXT||msg==EM_SETSCROLLPOS||msg==LB_SETTOPINDEX){auto it=editors.find(GetParent(w));if(it!=editors.end()&&(it->second->checklist||themedTextScroll(*it->second))&&!it->second->scrollUpdateQueued){it->second->scrollUpdateQueued=PostMessageW(it->first,WM_APP+12,0,0)!=FALSE;}}return result;}
static unsigned labelPaintCount=0;
extern "C" void kapoy_paint_label(HWND w) noexcept {
 PAINTSTRUCT ps{};
 auto dc=BeginPaint(w,&ps);
 if(dc)try{
  RECT r{};GetClientRect(w,&r);wchar_t label[128]{};GetWindowTextW(w,label,128);{Graphics g(dc);g.Clear(CozyUI::white);g.SetSmoothingMode(SmoothingModeAntiAlias);UINT dpi=windowDpi(w);float stroke=std::max(1.f,dpi/96.f),pad=(float)dpiPixels(10,dpi);
 Pen outline(CozyUI::border,stroke);SolidBrush fill(CozyUI::white);
 if(r.right>stroke&&r.bottom>stroke)CozyUI::rounded(g,RectF(stroke/2,stroke/2,r.right-stroke,r.bottom-stroke),float(dpiPixels(7,dpi)),fill,&outline);
 if(r.right>2*pad)CozyUI::text(g,label,RectF(pad,0,r.right-2*pad,(float)r.bottom),float(dpiPixels(13,dpi)),false,CozyUI::ink,true);}
  if(smoke)++labelPaintCount;
 }catch(...){OutputDebugStringW(L"Kapoy Sticky hover paint failed");}
 EndPaint(w,&ps);
}
#ifdef KAPOY_RUST_CORE
extern "C" LRESULT CALLBACK kapoy_label_proc(HWND,UINT,WPARAM,LPARAM);
extern "C" HWND kapoy_create_label(HWND,HINSTANCE,const wchar_t*);
extern "C" bool kapoy_show_label(HWND,RECT,UINT);
static constexpr WNDPROC hoverLabelProc=kapoy_label_proc;
#else
static LRESULT CALLBACK hoverLabelProc(HWND w,UINT msg,WPARAM p,LPARAM l){switch(msg){case WM_DPICHANGED:if(IsWindowVisible(w))ShowWindow(w,SW_HIDE);return 0;case WM_NCHITTEST:return HTTRANSPARENT;case WM_MOUSEACTIVATE:return MA_NOACTIVATE;case WM_ERASEBKGND:return 1;case WM_PAINT:kapoy_paint_label(w);return 0;}return DefWindowProcW(w,msg,p,l);}
#endif
static void hideHover(Editor& e){if(e.toolbarTips&&IsWindowVisible(e.toolbarTips))ShowWindow(e.toolbarTips,SW_HIDE);}
static const wchar_t* hoverName(const Editor& e,int i){const auto& n=store->notes[e.index];if(i==6&&flag(n,"Locked"))return L"Unlock note";if(i==7&&flag(n,"Compact"))return L"Restore note size";return optionLabels[i];}
static bool showHover(Editor& e,int i){
 if(i<0||i>=11||e.tucked||!IsWindowVisible(e.toolbar[i]))return false;
 WindowDpiScope scope;
 RECT anchor{};if(!GetWindowRect(e.toolbar[i],&anchor))return false;
 auto monitor=MonitorFromRect(&anchor,MONITOR_DEFAULTTONEAREST);
 MONITORINFO mi{sizeof(mi)};if(!GetMonitorInfoW(monitor,&mi))return false;
#ifdef KAPOY_RUST_CORE
 if(!e.toolbarTips)e.toolbarTips=kapoy_create_label(e.w,instance,L"KapoySticky.HoverLabel");
#endif
 HWND tip=e.toolbarTips;
 if(!tip)return false;
 // Query the actual destination window DPI after crossing monitors, before measuring.
 if(MonitorFromWindow(tip,MONITOR_DEFAULTTONEAREST)!=monitor){
  hideHover(e);
  if(!SetWindowPos(tip,nullptr,mi.rcWork.left,mi.rcWork.top,1,1,SWP_NOACTIVATE|SWP_NOZORDER))return false;
 }
 UINT dpi=windowDpi(tip);const wchar_t* label=hoverName(e,i);
 HDC dc=GetDC(tip);if(!dc)return false;
 SIZE extent{};auto old=SelectObject(dc,CozyUI::fontFor(dpiPixels(13,dpi)));
 bool measured=old&&GetTextExtentPoint32W(dc,label,(int)wcslen(label),&extent);
 if(old)SelectObject(dc,old);ReleaseDC(tip,dc);if(!measured)return false;
 auto bounds=hoverBounds(anchor,mi.rcWork,extent,dpi);
 SetWindowTextW(tip,label);
#ifdef KAPOY_RUST_CORE
 return kapoy_show_label(tip,bounds,dpi);
#else
 int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top,radius=dpiPixels(8,dpi);
 auto region=CreateRoundRectRgn(0,0,width+1,height+1,radius,radius);
 if(region&&!SetWindowRgn(tip,region,FALSE))DeleteObject(region);
 if(!SetWindowPos(tip,HWND_NOTOPMOST,bounds.left,bounds.top,width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW))return false;
 InvalidateRect(tip,nullptr,FALSE);return IsWindowVisible(tip)!=FALSE;
#endif
}
// Short event-driven hover fades; no animation timers remain active at rest.
static bool toolbarAnimations(){BOOL enabled=TRUE;return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0)?enabled!=FALSE:true;}
static void setToolbarFade(Editor& e,int i,int target){
 if(i<0||i>=11||!e.toolbar[i])return;auto w=e.toolbar[i];e.hoverTarget[i]=target;
 if(!toolbarAnimations()||!IsWindowVisible(w)||e.hoverLevel[i]==target){KillTimer(w,2);e.hoverLevel[i]=target;InvalidateRect(w,nullptr,FALSE);return;}
 if(!SetTimer(w,2,16,nullptr)){e.hoverLevel[i]=target;InvalidateRect(w,nullptr,FALSE);}
}
static LRESULT CALLBACK toolbarHover(HWND w,UINT msg,WPARAM p,LPARAM l,UINT_PTR,DWORD_PTR data){
 auto it=editors.find(GetParent(w));if(it!=editors.end()){auto& e=*it->second;int i=(int)data;
 if(msg==WM_MOUSEMOVE){if(e.hoverIcon!=i){if(e.hoverIcon>=0&&e.hoverIcon<11){KillTimer(e.toolbar[e.hoverIcon],1);setToolbarFade(e,e.hoverIcon,0);}hideHover(e);e.hoverIcon=i;setToolbarFade(e,i,100);TRACKMOUSEEVENT tr{sizeof(tr),TME_LEAVE,w,0};TrackMouseEvent(&tr);SetTimer(w,1,350,nullptr);}}
 else if(msg==WM_TIMER&&p==1){KillTimer(w,1);POINT pt{};GetCursorPos(&pt);RECT r{};GetWindowRect(w,&r);if(e.hoverIcon==i&&PtInRect(&r,pt)&&WindowFromPoint(pt)==w)showHover(e,i);return 0;}
 else if(msg==WM_TIMER&&p==2){auto& level=e.hoverLevel[i];int target=e.hoverTarget[i];if(!IsWindowVisible(w)||!IsWindowEnabled(w))level=target=0;else if(level<target)level=std::min(target,level+20);else if(level>target)level=std::max(target,level-20);if(level==target)KillTimer(w,2);InvalidateRect(w,nullptr,FALSE);return 0;}
 else if(msg==WM_MOUSELEAVE||msg==WM_LBUTTONDOWN||msg==WM_CANCELMODE||(msg==WM_SHOWWINDOW&&!p)){KillTimer(w,1);if(e.hoverIcon==i){e.hoverIcon=-1;hideHover(e);}setToolbarFade(e,i,0);}
 else if(msg==WM_LBUTTONUP){POINT pt{};GetCursorPos(&pt);RECT r{};GetWindowRect(w,&r);if(PtInRect(&r,pt)&&WindowFromPoint(pt)==w){e.hoverIcon=i;setToolbarFade(e,i,100);}}
 }
 if(msg==WM_NCDESTROY){KillTimer(w,1);KillTimer(w,2);RemoveWindowSubclass(w,toolbarHover,3);}return DefSubclassProc(w,msg,p,l);
}
static void toolbarAction(Editor& e,int i){if(e.tucked||i<0||i>=11)return;if(i==6){capture(e);auto& n=store->notes[e.index];n["Locked"]=!flag(n,"Locked");applyLock(e);SetWindowTextW(e.toolbar[6],noteLocked(e)?L"Unlock note":L"Lock note");mark();return;}if(i<3){if(optionWindow){bool same=optionOwner==e.w&&optionPage==i+1;DestroyWindow(optionWindow);if(same)return;}options(e,i+1);return;}const int actions[]={0,0,0,5,4,6,7,8,1,3,2};optionAction(e.w,actions[i]);}
static void toggleCollapse(Editor& ref){auto e=&ref;HWND w=e->w;if(!e->tucked){RECT z;GetWindowRect(w,&z);e->expandedHeight=e->logical(z.bottom-z.top);e->tucked=true;ShowWindow(e->edit,SW_HIDE);ShowWindow(e->tasks,SW_HIDE);ShowWindow(e->add,SW_HIDE);ShowWindow(e->taskInput,SW_HIDE);ShowWindow(e->scroll,SW_HIDE);SetWindowPos(w,nullptr,0,0,z.right-z.left,e->px(82+headerDelta(*e)),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);}else{e->tucked=false;RECT z;GetWindowRect(w,&z);SetWindowPos(w,nullptr,0,0,z.right-z.left,e->px(e->expandedHeight),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);ShowWindow(e->edit,e->checklist?SW_HIDE:SW_SHOW);ShowWindow(e->tasks,e->checklist?SW_SHOW:SW_HIDE);ShowWindow(e->add,e->checklist?SW_SHOW:SW_HIDE);ShowWindow(e->taskInput,e->checklist?SW_SHOW:SW_HIDE);updateScroll(*e);}InvalidateRect(w,nullptr,FALSE);}
static void applyEditorScale(Editor& e){
 auto face=CozyUI::fontFor(e.px(15));
 for(auto child:{e.title,e.tasks,e.add,e.taskInput})if(child)SendMessageW(child,WM_SETFONT,(WPARAM)face,FALSE);
 SendMessageW(e.taskInput,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(e.px(7),e.px(5)));
 // Zoom affects the view only. Never apply a font change to existing RTF.
 CHARRANGE selection{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&selection);
 SendMessageW(e.edit,EM_SETZOOM,e.dpi==e.richBase?0:e.dpi,e.dpi==e.richBase?0:e.richBase);
 CHARRANGE after{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&after);
 if(after.cpMin!=selection.cpMin||after.cpMax!=selection.cpMax)SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&selection);
}
static bool verifyEditorDpi(Editor& e){
 WindowDpiScope scope;RECT original{},work{};if(!GetWindowRect(e.w,&original)||!noteWorkArea(original,work))return false;
 auto dpi=e.dpi;auto text=getText(e.edit);auto rtf=getRtf(e.edit);
 CHARRANGE saved{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&saved);
 if(!e.checklist)SendMessageW(e.edit,EM_SETSEL,0,3);
 CHARRANGE start{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&start);
 auto tasks=SendMessageW(e.tasks,LB_GETCOUNT,0,0);
 bool ok=true;
 for(UINT scale:{96u,120u,144u,168u,192u,240u,288u,384u,96u}){
  int width=dpiPixels(300,scale),height=dpiPixels(240,scale);
  if(width>work.right-work.left||height>work.bottom-work.top)continue;
  RECT target{work.left,work.top,work.left+width,work.top+height};
  SendMessageW(e.w,WM_DPICHANGED,MAKELONG(scale,scale),(LPARAM)&target);
  RECT title{},body{},client{};GetClientRect(e.w,&client);
  GetWindowRect(e.title,&title);GetWindowRect(e.checklist?e.tasks:e.edit,&body);
  MapWindowPoints(nullptr,e.w,(POINT*)&title,2);MapWindowPoints(nullptr,e.w,(POINT*)&body,2);
  CHARRANGE now{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&now);
  ok=ok&&e.dpi==scale&&noteLayoutValid(e)&&title.bottom<body.top&&body.bottom>body.top
   &&body.left==e.px(12)&&body.right<=client.right&&e.logical(client.right)==300
   &&now.cpMin==start.cpMin&&now.cpMax==start.cpMax&&tasks==SendMessageW(e.tasks,LB_GETCOUNT,0,0);
  RedrawWindow(e.w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
 }
 SendMessageW(e.w,WM_DPICHANGED,MAKELONG(dpi,dpi),(LPARAM)&original);
 SendMessageW(e.edit,EM_EXSETSEL,0,(LPARAM)&saved);
 return ok&&text==getText(e.edit)&&rtf==getRtf(e.edit);
}
static LRESULT CALLBACK noteProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){auto it=editors.find(w);Editor* e=it==editors.end()?nullptr:it->second.get();switch(msg){
 case WM_NCCREATE:{auto cs=(CREATESTRUCTW*)lp;auto ptr=std::unique_ptr<Editor>((Editor*)cs->lpCreateParams);ptr->w=w;ptr->dpi=windowDpi(w);ptr->richBase=ptr->dpi;editors.emplace(w,std::move(ptr));return TRUE;}
 case WM_APP+12:if(e){e->scrollUpdateQueued=false;updateScroll(*e);}return 0;
 case WM_ERASEBKGND:return e?1:DefWindowProcW(w,msg,wp,lp);
 case WM_NOTIFY:if(e&&lp){auto hdr=(NMHDR*)lp;if(hdr->hwndFrom==e->edit&&hdr->code==EN_LINK){auto link=(ENLINK*)lp;if(link->msg==WM_LBUTTONUP&&(GetKeyState(VK_CONTROL)&0x8000)){auto len=link->chrg.cpMax-link->chrg.cpMin;if(len>0&&len<=2048){std::wstring url(len+1,L'\0');TEXTRANGEW range{link->chrg,url.data()};SendMessageW(e->edit,EM_GETTEXTRANGE,0,(LPARAM)&range);url.resize(wcslen(url.c_str()));if((url.rfind(L"https://",0)==0||url.rfind(L"http://",0)==0)&&url.find_first_of(L" \r\n\t")==std::wstring::npos)ShellExecuteW(w,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);}}return 0;}}break;
 case WM_CREATE:{e=editors.at(w).get();e->edit=CreateWindowExW(0,MSFTEDIT_CLASS,L"",WS_CHILD|WS_VISIBLE|ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL|ES_NOHIDESEL,0,0,10,10,w,(HMENU)1,instance,nullptr);if(!e->edit)return -1;
#ifndef KAPOY_RUST_CORE
{WindowDpiScope scope;e->toolbarTips=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"KapoySticky.HoverLabel",L"",WS_POPUP,0,0,100,30,w,nullptr,instance,nullptr);}
#endif
for(int i=0;i<11;i++){e->toolbar[i]=CreateWindowW(L"BUTTON",optionLabels[i],WS_CHILD|WS_VISIBLE|BS_OWNERDRAW|WS_TABSTOP,0,0,10,10,w,(HMENU)(INT_PTR)(500+i),instance,nullptr);SetWindowSubclass(e->toolbar[i],toolbarHover,3,i);}e->title=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,12,51,100,26,w,(HMENU)41,instance,nullptr);if(e->title)SetWindowSubclass(e->title,titleCopyProc,5,0);e->tasks=CreateWindowW(L"LISTBOX",L"",WS_CHILD|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,0,0,10,10,w,(HMENU)42,instance,nullptr);e->taskInput=CreateWindowW(L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL|WS_TABSTOP,0,0,10,10,w,(HMENU)44,instance,nullptr);SendMessageW(e->taskInput,EM_SETCUEBANNER,TRUE,(LPARAM)L"Type a task…");SendMessageW(e->taskInput,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(7,5));e->scroll=CreateWindowW(L"KapoySticky.Scroll",L"",WS_CHILD,0,0,8,10,w,nullptr,instance,nullptr);SetWindowSubclass(e->edit,scrollTargetProc,2,0);SetWindowSubclass(e->tasks,scrollTargetProc,2,0);e->add=CreateWindowW(L"BUTTON",L"+ Add item",WS_CHILD|BS_OWNERDRAW|WS_TABSTOP,0,0,10,10,w,(HMENU)43,instance,nullptr);for(auto h:{e->title,e->tasks,e->add,e->taskInput})SendMessageW(h,WM_SETFONT,(WPARAM)font,TRUE);SetWindowTextW(e->title,wide(str(store->notes[e->index],"Title","Untitled")).c_str());SendMessageW(e->edit,WM_SETFONT,(WPARAM)font,TRUE);ShowScrollBar(e->tasks,SB_VERT,FALSE);SendMessageW(e->edit,EM_SETUNDOLIMIT,100,0);SendMessageW(e->edit,EM_EXLIMITTEXT,0,8*1024*1024);SendMessageW(e->edit,EM_SETEVENTMASK,0,ENM_CHANGE|ENM_LINK);SendMessageW(e->edit,EM_AUTOURLDETECT,TRUE,0);SendMessageW(e->edit,EM_SETEDITSTYLE,SES_EXTENDBACKCOLOR,SES_EXTENDBACKCOLOR);auto& n=store->notes[e->index];e->checklist=flag(n,"ChecklistMode",str(n,"Text").empty()&&n.contains("Tasks")&&n["Tasks"].is_array()&&!n["Tasks"].empty());mode(*e);applyColor(*e);if(store->notes[e->index].contains("NoteFontSize")||store->notes[e->index].contains("NoteFontFamily"))applyNoteFont(*e);applyOpacity(*e);applyEditorScale(*e);resize(*e);return 0;}
 case WM_NCCALCSIZE:return 0;
 case WM_NCPAINT:return 0;
 case WM_NCACTIVATE:return TRUE;
 case WM_CONTEXTMENU:if(e){noteTools(*e);return 0;}break;
 case WM_NCLBUTTONDBLCLK:if(e&&wp==HTCAPTION){toggleCollapse(*e);return 0;}break;
 case WM_NCHITTEST:{POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(w,&p);RECT r;GetClientRect(w,&r);if(e){p.x=e->logical(p.x);p.y=e->logical(p.y);r.right=e->logical(r.right);r.bottom=e->logical(r.bottom);}bool l=p.x<5,t=p.y<5,rr=p.x>=r.right-5,b=p.y>=r.bottom-5;if(t&&l)return HTTOPLEFT;if(t&&rr)return HTTOPRIGHT;if(b&&l)return HTBOTTOMLEFT;if(b&&rr)return HTBOTTOMRIGHT;if(l)return HTLEFT;if(rr)return HTRIGHT;if(t)return HTTOP;if(b)return HTBOTTOM;if(p.y<38&&p.x>36&&p.x<r.right-62)return HTCAPTION;return HTCLIENT;}
 case WM_NCLBUTTONDOWN:if(wp>=HTLEFT&&wp<=HTBOTTOMRIGHT){SetWindowLongPtrW(w,GWL_STYLE,GetWindowLongPtrW(w,GWL_STYLE)|WS_THICKFRAME);auto ret=DefWindowProcW(w,msg,wp,lp);SetWindowLongPtrW(w,GWL_STYLE,GetWindowLongPtrW(w,GWL_STYLE)&~WS_THICKFRAME);SetWindowPos(w,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);return ret;}break;
 case WM_GETMINMAXINFO:{auto info=(MINMAXINFO*)lp;UINT dpi=e?e->dpi:96;
 int h=e&&e->tucked?82+headerDelta(*e):200+(e?std::max(0,headerDelta(*e)+footerDelta(*e)):0);
 info->ptMinTrackSize={dpiPixels(260,dpi),dpiPixels(h,dpi)};info->ptMaxTrackSize={dpiPixels(1000,dpi),dpiPixels(1000,dpi)};return 0;}
 case WM_DPICHANGED:if(e&&lp&&e->edit&&e->tasks&&!e->dpiBusy&&LOWORD(wp)>=48&&LOWORD(wp)<=768){
  RECT target=*(RECT*)lp;
  if(target.right<=target.left||target.bottom<=target.top)return 0;
  e->dpiBusy=true;hideHover(*e);e->dpi=LOWORD(wp);
  if(e->tucked)target.bottom=target.top+e->px(82+headerDelta(*e));
  applyEditorScale(*e);
  if(!IsIconic(w)){
   RECT work{};if(noteWorkArea(target,work))target=fitNoteToWorkArea(target,work);
   SetWindowPos(w,nullptr,target.left,target.top,target.right-target.left,target.bottom-target.top,SWP_NOACTIVATE|SWP_NOZORDER);
   updateNoteRegion(*e);resize(*e);
  }else e->fitAfterRestore=true;
  e->dpiBusy=false;return 0;
 }break;
 case WM_SIZE:if(e)hideHover(*e);if(e&&e->edit&&wp!=SIZE_MINIMIZED){updateNoteRegion(*e);resize(*e);queueDisplayFit(*e);}return 0;
 case WM_APP+14:if(e){e->displayFitQueued=false;if(e->fitAfterRestore)fitNoteToCurrentDisplay(w);}return 0;
 case WM_ENTERSIZEMOVE:if(e){hideHover(*e);e->moving=true;}return 0;
 case WM_MOVING:if(e){const int snap=snapDistance(w);auto r=(RECT*)lp;MONITORINFO mi{sizeof(mi)};if(GetMonitorInfoW(MonitorFromRect(r,MONITOR_DEFAULTTONEAREST),&mi)){int dx=0,dy=0;if(abs(r->left-mi.rcWork.left)<=snap)dx=mi.rcWork.left-r->left;else if(abs(r->right-mi.rcWork.right)<=snap)dx=mi.rcWork.right-r->right;if(abs(r->top-mi.rcWork.top)<=snap)dy=mi.rcWork.top-r->top;else if(abs(r->bottom-mi.rcWork.bottom)<=snap)dy=mi.rcWork.bottom-r->bottom;OffsetRect(r,dx,dy);}}return TRUE;
 case WM_ACTIVATE:if(e&&LOWORD(wp)==WA_INACTIVE){hideHover(*e);if(hub)PostMessageW(hub,WM_APP+40,0,0);}break;
 case WM_EXITSIZEMOVE:if(e){e->moving=false;SendMessageW(w,WM_APP+13,0,0);queueDisplayFit(*e);}return 0;
 case WM_WINDOWPOSCHANGED:{auto result=DefWindowProcW(w,msg,wp,lp);auto pos=(WINDOWPOS*)lp;if(e&&(pos->flags&SWP_SHOWWINDOW))queueDisplayFit(*e);if(e&&!e->loading&&!e->moving&&!(pos->flags&SWP_NOMOVE&&pos->flags&SWP_NOSIZE))PostMessageW(w,WM_APP+13,0,0);return result;}
 case WM_APP+13:if(e&&!e->loading&&!IsIconic(w)&&!exiting){RECT r{};GetWindowRect(w,&r);auto& n=store->notes[e->index];int width=e->logical(r.right-r.left),height=e->logical(r.bottom-r.top);if(width>=260&&(e->tucked||height>=200)){bool changed=num(n,"X",100)!=r.left||num(n,"Y",100)!=r.top||num(n,"Width",330)!=width||(!e->tucked&&num(n,"Height",310)!=height);if(changed){n["X"]=r.left;n["Y"]=r.top;n["Width"]=width;if(!e->tucked)n["Height"]=height;mark();}}}return 0;
 case WM_DRAWITEM:{auto d=(DRAWITEMSTRUCT*)lp;if(d->CtlType==ODT_BUTTON){if(e&&d->CtlID>=500&&d->CtlID<=510){int i=d->CtlID-500;auto c=color(str(store->notes[e->index],"Color","#F9E4AC"));Graphics g(d->hDC);g.SetSmoothingMode(SmoothingModeAntiAlias);SolidBrush bg(gc(paper(c)));g.FillRectangle(&bg,d->rcItem.left,d->rcItem.top,d->rcItem.right-d->rcItem.left,d->rcItem.bottom-d->rcItem.top);bool favorite=i==6&&noteLocked(*e);if((d->itemState&ODS_SELECTED)||e->hoverLevel[i]>0||favorite){auto accent=noteAccent(c);if(favorite)accent=CozyUI::darkTheme?RGB(25,21,33):RGB(GetRValue(accent)*77/100,GetGValue(accent)*77/100,GetBValue(accent)*77/100);if(d->itemState&ODS_SELECTED)accent=CozyUI::darkTheme?RGB(std::min(255,GetRValue(accent)+20),std::min(255,GetGValue(accent)+20),std::min(255,GetBValue(accent)+20)):RGB(GetRValue(accent)*85/100,GetGValue(accent)*85/100,GetBValue(accent)*85/100);if(!favorite&&!(d->itemState&ODS_SELECTED))accent=mixColor(paper(c),accent,e->hoverLevel[i]);SolidBrush hi(gc(accent));CozyUI::rounded(g,RectF(d->rcItem.left+2.f,d->rcItem.top+2.f,(float)(d->rcItem.right-d->rcItem.left)-4,(float)(d->rcItem.bottom-d->rcItem.top)-4),6,hi);}auto state=g.Save();float scale=e->dpi/96.f;g.ScaleTransform(scale,scale);drawIcon(g,i==6&&!favorite?12:i,(d->rcItem.left+d->rcItem.right)/(2.f*scale),(d->rcItem.top+d->rcItem.bottom)/(2.f*scale),(d->itemState&ODS_DISABLED)?Color(255,150,145,145):gc(ink(c)));g.Restore(state);if(d->itemState&ODS_FOCUS){Pen ring(gc(ink(c)),1.f);ring.SetDashStyle(DashStyleDot);g.DrawRectangle(&ring,d->rcItem.left+3.f,d->rcItem.top+3.f,(float)(d->rcItem.right-d->rcItem.left)-6,(float)(d->rcItem.bottom-d->rcItem.top)-6);}return TRUE;}if(e&&d->hwndItem==e->add){
 CozyUI::button(d->hDC,d->rcItem,L"",false,false,(d->itemState&ODS_SELECTED)!=0,(d->itemState&ODS_FOCUS)!=0,gc(paper(color(str(store->notes[e->index],"Color")))));
 Graphics g(d->hDC);CozyUI::text(g,getText(e->add).c_str(),RectF(0,0,float(d->rcItem.right),float(d->rcItem.bottom)),float(e->px(14)),false,CozyUI::ink,true);return TRUE;}
 CozyUI::paintButton(d,false,false,e?gc(paper(color(str(store->notes[e->index],"Color")))):CozyUI::cream);return TRUE;}break;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:if(e){auto c=color(str(store->notes[e->index],"Color"));SetTextColor((HDC)wp,ink(c));SetBkColor((HDC)wp,(HWND)lp==e->title?noteAccent(c):paper(c));SetDCBrushColor((HDC)wp,(HWND)lp==e->title?noteAccent(c):paper(c));return (LRESULT)GetStockObject(DC_BRUSH);}break;
 case WM_COMMAND:if(e&&!e->loading){if(LOWORD(wp)>=500&&LOWORD(wp)<=510&&HIWORD(wp)==BN_CLICKED){toolbarAction(*e,LOWORD(wp)-500);return 0;}auto& n=store->notes[e->index];if(noteLocked(*e)&&(LOWORD(wp)==41||LOWORD(wp)==42||LOWORD(wp)==43||LOWORD(wp)==1))return 0;if(LOWORD(wp)==41&&HIWORD(wp)==EN_KILLFOCUS){e->lastTitleEdit=0;}else if(LOWORD(wp)==41&&HIWORD(wp)==EN_CHANGE){auto title=utf8(getText(e->title));if(title==str(n,"Title"))return 0;auto now=GetTickCount64();bool newRevision=!e->lastTitleEdit||now-e->lastTitleEdit>=3000;auto before=newRevision?noteRevision(n):json();n["Title"]=std::move(title);if(newRevision)recordRevision(n,before);e->lastTitleEdit=now;mark();refreshList();}else if(LOWORD(wp)==42&&HIWORD(wp)==LBN_SELCHANGE&&e->taskDrag<0){auto i=SendMessageW(e->tasks,LB_GETCURSEL,0,0);if(i>=0&&n.contains("Tasks")&&size_t(i)<n["Tasks"].size()){auto before=noteRevision(n);auto& t=n["Tasks"][i];t["Done"]=!flag(t,"Done");recordRevision(n,before);taskRows(*e);updateScroll(*e);mark();}}else if(LOWORD(wp)==43){auto text=getText(e->edit);if(!n.contains("Tasks")||!n["Tasks"].is_array())n["Tasks"]=json::array();auto item=getText(e->taskInput);if(item.find_first_not_of(L" \t\r\n")==std::wstring::npos){SetFocus(e->taskInput);return 0;}auto before=noteRevision(n);if(e->taskEdit>=0&&size_t(e->taskEdit)<n["Tasks"].size()){n["Tasks"][e->taskEdit]["Text"]=utf8(item);}else n["Tasks"].push_back({{"Text",utf8(item)},{"Done",false}});recordRevision(n,before);e->taskEdit=-1;SetWindowTextW(e->add,L"+ Add item");SetWindowTextW(e->taskInput,L"");taskRows(*e);updateScroll(*e);SetFocus(e->taskInput);mark();}else if(LOWORD(wp)==1&&HIWORD(wp)==EN_CHANGE){e->modified=true;mark();}}return 0;
 case WM_LBUTTONUP:if(e){RECT r;GetClientRect(w,&r);int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);x=e->logical(x);y=e->logical(y);r.right=e->logical(r.right);if(y<38){if(x<38){auto& n=store->notes[e->index];n["Pinned"]=false;n["Favorite"]=!flag(n,"Favorite",false);mark();InvalidateRect(w,nullptr,FALSE);InvalidateRect(e->toolbar[6],nullptr,FALSE);refreshList();}else if(x>r.right-30)DestroyWindow(w);else if(x>r.right-62){toggleCollapse(*e);}}}return 0;
 case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);if(e){RECT r;GetClientRect(w,&r);auto c=color(str(store->notes[e->index],"Color","#F9E4AC"));HDC mem=CreateCompatibleDC(dc);HBITMAP bitmap=mem&&r.right>0&&r.bottom>0?CreateCompatibleBitmap(dc,r.right,r.bottom):nullptr;auto old=bitmap?SelectObject(mem,bitmap):nullptr;bool buffered=old&&old!=HGDI_ERROR;{Graphics g(buffered?mem:dc);g.SetSmoothingMode(SmoothingModeAntiAlias);SolidBrush bg(gc(paper(c))),head(gc(noteAccent(c))),fg(gc(ink(c)));g.FillRectangle(&bg,0,0,(INT)r.right,(INT)r.bottom);int hd=headerDelta(*e),fd=footerDelta(*e);if(!e->tucked&&(checklistGradientEnabled(*e)||readingGradient(*e))){auto body=checklistBodyBounds(*e);fillChecklistGradient(g,c,body,body);}auto state=g.Save();float scale=e->dpi/96.f;g.ScaleTransform(scale,scale);
 RECT physical=r;r.right=e->logical(r.right);r.bottom=e->logical(r.bottom);
 g.FillRectangle(&head,0,0,(INT)r.right,79+hd);if(flag(store->notes[e->index],"GradientHeader")){auto a=noteAccent(c);auto b=CozyUI::darkTheme||dark(c)?RGB(GetRValue(a)*65/100,GetGValue(a)*65/100,GetBValue(a)*65/100):RGB((GetRValue(a)+255)/2,(GetGValue(a)+255)/2,(GetBValue(a)+255)/2);LinearGradientBrush gradient(RectF(0,0,(float)std::max(1L,r.right),(float)(49+hd)),gc(b),gc(a),LinearGradientModeVertical);g.FillRectangle(&gradient,0,0,(INT)r.right,49+hd);}Pen p(gc(ink(c)),1.5f);if(flag(store->notes[e->index],"Favorite")){PointF star[10];for(int k=0;k<10;k++){float a=-1.5707963f+k*.6283185f,rad=k%2?3.1f:7.f;star[k]=PointF(18+rad*cosf(a),19+rad*sinf(a));}g.FillPolygon(&fg,star,10);}else drawIcon(g,11,18,19,gc(ink(c)));line(g,p,r.right-57,13,r.right-57,25);line(g,p,r.right-53,19,r.right-43,19);line(g,p,r.right-53,19,r.right-48,14);line(g,p,r.right-53,19,r.right-48,24);line(g,p,r.right-20,14,r.right-10,24);line(g,p,r.right-10,14,r.right-20,24);int mascot=std::min(48+std::min(0,hd),std::clamp(num(store->notes[e->index],"CompanionSize",companionSize),24,48));if(flag(store->notes[e->index],"ShowCompanion",companionVisible))CozyMood::draw(g,(float)r.right/2-mascot/2.f,5.f,(float)mascot,CozyMood::index(store->notes[e->index]),gc(ink(c)),CozyMood::animal(store->notes[e->index]));Pen divider(CozyUI::darkTheme?CozyUI::border:Color(255,200,183,165),1);g.DrawLine(&divider,0,79+hd,(INT)r.right,79+hd);if(!e->tucked){g.DrawLine(&divider,0,(INT)r.bottom-40-fd,(INT)r.right,(INT)r.bottom-40-fd);if(!e->liveStats.empty()){
 g.ResetTransform();CozyUI::text(g,e->liveStats.c_str(),RectF(float(e->px(12)),float(physical.bottom-e->px((e->checklist?95:57)+fd)),float(std::max(1L,physical.right-e->px(24))),float(e->px(16))),float(e->px(11)),false,gc(ink(c)),true);g.ScaleTransform(scale,scale);}if(e->checklist){SolidBrush input(gc(paper(c)));Pen outline(gc(ink(c)),0.65f);CozyUI::rounded(g,RectF(10,(float)r.bottom-78-fd,(float)std::max(1L,r.right-118),34),7,input,&outline);}}g.Restore(state);}if(buffered){const RECT& dirty=ps.rcPaint;BitBlt(dc,dirty.left,dirty.top,dirty.right-dirty.left,dirty.bottom-dirty.top,mem,dirty.left,dirty.top,SRCCOPY);SelectObject(mem,old);}if(bitmap)DeleteObject(bitmap);if(mem)DeleteDC(mem);}EndPaint(w,&ps);return 0;}
 case WM_CLOSE:DestroyWindow(w);return 0;
 case WM_DESTROY:if(optionOwner==w&&optionWindow)DestroyWindow(optionWindow);if(e){if(e->toolbarTips){DestroyWindow(e->toolbarTips);e->toolbarTips=nullptr;}if(IsWindow(e->edit))capture(*e);if(!exiting){store->notes[e->index]["Hidden"]=true;mark();}}return 0;
 case WM_NCDESTROY:editors.erase(w);return DefWindowProcW(w,msg,wp,lp);
 }return DefWindowProcW(w,msg,wp,lp);}
static void showNote(size_t index,bool activate){WindowDpiScope noteContext;if(loadingStore||loadError||index>=store->notes.size())return;trace("opening note");for(auto& [w,e]:editors)if(e->index==index){if(activate){if(IsIconic(w))ShowWindow(w,SW_RESTORE);else ShowWindow(w,SW_SHOW);SetForegroundWindow(w);}else {if(IsIconic(w)||!IsWindowVisible(w))ShowWindow(w,SW_SHOWNOACTIVATE);SetWindowPos(w,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);}return;}if(!ensureRichEdit()){MessageBoxW(listWindow?listWindow:hub,L"The Windows Rich Edit component could not be loaded. Your saved notes are unchanged.",L"Kapoy Sticky",MB_OK|MB_ICONERROR);return;}auto& n=store->notes[index];int x=num(n,"X",100),y=num(n,"Y",100),width=std::clamp(num(n,"Width",330),260,1000),height=std::clamp(num(n,"Height",310),200,1000);RECT a{x,y,x+width,y+height};RECT work{};auto fitted=noteWorkArea(a,work)?fitNoteToWorkArea(a,work):a;x=fitted.left;y=fitted.top;width=fitted.right-fitted.left;height=fitted.bottom-fitted.top;auto e=new Editor{};e->index=index;HWND w=CreateWindowExW(WS_EX_APPWINDOW,cls,L"Kapoy Sticky",WS_POPUP|WS_CLIPCHILDREN,x,y,width,height,nullptr,nullptr,instance,e);if(!w)return;
 if(e->dpi!=96){RECT scaled{x,y,x+e->px(width),y+e->px(height)};
 if(noteWorkArea(scaled,work))scaled=fitNoteToWorkArea(scaled,work);
 SetWindowPos(w,nullptr,scaled.left,scaled.top,scaled.right-scaled.left,scaled.bottom-scaled.top,SWP_NOACTIVATE|SWP_NOZORDER);}
 n["Hidden"]=false;FILETIME ft{};GetSystemTimeAsFileTime(&ft);ULARGE_INTEGER stamp{};stamp.LowPart=ft.dwLowDateTime;stamp.HighPart=ft.dwHighDateTime;n["LastOpened"]=static_cast<long long>(stamp.QuadPart);mark();int rounding=2;DwmSetWindowAttribute(w,33,&rounding,sizeof(rounding));SendMessageW(w,WM_SETICON,ICON_BIG,(LPARAM)icon);SendMessageW(w,WM_SETICON,ICON_SMALL,(LPARAM)icon);ShowWindow(w,activate?SW_SHOWNORMAL:SW_SHOWNOACTIVATE);if(!activate)SetWindowPos(w,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);trace("note visible");}
static void flush(){try{for(auto& [w,e]:editors)capture(*e);save();}catch(...){dirty=true;saveFailed=true;if(!dirtySince)dirtySince=GetTickCount64();SetTimer(hub,1,2000,nullptr);}}
static bool finalSave(){if(loadingStore||loadError)return true;try{for(auto& [w,e]:editors)capture(*e);finishSave();if(dirty){store->backupRetention=backupRetention;store->save();dirty=false;dirtySince=0;saveFailed=false;}return !dirty&&!saveFailed;}catch(...){dirty=true;saveFailed=true;return false;}}
static void quit(){if(!finalSave()){showUpdateDialog(L"Unable to save notes",L"Free disk space or check folder permissions before exiting. Your notes remain open.");return;}closeApplication();}
static void closeApplication(){exiting=true;if(settingsWindow)DestroyWindow(settingsWindow);if(creation)DestroyWindow(creation);if(listWindow)DestroyWindow(listWindow);while(!editors.empty())DestroyWindow(editors.begin()->first);DestroyWindow(hub);}
static LRESULT CALLBACK hubProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){switch(msg){case WM_APP+40:enforceDesktopStack(GetForegroundWindow());return 0;case WM_DISPLAYCHANGE:for(auto& entry:editors)fitNoteToCurrentDisplay(entry.first);return 0;case WM_SETTINGCHANGE:if(wp==SPI_SETWORKAREA)for(auto& entry:editors)fitNoteToCurrentDisplay(entry.first);if(followSystemTheme&&systemDark()!=CozyUI::darkTheme)applyTheme(systemDark());return 0;case WM_TIMER:if(wp==25){KillTimer(w,25);quit();return 0;}if(wp==24){KillTimer(w,24);updateReminderAt=0;notifiedTag.clear();checkUpdates(false);return 0;}if(wp==23){if(!loadingStore&&!loadError&&!saveJob.valid()&&store){StoreNative snapshot(store->path);snapshot.backupRetention=backupRetention;saveJob=std::async(std::launch::async,[snapshot=std::move(snapshot)]() mutable {try{snapshot.dailyBackup();}catch(...){}});SetTimer(hub,1,650,nullptr);}return 0;}if(wp==22){reminderTick();return 0;}if(wp==19){pollInstall();return 0;}if(wp==18){pollDownload();return 0;}if(wp==15){pollUpdates();return 0;}if(wp==21||wp==26){
 KillTimer(w,wp);
 // Register shortcuts after the first windows have opened. Keep the updater's
 // cleanup delay independent so that it cannot race a replacement in progress.
 try{std::thread([cleanup=wp==21]{
  SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
  if(cleanup){KapoyUpdates::cleanup();return;}
  try{maintainJumpTasks();}catch(...){OutputDebugStringW(L"Kapoy Sticky taskbar setup failed");}
 }).detach();}catch(...){OutputDebugStringW(L"Kapoy Sticky maintenance thread unavailable");}
 return 0;
}if(wp==16){KillTimer(w,16);checkUpdates(false);SetTimer(w,17,21600000,nullptr);return 0;}if(wp==17){SetTimer(hub,17,21600000,nullptr);checkUpdates(false);return 0;}if(wp==20){if(loadingStore||loadError||updateDialog)return 0;auto interval=updateMarkerPollInterval(GetTickCount64()-updateMarkerStarted);if(interval!=updateMarkerInterval&&SetTimer(w,20,interval,nullptr))updateMarkerInterval=interval;try{static const auto dir=store->path.parent_path()/L"updates";static const auto failure=dir/L"failure.flag";if(fs::exists(failure)){if(consumeUpdateMarker(failure)){notesMenu(hub);showUpdateDialog(L"Update not installed",L"The previous verified application has been reopened. Your notes remain available. Check for updates again to retry.");}return 0;}auto marker=dir/L"success.flag";if(fs::exists(marker)){if(consumeUpdateMarker(marker)){NOTIFYICONDATAW ni{sizeof(ni)};ni.hWnd=hub;ni.uID=1;ni.uFlags=NIF_INFO;wcscpy_s(ni.szInfoTitle,L"Kapoy Sticky updated");wcscpy_s(ni.szInfo,L"Update installed successfully.");ni.dwInfoFlags=NIIF_INFO;Shell_NotifyIconW(NIM_MODIFY,&ni);notesMenu(hub);showUpdateDialog(L"Updated successfully",L"Kapoy Sticky has been updated to v2.8.0.");KillTimer(w,20);}}}catch(...){}return 0;}if(wp==11){if(smokeCycles++==2){smokeGdiBaseline=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);smokeUserBaseline=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);}for(auto& [hw,ed]:editors){InvalidateRect(hw,nullptr,FALSE);updateScroll(*ed);}notesMenu(hub);if(listWindow){SetWindowTextW(searchBox,L"Smoke companion");cozySmokeOk=cozySmokeOk&&listIds.size()==1;SetWindowTextW(searchBox,L"");DestroyWindow(listWindow);}return 0;}if(wp==10){if(!loadJob.valid()||loadJob.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready)return 0;KillTimer(w,10);try{store=loadJob.get();loadingStore=false;bool legacyPins=false;for(auto& n:store->notes)if(flag(n,"Pinned",false)){n["Pinned"]=false;legacyPins=true;}if(legacyPins)mark();if(migratePinnedDefault)persistSettings();trace("storage loaded");refreshList();if(pendingAction){auto a=pendingAction;pendingAction=0;runAction(a);}else if(!startInTray){for(auto i:startupNotes(store->notes))if(!flag(store->notes[i],"Hidden"))showNote(i,false);}}catch(...){loadingStore=false;loadError=true;trace("storage load failed");refreshList();}
 if(!smoke)SetTimer(w,26,2000,nullptr);
 return 0;}if(wp==9){heartbeat=GetTickCount64();if(!smoke&&!editors.empty())enforceDesktopStack(GetForegroundWindow());return 0;}if(wp==3){KillTimer(w,3);if(smoke&&editors.empty()&&listWindow){smokeCheck("deferredEditorEngine",richEditModule==nullptr);restoreStartup();smokeCheck("editorEngineLoadsOnDemand",richEditModule!=nullptr);}if(!editors.empty()){auto& e=*editors.begin()->second;{auto& n=store->notes[e.index];n["GradientBody"]=true;SetWindowTextW(e.edit,L"Reading preview test");SendMessageW(e.edit,EM_SETSEL,0,0);
 smokeCheck("richEditorDpiRoundTrip",verifyEditorDpi(e));auto before=getRtf(e.edit);bool pixels=false;auto dc=GetDC(e.edit);
 bool rendered=paintReadingGradient(e,dc,&pixels);if(dc)ReleaseDC(e.edit,dc);
 smokeCheck("richEditGradientPixels",rendered&&pixels);
 smokeCheck("richEditGradientPreservesRtf",before==getRtf(e.edit));
 SetFocus(e.edit);smokeCheck("richEditGradientFallback",!readingGradient(e)&&!checklistGradientEnabled(e));
 SetFocus(e.title);SendMessageW(e.edit,EM_SETSEL,0,4);
 smokeCheck("richEditGradientSelectionFallback",!readingGradient(e));
 SendMessageW(e.edit,EM_SETSEL,0,0);smokeCheck("richEditGradientOnBlur",readingGradient(e));
 RedrawWindow(e.edit,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
 n.erase("GradientBody");}SetWindowTextW(e.edit,L"Responsiveness regression test");e.modified=true;{SendMessageW(e.edit,EM_SETSEL,0,5);workspaceFormat(e,1);CHARFORMAT2W formatCheck{};formatCheck.cbSize=sizeof(formatCheck);SendMessageW(e.edit,EM_GETCHARFORMAT,SCF_SELECTION,(LPARAM)&formatCheck);{auto fixture=newNote();scheduleReminder(fixture,1000,15,0);smokeCheck("reminderOneShot",!advanceReminder(fixture,1899)&&advanceReminder(fixture,1900)&&flag(fixture,"ReminderPending")&&reminderNumber(fixture,"ReminderDue")==0);scheduleReminder(fixture,1000,15,1440);smokeCheck("reminderRecurring",advanceReminder(fixture,1900)&&reminderNumber(fixture,"ReminderDue")==88300);fixture["ReminderSnooze"]=2000;smokeCheck("reminderSnooze",advanceReminder(fixture,2000)&&reminderNumber(fixture,"ReminderSnooze")==0);}smokeCheck("textHighlight",(formatCheck.dwMask&CFM_BACKCOLOR)&&!(formatCheck.dwEffects&CFE_AUTOBACKCOLOR));workspaceFormat(e,1);workspaceFormat(e,5);PARAFORMAT2 para{};para.cbSize=sizeof(para);SendMessageW(e.edit,EM_GETPARAFORMAT,0,(LPARAM)&para);smokeCheck("paragraphAlignment",para.wAlignment==PFA_CENTER);workspaceFormat(e,4);SendMessageW(e.edit,EM_SETSEL,-1,-1);for(int i=0;i<11;i++)cozySmokeOk=cozySmokeOk&&IsWindow(e.toolbar[i])&&IsWindowEnabled(e.toolbar[i]);
#ifdef KAPOY_RUST_CORE
 smokeCheck("hoverWindowDeferred",e.toolbarTips==nullptr);
#endif
 bool labelsOk=true,inputOk=true,paintOk=true;
 HWND firstLabel=nullptr;
 for(int i=0;i<11;i++){
  const HWND focusBefore=GetFocus();
  const auto paints=labelPaintCount;
  bool shown=showHover(e,i);
  if(!i)firstLabel=e.toolbarTips;
  if(!shown||!IsWindow(e.toolbarTips)){labelsOk=false;break;}
  UpdateWindow(e.toolbarTips);
  paintOk=paintOk&&labelPaintCount>paints;
  labelsOk=labelsOk&&e.toolbarTips==firstLabel&&getText(e.toolbarTips)==hoverName(e,i);
  inputOk=inputOk&&GetFocus()==focusBefore&&GetWindow(e.toolbarTips,GW_OWNER)==e.w
    &&SendMessageW(e.toolbarTips,WM_MOUSEACTIVATE,(WPARAM)e.w,0)==MA_NOACTIVATE
    &&SendMessageW(e.toolbarTips,WM_NCHITTEST,0,0)==HTTRANSPARENT;
  hideHover(e);
  labelsOk=labelsOk&&!IsWindowVisible(e.toolbarTips);
 }
 smokeCheck("hoverNativePaint",paintOk&&labelsOk);
 smokeCheck("hoverPreservesInput",inputOk&&labelsOk);
 smokeCheck("allElevenHoverLabels",labelsOk);
 {RECT before{},after{};GetWindowRect(e.w,&before);bool shown=showHover(e,0);
 bool valid=false;{WindowDpiScope scope;RECT label{};GetWindowRect(e.toolbarTips,&label);
 MONITORINFO monitor{sizeof(monitor)};RECT clipped{};
 valid=shown&&GetMonitorInfoW(MonitorFromWindow(e.toolbarTips,MONITOR_DEFAULTTONEAREST),&monitor)
 &&IntersectRect(&clipped,&label,&monitor.rcWork)&&EqualRect(&label,&clipped)
 &&label.bottom-label.top>=dpiPixels(30,windowDpi(e.toolbarTips));}
 SendMessageW(e.toolbarTips,WM_DPICHANGED,MAKELONG(144,144),(LPARAM)&before);
 GetWindowRect(e.w,&after);smokeCheck("hoverDpiBounds",valid);
 smokeCheck("hoverDpiChangePreservesNote",!IsWindowVisible(e.toolbarTips)&&EqualRect(&before,&after));}{auto before=getText(e.edit);std::wstring sample;for(int i=0;i<80;i++)sample+=L"Selection and scrolling regression line\r\n";SetWindowTextW(e.edit,sample.c_str());SendMessageW(e.edit,EM_SETSEL,0,-1);SendMessageW(e.edit,EM_SCROLLCARET,0,0);for(int i=0;i<100;i++)updateScroll(e);CHARRANGE selection{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&selection);smokeCheck("singleNativeTextScrollbar",!IsWindowVisible(e.scroll)&&(GetWindowLongPtrW(e.edit,GWL_STYLE)&WS_VSCROLL));smokeCheck("scrollRefreshPreservesSelection",selection.cpMin==0&&selection.cpMax>0);{auto& n=store->notes[e.index];n["ThemedTextScroll"]=true;updateScroll(e);CHARRANGE after{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&after);smokeCheck("themedScrollbarOverlay",IsWindowVisible(e.scroll)&&(GetWindowLongPtrW(e.edit,GWL_STYLE)&WS_VSCROLL)&&after.cpMin==selection.cpMin&&after.cpMax==selection.cpMax);n.erase("ThemedTextScroll");resize(e);smokeCheck("nativeScrollbarFallback",!IsWindowVisible(e.scroll));}SetWindowTextW(e.edit,before.c_str());SendMessageW(e.edit,EM_SETSEL,0,0);}for(auto dims:{POINT{260,200},POINT{330,310},POINT{600,700},POINT{1000,1000},POINT{330,310}}){SetWindowPos(e.w,nullptr,0,0,dims.x,dims.y,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);smokeCheck("resize_"+std::to_string(dims.x)+"x"+std::to_string(dims.y),noteLayoutValid(e));}SendMessageW(e.w,WM_LBUTTONUP,0,MAKELPARAM(18,19));cozySmokeOk=cozySmokeOk&&flag(store->notes[e.index],"Favorite");SendMessageW(e.toolbar[6],BM_CLICK,0,0);smokeCheck("noteLock",noteLocked(e)&&(GetWindowLongPtrW(e.edit,GWL_STYLE)&ES_READONLY)&&(GetWindowLongPtrW(e.title,GWL_STYLE)&ES_READONLY)&&!IsWindowEnabled(e.add));smokeCheck("lockDoesNotChangeFavorite",flag(store->notes[e.index],"Favorite"));{auto& n=store->notes[e.index];n["Opacity"]=80;applyOpacity(e);BYTE alpha=0;DWORD flags=0;smokeCheck("noteOpacity",GetLayeredWindowAttributes(e.w,nullptr,&alpha,&flags)&&alpha==204&&(flags&LWA_ALPHA));n["Opacity"]=100;applyOpacity(e);smokeCheck("opaqueRestored",!(GetWindowLongPtrW(e.w,GWL_EXSTYLE)&WS_EX_LAYERED));n["MinimalToolbar"]=true;resize(e);smokeCheck("minimalToolbar",IsWindowVisible(e.toolbar[0])&&!IsWindowVisible(e.toolbar[1])&&IsWindowVisible(e.toolbar[10]));n["MinimalToolbar"]=false;resize(e);}smokeCheck("dynamicLockLabel",std::wstring(hoverName(e,6))==L"Unlock note");SendMessageW(e.toolbar[6],BM_CLICK,0,0);smokeCheck("noteUnlock",!noteLocked(e)&&!(GetWindowLongPtrW(e.edit,GWL_STYLE)&ES_READONLY)&&IsWindowEnabled(e.add));{auto original=getText(e.edit);SetWindowTextW(e.edit,L"Hello search world");SendMessageW(e.edit,EM_SETSEL,0,0);smokeCheck("findInsideNote",findInNote(e,L"SEARCH")&&!findInNote(e,L"not present"));CHARRANGE hit{};SendMessageW(e.edit,EM_EXGETSEL,0,(LPARAM)&hit);smokeCheck("findSelection",hit.cpMin==6&&hit.cpMax==12);smokeCheck("replaceRichText",replaceInNote(e,L"SEARCH",L"found",true)==1&&getText(e.edit)==L"Hello found world");{auto& n=store->notes[e.index];n["ToolbarOrder"]=json::array({6,0,10});resize(e);smokeCheck("customToolbarOrder",noteLayoutValid(e)&&toolbarOrder(n).front()==6);setToolbarFade(e,0,100);for(int k=0;k<5;k++)SendMessageW(e.toolbar[0],WM_TIMER,2,0);smokeCheck("hoverTransitionIn",e.hoverLevel[0]==100);setToolbarFade(e,0,0);for(int k=0;k<5;k++)SendMessageW(e.toolbar[0],WM_TIMER,2,0);smokeCheck("hoverTransitionOut",e.hoverLevel[0]==0);n["HiddenToolbarMask"]=1<<1;n["HeaderHeight"]=96;n["ToolbarHeight"]=40;resize(e);smokeCheck("customToolbarDimensions",noteLayoutValid(e)&&!IsWindowVisible(e.toolbar[1])&&IsWindowVisible(e.toolbar[6])&&IsWindowVisible(e.toolbar[8])&&IsWindowVisible(e.toolbar[10]));n.erase("HiddenToolbarMask");n.erase("HeaderHeight");n.erase("ToolbarHeight");resize(e);n.erase("ToolbarOrder");resize(e);n["LiveStats"]=true;updateLiveStats(e);smokeCheck("liveWordCount",e.liveStats==L"3 words · 17 chars");n.erase("LiveStats");updateLiveStats(e);resize(e);noteHistory(e);bool shown=false;for(auto& entry:historyViews)if(GetWindow(entry.first,GW_OWNER)==e.w){auto h=entry.first;shown=IsWindowVisible(h)&&GetDlgItem(h,1503)&&GetDlgItem(h,1504)&&!getText(GetDlgItem(h,1503)).empty();DestroyWindow(h);break;}smokeCheck("revisionComparisonWindow",shown);}SetWindowTextW(e.edit,original.c_str());}SendMessageW(e.w,WM_LBUTTONUP,0,MAKELPARAM(18,19));cozySmokeOk=cozySmokeOk&&!flag(store->notes[e.index],"Favorite");SendMessageW(e.toolbar[0],BM_CLICK,0,0);smokeCheck("colorSelector",optionWindow&&optionPage==1);if(optionWindow)DestroyWindow(optionWindow);SendMessageW(e.toolbar[1],BM_CLICK,0,0);smokeCheck("moodSelector",optionWindow&&optionPage==2);if(optionWindow)DestroyWindow(optionWindow);SendMessageW(e.toolbar[2],BM_CLICK,0,0);smokeCheck("animalSelector",optionWindow&&optionPage==3);if(optionWindow)DestroyWindow(optionWindow);SetWindowPos(e.w,nullptr,0,0,460,390,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);optionAction(e.w,8);optionAction(e.w,8);RECT restored{};GetWindowRect(e.w,&restored);smokeCheck("compactRestoresSize",restored.right-restored.left==460&&restored.bottom-restored.top==390);SendMessageW(e.w,WM_NCLBUTTONDBLCLK,HTCAPTION,0);smokeCheck("doubleClickCollapse",e.tucked);SendMessageW(e.w,WM_NCLBUTTONDBLCLK,HTCAPTION,0);smokeCheck("doubleClickExpand",!e.tucked);SetWindowPos(e.w,nullptr,0,0,330,310,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);}InvalidateRect(e.w,nullptr,TRUE);RECT r;GetWindowRect(e.w,&r);SetWindowPos(e.w,nullptr,0,0,r.right-r.left+20,r.bottom-r.top+20,SWP_NOMOVE|SWP_NOZORDER);newWindow();if(creation){UpdateWindow(creation);RECT pending{};bool localPaint=true;for(int i=0;i<20;i++){SetWindowTextW(GetDlgItem(creation,102),i%2?L"Smoke companion":L"Typing preview");if(!GetUpdateRect(creation,&pending,FALSE)||pending.left<20||pending.top<42||pending.right>450||pending.bottom>113)localPaint=false;UpdateWindow(creation);}smokeCheck("creationPreviewLocalized",localPaint);smokeCheck("creationClipsChildControls",(GetWindowLongPtrW(creation,GWL_STYLE)&WS_CLIPCHILDREN)!=0);SetWindowTextW(GetDlgItem(creation,102),L"Smoke companion");cozySmokeOk=cozySmokeOk&&selected(creation,106)==defaultColor&&!GetDlgItem(creation,201)&&!GetDlgItem(creation,110);SendMessageW(creation,WM_COMMAND,222,0);SendMessageW(creation,WM_COMMAND,233,0);SendMessageW(creation,WM_COMMAND,214,0);SendMessageW(creation,WM_COMMAND,112,0);}newWindow();if(creation){SendMessageW(creation,WM_COMMAND,112,0);if(store->notes.size()==3){store->notes[2]["ChecklistMode"]=true;for(auto& [hw,ed]:editors)if(ed->index==2){ed->checklist=true;mode(*ed);}}}for(auto& [hw,ed]:editors)if(ed->index==2){SetWindowTextW(ed->taskInput,L"Test checklist item");SendMessageW(hw,WM_COMMAND,43,0);cozySmokeOk=cozySmokeOk&&store->notes[2]["Tasks"].size()==1;SendMessageW(ed->tasks,LB_SETCURSEL,0,0);SendMessageW(hw,WM_COMMAND,MAKEWPARAM(42,LBN_SELCHANGE),0);cozySmokeOk=cozySmokeOk&&flag(store->notes[2]["Tasks"][0],"Done");ed->taskEdit=0;SetWindowTextW(ed->taskInput,L"Edited checklist item");SendMessageW(hw,WM_COMMAND,43,0);cozySmokeOk=cozySmokeOk&&str(store->notes[2]["Tasks"][0],"Text")=="Edited checklist item";auto& n=store->notes[2];n["GradientBody"]=true;RedrawWindow(ed->w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);smokeCheck("checklistDpiRoundTrip",verifyEditorDpi(*ed));smokeCheck("checklistBodyGradientPixels",checklistGradientEnabled(*ed)&&testChecklistGradientPixels(*ed));smokeCheck("gradientPreservesChecklist",SendMessageW(ed->tasks,LB_GETCOUNT,0,0)==1&&str(n["Tasks"][0],"Text")=="Edited checklist item"&&flag(n["Tasks"][0],"Done"));mark();
 // Consume only real recovery posts. A direct SendMessage would mask a missing or duplicate post.
 auto dispatchFit=[&](){
  MSG m{};int count=0;
  while(count<4&&PeekMessageW(&m,hw,WM_APP+14,WM_APP+14,PM_REMOVE)){DispatchMessageW(&m);++count;}
  return count==1&&!ed->displayFitQueued&&!ed->fitAfterRestore;
 };
 ShowWindow(hw,SW_MINIMIZE);fitNoteToCurrentDisplay(hw);
 smokeCheck("displayFitDeferredWhenMinimized",ed->fitAfterRestore&&!ed->displayFitQueued);
 ShowWindow(hw,SW_RESTORE);smokeCheck("displayFitOnRestore",dispatchFit());
 ShowWindow(hw,SW_HIDE);fitNoteToCurrentDisplay(hw);
 smokeCheck("displayFitDeferredWhenHidden",ed->fitAfterRestore&&!ed->displayFitQueued);
 ShowWindow(hw,SW_SHOWNOACTIVATE);smokeCheck("displayFitOnShow",dispatchFit());
 SendMessageW(hw,WM_ENTERSIZEMOVE,0,0);fitNoteToCurrentDisplay(hw);
 smokeCheck("displayFitDeferredDuringDrag",ed->moving&&ed->fitAfterRestore&&!ed->displayFitQueued);
 SendMessageW(hw,WM_EXITSIZEMOVE,0,0);
 bool postedOnRelease=ed->displayFitQueued;
 queueDisplayFit(*ed);queueDisplayFit(*ed);
 bool singleFit=dispatchFit();
 smokeCheck("displayFitOnRelease",postedOnRelease&&!ed->moving&&singleFit);
 }notesMenu(hub);if(listWindow){
 {WindowDpiScope scope;RECT original{};GetWindowRect(listWindow,&original);UINT initial=windowDpi(listWindow);
 bool fits=true,hits=true,fonts=true;int savedWidth=cardWidth;
 for(UINT dpi:{96u,120u,144u,168u,192u,240u,288u,384u,96u}){
  RECT target{0,0,dpiPixels(850,dpi),dpiPixels(620,dpi)};
  SendMessageW(listWindow,WM_DPICHANGED,MAKELONG(dpi,dpi),(LPARAM)&target);
  fits=fits&&dashboardLayoutValid(listWindow);
  fonts=fonts&&((HFONT)SendMessageW(searchBox,WM_GETFONT,0,0)==CozyUI::fontFor(dashPx(15)));
  RECT grid{};GetClientRect(cards,&grid);
  for(int size:{190,235,300}){
   cardWidth=size;int usable=grid.right-dashPx(12),cols=cardColumns(usable),cell=usable/cols;
   for(int col=0;col<cols;col++){
    int x=cell*col+cell/2;
    hits=hits&&cardIndexAt(x,dashPx(40),grid.right,0)==col
     &&cardIndexAt(x,dashPx(40),grid.right,dashPx(158))==cols+col;
   }
   hits=hits&&cardIndexAt(grid.right-1,1,grid.right,0)==-1;
  }
  cardWidth=savedWidth;RedrawWindow(listWindow,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
 }
 SendMessageW(listWindow,WM_DPICHANGED,MAKELONG(initial,initial),(LPARAM)&original);
 smokeCheck("dashboardDpiControls",fits);smokeCheck("dashboardDpiCardTargets",hits);smokeCheck("dashboardDpiSearchFont",fonts);}
 for(int width:{720,850,1280,1920}){SetWindowPos(listWindow,nullptr,0,0,width,620,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);cozySmokeOk=cozySmokeOk&&dashboardLayoutValid(listWindow);}SetWindowTextW(searchBox,L"Smoke companion");cozySmokeOk=cozySmokeOk&&listIds.size()==1&&listIds[0]==1;SetWindowTextW(searchBox,L"");cozySmokeOk=cozySmokeOk&&listIds.size()==3;showAll();smokeCheck("showAllMinimized",IsIconic(listWindow)!=FALSE);smokeCheck("showAllCount",editors.size()==3);bool normal=true;for(auto& [hw,ed]:editors)normal=normal&&IsWindowVisible(hw)&&((GetWindowLongPtrW(hw,GWL_EXSTYLE)&WS_EX_TOPMOST)==0);smokeCheck("desktopStacking",normal);HWND foregroundBefore=GetForegroundWindow();for(auto& [hw,ed]:editors)showNote(ed->index,false);smokeCheck("passiveRestoreNoActivation",GetForegroundWindow()==foregroundBefore);smokeCheck("foregroundHookRegistered",foregroundHook!=nullptr);{auto it=editors.begin();if(it!=editors.end()){auto target=it->first;auto& note=store->notes[it->second->index];bool wasPinned=flag(note,"Pinned",false);note["Pinned"]=false;SetWindowPos(target,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);HWND external=GetShellWindow();DWORD pid=0;if(external)GetWindowThreadProcessId(external,&pid);bool externalValid=external&&pid&&pid!=GetCurrentProcessId();if(externalValid)enforceDesktopStack(external);smokeCheck("externalForegroundClearsAccidentalTopmost",externalValid&&!(GetWindowLongPtrW(target,GWL_EXSTYLE)&WS_EX_TOPMOST)&&IsWindowVisible(target));note["Pinned"]=true;SetWindowPos(target,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);if(externalValid)enforceDesktopStack(external);smokeCheck("externalForegroundOverridesLegacyPinned",externalValid&&!(GetWindowLongPtrW(target,GWL_EXSTYLE)&WS_EX_TOPMOST)&&IsWindowVisible(target));note["Pinned"]=false;SetWindowPos(target,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);}}ShowWindow(listWindow,SW_RESTORE);DestroyWindow(listWindow);}settings();cozySmokeOk=cozySmokeOk&&settingsWindow!=nullptr;if(settingsWindow){
 {WindowDpiScope scope;RECT start{};GetWindowRect(settingsWindow,&start);UINT original=windowDpi(settingsWindow);
 bool fits=true,scrolls=true;
 for(UINT dpi:{96u,120u,144u,168u,192u,240u,288u,384u,96u}){
  SendMessageW(settingsWindow,WM_DPICHANGED,MAKELONG(dpi,dpi),(LPARAM)&start);
  RECT client{};GetClientRect(settingsWindow,&client);
  SendMessageW(settingsWindow,WM_VSCROLL,SB_BOTTOM,0);
  RECT done{};GetWindowRect(GetDlgItem(settingsWindow,312),&done);MapWindowPoints(nullptr,settingsWindow,(POINT*)&done,2);
  fits=fits&&done.left>=0&&done.right<=client.right&&done.top>=0&&done.bottom<=client.bottom;
  SendMessageW(settingsWindow,WM_VSCROLL,SB_TOP,0);
  auto tab=prefsLayout.bounds(320);
  scrolls=scrolls&&prefsLayout.offset==0&&tab.top>=0&&tab.bottom<=client.bottom;
 }
 layoutSettings(settingsWindow,original,start,false);
 smokeCheck("settingsDpiDoneReachable",fits);smokeCheck("settingsDpiTabsReachable",scrolls);}
 SendMessageW(settingsWindow,WM_COMMAND,321,0);smokeCheck("behaviorTab",IsWindowVisible(GetDlgItem(settingsWindow,310))&&!GetDlgItem(settingsWindow,311)&&!IsWindowVisible(GetDlgItem(settingsWindow,319)));SendMessageW(settingsWindow,WM_COMMAND,322,0);smokeCheck("updatesTab",IsWindowVisible(GetDlgItem(settingsWindow,313)));{auto saved=releaseInfo;releaseInfo.tag="v2.6.1";releaseInfo.notes="## What is new\n\n- Rendering improvements\n"+std::string(900,'x')+"\n## Download verification\nSHA-256: secretfixture";showReleaseNotes();auto body=updateDialog?GetDlgItem(updateDialog,903):nullptr;smokeCheck("releaseNotesFullChangelog",body&&getText(body).size()>900&&getText(body).find(L"Rendering improvements")!=std::wstring::npos&&getText(body).find(L"secretfixture")==std::wstring::npos);if(updateDialog)completeUpdateDialog(false);releaseInfo.available=true;releaseInfo.bytes=1024;startDownload();auto installBody=updateDialog?GetDlgItem(updateDialog,903):nullptr;auto installText=installBody?getText(installBody):L"";smokeCheck("installDialogFullFormattedChangelog",installBody&&installText.size()>900&&installText.find(L"##")==std::wstring::npos&&installText.find(L"secretfixture")==std::wstring::npos&&installText.find(L"• Rendering improvements")!=std::wstring::npos);smokeCheck("installDialogScrollable",installBody&&(GetWindowLongPtrW(installBody,GWL_STYLE)&WS_VSCROLL)&&(GetWindowLongPtrW(installBody,GWL_STYLE)&ES_READONLY)&&IsWindowVisible(GetDlgItem(updateDialog,901))&&IsWindowVisible(GetDlgItem(updateDialog,902)));updateConsentDialog=false;if(updateDialog)completeUpdateDialog(false);releaseInfo=saved;auto previousStatus=updateStatus;updateLabel(L"Downloading update: 50%");showInstallProgress();smokeCheck("installationProgressDialog",progressDialogVisible()&&updateDialogBody.find(L"50%")!=std::wstring::npos);updateLabel(L"Verifying downloaded update…");smokeCheck("installationProgressRefresh",progressDialogVisible()&&updateDialogBody.find(L"Verifying")!=std::wstring::npos);if(updateDialog)completeUpdateDialog(true);smokeCheck("installationProgressHide",!progressDialogVisible());updateLabel(previousStatus);}SendMessageW(settingsWindow,WM_COMMAND,320,0);SendMessageW(GetDlgItem(settingsWindow,319),BM_CLICK,0,0);cozySmokeOk=cozySmokeOk&&CozyUI::darkTheme&&CozyUI::cream.GetR()==16;bool darkSwatches=true;for(int i=0;i<7;i++){auto raw=color(utf8(palette[i]));darkSwatches=darkSwatches&&dark(noteAccent(raw))&&raw!=noteAccent(raw);for(int j=0;j<i;j++)darkSwatches=darkSwatches&&noteAccent(raw)!=noteAccent(color(utf8(palette[j])));}smokeCheck("distinctDarkSwatches",darkSwatches);SendMessageW(GetDlgItem(settingsWindow,318),BM_CLICK,0,0);cozySmokeOk=cozySmokeOk&&!CozyUI::darkTheme&&CozyUI::cream.GetR()==249;}{bool accepted=false;showCozyUpdate(L"Test update",L"Test confirmation",L"Install now",L"Later",[&accepted]{accepted=true;});cozySmokeOk=cozySmokeOk&&updateDialog&&IsWindowVisible(GetDlgItem(updateDialog,902));if(updateDialog)SendMessageW(GetDlgItem(updateDialog,902),BM_CLICK,0,0);cozySmokeOk=cozySmokeOk&&!accepted&&!updateDialog;showCozyUpdate(L"Test update",L"Test confirmation",L"Download update",L"Later",[&accepted]{accepted=true;});if(updateDialog)SendMessageW(GetDlgItem(updateDialog,901),BM_CLICK,0,0);cozySmokeOk=cozySmokeOk&&accepted&&!updateDialog;}if(settingsWindow)DestroyWindow(settingsWindow);SetTimer(w,11,5000,nullptr);flush();}}else if(wp==1){KillTimer(w,1);flush();}else if(wp==2){KillTimer(w,2);KillTimer(w,11);finishSave();bool ok=cozySmokeOk&&smokeCycles>=(extendedSmoke?2100:150)&&smokeGdiBaseline>0&&GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)<=smokeGdiBaseline+24&&GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS)<=smokeUserBaseline+24&&editors.size()==3&&!saveFailed&&store->notes.size()==3&&str(store->notes[1],"Animal")=="Fox"&&str(store->notes[1],"Mood")=="Focused"&&flag(store->notes[2],"ChecklistMode");std::vector<POINT> positions;for(auto& [hw,ed]:editors){RECT z;GetWindowRect(hw,&z);for(auto p:positions)if(p.x==z.left&&p.y==z.top)ok=false;positions.push_back({z.left,z.top});}try{StoreNative check(store->path);check.load();ok=ok&&!check.notes.empty()&&str(check.notes[0],"Text")=="Responsiveness regression test"&&check.notes[0].contains("OriginalRichText")&&check.notes.size()==3&&flag(check.notes[2]["Tasks"][0],"Done")&&str(check.notes[2]["Tasks"][0],"Text")=="Edited checklist item"&&flag(check.notes[2],"GradientBody")&&fs::exists(check.path.parent_path()/L"backups");}catch(...){ok=false;}for(auto& [hw,e]:editors)ok=ok&&IsWindowVisible(hw)&&(GetWindowLongPtrW(hw,GWL_EXSTYLE)&WS_EX_APPWINDOW)&&SendMessageW(hw,WM_GETICON,ICON_BIG,0)!=0;PROCESS_MEMORY_COUNTERS pm{sizeof(pm)};GetProcessMemoryInfo(GetCurrentProcess(),&pm,sizeof(pm));std::ofstream report(fs::temp_directory_path()/L"kapoy-native-smoke.json");report<<json{{"checks",smokeChecks},{"cozySmokeOk",cozySmokeOk},{"noteCount",store->notes.size()},{"editorCount",editors.size()},{"saveFailed",saveFailed},{"taskbarStyleAndIcon",ok},{"startupMs",startupTick},{"workingSetBytes",pm.WorkingSetSize},{"stressCycles",smokeCycles},{"gdiBaseline",smokeGdiBaseline},{"gdiFinal",GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)},{"userBaseline",smokeUserBaseline},{"userFinal",GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS)}}.dump();report.close();exiting=true;dirty=false;while(!editors.empty())DestroyWindow(editors.begin()->first);DestroyWindow(w);if(!ok)ExitProcess(2);}return 0;case WM_HOTKEY:if(wp>=4&&wp<=6){switchWorkspace((int)wp-4);notesMenu(w);}else if(wp==1)newWindow();else{notesMenu(w);if(wp==3&&searchBox)SetFocus(searchBox);}return 0;case WM_APP+1:if(LOWORD(lp)==WM_LBUTTONDBLCLK)notesMenu(w);else if(LOWORD(lp)==NIN_BALLOONUSERCLICK)notesMenu(w);else if(LOWORD(lp)==WM_RBUTTONUP){HMENU m=CreatePopupMenu();AppendMenuW(m,MF_STRING,1,L"New note");AppendMenuW(m,MF_STRING,2,L"Notes list");AppendMenuW(m,MF_STRING,4,L"Settings");AppendMenuW(m,MF_STRING,5,L"Show all notes");AppendMenuW(m,MF_STRING,6,L"Hide all notes");AppendMenuW(m,MF_SEPARATOR,0,nullptr);AppendMenuW(m,MF_STRING,3,L"Exit");POINT p;GetCursorPos(&p);SetForegroundWindow(w);int r=TrackPopupMenu(m,TPM_RETURNCMD,p.x,p.y,0,w,nullptr);DestroyMenu(m);if(r==1)newWindow();if(r==2)notesMenu(w);if(r==3)quit();if(r==4)settings();if(r==5)showAll();if(r==6)hideAll();}return 0;case WM_APP+3:runAction((UINT)wp);return 0;case WM_APP+2:notesMenu(w);return 0;case WM_QUERYENDSESSION:return finalSave()?TRUE:FALSE;case WM_ENDSESSION:if(wp)quit();return 0;case WM_DESTROY:{if(foregroundHook){UnhookWinEvent(foregroundHook);foregroundHook=nullptr;}KillTimer(w,24);NOTIFYICONDATAW n{sizeof(n)};n.hWnd=w;n.uID=1;Shell_NotifyIconW(NIM_DELETE,&n);for(int id=1;id<=6;id++)UnregisterHotKey(w,id);PostQuitMessage(0);return 0;}}return DefWindowProcW(w,msg,wp,lp);}
static void testStartup(){
 json a=json::array();if(!startupNotes(a).empty())throw std::runtime_error("Empty startup");
 auto n=newNote();n["Hidden"]=true;a.push_back(n);a.push_back(n);a[0]["LastOpened"]=99;a[1]["LastOpened"]=10;
 if(startupNotes(a)!=std::vector<size_t>{0})throw std::runtime_error("Recent hidden startup");
 a[0]["Hidden"]=false;a[1]["Hidden"]=false;if(startupNotes(a)!=std::vector<size_t>{0,1})throw std::runtime_error("Visible startup");
 a[0]["Trashed"]=true;a[1]["Archived"]=true;if(!startupNotes(a).empty())throw std::runtime_error("Trash archive exclusion");
 a=json::array({n,n});if(startupNotes(a)!=std::vector<size_t>{1})throw std::runtime_error("Legacy fallback");
}
static void testStorageCore(){
 const auto root=fs::temp_directory_path()/wide(newId());
 fs::create_directories(root);
 try{
  StoreNative store(root/L"notes.json");
  auto legacy=newNote();
  legacy["Text"]="Quoted \"text\"\n"+utf8(L"\u2764");
  legacy["Extension"]=json{{"nested",json::array({true,42,nullptr,1.25})}};
  legacy["RichText"]=b64("{\\rtf1 test}");
  const auto good=json::array({legacy,newNote()});
  for(const auto& data:{json::array(),json::array({legacy}),good}){
   if(serializeLibrary(data)!=data.dump())throw std::runtime_error("Storage byte mismatch");
  }
  store.notes=good;
  store.save();
  const auto pending=store.suffix(L".native.tmp");
  {std::ofstream f(pending);f<<"preserve";}
  auto invalid=legacy;
  invalid["Text"]=std::string(1,static_cast<char>(0xff));
  for(const auto& bad:{json::object(),json::array({nullptr}),json::array({json::object()}),
     json::array({json{{"Id",42}}}),json::array({json{{"Id",""}}}),json::array({legacy,invalid})}){
   store.notes=bad;
   bool rejected=false;
   try{store.save();}catch(const std::exception&){rejected=true;}
   std::ifstream f(pending);std::string value;f>>value;
   if(!rejected||value!="preserve"||store.read(store.path)!=good)
    throw std::runtime_error("Failed save touched stored data");
  }
  fs::remove(pending);
  const auto backups=root/L"backups";
  for(const auto name:{L"2025-02-29.json",L"2000-00-01.json",L"2000-0--01.json",L"9999-12-31.json"})
   std::ofstream(backups/name)<<"preserve";
  for(int d=1;d<=9;++d){
   auto file=backups/(std::wstring(L"2000-01-0")+std::to_wstring(d)+L".json");
   std::ofstream(file,std::ios::binary)<<good.dump();
  }
  store.backupRetention=7;
  store.dailyBackup();
  if(store.dailySnapshots().size()!=8||fs::exists(backups/L"2000-01-03.json")||
     !fs::exists(backups/L"2000-01-04.json"))throw std::runtime_error("Daily retention");
  for(const auto name:{L"2025-02-29.json",L"2000-00-01.json",L"2000-0--01.json",L"9999-12-31.json"}){
   std::ifstream f(backups/name);std::string value;f>>value;
   if(value!="preserve")throw std::runtime_error("Unrelated file removed");
  }
  auto newer=good;
  newer[0]["Text"]="pending";
  {std::ofstream f(pending,std::ios::binary);f<<newer.dump();}
  const auto stamp=fs::last_write_time(store.path);
  fs::last_write_time(pending,stamp);
  store.load();
  if(store.notes!=good||store.recovered)throw std::runtime_error("Equal timestamp");
  fs::last_write_time(pending,stamp+std::chrono::seconds(10));
  store.load();
  if(store.notes!=newer||!store.recovered||store.recoverySource!=pending)
   throw std::runtime_error("Newer pending copy");
  store.save();
  if(store.read(store.path)!=newer)throw std::runtime_error("Recovered save");
 }catch(...){std::error_code ec;fs::remove_all(root,ec);throw;}
 fs::remove_all(root);
}
static void test(){testStorageCore();testHoverBounds();CozyMood::test();testStartup();{for(auto dpi:{96u,120u,144u,192u})if(dpiPixels(96,dpi)!=(int)dpi||dpiPixels(12,dpi)!=(int)dpi/8)throw std::runtime_error("DPI scaling arithmetic");RECT left{-1920,-200,0,840},owner{-1850,500,-1550,800};auto pt=popupPosition(owner,left,600,440);if(pt.x<left.left||pt.y<left.top||pt.x+600>left.right||pt.y+440>left.bottom)throw std::runtime_error("Secondary monitor popup bounds");RECT smallWork{0,0,480,320};pt=popupPosition(smallWork,smallWork,684,506);if(pt.x!=0||pt.y!=0)throw std::runtime_error("Oversized popup anchor");}{auto n=newNote();n["Title"]="Customer proof";n["Workspace"]="Work";n["Tasks"]=json::array({json{{"Text","Review Photo"}}});if(!dashboardMatches(0,n,{L"proof",L"review",L"work"})||dashboardMatches(0,n,{L"unknown"}))throw std::runtime_error("Dashboard search");n["Title"]="Updated";clearDashboardSearch();if(!dashboardMatches(0,n,{L"updated"})||dashboardMatches(0,n,{L"proof"}))throw std::runtime_error("Dashboard cache invalidation");clearDashboardSearch();}{for(COLORREF value:{RGB(12,34,56),RGB(242,220,210),RGB(119,119,119)}){customSurface=value;applyCustomSurface();auto fg=surfaceLuminance(CozyUI::rgb(CozyUI::ink)),bg=surfaceLuminance(CozyUI::rgb(CozyUI::cream));if((std::max(fg,bg)+.05)/(std::min(fg,bg)+.05)<4.5)throw std::runtime_error("Theme text contrast");}customSurface=0xffffffff;CozyUI::selectTheme(0);}KapoyProtectedBackup::test();{auto n=newNote();n["Text"]="New";n["ExpansionShortcut"]=";test";json prior={{"Title","Previous"},{"Text","Original"}};json entry={{"Content",prior}};if(!revisionMatches(entry,L"original")||revisionMatches(entry,L"missing"))throw std::runtime_error("History filter");auto restored=revisionCopy(n,prior);if(str(restored,"Text")!="Original"||str(restored,"Id")==str(n,"Id")||restored.contains("ExpansionShortcut")||str(n,"Text")!="New")throw std::runtime_error("History restore copy");}{auto n=newNote();for(int i=0;i<20;i++){auto before=noteRevision(n);n["Text"]=std::string(100000,'a'+i);recordRevision(n,before);}if(n["VersionHistory"].dump().size()>524288||n["VersionHistory"].size()>12||n["VersionHistory"].empty())throw std::runtime_error("Revision byte budget");}{auto n=newNote();n["Title"]="Snapshot test";auto text=backupPreview(json::array({n}));if(text.find(L"1 notes")==std::wstring::npos||text.find(L"Snapshot test")==std::wstring::npos)throw std::runtime_error("Backup preview");}{auto j=currentAppearancePreset();j["Accent"]=RGB(24,45,67);j["Surface"]=RGB(12,34,56);j["Theme"]=4;auto preset=parseAppearancePreset(j);if(preset.theme!=4||preset.accent!=RGB(24,45,67)||preset.surface!=RGB(12,34,56))throw std::runtime_error("Appearance preset roundtrip");j["Accent"]=-1;bool rejected=false;try{parseAppearancePreset(j);}catch(...){rejected=true;}if(!rejected)throw std::runtime_error("Invalid appearance preset accepted");}{CozyUI::selectTheme(0);customAccent=RGB(255,255,255);applyCustomAccent();if(CozyUI::orange.GetR()>120||CozyUI::orange.GetG()>120||CozyUI::orange.GetB()>120)throw std::runtime_error("Accent contrast");customAccent=0xffffffff;CozyUI::selectTheme(0);}{auto n=newNote();n["Template"]=true;n["ExpansionShortcut"]=";proof";auto notes=json::array({n});if(!validExpansion(L";proof")||validExpansion(L"proof")||validExpansion(L";a b")||expansionSource(notes,L";PROOF")!=0)throw std::runtime_error("Text expansion validation");notes.push_back(n);if(expansionSource(notes,L";proof")!=notes.size())throw std::runtime_error("Ambiguous shortcut");}if(listPrefix(L"-")!=PFN_BULLET||listPrefix(L"1.")!=PFN_ARABIC||listPrefix(L"2.")!=0)throw std::runtime_error("Automatic list prefix");{auto n=newNote();n["Text"]="Hello {{Name|Guest}}";n["Template"]=true;n["Category"]="Orders";n["TemplateFavorite"]=true;auto imported=importTemplateCollection(json{{"Format","KapoySticky.TemplateCollection"},{"Version",1},{"Templates",json::array({templateCollectionItem(n)})}});if(imported.size()!=1||str(imported[0],"Id")==str(n,"Id")||str(imported[0],"Text")!=str(n,"Text")||!flag(imported[0],"Hidden")||!flag(imported[0],"TemplateFavorite"))throw std::runtime_error("Template collection roundtrip");}{auto source=L"{{Name|Guest}} / {{Name}} / {{Bad!|x}}";if(templateFields(source)!=std::vector<std::wstring>{L"Name"}||templateDefaults(source).at(L"Name")!=L"Guest"||fillTemplate(source,{{L"Name",L"Ana"}})!=L"Ana / Ana / {{Bad!|x}}")throw std::runtime_error("Template defaults");}{auto n=newNote();n["Template"]=true;n["Title"]="Welcome";n["Category"]="Orders";if(!templateMatches(n,L"orders")||templateMatches(n,L"missing"))throw std::runtime_error("Template catalog search");n["Trashed"]=true;if(templateMatches(n,L""))throw std::runtime_error("Archived template exclusion");}{auto n=newNote();n["Width"]=2000;n["Height"]=10;auto saved=workspaceLayoutEntry(n,true);if(num(saved,"Width",0)!=1000||num(saved,"Height",0)!=200||!flag(saved,"Visible"))throw std::runtime_error("Workspace layout validation");}{SYSTEMTIME now{};now.wYear=2026;now.wMonth=12;now.wDay=14;now.wHour=9;now.wMinute=5;if(fillTemplate(L"{{Current Date}} {{Current Time}} {{Date}}",automaticTemplateValues(now))!=L"2026-12-14 09:05 {{Date}}")throw std::runtime_error("Automatic template fields");}{auto n=newNote();n["ToolbarOrder"]=json::array({6,6,-1,99,"invalid",4});auto order=toolbarOrder(n);if(order.size()!=11||order[0]!=6||order[1]!=4||std::set<int>(order.begin(),order.end()).size()!=11)throw std::runtime_error("Toolbar order validation");}{auto legacy=newNote(),work=newNote(),personal=newNote();work["Workspace"]="Work";personal["Workspace"]="Personal";if(!inWorkspace(legacy,0)||inWorkspace(legacy,1)||!inWorkspace(work,1)||inWorkspace(work,2)||!inWorkspace(personal,2))throw std::runtime_error("Workspace compatibility");}{std::set<DWORD> colors;for(int i=0;i<6;i++){CozyUI::selectTheme(i);colors.insert(CozyUI::cream.GetValue());if(CozyUI::themeId!=i||CozyUI::darkTheme!=(i>=1&&i<=4))throw std::runtime_error("Theme mapping");}if(colors.size()!=6)throw std::runtime_error("Theme palettes");CozyUI::selectTheme(0);}{auto source=L"Hello {{Name}}, {{Name}} on {{Date}}; {{!}}";auto fields=templateFields(source);if(fields!=std::vector<std::wstring>{L"Name",L"Date"}||fillTemplate(source,{{L"Name",L"{{Date}}"},{L"Date",L"Friday"}})!=L"Hello {{Date}}, {{Date}} on Friday; {{!}}")throw std::runtime_error("Template field replacement");}{auto n=newNote();for(int i=0;i<20;i++){auto before=noteRevision(n);n["Text"]=std::to_string(i);recordRevision(n,before);}if(n["VersionHistory"].size()!=12||str(n["VersionHistory"].back()["Content"],"Text")!="18")throw std::runtime_error("Bounded revision history");}{auto n=newNote();n["Title"]="A&B";n["Text"]="Reusable";if(menuTitle(n)!=L"A&&B"||reusableText(n)!=L"Reusable")throw std::runtime_error("Reusable note helpers");rememberCopied(n);rememberCopied(n);if(recentCopies.size()!=1)throw std::runtime_error("Recent copy deduplication");recentCopies.clear();}if(firstNoteTitle(L"  Postcard RSVP  \r\nBody")!=L"Postcard RSVP"||!firstNoteTitle(L" \r\n").empty()||noteWordCount(L"  Hello\r\nworld  ")!=2)throw std::runtime_error("Note productivity helpers");{RECT area{0,0,720,400};std::vector<RECT> blocked{{12,12,342,322}};auto p=choosePlacement(area,330,310,12,12,blocked);RECT candidate{p.x,p.y,p.x+330,p.y+310},hit{};if(p.x<12||p.y<12||candidate.right>708||candidate.bottom>388||IntersectRect(&hit,&candidate,&blocked[0]))throw std::runtime_error("Non-overlapping placement");RECT secondary{-1920,0,0,1080};auto q=choosePlacement(secondary,330,310,-5000,5000,{});if(q.x!=-1908||q.y!=758)throw std::runtime_error("Monitor placement bounds");RECT work{-800,0,0,600},offscreen{100,50,1100,850};auto fitted=fitNoteToWorkArea(offscreen,work);if(fitted.left!=-800||fitted.top!=0||fitted.right!=0||fitted.bottom!=600)throw std::runtime_error("Display change clamp");RECT valid{-600,40,-270,350};auto same=fitNoteToWorkArea(valid,work);if(!EqualRect(&valid,&same))throw std::runtime_error("Preserve valid note placement");RECT invalidWork{0,0,0,0};auto unchanged=fitNoteToWorkArea(valid,invalidWork);if(!EqualRect(&valid,&unchanged))throw std::runtime_error("Invalid display area must preserve geometry");for(int theme:{0,1,2,3,4,5}){CozyUI::selectTheme(theme);for(COLORREF colorValue:{RGB(249,228,172),RGB(206,232,214),RGB(51,51,51),RGB(0,180,0)}){auto endpoints=checklistGradientColors(colorValue);for(auto point:{endpoints.first,endpoints.second}){auto a=surfaceLuminance(point),b=surfaceLuminance(ink(colorValue));if((std::max(a,b)+.05)/(std::min(a,b)+.05)<4.5)throw std::runtime_error("Checklist gradient contrast");}}}CozyUI::selectTheme(0);}auto dir=fs::temp_directory_path()/wide(newId());StoreNative s(dir/L"notes.json");auto n=newNote();n["Text"]="Unicode "+utf8(L"\u2764");n["RichText"]=b64("{\\rtf1\\ansi test}");n["Tasks"]=json::array({{{"Text","keep"},{"Done",true}}});n["UnknownLegacyField"]=42;s.notes.push_back(n);s.save();s.notes[0]["Text"]="second";s.save();StoreNative t(s.path);t.load();if(t.notes[0]["UnknownLegacyField"]!=42||!flag(t.notes[0]["Tasks"][0],"Done"))throw std::runtime_error("Migration");{std::ofstream f(s.path);f<<"invalid";}t.load();if(!t.recovered||t.notes[0]["Text"]!=n["Text"]||unb64(str(t.notes[0],"RichText"))!="{\\rtf1\\ansi test}")throw std::runtime_error("Recovery");t.save();{StoreNative interrupted(dir/L"interrupted.json");interrupted.notes=json::array({n});interrupted.save();interrupted.notes[0]["Text"]="Recovered interrupted write";{std::ofstream pending(interrupted.suffix(L".native.tmp"),std::ios::binary);pending<<interrupted.notes.dump();}{std::ofstream damaged(interrupted.path);damaged<<"invalid";}StoreNative recovered(interrupted.path);recovered.load();if(!recovered.recovered||recovered.notes!=interrupted.notes)throw std::runtime_error("Interrupted save recovery");auto source=interrupted.suffix(L".native.tmp");auto alternate=interrupted.suffix(L".native.recovery.tmp");{std::ofstream blocked(alternate);blocked<<"invalid";}HANDLE lock=CreateFileW(alternate.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(lock==INVALID_HANDLE_VALUE)throw std::runtime_error("Recovery fixture lock");bool refused=false;try{recovered.save();}catch(...){refused=true;}CloseHandle(lock);if(!refused||interrupted.read(source)!=interrupted.notes)throw std::runtime_error("Recovery source overwritten");recovered.save();StoreNative verified(interrupted.path);verified.load();if(verified.notes!=interrupted.notes)throw std::runtime_error("Recovered save persistence");int copies=0;for(const auto& entry:fs::directory_iterator(dir))if(entry.path().filename().wstring().rfind(L"interrupted.json.corrupt-",0)==0)++copies;if(copies!=1)throw std::runtime_error("Corrupt copy preservation");{std::ofstream damaged(interrupted.path);damaged<<"invalid";}{std::ofstream pending(interrupted.suffix(L".native.tmp"));pending<<"invalid";}bool rejected=false;try{verified.load();}catch(...){rejected=true;}if(!rejected)throw std::runtime_error("Invalid recovery rejection");}auto imported=mergeBackup(t.notes,json::array({n}));if(imported.size()!=2||imported[0]!=t.notes[0]||str(imported[1],"Id")==str(n,"Id")||imported[1]["UnknownLegacyField"]!=42||imported[1]["RichText"]!=n["RichText"]||imported[1]["Tasks"]!=n["Tasks"]||!flag(imported[1],"Hidden"))throw std::runtime_error("Backup import preservation");t.notes=std::move(imported);t.save();{SYSTEMTIME now{};GetLocalTime(&now);wchar_t day[32]{};swprintf_s(day,L"%04u-%02u-%02u.json",now.wYear,now.wMonth,now.wDay);auto daily=dir/L"backups"/day;{std::ofstream corrupt(daily);corrupt<<"invalid";}t.dailyBackup();if(t.read(daily)!=t.notes)throw std::runtime_error("Daily backup verification");}StoreNative restored(t.path);restored.load();if(restored.notes!=t.notes)throw std::runtime_error("Backup import persistence");{auto recoveryDir=dir/L"daily-recovery";StoreNative dailyStore(recoveryDir/L"notes.json");dailyStore.notes=json::array({n});dailyStore.save();auto snapshots=dailyStore.dailySnapshots();if(snapshots.size()!=1)throw std::runtime_error("Daily recovery fixture");{std::ofstream corrupt(recoveryDir/L"backups"/L"9999-12-31.json");corrupt<<"invalid";}{std::ofstream corrupt(dailyStore.path);corrupt<<"invalid";}StoreNative dailyRecovered(dailyStore.path);dailyRecovered.load();if(!dailyRecovered.recovered||dailyRecovered.recoverySource!=snapshots[0]||dailyRecovered.notes!=dailyStore.notes)throw std::runtime_error("Daily recovery fallback");dailyRecovered.save();StoreNative dailyVerified(dailyStore.path);dailyVerified.load();if(dailyVerified.notes!=dailyStore.notes||dailyVerified.recovered||dailyVerified.read(snapshots[0])!=dailyStore.notes)throw std::runtime_error("Daily recovery preservation");}StoreNative large(dir/L"large.json");for(int i=0;i<10000;i++){auto item=newNote();item["Title"]="Stress note "+std::to_string(i);item["Text"]=std::string(512,'x');large.notes.push_back(std::move(item));}large.save();StoreNative reloaded(large.path);reloaded.load();if(reloaded.notes!=large.notes||reloaded.notes.size()!=10000)throw std::runtime_error("Large library persistence");fs::remove_all(dir);for(int i=0;i<8;i++)if(closest(color(utf8(palette[i])))!=i)throw std::runtime_error("Palette");}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,PWSTR cmd,int){if(wcscmp(cmd,L"--update-test-child-ok")==0)return 0;if(wcscmp(cmd,L"--update-test-child-fail")==0)return 17;if(wcscmp(cmd,L"--update-process-test")==0){try{KapoyUpdates::testProcessReplacement();return 0;}catch(...){return 1;}}if(wcsstr(cmd,L"--apply-update")){int argc=0;auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);if(!argv)return 2;int code=KapoyUpdates::applyUpdate(argc,argv);LocalFree(argv);return code;}instance=h;startupTick=GetTickCount();smoke=wcsstr(cmd,L"--ui-smoke")!=nullptr;extendedSmoke=smoke&&wcsstr(cmd,L"--extended")!=nullptr;if(wcsstr(cmd,L"--self-test")){try{KapoyUpdates::test();testUpdateMarkerConsumption();testJumpTasks();
#ifdef KAPOY_RUST_CORE
 testReminderParity();
 testNoteParity();
 Dashboard::testDashboard();
#endif
 test();return 0;}catch(const std::exception& ex){std::ofstream out(fs::temp_directory_path()/L"kapoy-self-test-error.txt",std::ios::trunc);out<<ex.what();return 1;}catch(...){std::ofstream out(fs::temp_directory_path()/L"kapoy-self-test-error.txt",std::ios::trunc);out<<"Unknown exception";return 1;}}HANDLE mutex=CreateMutexW(nullptr,TRUE,L"KapoySticky.Local.V1");if(!mutex)return 1;if(GetLastError()==ERROR_ALREADY_EXISTS){HWND other=FindWindowW(hubClass,nullptr);if(other){UINT a=actionFor(cmd);PostMessageW(other,a?WM_APP+3:WM_APP+2,a,0);}CloseHandle(mutex);return 0;}INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_WIN95_CLASSES};InitCommonControlsEx(&controls);SetCurrentProcessExplicitAppUserModelID(L"Kapoy.Sticky.Desktop");SetProcessDPIAware();OleInitialize(nullptr);GdiplusStartupInput gi;ULONG_PTR token;GdiplusStartup(&token,&gi,nullptr);try{store=std::make_unique<StoreNative>(smoke?fs::temp_directory_path()/L"kapoy-native-smoke-data"/L"notes.json":dataPath());if(!smoke){loadingStore=true;auto path=store->path;loadJob=std::async(std::launch::async,[path]{SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);auto loaded=std::make_unique<StoreNative>(path);loaded->load();return loaded;});}else{fs::remove_all(store->path.parent_path());store->notes.push_back(newNote());store->notes[0]["Text"]="Native smoke test";store->notes[0]["Hidden"]=true;store->notes[0]["RichText"]=b64("{\\rtf1\\ansi\\b Legacy text\\b0}");}}catch(...){MessageBoxW(nullptr,L"Existing notes could not be read. The original files were left untouched.",L"Kapoy Sticky",MB_ICONERROR);return 1;}icon=LoadIconW(h,MAKEINTRESOURCEW(101));font=CozyUI::fontFor(15);if(smoke)smokeCheck("lazyFontCache",font&&CozyUI::fonts.size()==1&&CozyUI::fontFor(15)==font);WNDCLASSEXW wc{sizeof(wc)};wc.hInstance=h;wc.lpfnWndProc=hoverLabelProc;wc.lpszClassName=L"KapoySticky.HoverLabel";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassExW(&wc);wc.lpfnWndProc=noteProc;wc.lpszClassName=cls;wc.style=CS_DBLCLKS;wc.hIcon=icon;wc.hIconSm=icon;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);RegisterClassExW(&wc);wc.lpfnWndProc=hubProc;wc.lpszClassName=hubClass;wc.style=0;RegisterClassExW(&wc);wc.lpfnWndProc=listProc;wc.lpszClassName=L"KapoySticky.List";wc.hbrBackground=CreateSolidBrush(CozyUI::rgb(CozyUI::cream));RegisterClassExW(&wc);wc.lpfnWndProc=cardProc;wc.lpszClassName=L"KapoySticky.Cards";wc.hbrBackground=nullptr;RegisterClassExW(&wc);wc.lpfnWndProc=createProc;wc.lpszClassName=L"KapoySticky.Create";wc.hbrBackground=creamBrush;RegisterClassExW(&wc);wc.lpfnWndProc=settingsProc;wc.lpszClassName=L"KapoySticky.Settings";RegisterClassExW(&wc);wc.lpfnWndProc=cozyScrollProc;wc.lpszClassName=L"KapoySticky.Scroll";RegisterClassExW(&wc);wc.lpfnWndProc=optionProc;wc.lpszClassName=L"KapoySticky.Options";wc.style=CS_DROPSHADOW;RegisterClassExW(&wc);readSettings();hub=CreateWindowExW(0,hubClass,L"Kapoy Sticky background",WS_POPUP,0,0,0,0,nullptr,nullptr,h,nullptr);foregroundHook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,foregroundChanged,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);NOTIFYICONDATAW ni{sizeof(ni)};ni.hWnd=hub;ni.uID=1;ni.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;ni.hIcon=icon;ni.uCallbackMessage=WM_APP+1;wcscpy_s(ni.szTip,L"Kapoy Sticky");Shell_NotifyIconW(NIM_ADD,&ni);RegisterHotKey(hub,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'N');RegisterHotKey(hub,3,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'F');RegisterHotKey(hub,2,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'D');RegisterHotKey(hub,4,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'0');RegisterHotKey(hub,5,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'1');RegisterHotKey(hub,6,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'2');heartbeat=GetTickCount64();SetTimer(hub,9,1000,nullptr);std::thread diagnostic;if(!smoke){watchdogWake=CreateEventW(nullptr,TRUE,FALSE,nullptr);diagnostic=std::thread(watchdog);}pendingAction=actionFor(cmd);if(loadingStore){
 if(!startInTray||pendingAction)notesMenu(hub);
 // Consume ready data before the first idle paint. Slow reads stay off the UI thread.
 SetTimer(hub,10,100,nullptr);
 if(loadJob.valid()&&loadJob.wait_for(std::chrono::milliseconds(0))==std::future_status::ready)
  PostMessageW(hub,WM_TIMER,10,0);
}else if(pendingAction)runAction(pendingAction);else notesMenu(hub);startupTick=GetTickCount()-startupTick;if(!smoke)SetTimer(hub,21,60000,nullptr);trace("message loop");if(!smoke){if(wcsstr(cmd,L"--idle-qa"))SetTimer(hub,25,210000,nullptr);else SetTimer(hub,16,45000,nullptr);SetTimer(hub,22,30000,nullptr);SetTimer(hub,23,3600000,nullptr);updateMarkerStarted=GetTickCount64();updateMarkerInterval=updateMarkerPollInterval(0);SetTimer(hub,20,updateMarkerInterval,nullptr);}if(smoke){SetTimer(hub,3,1000,nullptr);SetTimer(hub,2,extendedSmoke?10800000:900000,nullptr);}MSG m;while(GetMessageW(&m,nullptr,0,0)>0){if(updateDialog&&GetAncestor(m.hwnd,GA_ROOT)==updateDialog&&m.message==WM_KEYDOWN){if(m.wParam==VK_ESCAPE){completeUpdateDialog(false);continue;}if(m.wParam==VK_RETURN&&GetFocus()!=GetDlgItem(updateDialog,903)){completeUpdateDialog(GetFocus()!=GetDlgItem(updateDialog,902));continue;}if(m.wParam==VK_TAB){auto later=GetDlgItem(updateDialog,902),primary=GetDlgItem(updateDialog,901);auto body=GetDlgItem(updateDialog,903);HWND order[]={body,IsWindowVisible(later)?later:nullptr,primary};int current=-1;for(int i=0;i<3;i++)if(order[i]&&order[i]==GetFocus())current=i;int step=(GetKeyState(VK_SHIFT)&0x8000)?-1:1;for(int i=1;i<=3;i++){int n=(current+step*i+6)%3;if(order[n]){SetFocus(order[n]);break;}}continue;}}if(m.message==WM_KEYDOWN){auto root=GetAncestor(m.hwnd,GA_ROOT);wchar_t name[64]{};GetClassNameW(root,name,64);if(wcscmp(name,L"KapoySticky.History")==0){if(m.wParam==VK_ESCAPE){DestroyWindow(root);continue;}if(m.wParam==VK_TAB){std::vector<HWND> order;for(int id:{1501,1502,1503,1504,1505,1506})if(IsWindowEnabled(GetDlgItem(root,id)))order.push_back(GetDlgItem(root,id));int n=(int)order.size(),i=0;for(int k=0;k<n;k++)if(order[k]==GetFocus())i=k;SetFocus(order[(i+n+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%n]);continue;}}if(wcscmp(name,L"KapoySticky.ThemeStudio")==0){if(m.wParam==VK_ESCAPE){DestroyWindow(root);continue;}if(m.wParam==VK_TAB){HWND order[]={GetDlgItem(root,1701),GetDlgItem(root,1702),GetDlgItem(root,1703),GetDlgItem(root,1704)};int i=0;for(int k=0;k<4;k++)if(order[k]==GetFocus())i=k;SetFocus(order[(i+4+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%4]);continue;}}if(wcscmp(name,L"KapoySticky.ProtectedBackup")==0){if(m.wParam==VK_ESCAPE){DestroyWindow(root);continue;}if(m.wParam==VK_RETURN){SendMessageW(root,WM_COMMAND,GetFocus()==GetDlgItem(root,1606)?1606:1605,0);continue;}if(m.wParam==VK_TAB){std::vector<HWND> order;for(int id:{1602,1604,1605,1606})if(IsWindowVisible(GetDlgItem(root,id)))order.push_back(GetDlgItem(root,id));int n=(int)order.size(),i=0;for(int k=0;k<n;k++)if(order[k]==GetFocus())i=k;SetFocus(order[(i+n+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%n]);continue;}}if(wcscmp(name,L"KapoySticky.BackupManager")==0){if(m.wParam==VK_ESCAPE){DestroyWindow(root);continue;}if(m.wParam==VK_TAB){std::vector<HWND> order;for(int id:{1401,1402,1403,1404,1406,1407,1408,1405})if(IsWindowEnabled(GetDlgItem(root,id)))order.push_back(GetDlgItem(root,id));int n=(int)order.size(),i=0;for(int k=0;k<n;k++)if(order[k]==GetFocus())i=k;SetFocus(order[(i+n+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%n]);continue;}}if(wcscmp(name,L"KapoySticky.Expansion")==0){if(m.wParam==VK_ESCAPE){DestroyWindow(root);continue;}if(m.wParam==VK_RETURN){SendMessageW(root,WM_COMMAND,GetFocus()==GetDlgItem(root,1304)?1304:1303,0);continue;}if(m.wParam==VK_TAB){HWND order[]={GetDlgItem(root,1302),GetDlgItem(root,1303),GetDlgItem(root,1304)};int i=0;for(int k=0;k<3;k++)if(order[k]==GetFocus())i=k;SetFocus(order[(i+3+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%3]);continue;}}if(wcscmp(name,L"KapoySticky.TemplateCatalog")==0){if(m.wParam==VK_ESCAPE){DestroyWindow(root);continue;}if(m.wParam==VK_RETURN){auto focus=GetFocus();int id=GetDlgCtrlID(focus);SendMessageW(root,WM_COMMAND,(id>=1203&&id<=1205)||id==1209||id==1210?id:1203,0);continue;}if(m.wParam==VK_TAB){HWND order[]={GetDlgItem(root,1201),GetDlgItem(root,1206),GetDlgItem(root,1207),GetDlgItem(root,1202),GetDlgItem(root,1203),GetDlgItem(root,1204),GetDlgItem(root,1205),GetDlgItem(root,1209),GetDlgItem(root,1210)};int i=0;for(int k=0;k<9;k++)if(order[k]==GetFocus())i=k;SetFocus(order[(i+9+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%9]);continue;}}if(wcscmp(name,L"KapoySticky.TemplateFill")==0){if(m.wParam==VK_ESCAPE){DestroyWindow(root);continue;}if(m.wParam==VK_RETURN){SendMessageW(root,WM_COMMAND,GetFocus()==GetDlgItem(root,1104)?1104:1103,0);continue;}if(m.wParam==VK_TAB){HWND order[]={GetDlgItem(root,1102),GetDlgItem(root,1103),GetDlgItem(root,1104)};int i=0;for(int k=0;k<3;k++)if(order[k]==GetFocus())i=k;SetFocus(order[(i+3+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%3]);continue;}}if(wcscmp(name,L"KapoySticky.NoteFind")==0){if(m.wParam==VK_ESCAPE){DestroyWindow(root);continue;}if(m.wParam==VK_RETURN){SendMessageW(root,WM_COMMAND,GetFocus()==GetDlgItem(root,1003)?1003:1002,0);continue;}if(m.wParam==VK_TAB){std::vector<HWND> order;for(int id:{1001,1005,1002,1006,1009,1003})if(IsWindowEnabled(GetDlgItem(root,id)))order.push_back(GetDlgItem(root,id));int i=0,n=(int)order.size();for(int k=0;k<n;k++)if(order[k]==GetFocus())i=k;SetFocus(order[(i+n+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%n]);continue;}}}if(m.message==WM_KEYDOWN&&m.wParam==VK_TAB){auto it=editors.find(GetAncestor(m.hwnd,GA_ROOT));if(it!=editors.end()&&m.hwnd==it->second->edit&&!(GetKeyState(VK_CONTROL)&0x8000)&&!(GetKeyState(VK_SHIFT)&0x8000)&&!(GetKeyState(VK_MENU)&0x8000)&&expandShortcut(*it->second))continue;if(it!=editors.end()){auto& e=*it->second;bool toolbar=false;for(auto button:e.toolbar)if(button==m.hwnd)toolbar=true;if(toolbar||(GetKeyState(VK_CONTROL)&0x8000)){std::vector<HWND> stops;for(auto h:{e.title,e.edit,e.tasks,e.taskInput,e.add})if(h&&IsWindowVisible(h)&&IsWindowEnabled(h))stops.push_back(h);for(auto h:e.toolbar)if(h&&IsWindowVisible(h)&&IsWindowEnabled(h))stops.push_back(h);if(!stops.empty()){auto found=std::find(stops.begin(),stops.end(),GetFocus());int i=found==stops.end()?0:(int)(found-stops.begin());int n=(int)stops.size();SetFocus(stops[(i+n+((GetKeyState(VK_SHIFT)&0x8000)?-1:1))%n]);continue;}}}}if(m.message==WM_KEYDOWN&&m.wParam==VK_SPACE&&!(GetKeyState(VK_CONTROL)&0x8000)&&!(GetKeyState(VK_MENU)&0x8000)&&!(GetKeyState(VK_SHIFT)&0x8000)){auto it=editors.find(GetAncestor(m.hwnd,GA_ROOT));if(it!=editors.end()&&m.hwnd==it->second->edit&&autoListSpace(*it->second))continue;}if(m.message==WM_KEYDOWN&&m.wParam==VK_RETURN){auto it=editors.find(GetAncestor(m.hwnd,GA_ROOT));if(it!=editors.end()&&m.hwnd==it->second->taskInput){SendMessageW(it->first,WM_COMMAND,43,0);continue;}}if(m.message==WM_KEYDOWN&&(GetKeyState(VK_CONTROL)&0x8000)){if(m.wParam==L'A'&&!(GetKeyState(VK_MENU)&0x8000)){wchar_t clsName[64]{};GetClassNameW(m.hwnd,clsName,64);if(_wcsicmp(clsName,L"Edit")==0||_wcsicmp(clsName,MSFTEDIT_CLASS)==0){SendMessageW(m.hwnd,EM_SETSEL,0,-1);continue;}}auto root=GetAncestor(m.hwnd,GA_ROOT);if(m.wParam==L'S'&&(editors.count(root)||root==listWindow)){if(!finalSave())showUpdateDialog(L"Save failed",L"Your notes remain open. Check available disk space and retry.");continue;}if(m.wParam==L'F'&&listWindow&&root==listWindow){SetFocus(searchBox);continue;}auto it=editors.find(root);if(it!=editors.end()&&m.wParam==L'F'){openNoteFind(*it->second);continue;}if(it!=editors.end()&&m.hwnd==it->second->edit&&!it->second->checklist){int action=0;if(GetKeyState(VK_SHIFT)&0x8000){if(m.wParam==L'H')action=1;else if(m.wParam==VK_OEM_PLUS)action=2;else if(m.wParam==VK_OEM_MINUS)action=3;}else if(m.wParam==L'L')action=4;else if(m.wParam==L'E')action=5;else if(m.wParam==L'R')action=6;if(action){workspaceFormat(*it->second,action);continue;}}if(it!=editors.end()&&m.hwnd==it->second->edit&&!it->second->checklist&&(GetKeyState(VK_SHIFT)&0x8000)&&m.wParam==L'V'){if(!noteLocked(*it->second))SendMessageW(m.hwnd,EM_PASTESPECIAL,CF_UNICODETEXT,0);continue;}if(it!=editors.end()&&m.hwnd==it->second->edit&&!it->second->checklist&&(m.wParam==L'Y'||(m.wParam==L'Z'&&(GetKeyState(VK_SHIFT)&0x8000)))){if(!noteLocked(*it->second))SendMessageW(m.hwnd,EM_REDO,0,0);continue;}if(it!=editors.end()&&(GetKeyState(VK_SHIFT)&0x8000)){if(m.wParam==L'T'){openTemplateCatalog(*it->second);continue;}if(m.wParam==L'C'){optionAction(root,4);continue;}if(m.wParam==L'D'){optionAction(root,6);continue;}}}TranslateMessage(&m);DispatchMessageW(&m);}watchdogStop=true;if(watchdogWake)SetEvent(watchdogWake);if(diagnostic.joinable())diagnostic.join();if(watchdogWake)CloseHandle(watchdogWake);CozyUI::releaseFonts();GdiplusShutdown(token);if(richEditModule)FreeLibrary(richEditModule);OleUninitialize();CloseHandle(mutex);return 0;}
