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
            if (owner == process && title.ToString().StartsWith("FPS Engine - Vulkan") && IsWindowVisible(window)) {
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
    $center = $bitmap.GetPixel([int]($width / 2), [int]($height / 2))
    # The orange near cube is submitted before the blue far cube at the same screen location.
    # Orange at center proves depth wins over the deliberately reversed draw order.
    if ($center.R -le $center.G -or $center.G -le $center.B -or $center.R -lt 100) {
        throw "Expected orange near cube to occlude the later blue cube; center RGB=$($center.R),$($center.G),$($center.B)."
    }
    # This patch lies on the near cube's flat front face, with constant tint/light.
    # Two distinct brightness levels there prove sampled texture, not just colored geometry.
    $minRed = 255
    $maxRed = 0
    # Sample below the HUD crosshair band but still on the near cube's flat front face.
    for ($y = [int]($height * 0.60); $y -le [int]($height * 0.66); $y += 3) {
        for ($x = [int]($width * 0.475); $x -le [int]($width * 0.525); $x += 3) {
            $pixel = $bitmap.GetPixel($x, $y)
            if ($pixel.R -le $pixel.G -or $pixel.G -le $pixel.B) {
                throw 'Expected texture samples to stay on the orange front face.'
            }
            $minRed = [Math]::Min($minRed, $pixel.R)
            $maxRed = [Math]::Max($maxRed, $pixel.R)
        }
    }
    if (($maxRed - $minRed) -lt 25) { throw 'Checker texture is not visibly modulating the flat face.' }
    $floor = $bitmap.GetPixel([int]($width / 2), $height - 30)
    if ($floor.G -le $floor.R -or $floor.G -le $floor.B) { throw 'Green test floor is not visible.' }
    $sky = $bitmap.GetPixel(10, 10)
    if ($sky.B -le $sky.G -or $sky.G -le $sky.R) { throw 'Expected blue scene background.' }
    Write-Output "Captured $width x $height textured depth-tested scene: center RGB=$($center.R),$($center.G),$($center.B); texture red range=$minRed..$maxRed; $image"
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
    $log -notmatch 'event=texture-uploaded asset=checker.bmp width=32 height=32 bytes=4096 materials=1' -or
    $log -notmatch 'event=shutdown presented=[1-9][0-9]* validation-errors=0 validation-warnings=0' -or
    $log -match 'level=error') {
    throw 'Visual scenario did not complete with clean synchronization validation.'
}
Write-Output 'Visual scene/texture/depth and shutdown validation passed.'
