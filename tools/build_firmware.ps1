param()
$ErrorActionPreference = 'Stop'
$root = 'D:\Pablo Desarrollo\SpotyESP\PULSE_Deck'
$cli = Join-Path $root 'tools\arduino-cli\arduino-cli.exe'
$config = Join-Path $root 'tools\arduino-cli.yaml'
$sketch = Join-Path $root 'firmware\PULSE_Deck'
$build = Join-Path $root 'firmware\PULSE_Deck\build'
New-Item -ItemType Directory -Force -Path $build | Out-Null
& $cli --config-file $config compile `
  --fqbn esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,USBMode=hwcdc,CDCOnBoot=cdc,UploadSpeed=921600,CPUFreq=240 `
  --build-path $build `
  --libraries (Join-Path $root 'firmware\libraries') `
  $sketch
$exit = $LASTEXITCODE
Write-Output "EXIT:$exit"
exit $exit
