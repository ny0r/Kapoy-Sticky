#pragma once
#include <gdiplus.h>
#include "store.hpp"
namespace CozyMood {
inline const wchar_t* names[]={L"Happy",L"Sleepy",L"Focused",L"Sad",L"Shocked",L"Excited",L"Angry",L"Confused"};
inline const wchar_t* animals[]={L"Bunny",L"Cat",L"Bear",L"Fox",L"Panda",L"Dog",L"Hamster",L"Chick"};
inline int animal(const json& n){auto s=str(n,"Animal");for(int i=0;i<8;i++)if(s==utf8(animals[i]))return i;return 0;}
inline int index(const json& n){auto s=str(n,"Mood");for(int i=0;i<8;i++)if(s==utf8(names[i]))return i;return 0;}
inline void draw(Gdiplus::Graphics& g,float x,float y,float size,int mood,Gdiplus::Color ink=Gdiplus::Color(255,55,41,35),int species=0){
 using namespace Gdiplus;
 auto state=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(size/100.f,size/100.f);g.SetSmoothingMode(SmoothingModeAntiAlias);
 species=species>=0&&species<8?species:0;Color outline(255,102,80,90);Pen edge(outline,2.5f);Color coats[]={Color(255,255,248,239),Color(255,225,218,237),Color(255,204,158,119),Color(255,246,170,104),Color(255,255,250,244),Color(255,223,185,146),Color(255,246,211,167),Color(255,255,227,126)};SolidBrush coat(coats[species]),inner(Color(255,247,184,194)),black(Color(255,69,58,64));
 auto ellipse=[&](SolidBrush& b,int x,int y,int w,int h){g.FillEllipse(&b,x,y,w,h);g.DrawEllipse(&edge,x,y,w,h);};
 if(species==0){ellipse(coat,19,0,19,39);ellipse(coat,62,0,19,39);g.FillEllipse(&inner,25,5,7,24);g.FillEllipse(&inner,68,5,7,24);}else if(species==1||species==3){Point a[]={{12,38},{14,5},{42,28}},b[]={{58,28},{86,5},{88,38}};g.FillPolygon(&coat,a,3);g.DrawPolygon(&edge,a,3);g.FillPolygon(&coat,b,3);g.DrawPolygon(&edge,b,3);}else if(species!=7){auto& ear=species==4||species==5?black:coat;ellipse(ear,5,12,26,29);ellipse(ear,69,12,26,29);}else{Point tuft[]={{40,26},{36,6},{50,15},{62,5},{60,28}};g.FillPolygon(&coat,tuft,5);g.DrawPolygon(&edge,tuft,5);}
 ellipse(coat,8,23,84,66);if(species==4){g.FillEllipse(&black,23,44,19,20);g.FillEllipse(&black,58,44,19,20);}if(species==3){SolidBrush white(Color(255,255,245,223));g.FillEllipse(&white,17,56,66,26);}if(species==7){SolidBrush beak(Color(255,232,146,62));g.FillEllipse(&beak,43,62,14,9);}
 g.TranslateTransform(17.f,35.f);g.ScaleTransform(.66f,.75f);ink=Color(255,55,41,35);
 Pen pen(ink,3.8f);pen.SetStartCap(LineCapRound);pen.SetEndCap(LineCapRound);SolidBrush dark(ink),blush(Color(255,243,159,185));
 if(mood==1||mood==5){float cy=mood==1?39.f:12.f;g.DrawBezier(&pen,15.f,25.f,22.f,cy,28.f,cy,35.f,25.f);g.DrawBezier(&pen,65.f,25.f,72.f,cy,78.f,cy,85.f,25.f);}
 else{float radius=mood==4?7.f:5.f;g.FillEllipse(&dark,25.f-radius,26.f-radius,2*radius,2*radius);g.FillEllipse(&dark,75.f-radius,26.f-radius,2*radius,2*radius);}
 if(mood==2||mood==6){g.DrawLine(&pen,14.f,10.f,35.f,15.f);g.DrawLine(&pen,65.f,15.f,86.f,10.f);}
 if(mood==0||mood==5){g.FillEllipse(&blush,3,35,14,8);g.FillEllipse(&blush,83,35,14,8);}
 if(mood==1||mood==4){float r=mood==1?3.f:7.f;g.FillEllipse(&dark,50.f-r,44.f-r,2*r,2*r);}
 else if(mood==3||mood==6)g.DrawBezier(&pen,39.f,49.f,44.f,36.f,56.f,36.f,61.f,49.f);
 else if(mood==2)g.DrawLine(&pen,41.f,44.f,59.f,44.f);
 else if(mood==7){PointF pts[]={{37,45},{45,40},{54,47},{63,41}};g.DrawLines(&pen,pts,4);}
 else g.DrawBezier(&pen,38.f,39.f,45.f,54.f,55.f,54.f,62.f,39.f);
 if(mood==3){SolidBrush tear(Color(255,131,200,232));g.FillEllipse(&tear,77,34,8,12);}
 if(mood==1){g.DrawLine(&pen,83.f,5.f,92.f,5.f);g.DrawLine(&pen,92.f,5.f,83.f,14.f);g.DrawLine(&pen,83.f,14.f,92.f,14.f);}
 g.Restore(state);
}
inline void test(){for(int a=0;a<8;a++)for(int i=0;i<8;i++){json n={{"Animal",utf8(animals[a])},{"Mood",utf8(names[i])},{"Color","#F9E4AC"}};if(index(n)!=i||animal(n)!=a)throw std::runtime_error("Companion mapping");n["Color"]="#CEE8D6";if(index(n)!=i||animal(n)!=a)throw std::runtime_error("Companion/color independence");}if(animal(json::object())!=0||index(json::object())!=0)throw std::runtime_error("Legacy fallback");}
}
