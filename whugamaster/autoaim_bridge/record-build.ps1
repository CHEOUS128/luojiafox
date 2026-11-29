param([string]$BinDirectory,[string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$bridgeRoot = $PSScriptRoot
$buildRoot = if($BuildDirectory) { [System.IO.Path]::GetFullPath($BuildDirectory) } else { Join-Path $bridgeRoot 'build-stage' }
$repoRoot = [System.IO.Path]::GetFullPath((Join-Path $bridgeRoot '../..'))
$originalRoot = Join-Path $bridgeRoot 'vendor/luojiafox_autoaim'
$gameProfile = Get-Content -LiteralPath (Join-Path $bridgeRoot '../simulation-profile.json') -Raw -Encoding UTF8 | ConvertFrom-Json
function Read-Sha256([string]$Path) {
    $stream = [System.IO.File]::OpenRead($Path)
    $algorithm = [System.Security.Cryptography.SHA256]::Create()
    try { return ([System.BitConverter]::ToString($algorithm.ComputeHash($stream))).Replace('-','').ToLowerInvariant() }
    finally { $algorithm.Dispose(); $stream.Dispose() }
}
$compiled = @('tasks/auto_aim/armor.cpp','tools/math_tools.cpp','tools/trajectory.cpp','tasks/auto_aim/planner/tinympc/admm.cpp','tasks/auto_aim/planner/tinympc/tiny_api.cpp','tasks/auto_aim/planner/tinympc/rho_benchmark.cpp')
$originalHeaders = @('tasks/auto_aim/armor.hpp','tasks/auto_aim/tracker.hpp','tasks/auto_aim/target.hpp','tasks/auto_aim/solver.hpp','tools/extended_kalman_filter.hpp','tools/math_tools.hpp','tools/trajectory.hpp','tasks/omniperception/detection.hpp')
$adapted = @('tools/extended_kalman_filter.cpp','tools/extended_kalman_filter.hpp','tasks/auto_aim/solver.cpp','tasks/auto_aim/planner/planner.cpp','tasks/auto_aim/planner/planner.hpp','tasks/auto_aim/tracker.cpp','tasks/auto_aim/target.cpp','tasks/auto_aim/tracker.hpp','tasks/auto_aim/target.hpp')
$tinyHeaders = Get-ChildItem -LiteralPath (Join-Path $originalRoot 'tasks/auto_aim/planner/tinympc') -Filter '*.hpp' -File | ForEach-Object { 'tasks/auto_aim/planner/tinympc/'+$_.Name }
$sourceRecords = @()
foreach ($relative in ($compiled + $originalHeaders + $adapted + $tinyHeaders + @('configs/standard3.yaml') | Select-Object -Unique)) {
    $path = Join-Path $originalRoot $relative
    $sourceRecords += [ordered]@{ path=$relative; sha256=(Read-Sha256 $path); usage=$(if ($adapted -contains $relative) {'guarded generated game adaptation of the hashed repository source'} elseif ($compiled -contains $relative) {'compiled repository source without game transformations'} elseif ($relative -eq 'configs/standard3.yaml') {'MPC costs/limits source; game offsets zero and simulated delay explicit'} else {'included hashed repository header'}) }
}
$bin = if($BinDirectory) { [System.IO.Path]::GetFullPath($BinDirectory) } else { Join-Path $bridgeRoot 'bin' }
$artifacts = @()
Get-ChildItem -LiteralPath $bin -File | Where-Object {$_.Extension -in @('.exe','.dll')} | ForEach-Object {
    $artifacts += [ordered]@{file=$_.Name;bytes=$_.Length;sha256=(Read-Sha256 $_.FullName)}
}
$generated = @()
foreach ($name in @('game_solver.cpp','game_planner.cpp','game_planner.hpp','game_target.cpp','game_tracker.cpp','tasks/auto_aim/target.hpp','tasks/auto_aim/tracker.hpp','tools/extended_kalman_filter.hpp','game_extended_kalman_filter.cpp')) {
    $generated += [ordered]@{file=$name;sha256=(Read-Sha256 (Join-Path $buildRoot "generated/$name"))}
}
$runtimeConfiguration = @()
foreach($name in @('planner-standard3.yaml','game-tracking.json','hit-calibration.json')) {
    $path = Join-Path $bin $name
    if(Test-Path -LiteralPath $path) { $runtimeConfiguration += [ordered]@{file=$name;sha256=(Read-Sha256 $path)} }
}
$record = [ordered]@{
    schema='whuga-game-worker-build-v6'; source='luojiafox-cpp-game-geometry-planner'; originalProject='autoaim/my_lf_INF_20261025';
    inputProfile='competition-observation-v1'; coordinateFrame='rotation-stabilized-camera-origin';
    prohibitedInputs=@('observer.position','prediction.origin','own world velocity','target truth or persistent identity');
    velocityMeaning='apparent relative motion; own and target translation not separated';
    executable='whuga-autoaim-game.exe'; preservedLegacyExecutable='whuga-autoaim-worker.exe';
    snapshot='vendor/luojiafox_autoaim'; snapshotCommit='bf4094f1752e6aafc74a0a758bdb6f07a9be7ff7';
    snapshotManifestSha256=(Read-Sha256 (Join-Path $bridgeRoot 'vendor/source-manifest.json'));
    gameOnly=$true; omitted=@('YOLO inference','Shooter','camera SDK','serial IO','CUDA','TensorRT','automatic firing output');
    adaptations=@('per-observation game panel width and height','upright panel pitch zero','original rotation-only camera-origin Solver and Planner coordinates; no engine position injection','strict observation whitelist rejects hidden fields','Planner numerical guard before first flight-time prediction','generated Planner ownership destructor','same-reference trajectory derivative diagnostic exported without changing MPC math','pixel/intrinsics mapping to 1280x1024','header-only omission of unused omniperception dependencies','stderr logger/TinyMPC streams','explicit simulated delay; no Planner optional wall-clock overload');
    stabilityAdaptations=@('actual elapsed observation time for diagnostic plate KF; reset on plate switch','vehicle EKF owns center velocity; no single-plate velocity overwrite','confirmation/loss/reset policies in seconds','match freshness and control eligibility separate from numerical validity','visible-hemisphere upright yaw fit retaining the PnP candidate','view controller uses bounded rate/acceleration and original Planner angular-rate feedforward');
    gameAdaptationSources=@(@('CMakeLists.txt','game_tracking.cmake','game_tracking_state.inc','game_yaw.inc','game_pnp.inc','game_innovation.cmake','game_adaptive.hpp','game_quality.hpp','probability_mapping.hpp','worker.cpp','game_geometry.cpp','game_geometry.hpp','tests/calibrate-hit-rate.py','../web/aim-control.js','../web/aim-quality.js','../web/reticle-hud.js','../web/autoaim-client.js','../web/game.js','../src/ArcadeBody.cs') | ForEach-Object { [ordered]@{path=$_;sha256=(Read-Sha256 (Join-Path $bridgeRoot $_))} });
    profile=[ordered]@{speed=22;gravity=9.7833;drag=0;angleOffsetsDegrees=@(0,0);parameterSource='configs/standard3.yaml';delaySource='host prediction.delaySeconds'};
    gamePhysics=[ordered]@{
        projectileRule=$(if($gameProfile.inheritShooterMotion) {'muzzle-relative-with-motion'} else {'world-fixed-no-motion'});
        inheritShooterMotion=[bool]$gameProfile.inheritShooterMotion; speedMeaning='relative to muzzle';
        inheritedMotion='previous completed vehicle physics step actual XYZ displacement / dt; at most one tick transition';
        excluded='C eye-height change, hidden own/target motion in algorithm packets';
        sources=@(@('../simulation-profile.json','../src/Game.cs','../src/GameSimulation.cs','../src/SeasonRules.cs','../src/GameShotTelemetry.cs') | ForEach-Object { [ordered]@{path=$_;sha256=(Read-Sha256 (Join-Path $bridgeRoot $_))} })
    };
    originalSources=$sourceRecords; generatedSources=$generated; runtimeConfiguration=$runtimeConfiguration; artifacts=$artifacts
}
$json = $record | ConvertTo-Json -Depth 7
[System.IO.File]::WriteAllText((Join-Path $bin 'game-source-manifest.json'),$json+"`n",[System.Text.UTF8Encoding]::new($false))
Write-Output 'Game-worker binary and read-only original-source hashes recorded.'
