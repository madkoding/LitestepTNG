# Clicks on the thumbnail and the task button of a window whose program does not answer,
# pinging the shell after each. Touches only the test process it starts.
$s = $PSScriptRoot
Add-Type @'
using System; using System.Text; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Diagnostics;
public static class H {
  public delegate bool EP(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EP p, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsHungAppWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr h, uint m, IntPtr w, IntPtr l, uint f, uint t, out IntPtr r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [StructLayout(LayoutKind.Sequential)] public struct R { public int l,t,r,b; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  public static List<IntPtr> Wins(int pid, string cls, string title){ var o=new List<IntPtr>(); EnumWindows((h,l)=>{ int p; GetWindowThreadProcessId(h,out p); if(p==pid && IsWindowVisible(h)){ var c=new StringBuilder(128); GetClassName(h,c,128); var t=new StringBuilder(64); GetWindowText(h,t,64); if(c.ToString()==cls && (title==null || t.ToString()==title)) o.Add(h);} return true;},IntPtr.Zero); return o; }
  public static long Ping(IntPtr h){ var sw=Stopwatch.StartNew(); IntPtr r; IntPtr ok=SendMessageTimeout(h,0,IntPtr.Zero,IntPtr.Zero,2,3000,out r); sw.Stop(); return ok==IntPtr.Zero ? -1 : sw.ElapsedMilliseconds; }
}
'@
[void][H]::SetProcessDPIAware()
$ls = Get-Process litestep; $lsPid = $ls.Id
$tasks = [H]::Wins($lsPid, 'LSTaskBarDrawable', 'MTasks')[0]
$before = @([H]::Wins($lsPid, 'LSTaskBarDrawable', 'MinimizedShelf'))
Remove-Item "$env:TEMP\ls-hung-window.log" -ErrorAction SilentlyContinue
$hp = Start-Process powershell -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$s\hung-window.ps1`" -HangAfterMs 5000 -HangMs 45000" -PassThru -WindowStyle Hidden
try {
  $target = [IntPtr]::Zero
  foreach ($i in 1..30) {
    Start-Sleep -Milliseconds 500
    $line = Get-Content "$env:TEMP\ls-hung-window.log" -ErrorAction SilentlyContinue | Where-Object { $_ -match '^shown handle (\d+)' } | Select-Object -First 1
    if ($line) { $target = [IntPtr][long]($line -replace '\D', ''); break }
  }
  "test window: $target, exists: $([H]::IsWindow($target)), minimized: $([H]::IsIconic($target))"
  if (-not [H]::IsWindow($target)) { return }
  Start-Sleep -Seconds 2
  $new = @([H]::Wins($lsPid, 'LSTaskBarDrawable', 'MinimizedShelf') | Where-Object { $before -notcontains $_ })
  "new thumbnails: $($new.Count)"
  if ($new.Count -ne 1) { 'cannot tell which thumbnail is the test window: stopping'; return }
  Start-Sleep -Seconds 10
  "hung: $([H]::IsHungAppWindow($target)); shell answers: $([H]::Ping($tasks)) ms"
  if (-not [H]::IsHungAppWindow($target)) { 'the test window is not hung: stopping'; return }
  $r = New-Object H+R; [void][H]::GetWindowRect($new[0], [ref]$r); $cx = [int](($r.l + $r.r)/2)
  '--- click on the thumbnail of the hung window ---'
  [void][H]::PostMessage($new[0], 0x0201, [IntPtr]1, [IntPtr](20*65536+20)); Start-Sleep -Milliseconds 500
  "shell answers after: $([H]::Ping($tasks)) ms"
  '--- left click on its task button ---'
  [void][H]::PostMessage($tasks, 0x0202, [IntPtr]::Zero, [IntPtr](20*65536+$cx)); Start-Sleep -Milliseconds 500
  "shell answers after: $([H]::Ping($tasks)) ms"
  '--- right click on its task button (system menu) ---'
  [void][H]::PostMessage($tasks, 0x0205, [IntPtr]::Zero, [IntPtr](20*65536+$cx)); Start-Sleep -Milliseconds 900
  "menu shown: $([H]::Wins($lsPid, '#32768', $null).Count -gt 0); shell answers: $([H]::Ping($tasks)) ms"
  [void][H]::PostMessage($tasks, 0x001F, [IntPtr]::Zero, [IntPtr]::Zero); Start-Sleep -Milliseconds 500
  "shell answers after closing the menu: $([H]::Ping($tasks)) ms; still hung: $([H]::IsHungAppWindow($target))"
} finally {
  if (-not $hp.HasExited) { Stop-Process -Id $hp.Id -Force }
  Start-Sleep -Seconds 2
  $ls.Refresh(); "litestep alive: $(-not $ls.HasExited); answers: $([H]::Ping($tasks)) ms"
}
