# VoxOne regression gate for L0, M0, S0 and DIN0.
[CmdletBinding()]
param(
 [string]$PlatformIo,
 [string]$Cxx='g++',
 [string]$Python
)
$ErrorActionPreference='Stop'
$onWindows=$env:OS -eq 'Windows_NT'
function Resolve-Executable([string]$label,[string]$value,[bool]$explicit,[string[]]$names,[string]$windowsFallback) {
 if($explicit) {
  if([string]::IsNullOrWhiteSpace($value) -or -not (Get-Command -Name $value -CommandType Application -ErrorAction SilentlyContinue)) {
   throw "$label not found: $value"
  }
  return $value
 }
 foreach($name in $names) {
  $command=Get-Command -Name $name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
  if($command) { return $command.Source }
 }
 if($onWindows -and $windowsFallback -and (Test-Path -LiteralPath $windowsFallback -PathType Leaf)) { return $windowsFallback }
 throw "$label not found. Tried: $($names -join ', ')$(if($onWindows) { ", $windowsFallback" })"
}
$PlatformIo=Resolve-Executable 'PlatformIO CLI' $PlatformIo $PSBoundParameters.ContainsKey('PlatformIo') @('pio','platformio') 'C:\Users\piotrek\.platformio\penv\Scripts\pio.exe'
$pythonNames=if($onWindows) { @('python3','python','py') } else { @('python3','python') }
$Python=Resolve-Executable 'Python' $Python $PSBoundParameters.ContainsKey('Python') $pythonNames 'C:\Users\piotrek\.platformio\penv\Scripts\python.exe'
$Cxx=Resolve-Executable 'C++ compiler' $Cxx $PSBoundParameters.ContainsKey('Cxx') @('g++') ''
$root=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location -LiteralPath $root
$work=Join-Path $root '.pio/verify'
[void][System.IO.Directory]::CreateDirectory($work)
$headlessHarness=Join-Path $root 'test/voxone_update_headless.py'
if(-not [string]::IsNullOrWhiteSpace($env:VOXONE_HEADLESS_HARNESS)) {
 $headlessHarness=(Resolve-Path -LiteralPath $env:VOXONE_HEADLESS_HARNESS -ErrorAction Stop).Path
 if(-not (Test-Path -LiteralPath $headlessHarness -PathType Leaf)) {
  throw "Isolated headless harness is not a file: $headlessHarness"
 }
 if([string]::IsNullOrWhiteSpace($env:VOXONE_HEADLESS_HARNESS_SHA256)) {
  throw 'VOXONE_HEADLESS_HARNESS_SHA256 is required with VOXONE_HEADLESS_HARNESS'
 }
 $headlessHarnessHash=(Get-FileHash -LiteralPath $headlessHarness -Algorithm SHA256).Hash.ToLowerInvariant()
 if($headlessHarnessHash -ne $env:VOXONE_HEADLESS_HARNESS_SHA256.Trim().ToLowerInvariant()) {
  throw "Isolated headless harness SHA-256 mismatch: $headlessHarnessHash"
 }
}
function Resolve-RomTestPython {
 $resolver=@'
import importlib.util
import os
from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve(strict=True)
spec = importlib.util.spec_from_file_location(
    "rom_flash_recovery_verify_runtime",
    root / "scripts" / "rom_flash_recovery.py",
)
module = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = module
spec.loader.exec_module(module)
runtime_root = os.environ.get("VOXONE_TEST_RUNTIME_ROOT")
if runtime_root:
    module.configure_runtime_selection(root=Path(runtime_root))
print(module.resolve_esptool_runtime()[0])
'@
 $output=@(& $Python -B -c $resolver $root 2>&1)
 if($LASTEXITCODE -ne 0) {
  throw "ROM runtime validation failed: $($output -join [Environment]::NewLine)"
 }
 $lines=@($output | ForEach-Object { "$($_)".Trim() } | Where-Object { $_ })
 if($lines.Count -ne 1 -or -not (Test-Path -LiteralPath $lines[0] -PathType Leaf)) {
  throw "ROM runtime validation returned an invalid Python path"
 }
 return $lines[0]
}
$partitionsPath=Join-Path $root 'partitions_voxone.csv'
$partitionRows=Import-Csv -LiteralPath $partitionsPath -Header Name,Type,SubType,Offset,Size,Flags
function Get-PartitionSize([string]$name) {
 $row=$partitionRows | Where-Object { $_.Name.Trim() -eq $name } | Select-Object -First 1
 if(-not $row) { throw "Partition not found: $name" }
 $value=$row.Size.Trim()
 if($value -match '^0[xX][0-9a-fA-F]+$') { return [Convert]::ToInt64($value.Substring(2),16) }
 return [Convert]::ToInt64($value,10)
}
$appPartitionSize=Get-PartitionSize 'app0'
if((Get-PartitionSize 'app1') -ne $appPartitionSize) { throw 'app0 and app1 partition sizes differ' }
$versionHeader=Get-Content -LiteralPath (Join-Path $root 'src/core/version.h') -Raw
$versionMatch=[regex]::Match($versionHeader,'(?m)^\s*#define\s+VOXONE_VERSION\s+"(\d+\.\d+\.\d+)"\s*$')
if(-not $versionMatch.Success) { throw 'VOXONE_VERSION must be SemVer in src/core/version.h' }
$productVersion=$versionMatch.Groups[1].Value
$results=[ordered]@{}
$sizes=[ordered]@{}
$firmwareMemory=[ordered]@{}
$script:failed=$false
function Invoke-Step([string]$name,[scriptblock]$action) {
 Write-Host "RUN $name"
 try { & $action; $results[$name]='PASS'; Write-Host "PASS $name" }
 catch { $results[$name]='FAIL'; $script:failed=$true; Write-Host ("FAIL {0}: {1}" -f $name,$_.Exception.Message) }
}
function Invoke-Pio([string]$label,[string[]]$arguments) {
 $log=Join-Path $work ($label+'.log')
 $oldPreference=$ErrorActionPreference
 $ErrorActionPreference='Continue'
 try { & $PlatformIo @arguments *> $log; $code=$LASTEXITCODE }
 finally { $ErrorActionPreference=$oldPreference }
 if($code -ne 0) { Get-Content -LiteralPath $log -Tail 50 | Out-Host; throw "PlatformIO $label exit $code; log $log" }
 if(-not (Select-String -LiteralPath $log -Pattern '\[SUCCESS\]' -Quiet)) { throw "No SUCCESS marker: $log" }
 Write-Host "  log: $log"
}
$assetNames=@('voxone.html','voxone.css','voxone.js','advanced-audio.js','dsp-client.js','sprite.svg','icon-192.png','icon-512.png','manifest.json')
function Get-AssetHashes {
 $hashes=[ordered]@{}
 foreach($name in $assetNames) {
  $path=Join-Path $root "data/www/$name.gz"
  if(-not (Test-Path -LiteralPath $path)) { throw "Missing $path" }
  $hashes[$name]=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
 }
 $manifest=Join-Path $root 'data/www/assets.vxwm'
 if(-not (Test-Path -LiteralPath $manifest)) { throw "Missing $manifest" }
 $hashes['assets.vxwm']=(Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash
 return $hashes
}
function Get-RenderedWebAsset([string]$name) {
 $bytes=[System.IO.File]::ReadAllBytes((Join-Path $root "web-src/$name"))
 if($name -eq 'manifest.json') {
  $text=[System.Text.Encoding]::UTF8.GetString($bytes)
  foreach($asset in @('sprite.svg','icon-192.png','icon-512.png')) {
   $assetBytes=[System.IO.File]::ReadAllBytes((Join-Path $root "web-src/$asset"))
   $sha=[System.Security.Cryptography.SHA256]::Create()
   try { $digest=[BitConverter]::ToString($sha.ComputeHash($assetBytes)).Replace('-','').ToLowerInvariant().Substring(0,12) }
   finally { $sha.Dispose() }
   $placeholder='{'+$asset+'-hash}'
   $text=$text.Replace($placeholder,$digest)
  }
  return [System.Text.Encoding]::UTF8.GetBytes($text)
 }
 return $bytes
}
function Assert-WebAssets {
 foreach($name in $assetNames) {
  $source=Get-RenderedWebAsset $name
  if($name -eq 'voxone.html') {
   $html=[System.Text.Encoding]::UTF8.GetString($source)
   $html=[regex]::Replace(
     $html,
     '(?s)[ \t]*<!-- VOXONE_DSP_BEGIN -->\s*(.*?)\s*<!-- VOXONE_DSP_END -->[ \t]*',
     '$1')
   foreach($other in $assetNames | Where-Object { $_ -ne 'voxone.html' }) {
    $bytes=Get-RenderedWebAsset $other
    $sha=[System.Security.Cryptography.SHA256]::Create()
    try { $digest=[BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-','').ToLowerInvariant().Substring(0,12) }
    finally { $sha.Dispose() }
    $html=$html.Replace("{$other-hash}",$digest)
   }
   $source=[System.Text.Encoding]::UTF8.GetBytes($html)
  }
  $inputStream=[System.IO.File]::OpenRead((Join-Path $root "data/www/$name.gz"))
  $gzip=New-Object System.IO.Compression.GZipStream($inputStream,[System.IO.Compression.CompressionMode]::Decompress)
  $output=New-Object System.IO.MemoryStream
  try { $gzip.CopyTo($output); $actual=$output.ToArray() }
  finally { $output.Dispose(); $gzip.Dispose(); $inputStream.Dispose() }
  if($actual.Length -ne $source.Length) { throw "Asset size mismatch: $name" }
  for($i=0;$i -lt $source.Length;$i++) { if($actual[$i] -ne $source[$i]) { throw "Asset content mismatch: $name" } }
 }
 & $Python (Join-Path $root 'scripts/www_asset_manifest.py') `
   (Join-Path $root 'data/www/assets.vxwm') '--asset-dir' `
   (Join-Path $root 'data/www') '--verify-assets'
 if($LASTEXITCODE -ne 0) { throw 'WWW asset manifest validation failed' }
 Write-Host '  nine gzip assets and manifest match web-src'
}
$nativeSources=@{
 micro_hifi_native=@('src/core/display_scroll.cpp')
 button_handler_native=@('src/core/button_handler.cpp')
 dlna_client_native=@('src/network/dlna_client.cpp')
 ui_menu_native=@('src/core/ui_menu.cpp')
 ui_menu_dlna_race_native=@('src/core/ui_menu.cpp')
 line_out_native=@('src/core/volume_map.cpp')
 bt_a2dp_transport_contract_native=@('src/core/bt_link_protocol.cpp')
 bt_link_native=@('src/core/bt_link_protocol.cpp')
 bt_loss_audio_safety_native=@('src/core/bt_link_protocol.cpp')
 bt_vu_contract_native=@('src/core/bt_link_protocol.cpp')
 bt_firmware_sender_native=@('src/core/bt_firmware_sender.cpp','src/core/bt_link_protocol.cpp')
 bt_firmware_staging_native=@('src/core/bt_manager.cpp')
 bt_volume_native=@('src/core/bt_link_protocol.cpp','src/core/volume_map.cpp')
 config_format_native=@('src/core/config_format.cpp','src/core/volume_map.cpp')
 config_backup_native=@('src/core/config_restore.cpp','src/core/config_format.cpp','src/core/volume_map.cpp','src/core/display_scroll.cpp','src/hardware/runtime_hardware_config.cpp')
 config_backup_web_native=@('src/core/config_restore.cpp','src/core/config_format.cpp','src/core/volume_map.cpp','src/core/display_scroll.cpp','src/hardware/runtime_hardware_config.cpp','src/hardware/hardware_descriptor.cpp')
 config_restore_transaction_native=@('src/core/config_restore.cpp','src/core/config_format.cpp','src/core/volume_map.cpp','src/core/display_scroll.cpp','src/hardware/runtime_hardware_config.cpp','src/hardware/hardware_descriptor.cpp')
 config_startup_native=@('src/core/config_format.cpp','src/core/volume_map.cpp')
 config_persistence_native=@('src/core/config_format.cpp','src/core/volume_map.cpp')
 ch1116g_driver_native=@('src/displays/ch1116g_driver.cpp')
 display_backend_failure_native=@('src/displays/display_backend_selection.cpp','src/hardware/runtime_hardware_config.cpp','src/hardware/hardware_descriptor.cpp')
 display_scroll_persistence_native=@('src/core/display_scroll.cpp')
 display_scroll_api_native=@('src/core/display_scroll.cpp')
 display_scroll_runtime_config_native=@('src/core/display_scroll.cpp')
 m0_storage_transaction_native=@('src/core/first_boot_transaction.cpp','src/core/security_settings.cpp','src/hardware/runtime_hardware_config.cpp','src/hardware/hardware_descriptor.cpp')
 m0_storage_manifest_native=@('src/core/www_asset_integrity.cpp')
 m0_storage_diagnostics_native=@('src/core/security_access_policy.cpp')
 first_boot_transaction_native=@('src/core/first_boot_transaction.cpp','src/core/security_settings.cpp','src/hardware/runtime_hardware_config.cpp')
 first_boot_spiffs_transaction_native=@('src/core/first_boot_transaction.cpp','src/core/security_settings.cpp','src/hardware/runtime_hardware_config.cpp')
  factory_reset_native=@('src/core/factory_reset.cpp','src/core/security_recovery.cpp')
 dsp_model_native=@('src/core/dsp_model.cpp')
 dsp_storage_format_native=@('src/core/dsp_model.cpp','src/core/dsp_storage_format.cpp')
 dsp_service_native=@('src/core/dsp_model.cpp','src/core/dsp_service.cpp')
 dsp_transport_native=@('src/core/dsp_model.cpp','src/core/dsp_storage_format.cpp','src/core/dsp_service.cpp','src/core/dsp_transport_protocol.cpp')
 dsp_state_json_native=@('src/core/dsp_model.cpp','src/core/dsp_storage_format.cpp','src/core/dsp_service.cpp','src/core/dsp_state_json.cpp')
 ota_boot_health_native=@('src/core/ota_boot_health.cpp')
 ota_update_policy_native=@('src/core/ota_update_policy.cpp')
 radio_format_detection_native=@('src/core/radio_format_detection.cpp')
 mpeg_ts_aac_parser_native=@('src/audioI2S/mpeg_ts_aac_parser.cpp')
 radio_fallback_contract_native=@('src/core/bt_link_protocol.cpp')
 radio_url_resolution_native=@('src/core/radio_url_resolution.cpp')
 runtime_display_activation_native=@('src/displays/display_backend_selection.cpp','src/hardware/runtime_hardware_config.cpp')
 runtime_hardware_config_native=@('src/hardware/runtime_hardware_config.cpp')
 runtime_hardware_web_native=@('src/hardware/runtime_hardware_config.cpp','src/hardware/runtime_hardware_web.cpp','src/displays/display_backend_selection.cpp')
 security_auth_native=@('src/core/security_settings.cpp')
 security_access_policy_native=@('src/core/security_access_policy.cpp')
 security_http_adapter_native=@('src/core/security_access_policy.cpp','src/core/security_http_adapter.cpp')
 security_api_native=@('src/core/security_settings.cpp','src/core/security_session.cpp','src/core/security_api.cpp')
 security_runtime_native=@('src/core/security_settings.cpp','src/core/security_runtime.cpp')
 security_recovery_ap_native=@('src/core/security_recovery.cpp','src/core/security_settings.cpp','src/hardware/hardware_descriptor.cpp')
 security_recovery_display_native=@('src/displays/display_backend_selection.cpp','src/hardware/runtime_hardware_config.cpp')
 security_recovery_key_native=@('src/core/security_recovery.cpp','src/hardware/hardware_descriptor.cpp','src/hardware/runtime_hardware_config.cpp')
 security_recovery_session_native=@('src/core/security_recovery.cpp','src/hardware/hardware_descriptor.cpp')
 security_recovery_state_native=@('src/core/security_recovery.cpp','src/hardware/hardware_descriptor.cpp')
 security_session_native=@('src/core/security_settings.cpp','src/core/security_session.cpp')
 station_directory_native=@('src/core/station_directory_format.cpp')
 volume_limits_native=@('src/core/volume_map.cpp')
 websocket_command_native=@('src/core/websocket_command.cpp')
 www_asset_integrity_native=@('src/core/www_asset_integrity.cpp')
}
$tests=@(Get-ChildItem -LiteralPath (Join-Path $root 'test') -Filter '*_native.cpp' -File | Sort-Object Name)
Invoke-Step 'Display boot branding assets' {
 & $Python (Join-Path $root 'tools/generate_display_boot_branding.py') '--check'
 if($LASTEXITCODE -ne 0) { throw 'Display boot branding assets are stale' }
}
Invoke-Step 'M0 storage playlist diagnostics' {
 $m0DiagnosticsArgs=@('--cxx',$Cxx)
 if(-not $onWindows) { $m0DiagnosticsArgs+='--sanitize' }
 & $Python (Join-Path $root 'test/m0_storage_playlist_execution.py') @m0DiagnosticsArgs
 if($LASTEXITCODE -ne 0) { throw 'M0 playlist diagnostics failed' }
 & $Python (Join-Path $root 'test/m0_storage_io_execution.py') @m0DiagnosticsArgs
 if($LASTEXITCODE -ne 0) { throw 'M0 storage stdio/scanner diagnostics failed' }
 & $Python (Join-Path $root 'test/m0_storage_backend_execution.py') @m0DiagnosticsArgs
 if($LASTEXITCODE -ne 0) { throw 'M0 storage backend diagnostics failed' }
 & $Python (Join-Path $root 'test/m0_storage_backend_execution.py') @m0DiagnosticsArgs '--read32'
 if($LASTEXITCODE -ne 0) { throw 'M0 experimental read32 backend diagnostics failed' }
 & $Python (Join-Path $root 'test/m0_hil_readonly_execution.py') @m0DiagnosticsArgs
 if($LASTEXITCODE -ne 0) { throw 'M0 read-only HIL measurement failed' }
}
Invoke-Step 'M0 isolated repair guards' {
 & $Python (Join-Path $root 'test/m0_playlist_repair_guards.py')
 if($LASTEXITCODE -ne 0) { throw 'M0 repair authorization/write guards failed' }
 if(-not [string]::IsNullOrWhiteSpace($env:VOXONE_M0_REPAIR_FIXTURES)) {
  & $Python (Join-Path $root 'test/m0_playlist_repair_execution.py') '--fixtures' $env:VOXONE_M0_REPAIR_FIXTURES '--output' (Join-Path $work 'm0-repair-spiffs')
  if($LASTEXITCODE -ne 0) { throw 'M0 repair real-SPIFFS transaction failed' }
 } else { Write-Host 'SKIP optional M0 real-dump transaction (VOXONE_M0_REPAIR_FIXTURES unset)' }
}
Invoke-Step 'FIRST BOOT HTTP restart' {
 & $Python (Join-Path $root 'test/first_boot_http_execution.py') '--cxx' $Cxx
 if($LASTEXITCODE -ne 0) { throw 'FIRST BOOT HTTP restart regression failed' }
}
Invoke-Step 'SSD1322 source renderer' {
 & $Python (Join-Path $root 'test/ssd1322_render_execution.py') '--cxx' $Cxx
 if($LASTEXITCODE -ne 0) { throw 'SSD1322 renderer regression failed' }
}
Invoke-Step 'Recovery KEY GPIO configuration' {
 & $Python (Join-Path $root 'test/security_recovery_gpio_execution.py') '--cxx' $Cxx
 if($LASTEXITCODE -ne 0) { throw 'Recovery KEY GPIO configuration regression failed' }
}
Invoke-Step 'Native tests' {
 & $Python (Join-Path $root 'test/m0_pcm_vu_execution.py') '--cxx' $Cxx
 if($LASTEXITCODE -ne 0) { throw 'M0 PCM stereo VU execution failed' }
 if($tests.Count -eq 0) { throw 'No native tests found' }
 foreach($test in $tests) {
  $name=$test.BaseName
  $sources=@($test.FullName)
  if($nativeSources.ContainsKey($name)) { $sources+=@($nativeSources[$name] | ForEach-Object { Join-Path $root $_ }) }
  $variants=if($name -eq 'security_http_adapter_native') { @('','L0','M0','S0','DIN0','SECURITY-TEST','M0-STORAGE-DIAG') } elseif($name -eq 'ap_ui_display_binding_native' -or $name -eq 'ap_ui_www_binding_native' -or $name -eq 'config_backup_native' -or $name -eq 'ec11_direction_native' -or $name -eq 'first_boot_core_native' -or $name -eq 'first_boot_runtime_snapshot_native' -or $name -eq 'first_boot_spiffs_transaction_native' -or $name -eq 'first_boot_transaction_native' -or $name -eq 'hardware_descriptor_native' -or $name -eq 'runtime_hardware_config_native' -or $name -eq 'runtime_hardware_web_native' -or $name -eq 'runtime_display_activation_native' -or $name -eq 'security_recovery_ap_native' -or $name -eq 'security_recovery_display_native' -or $name -eq 'security_recovery_key_native' -or $name -eq 'security_recovery_session_native' -or $name -eq 'security_recovery_state_native') { @('L0','M0','S0','DIN0') } elseif($name -eq 'build_identity_native') { @('L0','M0','S0','DIN0','CLEAN','DIRTY') } elseif($name -eq 'config_backup_web_native' -or $name -eq 'config_restore_transaction_native') { @('L0') } else { @('') }
  foreach($variant in $variants) {
   $label=if($variant) { "$name-$variant" } else { $name }
   $exe=Join-Path $work ($label+$(if($onWindows) { '.exe' } else { '' }))
   $compileLog=Join-Path $work ($label+'.compile.log')
   $compileArgs=@('-std=c++11','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter')
   if($name -eq 'folder_playback_runtime_native') { $compileArgs+=@('-I',(Join-Path $root 'test/fakes/folder_playback_runtime')) }
   if($name -eq 'media_play_mode_persistence_native' -or $name -eq 'dlna_server_preference_native') { $compileArgs+=@('-I',(Join-Path $root 'test/fakes/media_play_mode')) }
   if($name -eq 'display_backend_failure_native') { $compileArgs+='-DVOXONE_PROFILE_M0=1' }
  if($name -eq 'ap_ui_www_binding_native' -or $name -eq 'asynctcp_lifecycle_native' -or $name -eq 'asyncweb_lock_native' -or $name -eq 'bt_audio_mute_crosscore_native' -or $name -eq 'bt_link_single_owner_native' -or $name -eq 'config_runtime_snapshot_native' -or $name -eq 'display_scroll_runtime_config_native' -or $name -eq 'first_boot_runtime_snapshot_native' -or $name -eq 'first_boot_transaction_native' -or $name -eq 'sntp_server_lifetime_native' -or $name -eq 'ui_menu_dlna_race_native' -or $name -eq 'websocket_client_lifetime_native' -or $name -eq 'websocket_queue_lifecycle_native') { $compileArgs+='-pthread' }
   if($variant) {
    if($variant -eq 'CLEAN' -or $variant -eq 'DIRTY') { $compileArgs+=@("-DBUILD_ID_TEST_$variant=1",'-DVOXONE_PROFILE_M0=1') }
    elseif($variant -eq 'M0-STORAGE-DIAG') { $compileArgs+=@('-DVOXONE_PROFILE_M0=1','-DVOXONE_M0_STORAGE_DIAGNOSTICS=1','-pthread') }
    elseif($variant -eq 'SECURITY-TEST') { $compileArgs+=@('-DVOXONE_PROFILE_M0=1','-DVOXONE_BUILD_IS_PRODUCTION_FIRMWARE=0','-DVOXONE_SECURITY_HTTP_ENFORCEMENT_TEST=1') }
    else { $compileArgs+="-DVOXONE_PROFILE_$variant=1" }
    $sourcesForVariant=if($name -eq 'build_identity_native' -or $name -eq 'config_backup_native' -or $name -eq 'first_boot_spiffs_transaction_native' -or $name -eq 'first_boot_transaction_native' -or $name -eq 'hardware_descriptor_native' -or $name -eq 'runtime_hardware_config_native' -or $name -eq 'runtime_hardware_web_native' -or $name -eq 'runtime_display_activation_native' -or $name -eq 'security_recovery_display_native') { $sources+@(Join-Path $root 'src/hardware/hardware_descriptor.cpp') } else { $sources }
   } else { $sourcesForVariant=$sources }
   if($name.StartsWith('m0_storage_')) { $compileArgs+=@('-DVOXONE_PROFILE_M0=1','-DVOXONE_M0_STORAGE_DIAGNOSTICS=1','-pthread') }
   $compileArgs+=@('-o',$exe)+$sourcesForVariant
   $oldPreference=$ErrorActionPreference
   $ErrorActionPreference='Continue'
   try { & $Cxx @compileArgs *> $compileLog; $compileCode=$LASTEXITCODE }
   finally { $ErrorActionPreference=$oldPreference }
   if($compileCode -ne 0) { Get-Content -LiteralPath $compileLog -Tail 30 | Out-Host; throw "Compile failed: $label" }
   $testLog=Join-Path $work ($label+'.log')
   & $exe *> $testLog
   if($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $testLog -Tail 20 | Out-Host; throw "Test failed: $label" }
   Write-Host "  PASS $label"
  }
 }
 & $Python (Join-Path $root 'test/radio_transport_native.py') '--strict' 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'Radio transport strict test failed' }
 Write-Host '  PASS radio_transport_native strict'
 & $Python (Join-Path $root 'test/radio_header_execution_native.py') '--cxx' $Cxx 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'Radio HTTP header execution failed' }
 & $Python (Join-Path $root 'test/hls_ts_transport_native.py') 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'HLS TS production transport test failed' }
 Write-Host '  PASS hls_ts_transport_native'
 & $Python (Join-Path $root 'test/web_config_execution_native.py') '--cxx' $Cxx 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'WebSocket configuration execution failed' }
 & $Python (Join-Path $root 'test/player_queue_execution_native.py') '--cxx' $Cxx 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'Player command execution failed' }
 & $Python (Join-Path $root 'test/audio_seek_cancel_execution_native.py') '--cxx' $Cxx 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'Audio seek cancellation execution failed' }
 & $Python (Join-Path $root 'test/player_pause_scheduler_execution_native.py') '--cxx' $Cxx 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'Player PAUSE scheduling execution failed' }
 & $Python (Join-Path $root 'test/audio_parameter_execution_native.py') '--cxx' $Cxx 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'Audio parameter execution failed' }
 & $Python (Join-Path $root 'test/source_media_pcm_start_execution_native.py') '--cxx' $Cxx 2>&1 | ForEach-Object { Write-Host $_ }
 if($LASTEXITCODE -ne 0) { throw 'Source media PCM start execution failed' }
 Write-Host "  $($tests.Count) native tests passed"
}
if(-not $onWindows) {
 Invoke-Step 'Native sanitizers' {
  & $Python (Join-Path $root 'test/m0_pcm_vu_execution.py') '--cxx' $Cxx '--sanitize'
  if($LASTEXITCODE -ne 0) { throw 'M0 PCM stereo VU sanitizers failed' }
  $sanitizerArgs=@('-std=c++11','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-Wall','-Wextra','-Werror','-Wno-unused-parameter')
  $widgetBlockersExe=Join-Path $work 'code_audit_widget_blockers_sanitized'
  & $Python (Join-Path $root 'test/radio_header_execution_native.py') '--cxx' $Cxx '--sanitize' 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'Radio HTTP header execution sanitizers failed' }
  & $Python (Join-Path $root 'test/web_config_execution_native.py') '--cxx' $Cxx '--sanitize' 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'WebSocket configuration execution sanitizers failed' }
  & $Python (Join-Path $root 'test/player_queue_execution_native.py') '--cxx' $Cxx '--sanitize' 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'Player command execution sanitizers failed' }
  & $Python (Join-Path $root 'test/audio_seek_cancel_execution_native.py') '--cxx' $Cxx '--sanitize' 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'Audio seek cancellation sanitizers failed' }
  & $Python (Join-Path $root 'test/player_pause_scheduler_execution_native.py') '--cxx' $Cxx '--sanitize' 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'Player PAUSE scheduling sanitizers failed' }
  & $Python (Join-Path $root 'test/audio_parameter_execution_native.py') '--cxx' $Cxx '--sanitize' 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'Audio parameter execution sanitizers failed' }
  & $Python (Join-Path $root 'test/source_media_pcm_start_execution_native.py') '--cxx' $Cxx '--sanitize' 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'Source media PCM start sanitizers failed' }
  & $Cxx @sanitizerArgs '-o' $widgetBlockersExe `
    (Join-Path $root 'test/code_audit_widget_blockers_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized code-audit widget blockers compile failed' }
  & $widgetBlockersExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized code-audit widget blockers test failed' }
  $radioUrlPartsExe=Join-Path $work 'radio_url_request_parts_sanitized'
  & $Cxx @sanitizerArgs '-o' $radioUrlPartsExe `
    (Join-Path $root 'test/radio_url_request_parts_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized radio URL request parts compile failed' }
  & $radioUrlPartsExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized radio URL request parts test failed' }
  $radioUrlResolutionExe=Join-Path $work 'radio_url_resolution_sanitized'
  & $Cxx @sanitizerArgs '-o' $radioUrlResolutionExe `
    (Join-Path $root 'test/radio_url_resolution_native.cpp') `
    (Join-Path $root 'src/core/radio_url_resolution.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized radio URL resolution compile failed' }
  & $radioUrlResolutionExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized radio URL resolution test failed' }
  $mpegTsParserExe=Join-Path $work 'mpeg_ts_aac_parser_sanitized'
  & $Cxx @sanitizerArgs '-o' $mpegTsParserExe `
    (Join-Path $root 'test/mpeg_ts_aac_parser_native.cpp') `
    (Join-Path $root 'src/audioI2S/mpeg_ts_aac_parser.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized MPEG-TS AAC parser compile failed' }
  & $mpegTsParserExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized MPEG-TS AAC parser test failed' }
  & $Python (Join-Path $root 'test/hls_ts_transport_native.py') '--sanitize' 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'Sanitized HLS TS production transport test failed' }
  $btSingleOwnerExe=Join-Path $work 'bt_link_single_owner_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $btSingleOwnerExe `
    (Join-Path $root 'test/bt_link_single_owner_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized BT single-owner compile failed' }
  & $btSingleOwnerExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized BT single-owner test failed' }
 $btAudioMuteExe=Join-Path $work 'bt_audio_mute_crosscore_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $btAudioMuteExe `
    (Join-Path $root 'test/bt_audio_mute_crosscore_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized BT audio mute cross-core compile failed' }
  & $btAudioMuteExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized BT audio mute cross-core test failed' }
  $configRuntimeExe=Join-Path $work 'config_runtime_snapshot_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $configRuntimeExe `
    (Join-Path $root 'test/config_runtime_snapshot_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized Config runtime snapshot compile failed' }
  & $configRuntimeExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized Config runtime snapshot test failed' }
  $sourceMediaExe=Join-Path $work 'source_media_sanitized'
  & $Cxx @sanitizerArgs '-o' $sourceMediaExe `
    (Join-Path $root 'test/source_media_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized source media compile failed' }
  & $sourceMediaExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized source media test failed' }
  $wavWebFileExe=Join-Path $work 'wav_webfile_sanitized'
  & $Cxx @sanitizerArgs '-o' $wavWebFileExe `
    (Join-Path $root 'test/wav_webfile_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WAV web-file compile failed' }
  & $wavWebFileExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WAV web-file test failed' }
  $sntpLifetimeExe=Join-Path $work 'sntp_server_lifetime_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $sntpLifetimeExe `
    (Join-Path $root 'test/sntp_server_lifetime_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized SNTP server lifetime compile failed' }
  & $sntpLifetimeExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized SNTP server lifetime test failed' }
  $bootBrandingExe=Join-Path $work 'display_boot_branding_sanitized'
  & $Cxx @sanitizerArgs '-o' $bootBrandingExe `
    (Join-Path $root 'test/display_boot_branding_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized display boot branding compile failed' }
  & $bootBrandingExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized display boot branding test failed' }
  $oled128x32Exe=Join-Path $work 'oled128x32_layout_sanitized'
  & $Cxx @sanitizerArgs '-o' $oled128x32Exe `
    (Join-Path $root 'test/oled128x32_layout_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized OLED 128x32 layout compile failed' }
  & $oled128x32Exe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized OLED 128x32 layout test failed' }
  $ec11DirectionExe=Join-Path $work 'ec11_direction_s0_sanitized'
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_S0=1' '-o' $ec11DirectionExe `
    (Join-Path $root 'test/ec11_direction_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized S0 EC11 direction compile failed' }
  & $ec11DirectionExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized S0 EC11 direction test failed' }
  $ch1116gExe=Join-Path $work 'ch1116g_driver_sanitized'
  & $Cxx @sanitizerArgs '-o' $ch1116gExe `
    (Join-Path $root 'test/ch1116g_driver_native.cpp') `
    (Join-Path $root 'src/displays/ch1116g_driver.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized CH1116G driver compile failed' }
  & $ch1116gExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized CH1116G driver test failed' }
  $backupExe=Join-Path $work 'config_backup_sanitized'
  $backupSources=@(
   (Join-Path $root 'test/config_backup_native.cpp'),
   (Join-Path $root 'src/core/config_restore.cpp'),
   (Join-Path $root 'src/core/config_format.cpp'),
   (Join-Path $root 'src/core/volume_map.cpp'),
   (Join-Path $root 'src/core/display_scroll.cpp'),
   (Join-Path $root 'src/hardware/runtime_hardware_config.cpp'),
   (Join-Path $root 'src/hardware/hardware_descriptor.cpp'))
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_L0=1' '-o' $backupExe @backupSources
  if($LASTEXITCODE -ne 0) { throw 'Sanitized config backup compile failed' }
  & $backupExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized config backup test failed' }
  $scrollPersistenceExe=Join-Path $work 'display_scroll_persistence_sanitized'
  & $Cxx @sanitizerArgs '-o' $scrollPersistenceExe `
    (Join-Path $root 'test/display_scroll_persistence_native.cpp') `
    (Join-Path $root 'src/core/display_scroll.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized display scroll persistence compile failed' }
  & $scrollPersistenceExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized display scroll persistence test failed' }
  $scrollRuntimeConfigExe=Join-Path $work 'display_scroll_runtime_config_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $scrollRuntimeConfigExe `
    (Join-Path $root 'test/display_scroll_runtime_config_native.cpp') `
    (Join-Path $root 'src/core/display_scroll.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized display scroll runtime config compile failed' }
  & $scrollRuntimeConfigExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized display scroll runtime config test failed' }
  $runtimeSnapshotExe=Join-Path $work 'first_boot_runtime_snapshot_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-DVOXONE_PROFILE_L0=1' '-o' $runtimeSnapshotExe `
    (Join-Path $root 'test/first_boot_runtime_snapshot_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized FIRST BOOT runtime snapshot compile failed' }
  & $runtimeSnapshotExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized FIRST BOOT runtime snapshot test failed' }
  $firstBootCaptiveExe=Join-Path $work 'first_boot_captive_sanitized'
  & $Cxx @sanitizerArgs '-o' $firstBootCaptiveExe `
    (Join-Path $root 'test/first_boot_captive_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized FIRST BOOT captive compile failed' }
  & $firstBootCaptiveExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized FIRST BOOT captive test failed' }
  $firstBootTransactionExe=Join-Path $work 'first_boot_transaction_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-DVOXONE_PROFILE_L0=1' '-o' $firstBootTransactionExe `
    (Join-Path $root 'test/first_boot_transaction_native.cpp') `
    (Join-Path $root 'src/core/first_boot_transaction.cpp') `
    (Join-Path $root 'src/core/security_settings.cpp') `
    (Join-Path $root 'src/hardware/runtime_hardware_config.cpp') `
    (Join-Path $root 'src/hardware/hardware_descriptor.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized FIRST BOOT transaction compile failed' }
  & $firstBootTransactionExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized FIRST BOOT transaction test failed' }
  $firstBootSpiffsExe=Join-Path $work 'first_boot_spiffs_transaction_sanitized'
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_L0=1' '-o' $firstBootSpiffsExe `
    (Join-Path $root 'test/first_boot_spiffs_transaction_native.cpp') `
    (Join-Path $root 'src/core/first_boot_transaction.cpp') `
    (Join-Path $root 'src/core/security_settings.cpp') `
    (Join-Path $root 'src/hardware/runtime_hardware_config.cpp') `
    (Join-Path $root 'src/hardware/hardware_descriptor.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized FIRST BOOT SPIFFS transaction compile failed' }
  & $firstBootSpiffsExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized FIRST BOOT SPIFFS transaction test failed' }
  $wifiStartupRetryExe=Join-Path $work 'wifi_startup_retry_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-DVOXONE_PROFILE_L0=1' '-o' $wifiStartupRetryExe `
    (Join-Path $root 'test/wifi_startup_retry_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized Wi-Fi startup retry compile failed' }
  & $wifiStartupRetryExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized Wi-Fi startup retry test failed' }
  $wwwBindingExe=Join-Path $work 'ap_ui_www_binding_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-DVOXONE_PROFILE_L0=1' '-o' $wwwBindingExe `
    (Join-Path $root 'test/ap_ui_www_binding_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized AP UI WWW binding compile failed' }
  & $wwwBindingExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized AP UI WWW binding test failed' }
  $scrollApiExe=Join-Path $work 'display_scroll_api_sanitized'
  & $Cxx @sanitizerArgs '-o' $scrollApiExe `
    (Join-Path $root 'test/display_scroll_api_native.cpp') `
    (Join-Path $root 'src/core/display_scroll.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized display scroll API compile failed' }
  & $scrollApiExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized display scroll API test failed' }
  $restoreExe=Join-Path $work 'config_restore_sanitized'
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_L0=1' '-o' $restoreExe `
    (Join-Path $root 'test/config_restore_transaction_native.cpp') `
    (Join-Path $root 'src/core/config_restore.cpp') `
    (Join-Path $root 'src/core/config_format.cpp') `
    (Join-Path $root 'src/core/volume_map.cpp') `
    (Join-Path $root 'src/core/display_scroll.cpp') `
    (Join-Path $root 'src/hardware/runtime_hardware_config.cpp') `
    (Join-Path $root 'src/hardware/hardware_descriptor.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized config restore compile failed' }
  & $restoreExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized config restore test failed' }
  $securityExe=Join-Path $work 'security_auth_sanitized'
  & $Cxx @sanitizerArgs '-o' $securityExe `
    (Join-Path $root 'test/security_auth_native.cpp') `
    (Join-Path $root 'src/core/security_settings.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security auth compile failed' }
  & $securityExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security auth test failed' }
  $securityRuntimeExe=Join-Path $work 'security_runtime_sanitized'
  & $Cxx @sanitizerArgs '-o' $securityRuntimeExe `
    (Join-Path $root 'test/security_runtime_native.cpp') `
    (Join-Path $root 'src/core/security_settings.cpp') `
    (Join-Path $root 'src/core/security_runtime.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security runtime compile failed' }
  & $securityRuntimeExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security runtime test failed' }
  $securityRecoveryKeyExe=Join-Path $work 'security_recovery_key_sanitized'
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_M0=1' '-o' $securityRecoveryKeyExe `
    (Join-Path $root 'test/security_recovery_key_native.cpp') `
    (Join-Path $root 'src/core/security_recovery.cpp') `
    (Join-Path $root 'src/hardware/hardware_descriptor.cpp') `
    (Join-Path $root 'src/hardware/runtime_hardware_config.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery KEY compile failed' }
  & $securityRecoveryKeyExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery KEY test failed' }
  $securityRecoveryDisplayExe=Join-Path $work 'security_recovery_display_sanitized'
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_M0=1' '-o' $securityRecoveryDisplayExe `
    (Join-Path $root 'test/security_recovery_display_native.cpp') `
    (Join-Path $root 'src/displays/display_backend_selection.cpp') `
    (Join-Path $root 'src/hardware/runtime_hardware_config.cpp') `
    (Join-Path $root 'src/hardware/hardware_descriptor.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery display compile failed' }
  & $securityRecoveryDisplayExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery display test failed' }
  $factoryResetExe=Join-Path $work 'factory_reset_sanitized'
  & $Cxx @sanitizerArgs '-o' $factoryResetExe `
    (Join-Path $root 'test/factory_reset_native.cpp') `
    (Join-Path $root 'src/core/factory_reset.cpp') `
    (Join-Path $root 'src/core/security_recovery.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized factory reset compile failed' }
  & $factoryResetExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized factory reset test failed' }
  $securityRecoveryStateExe=Join-Path $work 'security_recovery_state_sanitized'
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_M0=1' '-o' $securityRecoveryStateExe `
    (Join-Path $root 'test/security_recovery_state_native.cpp') `
    (Join-Path $root 'src/core/security_recovery.cpp') `
    (Join-Path $root 'src/hardware/hardware_descriptor.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery state compile failed' }
  & $securityRecoveryStateExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery state test failed' }
  $securityRecoverySessionExe=Join-Path $work 'security_recovery_session_sanitized'
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_M0=1' '-o' $securityRecoverySessionExe `
    (Join-Path $root 'test/security_recovery_session_native.cpp') `
    (Join-Path $root 'src/core/security_recovery.cpp') `
    (Join-Path $root 'src/hardware/hardware_descriptor.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery session compile failed' }
  & $securityRecoverySessionExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery session test failed' }
  $securityRecoveryApExe=Join-Path $work 'security_recovery_ap_sanitized'
  & $Cxx @sanitizerArgs '-DVOXONE_PROFILE_M0=1' '-o' $securityRecoveryApExe `
    (Join-Path $root 'test/security_recovery_ap_native.cpp') `
    (Join-Path $root 'src/core/security_recovery.cpp') `
    (Join-Path $root 'src/core/security_settings.cpp') `
    (Join-Path $root 'src/hardware/hardware_descriptor.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery AP compile failed' }
  & $securityRecoveryApExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security recovery AP test failed' }
  $securitySessionExe=Join-Path $work 'security_session_sanitized'
  & $Cxx @sanitizerArgs '-o' $securitySessionExe `
    (Join-Path $root 'test/security_session_native.cpp') `
    (Join-Path $root 'src/core/security_settings.cpp') `
    (Join-Path $root 'src/core/security_session.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security session compile failed' }
  & $securitySessionExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security session test failed' }
  $securityApiExe=Join-Path $work 'security_api_sanitized'
  & $Cxx @sanitizerArgs '-o' $securityApiExe `
    (Join-Path $root 'test/security_api_native.cpp') `
    (Join-Path $root 'src/core/security_settings.cpp') `
    (Join-Path $root 'src/core/security_session.cpp') `
    (Join-Path $root 'src/core/security_api.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security API compile failed' }
  & $securityApiExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security API test failed' }
  $securityPolicyExe=Join-Path $work 'security_access_policy_sanitized'
  & $Cxx @sanitizerArgs '-o' $securityPolicyExe `
    (Join-Path $root 'test/security_access_policy_native.cpp') `
    (Join-Path $root 'src/core/security_access_policy.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security access policy compile failed' }
  & $securityPolicyExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security access policy test failed' }
  $securityHttpExe=Join-Path $work 'security_http_adapter_sanitized'
  & $Cxx @sanitizerArgs '-o' $securityHttpExe `
    (Join-Path $root 'test/security_http_adapter_native.cpp') `
    (Join-Path $root 'src/core/security_access_policy.cpp') `
    (Join-Path $root 'src/core/security_http_adapter.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security HTTP adapter compile failed' }
  & $securityHttpExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized security HTTP adapter test failed' }
  $wwwIntegrityExe=Join-Path $work 'www_asset_integrity_sanitized'
  & $Cxx @sanitizerArgs '-o' $wwwIntegrityExe `
    (Join-Path $root 'test/www_asset_integrity_native.cpp') `
    (Join-Path $root 'src/core/www_asset_integrity.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WWW asset integrity compile failed' }
  & $wwwIntegrityExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WWW asset integrity test failed' }
  $websocketCommandExe=Join-Path $work 'websocket_command_sanitized'
  & $Cxx @sanitizerArgs '-o' $websocketCommandExe `
    (Join-Path $root 'test/websocket_command_native.cpp') `
    (Join-Path $root 'src/core/websocket_command.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WebSocket command compile failed' }
  & $websocketCommandExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WebSocket command test failed' }
  $websocketQueueExe=Join-Path $work 'websocket_queue_lifecycle_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $websocketQueueExe `
    (Join-Path $root 'test/websocket_queue_lifecycle_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WebSocket queue lifecycle compile failed' }
  & $websocketQueueExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WebSocket queue lifecycle test failed' }
  $websocketClientLifetimeExe=Join-Path $work 'websocket_client_lifetime_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $websocketClientLifetimeExe `
    (Join-Path $root 'test/websocket_client_lifetime_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WebSocket client lifetime compile failed' }
  & $websocketClientLifetimeExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized WebSocket client lifetime test failed' }
  $asyncWebLockExe=Join-Path $work 'asyncweb_lock_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $asyncWebLockExe `
    (Join-Path $root 'test/asyncweb_lock_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized AsyncWeb lock compile failed' }
  & $asyncWebLockExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized AsyncWeb lock test failed' }
  $asyncTcpOomExe=Join-Path $work 'asynctcp_event_oom_sanitized'
  & $Cxx @sanitizerArgs '-o' $asyncTcpOomExe `
    (Join-Path $root 'test/asynctcp_event_oom_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized AsyncTCP event OOM compile failed' }
  & $asyncTcpOomExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized AsyncTCP event OOM test failed' }
  $asyncTcpLifecycleExe=Join-Path $work 'asynctcp_lifecycle_sanitized'
  & $Cxx @sanitizerArgs '-pthread' '-o' $asyncTcpLifecycleExe `
    (Join-Path $root 'test/asynctcp_lifecycle_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized AsyncTCP lifecycle compile failed' }
  & $asyncTcpLifecycleExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized AsyncTCP lifecycle test failed' }
  $netserverBackpressureExe=Join-Path $work 'netserver_backpressure_sanitized'
  & $Cxx @sanitizerArgs '-o' $netserverBackpressureExe `
    (Join-Path $root 'test/netserver_backpressure_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized NetServer backpressure compile failed' }
  & $netserverBackpressureExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized NetServer backpressure test failed' }
  $serialCliInputExe=Join-Path $work 'serialcli_input_sanitized'
  & $Cxx @sanitizerArgs '-o' $serialCliInputExe `
    (Join-Path $root 'test/serialcli_input_native.cpp')
  if($LASTEXITCODE -ne 0) { throw 'Sanitized SerialCli input compile failed' }
  & $serialCliInputExe
  if($LASTEXITCODE -ne 0) { throw 'Sanitized SerialCli input test failed' }
 }
}
Invoke-Step 'Web Update headless' {
 $headlessHash=(Get-FileHash -LiteralPath $headlessHarness -Algorithm SHA256).Hash.ToLowerInvariant()
 Write-Host "  harness: $headlessHarness"
 Write-Host "  harness SHA-256: $headlessHash"
 $headlessSource=[System.IO.File]::ReadAllText($headlessHarness)
 $rootSource='ROOT = Path(__file__).resolve().parents[1]'
 $rootRuntime='ROOT = Path(os.environ["VOXONE_HEADLESS_PROJECT_ROOT"]).resolve(strict=True)'
 if(([regex]::Matches($headlessSource,[regex]::Escape($rootSource))).Count -ne 1) {
  throw 'Headless runtime staging requires exactly one project-root assignment'
 }
 $headlessSource=$headlessSource.Replace($rootSource,$rootRuntime)
 $replacementSource='    html = re.sub(r''<script src="/variables.js"></script>'', MOCK, html, count=1)'
 $replacementRuntime='    html = re.sub(r''<script src="/variables.js"></script>'', lambda _match: MOCK, html, count=1)'
 $legacyCount=([regex]::Matches($headlessSource,[regex]::Escape($replacementSource))).Count
 $compatibleCount=([regex]::Matches($headlessSource,[regex]::Escape($replacementRuntime))).Count
 if($legacyCount -eq 1 -and $compatibleCount -eq 0) {
  $headlessSource=$headlessSource.Replace($replacementSource,$replacementRuntime)
 } elseif($legacyCount -ne 0 -or $compatibleCount -ne 1) {
  throw 'Headless runtime staging found an ambiguous variables.js substitution'
 }
 $headlessRuntimeDir=Join-Path $work 'headless-runtime'
 [void][System.IO.Directory]::CreateDirectory($headlessRuntimeDir)
 $headlessRuntime=Join-Path $headlessRuntimeDir 'voxone_update_headless.py'
 [System.IO.File]::WriteAllText($headlessRuntime,$headlessSource,[System.Text.UTF8Encoding]::new($false))
 $headlessRuntimeHash=(Get-FileHash -LiteralPath $headlessRuntime -Algorithm SHA256).Hash.ToLowerInvariant()
 Write-Host "  staged runtime harness SHA-256: $headlessRuntimeHash"
 $previousProjectRoot=$env:VOXONE_HEADLESS_PROJECT_ROOT
 try {
  $env:VOXONE_HEADLESS_PROJECT_ROOT=$root
  & $Python $headlessRuntime
  if($LASTEXITCODE -ne 0) { throw 'Existing Chrome test failed' }
 } finally {
  $env:VOXONE_HEADLESS_PROJECT_ROOT=$previousProjectRoot
 }
}
Invoke-Step 'HIL diagnostics' {
 foreach($testName in @('hil_credentials_test.py','m0_flash_backup_test.py','esptool_verify_image_test.py','rom_flash_recovery_test.py','security_enforce_hil_test.py','spiffs_usb_recovery_test.py','uart_rx_logger_test.py','www_asset_manifest_test.py')) {
  if($testName -in @('rom_flash_recovery_test.py','esptool_verify_image_test.py')) {
   $romTestPython=Resolve-RomTestPython
   & $romTestPython -E -s (Join-Path $root "test/$testName") 2>&1 | ForEach-Object { Write-Host $_ }
  } else {
   & $Python (Join-Path $root "test/$testName") 2>&1 | ForEach-Object { Write-Host $_ }
  }
  if($LASTEXITCODE -ne 0) { throw "HIL diagnostic test failed: $testName" }
 }
}
$initialAssets=Get-AssetHashes
Invoke-Step 'SPIFFS' {
 Invoke-Pio 'l0-buildfs' @('run','-e','l0','-t','buildfs')
 $image=Join-Path $root '.pio/build/l0/spiffs.bin'
 if(-not (Test-Path -LiteralPath $image)) { throw 'Missing spiffs.bin' }
 $sizes['SPIFFS']=(Get-Item -LiteralPath $image).Length
}
Invoke-Step 'WWW assets' {
 Assert-WebAssets
 $script:generatedAssets=Get-AssetHashes
 $changed=@($initialAssets.Keys | Where-Object { $initialAssets[$_] -ne $script:generatedAssets[$_] })
 if($changed.Count -gt 0) { Write-Host ("  normalized generated assets: " + ($changed -join ', ')) }
}
foreach($target in @('l0','m0','s0','din0')) {
 $envName=$target
 Invoke-Step ($envName.ToUpperInvariant()) {
  Invoke-Pio "$envName-fullimage" @('run','-e',$envName,'-t','fullimage')
  $bin=Join-Path $root ".pio/build/$envName/firmware.bin"
  if(-not (Test-Path -LiteralPath $bin)) { throw "Missing $envName firmware.bin" }
  $versionedBin=Join-Path $root ".pio/build/$envName/VoxOne-$productVersion-firmware.bin"
  if(-not (Test-Path -LiteralPath $versionedBin)) { throw "Missing versioned firmware: $versionedBin" }
  if((Get-FileHash -LiteralPath $bin -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $versionedBin -Algorithm SHA256).Hash) { throw "Versioned firmware differs: $versionedBin" }
  $firmwareManifest=Join-Path $root ".pio/build/$envName/firmware.validation.json"
  if(-not (Test-Path -LiteralPath $firmwareManifest)) { throw "Missing firmware validation manifest: $firmwareManifest" }
  $spiffs=Join-Path $root ".pio/build/$envName/spiffs.bin"
  $versionedSpiffs=Join-Path $root ".pio/build/$envName/VoxOne-$productVersion-spiffs.bin"
  if(-not (Test-Path -LiteralPath $spiffs) -or -not (Test-Path -LiteralPath $versionedSpiffs)) { throw "Missing $envName SPIFFS artifact" }
  if((Get-FileHash -LiteralPath $spiffs -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $versionedSpiffs -Algorithm SHA256).Hash) { throw "Versioned SPIFFS differs: $versionedSpiffs" }
  $full=Join-Path $root ".pio/build/$envName/VoxOne-$productVersion-full.bin"
  $fullManifest=Join-Path $root ".pio/build/$envName/VoxOne-$productVersion-full.manifest.json"
  if(-not (Test-Path -LiteralPath $full) -or -not (Test-Path -LiteralPath $fullManifest)) { throw "Missing $envName complete image or manifest" }
  $expectedFullSize=if($envName -eq 'l0' -or $envName -eq 'm0') { 16*1024*1024 } else { 4*1024*1024 }
  if((Get-Item -LiteralPath $full).Length -ne $expectedFullSize) { throw "$envName complete image size mismatch" }
  $profile=$envName.ToUpperInvariant()
  $firmwareSize=(Get-Item -LiteralPath $bin).Length
  if($firmwareSize -gt $appPartitionSize) { throw "$profile firmware exceeds app partition" }
  $sizes[$profile]=$firmwareSize
  $sizes["$profile-FULL"]=(Get-Item -LiteralPath $full).Length
  $firmwareMemory[$profile]=[pscustomobject]@{
   Firmware=$firmwareSize
   UsedPercent=100.0*$firmwareSize/$appPartitionSize
   Free=$appPartitionSize-$firmwareSize
  }
 }
}
Invoke-Step 'Full image validation regression' {
 $previousBuildDir=$env:VOXONE_FULL_IMAGE_BUILD_DIR
 try {
  $env:VOXONE_FULL_IMAGE_BUILD_DIR=Join-Path $root '.pio/build'
  & $Python (Join-Path $root 'test/full_image_validation_test.py') 2>&1 | ForEach-Object { Write-Host $_ }
  if($LASTEXITCODE -ne 0) { throw 'Full image validation regression failed' }
 }
 finally { $env:VOXONE_FULL_IMAGE_BUILD_DIR=$previousBuildDir }
}
Invoke-Step 'L0 TX-only' {
 Invoke-Pio 'l0-tx-only-firmware' @('run','-e','l0-tx-only')
 $bin=Join-Path $root '.pio/build/l0-tx-only/firmware.bin'
 if(-not (Test-Path -LiteralPath $bin)) { throw 'Missing L0 TX-only firmware.bin' }
 $firmwareSize=(Get-Item -LiteralPath $bin).Length
 if($firmwareSize -gt $appPartitionSize) { throw 'L0 TX-only firmware exceeds app partition' }
 $sizes['L0-TX-ONLY']=$firmwareSize
}
Invoke-Step 'WWW repeatability' {
 Assert-WebAssets
 $afterBuilds=Get-AssetHashes
 foreach($name in $script:generatedAssets.Keys) { if($script:generatedAssets[$name] -ne $afterBuilds[$name]) { throw "Generated gzip changed after build: $name" } }
}
Invoke-Step 'git diff --check' {
 & git diff --check
 if($LASTEXITCODE -ne 0) { throw 'Whitespace errors' }
}
Write-Host ''
Write-Host 'VoxOne Regression Verification'
foreach($name in $results.Keys) { Write-Host ("{0}: {1}" -f $name,$results[$name]) }
foreach($name in $sizes.Keys) { Write-Host ("{0} size: {1} B" -f $name,$sizes[$name]) }
Write-Host ("App partition size: {0} B" -f $appPartitionSize)
foreach($name in $firmwareMemory.Keys) {
 $memory=$firmwareMemory[$name]
 $used=$memory.UsedPercent.ToString('F2',[Globalization.CultureInfo]::InvariantCulture)
 Write-Host ("{0} firmware: {1} B, used: {2}%, free: {3} B" -f $name,$memory.Firmware,$used,$memory.Free)
}
if($script:failed) { Write-Host 'RESULT: FAIL'; exit 1 }
Write-Host 'RESULT: PASS'
exit 0
