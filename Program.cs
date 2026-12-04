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
  if(!first)return;
  app=new Application{ShutdownMode=ShutdownMode.OnExplicitShutdown};
  notes=store.Load();preferences=ReadPreferences(SettingsPath);
  ImportPrevious();
  save=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(600)}; save.Tick+=(_,_)=>{save.Stop(); Persist();};
  tray=new Forms.NotifyIcon{Icon=BrandTrayIcon(),Text="Kapoy Sticky",Visible=true};
  var menu=new Forms.ContextMenuStrip();
  menu.Items.Add("New note",null,(_,_)=>NewNote());menu.Items.Add("Quick capture",null,(_,_)=>QuickCapture());menu.Items.Add("Task widget",null,(_,_)=>TaskWidget());menu.Items.Add("Reminder center",null,(_,_)=>ReminderCenter()); menu.Items.Add("Notes dashboard",null,(_,_)=>Dashboard()); menu.Items.Add("Focus timer",null,(_,_)=>Focus()); menu.Items.Add("Planner",null,(_,_)=>Planner()); menu.Items.Add("Desktop widgets",null,(_,_)=>DesktopManager());menu.Items.Add("Personalization",null,(_,_)=>Settings());menu.Items.Add("Analytics",null,(_,_)=>Analytics()); menu.Items.Add("Start with Windows",null,(_,_)=>ToggleStartup()); menu.Items.Add("Check for updates",null,async (_,_)=>await CheckUpdates(true)); menu.Items.Add("Exit",null,(_,_)=>{save.Stop();Persist();tray.Dispose();hotkeys?.Dispose();app.Shutdown();});
  tray.ContextMenuStrip=menu; tray.DoubleClick+=(_,_)=>Dashboard();
  foreach(var n in notes.Where(n=>!n.Hidden&&!n.Archived&&!n.Trashed))Show(n); if(notes.Count==0)NewNote();
  hotkeys=new Hotkeys(); StartReminderTimer(); if(preferences.StartIsland)Focus();if(preferences.UpdateChecks)_=CheckUpdates(false);
  app.Run();
 }
 static Hotkeys? hotkeys;
 static void SelfTest(){
  TestProductivity();TestPolish();TestDesktop();TestIntelligence();TestCozy();TestBranding();
  var dir=Path.Combine(Path.GetTempPath(),"KapoyStickyTest-"+Guid.NewGuid()); var s=new Store(Path.Combine(dir,"notes.json"));
  try { var n=new Note{Text="Unicode ☺",Tasks=new(){new TaskItem{Text="test",Done=true}}};s.Save(new(){n});var copy=s.Load().Single();if(copy.Id!=n.Id||copy.Text!=n.Text||!copy.Tasks.Single().Done)throw new Exception("Roundtrip failed"); n.Text="Changed";s.Save(new(){n});File.WriteAllText(s.PathName,"broken");if(s.Load().Single().Text!="Unicode ☺")throw new Exception("Backup recovery failed"); var legacy=Path.Combine(dir,"legacy.json");File.WriteAllText(legacy,JsonSerializer.Serialize(new[]{new{id=n.Id.ToString(),title="Legacy",body="☑ Task",kind="checklist",color=7,mood=1,x=-500,w=300,hidden=true}}));var imported=Store.ImportLegacy(legacy).Single();if(imported.Id!=n.Id||!imported.Hidden||!imported.Tasks.Single().Done||imported.X!=-500)throw new Exception("Legacy migration failed"); } finally {Directory.Delete(dir,true);}
 }
 static void Persist(){try{FlushRich();store.Save(notes);}catch(Exception e){tray?.ShowBalloonTip(3000,"Kapoy Sticky","Save failed: "+e.Message,Forms.ToolTipIcon.Error);}}
 static void Changed(){save.Stop();save.Start();}
 static Button Btn(string label,Action action){var b=new Button{Content=label,Padding=new Thickness(7,3,7,3),Margin=new Thickness(2),MinHeight=26,Background=new SolidColorBrush(Color.FromRgb(39,39,46)),Foreground=Brushes.WhiteSmoke,BorderThickness=new Thickness(0),Cursor=Cursors.Hand};CozyStyle(b);StyleIcon(b,label);b.Click+=(_,_)=>action();return b;}
 static void NewNote(){var n=new Note{Color=preferences.DefaultColor,X=100+notes.Count%8*25,Y=100+notes.Count%8*25};notes.Add(n);Show(n);Changed();}
 static void Show(Note n){
  if(n.Archived||n.Trashed)return;
  if(windows.TryGetValue(n.Id,out var existing)){n.Hidden=false;existing.Show();existing.Activate();Changed();return;}
  var area=DesktopArea(n.X,n.Y);
  n.Hidden=false;
  var w=new Window{Icon=BrandWindowIcon(),Title="Kapoy Sticky",Width=Math.Clamp(n.Width,240,area.Width),Height=Math.Clamp(n.Height,200,area.Height),MinWidth=240,MinHeight=200,Left=Math.Clamp(n.X,area.Left,Math.Max(area.Left,area.Right-240)),Top=Math.Clamp(n.Y,area.Top,Math.Max(area.Top,area.Bottom-200)),Topmost=n.Pinned,ShowInTaskbar=false,WindowStyle=WindowStyle.None,WindowStartupLocation=WindowStartupLocation.Manual,ResizeMode=ResizeMode.CanResize};
  WindowChrome.SetWindowChrome(w,new WindowChrome{CaptionHeight=0,ResizeBorderThickness=new Thickness(6),CornerRadius=new CornerRadius(18),GlassFrameThickness=new Thickness(0)});
  windows[n.Id]=w;
  var root=new DockPanel{Margin=new Thickness(12)};
  var top=new WrapPanel();DockPanel.SetDock(top,Dock.Top);root.Children.Add(top);
  var drag=new TextBlock{Text="⠿",FontSize=20,Margin=new Thickness(5),Cursor=Cursors.SizeAll};drag.MouseLeftButtonDown+=(_,_)=>{try{w.DragMove();}catch(InvalidOperationException){}};top.Children.Add(drag);
  var title=new TextBox{Text=n.Title,FontSize=17,FontWeight=FontWeights.SemiBold,BorderThickness=new Thickness(0),Background=Brushes.Transparent,Margin=new Thickness(3,12,3,8)};DockPanel.SetDock(title,Dock.Top);root.Children.Add(title);title.TextChanged+=(_,_)=>{n.Title=title.Text;Changed();};
  var bottom=new StackPanel();DockPanel.SetDock(bottom,Dock.Bottom);root.Children.Add(bottom);
  var tasks=new StackPanel();var taskScroll=new ScrollViewer{Content=tasks,MaxHeight=110,VerticalScrollBarVisibility=ScrollBarVisibility.Auto};bottom.Children.Add(taskScroll);
  var add=new TextBox{Margin=new Thickness(2),ToolTip="Type a checklist item and press Enter"};bottom.Children.Add(add);
  void RenderTasks(){tasks.Children.Clear();foreach(var t in n.Tasks){var row=new DockPanel();var edit=Btn("Edit",()=>{var editor=Dialog("Edit checklist item",360,180);var panel=new StackPanel{Margin=new Thickness(12)};var field=new TextBox{Text=t.Text};panel.Children.Add(field);panel.Children.Add(Btn("Save",()=>{if(string.IsNullOrWhiteSpace(field.Text))return;t.Text=field.Text;RenderTasks();Changed();editor.Close();}));editor.Content=panel;editor.ShowDialog();});DockPanel.SetDock(edit,Dock.Right);row.Children.Add(edit);var remove=Btn("×",()=>{n.Tasks.Remove(t);RenderTasks();Changed();});DockPanel.SetDock(remove,Dock.Right);row.Children.Add(remove);var check=new CheckBox{Content=t.Text,IsChecked=t.Done,VerticalAlignment=VerticalAlignment.Center,Foreground=root.TextColor(n.Color)};check.Checked+=(_,_)=>{t.Done=true;Changed();};check.Unchecked+=(_,_)=>{t.Done=false;Changed();};row.Children.Add(check);tasks.Children.Add(row);}}
  add.KeyDown+=(_,e)=>{if(e.Key==System.Windows.Input.Key.Enter&&!string.IsNullOrWhiteSpace(add.Text)){n.Tasks.Add(new TaskItem{Text=add.Text});add.Clear();RenderTasks();Changed();}};
  var body=new RichTextBox{AcceptsReturn=true,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,Background=Brushes.Transparent,BorderThickness=new Thickness(0),FontSize=Math.Clamp(n.FontSize,10,32),Padding=new Thickness(3)};
  body.Document.Blocks.Add(new Paragraph(new Run(n.Text)){Margin=new Thickness(0)});
  if(!string.IsNullOrEmpty(n.RichText)){try{using var stream=new MemoryStream(Convert.FromBase64String(n.RichText));new TextRange(body.Document.ContentStart,body.Document.ContentEnd).Load(stream,DataFormats.Rtf);}catch{body.Document.Blocks.Clear();body.Document.Blocks.Add(new Paragraph(new Run(n.Text)));}}
  root.Children.Add(body);void Capture(){var range=new TextRange(body.Document.ContentStart,body.Document.ContentEnd);n.Text=range.Text.TrimEnd('\r','\n');using var stream=new MemoryStream();range.Save(stream,DataFormats.Rtf);n.RichText=Convert.ToBase64String(stream.ToArray());}body.TextChanged+=(_,_)=>{pendingRich[n.Id]=Capture;Changed();};
  var format=new WrapPanel();DockPanel.SetDock(format,Dock.Top);root.Children.Insert(1,format);
  format.Children.Add(Btn("B",()=>{body.Focus();EditingCommands.ToggleBold.Execute(null,body);}));format.Children.Add(Btn("I",()=>{body.Focus();EditingCommands.ToggleItalic.Execute(null,body);}));format.Children.Add(Btn("U",()=>{body.Focus();EditingCommands.ToggleUnderline.Execute(null,body);}));
  var shell=new Border{CornerRadius=new CornerRadius(12),Child=root};
  void Paint(){var color=(Color)ColorConverter.ConvertFromString(n.Color);shell.Background=n.Gradient?new LinearGradientBrush(color,n.GradientEnd!=null?(Color)ColorConverter.ConvertFromString(n.GradientEnd):Color.FromRgb((byte)(color.R*0.80),(byte)(color.G*0.80),(byte)(color.B*0.80)),Math.Clamp(n.GradientAngle,0,360)):new SolidColorBrush(color);w.Background=shell.Background;title.Foreground=body.Foreground=drag.Foreground=root.TextColor(n.Color);foreach(var button in top.Children.OfType<Button>())NoteButton(button,title.Foreground);RenderTasks();}
  top.Children.Add(Btn("+",NewNote));format.Children.Add(Btn("Theme",()=>Themes(n,Paint)));
  var mood=new Button{Content=Companion(n.Mood),Padding=new Thickness(0),Margin=new Thickness(2),ToolTip="Change mood companion"};CozyStyle(mood);mood.Padding=new Thickness(0);mood.Click+=(_,_)=>{n.Mood=moods[(Array.IndexOf(moods,n.Mood)+1)%moods.Length];mood.Content=Companion(n.Mood);Changed();};top.Children.Add(mood);
  var pin=new Button{Content=n.Pinned?"Pinned":"Pin",Margin=new Thickness(2)};pin.Click+=(_,_)=>{w.Topmost=n.Pinned=!n.Pinned;pin.Content=n.Pinned?"Pinned":"Pin";Changed();};CozyStyle(pin);format.Children.Add(pin);
  format.Children.Add(Btn("Gradient",()=>{n.Gradient=!n.Gradient;Paint();Changed();}));top.Children.Add(Btn("Hide",()=>{n.Hidden=true;w.Hide();Changed();}));
  format.Children.Add(Btn("•••",()=>NoteDetails(n)));format.Visibility=Visibility.Collapsed;var menuButton=Btn("⋯",()=>{});top.Children.Add(menuButton);format.Children.Add(Btn("Undo",()=>{if(body.CanUndo)body.Undo();}));format.Children.Add(Btn("Redo",()=>{if(body.CanRedo)body.Redo();}));format.Children.Add(Btn("Appearance",()=>PersonalizeNote(n,w,body,Paint)));format.Children.Add(Btn("Bullets",()=>{body.Focus();EditingCommands.ToggleBullets.Execute(null,body);}));format.Children.Add(Btn("Numbers",()=>{body.Focus();EditingCommands.ToggleNumbering.Execute(null,body);}));format.Children.Add(Btn("Trash",()=>{n.Trashed=true;n.Hidden=true;w.Close();Changed();}));
  var mode=Btn("Checklist",()=>{});mode.Click+=(_,_)=>{n.ChecklistMode=!(n.ChecklistMode??(n.Tasks.Count>0));ApplyMode();Changed();};void ApplyMode(){bool check=n.ChecklistMode??(n.Tasks.Count>0);bottom.Visibility=check?Visibility.Visible:Visibility.Collapsed;body.Visibility=check?Visibility.Collapsed:Visibility.Visible;DockPanel.SetDock(bottom,check?Dock.Top:Dock.Bottom);taskScroll.MaxHeight=check?Math.Max(100,w.Height-140):110;mode.Content=check?"Note":"Checklist";}top.Children.Add(mode);ApplyMode();var floating=new ContextMenu{Background=CozySurface,Foreground=CozyInk,Padding=new Thickness(5)};foreach(var child in format.Children.OfType<Button>().ToArray()){var item=new MenuItem{Header=child.ToolTip?.ToString()??child.Content?.ToString()??"Action"};item.Click+=(_,_)=>{child.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));if(ReferenceEquals(child,pin))item.Header=pin.Content;};floating.Items.Add(item);}menuButton.Click+=(_,_)=>{floating.PlacementTarget=menuButton;floating.IsOpen=true;};w.Content=shell;Paint();w.LocationChanged+=(_,_)=>{n.X=w.Left;n.Y=w.Top;Changed();};w.SizeChanged+=(_,_)=>{n.Width=w.Width;n.Height=w.Height;if(n.ChecklistMode??(n.Tasks.Count>0))taskScroll.MaxHeight=Math.Max(100,w.Height-140);Changed();};w.Closed+=(_,_)=>{FlushRich(n.Id);windows.Remove(n.Id);};w.Opacity=preferences.Animations?0:Math.Clamp(n.Opacity,.55,1);w.Show();if(preferences.Animations)w.BeginAnimation(Window.OpacityProperty,new DoubleAnimation(Math.Clamp(n.Opacity,.55,1),TimeSpan.FromMilliseconds(180)));
 }
 static Brush TextColor(this DockPanel p,string color)=>IsDark(color)?Brushes.WhiteSmoke:Brushes.Black;
 static void Dashboard(){
  if(dashboard!=null){dashboard.Activate();return;}
  var w=new Window{Icon=BrandWindowIcon(),Title="Kapoy Sticky • Notes",Width=760,Height=650,Background=CozySurface,Foreground=CozyInk,FontFamily=new FontFamily("Segoe UI")};dashboard=w;
  var panel=new DockPanel{Margin=new Thickness(16)};var bar=new StackPanel();DockPanel.SetDock(bar,Dock.Top);panel.Children.Add(bar);
  var search=new TextBox{Margin=new Thickness(2),ToolTip="Search notes, folders and tags"};bar.Children.Add(search);var filter=new ComboBox{ItemsSource=new[]{"Active","Favorites","Archived","Trash","All"},SelectedIndex=0,Margin=new Thickness(2)};bar.Children.Add(filter);var list=new StackPanel();panel.Children.Add(new ScrollViewer{Content=list});
  var actions=new WrapPanel();bar.Children.Add(actions);var summary=new TextBlock{Foreground=CozyMuted,Margin=new Thickness(4,4,4,8)};bar.Children.Add(summary);var heading=new TextBlock{Text="Your workspace",FontSize=24,FontWeight=FontWeights.SemiBold,Margin=new Thickness(4,0,4,8)};bar.Children.Insert(0,heading);actions.Children.Add(Btn("Quick capture",QuickCapture));actions.Children.Add(Btn("Task widget",TaskWidget));actions.Children.Add(Btn("Reminders",ReminderCenter));actions.Children.Add(Btn("Desktop widgets",DesktopManager));actions.Children.Add(Btn("Personalization",Settings));actions.Children.Add(Btn("Analytics",Analytics));actions.Children.Add(Btn("New sticky note",()=>{NewNote();Refresh();}));actions.Children.Add(Btn("Focus timer",Focus));actions.Children.Add(Btn("Planner",Planner));actions.Children.Add(Btn("Export notes",ExportNotes));actions.Children.Add(Btn("Import notes",()=>{ImportNotes();Refresh();}));actions.Children.Add(Btn("Windows startup",ToggleStartup));actions.Children.Add(Btn("Check updates",async ()=>await CheckUpdates(true)));
  void Refresh(){FlushRich();summary.Text=notes.Count(Active)+" active notes • "+notes.Where(Active).Sum(n=>n.Tasks.Count(t=>!t.Done))+" pending tasks";list.Children.Clear();foreach(var n in notes.Where(x=>Matches(x,filter.SelectedIndex,search.Text)).OrderByDescending(x=>x.Favorite).ThenByDescending(x=>x.Priority).ThenBy(x=>x.Folder).ThenBy(x=>x.Title)){
   var row=new DockPanel{Margin=new Thickness(0,3,0,3)};
   var detail=Btn("Details",()=>{NoteDetails(n);Refresh();});DockPanel.SetDock(detail,Dock.Right);row.Children.Add(detail);
   var open=Btn((n.Priority>0?"! ":"")+(n.Favorite?"★ ":"")+n.Title+" · "+n.Folder+" "+n.Mood,()=>{if(n.Archived||n.Trashed){n.Archived=n.Trashed=false;Changed();Refresh();}Show(n);});row.Children.Add(open);list.Children.Add(new Border{Background=CozyButton,CornerRadius=new CornerRadius(8),Padding=new Thickness(5),Margin=new Thickness(0,2,0,2),Child=row});
  }}
  var searchDelay=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(180)};searchDelay.Tick+=(_,_)=>{searchDelay.Stop();Refresh();};filter.SelectionChanged+=(_,_)=>Refresh();search.TextChanged+=(_,_)=>{searchDelay.Stop();searchDelay.Start();};w.Activated+=(_,_)=>Refresh();w.Closed+=(_,_)=>{searchDelay.Stop();dashboard=null;};w.Content=panel;Refresh();w.Show();
 }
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
  try{using var client=new HttpClient{Timeout=TimeSpan.FromMinutes(5)};client.DefaultRequestHeaders.UserAgent.ParseAdd("KapoySticky/1.5.1");
   using var doc=JsonDocument.Parse(await client.GetStringAsync("https://api.github.com/repos/ny0r/Kapoy-Sticky/releases/latest"));
   var tag=doc.RootElement.GetProperty("tag_name").GetString();
   if(Version.TryParse(tag?.TrimStart('v'),out var latest)&&latest>new Version(1,5,1)){
    if(MessageBox.Show("Version "+latest+" is available. Download and verify the update?","Kapoy Sticky",MessageBoxButton.YesNo)==MessageBoxResult.Yes)await DownloadUpdate(client,latest);
   }else if(manual)MessageBox.Show("No newer release found.");
  }catch(Exception e){if(manual)MessageBox.Show("Update check unavailable: "+e.Message);}
 }
 sealed class Hotkeys:IDisposable{
  [DllImport("user32.dll")]static extern bool RegisterHotKey(IntPtr h,int id,uint modifiers,uint key);
  [DllImport("user32.dll")]static extern bool UnregisterHotKey(IntPtr h,int id);
  readonly HwndSource source;
  public Hotkeys(){source=new HwndSource(new HwndSourceParameters("KapoyStickyHotkeys"){Width=0,Height=0,WindowStyle=0});source.AddHook(Hook);RegisterHotKey(source.Handle,1,0x4003,0x4E);RegisterHotKey(source.Handle,2,0x4003,0x44);RegisterHotKey(source.Handle,3,0x4003,0x46);RegisterHotKey(source.Handle,4,0x4003,0x51);}
  IntPtr Hook(IntPtr h,int msg,IntPtr w,IntPtr l,ref bool handled){if(msg==0x312){handled=true;switch(w.ToInt32()){case 1:NewNote();break;case 2:Dashboard();break;case 3:Focus();break;case 4:QuickCapture();break;}}return IntPtr.Zero;}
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
