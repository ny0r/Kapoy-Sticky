using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Documents;
public sealed class DesktopSettings {
 public int FocusMinutes {get;set;}=25;
 public int BreakMinutes {get;set;}=5;
 public string DefaultColor {get;set;}="#F8DFA8";
 public bool DarkMode {get;set;}
 public bool Animations {get;set;}=true;
 public bool UpdateChecks {get;set;}=true;
 public bool StartIsland {get;set;}
 public Dictionary<string,int> FocusByDay {get;set;}=new();
}
public static partial class Program {
 static DesktopSettings preferences=new();
 static string SettingsPath=>Path.Combine(Path.GetDirectoryName(store.PathName)!,"desktop.json");
 static DesktopSettings ReadPreferences(string path){
  try{var p=JsonSerializer.Deserialize<DesktopSettings>(File.ReadAllText(path))??new();p.FocusMinutes=Math.Clamp(p.FocusMinutes,1,180);p.BreakMinutes=Math.Clamp(p.BreakMinutes,1,60);if(!ValidColor(p.DefaultColor))p.DefaultColor="#F8DFA8";p.FocusByDay??=new();return p;}catch{return new();}
 }
 static void SavePreferences(){
  try{Directory.CreateDirectory(Path.GetDirectoryName(SettingsPath)!);File.WriteAllText(SettingsPath+".tmp",JsonSerializer.Serialize(preferences));File.Move(SettingsPath+".tmp",SettingsPath,true);}catch(Exception e){MessageBox.Show("Settings save failed: "+e.Message);}
 }
 static bool Active(Note n)=>!n.Archived&&!n.Trashed;
 static void HideAll(){foreach(var n in notes.Where(Active)){n.Hidden=true;if(windows.TryGetValue(n.Id,out var w))w.Hide();}Changed();}
 static void ShowAll(){foreach(var n in notes.Where(Active).ToArray())Show(n);Changed();}
 static void ArrangeNotes(){
  var a=SystemParameters.WorkArea;int i=0;
  foreach(var n in notes.Where(n=>Active(n)&&!n.Hidden)){
   var pos=TilePosition(a,i++);n.X=pos.X;n.Y=pos.Y;n.Width=pos.Width;n.Height=pos.Height;
   if(windows.TryGetValue(n.Id,out var w)){w.Left=n.X;w.Top=n.Y;w.Width=n.Width;w.Height=n.Height;}
  }Changed();
 }
 static Rect TilePosition(Rect a,int index){double width=Math.Min(310,Math.Max(240,a.Width-16)),height=Math.Min(280,Math.Max(200,a.Height-16));int cols=Math.Max(1,(int)(a.Width/(width+12))),rows=Math.Max(1,(int)(a.Height/(height+12)));int slot=index%(cols*rows);return new Rect(a.Left+8+(slot%cols)*(width+12),a.Top+8+(slot/cols)*(height+12),width,height);}
 static void DesktopManager(){var w=Dialog("Desktop widgets",480,500);var p=new StackPanel{Margin=new Thickness(16)};var counts=new TextBlock{FontSize=19,Margin=new Thickness(4,12,4,12)};p.Children.Add(counts);
  void Refresh()=>counts.Text=notes.Count(n=>Active(n)&&!n.Hidden)+" visible / "+notes.Count(Active)+" active notes";
  p.Children.Add(Btn("Show all active notes",()=>{ShowAll();Refresh();}));p.Children.Add(Btn("Hide all notes",()=>{HideAll();Refresh();}));p.Children.Add(Btn("Arrange visible notes",ArrangeNotes));p.Children.Add(Btn("Open focus island",Focus));p.Children.Add(Btn("Personalization",Settings));w.Content=p;Refresh();w.Show();
 }
 static void Settings(){
  var w=Dialog("Personalization",480,600);var p=new StackPanel{Margin=new Thickness(16)};
  TextBox Field(string title,string value){p.Children.Add(new TextBlock{Text=title,Margin=new Thickness(4,8,4,2)});var t=new TextBox{Text=value,Margin=new Thickness(4)};p.Children.Add(t);return t;}
  var focus=Field("Focus minutes (1–180)",preferences.FocusMinutes.ToString());var rest=Field("Break minutes (1–60)",preferences.BreakMinutes.ToString());var color=Field("Default note color (#RRGGBB)",preferences.DefaultColor);
  CheckBox Flag(string name,bool value){var b=new CheckBox{Content=name,IsChecked=value,Foreground=CozyInk,Margin=new Thickness(4,8,4,4)};p.Children.Add(b);return b;}
  var dark=Flag("Dark mode (applies to newly opened windows)",preferences.DarkMode);var animate=Flag("Window animations",preferences.Animations);var updates=Flag("Check GitHub for updates on launch",preferences.UpdateChecks);var start=Flag("Show focus island on launch",preferences.StartIsland);
  p.Children.Add(Btn("Save preferences",()=>{if(!int.TryParse(focus.Text,out int f)||f<1||f>180||!int.TryParse(rest.Text,out int r)||r<1||r>60||!ValidColor(color.Text)){MessageBox.Show("Check the minutes and color values.");return;}preferences.FocusMinutes=f;preferences.BreakMinutes=r;preferences.DefaultColor=color.Text;preferences.DarkMode=dark.IsChecked==true;preferences.Animations=animate.IsChecked==true;preferences.UpdateChecks=updates.IsChecked==true;preferences.StartIsland=start.IsChecked==true;SavePreferences();w.Close();}));
  p.Children.Add(Btn("Windows startup",ToggleStartup));p.Children.Add(Btn("Create Start menu shortcut",CreateShortcut));w.Content=new ScrollViewer{Content=p};w.ShowDialog();
 }
 static void CreateShortcut(){
  try{var dir=Environment.GetFolderPath(Environment.SpecialFolder.Programs);Directory.CreateDirectory(dir);var target=Environment.ProcessPath??throw new InvalidOperationException("Executable unavailable");var type=Type.GetTypeFromProgID("WScript.Shell")??throw new InvalidOperationException("Windows shortcut service unavailable");dynamic shell=Activator.CreateInstance(type)!;dynamic link=shell.CreateShortcut(Path.Combine(dir,"Kapoy Sticky.lnk"));link.TargetPath=target;link.WorkingDirectory=Path.GetDirectoryName(target);link.Description="Kapoy Sticky";link.IconLocation=target+",0";link.Save();MessageBox.Show("Start menu shortcut created.");}catch(Exception e){MessageBox.Show(e.Message);}
 }
 static void RecordFocus(int minutes){var day=DateTime.Today.ToString("yyyy-MM-dd");preferences.FocusByDay[day]=preferences.FocusByDay.GetValueOrDefault(day)+minutes;SavePreferences();}
 static void Analytics(){
  var w=Dialog("Productivity overview",480,540);var p=new StackPanel{Margin=new Thickness(16)};var active=notes.Where(Active).ToList();var tasks=active.SelectMany(n=>n.Tasks).ToList();int done=tasks.Count(t=>t.Done);
  void Metric(string label,int value){p.Children.Add(new TextBlock{Text=value.ToString(),FontSize=26,FontWeight=FontWeights.SemiBold,Margin=new Thickness(4,10,4,0)});p.Children.Add(new TextBlock{Text=label,Foreground=CozyMuted,Margin=new Thickness(4,0,4,8)});}
  Metric("Active notes",active.Count);Metric("Completed checklist items",done);Metric("Remaining checklist items",tasks.Count-done);Metric("Focus minutes in the last 7 days",Enumerable.Range(0,7).Sum(i=>preferences.FocusByDay.GetValueOrDefault(DateTime.Today.AddDays(-i).ToString("yyyy-MM-dd"))));
  p.Children.Add(new TextBlock{Text="Focus history • minutes",Margin=new Thickness(4,10,4,4)});
  for(int i=6;i>=0;i--){var day=DateTime.Today.AddDays(-i);int mins=preferences.FocusByDay.GetValueOrDefault(day.ToString("yyyy-MM-dd"));p.Children.Add(new TextBlock{Text=day.ToString("ddd MMM d")+"   "+mins,Margin=new Thickness(4)});}
  w.Content=new ScrollViewer{Content=p};w.Show();
 }
 static void PersonalizeNote(Note n,Window note,RichTextBox body,Action paint){
  var w=Dialog("Note appearance",380,360);var p=new StackPanel{Margin=new Thickness(16)};
  Slider Range(string name,double min,double max,double value){p.Children.Add(new TextBlock{Text=name,Margin=new Thickness(4,8,4,4)});var s=new Slider{Minimum=min,Maximum=max,Value=Math.Clamp(value,min,max),TickFrequency=1};p.Children.Add(s);return s;}
  var font=Range("Text size",10,32,n.FontSize);var opacity=Range("Window opacity",.55,1,n.Opacity);var angle=Range("Gradient angle",0,360,n.GradientAngle);
  p.Children.Add(Btn("Apply",()=>{n.FontSize=font.Value;n.Opacity=opacity.Value;n.GradientAngle=angle.Value;note.BeginAnimation(Window.OpacityProperty,null);note.Opacity=n.Opacity;body.FontSize=n.FontSize;paint();Changed();w.Close();}));w.Content=p;w.ShowDialog();
 }
 static void TestDesktop(){
  var old=JsonSerializer.Deserialize<Note>("{\"Title\":\"Old\"}")!;if(old.FontSize!=15||old.Opacity!=1||old.GradientAngle!=45)throw new Exception("Compatibility failed");
  var p=TilePosition(new Rect(-1920,0,1920,1080),2);if(p.Left< -1920||p.Right>0||p.Bottom>1080)throw new Exception("Tile placement failed");
  var defaults=ReadPreferences(Path.Combine(Path.GetTempPath(),Guid.NewGuid().ToString()));if(defaults.FocusMinutes!=25||defaults.BreakMinutes!=5)throw new Exception("Settings fallback failed");
 }
}
