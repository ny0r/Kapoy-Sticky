using System;
using System.IO;
using System.Linq;
using System.Diagnostics;
using System.Text.Json;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Automation;
public static partial class Program {
 static readonly Dictionary<string,string> Icons=new(){
  ["+"]="M12,5 L12,19 M5,12 L19,12",["Theme"]="M12,3 A9,9 0 1 0 12,21 A9,9 0 1 0 12,3 M12,3 L12,21",
  ["Gradient"]="M4,4 L20,4 L20,20 L4,20 Z M4,20 L20,4",["Hide"]="M5,12 L19,12",
  ["•••"]="M5,12 L7,12 M11,12 L13,12 M17,12 L19,12",["Undo"]="M9,5 L4,10 L9,15 M4,10 L14,10 Q20,10 20,17",
  ["Redo"]="M15,5 L20,10 L15,15 M20,10 L10,10 Q4,10 4,17",["Trash"]="M4,6 L20,6 M9,6 L9,3 L15,3 L15,6 M6,6 L7,21 L17,21 L18,6 M10,10 L10,17 M14,10 L14,17",
  ["×"]="M6,6 L18,18 M18,6 L6,18",["⌂"]="M3,11 L12,3 L21,11 M6,9 L6,21 L18,21 L18,9",
  ["Reset"]="M4,10 A8,8 0 1 1 6,18 M4,4 L4,10 L10,10",["⋯"]="M5,12 L7,12 M11,12 L13,12 M17,12 L19,12",
  ["▶ / Ⅱ"]="M4,5 L4,19 L13,12 Z M17,5 L17,19 M21,5 L21,19"
 };
 static void StyleIcon(Button b,string label){
  if(!Icons.TryGetValue(label,out var data))return;
  var geometry=Geometry.Parse(data);geometry.Freeze();
  b.Content=new System.Windows.Shapes.Path{Data=geometry,Stroke=Brushes.WhiteSmoke,StrokeThickness=1.7,StrokeStartLineCap=PenLineCap.Round,StrokeEndLineCap=PenLineCap.Round,StrokeLineJoin=PenLineJoin.Round,Width=15,Height=15,Stretch=Stretch.Uniform};
  b.Width=28;b.Height=28;b.Padding=new Thickness(5);b.ToolTip=label switch{"+"=>"New note","•••"=>"Note details","⌂"=>"Dashboard","×"=>"Close or remove","⋯"=>"More actions","▶ / Ⅱ"=>"Play or pause",_=>label};AutomationProperties.SetName(b,b.ToolTip.ToString());
 }
 static readonly Dictionary<Guid,Action> pendingRich=new();
 static void FlushRich(){foreach(var entry in pendingRich.ToArray()){entry.Value();pendingRich.Remove(entry.Key);}}
 static void FlushRich(Guid id){if(pendingRich.Remove(id,out var capture))capture();}
 static void Benchmark(string output){
  var dir=System.IO.Path.Combine(System.IO.Path.GetTempPath(),"KapoyBench-"+Guid.NewGuid());var s=new Store(System.IO.Path.Combine(dir,"notes.json"));
  try{
   var sample=Enumerable.Range(0,1000).Select(i=>new Note{Title="Note "+i,Text=new string('x',512),Folder="Work",Tags=i%2==0?"proof":"design"}).ToList();
   s.Save(sample);_ = s.Load(); // warm up serialization
   var writes=new List<double>();var reads=new List<double>();var searches=new List<double>();List<Note> loaded=new();int matches=0;
   for(int run=0;run<7;run++){var sw=Stopwatch.StartNew();s.Save(sample);writes.Add(sw.Elapsed.TotalMilliseconds);sw.Restart();loaded=s.Load();reads.Add(sw.Elapsed.TotalMilliseconds);sw.Restart();for(int i=0;i<100;i++)matches=loaded.Count(n=>Matches(n,0,"proof"));searches.Add(sw.Elapsed.TotalMilliseconds);if(loaded.Count!=1000||matches!=500)throw new Exception("Benchmark integrity failed");}
   double Median(List<double> values)=>values.OrderBy(x=>x).ElementAt(values.Count/2);
   var write=Median(writes);var read=Median(reads);var search=Median(searches);
   using var p=Process.GetCurrentProcess();p.Refresh();
   File.WriteAllText(output,JsonSerializer.Serialize(new{notes=loaded.Count,matches,saveMs=write,loadMs=read,search100Ms=search,workingSetBytes=p.WorkingSet64,writes,reads,searches,scope="Median of seven warmed headless runs; not interactive startup"},new JsonSerializerOptions{WriteIndented=true}));
   if(loaded.Count!=1000||matches!=500||write>500||read>500||search>500)throw new Exception("Performance regression");
  }finally{Directory.Delete(dir,true);}
 }
 static void TestPolish(){foreach(var item in Icons){if(Geometry.Parse(item.Value).Bounds.IsEmpty)throw new Exception("Invalid icon: "+item.Key);}int calls=0;var id=Guid.NewGuid();pendingRich[id]=()=>calls++;pendingRich[id]=()=>calls++;FlushRich();if(calls!=1||pendingRich.Count!=0)throw new Exception("Debounce failed");}
}
