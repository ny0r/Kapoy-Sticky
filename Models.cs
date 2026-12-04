using System;
using System.IO;
using System.Collections.Generic;
using System.Text.Json;
using System.Text.Json.Serialization;
public sealed class Note {
 public Guid Id {get;set;}=Guid.NewGuid();
 public string Title {get;set;}="New note";
 public string Text {get;set;}="";
 public string Color {get;set;}="#F8DFA8";
 public string Mood {get;set;}="☺";
 public double X {get;set;}=100;
 public double Y {get;set;}=100;
 public double Width {get;set;}=300;
 public double Height {get;set;}=260;
 public string? RichText {get;set;}
 public bool Hidden {get;set;}
 public bool Gradient {get;set;}
 public string Folder {get;set;}="";
 public string Tags {get;set;}="";
 public bool Favorite {get;set;}
 public bool Archived {get;set;}
 public bool Trashed {get;set;}
 public string? GradientEnd {get;set;}
 public DateTimeOffset? Reminder {get;set;}
 public int RepeatDays {get;set;}
 public double FontSize {get;set;}=15;
 public double Opacity {get;set;}=1;
 public double GradientAngle {get;set;}=45;
 public int Priority {get;set;}
 public DateTimeOffset? SnoozedUntil {get;set;}
 public bool? ChecklistMode {get;set;}
 public bool Pinned {get;set;}=true;
 public List<TaskItem> Tasks {get;set;}=new();
}
public sealed class TaskItem { public string Text {get;set;}=""; public bool Done {get;set;} }
[JsonSerializable(typeof(List<Note>))]
internal partial class NoteJsonContext : JsonSerializerContext {}
public sealed class Store {
 public string PathName {get;}
 public Store(string? path=null) { PathName=path??Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"KapoySticky","notes.json"); }
 public List<Note> Load() {
  foreach(var p in new[]{PathName,PathName+".bak"}) { if(!File.Exists(p))continue; try { return JsonSerializer.Deserialize(File.ReadAllBytes(p),NoteJsonContext.Default.ListNote)??new(); } catch(JsonException){} catch(IOException){} }
  return new();
 }
 public static List<Note> ImportLegacy(string path) {
  var result=new List<Note>();
  using var doc=JsonDocument.Parse(File.ReadAllText(path));
  var colors=new[]{"#FBE2A8","#F5C5D4","#D8C9F4","#C9E9D5","#C9DFF6","#FFD2B5","#F4EBCD","#30313B"};
  var moods=new[]{"☺","♡","✿","☀","☾","★","•","☁"};
  foreach(var e in doc.RootElement.EnumerateArray()){
   string S(string k,string d="")=>e.TryGetProperty(k,out var v)&&v.ValueKind==JsonValueKind.String?v.GetString()??d:d;
   double N(string k,double d)=>e.TryGetProperty(k,out var v)&&v.TryGetDouble(out var x)?x:d;
   bool B(string k)=>e.TryGetProperty(k,out var v)&&v.ValueKind==JsonValueKind.True;
   if(!Guid.TryParse(S("id"),out var id))continue;
   var n=new Note{Id=id,Title=S("title","New note"),Text=S("body"),Color=colors[Math.Clamp((int)N("color",0),0,7)],Mood=moods[Math.Clamp((int)N("mood",0),0,7)],X=N("x",100),Y=N("y",100),Width=N("w",290),Height=N("h",240),Pinned=B("pin"),Hidden=B("hidden")};
   if(S("kind")=="checklist"){foreach(var line in n.Text.Split('\n')){var t=line.Trim();if(t.StartsWith("☐")||t.StartsWith("☑"))n.Tasks.Add(new TaskItem{Text=t.Substring(1).Trim(),Done=t.StartsWith("☑")});}}
   result.Add(n);
  }
  return result;
 }
 public void Save(List<Note> notes) {
  Directory.CreateDirectory(Path.GetDirectoryName(PathName)!);
  var tmp=PathName+".tmp";
  using(var stream=new FileStream(tmp,FileMode.Create,FileAccess.Write,FileShare.None)){JsonSerializer.Serialize(stream,notes,NoteJsonContext.Default.ListNote);stream.Flush(true);}
  if(File.Exists(PathName)) File.Replace(tmp,PathName,PathName+".bak"); else File.Move(tmp,PathName);
 }
}
