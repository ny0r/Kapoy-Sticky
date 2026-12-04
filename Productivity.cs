using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using System.Net.Http;
using System.Security.Cryptography;
using System.Threading.Tasks;
public static partial class Program {
 static readonly string[] palette={"#F8DFA8","#CFC3EE","#BCE5CC","#BCDDF2","#F4BCD0","#F4C5A5","#E8E8E8","#F8E8D8","#D7E6B5","#DAD3FA","#F8D2E2","#C1E8E5","#A9D1F2","#F4DDBA","#F3C5B4","#DFE9F4","#D4E3CE","#17171B","#232323","#292D3E","#332A40","#182D32","#32252B","#242A35","#362B24","#191E29","#25362E","#302B3E","#1A2735","#342B36","#252F36","#302A25","#101014"};
 static bool IsDark(string value){try{var c=(Color)ColorConverter.ConvertFromString(value);return .2126*c.R+.7152*c.G+.0722*c.B<125;}catch{return false;}}
 static bool ValidColor(string value)=>value!=null&&System.Text.RegularExpressions.Regex.IsMatch(value,@"^#[0-9a-fA-F]{6}$");
 static string EndColor(string value){var c=(Color)ColorConverter.ConvertFromString(value);return Color.FromRgb((byte)(c.R*.8),(byte)(c.G*.8),(byte)(c.B*.8)).ToString().Remove(1,2);}
 static bool Matches(Note n,int filter,string query)=> (filter switch{0=>!n.Archived&&!n.Trashed,1=>n.Favorite&&!n.Archived&&!n.Trashed,2=>n.Archived&&!n.Trashed,3=>n.Trashed,_=>true}) && (query.Length==0||n.Title.Contains(query,StringComparison.OrdinalIgnoreCase)||n.Text.Contains(query,StringComparison.OrdinalIgnoreCase)||n.Folder.Contains(query,StringComparison.OrdinalIgnoreCase)||n.Tags.Contains(query,StringComparison.OrdinalIgnoreCase)||n.Tasks.Any(t=>t.Text.Contains(query,StringComparison.OrdinalIgnoreCase)));
 static Window Dialog(string title,double width=440,double height=520)=>new Window{Icon=BrandWindowIcon(),Title=title,Width=width,Height=height,Background=CozySurface,Foreground=CozyInk,FontFamily=new FontFamily("Segoe UI"),WindowStartupLocation=WindowStartupLocation.CenterScreen,Topmost=true};
 static void Themes(Note n,Action paint){
  var w=Dialog("Kapoy • Themes",480,560);var root=new StackPanel{Margin=new Thickness(12)};var grid=new WrapPanel();root.Children.Add(grid);
  var old=(n.Color,n.GradientEnd,n.Gradient);bool applied=false;
  var start=new TextBox{Text=n.Color,Margin=new Thickness(3)};var finish=new TextBox{Text=n.GradientEnd??EndColor(n.Color),Margin=new Thickness(3)};
  void Preview(string a,string b){if(!ValidColor(a)||!ValidColor(b))return;n.Color=a;n.GradientEnd=b;n.Gradient=true;paint();}
  for(int i=0;i<palette.Length;i++){var a=palette[i];var b=EndColor(a);var swatch=Btn((i+1).ToString("00"),()=>{start.Text=a;finish.Text=b;Preview(a,b);});swatch.Width=74;swatch.Height=40;swatch.Background=new LinearGradientBrush((Color)ColorConverter.ConvertFromString(a),(Color)ColorConverter.ConvertFromString(b),45);swatch.Foreground=IsDark(a)?Brushes.White:Brushes.Black;grid.Children.Add(swatch);}
  root.Children.Add(new TextBlock{Text="Custom gradient • HEX colors",Margin=new Thickness(3,12,3,3)});root.Children.Add(start);root.Children.Add(finish);start.TextChanged+=(_,_)=>Preview(start.Text,finish.Text);finish.TextChanged+=(_,_)=>Preview(start.Text,finish.Text);
  root.Children.Add(Btn("Apply theme",()=>{if(!ValidColor(start.Text)||!ValidColor(finish.Text)){MessageBox.Show("Use #RRGGBB colors.");return;}Preview(start.Text,finish.Text);applied=true;Changed();w.Close();}));
  root.Children.Add(Btn("Cancel",()=>w.Close()));w.Closed+=(_,_)=>{if(!applied){(n.Color,n.GradientEnd,n.Gradient)=old;paint();}};w.Content=new ScrollViewer{Content=root};w.ShowDialog();
 }
 static void NoteDetails(Note n){
  var w=Dialog("Note details",420,500);var p=new StackPanel{Margin=new Thickness(14)};
  TextBox Field(string label,string value){p.Children.Add(new TextBlock{Text=label,Margin=new Thickness(3,8,3,3)});var t=new TextBox{Text=value,Margin=new Thickness(3)};p.Children.Add(t);return t;}
  var folder=Field("Folder",n.Folder);var tags=Field("Tags (comma separated)",n.Tags);var when=Field("Reminder (yyyy-MM-dd HH:mm, local time)",n.Reminder?.LocalDateTime.ToString("yyyy-MM-dd HH:mm")??"");var repeat=Field("Repeat every N days (0 = once)",n.RepeatDays.ToString());
  var priority=new ComboBox{ItemsSource=new[]{"Normal","High","Urgent"},SelectedIndex=Math.Clamp(n.Priority,0,2),Margin=new Thickness(3)};p.Children.Add(new TextBlock{Text="Priority"});p.Children.Add(priority);
  var favorite=new CheckBox{Content="Favorite",IsChecked=n.Favorite,Foreground=CozyInk,Margin=new Thickness(3,10,3,3)};p.Children.Add(favorite);
  p.Children.Add(Btn("Save details",()=>{DateTimeOffset? due=null;if(!string.IsNullOrWhiteSpace(when.Text)){if(!DateTimeOffset.TryParse(when.Text,out var dt)){MessageBox.Show("Invalid reminder date.");return;}due=dt;}if(!int.TryParse(repeat.Text,out int days)||days<0||days>3650){MessageBox.Show("Repeat must be 0–3650 days.");return;}n.Folder=folder.Text;n.Tags=tags.Text;n.Favorite=favorite.IsChecked==true;if(n.Reminder!=due)n.SnoozedUntil=null;n.Reminder=due;n.Priority=priority.SelectedIndex;n.RepeatDays=days;Changed();w.Close();}));
  p.Children.Add(Btn(n.Archived?"Restore from archive":"Archive",()=>{n.Archived=!n.Archived;n.Hidden=n.Archived;if(n.Archived&&windows.TryGetValue(n.Id,out var nw))nw.Close();Changed();w.Close();}));
  p.Children.Add(Btn(n.Trashed?"Restore from trash":"Move to trash",()=>{n.Trashed=!n.Trashed;n.Hidden=n.Trashed;if(n.Trashed&&windows.TryGetValue(n.Id,out var nw))nw.Close();Changed();w.Close();}));
  if(n.Trashed)p.Children.Add(Btn("Permanently delete",()=>{if(MessageBox.Show("Permanently delete this note?","Kapoy",MessageBoxButton.YesNo)==MessageBoxResult.Yes){notes.Remove(n);Changed();w.Close();}}));
  w.Content=new ScrollViewer{Content=p};w.ShowDialog();
 }
 static void Planner(){var w=Dialog("Kapoy • Planner",480,540);var p=new StackPanel{Margin=new Thickness(14)};var date=new DatePicker{SelectedDate=DateTime.Today};p.Children.Add(date);var rows=new StackPanel();p.Children.Add(rows);
  void Refresh(){rows.Children.Clear();foreach(var n in notes.Where(n=>!n.Trashed&&!n.Archived&&n.Reminder.HasValue&&n.Reminder.Value.LocalDateTime.Date==(date.SelectedDate??DateTime.Today).Date).OrderBy(n=>n.Reminder)){rows.Children.Add(Btn(n.Reminder!.Value.LocalDateTime.ToString("HH:mm")+"  "+n.Title,()=>{NoteDetails(n);Refresh();}));}if(rows.Children.Count==0)rows.Children.Add(new TextBlock{Text="No scheduled notes",Margin=new Thickness(8)});}
  p.Children.Add(Btn("Schedule a note",()=>{var n=new Note{Reminder=new DateTimeOffset((date.SelectedDate??DateTime.Today).Date.AddHours(9))};notes.Add(n);Changed();NoteDetails(n);Show(n);Refresh();}));date.SelectedDateChanged+=(_,_)=>Refresh();w.Content=new ScrollViewer{Content=p};Refresh();w.Show();}
 static DispatcherTimer? reminders;
 static void StartReminderTimer(){reminders=new DispatcherTimer{Interval=TimeSpan.FromSeconds(30)};reminders.Tick+=(_,_)=>{var now=DateTimeOffset.Now;foreach(var n in notes.Where(n=>!n.Trashed&&!n.Archived&&EffectiveDue(n) is DateTimeOffset due&&due<=now).ToList()){tray.ShowBalloonTip(5000,"Kapoy reminder",n.Title,System.Windows.Forms.ToolTipIcon.Info);CompleteReminder(n,now);Changed();}};reminders.Start();}
 static void AdvanceReminder(Note n,DateTimeOffset now){if(n.RepeatDays<=0||!n.Reminder.HasValue){n.Reminder=null;return;}var due=n.Reminder.Value;var steps=Math.Floor((now-due).TotalDays/n.RepeatDays)+1;n.Reminder=due.AddDays(Math.Max(1,steps)*n.RepeatDays);}
 static void ExportNotes(){try{var d=new Microsoft.Win32.SaveFileDialog{Filter="JSON backup|*.json",FileName="KapoySticky-backup.json"};if(d.ShowDialog()==true){FlushRich();new Store(d.FileName).Save(notes);}}catch(Exception e){MessageBox.Show(e.Message);}}
 static void ImportNotes(){try{var d=new Microsoft.Win32.OpenFileDialog{Filter="JSON backup|*.json"};if(d.ShowDialog()!=true)return;var incoming=JsonSerializer.Deserialize<List<Note>>(File.ReadAllText(d.FileName))??throw new InvalidDataException("Invalid backup");if(incoming.Any(n=>n==null||n.Id==Guid.Empty||!ValidColor(n.Color)||(n.GradientEnd!=null&&!ValidColor(n.GradientEnd))||n.Tasks==null||n.Title==null||n.Text==null||n.Folder==null||n.Tags==null||n.RepeatDays<0||n.RepeatDays>3650))throw new InvalidDataException("Invalid note data");var ids=notes.Select(n=>n.Id).ToHashSet();int count=0;foreach(var n in incoming)if(ids.Add(n.Id)){notes.Add(n);count++;}Persist();MessageBox.Show("Imported "+count+" new notes. Existing notes were not overwritten.");}catch(Exception e){MessageBox.Show("Import failed: "+e.Message);}}
 static async Task DownloadUpdate(HttpClient client,Version version){
  var tag="v"+version.ToString(3);var url="https://github.com/ny0r/Kapoy-Sticky/releases/download/"+tag+"/";
  var expected=(await client.GetStringAsync(url+"SHA256.txt")).Trim().Split((char[]?)null,StringSplitOptions.RemoveEmptyEntries)[0];
  if(expected.Length!=64||!expected.All(Uri.IsHexDigit))throw new InvalidDataException("Invalid checksum.");
  var dir=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"KapoySticky","updates",tag);Directory.CreateDirectory(dir);var temp=Path.Combine(dir,"KapoySticky.exe.part");var target=Path.Combine(dir,"KapoySticky.exe");
  try{using(var stream=await client.GetStreamAsync(url+"KapoySticky.exe"))using(var output=File.Create(temp))await stream.CopyToAsync(output);using(var input=File.OpenRead(temp)){if(!VerifyHash(input,expected))throw new InvalidDataException("Checksum mismatch. Update rejected.");}File.Move(temp,target,true);}finally{if(File.Exists(temp))File.Delete(temp);}
  if(MessageBox.Show("Verified update downloaded. Save notes and launch the new version? The old executable is retained.","Kapoy Sticky",MessageBoxButton.YesNo)==MessageBoxResult.Yes){FlushRich();store.Save(notes);var info=new System.Diagnostics.ProcessStartInfo(target){UseShellExecute=true};info.ArgumentList.Add("--wait-for");info.ArgumentList.Add(Environment.ProcessId.ToString());System.Diagnostics.Process.Start(info);exiting=true;save.Stop();tray.Dispose();hotkeys?.Dispose();app.Shutdown();}
 }
 static bool VerifyHash(Stream input,string expected)=>Convert.ToHexString(SHA256.HashData(input)).Equals(expected,StringComparison.OrdinalIgnoreCase);
 static void TestProductivity(){
  if(palette.Length!=33||palette.Distinct().Count()!=33||!palette.All(ValidColor))throw new Exception("Theme catalog failed");
  var n=new Note{Folder="Work",Tags="proof",Favorite=true,Reminder=DateTimeOffset.Now.AddDays(-3),RepeatDays=1};if(!Matches(n,1,"proof"))throw new Exception("Search failed");n.Trashed=true;if(Matches(n,0,"")||!Matches(n,3,""))throw new Exception("Trash filter failed");AdvanceReminder(n,DateTimeOffset.Now);if(n.Reminder<=DateTimeOffset.Now)throw new Exception("Repeat failed");
  var copy=JsonSerializer.Deserialize<Note>(JsonSerializer.Serialize(n))!;if(copy.Folder!="Work"||!copy.Trashed||copy.RepeatDays!=1)throw new Exception("Metadata failed");
  using var stream=new MemoryStream(new byte[]{1,2,3});if(!VerifyHash(stream,Convert.ToHexString(SHA256.HashData(new byte[]{1,2,3}))))throw new Exception("Checksum failed");stream.Position=0;if(VerifyHash(stream,new string('0',64)))throw new Exception("Invalid checksum accepted");
 }
}
