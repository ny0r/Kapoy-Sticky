using System;
using System.IO;
using System.Collections.Generic;
using System.Text.Json;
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
 public bool Pinned {get;set;}=true;
 public List<TaskItem> Tasks {get;set;}=new();
}
public sealed class TaskItem { public string Text {get;set;}=""; public bool Done {get;set;} }
public sealed class Store {
 public string PathName {get;}
 public Store(string? path=null) { PathName=path??Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"KapoySticky","notes.json"); }
 public List<Note> Load() {
  foreach(var p in new[]{PathName,PathName+".bak"}) { if(!File.Exists(p))continue; try { return JsonSerializer.Deserialize<List<Note>>(File.ReadAllText(p))??new(); } catch(JsonException){} catch(IOException){} }
  return new();
 }
 public void Save(List<Note> notes) {
  Directory.CreateDirectory(Path.GetDirectoryName(PathName)!);
  var tmp=PathName+".tmp";
  File.WriteAllText(tmp,JsonSerializer.Serialize(notes,new JsonSerializerOptions{WriteIndented=true}));
  if(File.Exists(PathName)) File.Replace(tmp,PathName,PathName+".bak"); else File.Move(tmp,PathName);
 }
}
