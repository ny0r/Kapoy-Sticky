using System;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Media.Animation;
using System.Windows.Shell;
using System.Windows.Automation;
using System.Windows.Threading;
public static partial class Program {
 static readonly string[] SimplePalette={"#F9E4AC","#CEE8D6","#F5D0DC","#DED0F1","#C7E3F2","#F5D6BE","#E8E5E0","#333333"};
 static Brush Blend(string hex,byte amount){var c=(Color)ColorConverter.ConvertFromString(hex);return new SolidColorBrush(Color.FromRgb((byte)((c.R*(255-amount)+255*amount)/255),(byte)((c.G*(255-amount)+255*amount)/255),(byte)((c.B*(255-amount)+255*amount)/255)));}
 static Brush SimplePaper(string hex)=>IsDark(hex)?CozyBrush(hex):Blend(hex,120);
 static Brush SimpleInk(string hex)=>IsDark(hex)?Brushes.WhiteSmoke:CozyBrush("#544039");
 static Button SimpleIcon(string label,string geometry,Action action){
  var b=Btn(label,action);b.Content=new System.Windows.Shapes.Path{Data=Geometry.Parse(geometry),Stroke=CozyInk,StrokeThickness=1.65,StrokeStartLineCap=PenLineCap.Round,StrokeEndLineCap=PenLineCap.Round,StrokeLineJoin=PenLineJoin.Round,Width=16,Height=16,Stretch=Stretch.Uniform};b.Width=30;b.Height=30;b.Padding=new Thickness(6);b.ToolTip=label;b.Focusable=false;AutomationProperties.SetName(b,label);return b;
 }
 static void ShowSimple(Note n){
  if(n.Trashed||n.Archived)return;
  if(windows.TryGetValue(n.Id,out var existing)){n.Hidden=false;existing.Show();existing.Activate();Changed();return;}
  if(!ValidColor(n.Color))n.Color=SimplePalette[0];
  var area=DesktopArea(n.X,n.Y);
  var w=new Window{Icon=BrandWindowIcon(),Title="Kapoy Sticky",Width=Math.Clamp(n.Width,240,Math.Max(240,area.Width)),Height=Math.Clamp(n.Height,200,Math.Max(200,area.Height)),MinWidth=240,MinHeight=200,Left=Math.Clamp(n.X,area.Left,Math.Max(area.Left,area.Right-240)),Top=Math.Clamp(n.Y,area.Top,Math.Max(area.Top,area.Bottom-200)),Topmost=n.Pinned,ShowInTaskbar=true,WindowStyle=WindowStyle.None,ResizeMode=ResizeMode.CanResize,WindowStartupLocation=WindowStartupLocation.Manual,Background=Brushes.Transparent,AllowsTransparency=true};
  WindowChrome.SetWindowChrome(w,new WindowChrome{CaptionHeight=0,ResizeBorderThickness=new Thickness(5),GlassFrameThickness=new Thickness(0),CornerRadius=new CornerRadius(14)});
  windows[n.Id]=w;n.Hidden=false;
  var root=new DockPanel();var shell=new Border{CornerRadius=new CornerRadius(14),Child=root};
  var header=new DockPanel{Height=38,LastChildFill=true,Margin=new Thickness(0)};
  var head=new Border{CornerRadius=new CornerRadius(14,14,0,0),Child=header};DockPanel.SetDock(head,Dock.Top);root.Children.Add(head);
  var close=SimpleIcon("Close note","M6,6 L18,18 M18,6 L6,18",()=>w.Close());DockPanel.SetDock(close,Dock.Right);header.Children.Add(close);
  var more=SimpleIcon("More options","M5,12 L7,12 M11,12 L13,12 M17,12 L19,12",()=>{});DockPanel.SetDock(more,Dock.Right);header.Children.Add(more);
  var companionSlot=new Border{Width=30,Height=30,Margin=new Thickness(0,0,1,0),VerticalAlignment=VerticalAlignment.Center,Child=CornerCompanion(n.Color),IsHitTestVisible=false};DockPanel.SetDock(companionSlot,Dock.Right);header.Children.Add(companionSlot);
  var plus=SimpleIcon("New note","M12,5 L12,19 M5,12 L19,12",NewNote);DockPanel.SetDock(plus,Dock.Left);header.Children.Add(plus);
  var grip=new Border{Background=Brushes.Transparent,Child=new TextBlock{Text="",VerticalAlignment=VerticalAlignment.Center}};header.Children.Add(grip);grip.MouseLeftButtonDown+=(_,_)=>{try{w.DragMove();}catch(InvalidOperationException){}};
  var footer=new WrapPanel{Margin=new Thickness(7,2,7,3)};
  var foot=new Border{BorderThickness=new Thickness(0,1,0,0),Child=footer};DockPanel.SetDock(foot,Dock.Bottom);root.Children.Add(foot);
  var body=new RichTextBox{AcceptsReturn=true,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,Background=Brushes.Transparent,BorderThickness=new Thickness(0),FontFamily=new FontFamily("Segoe UI"),FontSize=Math.Clamp(n.FontSize,10,32),Padding=new Thickness(12,12,12,8)};
  body.Document.PagePadding=new Thickness(0);body.Document.Blocks.Add(new Paragraph(new Run(n.Text)){Margin=new Thickness(0)});
  if(!string.IsNullOrEmpty(n.RichText)){try{using var stream=new MemoryStream(Convert.FromBase64String(n.RichText));new TextRange(body.Document.ContentStart,body.Document.ContentEnd).Load(stream,DataFormats.Rtf);}catch{body.Document.Blocks.Clear();body.Document.Blocks.Add(new Paragraph(new Run(n.Text)));}}
  var checklist=new StackPanel{Margin=new Thickness(12,8,12,6)};var taskPanel=new StackPanel();checklist.Children.Add(taskPanel);
  var entry=new TextBox{Margin=new Thickness(0,5,0,0),ToolTip="Type a checklist item and press Enter"};checklist.Children.Add(entry);
  var content=new Grid();content.Children.Add(body);var taskScroll=new ScrollViewer{Content=checklist,VerticalScrollBarVisibility=ScrollBarVisibility.Auto};content.Children.Add(taskScroll);root.Children.Add(content);
  void Capture(){var range=new TextRange(body.Document.ContentStart,body.Document.ContentEnd);n.Text=range.Text.TrimEnd('\r','\n');using var s=new MemoryStream();range.Save(s,DataFormats.Rtf);n.RichText=Convert.ToBase64String(s.ToArray());}
  body.TextChanged+=(_,_)=>{pendingRich[n.Id]=Capture;Changed();};
  void RenderTasks(){taskPanel.Children.Clear();foreach(var task in n.Tasks){var row=new DockPanel{Margin=new Thickness(0,3,0,3)};var remove=SimpleIcon("Remove item","M6,6 L18,18 M18,6 L6,18",()=>{n.Tasks.Remove(task);RenderTasks();Changed();});DockPanel.SetDock(remove,Dock.Right);row.Children.Add(remove);NoteButton(remove,SimpleInk(n.Color));var check=new CheckBox{Content=task.Text,IsChecked=task.Done,Foreground=SimpleInk(n.Color),VerticalAlignment=VerticalAlignment.Center};check.Checked+=(_,_)=>{task.Done=true;Changed();};check.Unchecked+=(_,_)=>{task.Done=false;Changed();};row.Children.Add(check);taskPanel.Children.Add(row);}}
  entry.KeyDown+=(_,e)=>{if(e.Key==Key.Enter&&!string.IsNullOrWhiteSpace(entry.Text)){n.Tasks.Add(new TaskItem{Text=entry.Text.Trim()});entry.Clear();RenderTasks();Changed();}};
  void Mode(){bool tasks=n.ChecklistMode??(n.Tasks.Count>0&&string.IsNullOrWhiteSpace(n.Text));body.Visibility=tasks?Visibility.Collapsed:Visibility.Visible;taskScroll.Visibility=tasks?Visibility.Visible:Visibility.Collapsed;}
  void Format(RoutedUICommand command){if(body.Visibility!=Visibility.Visible)return;body.Focus();command.Execute(null,body);}
  void TextButton(string label,string glyph,Action action){var b=Btn(glyph,action);b.Focusable=false;b.Width=30;b.Height=30;b.Padding=new Thickness(3);b.ToolTip=label;AutomationProperties.SetName(b,label);if(glyph=="B")b.FontWeight=FontWeights.Bold;if(glyph=="I")b.FontStyle=FontStyles.Italic;if(glyph=="U")b.Content=new TextBlock{Text="U",TextDecorations=TextDecorations.Underline};if(glyph=="ab")b.Content=new TextBlock{Text="ab",TextDecorations=TextDecorations.Strikethrough};footer.Children.Add(b);}
  TextButton("Bold","B",()=>Format(EditingCommands.ToggleBold));TextButton("Italic","I",()=>Format(EditingCommands.ToggleItalic));TextButton("Underline","U",()=>Format(EditingCommands.ToggleUnderline));
  TextButton("Strikethrough","ab",()=>{if(body.Visibility!=Visibility.Visible)return;body.Focus();var old=body.Selection.GetPropertyValue(Inline.TextDecorationsProperty);var decorations=old is TextDecorationCollection d?d.Clone():new TextDecorationCollection();var strike=decorations.Where(x=>x.Location==TextDecorationLocation.Strikethrough).ToList();if(strike.Count>0){foreach(var item in strike)decorations.Remove(item);}else foreach(var item in TextDecorations.Strikethrough)decorations.Add(item);body.Selection.ApplyPropertyValue(Inline.TextDecorationsProperty,decorations);});
  footer.Children.Add(SimpleIcon("Bulleted list","M4,5 L5,5 M9,5 L20,5 M4,12 L5,12 M9,12 L20,12 M4,19 L5,19 M9,19 L20,19",()=>Format(EditingCommands.ToggleBullets)));
  footer.Children.Add(SimpleIcon("Insert image","M3,4 L21,4 L21,20 L3,20 Z M3,17 L9,10 L14,16 L17,13 L21,18 M16,8 L17,8",()=>{if(body.Visibility!=Visibility.Visible)return;var picker=new Microsoft.Win32.OpenFileDialog{Filter="Images|*.png;*.jpg;*.jpeg;*.bmp;*.gif"};if(picker.ShowDialog(w)!=true)return;try{if(new FileInfo(picker.FileName).Length>10*1024*1024)throw new InvalidDataException("Choose an image smaller than 10 MB.");var bitmap=new BitmapImage();bitmap.BeginInit();bitmap.CacheOption=BitmapCacheOption.OnLoad;bitmap.DecodePixelWidth=640;bitmap.UriSource=new Uri(picker.FileName);bitmap.EndInit();bitmap.Freeze();body.Selection.Text="";new InlineUIContainer(new Image{Source=bitmap,Width=Math.Min(220,bitmap.PixelWidth),Stretch=Stretch.Uniform},body.CaretPosition);Capture();Changed();}catch(Exception e){MessageBox.Show(w,e.Message);}}));
  footer.Children.Add(SimpleIcon("Checklist / text","M3,5 L5,7 L9,3 M12,5 L21,5 M3,12 L5,14 L9,10 M12,12 L21,12 M3,19 L5,21 L9,17 M12,19 L21,19",()=>{n.ChecklistMode=!(n.ChecklistMode??(n.Tasks.Count>0&&string.IsNullOrWhiteSpace(n.Text)));Mode();Changed();}));
  void Paint(){companionSlot.Child=CornerCompanion(n.Color);head.Background=CozyBrush(n.Color);shell.Background=SimplePaper(n.Color);body.Foreground=SimpleInk(n.Color);foot.BorderBrush=Blend(n.Color,40);foreach(var b in header.Children.OfType<Button>().Concat(footer.Children.OfType<Button>()))NoteButton(b,SimpleInk(n.Color));RenderTasks();}
  var popup=new Popup{PlacementTarget=more,Placement=PlacementMode.Bottom,StaysOpen=false,AllowsTransparency=true,PopupAnimation=PopupAnimation.Fade};
  var menu=new StackPanel{Margin=new Thickness(8)};var paletteRow=new WrapPanel{Width=208};menu.Children.Add(paletteRow);
  foreach(var color in SimplePalette){var swatch=Btn("",()=>{n.Color=color;n.Gradient=false;Paint();Changed();popup.IsOpen=false;});swatch.Width=22;swatch.Height=24;swatch.Padding=new Thickness(0);swatch.Background=CozyBrush(color);swatch.ToolTip=color;paletteRow.Children.Add(swatch);}
  void MenuAction(string label,string icon,Action action){var row=new DockPanel();var ib=SimpleIcon(label,icon,()=>{popup.IsOpen=false;action();});DockPanel.SetDock(ib,Dock.Left);row.Children.Add(ib);var b=Btn(label,()=>{popup.IsOpen=false;action();});b.HorizontalContentAlignment=HorizontalAlignment.Left;row.Children.Add(b);menu.Children.Add(row);}
  MenuAction("Notes list","M4,6 L20,6 M4,12 L17,12 M4,18 L14,18",Dashboard);
  MenuAction("Delete note","M4,6 L20,6 M9,6 L9,3 L15,3 L15,6 M6,6 L7,21 L17,21 L18,6",()=>{if(MessageBox.Show(w,"Move this note to Trash?","Kapoy Sticky",MessageBoxButton.YesNo)==MessageBoxResult.Yes){n.Trashed=true;w.Close();}});
  popup.Child=new Border{Background=CozySurface,CornerRadius=new CornerRadius(12),BorderBrush=CozyButton,BorderThickness=new Thickness(1),Child=menu};more.Click+=(_,_)=>popup.IsOpen=!popup.IsOpen;
  Paint();Mode();w.Content=shell;
  w.LocationChanged+=(_,_)=>{n.X=w.Left;n.Y=w.Top;Changed();};w.SizeChanged+=(_,_)=>{n.Width=w.Width;n.Height=w.Height;Changed();};
  w.Closing+=(_,_)=>{popup.IsOpen=false;FlushRich(n.Id);if(!exiting&&!app.Dispatcher.HasShutdownStarted){n.Hidden=true;Changed();}};w.Closed+=(_,_)=>windows.Remove(n.Id);
  w.Opacity=preferences.Animations?0:Math.Clamp(n.Opacity,.55,1);w.Show();if(preferences.Animations)w.BeginAnimation(Window.OpacityProperty,new DoubleAnimation(Math.Clamp(n.Opacity,.55,1),TimeSpan.FromMilliseconds(160)));
 }
 static void SimpleList(){
  if(dashboard!=null){dashboard.Activate();return;}
  var w=Dialog("Kapoy Sticky • Notes list",400,530);w.ShowInTaskbar=true;w.Topmost=false;dashboard=w;
  var root=new DockPanel{Margin=new Thickness(12)};var top=new WrapPanel();DockPanel.SetDock(top,Dock.Top);root.Children.Add(top);
  var search=new TextBox{Margin=new Thickness(0,8,0,8),ToolTip="Search notes"};DockPanel.SetDock(search,Dock.Top);root.Children.Add(search);
  var list=new StackPanel();root.Children.Add(new ScrollViewer{Content=list,VerticalScrollBarVisibility=ScrollBarVisibility.Auto});bool trash=false;
  void Refresh(){FlushRich();list.Children.Clear();foreach(var n in notes.Where(n=>trash?n.Trashed:!n.Trashed).Where(n=>Matches(n,4,search.Text))){var p=new StackPanel{Margin=new Thickness(10)};var cardHeader=new DockPanel();var companion=CornerCompanion(n.Color,24);DockPanel.SetDock(companion,Dock.Right);cardHeader.Children.Add(companion);var title=new TextBlock{Text=n.Title=="New note"?"":n.Title,FontWeight=FontWeights.SemiBold,Foreground=SimpleInk(n.Color)};cardHeader.Children.Add(title);p.Children.Add(cardHeader);var preview=n.Text.Trim();if(preview.Length>160)preview=preview.Substring(0,160)+"…";if(preview.Length==0)preview=n.Tasks.Count>0?string.Join(" · ",n.Tasks.Select(t=>t.Text).Take(3)):"Empty note";p.Children.Add(new TextBlock{Text=preview,TextWrapping=TextWrapping.Wrap,Foreground=SimpleInk(n.Color),MaxHeight=80});var open=Btn(trash?"Restore":"Open",()=>{n.Trashed=false;n.Archived=false;Show(n);Changed();Refresh();});p.Children.Add(open);list.Children.Add(new Border{Background=ValidColor(n.Color)?SimplePaper(n.Color):SimplePaper(SimplePalette[0]),CornerRadius=new CornerRadius(12),Margin=new Thickness(0,3,0,3),Child=p});}}
  top.Children.Add(Btn("+",()=>{NewNote();Refresh();}));top.Children.Add(Btn("Notes",()=>{trash=false;Refresh();}));top.Children.Add(Btn("Trash",()=>{trash=true;Refresh();}));search.TextChanged+=(_,_)=>Refresh();w.Activated+=(_,_)=>Refresh();w.Closed+=(_,_)=>dashboard=null;w.Content=root;Refresh();w.Show();
 }
 static void TestSimpleNotes(){foreach(var hex in SimplePalette){if(!ValidColor(hex)||SimplePaper(hex)==null||SimpleInk(hex)==null)throw new Exception("Palette invalid");}var n=new Note{Text="Saved text",Tasks=new(){new TaskItem{Text="Saved task"}}};if(n.Text!="Saved text"||n.Tasks.Count!=1)throw new Exception("Compatibility failure");}
}
