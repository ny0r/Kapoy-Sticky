using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;
public static partial class Program {
 static int CornerIndex(string hex){
  if(!ValidColor(hex))return 0;
  var c=(Color)ColorConverter.ConvertFromString(hex);
  int best=0, distance=int.MaxValue;
  for(int i=0;i<SimplePalette.Length;i++){var p=(Color)ColorConverter.ConvertFromString(SimplePalette[i]);int dr=c.R-p.R,dg=c.G-p.G,db=c.B-p.B;int d=dr*dr+dg*dg+db*db;if(d<distance){best=i;distance=d;}}
  return best;
 }
 static readonly string[] CornerNames={"Peach bunny","Mint bunny","Lilac bunny","Pink heart","Cloud","Peach bear","Cream cat","Moon"};
 static readonly string[] CornerColors={"#F8C8BA","#BDE4D6","#DCC5F4","#F5BCCF","#E4F2FF","#F7C5A6","#FFF4DC","#FBE5AA"};
 static readonly string[] CornerShapes={
  "M8,37 Q8,25 19,22 Q12,3 21,4 Q29,5 31,19 Q35,19 38,19 Q43,3 50,6 Q57,10 48,24 Q60,29 56,42 Q52,55 32,55 Q12,55 8,37 Z",
  "M8,37 Q8,25 19,22 Q12,3 21,4 Q29,5 31,19 Q35,19 38,19 Q43,3 50,6 Q57,10 48,24 Q60,29 56,42 Q52,55 32,55 Q12,55 8,37 Z",
  "M8,37 Q8,25 19,22 Q12,3 21,4 Q29,5 31,19 Q35,19 38,19 Q43,3 50,6 Q57,10 48,24 Q60,29 56,42 Q52,55 32,55 Q12,55 8,37 Z",
  "M7,27 Q7,13 20,13 Q28,13 32,22 Q37,13 45,13 Q58,13 58,27 Q58,41 32,55 Q7,41 7,27 Z",
  "M7,39 Q3,28 15,25 Q15,12 28,13 Q39,8 46,21 Q60,22 58,39 Q57,53 32,55 Q8,53 7,39 Z",
  "M9,34 Q3,24 9,17 Q15,11 23,20 Q32,15 41,20 Q49,11 55,17 Q61,24 55,34 Q59,53 32,55 Q5,53 9,34 Z",
  "M8,36 L8,12 Q9,8 13,12 L24,22 Q32,19 40,22 L51,12 Q55,8 56,12 L56,36 Q59,54 32,55 Q5,54 8,36 Z",
  "M34,7 Q10,5 7,29 Q4,53 31,56 Q49,56 58,40 Q34,45 26,28 Q20,15 34,7 Z"
 };
 static Viewbox CornerCompanion(string color,double size=26){
  int i=CornerIndex(color);var canvas=new Canvas{Width=64,Height=64};var ink=CozyBrush("#59474B");
  canvas.Children.Add(new System.Windows.Shapes.Path{Data=Geometry.Parse(CornerShapes[i]),Fill=CozyBrush(CornerColors[i]),Stroke=ink,StrokeThickness=1.9,StrokeLineJoin=PenLineJoin.Round});
  void Dot(double x,double y,double width,double height,Brush fill){var e=new Ellipse{Width=width,Height=height,Fill=fill};Canvas.SetLeft(e,x);Canvas.SetTop(e,y);canvas.Children.Add(e);}
  double x=i==7?18:0;Dot(20-x/2,32,4,4,ink);Dot(39-x,32,4,4,ink);Dot(14-x/2,39,7,5,CozyBrush("#F0A8AC"));Dot(43-x,39,7,5,CozyBrush("#F0A8AC"));
  canvas.Children.Add(new System.Windows.Shapes.Path{Data=Geometry.Parse(i==7?"M19,39 Q22,43 25,39":"M28,39 Q32,44 36,39"),Stroke=ink,StrokeThickness=1.8,StrokeEndLineCap=PenLineCap.Round});
  return new Viewbox{Width=size,Height=size,Child=canvas,ToolTip=CornerNames[i],IsHitTestVisible=false,VerticalAlignment=VerticalAlignment.Center};
 }
 static void TestCornerCompanions(){for(int i=0;i<SimplePalette.Length;i++){if(CornerIndex(SimplePalette[i])!=i)throw new Exception("Companion color mismatch");var v=CornerCompanion(SimplePalette[i]);if(v.Child is not Canvas c||c.Children.Count!=6||v.Width!=26)throw new Exception("Corner companion construction failed");}if(CornerIndex("#F8DFA8")!=0||CornerIndex("invalid")!=0)throw new Exception("Legacy color mapping failed");}
}
