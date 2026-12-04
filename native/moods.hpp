#pragma once
#include <gdiplus.h>
#include "store.hpp"
namespace CozyMood {
inline const wchar_t* names[]={L"Happy",L"Sleepy",L"Focused",L"Sad",L"Shocked",L"Excited",L"Angry",L"Confused"};
inline int index(const json& n){auto s=str(n,"Mood");for(int i=0;i<8;i++)if(s==utf8(names[i]))return i;return 0;}
inline void draw(Gdiplus::Graphics& g,float x,float y,float size,int mood,Gdiplus::Color ink=Gdiplus::Color(255,55,41,35)){
 using namespace Gdiplus;
 auto state=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(size/100.f,size/100.f);g.SetSmoothingMode(SmoothingModeAntiAlias);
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
 if(mood==1){g.DrawLine(&pen,83.f,5.f,92.f,5.f);g.DrawLine(&pen,92.f,5.f,83.f,14.f);g.DrawLine(&pen,83.f,14.f,92.f,14.f);}
 g.Restore(state);
}
inline void test(){for(int i=0;i<8;i++){json n={{"Mood",utf8(names[i])},{"Color","#F9E4AC"}};if(index(n)!=i)throw std::runtime_error("Mood mapping");n["Color"]="#CEE8D6";if(index(n)!=i)throw std::runtime_error("Mood/color independence");}}
}
