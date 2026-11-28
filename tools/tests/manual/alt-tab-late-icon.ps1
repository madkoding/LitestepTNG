# Provokes the late WM_GETICON reply of the task switcher: with a window that is not
# responding in the list, shows the switcher and hides it at once (its thumbnails are deleted
# with the icon request of the hung window still pending), then ends the hung program, which
# delivers that reply. LiteStep must survive.
#
# It takes the foreground for about a second, twice (the second switch goes back to the window
# that was active). So it only runs when nobody has touched the keyboard or the mouse for
# -IdleSeconds, waiting up to -WaitSeconds for that; the hung window is only made then, and
# the machine must still be idle when it is ready.
param([int]$IdleSeconds = 45, [int]$WaitSeconds = 360)
$s = $PSScriptRoot
Add-Type @'
using System; using System.Text; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Diagnostics;
public static class A {
  public delegate bool EP(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EP p, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr h, EP p, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsHungAppWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr h, uint m, IntPtr w, IntPtr l, uint f, uint t, out IntPtr r);
  [StructLayout(LayoutKind.Sequential)] public struct LII { public uint cbSize; public uint dwTime; }
  [DllImport("user32.dll")] public static extern bool GetLastInputInfo(ref LII l);
  public static double IdleSeconds(){ var l=new LII(); l.cbSize=8; GetLastInputInfo(ref l); return unchecked((uint)Environment.TickCount - l.dwTime)/1000.0; }
  static string Cls(IntPtr h){ var c=new StringBuilder(128); GetClassName(h,c,128); return c.ToString(); }
  static string Txt(IntPtr h){ var t=new StringBuilder(128); GetWindowText(h,t,128); return t.ToString(); }
  // A top-level window of the process by its text, or a child (of any of its windows) by its class.
  public static IntPtr ByText(int pid, string text){ IntPtr r=IntPtr.Zero; EnumWindows((h,l)=>{ int p; GetWindowThreadProcessId(h,out p); if(p==pid && Txt(h)==text){ r=h; return false; } return true;},IntPtr.Zero); return r; }
  public static IntPtr ChildByClass(int pid, string cls){ IntPtr r=IntPtr.Zero; EnumWindows((h,l)=>{ int p; GetWindowThreadProcessId(h,out p); if(p==pid){ if(Cls(h)==cls){ r=h; return false; } EnumChildWindows(h,(c,l2)=>{ if(Cls(c)==cls){ r=c; return false; } return true;},IntPtr.Zero); if(r!=IntPtr.Zero) return false; } return true;},IntPtr.Zero); return r; }
  public static long Ping(IntPtr h){ var sw=Stopwatch.StartNew(); IntPtr r; IntPtr ok=SendMessageTimeout(h,0,IntPtr.Zero,IntPtr.Zero,2,3000,out r); sw.Stop(); return ok==IntPtr.Zero ? -1 : sw.ElapsedMilliseconds; }
}
'@
$ls = Get-Process litestep; $lsPid = $ls.Id
$switcher = [A]::ByText($lsPid, 'nTaskSwitch')
$handler = [A]::ChildByClass($lsPid, 'LSTaskSwitcherMessageHandler')
"switcher window: $($switcher -ne [IntPtr]::Zero); its message window: $($handler -ne [IntPtr]::Zero)"
if ($switcher -eq [IntPtr]::Zero -or $handler -eq [IntPtr]::Zero) { return }

$log = "$env:TEMP\ls-hung-window.log"
$deadline = (Get-Date).AddSeconds($WaitSeconds)
$ran = $false
while (-not $ran -and (Get-Date) -lt $deadline) {
  # Only when the machine is not being used.
  while ([A]::IdleSeconds() -lt $IdleSeconds -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 5 }
  if ([A]::IdleSeconds() -lt $IdleSeconds) { break }

  Remove-Item $log -ErrorAction SilentlyContinue
  $hp = Start-Process powershell -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$s\hung-window.ps1`" -HangAfterMs 4000 -HangMs 120000" -PassThru -WindowStyle Hidden
  try {
    $target = [IntPtr]::Zero
    foreach ($i in 1..30) {
      Start-Sleep -Milliseconds 500
      $line = Get-Content $log -ErrorAction SilentlyContinue | Where-Object { $_ -match '^shown handle (\d+)' } | Select-Object -First 1
      if ($line) { $target = [IntPtr][long]($line -replace '\D', ''); break }
    }
    if (-not [A]::IsWindow($target)) { 'the test window did not appear: stopping'; return }
    Start-Sleep -Seconds 11
    if (-not [A]::IsHungAppWindow($target)) { 'the test window is not hung: stopping'; return }
    # Someone came back while it was being prepared: wait again.
    if ([A]::IdleSeconds() -lt [math]::Min($IdleSeconds, 15)) { continue }
    "idle for $([int][A]::IdleSeconds()) s, test window hung: running at $(Get-Date -Format HH:mm:ss)"

    $original = [A]::GetForegroundWindow()
    foreach ($round in 1, 2) {
      [void][A]::PostMessage($handler, 0x0312, [IntPtr]1, [IntPtr]::Zero)      # WM_HOTKEY, Alt+Tab
      Start-Sleep -Milliseconds 350
      $shown = [A]::IsWindowVisible($switcher)
      [void][A]::PostMessage($switcher, 0x0101, [IntPtr]0x12, [IntPtr]::Zero)  # WM_KEYUP, VK_MENU
      Start-Sleep -Milliseconds 500
      "round ${round}: switcher shown: $shown, hidden again: $(-not [A]::IsWindowVisible($switcher)), shell answers: $([A]::Ping($handler)) ms"
    }
    "foreground back on the original window: $([A]::GetForegroundWindow() -eq $original)"
    $ran = $true
  } finally {
    # Ending the hung program is what delivers the pending icon replies.
    if (-not $hp.HasExited) { Stop-Process -Id $hp.Id -Force }
    Start-Sleep -Seconds 3
  }
}
if (-not $ran) { "the machine was in use for $WaitSeconds s: not run" }
$ls.Refresh()
"litestep alive: $(-not $ls.HasExited), same process: $((Get-Process litestep -ErrorAction SilentlyContinue).Id -eq $lsPid), ran: $ran"
