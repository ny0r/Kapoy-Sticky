#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <map>
#include <utility>
namespace CozyUI {
using namespace Gdiplus;
inline Color cream(255,249,246,239), white(255,255,254,252), ink(255,55,43,36), muted(255,129,117,105), border(255,229,221,210), orange(255,255,151,54), coral(255,255,111,73);
inline bool darkTheme=false;
inline int themeId=0;
inline const wchar_t* themeNames[]={L"Minimal Light",L"Midnight Pastel",L"AMOLED Black",L"Forest Dark",L"Ocean Blue",L"Lavender"};
inline Color activeFillCpp(){switch(themeId){case 2:return Color(255,37,37,37);case 3:return Color(255,48,83,69);case 4:return Color(255,42,67,95);case 5:return Color(255,220,205,240);default:return darkTheme?Color(255,65,43,65):Color(255,255,239,219);}}
inline Color pressedFillCpp(){switch(themeId){case 2:return Color(255,54,54,54);case 3:return Color(255,59,100,82);case 4:return Color(255,54,86,118);case 5:return Color(255,204,186,230);default:return darkTheme?Color(255,83,57,83):Color(255,245,224,198);}}
inline void selectThemeCpp(int id){
 themeId=id>=0&&id<6?id:0;darkTheme=themeId>=1&&themeId<=4;
 cream=darkTheme?Color(255,16,17,25):Color(255,249,246,239);white=darkTheme?Color(255,25,27,38):Color(255,255,254,252);ink=darkTheme?Color(255,245,241,236):Color(255,55,43,36);muted=darkTheme?Color(255,190,191,207):Color(255,129,117,105);border=darkTheme?Color(255,48,51,68):Color(255,229,221,210);
 orange=Color(255,255,151,54);coral=Color(255,255,111,73);
 switch(themeId){
 case 2:cream=Color(255,0,0,0);white=Color(255,18,18,18);ink=Color(255,240,240,240);muted=Color(255,170,170,170);border=Color(255,52,52,52);orange=Color(255,86,86,86);coral=Color(255,58,58,58);break;
 case 3:cream=Color(255,20,38,32);white=Color(255,32,58,48);ink=Color(255,231,245,235);muted=Color(255,166,196,178);border=Color(255,68,98,82);orange=Color(255,49,114,83);coral=Color(255,34,92,67);break;
 case 4:cream=Color(255,19,32,48);white=Color(255,30,48,67);ink=Color(255,229,240,255);muted=Color(255,171,195,224);border=Color(255,61,88,117);orange=Color(255,55,104,165);coral=Color(255,42,80,139);break;
 case 5:cream=Color(255,242,235,250);white=Color(255,250,246,255);ink=Color(255,66,47,94);muted=Color(255,111,91,140);border=Color(255,211,194,233);orange=Color(255,133,93,177);coral=Color(255,106,70,149);break;
 }
}
#ifdef KAPOY_RUST_CORE
struct NativePalette { unsigned colors[9]; };
static_assert(sizeof(NativePalette)==36);
extern "C" NativePalette kapoy_palette(int);
inline Color activeFill(){return Color(kapoy_palette(themeId).colors[7]);}
inline Color pressedFill(){return Color(kapoy_palette(themeId).colors[8]);}
inline void selectTheme(int id){
 themeId=id>=0&&id<6?id:0;
 darkTheme=themeId>=1&&themeId<=4;
 const auto palette=kapoy_palette(themeId);
 Color* slots[]={&cream,&white,&ink,&muted,&border,&orange,&coral};
 for(int i=0;i<7;++i)*slots[i]=Color(palette.colors[i]);
}
#else
inline Color activeFill(){return activeFillCpp();}
inline Color pressedFill(){return pressedFillCpp();}
inline void selectTheme(int id){selectThemeCpp(id);}
#endif
inline void theme(bool dark){selectTheme(dark?1:0);}
inline COLORREF rgb(Color c){return RGB(c.GetR(),c.GetG(),c.GetB());}
inline void rounded(Graphics& g,RectF r,float radius,Brush& brush,Pen* outline=nullptr){
 if(r.Width<=0||r.Height<=0)return;auto state=g.Save();g.SetSmoothingMode(SmoothingModeAntiAlias);g.SetPixelOffsetMode(PixelOffsetModeHalf);if(outline){float inset=outline->GetWidth()/2.f;r.Inflate(-inset,-inset);}if(r.Width<=0||r.Height<=0){g.Restore(state);return;}float d=(std::min)(radius*2,(std::min)(r.Width,r.Height));GraphicsPath p;p.AddArc(r.X,r.Y,d,d,180,90);p.AddArc(r.GetRight()-d,r.Y,d,d,270,90);p.AddArc(r.GetRight()-d,r.GetBottom()-d,d,d,0,90);p.AddArc(r.X,r.GetBottom()-d,d,d,90,90);p.CloseFigure();g.FillPath(&brush,&p);if(outline)g.DrawPath(outline,&p);g.Restore(state);
}
inline std::map<std::pair<int,int>,HFONT> fonts;
inline HFONT fontFor(int size,int weight=FW_NORMAL){auto key=std::make_pair(size,weight);auto it=fonts.find(key);if(it!=fonts.end())return it->second;auto h=CreateFontW(-size,0,0,0,weight,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");if(h)fonts.emplace(key,h);return h;}
inline void releaseFonts(){for(auto& entry:fonts)DeleteObject(entry.second);fonts.clear();}
inline void text(Graphics& g,const wchar_t* s,RectF r,float size=15,bool bold=false,Color c=ink,bool centered=false){
 if(r.Width<=0||r.Height<=0)return;
 // Use classic GDI text to avoid GDI+ font discovery and font fallback stalls.
 HDC dc=g.GetHDC();if(!dc)return;int state=SaveDC(dc);HFONT font=fontFor((int)size,bold?FW_SEMIBOLD:FW_NORMAL);auto old=SelectObject(dc,font?font:GetStockObject(DEFAULT_GUI_FONT));SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(c.GetR(),c.GetG(),c.GetB()));RECT box{(LONG)r.X,(LONG)r.Y,(LONG)r.GetRight(),(LONG)r.GetBottom()};DrawTextW(dc,s,-1,&box,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX|(centered?DT_CENTER:DT_LEFT));SelectObject(dc,old);if(state)RestoreDC(dc,state);g.ReleaseHDC(dc);
}
inline void button(HDC dc,RECT r,const wchar_t* label,bool primary,bool active,bool down,bool focus,Color background=cream){int width=r.right-r.left,height=r.bottom-r.top;if(width<=0||height<=0)return;HDC mem=CreateCompatibleDC(dc);HBITMAP bitmap=mem?CreateCompatibleBitmap(dc,width,height):nullptr;HGDIOBJ old=bitmap?SelectObject(mem,bitmap):nullptr;bool buffered=old&&old!=HGDI_ERROR;HDC surface=buffered?mem:dc;RECT original=r;if(buffered)r={0,0,width,height};{Graphics g(surface);g.SetSmoothingMode(SmoothingModeAntiAlias);g.Clear(background);RectF box((float)r.left+1,(float)r.top+1,(float)(r.right-r.left-2),(float)(r.bottom-r.top-2));Pen p(active?Color(255,242,164,93):border,1);if(primary){LinearGradientBrush b(box,down?coral:orange,coral,LinearGradientModeHorizontal);rounded(g,box,12,b);}else{SolidBrush b(down?pressedFill():active?activeFill():white);rounded(g,box,10,b,&p);}text(g,label,box,14,false,primary?Color::White:ink,true);if(focus&&box.Width>10&&box.Height>10){RectF ring=box;ring.Inflate(-3.f,-3.f);Pen outline(primary?Color::White:ink,1.4f);outline.SetDashStyle(DashStyleDot);g.DrawRectangle(&outline,ring);}}if(buffered){BitBlt(dc,original.left,original.top,width,height,mem,0,0,SRCCOPY);SelectObject(mem,old);}if(bitmap)DeleteObject(bitmap);if(mem)DeleteDC(mem);}

inline void paintButton(const DRAWITEMSTRUCT* d,bool primary=false,bool active=false,Color background=cream){wchar_t s[256]{};GetWindowTextW(d->hwndItem,s,256);button(d->hDC,d->rcItem,s,primary,active,(d->itemState&ODS_SELECTED)!=0,(d->itemState&ODS_FOCUS)!=0,background);}
}
