# Kapoy Sticky
Native offline sticky notes for Windows, built with C# and WPF (.NET 10).
## Download
Open the repository Actions tab, select a successful Windows build, and download the KapoySticky-win-x64 artifact. Extract and run KapoySticky.exe. No .NET installation is required for the self-contained build.
## Features
Resizable floating notes, pinning, eight colors and moods, editable checklists, search dashboard, tray menu, focus/break timer, automatic local saving and backup recovery.
## Data
Stored in %LOCALAPPDATA%/KapoySticky/notes.json. Previous PowerShell notes are not imported automatically; original data is left untouched.
## Development
On Windows with .NET 10 SDK: dotnet run. Publish: dotnet publish -c Release -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true.
## Testing
Run KapoySticky.exe --self-test for persistence and backup checks. Manual Windows desktop testing is still required.
