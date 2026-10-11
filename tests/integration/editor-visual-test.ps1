param(
    [Parameter(Mandatory = $true)][string]$Executable,
    [Parameter(Mandatory = $true)][string]$ImagePath,
    [switch]$ExerciseViewport,
    [switch]$ExerciseEditorTools,
    [switch]$ExercisePlayTuning,
    [switch]$ExerciseHierarchy,
    [switch]$ExerciseAssetBrowser,
    [switch]$ExerciseUnsavedChanges,
    [switch]$ExerciseInspectorHistory,
    [switch]$ExerciseProjectWorkflow,
    [switch]$ExerciseLayout,
    [switch]$ExerciseBlueprintWorkflow,
    [switch]$ExerciseStarterProject,
    [switch]$ExerciseShowcase,
    [switch]$ExerciseNavigation
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms
Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class EditorWindow {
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
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, int dx, int dy, uint data, UIntPtr extra);
    [DllImport("user32.dll")] public static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
    public static IntPtr Find(int process) {
        IntPtr result = IntPtr.Zero;
        EnumWindows((window, ignored) => {
            uint owner; GetWindowThreadProcessId(window, out owner);
            var title = new StringBuilder(1024); GetWindowText(window, title, title.Capacity);
            if (owner == process && title.ToString().StartsWith("FPS Engine - Editor") && IsWindowVisible(window)) {
                result = window; return false;
            }
            return true;
        }, IntPtr.Zero);
        return result;
    }
    public static IntPtr FindSandbox(int process) {
        IntPtr result = IntPtr.Zero;
        EnumWindows((window, ignored) => {
            uint owner; GetWindowThreadProcessId(window, out owner);
            var title = new StringBuilder(1024); GetWindowText(window, title, title.Capacity);
            if (owner == process && title.ToString().StartsWith("FPS Starter") && IsWindowVisible(window)) {
                result = window; return false;
            }
            return true;
        }, IntPtr.Zero);
        return result;
    }
}
'@

$image = [IO.Path]::GetFullPath($ImagePath)
if (-not [IO.Directory]::Exists([IO.Path]::GetDirectoryName($image))) { throw 'Screenshot parent directory must exist.' }
if ([IO.File]::Exists($image) -and -not $ExerciseShowcase) { throw 'Choose a new screenshot path.' }
$fixture = $null
$savedPrefs = $env:FPS_ENGINE_TEST_PREFS
$savedScene = $env:FPS_ENGINE_TEST_SCENE
$savedProject = $env:FPS_ENGINE_TEST_PROJECT
$savedBlueprint = $env:FPS_ENGINE_TEST_BLUEPRINT
$runAssetBrowser = $ExerciseAssetBrowser
$runSceneInteraction = $ExerciseViewport -or $ExerciseEditorTools -or $ExercisePlayTuning -or
                      $ExerciseHierarchy -or $ExerciseUnsavedChanges -or $ExerciseInspectorHistory

if ($runAssetBrowser -or $ExerciseViewport -or $ExerciseUnsavedChanges -or
    $ExerciseInspectorHistory -or $ExerciseEditorTools -or $ExercisePlayTuning -or
    $ExerciseHierarchy -or $ExerciseProjectWorkflow -or $ExerciseLayout -or
    $ExerciseBlueprintWorkflow -or $ExerciseStarterProject -or $ExerciseShowcase -or
    $ExerciseNavigation) {
    $fixture = "$image.fixture"
    if (Test-Path $fixture) { throw 'Choose a new fixture path.' }
    $source = [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Executable))
    $null = New-Item -ItemType Directory -Path $fixture
    Copy-Item ([IO.Path]::GetFullPath($Executable)) "$fixture/fps_editor.exe"
    Copy-Item "$source/assets" "$fixture/assets" -Recurse
    Copy-Item "$source/shaders" "$fixture/shaders" -Recurse
    if ($ExerciseStarterProject -or $ExerciseShowcase -or $ExerciseNavigation) {
        Copy-Item "$source/starter-project" "$fixture/starter-project" -Recurse
        $env:FPS_ENGINE_TEST_PROJECT = "$fixture/starter-project/starter.fpsproj"
    }
    if ($ExerciseNavigation -or $ExerciseShowcase) {
        Copy-Item "$source/fps_sandbox.exe" "$fixture/fps_sandbox.exe"
    }
    $Executable = "$fixture/fps_editor.exe"

    if ($ExerciseUnsavedChanges) {
        $scenePath = "$fixture/unsaved-scene.fps"
        Set-Content $scenePath @'
fps-scene 6
entity 1 keep
transform 0 1 0 1 1 1 0 0 0
mesh 1 0.8 0.8 0.8 1 1 0
collider 1 0 1 1 0
parent 0
asset ""
texture ""
end
'@ -Encoding ASCII
        $env:FPS_ENGINE_TEST_SCENE = $scenePath
    }
    if ($ExerciseInspectorHistory) {
        $env:FPS_ENGINE_TEST_SCENE = "$fixture/inspector-scene.fps"
    }
    if ($ExerciseViewport) {
        $env:FPS_ENGINE_TEST_SCENE = "$fixture/viewport-scene.fps"
    }
    if ($ExercisePlayTuning) {
        Set-Content "$fixture/assets/player.cfg" 'version=99' -Encoding ASCII
        Remove-Item "$fixture/assets/test-rifle.fpsobj"
    }
    if ($ExerciseAssetBrowser -or $ExerciseHierarchy -or $ExerciseEditorTools) {
        $env:FPS_ENGINE_TEST_SCENE = "$fixture/editor-scene.fps"
    }
    if ($ExerciseAssetBrowser) {
        $env:FPS_ENGINE_TEST_SCENE = "$fixture/asset-scene.fps"
    }
    if ($ExerciseAssetBrowser) {
        $env:FPS_ENGINE_TEST_SCENE = "$fixture/asset-scene.fps"
        Set-Content "$fixture/assets/broken.bmp" 'invalid image' -Encoding ASCII
        Set-Content "$fixture/assets/unsupported.fbx" 'unsupported format' -Encoding ASCII
        $null = New-Item -ItemType Directory -Path "$fixture/assets/textures"
        $sample = New-Object Drawing.Bitmap(16, 16)
        for ($y = 0; $y -lt 16; $y++) {
            for ($x = 0; $x -lt 16; $x++) {
                if (($x + $y) % 2) { $sample.SetPixel($x, $y, [Drawing.Color]::Magenta) }
                else { $sample.SetPixel($x, $y, [Drawing.Color]::Lime) }
            }
        }
        $sample.Save("$fixture/assets/textures/sample.png", [Drawing.Imaging.ImageFormat]::Png)
        $sample.Save("$fixture/assets/textures/sample.jpg", [Drawing.Imaging.ImageFormat]::Jpeg)
        $sample.Dispose()

        $sourceRoot = "$fixture/linked-source"
        $null = New-Item -ItemType Directory -Path $sourceRoot
        Copy-Item "$fixture/assets/checker.bmp" "$sourceRoot/source.bmp"
        Copy-Item "$fixture/assets/textures/sample.png" "$sourceRoot/sample.png"
        Copy-Item "$fixture/assets/textures/sample.jpg" "$sourceRoot/sample.jpg"
        $stream = [IO.File]::Open("$sourceRoot/triangle.bin", [IO.FileMode]::CreateNew)
        $writer = New-Object IO.BinaryWriter($stream)
        foreach ($value in @(-1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0,
                             0.0, 0.0, 1.0, 0.0, .5, 1.0)) { $writer.Write([single]$value) }
        foreach ($value in @(0, 1, 2)) { $writer.Write([UInt16]$value) }
        $writer.Dispose()
        Set-Content "$sourceRoot/triangle.gltf" @'
{"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":2}]}],"buffers":[{"uri":"triangle.bin","byteLength":66}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":24},{"buffer":0,"byteOffset":60,"byteLength":6}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[-1,0,0],"max":[1,1,0]},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC2"},{"bufferView":2,"componentType":5123,"count":3,"type":"SCALAR"}]}
'@ -Encoding ASCII
        $prefs = "$fixture/preferences"
        $null = New-Item -ItemType Directory -Path $prefs
        $linkedRoot = ([IO.Path]::GetFullPath($sourceRoot) -replace '\\', '/')
        Set-Content "$prefs/source-folders.txt" ('"' + $linkedRoot + '"') -Encoding ASCII
        $env:FPS_ENGINE_TEST_PREFS = $prefs
    }
    if ($ExerciseProjectWorkflow) {
        $projectRoot = "$fixture/project"
        $newProjectRoot = "$fixture/new-project"
        $null = New-Item -ItemType Directory -Path "$projectRoot/assets" -Force
        $null = New-Item -ItemType Directory -Path "$projectRoot/scenes" -Force
        $null = New-Item -ItemType Directory -Path $newProjectRoot -Force
        Set-Content "$projectRoot/TestProject.fpsproj" @'
fps-project 1
assets "assets"
scene "scenes/main.fps"
'@ -Encoding ASCII
        Set-Content "$projectRoot/scenes/main.fps" @'
fps-scene 6
entity 1 project_actor
transform 0 1 0 1 1 1 0 0 0
mesh 1 0.8 0.8 0.8 1 1 0
collider 1 0 1 1 0
parent 0
asset ""
texture ""
end
'@ -Encoding ASCII
        $env:FPS_ENGINE_TEST_PROJECT = "$projectRoot/TestProject.fpsproj"
    }
    if ($ExerciseLayout) {
        $prefs = "$fixture/layout-preferences"
        $null = New-Item -ItemType Directory -Path $prefs
        $env:FPS_ENGINE_TEST_PREFS = $prefs
    }
    if ($ExerciseBlueprintWorkflow) {
        Set-Content "$fixture/assets/editor-workflow.fpsobj" @'
fps-game-object 1
name "Editor Workflow Rifle"
component weapon
id "editor-rifle"
name "Editor Workflow Rifle"
fire-mode 0
damage 30
fire-interval 0.1
magazine 24
reserve 72
reload-seconds 1.5
range 120
endcomponent
'@ -Encoding ASCII
        $env:FPS_ENGINE_TEST_BLUEPRINT = 'editor-workflow.fpsobj'
        $env:FPS_ENGINE_TEST_SCENE = "$fixture/blueprint-scene.fps"
    }
    if ($env:FPS_ENGINE_TEST_PREFS -eq $savedPrefs) {
        # Never inherit the developer's saved layout: coordinates assume default panel sizes.
        $prefs = "$fixture/default-preferences"
        $null = New-Item -ItemType Directory -Path $prefs
        $env:FPS_ENGINE_TEST_PREFS = $prefs
    }
    # ADR 0060: asset editors default to genuine OS windows, which these scripted clicks inside
    # the main window cannot reach. Pin the in-window host modes so the workflows keep driving
    # the main window; the separate-window path is covered by the GPU test and manual checks.
    Set-Content "$($env:FPS_ENGINE_TEST_PREFS)/blueprint-host.cfg" "fps-blueprint-host 1`nwindow 0.45 0 0 0 0`n" -Encoding ASCII
    Set-Content "$($env:FPS_ENGINE_TEST_PREFS)/asset-windows.cfg" "fps-asset-windows 1`nmode docked`n" -Encoding ASCII
}

$process = Start-Process -FilePath ([IO.Path]::GetFullPath($Executable)) -PassThru `
    -RedirectStandardOutput "$image.stdout.log" -RedirectStandardError "$image.stderr.log"
$sandbox = $null
$sandboxBitmap = $null
$sandboxGraphics = $null
$null = $process.Handle
$window = [IntPtr]::Zero
$bitmap = $null
$graphics = $null
$origin = New-Object EditorWindow+Point
$savedPointer = New-Object EditorWindow+Point
[void][EditorWindow]::GetCursorPos([ref]$savedPointer)

function Activate-Editor {
    [void][EditorWindow]::SetForegroundWindow($window)
    Start-Sleep -Milliseconds 250
    if ([EditorWindow]::GetForegroundWindow() -ne $window) {
        [void][EditorWindow]::SetCursorPos($origin.X + 400, $origin.Y + 20) # empty toolbar span
        [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 300
    }
    if ([EditorWindow]::GetForegroundWindow() -ne $window) { throw 'Editor lost foreground focus.' }
}
function Translate-EditorPoint([int]$x, [int]$y) {
    if ($ExerciseNavigation -and $y -eq 60) {
        return [Drawing.Point]::new($x, $y)
    }
    if ($y -eq 60) {
        if ($x -le 100) { return [Drawing.Point]::new(606, 20) }       # centered Play
        if ($x -le 250) { return [Drawing.Point]::new(176, 20) }       # Add Actor
        if ($x -le 350) { return [Drawing.Point]::new(22, 20) }        # Save
        if ($x -le 500) { return [Drawing.Point]::new(56, 20) }        # Reload Scene
        if ($x -ge 700) { return [Drawing.Point]::new(50, 678) }       # bottom Content tab
    }
    if ($y -eq 115) {
        if ($x -lt 700) { return [Drawing.Point]::new(99, 20) }        # Undo
        return [Drawing.Point]::new(133, 20)                           # Redo
    }
    if ($ExerciseHierarchy -and $x -eq 990 -and $y -eq 190) { return [Drawing.Point]::new(1030, 171) }
    if ($ExerciseHierarchy -and $x -eq 1178 -and $y -eq 554) { return [Drawing.Point]::new(1150, 445) }
    if ($ExerciseHierarchy -and $x -eq 1000 -and $y -eq 401) { return [Drawing.Point]::new(1150, 511) }
    if ($ExerciseInspectorHistory -and $y -eq 642 -and $x -ge 960 -and $x -le 1040) {
        return [Drawing.Point]::new($x + 132, 517)
    }
    if ($ExerciseInspectorHistory -and $x -eq 975 -and $y -eq 663) { return [Drawing.Point]::new(1100, 641) }
    if ($ExerciseUnsavedChanges -and $x -ge 400 -and $x -le 860 -and $y -ge 360 -and $y -le 430) {
        return [Drawing.Point]::new($x, $y)
    }
    if ($ExerciseAssetBrowser -and $x -eq 415 -and $y -eq 415) { return [Drawing.Point]::new(90, 529) }
    if ($ExerciseAssetBrowser -and $x -eq 85 -and $y -eq 570) { return [Drawing.Point]::new(80, 638) }
    if ($ExerciseAssetBrowser -and $x -eq 756 -and $y -eq 530) { return [Drawing.Point]::new(713, 600) }
    if ($ExerciseAssetBrowser -and $x -eq 276 -and $y -eq 530) { return [Drawing.Point]::new(265, 600) }
    if ($runSceneInteraction -and $x -lt 920 -and $y -ge 130 -and $y -le 594) {
        $mappedX = [int][Math]::Round(44 + $x / 920.0 * 897)
        $mappedY = [int][Math]::Round(74 + ($y - 130) / 464.0 * 588)
        return [Drawing.Point]::new($mappedX, $mappedY)
    }
    return [Drawing.Point]::new($x, $y)
}
function Move-Pointer([int]$x, [int]$y) {
    $point = Translate-EditorPoint $x $y
    $x = $point.X; $y = $point.Y
    Activate-Editor
    $freshOrigin = New-Object EditorWindow+Point
    [void][EditorWindow]::ClientToScreen($window, [ref]$freshOrigin)
    [void][EditorWindow]::SetCursorPos($freshOrigin.X + $x, $freshOrigin.Y + $y)
    Start-Sleep -Milliseconds 250
    $actual = New-Object EditorWindow+Point
    [void][EditorWindow]::GetCursorPos([ref]$actual)
    if ([Math]::Abs($actual.X - $freshOrigin.X - $x) -gt 2 -or
        [Math]::Abs($actual.Y - $freshOrigin.Y - $y) -gt 2) { throw 'Pointer moved during native test.' }
}
function Click-At([int]$x, [int]$y) {
    Move-Pointer $x $y
    [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 200
    [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 300
}
function Tap-Key([byte]$key) {
    [EditorWindow]::keybd_event($key, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 150
    [EditorWindow]::keybd_event($key, 0, 2, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 250
}
function Save-SceneFixture {
    Click-At 315 60
    Start-Sleep -Milliseconds 250
    return Get-Content $env:FPS_ENGINE_TEST_SCENE -Raw
}

try {
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    while ([DateTime]::UtcNow -lt $deadline -and -not $process.HasExited) {
        $window = [EditorWindow]::Find($process.Id)
        if ($window -ne [IntPtr]::Zero) { break }
        Start-Sleep -Milliseconds 50
        $process.Refresh()
    }
    if ($window -eq [IntPtr]::Zero) { throw 'No visible editor window was created.' }
    [void][EditorWindow]::SetWindowPos($window, [IntPtr](-1), 0, 0, 0, 0, 0x13)
    if ($ExerciseLayout) {
        [void][EditorWindow]::SetWindowPos($window, [IntPtr]::Zero, 20, 20, 1040, 800, 0x4)
        Start-Sleep -Milliseconds 700
    }
    Start-Sleep -Seconds 2
    $rect = New-Object EditorWindow+Rect
    if (-not [EditorWindow]::GetClientRect($window, [ref]$rect) -or
        -not [EditorWindow]::ClientToScreen($window, [ref]$origin)) { throw 'Could not obtain editor bounds.' }
    $width = $rect.Right - $rect.Left
    $height = $rect.Bottom - $rect.Top
    $bitmap = New-Object Drawing.Bitmap($width, $height)
    $graphics = [Drawing.Graphics]::FromImage($bitmap)

    if ($ExerciseStarterProject) {
        $log = Get-Content "$image.stdout.log" -Raw
        if ($log -notmatch 'event=project-opened file=[^\r\n]*starter\.fpsproj scene=scenes/starter_arena\.fps') {
            throw 'Editor did not open the project-backed starter arena.'
        }
        $scenePath = "$fixture/starter-project/scenes/starter_arena.fps"
        $baseline = Get-Content $scenePath -Raw
        Click-At 70 60 # Play the authored starter scene.
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=play-started') {
            throw 'Editor Play did not start the project-backed starter scene.'
        }
        Start-Sleep -Seconds 1
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.animated-play.png", [Drawing.Imaging.ImageFormat]::Png)
        Tap-Key 0x78 # F9 pauses both gameplay and transient animation clocks.
        Start-Sleep -Milliseconds 250
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=play-paused') {
            throw 'Editor Pause did not pause the project-backed animation runtime.'
        }
        Tap-Key 0x78 # Resume.
        Start-Sleep -Milliseconds 250
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=play-resumed') {
            throw 'Editor Resume did not restart the project-backed animation runtime.'
        }
        Tap-Key 0x79 # F10 stops Play.
        if ((Get-Content $scenePath -Raw) -cne $baseline) {
            throw 'Editor Play/Stop changed the authored starter scene file.'
        }
        Write-Output 'Starter project animation rendered; Play/Pause/Resume/Stop preserved its authored scene.'
    }

    if ($ExerciseShowcase) {
        $log = Get-Content "$image.stdout.log" -Raw
        if ($log -notmatch 'event=project-opened file=[^\r\n]*starter\.fpsproj scene=scenes/starter_arena\.fps') {
            throw 'Editor did not open the showcase starter scene.'
        }
        $scenePath = "$fixture/starter-project/scenes/starter_arena.fps"
        $baseline = Get-Content $scenePath -Raw
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save($image, [Drawing.Imaging.ImageFormat]::Png)

        Click-At 70 60 # Play the project-backed starter scene.
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=play-started') {
            throw 'Editor Play did not start the showcase starter scene.'
        }
        Start-Sleep -Milliseconds 500
        Tap-Key 0x79 # F10 stops editor Play.
        if ((Get-Content $scenePath -Raw) -cne $baseline) {
            throw 'Editor Play/Stop changed the authored showcase scene.'
        }

        $sandboxImage = Join-Path ([IO.Path]::GetDirectoryName($image)) `
            (([IO.Path]::GetFileNameWithoutExtension($image) -replace '-editor$', '-sandbox-play') + '.png')
        if ($sandboxImage -eq $image) { throw 'ExerciseShowcase ImagePath must end in -editor.png.' }
        $sandbox = Start-Process -FilePath "$fixture/fps_sandbox.exe" -PassThru `
            -RedirectStandardOutput "$image.sandbox.stdout.log" `
            -RedirectStandardError "$image.sandbox.stderr.log"
        $sandboxWindow = [IntPtr]::Zero
        $sandboxDeadline = [DateTime]::UtcNow.AddSeconds(20)
        while ([DateTime]::UtcNow -lt $sandboxDeadline -and -not $sandbox.HasExited) {
            $sandboxWindow = [EditorWindow]::FindSandbox($sandbox.Id)
            if ($sandboxWindow -ne [IntPtr]::Zero) { break }
            Start-Sleep -Milliseconds 50
            $sandbox.Refresh()
        }
        if ($sandboxWindow -eq [IntPtr]::Zero) { throw 'Sandbox did not create a visible showcase window.' }
        [void][EditorWindow]::SetWindowPos($sandboxWindow, [IntPtr](-1), 0, 0, 0, 0, 0x13)
        [void][EditorWindow]::SetForegroundWindow($sandboxWindow)
        Start-Sleep -Milliseconds 500
        [void][EditorWindow]::SetForegroundWindow($sandboxWindow)
        Tap-Key 0x20 # Space starts the player session.
        [EditorWindow]::mouse_event(1, 0, -42, 0, [UIntPtr]::Zero) # Centre the eye on the target row.
        Start-Sleep -Seconds 2
        if ((Get-Content "$image.sandbox.stdout.log" -Raw) -notmatch 'event=started') {
            throw 'Sandbox did not enter the rendered player session.'
        }
        $sandboxRect = New-Object EditorWindow+Rect
        $sandboxOrigin = New-Object EditorWindow+Point
        if (-not [EditorWindow]::GetClientRect($sandboxWindow, [ref]$sandboxRect) -or
            -not [EditorWindow]::ClientToScreen($sandboxWindow, [ref]$sandboxOrigin)) {
            throw 'Could not obtain sandbox screenshot bounds.'
        }
        $sandboxWidth = $sandboxRect.Right - $sandboxRect.Left
        $sandboxHeight = $sandboxRect.Bottom - $sandboxRect.Top
        $sandboxBitmap = New-Object Drawing.Bitmap($sandboxWidth, $sandboxHeight)
        $sandboxGraphics = [Drawing.Graphics]::FromImage($sandboxBitmap)
        $sandboxGraphics.CopyFromScreen($sandboxOrigin.X, $sandboxOrigin.Y, 0, 0, $sandboxBitmap.Size)
        $sandboxBitmap.Save($sandboxImage, [Drawing.Imaging.ImageFormat]::Png)
        Write-Output "Captured starter edit view $image and rendered sandbox Play view $sandboxImage."
    }

    if ($ExerciseNavigation) {
        $scenePath = "$fixture/starter-project/scenes/starter_arena.fps"
        $baseline = Get-Content $scenePath -Raw
        Click-At 724 60 # Bake Nav from the resolved starter scene colliders.
        $navigationPath = "$fixture/starter-project/assets/navigation/scenes/starter_arena.fpsnav"
        if (-not (Test-Path $navigationPath)) { throw 'Bake Nav did not create its versioned resource.' }
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=baked path=navigation/scenes/starter_arena\.fpsnav') {
            throw 'Bake Nav did not report a successful resource reload.'
        }
        Click-At 836 60 # Query and draw the cross-cover starter route.
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=path-preview status=Success points=') {
            throw 'Detour route preview did not return a successful path.'
        }
        Start-Sleep -Milliseconds 300
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save($image, [Drawing.Imaging.ImageFormat]::Png)
        $sandbox = Start-Process -FilePath "$fixture/fps_sandbox.exe" -PassThru `
            -RedirectStandardOutput "$image.sandbox.stdout.log" `
            -RedirectStandardError "$image.sandbox.stderr.log"
        $sandboxWindow = [IntPtr]::Zero
        $sandboxDeadline = [DateTime]::UtcNow.AddSeconds(15)
        while ([DateTime]::UtcNow -lt $sandboxDeadline -and -not $sandbox.HasExited) {
            $sandboxWindow = [EditorWindow]::FindSandbox($sandbox.Id)
            if ($sandboxWindow -ne [IntPtr]::Zero) { break }
            Start-Sleep -Milliseconds 50
            $sandbox.Refresh()
        }
        if ($sandboxWindow -eq [IntPtr]::Zero) { throw 'Sandbox did not create a visible runtime window.' }
        [void][EditorWindow]::SetWindowPos($sandboxWindow, [IntPtr](-1), 0, 0, 0, 0, 0x13)
        [void][EditorWindow]::SetForegroundWindow($sandboxWindow)
        Start-Sleep -Seconds 1
        $sandboxOrigin = New-Object EditorWindow+Point
        $sandboxRect = New-Object EditorWindow+Rect
        if (-not [EditorWindow]::ClientToScreen($sandboxWindow, [ref]$sandboxOrigin) -or
            -not [EditorWindow]::GetClientRect($sandboxWindow, [ref]$sandboxRect)) {
            throw 'Could not capture the sandbox navigation-debug viewport.'
        }
        $graphics.CopyFromScreen($sandboxOrigin.X, $sandboxOrigin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.sandbox.png", [Drawing.Imaging.ImageFormat]::Png)
        $sandboxLog = Get-Content "$image.sandbox.stdout.log" -Raw
        if ($sandboxLog -notmatch 'event=runtime-debug-overlay-enabled resource=nav://navigation/scenes/starter_arena\.fpsnav') {
            throw 'Sandbox did not load the baked navmesh for runtime visualization.'
        }
        if ($sandboxLog -notmatch 'event=runtime-overlay-geometry vertices=([1-9][0-9]*) triangles=([1-9][0-9]*)') {
            throw 'Sandbox did not project any navigation triangles into its runtime viewport.'
        }
        [void][EditorWindow]::PostMessage($sandboxWindow, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
        $sandbox.WaitForExit(5000) | Out-Null
        if (-not $sandbox.HasExited) { Stop-Process -Id $sandbox.Id -Force }
        if ((Get-Content $scenePath -Raw) -cne $baseline) {
            throw 'Baking or previewing navigation changed the authored starter scene.'
        }
        Write-Output 'Starter navigation baked and queried in the editor; runtime nav overlay loaded; authored scene bytes preserved.'
    }

    if ($ExerciseProjectWorkflow) {
        $log = Get-Content "$image.stdout.log" -Raw
        if ($log -notmatch 'event=project-opened file=[^\r\n]*TestProject\.fpsproj scene=scenes/main\.fps') {
            throw 'Project startup did not load the manifest scene.'
        }
        Activate-Editor
        [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x4F, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [EditorWindow]::keybd_event(0x4F, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 800
        [EditorWindow]::keybd_event(0x1B, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 100
        [EditorWindow]::keybd_event(0x1B, 0, 2, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 600
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=file-dialog-canceled purpose=open-project') {
            throw 'Canceling Open Project did not leave the active project intact.'
        }
        function Open-ProjectPicker {
            Activate-Editor
            [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event(0x4F, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 150
            [EditorWindow]::keybd_event(0x4F, 0, 2, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 800
        }
        function Select-ProjectFile {
            [Windows.Forms.Clipboard]::SetText((Split-Path $env:FPS_ENGINE_TEST_PROJECT -Parent))
            [System.Windows.Forms.SendKeys]::SendWait('^l')
            Start-Sleep -Milliseconds 150
            [System.Windows.Forms.SendKeys]::SendWait('^v')
            [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
            Start-Sleep -Milliseconds 500
            [System.Windows.Forms.SendKeys]::SendWait('%n')
            [System.Windows.Forms.SendKeys]::SendWait('^a')
            [System.Windows.Forms.SendKeys]::SendWait('TestProject.fpsproj')
            [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
            Start-Sleep -Milliseconds 800
        }
        function Select-DialogPath([string]$directory, [string]$name) {
            [Windows.Forms.Clipboard]::SetText($directory)
            [System.Windows.Forms.SendKeys]::SendWait('^l')
            Start-Sleep -Milliseconds 150
            [System.Windows.Forms.SendKeys]::SendWait('^v')
            [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
            Start-Sleep -Milliseconds 500
            [System.Windows.Forms.SendKeys]::SendWait('%n')
            [System.Windows.Forms.SendKeys]::SendWait('^a')
            [System.Windows.Forms.SendKeys]::SendWait($name)
            [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
            Start-Sleep -Milliseconds 900
        }
        function Open-ProjectFromMenu {
            Activate-Editor
            [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event(0x4F, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 150
            [EditorWindow]::keybd_event(0x4F, 0, 2, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 700
            Select-DialogPath (Split-Path $env:FPS_ENGINE_TEST_PROJECT -Parent) 'TestProject.fpsproj'
        }
        Open-ProjectPicker
        Select-ProjectFile
        if ([regex]::Matches((Get-Content "$image.stdout.log" -Raw), 'event=project-opened').Count -lt 2) {
            throw 'Choosing a project file did not open that project.'
        }
        # Create Project through its shortcut, then Save As and Open Scene through their actual dialogs.
        Activate-Editor
        foreach ($key in @(0x11, 0x10, 0x4E)) { [EditorWindow]::keybd_event($key, 0, 0, [UIntPtr]::Zero) }
        Start-Sleep -Milliseconds 150
        foreach ($key in @(0x4E, 0x10, 0x11)) { [EditorWindow]::keybd_event($key, 0, 2, [UIntPtr]::Zero) }
        Start-Sleep -Milliseconds 700
        Select-DialogPath $newProjectRoot 'NewProject.fpsproj'
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=project-opened file=[^\r\n]*NewProject\.fpsproj') {
            throw 'Create Project did not create and open the selected project.'
        }
        Activate-Editor
        foreach ($key in @(0x11, 0x10, 0x53)) { [EditorWindow]::keybd_event($key, 0, 0, [UIntPtr]::Zero) }
        Start-Sleep -Milliseconds 150
        foreach ($key in @(0x53, 0x10, 0x11)) { [EditorWindow]::keybd_event($key, 0, 2, [UIntPtr]::Zero) }
        Start-Sleep -Milliseconds 700
        Select-DialogPath "$newProjectRoot/scenes" 'saved-as.fps'
        $newManifest = Get-Content "$newProjectRoot/NewProject.fpsproj" -Raw
        if ($newManifest -notmatch 'scene "scenes/saved-as\.fps"' -or
            -not (Test-Path "$newProjectRoot/scenes/saved-as.fps")) {
            throw 'Successful UI Save As did not update project startup-scene state.'
        }
        Activate-Editor
        foreach ($key in @(0x11, 0x10, 0x4F)) { [EditorWindow]::keybd_event($key, 0, 0, [UIntPtr]::Zero) }
        Start-Sleep -Milliseconds 150
        foreach ($key in @(0x4F, 0x10, 0x11)) { [EditorWindow]::keybd_event($key, 0, 2, [UIntPtr]::Zero) }
        Start-Sleep -Milliseconds 700
        Select-DialogPath "$newProjectRoot/scenes" 'main.fps'
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=scene-loaded actors=13') {
            throw 'Successful Open Scene did not reload the selected scene.'
        }
        $newManifest = Get-Content "$newProjectRoot/NewProject.fpsproj" -Raw
        if ($newManifest -notmatch 'scene "scenes/main\.fps"') {
            throw "Open Scene did not update the project's startup-scene reference."
        }
        # An unsaved project switch must honor Cancel, Discard and Save independently.
        Click-At 195 60
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=actor-created id=14') {
            throw 'Could not dirty the scene before project switching.'
        }
        Open-ProjectFromMenu
        Click-At 730 397 # Cancel
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'unsaved-decision action=cancel') {
            throw 'Cancel did not retain the active project and dirty scene.'
        }
        Open-ProjectFromMenu
        Click-At 610 397 # Discard
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'unsaved-decision action=discard-open-project') {
            throw 'Discard did not switch to the requested project.'
        }
        Click-At 195 60
        Open-ProjectFromMenu
        Click-At 495 397 # Save
        $oldProjectScene = Get-Content "$projectRoot/scenes/main.fps" -Raw
        if ($oldProjectScene -notmatch 'entity 2 box' -or
            (Get-Content "$image.stdout.log" -Raw) -notmatch 'action=save-open-project') {
            throw 'Save did not persist the old project scene before switching.'
        }
        foreach ($entry in @(@{ Key = 0x53; Purpose = 'save-scene-as' },
                             @{ Key = 0x4F; Purpose = 'open-scene' })) {
            Activate-Editor
            [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event(0x10, 0, 0, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event([byte]$entry.Key, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 150
            [EditorWindow]::keybd_event([byte]$entry.Key, 0, 2, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event(0x10, 0, 2, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 650
            [EditorWindow]::keybd_event(0x1B, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 100
            [EditorWindow]::keybd_event(0x1B, 0, 2, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 500
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch
                "event=file-dialog-canceled purpose=$($entry.Purpose)") {
                throw "Canceling $($entry.Purpose) did not preserve the active document."
            }
        }
        Write-Output 'Create/Open Project, UI Save As, Open Scene, dirty-switch Save/Discard/Cancel and chooser cancellation passed.'
    }
    if ($ExerciseBlueprintWorkflow) {
        $log = Get-Content "$image.stdout.log" -Raw
        if ($log -notmatch 'event=blueprint-opened path=editor-workflow\.fpsobj') {
            throw 'Editor did not open the test Game Object Blueprint through its resource workflow.'
        }
        Move-Pointer 1090 612 # Blueprint Inspector > Weapon > Damage
        [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Move-Pointer 1110 612
        [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 350
        Activate-Editor
        [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x10, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x42, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [EditorWindow]::keybd_event(0x42, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x10, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 500
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=blueprint-saved path=editor-workflow\.fpsobj') {
            throw 'Ctrl+Shift+B did not save the active Game Object Blueprint document.'
        }
        $blueprintText = Get-Content "$fixture/assets/editor-workflow.fpsobj" -Raw
        $damage = [regex]::Match($blueprintText, '(?m)^damage ([0-9.]+)$')
        if (-not $damage.Success -or [single]$damage.Groups[1].Value -le 30 -or
            $blueprintText -notmatch 'component weapon') {
            throw "Blueprint Inspector edit/save did not persist the changed weapon damage: $blueprintText"
        }
        Move-Pointer 1090 612
        [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Move-Pointer 1110 612
        [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 300
        Activate-Editor
        [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x10, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x57, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [EditorWindow]::keybd_event(0x57, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x10, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 300
        Click-At 730 397 # Cancel dirty Blueprint close
        Start-Sleep -Milliseconds 250
        if ($process.HasExited) { throw 'Canceling Blueprint close should keep the editor open.' }
        Activate-Editor
        [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x10, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x57, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [EditorWindow]::keybd_event(0x57, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x10, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 300
        Click-At 495 397 # Save before Blueprint close
        Start-Sleep -Milliseconds 350
        Click-At 795 60 # Content Drawer
        Start-Sleep -Milliseconds 500
        Click-At 370 610 # editor-workflow.fpsobj tile
        Start-Sleep -Milliseconds 300
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.blueprint-details.png", [Drawing.Imaging.ImageFormat]::Png)
        Move-Pointer 1120 640
        for ($scroll = 0; $scroll -lt 4; $scroll++) {
            [EditorWindow]::mouse_event(0x0800, 0, 0, [UInt32]::MaxValue - 119, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 100
        }
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.blueprint-actions.png", [Drawing.Imaging.ImageFormat]::Png)
        Click-At 1120 620 # Instantiate in Scene
        Start-Sleep -Milliseconds 350
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch
            'event=blueprint-instantiated path=editor-workflow\.fpsobj entity=14') {
            throw 'Content Drawer did not instantiate a Blueprint-backed Scene entity.'
        }
        Activate-Editor
        [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x53, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [EditorWindow]::keybd_event(0x53, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 350
        $savedBlueprintScene = Get-Content $env:FPS_ENGINE_TEST_SCENE -Raw
        if ($savedBlueprintScene -notmatch 'entity 14 Editor_Workflow_Rifle' -or
            $savedBlueprintScene -notmatch 'gameobject "editor-workflow\.fpsobj"' -or
            $savedBlueprintScene -notmatch 'weapon-overrides 0') {
            throw 'Saving the Scene did not retain its Blueprint reference and inherited state.'
        }
        $blueprintBeforePlay = Get-Content "$fixture/assets/editor-workflow.fpsobj" -Raw
        Click-At 70 60 # Play transport
        Start-Sleep -Milliseconds 500
        Tap-Key 0x79 # F10 stops the runtime copy
        Start-Sleep -Milliseconds 250
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=play-started' -or
            (Get-Content $env:FPS_ENGINE_TEST_SCENE -Raw) -cne $savedBlueprintScene -or
            (Get-Content "$fixture/assets/editor-workflow.fpsobj" -Raw) -cne $blueprintBeforePlay) {
            throw 'Play/Stop changed the authored Scene or Blueprint data.'
        }
        [EditorWindow]::keybd_event(0x11, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x10, 0, 0, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x57, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [EditorWindow]::keybd_event(0x57, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x10, 0, 2, [UIntPtr]::Zero)
        [EditorWindow]::keybd_event(0x11, 0, 2, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 250
        Move-Pointer 1120 450
        for ($scroll = 0; $scroll -lt 6; $scroll++) {
            [EditorWindow]::mouse_event(0x0800, 0, 0, [UInt32]::MaxValue - 119, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 100
        }
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.instance-inspector.png", [Drawing.Imaging.ImageFormat]::Png)
        Move-Pointer 1120 450
        for ($scroll = 0; $scroll -lt 6; $scroll++) {
            [EditorWindow]::mouse_event(0x0800, 0, 0, 120, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 100
        }
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.instance-inherited.png", [Drawing.Imaging.ImageFormat]::Png)
        Move-Pointer 1120 450
        for ($scroll = 0; $scroll -lt 3; $scroll++) {
            [EditorWindow]::mouse_event(0x0800, 0, 0, [UInt32]::MaxValue - 119, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 100
        }
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.instance-overrides.png", [Drawing.Imaging.ImageFormat]::Png)
    }

    if ($ExerciseLayout) {
        $rightWidth = [Math]::Max(240, [Math]::Min(440, $width * .265))
        $rightEdge = [int][Math]::Round($width - $rightWidth - 2)
        $bodyTop = 40
        $dockCollapsedHeight = 32
        $statusHeight = 26
        $rightStackHeight = $height - $statusHeight - $dockCollapsedHeight - $bodyTop
        $outlinerHeight = [int][Math]::Round($rightStackHeight * .34)
        Move-Pointer $rightEdge 360
        [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        Move-Pointer ($rightEdge - 45) 360
        [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 400
        Move-Pointer ($width - 20) ($bodyTop + $outlinerHeight)
        [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        Move-Pointer ($width - 20) ($bodyTop + $outlinerHeight + 32)
        [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Click-At 50 ($height - $statusHeight - 14) # Expand Content Drawer
        Start-Sleep -Milliseconds 250
        $expandedDockDefault = [Math]::Max(150, [Math]::Min($height * .30,
                                             [Math]::Max(160, [Math]::Min(340, $height * .42))))
        $expandedDockTop = $height - $statusHeight - $expandedDockDefault
        Move-Pointer ($width / 2) ($expandedDockTop - 2)
        [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        Move-Pointer ($width / 2) ($expandedDockTop - 42)
        [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 500
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.resized-split-layout.png", [Drawing.Imaging.ImageFormat]::Png)
        $layoutFile = Join-Path $env:FPS_ENGINE_TEST_PREFS 'editor-layout.cfg'
        if (-not (Test-Path $layoutFile)) { throw 'Resizing splitters did not persist editor layout.' }
        $layoutValues = ((Get-Content $layoutFile)[1] -split '\s+')
        if ([double]$layoutValues[0] -lt ($rightWidth + 30) -or
            [double]$layoutValues[1] -lt ($outlinerHeight + 20) -or
            [double]$layoutValues[2] -lt 180 -or [int]$layoutValues[3] -ne 1) {
            throw 'Right column, Outliner and expanded dock splitter values did not persist.'
        }
        $expandedDockTop = [int]($height - $statusHeight - [double]$layoutValues[2])
        Click-At ($width - 20) ($expandedDockTop + 13) # Collapse bottom dock
        if ([int]((Get-Content $layoutFile)[1] -split '\s+')[3] -ne 0) {
            throw 'The bottom dock collapse state was not persisted.'
        }
        Write-Output "Resizable right stack, Outliner, Content dock and preference persistence passed at ${width}x${height}."
    }

    if ($runSceneInteraction) {
        if ($width -ne 1280 -or $height -ne 720) { throw 'Native viewport checks require 1280x720.' }
        Activate-Editor
        if ($ExerciseViewport) {
            Click-At 460 447
            Click-At 315 60
            $baseline = Get-Content $env:FPS_ENGINE_TEST_SCENE -Raw
            Move-Pointer 500 447
            [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 200
            Move-Pointer 560 447
            [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 350
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'transform-committed tool=0') {
                throw 'Viewport gizmo drag did not commit a scene transform.'
            }
            $changed = Save-SceneFixture
            if ($changed -eq $baseline) { throw 'Viewport gizmo did not change serialized scene values.' }
            Move-Pointer 560 447
            [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 150
            Move-Pointer 620 447
            [EditorWindow]::keybd_event(0x1B, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 150
            [EditorWindow]::keybd_event(0x1B, 0, 2, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 300
            if ((Save-SceneFixture) -ne $changed) { throw 'Esc did not cancel the viewport drag.' }
            Write-Output 'Viewport selection, serialized gizmo edit and Esc cancellation passed.'
        }
        if ($ExerciseInspectorHistory) {
            Click-At 460 447
            $baseline = Save-SceneFixture
            function Drag-Location([int]$delta) {
                Move-Pointer 968 642
                [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
                Start-Sleep -Milliseconds 200
                Move-Pointer (968 + $delta) 642
                [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
                Start-Sleep -Milliseconds 400
            }
            Drag-Location 24
            $first = Save-SceneFixture
            Drag-Location 18
            $second = Save-SceneFixture
            if ($first -eq $baseline -or $second -eq $first) { throw 'Inspector transactions did not change serialized scene values.' }
            Click-At 676 115
            if ((Save-SceneFixture) -ne $first) { throw 'Undo did not restore the prior scene snapshot.' }
            Click-At 735 115
            if ((Save-SceneFixture) -ne $second) { throw 'Redo did not restore the edited scene snapshot.' }
            Click-At 676 115
            Click-At 676 115
            if ((Save-SceneFixture) -ne $baseline) { throw 'Undo to saved baseline failed to restore clean scene state.' }
            Click-At 195 60 # create a real editor actor
            $withActor = Save-SceneFixture
            if ($withActor -notmatch 'entity 14 box') { throw 'Add Actor did not create a scene entity.' }
            Move-Pointer 1100 650
            for ($scroll = 0; $scroll -lt 8; $scroll++) {
                [EditorWindow]::mouse_event(0x0800, 0, 0, [UInt32]::MaxValue - 119, [UIntPtr]::Zero)
                Start-Sleep -Milliseconds 150
            }
            $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
            $bitmap.Save("$image.delete-actor-panel.png", [Drawing.Imaging.ImageFormat]::Png)
            Click-At 975 663 # Details > Delete Actor
            $deleted = Save-SceneFixture
            if ($deleted -match 'entity 14 box') { throw 'Delete Actor did not remove the authored entity.' }
            Click-At 676 115
            if ((Save-SceneFixture) -notmatch 'entity 14 box') { throw 'Undo did not restore a deleted actor.' }
            Click-At 735 115
            if ((Save-SceneFixture) -match 'entity 14 box') { throw 'Redo did not restore actor deletion.' }
            Write-Output 'Inspector transactions, baseline restore and Add/Delete Undo/Redo passed.'
        }

        if ($ExercisePlayTuning) {
            Click-At 70 60
            $log = Get-Content "$image.stdout.log" -Raw
            if ($log -notmatch 'event=play-failed detail=[^\r\n]*player configuration failed' -or
                $log -match 'event=play-started') { throw 'Malformed player tuning must reject Play.' }
            Set-Content "$fixture/assets/player.cfg" @'
version=1
speed=2
sprint-speed=6
jump-speed=5
gravity=9.81
sensitivity=0.005
invert-look=1
'@ -Encoding ASCII
            Click-At 70 60
            $log = Get-Content "$image.stdout.log" -Raw
            if ($log -notmatch 'event=play-failed detail=[^\r\n]*game-object' -or
                $log -match 'event=play-started') { throw 'Missing game-object weapon resource must reject Play.' }
            Set-Content "$fixture/assets/test-rifle.fpsobj" @'
fps-game-object 1
name "Preview"
component weapon
id "preview"
name "preview"
fire-mode 0
damage 40
fire-interval 0.2
magazine 7
reserve 21
reload-seconds 0.5
range 100
endcomponent
'@ -Encoding ASCII
            Click-At 70 60
            $log = Get-Content "$image.stdout.log" -Raw
            if ($log -notmatch 'event=play-started speed=2\.000000 weapon=preview damage=40\.000000 magazine=7') {
                throw 'Repaired tuning did not start a configured Play session.'
            }
            Tap-Key 0x79 # F10 stops Play
            (Get-Content "$fixture/assets/test-rifle.fpsobj" -Raw).Replace('magazine 7', 'magazine 9') |
                Set-Content "$fixture/assets/test-rifle.fpsobj" -Encoding ASCII
            Click-At 70 60
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch
                'event=play-started speed=2\.000000 weapon=preview damage=40\.000000 magazine=9') {
                throw 'A later Play session did not reload changed weapon tuning.'
            }
            Tap-Key 0x78 # F9 pauses the live simulation without stopping the session
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=play-paused') {
                throw 'F9 did not pause the active simulation.'
            }
            Tap-Key 0x78
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=play-resumed') {
                throw 'F9 did not resume the paused simulation.'
            }
            Tap-Key 0x79
            Write-Output 'Play tuning rejection/repair/reload and live Pause/Resume/Stop passed.'
        }

        if ($ExerciseHierarchy) {
            Click-At 990 190 # actor #2
            Click-At 1178 554 # Details > Parent combo
            Start-Sleep -Milliseconds 350
            $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
            $bitmap.Save("$image.hierarchy-parent-popup.png", [Drawing.Imaging.ImageFormat]::Png)
            Click-At 1000 401 # box #3 in the parent chooser
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'event=parent-changed entity=2 parent=3') {
                throw 'Details Parent did not attach actor #2 to actor #3.'
            }
            $parented = Save-SceneFixture
            $record = [regex]::Match($parented, '(?ms)^entity 2[^\r\n]*\r?\n.*?^end$').Value
            if ($record -notmatch '(?m)^parent 3$') { throw 'Parent assignment was not serialized.' }
            Click-At 676 115 # Undo parent operation
            $undone = Save-SceneFixture
            $record = [regex]::Match($undone, '(?ms)^entity 2[^\r\n]*\r?\n.*?^end$').Value
            if ($record -notmatch '(?m)^parent 0$') { throw 'Undo did not restore the root parent.' }
            Click-At 735 115 # Redo parent operation
            $redone = Save-SceneFixture
            $record = [regex]::Match($redone, '(?ms)^entity 2[^\r\n]*\r?\n.*?^end$').Value
            if ($record -notmatch '(?m)^parent 3$') { throw 'Redo did not restore the parent assignment.' }
            Click-At 70 60 # Play
            Tap-Key 0x79 # F10 stops
            if ((Save-SceneFixture) -ne $redone) { throw 'Play/Stop changed the authored parent/scene state.' }
            Write-Output 'Hierarchy Parent, serialized Undo/Redo and Play/Stop preservation passed.'
        }

        if ($ExerciseEditorTools) {
            Click-At 460 447
            Move-Pointer 500 300
            for ($attempt = 0; $attempt -lt 5; $attempt++) {
                Tap-Key 0x52 # R selects Scale
                if ((Get-Content "$image.stdout.log" -Raw) -match 'tool-selected tool=2') { break }
            }
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'tool-selected tool=2') {
                throw 'R did not select the Scale tool.'
            }
            $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
            $bitmap.Save("$image.scale-tool.png", [Drawing.Imaging.ImageFormat]::Png)
            Move-Pointer 523 447
            $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
            $bitmap.Save("$image.rotate-hover.png", [Drawing.Imaging.ImageFormat]::Png)
            [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 250
            Move-Pointer 585 447
            [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 350
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'transform-committed tool=2') {
                throw 'Scale gizmo did not commit an editor transform.'
            }
            Move-Pointer 500 300
            for ($attempt = 0; $attempt -lt 5; $attempt++) {
                Tap-Key 0x45 # E selects Rotate
                if ((Get-Content "$image.stdout.log" -Raw) -match 'tool-selected tool=1') { break }
            }
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'tool-selected tool=1') {
                throw 'E did not select the Rotate editor tool.'
            }
            $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
            $bitmap.Save("$image.rotate-tool.png", [Drawing.Imaging.ImageFormat]::Png)
            Move-Pointer 523 447
            [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 250
            Move-Pointer 523 407
            [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 350
            $log = Get-Content "$image.stdout.log" -Raw
            if ($log -notmatch 'transform-committed tool=1 rotation=(?!0\.000000,0\.000000,0\.000000)') {
                throw 'Rotate gizmo did not commit a non-zero actor rotation.'
            }
            Move-Pointer 500 300
            for ($attempt = 0; $attempt -lt 5; $attempt++) {
                Tap-Key 0x57 # W returns to Move
                if ((Get-Content "$image.stdout.log" -Raw) -match 'tool-selected tool=0') { break }
            }
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'tool-selected tool=0') {
                throw 'W did not select the Move editor tool.'
            }
            Move-Pointer 500 300
            [EditorWindow]::mouse_event(8, 0, 0, 0, [UIntPtr]::Zero) # RMB fly
            Start-Sleep -Milliseconds 200
            [EditorWindow]::keybd_event(0x57, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 250
            [EditorWindow]::keybd_event(0x57, 0, 2, [UIntPtr]::Zero)
            [EditorWindow]::mouse_event(16, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 300
            Move-Pointer 500 300
            [EditorWindow]::mouse_event(32, 0, 0, 0, [UIntPtr]::Zero) # MMB pan
            Start-Sleep -Milliseconds 200
            [EditorWindow]::mouse_event(1, 40, 20, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 200
            [EditorWindow]::mouse_event(64, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 300
            Move-Pointer 500 300
            [EditorWindow]::mouse_event(0x800, 0, 0, 120, [UIntPtr]::Zero) # wheel zoom
            Start-Sleep -Milliseconds 250
            Tap-Key 0x46 # F frame
            [EditorWindow]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero) # Alt+LMB orbit
            [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 200
            [EditorWindow]::mouse_event(1, 30, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 200
            [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
            [EditorWindow]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 350
            $log = Get-Content "$image.stdout.log" -Raw
            foreach ($event in @('camera-navigated mode=1', 'camera-navigated mode=2',
                                 'camera-zoomed', 'camera-framed entity=2',
                                 'camera-navigated mode=3')) {
                if (-not $log.Contains($event)) { throw "Editor camera tooling missing $event." }
            }
            Click-At 315 60 # Save test edits so teardown closes without a prompt
            Write-Output 'Scale/Rotate gizmos, fly/pan/zoom/frame/orbit editor tools passed.'
        }

        if ($ExerciseUnsavedChanges) {
            Click-At 430 60 # Load Scene
            Click-At 195 60 # Add Actor
            Click-At 430 60
            Start-Sleep -Milliseconds 300
            Click-At 730 397 # Cancel
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'unsaved-decision action=cancel') {
                throw 'Unsaved Load cancellation was not handled.'
            }
            Click-At 430 60
            Start-Sleep -Milliseconds 250
            Click-At 610 397 # Discard
            if ((Get-Content "$image.stdout.log" -Raw) -notmatch 'unsaved-decision action=discard-load') {
                throw 'Discard did not load the fixture scene.'
            }
            Click-At 195 60
            Click-At 430 60
            Start-Sleep -Milliseconds 250
            Click-At 495 397 # Save
            $saved = Get-Content $env:FPS_ENGINE_TEST_SCENE -Raw
            if ($saved -notmatch 'entity 2 box' -or
                (Get-Content "$image.stdout.log" -Raw) -notmatch 'unsaved-decision action=save-load') {
                throw 'Save-before-Load did not persist the edited scene.'
            }
            Click-At 195 60 # dirty again for native close prompt
            [void][EditorWindow]::PostMessage($window, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
            Start-Sleep -Milliseconds 500
            if ($process.HasExited) { throw 'Dirty close should prompt before exit.' }
            Click-At 730 397 # Cancel exit
            [void][EditorWindow]::PostMessage($window, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
            Start-Sleep -Milliseconds 300
            Click-At 610 397 # Discard exit
            if (-not $process.WaitForExit(5000)) { throw 'Discard exit did not close the editor.' }
            Write-Output 'Unsaved Load Cancel/Discard/Save and Exit Cancel/Discard paths passed.'
        }
    }

    if ($runAssetBrowser) {
        Activate-Editor
        Click-At 795 60 # Content Drawer
        Start-Sleep -Milliseconds 400
        Click-At 415 415 # Validate All
        Start-Sleep -Seconds 2
        $log = Get-Content "$image.stdout.log" -Raw
        foreach ($entry in @('path=textures/sample.png status=Ready',
                             'path=textures/sample.jpg status=Ready',
                             'path=checker.bmp status=Ready detail=Resource image://checker.bmp',
                             'path=broken.bmp status=Failed',
                             'path=unsupported.fbx status=Unsupported')) {
            if (-not $log.Contains($entry)) { throw "Asset browser validation missing: $entry" }
        }
        Click-At 75 584 # project asset source
        Click-At 370 610 # checker.bmp project resource
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.resource-details.png", [Drawing.Imaging.ImageFormat]::Png)
        Move-Pointer 1120 650
        for ($scroll = 0; $scroll -lt 5; $scroll++) {
            [EditorWindow]::mouse_event(0x0800, 0, 0, [UInt32]::MaxValue - 119, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 100
        }
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.resource-details-reload.png", [Drawing.Imaging.ImageFormat]::Png)
        Click-At 1120 622 # Details > Reload Resource
        if ((Get-Content "$image.stdout.log" -Raw) -notmatch
            'event=resource-reloaded id=image://checker\.bmp state=Ready revision=[0-9]+') {
            throw 'Content Drawer Reload Resource did not reload the stable checker identity.'
        }
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.asset-thumbnails.png", [Drawing.Imaging.ImageFormat]::Png)
        Click-At 85 570 # linked-source in the Sources tree
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save("$image.linked-model-tiles.png", [Drawing.Imaging.ImageFormat]::Png)
        Move-Pointer 756 530 # triangle.gltf after sample.jpg/png, source.bmp and triangle.bin
        [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 350
        Move-Pointer 480 260
        [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 700
        $log = Get-Content "$image.stdout.log" -Raw
        if ($log -notmatch 'event=model-dropped source=triangle.gltf asset=imports/model-[0-9a-f]+\.fpsmesh entity=14') {
            throw 'Dragging a linked GLTF did not import/place the model actor.'
        }
        Move-Pointer 276 530 # sample.jpg texture tile
        [EditorWindow]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 350
        Move-Pointer 480 260 # the newly placed actor
        [EditorWindow]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 700
        $log = Get-Content "$image.stdout.log" -Raw
        if ($log -notmatch 'event=texture-imported source=sample.jpg asset=imports/texture-[0-9a-f]+\.jpg entity=14') {
            throw 'Dragging a linked JPEG did not import/assign the material texture.'
        }
        $savedScene = Save-SceneFixture
        if ($savedScene -notmatch 'asset "imports/model-[0-9a-f]+\.fpsmesh"' -or
            $savedScene -notmatch 'texture "imports/texture-[0-9a-f]+\.jpg"') {
            throw 'Model/JPEG drag assignments were not saved as portable scene references.'
        }
        Write-Output 'PNG/JPEG validation, image/model thumbnails, invalid diagnostics, GLTF model drag and JPEG texture drag passed.'
    }

    if (-not $ExerciseNavigation -and -not $ExerciseShowcase) {
        $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $bitmap.Size)
        $bitmap.Save($image, [Drawing.Imaging.ImageFormat]::Png)
    }
    if ($width -lt 800 -or $height -lt 600) { throw 'Editor window size was unexpectedly small.' }
    Write-Output "Captured $width x $height editor window: $image"
} finally {
    if ($graphics) { $graphics.Dispose() }
    if ($bitmap) { $bitmap.Dispose() }
    if ($sandboxGraphics) { $sandboxGraphics.Dispose() }
    if ($sandboxBitmap) { $sandboxBitmap.Dispose() }
    if ($sandbox -and -not $sandbox.HasExited) {
        $sandboxWindow = [EditorWindow]::FindSandbox($sandbox.Id)
        if ($sandboxWindow -ne [IntPtr]::Zero) {
            [void][EditorWindow]::PostMessage($sandboxWindow, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
        }
        if (-not $sandbox.WaitForExit(4000)) { $sandbox.Kill(); $sandbox.WaitForExit() }
    }
    if (-not $process.HasExited) {
        if ($window -ne [IntPtr]::Zero) { [void][EditorWindow]::PostMessage($window, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) }
        if (-not $process.WaitForExit(4000)) { $process.Kill(); $process.WaitForExit() }
    }
    if ($fixture) { Remove-Item $fixture -Recurse -Force }
    $env:FPS_ENGINE_TEST_SCENE = $savedScene
    $env:FPS_ENGINE_TEST_PROJECT = $savedProject
    $env:FPS_ENGINE_TEST_BLUEPRINT = $savedBlueprint
    $env:FPS_ENGINE_TEST_PREFS = $savedPrefs
    if ($runSceneInteraction) { [void][EditorWindow]::SetCursorPos($savedPointer.X, $savedPointer.Y) }
}
if ($process.ExitCode -ne 0) { throw "Editor exited with code $($process.ExitCode)." }
if ($ExerciseShowcase) {
    foreach ($logPath in @("$image.stdout.log", "$image.stderr.log", "$image.sandbox.stdout.log",
                           "$image.sandbox.stderr.log")) {
        if ([IO.File]::Exists($logPath)) { [IO.File]::Delete($logPath) }
    }
}
Write-Output 'Editor manual-integration checks passed.'
