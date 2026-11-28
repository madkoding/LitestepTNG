param([int]$HangAfterMs = 6000, [int]$HangMs = 40000, [string]$Title = 'LSHungTest')
# A test window that stops answering: shown minimized, then its UI thread sleeps.
$log = Join-Path $env:TEMP 'ls-hung-window.log'
try {
  Add-Type -AssemblyName System.Windows.Forms
  Add-Type 'using System; using System.Runtime.InteropServices; public static class SW { [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c); }'
  'types ok' | Out-File $log
  $f = New-Object System.Windows.Forms.Form
  $f.Text = $Title; $f.StartPosition = 'Manual'; $f.Left = 700; $f.Top = 500; $f.Width = 420; $f.Height = 260
  $f.Show()
  # The first ShowWindow of a process started hidden is overridden by its start-up info.
  [void][SW]::ShowWindow($f.Handle, 1)
  [void][SW]::ShowWindow($f.Handle, 2)
  "shown handle $($f.Handle)" | Out-File $log -Append
  $t = New-Object System.Windows.Forms.Timer; $t.Interval = $HangAfterMs
  $t.Add_Tick({ $t.Stop(); 'hanging' | Out-File $log -Append; [System.Threading.Thread]::Sleep($HangMs); $f.Close() })
  $t.Start(); [System.Windows.Forms.Application]::Run($f)
} catch { $_ | Out-String | Out-File $log -Append }
