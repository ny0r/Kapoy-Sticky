using System;
using System.Linq;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Input;
using System.Windows.Threading;
using System.Runtime.InteropServices;
public static partial class Program {
 static readonly string[] Templates={"Blank","Daily plan","Meeting","Shopping","Work review"};
 static Note TemplateNote(int index,string title,string text){
  var n=new Note{Title=string.IsNullOrWhiteSpace(title)?Templates[index]:title.Trim(),Text=text,Color=preferences.DefaultColor};
  string[] tasks=index switch{1=>new[]{"Top priority","Next action","Review today"},2=>new[]{"Agenda","Decisions","Follow-up"},3=>new[]{"First item"},4=>new[]{"Review details","Check accuracy","Complete follow-up"},_=>Array.Empty<string>()};
  foreach(var t in tasks)n.Tasks.Add(new TaskItem{Text=t});return n;
 }
 static void QuickCapture(){
  var w=Dialog("Quick capture",430,390);var p=new StackPanel{Margin=new Thickness(16)};
  var templates=new ComboBox{ItemsSource=Templates,SelectedIndex=0,Margin=new Thickness(3)};var title=new TextBox{Margin=new Thickness(3),ToolTip="Note title"};var text=new TextBox{Margin=new Thickness(3),Height=140,AcceptsReturn=true,TextWrapping=TextWrapping.Wrap,VerticalScrollBarVisibility=ScrollBarVisibility.Auto};
  p.Children.Add(new TextBlock{Text="Capture an idea",FontSize=22,FontWeight=FontWeights.SemiBold,Margin=new Thickness(3,0,3,10)});p.Children.Add(templates);p.Children.Add(title);p.Children.Add(text);
  p.Children.Add(Btn("Paste text",()=>{try{if(Clipboard.ContainsText())text.Text=Clipboard.GetText();}catch{MessageBox.Show("Clipboard unavailable.");}}));
  void Capture(){var n=TemplateNote(templates.SelectedIndex,title.Text,text.Text);notes.Add(n);Show(n);Changed();w.Close();}
  p.Children.Add(Btn("Create note",Capture));w.PreviewKeyDown+=(_,e)=>{if(e.Key==Key.Enter&&Keyboard.Modifiers==ModifierKeys.Control){Capture();e.Handled=true;}};w.Content=p;w.Show();title.Focus();
 }
 static Window? taskWidget;
 static void TaskWidget(){
  if(taskWidget!=null){taskWidget.Activate();return;}
  var w=Dialog("Today • tasks",330,400);taskWidget=w;w.WindowStyle=WindowStyle.ToolWindow;w.ShowInTaskbar=false;
  var root=new DockPanel{Margin=new Thickness(12)};var bar=new WrapPanel();DockPanel.SetDock(bar,Dock.Top);root.Children.Add(bar);var list=new StackPanel();root.Children.Add(new ScrollViewer{Content=list});
  void Refresh(){list.Children.Clear();foreach(var n in notes.Where(Active).OrderByDescending(n=>n.Priority).ThenBy(n=>n.Reminder)){foreach(var t in n.Tasks.Where(t=>!t.Done)){var b=new CheckBox{Content=n.Title+" · "+t.Text,Foreground=Brushes.WhiteSmoke,Margin=new Thickness(3,6,3,6)};b.Checked+=(_,_)=>{t.Done=true;Changed();Refresh();};list.Children.Add(b);}}if(list.Children.Count==0)list.Children.Add(new TextBlock{Text="All caught up",Margin=new Thickness(4)});}
  bar.Children.Add(Btn("Refresh",Refresh));bar.Children.Add(Btn("Quick capture",QuickCapture));w.Activated+=(_,_)=>Refresh();w.Closed+=(_,_)=>taskWidget=null;w.Content=root;Refresh();w.Show();
 }
 static void ReminderCenter(){
  var w=Dialog("Reminder center",480,540);var p=new StackPanel{Margin=new Thickness(12)};var rows=new StackPanel();p.Children.Add(rows);
  void Refresh(){rows.Children.Clear();foreach(var n in notes.Where(n=>Active(n)&&n.Reminder.HasValue).OrderBy(n=>EffectiveDue(n))){var row=new StackPanel{Margin=new Thickness(0,5,0,5)};row.Children.Add(new TextBlock{Text=n.Title+" • "+EffectiveDue(n)?.LocalDateTime.ToString("MMM d HH:mm")});var actions=new WrapPanel();actions.Children.Add(Btn("Edit",()=>{NoteDetails(n);Refresh();}));actions.Children.Add(Btn("Snooze 10 min",()=>{n.SnoozedUntil=DateTimeOffset.Now.AddMinutes(10);Changed();Refresh();}));actions.Children.Add(Btn("Dismiss",()=>{CompleteReminder(n,DateTimeOffset.Now);Changed();Refresh();}));row.Children.Add(actions);rows.Children.Add(row);}if(rows.Children.Count==0)rows.Children.Add(new TextBlock{Text="No scheduled reminders"});}
  p.Children.Add(Btn("Planner",Planner));p.Children.Add(Btn("Refresh",Refresh));w.Content=new ScrollViewer{Content=p};Refresh();w.Show();
 }
 static DateTimeOffset? EffectiveDue(Note n)=>n.Reminder.HasValue?(n.SnoozedUntil.HasValue&&n.SnoozedUntil>n.Reminder?n.SnoozedUntil:n.Reminder):null;
 static void CompleteReminder(Note n,DateTimeOffset now){n.SnoozedUntil=null;AdvanceReminder(n,now);}
 [DllImport("user32.dll")]static extern void keybd_event(byte key,byte scan,uint flags,UIntPtr extra);
 static void MediaKey(byte key){keybd_event(key,0,0,UIntPtr.Zero);keybd_event(key,0,2,UIntPtr.Zero);}
 static void TestIntelligence(){
  var n=TemplateNote(1,"Plan","Text");if(n.Tasks.Count!=3||n.Title!="Plan")throw new Exception("Template failed");
  var now=DateTimeOffset.Now;n.Reminder=now.AddMinutes(-5);n.SnoozedUntil=now.AddMinutes(10);if(EffectiveDue(n)<=now)throw new Exception("Snooze failed");CompleteReminder(n,now);if(n.Reminder!=null||n.SnoozedUntil!=null)throw new Exception("Dismiss failed");
 }
}
