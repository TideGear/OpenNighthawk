# A small starter program, OpenNighthawk.exe, for a launcher that installed this package but starts only an .exe from its own folder.
# Decomp Buddy looks for .exe and .bat files there, and cannot start a .bat in a folder with a space in its name, which its folders have. The
# package holds source only, so setup compiles the starter on this PC (with the C# compiler of Windows' own .NET Framework) when it has installed
# the game from a Decomp Buddy folder. It runs tools\play.ps1, which starts the game, or a newer version's setup after the launcher updated the folder.
function New-F117LauncherStarter {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$Package)
    $ErrorActionPreference = 'Stop'
    $exe = Join-Path $Package 'OpenNighthawk.exe'
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    Add-Type -OutputType WindowsApplication -OutputAssembly $exe -TypeDefinition @'
using System;
using System.Diagnostics;
using System.IO;
using System.Text;
[assembly: System.Reflection.AssemblyTitle("OpenNighthawk starter")]
[assembly: System.Reflection.AssemblyDescription("Starts the installed OpenNighthawk (tools\\play.ps1)")]
static class OpenNighthawkStarter {
    // Windows command-line quoting: backslashes before a quote, the closing one included, are doubled.
    static string Quote(string s) {
        StringBuilder b = new StringBuilder("\""); int slashes = 0;
        foreach (char c in s) {
            if (c == '\\') { slashes++; continue; }
            b.Append('\\', c == '"' ? slashes * 2 + 1 : slashes).Append(c); slashes = 0;
        }
        return b.Append('\\', slashes * 2).Append('"').ToString();
    }
    static int Main(string[] words) {
        string folder = AppDomain.CurrentDomain.BaseDirectory;
        StringBuilder line = new StringBuilder("-NoProfile -NonInteractive -ExecutionPolicy Bypass -File ");
        line.Append(Quote(Path.Combine(folder, "tools\\play.ps1")));
        foreach (string w in words) line.Append(' ').Append(Quote(w));
        ProcessStartInfo info = new ProcessStartInfo("powershell.exe", line.ToString());
        info.UseShellExecute = false; info.CreateNoWindow = true; info.WorkingDirectory = folder;
        info.RedirectStandardOutput = true; info.RedirectStandardError = true;      // passed on, for the launcher's own log
        using (Process p = new Process()) {
            DataReceivedEventHandler pass = delegate(object s, DataReceivedEventArgs e) { if (e.Data != null) Console.Out.WriteLine(e.Data); };
            p.StartInfo = info; p.OutputDataReceived += pass; p.ErrorDataReceived += pass;
            p.Start(); p.BeginOutputReadLine(); p.BeginErrorReadLine(); p.WaitForExit(); return p.ExitCode;
        }
    }
}
'@
}
