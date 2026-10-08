param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$ImagePath
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class VulkanVisualWindow {
    public delegate bool Visitor(IntPtr window, IntPtr parameter);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool EnumWindows(Visitor visitor, IntPtr parameter);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr window, StringBuilder title, int count);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr window, ref Point point);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr window, IntPtr insertAfter, int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);
    public static IntPtr Find(int process) {
        IntPtr result = IntPtr.Zero;
        EnumWindows((window, ignored) => {
            uint owner;
            GetWindowThreadProcessId(window, out owner);
            var title = new StringBuilder(1024);
            GetWindowText(window, title, title.Capacity);
            if (owner == process && title.ToString().StartsWith("FPS Starter -") && IsWindowVisible(window)) {
                result = window;
                return false;
            }
            return true;
        }, IntPtr.Zero);
        return result;
    }
}
'@
$image = [IO.Path]::GetFullPath($ImagePath)
if (-not [IO.Directory]::Exists([IO.Path]::GetDirectoryName($image))) {
    throw 'Screenshot parent directory must already exist.'
}
if ([IO.File]::Exists($image) -or [IO.File]::Exists("$image.log")) {
    throw 'Choose a new screenshot path; existing files are never overwritten.'
}
$process = Start-Process -FilePath ([IO.Path]::GetFullPath($Executable)) -ArgumentList @(
    '--require-validation', '--log-file', "`"$image.log`""
) -PassThru
$window = [IntPtr]::Zero
$bitmap = $null
$graphics = $null
try {
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    while ([DateTime]::UtcNow -lt $deadline -and -not $process.HasExited) {
        $window = [VulkanVisualWindow]::Find($process.Id)
        if ($window -ne [IntPtr]::Zero) { break }
        Start-Sleep -Milliseconds 50
        $process.Refresh()
    }
    if ($window -eq [IntPtr]::Zero) { throw 'No visible Vulkan test window was created.' }
    # Briefly uncover this script-owned test window without requesting keyboard focus.
    if (-not [VulkanVisualWindow]::SetWindowPos($window, [IntPtr](-1), 0, 0, 0, 0, 0x13)) {
        throw 'Could not uncover the visual-test window.'
    }
    Start-Sleep -Seconds 2
    if ($process.HasExited) { throw 'Renderer exited before visual capture.' }
    $rect = New-Object VulkanVisualWindow+Rect
    $origin = New-Object VulkanVisualWindow+Point
    if (-not [VulkanVisualWindow]::GetClientRect($window, [ref]$rect) -or
        -not [VulkanVisualWindow]::ClientToScreen($window, [ref]$origin)) {
        throw 'Could not obtain client screenshot bounds.'
    }
    $width = $rect.Right - $rect.Left
    $height = $rect.Bottom - $rect.Top
    $bitmap = New-Object Drawing.Bitmap($width, $height)
    $graphics = [Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
    $bitmap.Save($image, [Drawing.Imaging.ImageFormat]::Png)
    # The orange target row occupies the central view, with enough distinct pixels to prove the
    # project-backed target material is rendered after the scene/material redesign.
    $orangePixels = 0
    for ($y = [int]($height * 0.20); $y -le [int]($height * 0.72); $y += 2) {
        for ($x = [int]($width * 0.35); $x -le [int]($width * 0.65); $x += 2) {
            $pixel = $bitmap.GetPixel($x, $y)
            if ($pixel.R -gt ($pixel.G * 1.18) -and $pixel.R -gt ($pixel.B * 1.8) -and
                $pixel.R -gt 90 -and $pixel.G -gt 35) { $orangePixels++ }
        }
    }
    if ($orangePixels -lt 40) { throw "Expected the authored orange target row; found $orangePixels orange samples." }
    $floor = $bitmap.GetPixel([int]($width / 2), $height - 30)
    if ([Math]::Abs($floor.R - $floor.G) -gt 45 -or
        [Math]::Abs($floor.G - $floor.B) -gt 45 -or $floor.R -lt 65) {
        throw "Expected the light-grey grid floor; RGB=$($floor.R),$($floor.G),$($floor.B)."
    }
    $sky = $bitmap.GetPixel(10, 10)
    if ($sky.B -le $sky.G -or $sky.G -le $sky.R) { throw 'Expected blue scene background.' }
    Write-Output "Captured $width x $height project-backed showcase: orange target samples=$orangePixels; floor RGB=$($floor.R),$($floor.G),$($floor.B); $image"
} finally {
    if ($graphics) { $graphics.Dispose() }
    if ($bitmap) { $bitmap.Dispose() }
    if (-not $process.HasExited) {
        if ($window -ne [IntPtr]::Zero) {
            [void][VulkanVisualWindow]::PostMessage($window, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
        }
        if (-not $process.WaitForExit(5000)) { $process.Kill(); $process.WaitForExit() }
    }
}
if ($process.ExitCode -ne 0) { throw "Renderer exited with code $($process.ExitCode)." }
$log = Get-Content -LiteralPath "$image.log" -Raw -Encoding UTF8
if ($log -notmatch 'event=synchronization-validation-enabled' -or
    $log -notmatch 'event=texture-imported asset=third-party/kenney-prototype-textures/Light/texture_02\.png width=1024 height=1024' -or
    $log -notmatch 'event=texture-imported asset=third-party/kenney-prototype-textures/Orange/texture_02\.png width=1024 height=1024' -or
    $log -notmatch 'event=shutdown presented=[1-9][0-9]* validation-errors=0 validation-warnings=0' -or
    $log -match 'level=error') {
    throw 'Visual scenario did not complete with clean synchronization validation.'
}
Write-Output 'Visual scene/texture/depth and shutdown validation passed.'
