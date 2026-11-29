# Checks the outline nTiling draws around the active window (TilingBorder true): shows a plain
# window, makes it the active one, and looks at the pixels just outside its four edges.
#
# Before running it, turn the outline on and load the module, for example in personal.rc:
#     TilingBorder true
#     TilingBorderColor #FFFF0000
#     TilingBorderWidth 3
# then `litestep.exe !Recycle` and `litestep.exe "!ReloadModule <run folder>\Tiling.dll"`
# (or a theme that loads Tiling.dll). -Color is the colour to look for, as R,G,B.
#
# It takes the keyboard for about two seconds and gives it back to the window that had it.
# So it only runs when nobody has touched the keyboard or the mouse for -IdleSeconds,
# waiting up to -WaitSeconds for that. Exit code: 0 = the outline is there, 1 = it is not,
# 2 = the machine was never idle (nothing was done).
param([int]$IdleSeconds = 20, [int]$WaitSeconds = 300, [string]$Color = '255,0,0')
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class B {
  public struct RECT { public int L, T, R, B; }
  [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int a, out RECT r, int s);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [StructLayout(LayoutKind.Sequential)] public struct LII { public uint cbSize; public uint dwTime; }
  [DllImport("user32.dll")] static extern bool GetLastInputInfo(ref LII l);
  public static double IdleSeconds() { var l = new LII(); l.cbSize = 8; GetLastInputInfo(ref l); return unchecked((uint)Environment.TickCount - l.dwTime) / 1000.0; }
  public static int[] Visible(IntPtr h) { RECT r; DwmGetWindowAttribute(h, 9, out r, 16); return new int[] { r.L, r.T, r.R, r.B }; }
}
'@
function Get-Pixel([int]$x, [int]$y) {
    $b = New-Object System.Drawing.Bitmap 1, 1
    $g = [System.Drawing.Graphics]::FromImage($b)
    $g.CopyFromScreen($x, $y, 0, 0, $b.Size)
    $c = $b.GetPixel(0, 0); $g.Dispose(); $b.Dispose()
    '{0},{1},{2}' -f $c.R, $c.G, $c.B
}

$sw = [Diagnostics.Stopwatch]::StartNew()
while ([B]::IdleSeconds() -lt $IdleSeconds) {
    if ($sw.Elapsed.TotalSeconds -gt $WaitSeconds) { "The machine was in use for the whole wait ($WaitSeconds s): nothing done."; exit 2 }
    Start-Sleep -Milliseconds 500
}

$before = [B]::GetForegroundWindow()
$form = New-Object System.Windows.Forms.Form
$form.Text = 'LSBorderTest'
$form.StartPosition = 'Manual'
$form.Location = New-Object System.Drawing.Point 500, 300
$form.Size = New-Object System.Drawing.Size 640, 400
$form.Show()
[void][B]::SetForegroundWindow($form.Handle)
$until = [Diagnostics.Stopwatch]::StartNew()
while ($until.ElapsedMilliseconds -lt 1500) { [System.Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 30 }

$active = [B]::GetForegroundWindow() -eq $form.Handle
$r = [B]::Visible($form.Handle)
$mx = [int](($r[0] + $r[2]) / 2); $my = [int](($r[1] + $r[3]) / 2)
$edges = [ordered]@{
    left   = Get-Pixel ($r[0] - 2) $my
    right  = Get-Pixel ($r[2] + 1) $my
    top    = Get-Pixel $mx ($r[1] - 2)
    bottom = Get-Pixel $mx ($r[3] + 1)
}
$form.Close()
if ($before -ne [IntPtr]::Zero) { [void][B]::SetForegroundWindow($before) }

"test window was the active one: $active; its visible rectangle: $($r -join ',')"
$failed = 0
foreach ($edge in $edges.Keys) {
    $ok = $edges[$edge] -eq $Color
    if (-not $ok) { $failed++ }
    '{0}  {1,-6} outside pixel {2} (expected {3})' -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $edge, $edges[$edge], $Color
}
if (-not $active) { 'The test window did not become the active one: the result says nothing.'; exit 1 }
exit [Math]::Min($failed, 1)
