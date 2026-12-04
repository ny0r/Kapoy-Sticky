using System;
using System.Linq;
using System.IO;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using System.Windows.Documents;
using System.Windows.Interop;
using System.Windows.Shell;
using System.Windows.Media.Animation;
using System.Windows.Input;
using System.Net.Http;
using System.Text.Json;
using System.Runtime.InteropServices;
using Forms=System.Windows.Forms;
public static partial class Program {
 static List<Note> notes=new(); static Store store=new(); static Dictionary<Guid,Window> windows=new();
 static Application app=null!; static Forms.NotifyIcon tray=null!; static DispatcherTimer save=null!; static Window? dashboard;
 static readonly string[] colors={"#F8DFA8","#CFC3EE","#BCE5CC","#BCDDF2","#F4BCD0","#F4C5A5","#E8E8E8","#232323"};
 static readonly string[] moods={"☺","♡","☀","☁","★","☕","♪","✿"};
 [STAThread] public static void Main(string[] args) {
  if(args.Contains("--self-test")) { SelfTest(); return; }
  if(args.Length==2&&args[0]=="--benchmark"){Benchmark(args[1]);return;}
  int wait=Array.IndexOf(args,"--wait-for");if(wait>=0&&wait+1<args.Length&&int.TryParse(args[wait+1],out int pid)){try{using var prior=System.Diagnostics.Process.GetProcessById(pid);if(!prior.WaitForExit(15000))return;}catch(ArgumentException){}}
  using var mutex=new System.Threading.Mutex(true,"KapoySticky.Local.V1",out bool first);
  if(!first){SignalExistingInstance();return;}
  SetCurrentProcessExplicitAppUserModelID("Kapoy.Sticky.Desktop");
  app=new Application{ShutdownMode=ShutdownMode.OnExplicitShutdown};
  notes=store.Load();preferences=ReadPreferences(SettingsPath);
  ImportPrevious();
  save=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(600)}; save.Tick+=(_,_)=>{save.Stop(); Persist();};
  tray=new Forms.NotifyIcon{Icon=BrandTrayIcon(),Text="Kapoy Sticky",Visible=true};
  var menu=new Forms.ContextMenuStrip();
  menu.Items.Add("New note",null,(_,_)=>NewNote());menu.Items.Add("Notes list",null,(_,_)=>Dashboard());menu.Items.Add("Start with Windows",null,(_,_)=>ToggleStartup());menu.Items.Add("Check for updates",null,async (_,_)=>await CheckUpdates(true));menu.Items.Add("Exit",null,(_,_)=>{exiting=true;StopInstanceListener();save.Stop();Persist();tray.Dispose();hotkeys?.Dispose();app.Shutdown();});
  tray.ContextMenuStrip=menu; tray.DoubleClick+=(_,_)=>Dashboard();
  StartInstanceListener();
  hotkeys=new Hotkeys();
  var restore=notes.Where(n=>!n.Hidden&&!n.Archived&&!n.Trashed).ToArray();
  if(restore.Length==0){if(notes.Count==0)NewNote();else Dashboard();}else{Show(restore[0]);int i=1;if(i<restore.Length){var restoreTimer=new DispatcherTimer(DispatcherPriority.Background){Interval=TimeSpan.FromMilliseconds(35)};restoreTimer.Tick+=(_,_)=>{if(exiting||i>=restore.Length){restoreTimer.Stop();return;}Show(restore[i++]);};restoreTimer.Start();}}
  if(preferences.UpdateChecks){var updateTimer=new DispatcherTimer(DispatcherPriority.Background){Interval=TimeSpan.FromSeconds(8)};updateTimer.Tick+=(_,_)=>{updateTimer.Stop();if(!exiting)_=CheckUpdates(false);};updateTimer.Start();}
  app.Run();
 }
 static bool exiting;
 static Hotkeys? hotkeys;
 static void SelfTest(){
  TestProductivity();TestPolish();TestDesktop();TestIntelligence();TestCozy();TestBranding();TestSimpleNotes();TestCornerCompanions();
  var dir=Path.Combine(Path.GetTempPath(),"KapoyStickyTest-"+Guid.NewGuid()); var s=new Store(Path.Combine(dir,"notes.json"));
  try { var n=new Note{Text="Unicode ☺",Tasks=new(){new TaskItem{Text="test",Done=true}}};s.Save(new(){n});var copy=s.Load().Single();if(copy.Id!=n.Id||copy.Text!=n.Text||!copy.Tasks.Single().Done)throw new Exception("Roundtrip failed"); n.Text="Changed";s.Save(new(){n});File.WriteAllText(s.PathName,"broken");if(s.Load().Single().Text!="Unicode ☺")throw new Exception("Backup recovery failed"); var legacy=Path.Combine(dir,"legacy.json");File.WriteAllText(legacy,JsonSerializer.Serialize(new[]{new{id=n.Id.ToString(),title="Legacy",body="☑ Task",kind="checklist",color=7,mood=1,x=-500,w=300,hidden=true}}));var imported=Store.ImportLegacy(legacy).Single();if(imported.Id!=n.Id||!imported.Hidden||!imported.Tasks.Single().Done||imported.X!=-500)throw new Exception("Legacy migration failed"); } finally {Directory.Delete(dir,true);}
 }
 static void Persist(){try{FlushRich();store.Save(notes);}catch(Exception e){tray?.ShowBalloonTip(3000,"Kapoy Sticky","Save failed: "+e.Message,Forms.ToolTipIcon.Error);}}
 static void Changed(){save.Stop();save.Start();}
 static Button Btn(string label,Action action){var b=new Button{Content=label,Padding=new Thickness(7,3,7,3),Margin=new Thickness(2),MinHeight=26,Background=new SolidColorBrush(Color.FromRgb(39,39,46)),Foreground=Brushes.WhiteSmoke,BorderThickness=new Thickness(0),Cursor=Cursors.Hand};CozyStyle(b);StyleIcon(b,label);b.Click+=(_,_)=>action();return b;}
 static void NewNote(){var n=new Note{Color=preferences.DefaultColor,X=100+notes.Count%8*25,Y=100+notes.Count%8*25};notes.Add(n);Show(n);Changed();}
 static void Show(Note n)=>ShowSimple(n);
 static Brush TextColor(this DockPanel p,string color)=>IsDark(color)?Brushes.WhiteSmoke:Brushes.Black;
 static void Dashboard()=>SimpleList();
 static Rect DesktopArea(double x,double y){
  // Convert monitor work areas into WPF coordinates using the system DPI.
  using var g=System.Drawing.Graphics.FromHwnd(IntPtr.Zero);
  double scale=g.DpiX/96.0;
  var screen=Forms.Screen.FromPoint(new System.Drawing.Point((int)(x*scale),(int)(y*scale)));
  var a=screen.WorkingArea;return new Rect(a.X/scale,a.Y/scale,a.Width/scale,a.Height/scale);
 }
 static void ImportPrevious(){
  var marker=store.PathName+".legacy-imported";
  if(File.Exists(marker))return;
  var path=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"NyorSticky","notes.json");
  if(!File.Exists(path)&&!File.Exists(path+".bak"))return;
  try{List<Note> old;try{old=Store.ImportLegacy(path);}catch{old=Store.ImportLegacy(path+".bak");}
   foreach(var n in old)if(!notes.Any(x=>x.Id==n.Id))notes.Add(n);
   store.Save(notes);File.WriteAllText(marker,"Imported");
  }catch(Exception e){MessageBox.Show("Previous notes were not imported: "+e.Message,"Kapoy Sticky");}
 }
 static void ToggleStartup(){
  try{using var key=Microsoft.Win32.Registry.CurrentUser.CreateSubKey(@"Software\Microsoft\Windows\CurrentVersion\Run");
   if(key.GetValue("KapoySticky")!=null){key.DeleteValue("KapoySticky",false);MessageBox.Show("Startup disabled.");}
   else{key.SetValue("KapoySticky","\""+Environment.ProcessPath+"\"");MessageBox.Show("Startup enabled.");}
  }catch(Exception e){MessageBox.Show(e.Message);}
 }
 static async System.Threading.Tasks.Task CheckUpdates(bool manual){
  try{using var client=new HttpClient{Timeout=TimeSpan.FromMinutes(5)};client.DefaultRequestHeaders.UserAgent.ParseAdd("KapoySticky/1.6.2");
   using var doc=JsonDocument.Parse(await client.GetStringAsync("https://api.github.com/repos/ny0r/Kapoy-Sticky/releases/latest"));
   var tag=doc.RootElement.GetProperty("tag_name").GetString();
   if(Version.TryParse(tag?.TrimStart('v'),out var latest)&&latest>new Version(1,6,2)){
    if(MessageBox.Show("Version "+latest+" is available. Download and verify the update?","Kapoy Sticky",MessageBoxButton.YesNo)==MessageBoxResult.Yes)await DownloadUpdate(client,latest);
   }else if(manual)MessageBox.Show("No newer release found.");
  }catch(Exception e){if(manual)MessageBox.Show("Update check unavailable: "+e.Message);}
 }
 sealed class Hotkeys:IDisposable{
  [DllImport("user32.dll")]static extern bool RegisterHotKey(IntPtr h,int id,uint modifiers,uint key);
  [DllImport("user32.dll")]static extern bool UnregisterHotKey(IntPtr h,int id);
  readonly HwndSource source;
  public Hotkeys(){source=new HwndSource(new HwndSourceParameters("KapoyStickyHotkeys"){Width=0,Height=0,WindowStyle=0});source.AddHook(Hook);RegisterHotKey(source.Handle,1,0x4003,0x4E);RegisterHotKey(source.Handle,2,0x4003,0x44);}
  IntPtr Hook(IntPtr h,int msg,IntPtr w,IntPtr l,ref bool handled){if(msg==0x312){handled=true;switch(w.ToInt32()){case 1:NewNote();break;case 2:Dashboard();break;}}return IntPtr.Zero;}
  public void Dispose(){for(int i=1;i<=4;i++)UnregisterHotKey(source.Handle,i);source.Dispose();}
 }
 static Window? island;
 static void Focus(){
  if(island!=null){island.Activate();return;}
  var w=new Window{Icon=BrandWindowIcon(),Title="Kapoy Focus",Width=360,Height=54,WindowStyle=WindowStyle.None,AllowsTransparency=true,ResizeMode=ResizeMode.NoResize,Topmost=true,ShowInTaskbar=false,Background=Brushes.Transparent,Left=SystemParameters.WorkArea.Left+(SystemParameters.WorkArea.Width-360)/2,Top=SystemParameters.WorkArea.Top+12};island=w;
  var p=new StackPanel{Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};var label=new TextBlock{Foreground=CozyInk,FontSize=20,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(8)};
  bool rest=false;int sessionMinutes=preferences.FocusMinutes;DateTime? end=null;TimeSpan remaining=TimeSpan.FromMinutes(preferences.FocusMinutes);
  void Update()=>label.Text=(rest?"Break ":"Focus ")+((int)remaining.TotalMinutes).ToString("00")+":"+remaining.Seconds.ToString("00");
  var timer=new DispatcherTimer{Interval=TimeSpan.FromSeconds(1)};
  timer.Tick+=(_,_)=>{if(end==null)return;remaining=end.Value-DateTime.UtcNow;if(remaining<=TimeSpan.Zero){end=null;timer.Stop();if(!rest)RecordFocus(sessionMinutes);rest=!rest;sessionMinutes=rest?preferences.BreakMinutes:preferences.FocusMinutes;remaining=TimeSpan.FromMinutes(sessionMinutes);tray.ShowBalloonTip(3000,"Kapoy Sticky",rest?"Time for a break":"Ready to focus",Forms.ToolTipIcon.Info);}Update();};
  p.Children.Add(label);p.Children.Add(Btn("▶ / Ⅱ",()=>{if(end==null){end=DateTime.UtcNow+remaining;timer.Start();}else{remaining=TimeSpan.FromSeconds(Math.Max(0,(end.Value-DateTime.UtcNow).TotalSeconds));end=null;timer.Stop();Update();}}));p.Children.Add(Btn("Reset",()=>{end=null;timer.Stop();sessionMinutes=rest?preferences.BreakMinutes:preferences.FocusMinutes;remaining=TimeSpan.FromMinutes(sessionMinutes);Update();}));p.Children.Add(Btn("+",NewNote));p.Children.Add(Btn("⌂",Dashboard));var more=new StackPanel{Orientation=Orientation.Horizontal};more.Children.Add(Btn("Previous",()=>MediaKey(0xB1)));more.Children.Add(Btn("Play/Pause",()=>MediaKey(0xB3)));more.Children.Add(Btn("Next",()=>MediaKey(0xB0)));more.Children.Add(Btn("Planner",Planner));more.Children.Add(Btn("Settings",Settings));more.Children.Add(Btn("×",()=>w.Close()));more.Visibility=Visibility.Collapsed; p.Children.Add(Btn("⋯",()=>{bool expanded=more.Visibility!=Visibility.Visible;more.Visibility=expanded?Visibility.Visible:Visibility.Collapsed;w.Width=expanded?820:400;}));p.Children.Add(more);w.Width=400;w.Content=new Border{CornerRadius=new CornerRadius(26),Background=CozySurface,Child=p};Update();w.Closed+=(_,_)=>{timer.Stop();island=null;};w.Show();
 }
}
