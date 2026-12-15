# Local release files only. No Git or network operations.
$ErrorActionPreference='Stop'
Push-Location -LiteralPath (Join-Path $PSScriptRoot '..')
try {
    if (!(Test-Path -LiteralPath dist)) {New-Item -ItemType Directory -Name dist | Out-Null}
    if (!(Test-Path -LiteralPath server/node_modules/serialport)) {throw 'Run npm ci in server first.'}
    node tools/build-update.mjs
    if ($LASTEXITCODE) {throw 'Invalid app or release bundle'}
    $version=(Get-Content -Raw -LiteralPath firmware/build/project_description.json | ConvertFrom-Json).project_version
    if (!(Test-Path -LiteralPath "update-packages/v$version/tab5_pulse.bin")) {throw 'Unexpected build version'}
    tar.exe -a -cf dist/tab5-windows-x64.zip -C server src test package.json package-lock.json .env.example start.ps1 stop.ps1 setup-lan.ps1 update-usb.ps1 autostart.ps1 WINDOWS.md node_modules
    if ($LASTEXITCODE) { throw 'Windows archive failed' }
    tar.exe -a -cf "dist/tab5-factory-$version-p4-v1.zip" -C firmware/build flash_args bootloader/bootloader.bin partition_table/partition-table.bin ota_data_initial.bin tab5_pulse.bin -C .. reboot.py
    if ($LASTEXITCODE) { throw 'Firmware archive failed' }
    tar.exe -a -cf dist/tab5-pulse-source.zip README.md LICENSE .gitignore .gitattributes docs/RELEASING.md docs/PROJECT.md docs/RELEASE_NOTES.md docs/demo-0.png docs/demo-1.png docs/demo-2.png docs/demo-4.png docs/demo-repo.png docs/demo-saved.png docs/demo-update.png tools/package.ps1 tools/build-update.mjs firmware/test/releases.cpp firmware/test/clock.cpp server/src server/test server/package.json server/package-lock.json server/.env.example server/start.ps1 server/stop.ps1 server/setup-lan.ps1 server/update-usb.ps1 server/autostart.ps1 server/WINDOWS.md firmware/main firmware/CMakeLists.txt firmware/partitions.csv firmware/sdkconfig.defaults firmware/reboot.py firmware/dependencies.lock tools/fonts/build.cjs tools/fonts/package.json tools/fonts/package-lock.json tools/fonts/manrope-OFL.txt tools/fonts/noto-sans-sc-OFL.txt
    if ($LASTEXITCODE) { throw 'Source archive failed' }
    foreach ($archive in (Get-ChildItem -LiteralPath dist -Filter '*.zip')) {
      $files=tar.exe -tf $archive.FullName
      if ($files -match '(^|/)(update-packages|backups|\.local|\.env|pulse\.pid|pulse\.log|pulse-error\.log|pair-wifi.ps1|pair.js|\.git)(/|$)') {throw "Unexpected file in $($archive.Name)"}
      "$($archive.Name) | $($files.Count) entries | $($archive.Length) bytes"
    }
} finally { Pop-Location }
