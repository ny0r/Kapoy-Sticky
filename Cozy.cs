using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;
using System.Windows.Automation;
using System.Windows.Media.Effects;
public static partial class Program {
 static Brush CozyBrush(string hex){var b=new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex));b.Freeze();return b;}
 static Brush CozySurface=>CozyBrush(preferences.DarkMode?"#23232B":"#FFF9F3");
 static Brush CozyInk=>CozyBrush(preferences.DarkMode?"#F4EDE8":"#443B3D");
 static Brush CozyMuted=>CozyBrush(preferences.DarkMode?"#C7BBC4":"#786B72");
 static Brush CozyButton=>CozyBrush(preferences.DarkMode?"#35343E":"#F1E8E3");
 static ControlTemplate RoundedButton(){
  var t=new ControlTemplate(typeof(Button));var b=new FrameworkElementFactory(typeof(Border));b.SetValue(Border.CornerRadiusProperty,new CornerRadius(8));b.SetBinding(Border.BackgroundProperty,new System.Windows.Data.Binding("Background"){RelativeSource=new System.Windows.Data.RelativeSource(System.Windows.Data.RelativeSourceMode.TemplatedParent)});b.SetBinding(Border.PaddingProperty,new System.Windows.Data.Binding("Padding"){RelativeSource=new System.Windows.Data.RelativeSource(System.Windows.Data.RelativeSourceMode.TemplatedParent)});
  var c=new FrameworkElementFactory(typeof(ContentPresenter));c.SetValue(FrameworkElement.HorizontalAlignmentProperty,HorizontalAlignment.Center);c.SetValue(FrameworkElement.VerticalAlignmentProperty,VerticalAlignment.Center);b.AppendChild(c);t.VisualTree=b;
  var hover=new Trigger{Property=UIElement.IsMouseOverProperty,Value=true};hover.Setters.Add(new Setter(UIElement.OpacityProperty,.8));t.Triggers.Add(hover);
  var pressed=new Trigger{Property=System.Windows.Controls.Primitives.ButtonBase.IsPressedProperty,Value=true};pressed.Setters.Add(new Setter(UIElement.OpacityProperty,.6));t.Triggers.Add(pressed);return t;
 }
 static ControlTemplate? cozyTemplate;
 static void CozyStyle(Button b){b.Template=cozyTemplate??=RoundedButton();b.Background=CozyButton;b.Foreground=CozyInk;b.FontFamily=new FontFamily("Segoe UI");b.FontSize=12;}
 static void NoteButton(Button b,Brush ink){b.Background=Brushes.Transparent;b.Foreground=ink;if(b.Content is System.Windows.Shapes.Path p)p.Stroke=ink;}
 static Viewbox Companion(string mood){
  int index=Array.IndexOf(moods,mood);if(index<0)index=0;
  var canvas=new Canvas{Width=64,Height=64};
  var fill=CozyBrush(new[]{"#F8C8BA","#F5BCCF","#FFE09A","#C6DDF1","#E1C5F4","#DCC1A5","#BDE4D6","#D6E6AA"}[index]);
  void Shape(string data,Brush color){var p=new System.Windows.Shapes.Path{Data=Geometry.Parse(data),Fill=color,Stroke=CozyBrush("#59474B"),StrokeThickness=1.6,StrokeLineJoin=PenLineJoin.Round};canvas.Children.Add(p);}
  void Dot(double x,double y,double size,Brush color){var e=new Ellipse{Width=size,Height=size,Fill=color};Canvas.SetLeft(e,x);Canvas.SetTop(e,y);canvas.Children.Add(e);}
  Shape((index%3) switch{0=>"M8,38 Q5,25 17,20 Q13,4 22,7 Q28,8 31,19 Q38,7 45,10 Q51,14 46,23 Q60,29 55,43 Q51,55 31,55 Q12,55 8,38 Z",1=>"M8,34 Q8,17 19,18 Q26,18 32,27 Q38,18 45,18 Q57,18 57,34 Q56,47 32,57 Q9,47 8,34 Z",_=>"M7,39 Q3,28 15,25 Q15,12 28,13 Q39,8 46,21 Q60,22 58,39 Q57,53 32,55 Q8,53 7,39 Z"},fill);
  var ink=CozyBrush("#59474B");Dot(21,32,4,ink);Dot(40,32,4,ink);Dot(15,39,7,CozyBrush("#F4A8AE"));Dot(43,39,7,CozyBrush("#F4A8AE"));
  var mouth=new System.Windows.Shapes.Path{Data=Geometry.Parse(index==3?"M29,42 Q32,39 35,42":"M28,40 Q32,45 36,40"),Stroke=ink,StrokeThickness=1.6,StrokeEndLineCap=PenLineCap.Round};canvas.Children.Add(mouth);
  return new Viewbox{Width=38,Height=38,Child=canvas};
 }
 static void TestCozy(){foreach(var m in moods){var v=Companion(m);if(v.Child is not Canvas c||c.Children.Count<6)throw new Exception("Mood companion failed");}var b=new Button();CozyStyle(b);if(b.Template==null)throw new Exception("Cozy template missing");}
}
