using System;
using System.Linq;
using System.IO;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using Forms=System.Windows.Forms;
public static class Program {
 static List<Note> notes=new(); static Store store=new(); static Dictionary<Guid,Window> windows=new();
 static Application app=null!; static Forms.NotifyIcon tray=null!; static DispatcherTimer save=null!; static Window? dashboard;
 static readonly string[] colors={"#F8DFA8","#CFC3EE","#BCE5CC","#BCDDF2","#F4BCD0","#F4C5A5","#E8E8E8","#232323"};
 static readonly string[] moods={"☺","♡","☀","☁","★","☕","♪","✿"};
 [STAThread] public static void Main(string[] args) {
  if(args.Contains("--self-test")) { SelfTest(); return; }
  using var mutex=new System.Threading.Mutex(true,"KapoySticky.Local.V1",out bool first);
  if(!first)return;
  app=new Application{ShutdownMode=ShutdownMode.OnExplicitShutdown};
  notes=store.Load();
  save=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(600)}; save.Tick+=(_,_)=>{save.Stop(); Persist();};
  tray=new Forms.NotifyIcon{Icon=System.Drawing.SystemIcons.Application,Text="Kapoy Sticky",Visible=true};
  var menu=new Forms.ContextMenuStrip();
  menu.Items.Add("New note",null,(_,_)=>NewNote()); menu.Items.Add("Notes dashboard",null,(_,_)=>Dashboard()); menu.Items.Add("Focus timer",null,(_,_)=>Focus()); menu.Items.Add("Exit",null,(_,_)=>{save.Stop();Persist();tray.Dispose();app.Shutdown();});
  tray.ContextMenuStrip=menu; tray.DoubleClick+=(_,_)=>Dashboard();
  foreach(var n in notes)Show(n); if(notes.Count==0)NewNote();
  app.Run();
 }
 static void SelfTest(){
  var dir=Path.Combine(Path.GetTempPath(),"KapoyStickyTest-"+Guid.NewGuid()); var s=new Store(Path.Combine(dir,"notes.json"));
  try { var n=new Note{Text="Unicode ☺",Tasks=new(){new TaskItem{Text="test",Done=true}}};s.Save(new(){n});var copy=s.Load().Single();if(copy.Id!=n.Id||copy.Text!=n.Text||!copy.Tasks.Single().Done)throw new Exception("Roundtrip failed"); n.Text="Changed";s.Save(new(){n});File.WriteAllText(s.PathName,"broken");if(s.Load().Single().Text!="Unicode ☺")throw new Exception("Backup recovery failed"); } finally {Directory.Delete(dir,true);}
 }
 static void Persist(){try{store.Save(notes);}catch(Exception e){tray?.ShowBalloonTip(3000,"Kapoy Sticky","Save failed: "+e.Message,Forms.ToolTipIcon.Error);}}
 static void Changed(){save.Stop();save.Start();}
 static Button Btn(string label,Action action){var b=new Button{Content=label,Padding=new Thickness(8,4,8,4),Margin=new Thickness(2),MinHeight=28};b.Click+=(_,_)=>action();return b;}
 static void NewNote(){var n=new Note{X=100+notes.Count%8*25,Y=100+notes.Count%8*25};notes.Add(n);Show(n);Changed();}
 static void Show(Note n){
  if(windows.TryGetValue(n.Id,out var existing)){existing.Show();existing.Activate();return;}
  var area=SystemParameters.WorkArea;
  var w=new Window{Title="Kapoy Sticky",Width=Math.Clamp(n.Width,240,area.Width),Height=Math.Clamp(n.Height,200,area.Height),MinWidth=240,MinHeight=200,Left=Math.Clamp(n.X,area.Left,Math.Max(area.Left,area.Right-240)),Top=Math.Clamp(n.Y,area.Top,Math.Max(area.Top,area.Bottom-200)),Topmost=n.Pinned,ShowInTaskbar=false,WindowStyle=WindowStyle.ToolWindow};
  windows[n.Id]=w;
  var root=new DockPanel{Margin=new Thickness(10)};
  var top=new WrapPanel();DockPanel.SetDock(top,Dock.Top);root.Children.Add(top);
  var title=new TextBox{Text=n.Title,FontSize=16,FontWeight=FontWeights.SemiBold,BorderThickness=new Thickness(0),Background=Brushes.Transparent,Margin=new Thickness(3,8,3,8)};DockPanel.SetDock(title,Dock.Top);root.Children.Add(title);title.TextChanged+=(_,_)=>{n.Title=title.Text;Changed();};
  var bottom=new StackPanel();DockPanel.SetDock(bottom,Dock.Bottom);root.Children.Add(bottom);
  var tasks=new StackPanel();var taskScroll=new ScrollViewer{Content=tasks,MaxHeight=110,VerticalScrollBarVisibility=ScrollBarVisibility.Auto};bottom.Children.Add(taskScroll);
  var add=new TextBox{Margin=new Thickness(2),ToolTip="Type a checklist item and press Enter"};bottom.Children.Add(add);
  void RenderTasks(){tasks.Children.Clear();foreach(var t in n.Tasks){var row=new DockPanel();var remove=Btn("×",()=>{n.Tasks.Remove(t);RenderTasks();Changed();});DockPanel.SetDock(remove,Dock.Right);row.Children.Add(remove);var check=new CheckBox{Content=t.Text,IsChecked=t.Done,VerticalAlignment=VerticalAlignment.Center,Foreground=root.TextColor(n.Color)};check.Checked+=(_,_)=>{t.Done=true;Changed();};check.Unchecked+=(_,_)=>{t.Done=false;Changed();};row.Children.Add(check);tasks.Children.Add(row);}}
  add.KeyDown+=(_,e)=>{if(e.Key==System.Windows.Input.Key.Enter&&!string.IsNullOrWhiteSpace(add.Text)){n.Tasks.Add(new TaskItem{Text=add.Text});add.Clear();RenderTasks();Changed();}};
  var body=new TextBox{Text=n.Text,AcceptsReturn=true,TextWrapping=TextWrapping.Wrap,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,Background=Brushes.Transparent,BorderThickness=new Thickness(0),FontSize=15,Padding=new Thickness(3)};root.Children.Add(body);body.TextChanged+=(_,_)=>{n.Text=body.Text;Changed();};
  void Paint(){w.Background=(Brush)new BrushConverter().ConvertFromString(n.Color)!;title.Foreground=body.Foreground=root.TextColor(n.Color);RenderTasks();}
  top.Children.Add(Btn("+",NewNote));top.Children.Add(Btn("Color",()=>{n.Color=colors[(Array.IndexOf(colors,n.Color)+1)%colors.Length];Paint();Changed();}));
  var mood=new Button{Content=n.Mood,Padding=new Thickness(8,4,8,4),Margin=new Thickness(2)};mood.Click+=(_,_)=>{n.Mood=moods[(Array.IndexOf(moods,n.Mood)+1)%moods.Length];mood.Content=n.Mood;Changed();};top.Children.Add(mood);
  var pin=new Button{Content=n.Pinned?"Pinned":"Pin",Margin=new Thickness(2)};pin.Click+=(_,_)=>{w.Topmost=n.Pinned=!n.Pinned;pin.Content=n.Pinned?"Pinned":"Pin";Changed();};top.Children.Add(pin);
  top.Children.Add(Btn("Delete",()=>{if(MessageBox.Show("Delete this note?","Kapoy Sticky",MessageBoxButton.YesNo)==MessageBoxResult.Yes){notes.Remove(n);w.Close();Changed();}}));
  w.Content=root;Paint();w.LocationChanged+=(_,_)=>{n.X=w.Left;n.Y=w.Top;Changed();};w.SizeChanged+=(_,_)=>{n.Width=w.Width;n.Height=w.Height;Changed();};w.Closed+=(_,_)=>windows.Remove(n.Id);w.Show();
 }
 static Brush TextColor(this DockPanel p,string color)=>color=="#232323"?Brushes.WhiteSmoke:Brushes.Black;
 static void Dashboard(){
  if(dashboard!=null){dashboard.Activate();return;}
  var w=new Window{Title="Kapoy Sticky • Notes",Width=440,Height=500,Background=new SolidColorBrush(Color.FromRgb(25,25,29)),Foreground=Brushes.White};dashboard=w;
  var panel=new DockPanel{Margin=new Thickness(16)};var bar=new StackPanel();DockPanel.SetDock(bar,Dock.Top);panel.Children.Add(bar);
  var search=new TextBox{Margin=new Thickness(2),ToolTip="Search notes"};bar.Children.Add(search);var list=new StackPanel();panel.Children.Add(new ScrollViewer{Content=list});
  bar.Children.Add(Btn("New sticky note",()=>{NewNote();Refresh();}));bar.Children.Add(Btn("Focus timer",Focus));
  void Refresh(){list.Children.Clear();foreach(var n in notes.Where(x=>(x.Title+" "+x.Text+" "+string.Join(" ",x.Tasks.Select(t=>t.Text))).Contains(search.Text,StringComparison.OrdinalIgnoreCase)))list.Children.Add(Btn(n.Title+" — "+n.Mood,()=>Show(n)));}
  search.TextChanged+=(_,_)=>Refresh();w.Activated+=(_,_)=>Refresh();w.Closed+=(_,_)=>dashboard=null;w.Content=panel;Refresh();w.Show();
 }
 static Window? island;
 static void Focus(){
  if(island!=null){island.Activate();return;}
  var w=new Window{Title="Kapoy Focus",Width=360,Height=78,WindowStyle=WindowStyle.ToolWindow,ResizeMode=ResizeMode.NoResize,Topmost=true,ShowInTaskbar=false,Background=Brushes.Black,Left=(SystemParameters.WorkArea.Width-360)/2,Top=SystemParameters.WorkArea.Top+12};island=w;
  var p=new StackPanel{Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};var label=new TextBlock{Foreground=Brushes.White,FontSize=20,VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(8)};
  bool rest=false;DateTime? end=null;TimeSpan remaining=TimeSpan.FromMinutes(25);
  void Update()=>label.Text=(rest?"Break ":"Focus ")+remaining.ToString(@"mm\:ss");
  var timer=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(250)};
  timer.Tick+=(_,_)=>{if(end==null)return;remaining=end.Value-DateTime.UtcNow;if(remaining<=TimeSpan.Zero){end=null;rest=!rest;remaining=TimeSpan.FromMinutes(rest?5:25);tray.ShowBalloonTip(3000,"Kapoy Sticky",rest?"Time for a break":"Ready to focus",Forms.ToolTipIcon.Info);}Update();};
  p.Children.Add(label);p.Children.Add(Btn("▶ / Ⅱ",()=>{if(end==null)end=DateTime.UtcNow+remaining;else{remaining=end.Value-DateTime.UtcNow;end=null;}}));p.Children.Add(Btn("Reset",()=>{end=null;remaining=TimeSpan.FromMinutes(rest?5:25);Update();}));p.Children.Add(Btn("+",NewNote));w.Content=p;Update();timer.Start();w.Closed+=(_,_)=>{timer.Stop();island=null;};w.Show();
 }
}
