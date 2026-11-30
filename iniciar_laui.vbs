Set fso = CreateObject("Scripting.FileSystemObject")
carpeta = fso.GetParentFolderName(WScript.ScriptFullName)

Set WshShell = CreateObject("WScript.Shell")
WshShell.CurrentDirectory = carpeta
WshShell.Run """pythonw.exe"" """ & carpeta & "\lauiGui.py""", 0, False