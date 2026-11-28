<#
  window-snapshot.ps1  -  Lists LiteStep's visible top-level windows (class, title, rectangle)
  in a stable order, to compare two builds:
    .\tools\window-snapshot.ps1 > before.txt   (old build)
    .\tools\window-snapshot.ps1 > after.txt    (new build)
    Compare-Object (Get-Content before.txt) (Get-Content after.txt)
  Used to check that the UI scale (LSScale) leaves every window where it was at 100 %.
  Windows whose place depends on the moment (notifications, the OSD, popups, minimized
  thumbnails) are left out.
#>
Add-Type @"
using System; using System.Text; using System.Runtime.InteropServices; using System.Collections.Generic;
public class Snap {
  public delegate bool EP(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EP p, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h, out int p);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
  public struct RECT { public int L, T, R, B; }
  public static List<string> List(int pid) {
    var l = new List<string>();
    EnumWindows((h, x) => {
      int p; GetWindowThreadProcessId(h, out p);
      if (p != pid || !IsWindowVisible(h)) return true;
      var c = new StringBuilder(128); GetClassName(h, c, 128);
      var t = new StringBuilder(128); GetWindowText(h, t, 128);
      RECT r; GetWindowRect(h, out r);
      l.Add(string.Format("{0}|{1}|{2},{3},{4},{5}", c, t, r.L, r.T, r.R, r.B));
      return true; }, IntPtr.Zero);
    l.Sort(StringComparer.Ordinal);
    return l;
  }
}
"@
$skip = 'LSOSDDrawable|LSNotifyDrawable|Popup|MinimizedShelf|LSShadow\|\|-?\d+,-?\d+,-?\d+,-?\d+$|#32768|tooltips'
[Snap]::List((Get-Process litestep).Id) | Where-Object { $_ -notmatch $skip }
